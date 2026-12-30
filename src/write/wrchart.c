/* wrchart.c -- charts in a document (WR-27): paragraphs of the style "object"
 *
 *     @object chart link=sales.gc range=B2:E9 kind=bar names="..." v1=3;4;5
 *
 * The words are those of a chart on a slide (docs/formats/gs.md); the numbers
 * stand in the text, so that it can be shown and printed without the workbook.
 * wrlink.c brings them up to date. The DOS edition does not draw them: a line
 * with the title stands for the chart there. */
#include "wr_int.h"
#ifdef GUS_FULL
#include "guschart.h"
#include "tui_dlg.h"
#endif
#include "gusres.h"
#include <string.h>

#ifdef GUS_FULL
#define KEEP 4                  /* pictures for the screen */
#define COLS 60
#define ROWS 13
#define DRAWS 48                /* charts in one print job */

typedef struct Lists {          /* what the words say */
    ChDesc d;
    ChData data;
    const char *labels, *names, *x, *v[CH_SERIES];
    char text[1];               /* copies of the lists */
} Lists;
#endif

/* ================= words ================= */

int wr_is_chart(const TxDoc *tx, u32 pos)
{
    char head[8];

    if (!wr_para_is(tx, pos, WR_OBJECT))
        return 0;
    (void)wr_para_text(tx, pos, head, sizeof head);
    return strncmp(head, "chart ", 6) == 0;
}

#ifdef GUS_FULL
/* Item i of a list "Jan;Feb;Mar"; its length, -1: it is not there. */
static int item(const char *s, u16 i, const char **at)
{
    int n;

    if (s == NULL)
        return -1;
    for (; i > 0; i--) {
        while (*s && *s != ';')
            s++;
        if (*s++ == 0)
            return -1;
    }
    while (*s == ' ')
        s++;
    for (n = 0; s[n] && s[n] != ';'; n++)
        ;
    *at = s;
    return n;
}

static u16 items(const char *s)
{
    u16 n = 0;
    const char *at;

    while (n < 5000 && item(s, n, &at) >= 0)
        n++;
    return n;
}

static int get_value(void *ctx, u8 s, u16 i, FmNum *v)
{
    const Lists *l = (const Lists *)ctx;
    const char *at;
    int n;

    if (s == CH_X && l->x == NULL) {
        fm_from_i32(v, i + 1L);
        return 1;
    }
    n = item(s == CH_X ? l->x : l->v[s], i, &at);
    return n > 0 && fm_num_parse(at, (u16)n, v) > 0;
}

static void put_item(const char *list, u16 i, char *buf, u16 size)
{
    const char *at;
    const int n = item(list, i, &at);

    buf[0] = 0;
    if (n >= 0)
        gus_strlcpy(buf, at, (u16)GUS_MIN(n + 1, (int)size));
}

static void get_label(void *ctx, u16 i, char *buf, u16 size)
{
    const Lists *l = (const Lists *)ctx;

    if (l->labels != NULL)
        put_item(l->labels, i, buf, size);
    else
        gus_fmt(buf, size, "%u", (unsigned)i + 1);
}

static void get_name(void *ctx, u8 s, char *buf, u16 size)
{
    put_item(((const Lists *)ctx)->names, s, buf, size);
}

/* Reads the words behind "chart ". The result is to be freed. */
static int read_lists(Lists **out, const char *s)
{
    const u16 size = (u16)(strlen(s) + 1);
    Lists *l = (Lists *)mem_pcalloc((u16)(sizeof *l + 2 * size));
    char key[16], *to;
    const char **p;
    int rc, k;

    *out = l;
    if (l == NULL)
        return GE_NOMEM;
    to = l->text;
    ch_desc_init(&l->d);
    while ((rc = ch_next(&s, key, sizeof key, to, size)) == 1) {
        p = key[0] == 'v' && key[1] >= '1' && key[1] < '1' + CH_SERIES &&
            key[2] == 0 ? &l->v[key[1] - '1']
            : strcmp(key, "labels") == 0 ? &l->labels
            : strcmp(key, "names") == 0 ? &l->names
            : strcmp(key, "x") == 0 ? &l->x : NULL;
        if (p != NULL) {
            *p = to;
            to += strlen(to) + 1;
        } else {
            (void)ch_desc_set(&l->d, key, to);
        }
    }
    if (rc < 0)
        return rc;
    for (k = 0; k < CH_SERIES; k++)
        if (l->v[k] != NULL) {
            l->data.series = (u8)(k + 1);
            l->data.points = GUS_MAX(l->data.points, items(l->v[k]));
        }
    if (l->data.points == 0)
        return GE_NOTFOUND;
    l->data.ctx = l;
    l->data.value = get_value;
    l->data.label = get_label;
    l->data.name = get_name;
    return GE_OK;
}
#endif

