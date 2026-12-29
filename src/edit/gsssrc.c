/* gsssrc.c -- a text document as the paragraphs and runs that the print core
 * pulls (PrSource), and its page setup. */
#include "gss_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define RUN_MAX 512U

struct GssSource {
    const TxDoc *doc;
    const GssStyle *style[TXS_MAX];     /* by the document's style ids */
    u32 next;                   /* start of the next paragraph */
    u32 at, end;                /* rest of the current one; its mark */
    u32 table_end;              /* end of the table that ncols is for */
    u8 ncols;
    u8 marked;                  /* suggestions are shown */
    u16 count[GSS_LEVELS + 1];  /* list items so far, per level ... */
    u8 marker[GSS_LEVELS + 1];  /* ... and what kind they are */
    u8 buf[RUN_MAX];            /* text of the last run */
};

static const GssStyle *style_of(const GssSource *g, u16 pattr)
{
    u16 id = pattr & TXP_STYLE;

    return g->style[id < TXS_MAX && g->style[id] != NULL ? id : TXS_P];
}

/* ---- lists ---- */

/* Writes n as a, b, ... z, aa, ab ... */
static void put_letters(char *buf, u16 n)
{
    char tmp[5];
    u16 k = 0;

    while (n > 0) {
        n--;
        tmp[k++] = (char)('a' + n % 26);
        n /= 26;
    }
    while (k > 0)
        *buf++ = tmp[--k];
    *buf = '\0';
}

/* Counts a paragraph in its list and writes its marker (8 bytes). Levels
 * below the paragraph's start again, and so does its own if the last item
 * there was of another kind. Anything that is no list item ends the list. */
static void set_marker(GssSource *g, const GssStyle *d, char *marker)
{
    u8 kind = d->print.marker, level = d->level, i;

    marker[0] = '\0';
    if (kind == GSS_M_NONE)
        level = 0;
    for (i = (u8)(level + 1); i <= GSS_LEVELS; i++)
        g->marker[i] = GSS_M_NONE;
    if (level == 0)
        return;
    if (g->marker[level] != kind) {
        g->marker[level] = kind;
        g->count[level] = 0;
    }
    g->count[level]++;
    switch (kind) {
    case GSS_M_BULLET:
        strcpy(marker, "\x95");
        break;
    case GSS_M_DASH:
        strcpy(marker, "-");
        break;
    case GSS_M_NUMBER:
        gus_utoa(g->count[level], marker);
        strcat(marker, ".");
        break;
    default:
        put_letters(marker, g->count[level]);
        strcat(marker, ".");
        break;
    }
}

/* ---- tables ---- */

/* Columns of the row at pos: its tabs plus one, without those that do not
 * separate cells in print (in footnotes and suggested deletions). */
static u16 count_cols(GssSource *g, u32 pos)
{
    const TxStore *t = g->doc->text;
    u16 n, i, attr, cols = 1;

    while ((n = tx_run(t, pos, g->buf, RUN_MAX, &attr)) > 0 &&
           g->buf[0] != '\n') {
        if (!(attr & (g->marked ? TXA_NOTE : TXA_NOTE | TXA_SUG_DEL)))
            for (i = 0; i < n; i++)
                if (g->buf[i] == '\t' && cols < PR_MAX_COLS)
                    cols++;
        pos += n;
    }
    return cols;
}

/* Finds the end of the table that starts at pos and its number of columns,
 * that of its longest row. */
static void measure_table(GssSource *g, u32 pos)
{
    const TxStore *t = g->doc->text;
    u32 len = tx_len(t);
    u16 n;

    g->ncols = 1;
    while (pos < len && style_of(g, tx_para_attr(t, pos))->print.row) {
        n = count_cols(g, pos);
        if (n > g->ncols)
            g->ncols = (u8)n;
        pos = tx_para_end(t, pos) + 1;
    }
    g->table_end = pos;
}

/* ---- the source ---- */

static int src_rewind(void *ctx)
{
    GssSource *g = (GssSource *)ctx;

    g->next = g->at = g->end = g->table_end = 0;
    memset(g->marker, GSS_M_NONE, sizeof g->marker);
    return GE_OK;
}

static int src_next_para(void *ctx, PrPara *p)
{
    GssSource *g = (GssSource *)ctx;
    const TxStore *t = g->doc->text;
    const GssStyle *d;
    const GssPrint *s;
    u16 attr;

    if (g->next >= tx_len(t))
        return GE_EOF;
    g->at = g->next;
    g->end = tx_para_end(t, g->at);
    g->next = g->end + 1;
    attr = tx_attr(t, g->end);
    d = style_of(g, attr);
    s = &d->print;

    memset(p, 0, sizeof *p);
    p->kind = PR_PARA_TEXT;
    p->font = s->font;
    p->align = s->align;
    p->keep_next = (u8)(s->keep_next || (attr & TXP_KEEP));
    p->break_before = (u8)(s->break_before || (attr & TXP_BREAK));
    p->widow_ctl = s->widow_ctl;
    p->size = s->size;
    p->leading = s->leading;
    p->space_before = s->space_before;
    p->space_after = s->space_after;
    p->indent_left = s->indent_left;
    p->indent_right = s->indent_right;
    p->indent_first = s->indent_first;
    switch (attr & TXP_ALIGN) {
    case TXP_ALIGN_LEFT:
        p->align = PR_ALIGN_LEFT;
        break;
    case TXP_ALIGN_CENTER:
        p->align = PR_ALIGN_CENTER;
        break;
    case TXP_ALIGN_RIGHT:
        p->align = PR_ALIGN_RIGHT;
        break;
    }
    set_marker(g, d, p->marker);
    if (s->row) {
        if (g->at >= g->table_end)
            measure_table(g, g->at);
        p->kind = PR_PARA_ROW;
        p->header_row = s->header_row;
        p->ncols = g->ncols;
        p->rules = 7;
    }
    return GE_OK;
}

