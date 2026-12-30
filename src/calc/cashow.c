/* cashow.c -- the object "chart" on a slide of Show (docs/formats/gs.md).
 *
 * Its numbers are in the deck, or in a workbook the deck names (SH-9, not on
 * DOS). What a workbook gives is kept until its file changes, so that going
 * to a slide does not read it again. */
#include "ca_ui.h"
#include "ca_chart.h"
#include "gusshow.h"
#include "gusres.h"

#define ITEM 64                 /* of a label or a name */

/* ================= numbers in the deck ================= */

/* Lists as "Jan;Feb;Mar": an empty place is a gap. */
typedef struct Lists {
    ChDesc d;
    ChData data;
    const char *labels, *names, *x, *v[CH_SERIES];
    const char *file, *sheet;   /* a link */
    i32 chart;
    char *text;                 /* the values, each with its end */
    const char *at;             /* where item at_i of a list is, which was */
    const char *at_list;        /* asked for last: the next is near */
    u16 at_i;
} Lists;

/* Item i of a list; 0 if it is not there. */
static int item(const char *s, u16 i, char *buf, u16 size)
{
    u16 n;

    buf[0] = 0;
    if (s == NULL)
        return 0;
    for (; i > 0; i--) {
        while (*s && *s != ';')
            s++;
        if (*s++ == 0)
            return 0;
    }
    for (n = 0; s[n] && s[n] != ';'; n++)
        ;
    gus_strlcpy(buf, s, (u16)GUS_MIN((u16)(n + 1), size));
    return 1;
}

static u16 items(const char *s)
{
    u16 n = 1;

    if (s == NULL || *s == 0)
        return 0;
    for (; *s; s++)
        n = (u16)(n + (*s == ';'));
    return n;
}

static int list_value(void *ctx, u8 s, u16 i, FmNum *v)
{
    Lists *l = ctx;
    const char *p = s == CH_X ? l->x : l->v[s];
    u16 n;

    if (s == CH_X && l->x == NULL) {
        fm_from_i32(v, i + 1L);
        return 1;
    }
    if (p == NULL)
        return 0;
    n = i;
    if (p == l->at_list && i >= l->at_i) {
        p = l->at;
        n = (u16)(i - l->at_i);
    } else {
        l->at_list = p;
    }
    for (; n > 0 && *p; p++)
        n = (u16)(n - (*p == ';'));
    l->at = p;
    l->at_i = (u16)(i - n);
    if (n > 0)
        return 0;
    while (*p == ' ')
        p++;
    for (n = 0; p[n] && p[n] != ';'; n++)
        ;
    return n > 0 && fm_num_parse(p, n, v) > 0;
}

static void list_label(void *ctx, u16 i, char *buf, u16 size)
{
    if (!item(((const Lists *)ctx)->labels, i, buf, size))
        gus_fmt(buf, size, "%u", (unsigned)i + 1);
}

static void list_name(void *ctx, u8 s, char *buf, u16 size)
{
    (void)item(((const Lists *)ctx)->names, s, buf, size);
}

/* Where a word of ours goes; NULL: it is none. */
static const char **place(Lists *l, const char *key)
{
    if (key[0] == 'v' && key[1] >= '1' && key[1] < '1' + CH_SERIES && !key[2])
        return &l->v[key[1] - '1'];
    return strcmp(key, "labels") == 0 ? &l->labels
        : strcmp(key, "names") == 0 ? &l->names
        : strcmp(key, "x") == 0 ? &l->x
        : strcmp(key, "file") == 0 ? &l->file
        : strcmp(key, "sheet") == 0 ? &l->sheet : NULL;
}