/* The words of the chart at pos, to be freed; NULL: no memory. */
static char *words_at(const TxDoc *tx, u32 pos)
{
    char *s = (char *)mem_palloc(WR_CHART_MAX);

    if (s != NULL)
        (void)wr_para_text(tx, pos, s, WR_CHART_MAX);
    return s;
}

#ifdef GUS_FULL
/* Charts are part of what Calc brings along. */
static int can_draw(void)
{
    return app_module("calc") != NULL;
}

void wr_chart_title(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    char *s = words_at(tx, pos), key[16], *val;
    const char *p = s;

    buf[0] = 0;
    val = (char *)mem_palloc(CH_TEXT);
    if (s != NULL && val != NULL)
        for (p += GUS_MIN(6, strlen(s)); *p &&
             ch_next(&p, key, sizeof key, val, CH_TEXT) != 0; )
            if (strcmp(key, "title") == 0)
                gus_strlcpy(buf, val, size);
    mem_pfree(val);
    mem_pfree(s);
    if (buf[0] == 0)
        gus_strlcpy(buf, tui_str(STR_WR_L_CHART), size);
}

#else
void wr_chart_title(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    char *s = words_at(tx, pos), *p = s != NULL ? strstr(s, " title=") : NULL;

    buf[0] = 0;
    if (p != NULL) {
        p += 7;
        if (*p == '"')
            p[1 + strcspn(p + 1, "\"")] = 0;
        else
            p[strcspn(p, " ")] = 0;
        gus_strlcpy(buf, p + (*p == '"'), size);
    }
    mem_pfree(s);
    if (buf[0] == 0)
        gus_strlcpy(buf, tui_str(STR_WR_L_CHART), size);
}
#endif

/* ================= in files of other formats ================= */

/* Writes s over the paragraph at pos and makes it one of style p; without s
 * the paragraph goes. */
static int replace(TxDoc *d, u32 pos, const char *s)
{
    u8 op[200];
    const u32 end = tx_para_end(d->text, pos);
    const u32 last = s == NULL && end + 1 < tx_len(d->text) ? end + 1 : end;
    int rc = GE_OK;
    u16 n;

    if (last > pos)
        rc = tx_op_apply(d, op, tx_op_delete(op, sizeof op, pos, last - pos));
    if (rc == GE_OK && s != NULL) {
        n = (u16)strlen(s);
        rc = tx_op_apply(d, op, tx_op_insert(op, sizeof op, pos,
                                             (const u8 *)s, n, 0));
        if (rc == GE_OK)
            rc = tx_op_apply(d, op, tx_op_pattr(op, sizeof op, pos + n, 1,
                                                TXP_STYLE, TXS_P));
    }
    return rc;
}

/* Handles the object at pos. Returns 1 if its paragraph is gone, else 0. */
static int plain(TxDoc *d, u32 pos)
{
    char title[64], line[100];
    int rc = 0;

    switch (wr_object(d, tx_para_attr(d->text, pos))) {
    case WO_TABLE:
    case WO_SECTION:
    case WO_TOC:
    case WO_INDEX:
        rc = replace(d, pos, NULL);
        return rc != GE_OK ? rc : 1;
    case WO_IMAGE:
        (void)wr_para_text(d, pos, title, sizeof title);
        gus_fmt(line, sizeof line, "[%s]", title);
        rc = replace(d, pos, line);
        break;
    case WO_OBJECT:
        if (wr_is_chart(d, pos)) {
            wr_chart_title(d, pos, title, sizeof title);
            gus_fmt(line, sizeof line, tui_str(STR_WR_L_BELOW) + 1, title);
            rc = replace(d, pos, line);
        }
    }
    return rc;
}

int wr_plain(TxDoc **out, const TxDoc *tx)
{
    const TxStore *t = tx->text;
    u32 pos;
    TxDoc *d;
    int rc;

    *out = NULL;
    for (pos = 0; pos < tx_len(t); pos = tx_para_end(t, pos) + 1)
        if (wr_object(tx, tx_para_attr(t, pos)) != WO_NONE)
            break;
    if (pos >= tx_len(t))
        return GE_OK;
    rc = tx_doc_copy(&d, tx, NULL);
    for (pos = 0; rc == GE_OK && pos < tx_len(d->text); ) {
        rc = plain(d, pos);
        if (rc == 1 && pos + 1 < tx_len(d->text))
            rc = GE_OK;         /* the next one is there now */
        else if (rc >= GE_OK) {
            pos = tx_para_end(d->text, pos) + 1;
            rc = GE_OK;
        }
    }
    if (rc == GE_OK)
        *out = d;
    else
        tx_doc_free(d);
    return rc;
}