static u16 run_flags(u16 attr)
{
    static const u16 map[][2] = {
        { TXA_BOLD, PR_R_BOLD }, { TXA_ITALIC, PR_R_ITALIC },
        { TXA_UNDER | TXA_SUG_INS, PR_R_UNDER },
        { TXA_SUPER, PR_R_SUPER }, { TXA_SUB, PR_R_SUB },
        { TXA_MONO, PR_R_MONO }, { TXA_STRIKE, PR_R_STRIKE },
        { TXA_NOTE, PR_R_NOTE }, { TXA_FIELD, PR_R_FIELD }
    };
    u16 i, f = 0;

    if (attr == 0)
        return 0;
    for (i = 0; i < GUS_COUNT(map); i++)
        if (attr & map[i][0])
            f |= map[i][1];
    return f;
}

/* 1 if something is suggested about the run in front of g->at, or about the
 * paragraph it is the last one of. */
static int is_changed(const GssSource *g, u16 n, u16 attr)
{
    u32 a, b, to = g->at;
    int i = 0;

    if (attr & TXA_SUG)
        return 1;
    if (to == g->end) {
        if (tx_attr(g->doc->text, to) & TXP_SUG)
            return 1;
        to++;                   /* a format of the paragraph */
    }
    return tx_sug_count(g->doc) > 0 &&
           tx_sug_near(g->doc, g->at - n, to, &i, &a, &b) >= 0;
}

static int src_next_run(void *ctx, PrRun *r)
{
    GssSource *g = (GssSource *)ctx;
    u32 left;
    u16 n, attr;

    while (g->at < g->end) {
        left = g->end - g->at;
        n = tx_run(g->doc->text, g->at, g->buf,
                   left < RUN_MAX ? (u16)left : RUN_MAX, &attr);
        if (n == 0)
            return GE_INTERNAL;
        g->at += n;
        if ((attr & TXA_SUG_DEL) && !g->marked)
            continue;
        r->text = g->buf;
        r->len = n;
        r->flags = run_flags(attr);
        if (g->marked) {
            if (attr & TXA_SUG_DEL)
                r->flags |= PR_R_STRIKE;
            if (is_changed(g, n, attr))
                r->flags |= PR_R_BAR;
        }
        return GE_OK;
    }
    return GE_EOF;
}

int gss_source_new(GssSource **out, const TxDoc *doc, const GssSheet *sheet,
                   PrSource *src)
{
    GssSource *g = (GssSource *)mem_pcalloc(sizeof(GssSource));
    int i, n = tx_style_count(doc);

    *out = g;
    if (g == NULL)
        return GE_NOMEM;
    g->doc = doc;
    for (i = 0; i < n && i < TXS_MAX; i++)
        g->style[i] = gss_resolve(sheet, tx_style_name(doc, i));
    src->ctx = g;
    src->rewind = src_rewind;
    src->next_para = src_next_para;
    src->next_run = src_next_run;
    return src_rewind(g);
}

void gss_source_marked(GssSource *g)
{
    g->marked = 1;
}

void gss_source_free(GssSource *g)
{
    mem_pfree(g);
}

/* ---- page setup ---- */

/* Splits "left|centre|right" into its parts, without the blanks around
 * them. A further '|' belongs to the right part. */
static void split_parts(char part[3][48], const char *s)
{
    const char *end;
    u16 n;
    int i;

    for (i = 0; i < 3; i++) {
        while (*s == ' ')
            s++;
        end = i < 2 ? strchr(s, '|') : NULL;
        if (end == NULL)
            end = s + strlen(s);
        n = (u16)(end - s);
        while (n > 0 && s[n - 1] == ' ')
            n--;
        n = GUS_MIN(n, (u16)(sizeof part[0] - 1));
        memcpy(part[i], s, n);
        part[i][n] = '\0';
        s = *end == '|' ? end + 1 : end;
    }
}

/* Always GE_OK: words of "page" that mean nothing are ignored. */
int gss_page_setup(const TxDoc *doc, PrPage *page, const char *date)
{
    const char *s = tx_prop_get(doc, "page");

    (void)pr_page_parse(page, s != NULL ? s : "a4");
    if ((s = tx_prop_get(doc, "title")) != NULL)
        gus_strlcpy(page->title, s, sizeof page->title);
    if ((s = tx_prop_get(doc, "header")) != NULL)
        split_parts(page->header, s);
    if ((s = tx_prop_get(doc, "footer")) != NULL)
        split_parts(page->footer, s);
    if (date != NULL)
        gus_strlcpy(page->date, date, sizeof page->date);
    return GE_OK;
}