/* l->text has room for all of s, and one more. */
static int read_lists(Lists *l, const char *s)
{
    char key[16];
    char *to = l->text;
    const char **p;
    const u16 size = (u16)(strlen(s) + 1);
    u16 k;
    int rc;

    ch_desc_init(&l->d);
    while ((rc = ch_next(&s, key, sizeof key, to, size)) == 1) {
        p = place(l, key);
        if (p != NULL) {
            *p = to;
            to += strlen(to) + 1;       /* the text is longer than this */
        } else if (strcmp(key, "chart") == 0) {
            (void)gus_atoi(to, &l->chart);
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
    l->data.points = GUS_MAX(l->data.points, items(l->labels));
    l->data.ctx = l;
    l->data.value = list_value;
    l->data.label = list_label;
    l->data.name = list_name;
    return GE_OK;
}

/* ================= links ================= */

#ifndef GUS_DOS
#define KEEP 8                  /* charts */
#define BUF 4096U

typedef struct Kept {
    struct Kept *next;          /* the last one used is the first */
    char *path;                 /* of the workbook; behind it the words */
    const char *words;
    u32 size, mtime;
    ChDesc d;
    ChData data;
    u8 x;                       /* the first column is x */
    FmNum *v;                   /* by series; x is the first */
    u8 *has;                    /* 0: a gap */
    char *text;                 /* labels, then names, each with its end */
} Kept;

static Kept *kept;

static void kept_free(Kept *k)
{
    mem_pfree(k->path);
    mem_pfree(k->v);
    mem_pfree(k->has);
    mem_pfree(k->text);
    mem_pfree(k);
}

static int kept_value(void *ctx, u8 s, u16 i, FmNum *v)
{
    const Kept *k = ctx;
    const u16 at = (u16)((s == CH_X ? 0 : s + k->x) * k->data.points + i);

    if (s == CH_X && !k->x) {
        fm_from_i32(v, i + 1L);
        return 1;
    }
    *v = k->v[at];
    return k->has[at];
}

static void nth(const Kept *k, u16 n, char *buf, u16 size)
{
    const char *s = k->text;

    while (n-- > 0)
        s += strlen(s) + 1;
    gus_strlcpy(buf, s, size);
}

static void kept_label(void *ctx, u16 i, char *buf, u16 size)
{
    nth(ctx, i, buf, size);
}

static void kept_name(void *ctx, u8 s, char *buf, u16 size)
{
    const Kept *k = ctx;

    nth(k, (u16)(k->data.points + s), buf, size);
}

/* Copies what a chart shows. */
static int take(Kept *k, const CaChart *c)
{
    const ChData *from = &c->data;
    const u16 rows = (u16)(from->series + (c->d.kind == CH_SCATTER));
    u32 all = (u32)rows * from->points, size = 1;
    char buf[ITEM];
    u16 i, pass;
    int s, rc;

    if (from->series == 0 || from->points == 0)
        return GE_NOTFOUND;
    if (from->series > CH_SERIES || all > 3500)
        return GE_TOOBIG;
    k->d = c->d;
    k->data = *from;
    k->data.ctx = k;
    k->data.value = kept_value;
    k->data.label = kept_label;
    k->data.name = kept_name;
    k->x = (u8)(rows > from->series);
    k->v = mem_palloc((u16)(all * sizeof *k->v));
    k->has = mem_palloc((u16)all);
    if (k->v == NULL || k->has == NULL)
        return GE_NOMEM;
    for (s = 0; s < (int)rows; s++)
        for (i = 0; i < from->points; i++) {
            const u16 at = (u16)(s * (int)from->points + i);

            rc = from->value(from->ctx, (u8)(k->x ? s ? s - 1 : CH_X : s), i,
                             &k->v[at]);
            if (rc < 0)
                return rc;
            k->has[at] = (u8)rc;
        }
    for (pass = 0; pass < 2; pass++) {  /* how long are they; copy */
        char *to = k->text;

        for (i = 0; i < from->points + from->series; i++) {
            if (i < from->points)
                from->label(from->ctx, i, buf, sizeof buf);
            else
                from->name(from->ctx, (u8)(i - from->points), buf,
                           sizeof buf);
            if (pass) {
                strcpy(to, buf);
                to += strlen(buf) + 1;
            }
            size += strlen(buf) + 1;
        }
        if (pass)
            break;
        if (size > 30000)
            return GE_TOOBIG;
        k->text = mem_palloc((u16)size);
        if (k->text == NULL)
            return GE_NOMEM;
    }
    return GE_OK;
}

/* As it was saved last, though the file may not be complete yet. */
static int load(CaBook **b, const char *path)
{
    void *model = NULL;
    int rc = doc_read(&model, &ca_doctype, path);

    *b = model;
    if (rc == GE_OK)
        while (ca_calc_slice(*b, 0, 0))
            ;
    return rc;
}

/* The chart of a book that the words ask for: one it has, changed by them,
 * or a new one for a range. */
static int choose(CaChart *c, CaBook *b, const Lists *l, const char *words)
{
    char *text = mem_palloc(CA_PROP_MAX), *val = mem_palloc(CH_TEXT);
    const char *p = words;
    char key[CA_CHART_KEY + 4];
    FmRange r;
    int sheet = b->order[0], rc = GE_OK, more, any = 0;

    if (l->sheet != NULL)
        sheet = ca_sheet_find(b, l->sheet, (u16)strlen(l->sheet));
    if (text == NULL || val == NULL)
        rc = GE_NOMEM;
    else if (sheet < 0)
        rc = GE_NOTFOUND;
    if (rc == GE_OK && l->chart > 0 && l->chart < 10000) {
        rc = ca_chart_read(c, b, (u8)sheet, (u16)l->chart);
    } else {
        while (rc == GE_OK &&
               (more = ch_next(&p, key, sizeof key, val, CH_TEXT)) != 0) {
            if (more < 0 && more != GE_TOOBIG)
                rc = more;
            else if (more == 1 && strcmp(key, "range") == 0) {
                rc = ca_range_parse(b, val, (u8)sheet, &r);
                any = 1;
            }
        }
        if (rc == GE_OK && !any)
            rc = GE_FORMAT;
        if (rc == GE_OK) {
            sheet = r.sheet;
            ca_chart_guess(c, b, &r);
        }
    }
    if (rc == GE_OK)
        rc = ca_chart_text(c, NULL, text, CA_PROP_MAX);
    if (rc == GE_OK) {                  /* the later word counts */
        gus_strlcat(text, " ", CA_PROP_MAX);
        rc = gus_strlcat(text, words, CA_PROP_MAX) < CA_PROP_MAX
            ? ca_chart_parse(c, b, (u8)sheet, text) : GE_TOOBIG;
    }
    mem_pfree(val);
    mem_pfree(text);
    return rc;
}

/* The path of a linked file, from the place of the deck. */
static int path_of(char *buf, u16 size, const char *deck, const char *file)
{
    const u16 dir = (u16)(os_path_base(deck) - deck);

    if (file[0] == '/' || dir == 0)
        return os_path_abs(buf, size, file);
    if (dir + strlen(file) >= size)
        return GE_TOOBIG;
    memcpy(buf, deck, dir);
    strcpy(buf + dir, file);
    return GE_OK;
}

static int linked(const Lists *l, const ShObject *ob, const ChDesc **d,
                  const ChData **data)
{
    static char path[GUS_PATH_MAX];
    Kept *k, **p;
    CaChart *c;
    CaBook *b = NULL;
    OsStat st;
    u16 n;
    int rc = path_of(path, sizeof path, ob->deck, l->file);

    if (rc == GE_OK)
        rc = os_stat(path, &st);
    if (rc != GE_OK)
        return rc;
    for (p = &kept, n = 1; (k = *p) != NULL; p = &k->next, n++) {
        if (strcmp(k->path, path) == 0 && strcmp(k->words, ob->args) == 0) {
            *p = k->next;
            if (k->size == st.size && k->mtime == st.mtime)
                goto found;
            kept_free(k);
            break;
        }
        if (n == KEEP) {                /* the one not used for longest */
            *p = NULL;
            kept_free(k);
            break;
        }
    }
    k = mem_pcalloc(sizeof *k);
    c = mem_palloc(sizeof *c);
    if (k != NULL)
        k->path = mem_palloc((u16)(strlen(path) + strlen(ob->args) + 2));
    if (k == NULL || c == NULL || k->path == NULL) {
        rc = GE_NOMEM;
    } else {
        strcpy(k->path, path);
        k->words = k->path + strlen(path) + 1;
        strcpy(k->path + strlen(path) + 1, ob->args);
        k->size = st.size;
        k->mtime = st.mtime;
        rc = load(&b, path);
        if (rc == GE_OK)
            rc = choose(c, b, l, ob->args);
        if (rc == GE_OK)
            rc = take(k, c);
        if (b != NULL)
            ca_book_free(b);
    }
    mem_pfree(c);
    if (rc != GE_OK) {
        if (k != NULL)
            kept_free(k);
        return rc;
    }
found:
    k->next = kept;
    kept = k;
    *d = &k->d;
    *data = &k->data;
    return GE_OK;
}

static void refresh(void)
{
    Kept *k;

    while ((k = kept) != NULL) {
        kept = k->next;
        kept_free(k);
    }
}
#else
#define refresh NULL
#endif

/* ================= drawing ================= */

/* Finds the numbers. *l is to be freed in any case. */
static int source(Lists **l, const ShObject *ob, const ChDesc **d,
                  const ChData **data)
{
    int rc;

    *l = mem_pcalloc(sizeof **l);
    if (*l == NULL)
        return GE_NOMEM;
    (*l)->text = mem_palloc((u16)(strlen(ob->args) + 2));
    if ((*l)->text == NULL)
        return GE_NOMEM;
    rc = read_lists(*l, ob->args);
    *d = &(*l)->d;
    *data = &(*l)->data;
    if (rc != GE_OK || (*l)->file == NULL)
        return rc;
#ifdef GUS_DOS
    return GE_UNSUPPORTED;
#else
    return linked(*l, ob, d, data);
#endif
}

static void source_end(Lists *l)
{
    if (l != NULL)
        mem_pfree(l->text);
    mem_pfree(l);
}

#define S3 SHL_TITLE, SHL_MARK, 0
static const u8 look_of[CH_L_MASK + 1] = {
    0, SHL_TITLE | SHL_BOLD, SHL_DIM, 0, 0, 0, 0, 0, S3, S3, S3, S3
};
#undef S3

static int cells(const ShObject *ob, ShCanvas *c, int x, int y, int w, int h)
{
    const u16 n = (u16)(w * h);
    Lists *l;
    const ChDesc *d;
    const ChData *data;
    ChDraw *draw = mem_palloc(sizeof *draw);
    ChCanvas to;
    const u8 *ch, *look;
    int rc = source(&l, ob, &d, &data), i, k;

    to.cols = w;
    to.rows = h;
    to.ch = mem_palloc(n);
    to.look = mem_palloc(n);
    if (rc == GE_OK && (draw == NULL || to.ch == NULL || to.look == NULL))
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        ch_cells_begin(draw, d, data, &to);
        while ((rc = ch_step(draw, 100)) == 1)
            ;
    }
    ch = to.ch;
    look = to.look;
    for (i = 0; rc == GE_OK && i < h; i++)
        for (k = 0; k < w; k++, ch++, look++)
            if (*ch != ' ')
                sh_put(c, x + k, y + i, *ch,
                       (u8)(look_of[*look & CH_L_MASK] |
                            (*ch == SG_BLOCK ? SHL_SOLID : 0)));
    mem_pfree(to.ch);
    mem_pfree(to.look);
    mem_pfree(draw);
    source_end(l);
    return rc;
}

static int print(const ShObject *ob, PrOut *o, PrLen x, PrLen y, PrLen w,
                 PrLen h)
{
    Lists *l;
    const ChDesc *d;
    const ChData *data;
    int rc = source(&l, ob, &d, &data);

    if (rc == GE_OK)
        rc = ch_print(d, data, o, x, y, w, h);
    source_end(l);
    return rc;
}

static int text(const ShObject *ob, char *buf, u16 size)
{
    Lists *l;
    const ChDesc *d;
    const ChData *data;
    int rc = source(&l, ob, &d, &data);

    if (rc == GE_OK)
        rc = ch_text(d, data, tui_str(STR_LN_CHART), 0xFFFF, buf, size);
    source_end(l);
    return rc;
}

const ShObjType ca_show_type = { "chart", cells, print, refresh, text };