#ifdef GUS_FULL
/* ================= on the screen =================
 * The editor asks for one line after the other. */

typedef struct Picture {
    const EdView *v;            /* for whom, where, */
    u32 pos, changes;           /* and when it was looked at last */
    u16 hash, len;              /* of the words */
    u16 used;
    u8 *ch;                     /* COLS x ROWS; NULL: free */
    u8 bad;                     /* it cannot be drawn */
} Picture;

static Picture shelf[KEEP];
static u16 clock_;

void wr_chart_end(void)
{
    u16 i;

    for (i = 0; i < KEEP; i++)
        mem_pfree(shelf[i].ch);
    memset(shelf, 0, sizeof shelf);
}

/* The numbers in the rows of the picture. */
static int text_cells(u8 *ch, const Lists *l)
{
    char *buf = (char *)mem_palloc(1200);
    const char *s = buf, *next;
    int rc = GE_NOMEM, row, n;

    memset(ch, ' ', COLS * ROWS);
    if (buf != NULL)
        rc = ch_text(&l->d, &l->data, tui_str(STR_LN_CHART), ROWS - 2, buf,
                     1200);
    for (row = 0; rc == GE_OK && s != NULL && row < ROWS; row++, s = next) {
        n = tui_wrap(s, COLS, &next);
        memcpy(ch + row * COLS, s, (u16)n);
    }
    mem_pfree(buf);
    return rc;
}

static int draw_cells(u8 *ch, const char *words)
{
    Lists *l;
    ChDraw *w = (ChDraw *)mem_palloc(sizeof *w);
    ChCanvas c;
    int rc = read_lists(&l, words);

    if (tui_linear)             /* only read aloud, row by row */
        rc = rc == GE_OK ? text_cells(ch, l) : rc;
    c.cols = COLS;
    c.rows = ROWS;
    c.ch = ch;
    c.look = (u8 *)mem_palloc(COLS * ROWS);
    if (rc == GE_OK && (w == NULL || c.look == NULL))
        rc = GE_NOMEM;
    if (rc == GE_OK && !tui_linear) {
        ch_cells_begin(w, &l->d, &l->data, &c);
        do
            rc = ch_step(w, 200);
        while (rc == 1);
    }
    mem_pfree(c.look);
    mem_pfree(w);
    mem_pfree(l);
    return rc;
}

/* Linear mode: on a chart, its name and numbers in place of a row of the
 * picture. 1 if the cursor is on one. */
int wr_chart_ln(WrWin *w, u16 what)
{
    const TxDoc *tx = w->d->tx;
    const u32 pos = tx_para_start(tx->text, ed_pos(w->v));
    const u16 size = 2000;
    char *s, *buf;
    Lists *l = NULL;

    if (what != TUI_LN_HERE || w->d->kind != &wr_kind || !wr_is_chart(tx, pos))
        return 0;
    s = words_at(tx, pos);
    buf = (char *)mem_palloc(size);
    if (s != NULL && buf != NULL) {
        if (read_lists(&l, s + 6) != GE_OK ||
            ch_text(&l->d, &l->data, tui_str(STR_LN_CHART), 40, buf, size) !=
            GE_OK)
            wr_chart_title(tx, pos, buf, size);
        tui_line(buf, -1, 0x60000000UL + pos);
    }
    mem_pfree(l);
    mem_pfree(buf);
    mem_pfree(s);
    return 1;
}

/* The picture for the chart at pos, drawn if there is none; NULL. */
static const Picture *picture(const WrWin *w, u32 pos)
{
    Picture *p, *old = shelf;
    char *s;
    u16 hash = 1, i;

    clock_++;
    for (i = 0, p = shelf; i < KEEP; i++, p++) {
        if (p->ch != NULL && p->v == w->v && p->pos == pos &&
            p->changes == w->d->changes) {
            p->used = clock_;
            return p;
        }
        if ((u16)(clock_ - p->used) > (u16)(clock_ - old->used))
            old = p;
    }
    s = words_at(w->d->tx, pos);
    if (s == NULL)
        return NULL;
    for (i = 0; s[i]; i++)
        hash = (u16)(hash * 31 + (u8)s[i]);
    for (p = shelf; p < shelf + KEEP; p++)
        if (p->ch != NULL && p->hash == hash && p->len == i)
            break;
    if (p == shelf + KEEP) {
        p = old;
        if (p->ch == NULL)
            p->ch = (u8 *)mem_palloc(COLS * ROWS);
        if (p->ch == NULL) {
            mem_pfree(s);
            return NULL;
        }
        p->hash = hash;
        p->len = i;
        p->bad = (u8)(draw_cells(p->ch, s + 6) != GE_OK);
    }
    mem_pfree(s);
    p->v = w->v;
    p->pos = pos;
    p->changes = w->d->changes;
    p->used = clock_;
    return p;
}

int wr_chart_line(WrWin *w, u32 pos, int line, char *buf, u16 size)
{
    const Picture *p;
    char title[64];

    if (w->d->kind != &wr_kind)
        return 0;               /* Show has another use for the style */
    if (buf == NULL)
        return can_draw() ? ROWS + 1 : 1;
    buf[0] = 0;
    if (!wr_is_chart(w->d->tx, pos)) {
        (void)wr_para_text(w->d->tx, pos, buf, size);
        return ROWS + 1;
    }
    if (line == (can_draw() ? ROWS : 0)) {
        wr_chart_title(w->d->tx, pos, title, sizeof title);
        gus_fmt(buf, size, tui_str(STR_WR_L_BELOW), title);
        return ROWS + 1;
    }
    p = picture(w, pos);
    if (p == NULL || p->bad) {
        if (line == ROWS / 2)
            gus_strlcpy(buf, tui_str(STR_WR_L_NO_DATA), size);
    } else {
        gus_strlcpy(buf, " ", size);
        size = (u16)GUS_MIN(size - 2, COLS);
        memcpy(buf + 1, p->ch + line * COLS, size);
        buf[size + 1] = 0;
    }
    return ROWS + 1;
}

/* ================= on paper ================= */

/* A chart is drawn when the job has gone on to other paragraphs, or other
 * texts of a mail merge: its words are kept. Equal ones are the same. */
struct WrDraws {
    u16 n;
    char *words[DRAWS];
};

int wr_draws_new(struct WrDraws **out, const TxDoc *tx)
{
    u32 pos = 0;

    *out = NULL;
    if (!can_draw() || !wr_para_next(tx, WR_OBJECT, &pos))
        return GE_OK;
    *out = (struct WrDraws *)mem_pcalloc(sizeof **out);
    return *out != NULL ? GE_OK : GE_NOMEM;
}

void wr_draws_free(struct WrDraws *k)
{
    if (k == NULL)
        return;
    while (k->n > 0)
        mem_pfree(k->words[--k->n]);
    mem_pfree(k);
}

static int draw(void *ctx, u16 no, PrOut *o, PrLen x, PrLen y, PrLen w,
                PrLen h)
{
    const struct WrDraws *k = (const struct WrDraws *)ctx;
    Lists *l = NULL;
    int rc = read_lists(&l, k->words[no] + 6);

    if (rc == GE_OK)
        rc = ch_print(&l->d, &l->data, o, x, y, w, h);
    mem_pfree(l);
    /* A chart without numbers leaves its place empty. */
    return rc == GE_NOTFOUND || rc == GE_FORMAT || rc == GE_TOOBIG ||
           rc == GE_RANGE ? GE_OK : rc;
}

int wr_draw_para(struct WrDraws *k, const TxDoc *tx, const PrPage *page,
                 u32 at, PrPara *p)
{
    char *s, *fit;
    PrLen wide = page->width - page->left - page->right;
    const PrLen high = page->height - page->top - page->bottom;
    u16 i;

    if (!wr_is_chart(tx, at))
        return 0;
    s = words_at(tx, at);
    if (s == NULL)
        return GE_NOMEM;
    for (i = 0; i < k->n && strcmp(k->words[i], s) != 0; i++)
        ;
    if (i < k->n || i == DRAWS) {
        mem_pfree(s);
        if (i == DRAWS)
            return 0;
    } else {
        fit = (char *)mem_palloc((u16)(strlen(s) + 1));
        if (fit != NULL)
            strcpy(fit, s);
        mem_pfree(s);
        if (fit == NULL)
            return GE_NOMEM;
        k->words[k->n++] = fit;
    }
    p->kind = PR_PARA_DRAW;
    p->height = GUS_MIN(wide * 9 / 16, high / 2);
    p->draw = draw;
    p->draw_ctx = k;
    p->draw_arg = i;
    return 1;
}
#else
int wr_chart_line(WrWin *w, u32 pos, int line, char *buf, u16 size)
{
    char title[64];

    (void)line;
    if (w->d->kind != &wr_kind)
        return 0;               /* Show has another use for the style */
    if (buf == NULL)
        return 1;
    if (wr_is_chart(w->d->tx, pos)) {
        wr_chart_title(w->d->tx, pos, title, sizeof title);
        gus_fmt(buf, size, tui_str(STR_WR_L_BELOW), title);
    } else {
        (void)wr_para_text(w->d->tx, pos, buf, size);
    }
    return 1;
}
#endif
