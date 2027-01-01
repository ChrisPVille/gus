/* dkcmp.c -- two documents, or two versions of one, side by side (DK-11).
 *
 * Whatever they are, there are two texts in the end and a list of what differs
 * (TxHunk): for documents the texts themselves, compared by tx_diff(); for
 * workbooks and record files texts made here, with a line for each cell or
 * field that is not the same and a heading for its sheet or record. The rows
 * of the window name a piece of either text, so both sides scroll together. */
#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gustext.h"
#include "gusrec.h"
#include "gusedit.h"
#include "ca_int.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define RB 1024                 /* rows of a block */
#define BLOCKS 12
#define PIECE 256

enum { K_TEXT, K_BOOK, K_RECS };

#define CR_DIFF 0x01            /* one side is not like the other */
#define CR_FIRST 0x02           /* the first row of a difference */
#define CR_LEFT 0x04            /* the left side has a row here */
#define CR_RIGHT 0x08

typedef struct CRow {
    u32 at[2];
    u8 n[2];
    u8 flags, pad;
} CRow;

typedef struct Side {
    const DocType *type;        /* NULL: a plain text */
    void *model;                /* what it was read into, if it is the text */
    Doc *doc;                   /* or the version it belongs to */
    TxStore *t;                 /* made here */
    const TxStore *text;
    char name[OS_NAME_MAX + 24];
} Side;

typedef struct Cmp {
    Side s[2];
    TxHunk *h;
    u16 nh, hcap;
    MemH block[BLOCKS];
    u16 rows, diffs;
    u16 pane;                   /* cells of a side; the rows are made for it */
    u8 only, more;
    char path[GUS_PATH_MAX];    /* of the right one */
} Cmp;

/* ================= the two texts ================= */

static int kind_of(const Side *s)
{
    return s->type == NULL ? K_TEXT
         : s->type == &ca_doctype ? K_BOOK
         : strcmp(s->type->ext, "grf") == 0 ? K_RECS : K_TEXT;
}

/* Puts a text without line ends behind the others. */
static int put(TxStore *t, const char *s)
{
    u8 buf[PIECE];
    u16 n, i;
    int rc = GE_OK;

    while (*s && rc == GE_OK) {
        for (n = 0; n < sizeof buf && s[n]; n++)
            ;
        for (i = 0; i < n; i++)
            buf[i] = (u8)((u8)s[i] < 32 ? ' ' : s[i]);
        rc = tx_insert(t, tx_len(t) - 1, buf, n, 0);
        s += n;
    }
    return rc;
}

static int end_line(TxStore *t)
{
    return tx_insert(t, tx_len(t) - 1, (const u8 *)"\n", 1, 0);
}

static TxHunk *new_hunk(Cmp *c)
{
    TxHunk *h;
    u16 cap;

    if (c->nh == c->hcap) {
        cap = (u16)(c->hcap ? c->hcap * 2 : 100);
        if (cap > TX_HUNKS_MAX)
            return NULL;
        h = (TxHunk *)mem_palloc((u16)(cap * sizeof *h));
        if (h == NULL)
            return NULL;
        if (c->nh)
            memcpy(h, c->h, (u16)(c->nh * sizeof *h));
        mem_pfree(c->h);
        c->h = h;
        c->hcap = cap;
    }
    return &c->h[c->nh++];
}

/* A line that both have. */
static int both(Cmp *c, const char *s)
{
    int k, rc = GE_OK;

    for (k = 0; k < 2 && rc == GE_OK; k++) {
        rc = put(c->s[k].t, s);
        if (rc == GE_OK)
            rc = end_line(c->s[k].t);
    }
    return rc;
}

/* A line "label  value" on each side; NULL: this side has none. GE_EOF: there
 * are too many differences, the rest is left out. */
static int differs(Cmp *c, const char *label, const char *a, const char *b)
{
    const char *v[2];
    TxHunk *h = new_hunk(c);
    u32 at[2], n[2];
    int k, rc = GE_OK;

    if (h == NULL) {
        c->more = 1;
        return GE_EOF;
    }
    v[0] = a;
    v[1] = b;
    for (k = 0; k < 2 && rc == GE_OK; k++) {
        at[k] = tx_len(c->s[k].t) - 1;
        n[k] = 0;
        if (v[k] == NULL)
            continue;
        rc = put(c->s[k].t, label);
        if (rc == GE_OK && a != NULL && b != NULL)
            at[k] = tx_len(c->s[k].t) - 1;      /* only the value differs */
        if (rc == GE_OK)
            rc = put(c->s[k].t, v[k]);
        n[k] = tx_len(c->s[k].t) - 1 - at[k];
        if (rc == GE_OK)
            rc = end_line(c->s[k].t);
        n[k] += a == NULL || b == NULL;         /* a whole line */
    }
    h->a = at[0];
    h->an = n[0];
    h->b = at[1];
    h->bn = n[1];
    return rc;
}

/* ---- workbooks ---- */

typedef struct Cells {
    char *text[2];
    char *line;
} Cells;

/* The next cell with contents. 0: no more. */
static int next_cell(CaWalk *w, u16 *row, u16 *col, CaCell *c)
{
    while (ca_walk(w, row, col, c))
        if (c->v.type != FMV_EMPTY || (c->flags & CE_CODE))
            return 1;
    return 0;
}

static void cell_text(CaBook *b, u8 sheet, u16 row, u16 col, const CaCell *c,
                      char *buf)
{
    FmCell at;

    memset(&at, 0, sizeof at);
    at.sheet = sheet;
    at.row = row;
    at.col = col;
    ca_edit_text(b, &at, c, buf);
}

static int sheet_differs(Cmp *c, CaBook *const *b, const int *id,
                         const Cells *x)
{
    CaWalk w[2];
    CaCell cell[2];
    u16 row[2], col[2];
    int more[2], k, on, rc = GE_OK, head = 0;
    char label[20], place[16];
    FmRange r;

    for (k = 0; k < 2; k++) {
        ca_walk_begin(&w[k], &ca_sheet(b[k], (u8)id[k])->st);
        more[k] = next_cell(&w[k], &row[k], &col[k], &cell[k]);
    }
    while (rc == GE_OK && (more[0] || more[1])) {
        /* Which side has the cell that comes first? 2: both. */
        on = !more[0] ? 1 : !more[1] ? 0
           : row[0] != row[1] ? row[0] > row[1]
           : col[0] != col[1] ? col[0] > col[1] : 2;
        for (k = 0; k < 2; k++) {
            x->text[k][0] = 0;
            if (on == 2 || on == k)
                cell_text(b[k], (u8)id[k], row[k], col[k], &cell[k],
                          x->text[k]);
        }
        if (strcmp(x->text[0], x->text[1]) != 0) {
            k = on == 1;
            if (!head) {
                gus_fmt(x->line, FM_SRC_MAX, "[%s]",
                        ca_sheet(b[k], (u8)id[k])->name);
                rc = both(c, x->line);
                head = 1;
            }
            ca_range_set(&r, (u8)id[k], row[k], col[k], row[k], col[k]);
            (void)ca_range_text(b[k], &r, 0, 0, place, sizeof place);
            gus_fmt(label, sizeof label, "%-6s ", place);
            if (rc == GE_OK)
                rc = differs(c, label, x->text[0], x->text[1]);
        }
        for (k = 0; k < 2; k++)
            if (on == 2 || on == k)
                more[k] = next_cell(&w[k], &row[k], &col[k], &cell[k]);
        if (rc == GE_OK && tui_progress_update(500) != 0)
            rc = GE_CANCEL;
    }
    for (k = 0; k < 2; k++)
        ca_walk_end(&w[k]);
    return rc;
}

static int compare_books(Cmp *c, CaBook *const *b)
{
    Cells x;
    char name[FM_NAME_MAX + 4];
    int id[2], i, rc = GE_OK;

    x.text[0] = (char *)mem_palloc(FM_SRC_MAX);
    x.text[1] = (char *)mem_palloc(FM_SRC_MAX);
    x.line = (char *)mem_palloc(FM_SRC_MAX);
    if (x.text[0] == NULL || x.text[1] == NULL || x.line == NULL)
        rc = GE_NOMEM;
    for (i = 0; i < (int)b[0]->nsheets && rc == GE_OK; i++) {
        id[0] = b[0]->order[i];
        gus_fmt(name, sizeof name, "[%s]", ca_sheet(b[0], (u8)id[0])->name);
        id[1] = ca_sheet_find(b[1], ca_sheet(b[0], (u8)id[0])->name,
                    (u16)strlen(ca_sheet(b[0], (u8)id[0])->name));
        rc = id[1] < 0 ? differs(c, "", name, NULL)
                       : sheet_differs(c, b, id, &x);
    }
    for (i = 0; i < (int)b[1]->nsheets && rc == GE_OK; i++) {
        id[1] = b[1]->order[i];
        gus_fmt(name, sizeof name, "[%s]", ca_sheet(b[1], (u8)id[1])->name);
        if (ca_sheet_find(b[0], ca_sheet(b[1], (u8)id[1])->name,
                    (u16)strlen(ca_sheet(b[1], (u8)id[1])->name)) < 0)
            rc = differs(c, "", NULL, name);
    }
    mem_pfree(x.text[0]);
    mem_pfree(x.text[1]);
    mem_pfree(x.line);
    return rc;
}

/* ---- record files ---- */

/* "17 Ada Lovelace": the number and what the first fields say. */
static void record_name(const RecSet *s, RecNo no, char *buf, u16 size)
{
    char v[40];
    const int fields = rec_field_count(s);
    int f, said = 0;

    gus_fmt(buf, size, "%lu", (unsigned long)rec_id(s, no));
    for (f = 0; f < fields && said < 2; f++) {
        if (rec_hidden(rec_field_info(s, f)) ||
            rec_get(s, no, f, v, sizeof v) == 0)
            continue;
        gus_strlcat(buf, " ", size);
        gus_strlcat(buf, v, size);
        said++;
    }
}

static int record_differs(Cmp *c, RecSet *const *s, const RecNo *no,
                          char *const *v)
{
    char name[100], label[40];
    const RecField *f;
    int k, i, other, rc = GE_OK, head = 0;

    for (k = 0; k < 2; k++)
        for (i = 0; i < rec_field_count(s[k]) && rc == GE_OK; i++) {
            f = rec_field_info(s[k], i);
            other = rec_field(s[!k], f->name);
            if (k == 1 && other >= 0)
                continue;               /* it was compared from the left */
            gus_fmt(label, sizeof label, "  %s: ",
                    rec_hidden(f) ? f->label + 1 : f->label);
            (void)rec_get(s[k], no[k], i, v[k], REC_TEXT_MAX + 1);
            v[!k][0] = 0;
            if (other >= 0)
                (void)rec_get(s[!k], no[!k], other, v[!k], REC_TEXT_MAX + 1);
            if (strcmp(v[0], v[1]) == 0)
                continue;
            if (!head) {
                record_name(s[1], no[1], name, sizeof name);
                rc = both(c, name);
                head = 1;
            }
            if (rc == GE_OK)
                rc = differs(c, label, v[0], v[1]);
        }
    return rc;
}

static int compare_records(Cmp *c, RecSet *const *s)
{
    char *v[2], name[100];
    const u16 all = (u16)(rec_count(s[0]) / 1000 + 1);
    u16 done = 0;
    RecNo no[2];
    int k, rc = GE_OK;

    v[0] = (char *)mem_palloc(REC_TEXT_MAX + 1);
    v[1] = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (v[0] == NULL || v[1] == NULL)
        rc = GE_NOMEM;
    for (k = 0; k < 2; k++)
        for (no[k] = rec_next(s[k], REC_NONE); no[k] != REC_NONE &&
             rc == GE_OK; no[k] = rec_next(s[k], no[k])) {
            no[!k] = rec_find(s[!k], rec_id(s[k], no[k]));
            if (no[!k] == REC_NONE) {
                record_name(s[k], no[k], name, sizeof name);
                rc = differs(c, "", k ? NULL : name, k ? name : NULL);
            } else if (k == 0) {
                rc = record_differs(c, s, no, v);
            }
            if (rc == GE_OK && k == 0 &&
                tui_progress_update((u16)GUS_MIN(done / all, 999)) != 0)
                rc = GE_CANCEL;
            done++;
        }
    mem_pfree(v[0]);
    mem_pfree(v[1]);
    return rc;
}

/* ================= reading ================= */

/* A file of no known type is a text, unless it has a NUL. */
static int read_text(TxDoc **d, const char *path)
{
    u8 *buf = (u8 *)mem_palloc(1024);
    OsFile f = os_open(path, OS_RD);
    i16 n;
    u16 i;
    IoRd r;
    int rc = f < 0 ? f : buf == NULL ? GE_NOMEM : GE_OK;

    if (rc == GE_OK) {
        n = os_read(f, buf, 1024);
        rc = n < 0 ? n : GE_OK;
        for (i = 0; rc == GE_OK && i < (u16)n; i++)
            if (buf[i] == 0)
                rc = GE_UNSUPPORTED;
    }
    if (rc == GE_OK && os_seek(f, 0, OS_SEEK_SET) < 0)
        rc = GE_IO;
    if (rc == GE_OK) {
        io_rd_file(&r, f, buf, 1024);
        rc = tx_txt_load(d, &r, 0);
    }
    if (f >= 0)
        os_close(f);
    mem_pfree(buf);
    return rc;
}

/* The types come with their modules. */
static const DocType *type_for(const char *path)
{
    const GusModule *m = app_module_for(path);

    if (m != NULL)
        (void)app_module_use(m);
    return app_doc_type(path);
}

static int read_side(Side *s, const char *path)
{
    TxDoc *d = NULL;
    int rc;

    s->type = type_for(path);
    gus_strlcpy(s->name, os_path_base(path), sizeof s->name);
    if (s->type == NULL) {
        rc = read_text(&d, path);
        s->model = d;
        return rc;
    }
    return kind_of(s) == K_RECS ? rec_doc_read(&s->model, s->type, path)
                                : doc_read(&s->model, s->type, path);
}

static void drop_model(Side *s)
{
    if (s->doc != NULL)
        doc_close(s->doc);
    else if (s->model != NULL && s->type != NULL)
        s->type->destroy(s->model);
    else
        tx_doc_free((TxDoc *)s->model);
    s->doc = NULL;
    s->model = NULL;
}

static void free_cmp(Cmp *c)
{
    int k;

    for (k = 0; k < 2; k++) {
        drop_model(&c->s[k]);
        tx_free(c->s[k].t);
    }
    for (k = 0; k < BLOCKS; k++)
        if (c->block[k] != 0)
            mem_free(c->block[k]);
    mem_pfree(c->h);
    mem_pfree(c);
}

/* ================= the rows ================= */

static void get_row(const Cmp *c, u16 i, CRow *r)
{
    const MemH h = c->block[i / RB];

    *r = ((const CRow *)mem_lock(h))[i % RB];
    mem_unlock(h);
}

/* 0: there is no room for more. */
static int add_row(Cmp *c, const CRow *r)
{
    MemH *h = &c->block[c->rows / RB];

    if (c->rows == RB * BLOCKS)
        return 0;
    if (*h == 0 && (*h = mem_alloc(RB * sizeof *r)) == 0)
        return 0;
    ((CRow *)mem_lock(*h))[c->rows % RB] = *r;
    mem_unlock(*h);
    c->rows++;
    return 1;
}

/* How much of [at, end) goes into a row: up to a blank if it does not fit. */
static u8 fit(const Cmp *c, int k, u32 at, u32 end)
{
    u8 buf[PIECE];
    u16 n = (u16)GUS_MIN(end - at, (u32)c->pane), i;

    if (end - at <= c->pane)
        return (u8)n;
    n = tx_read(c->s[k].text, at, buf, n);
    for (i = n; i > n / 2; i--)
        if (buf[i - 1] == ' ')
            return (u8)i;
    return (u8)n;
}

/* The rows of the paragraphs [at, end) of both texts, one beside the other. */
static int add_block(Cmp *c, const u32 *from, const u32 *to, int diff)
{
    u32 at[2], stop[2];
    int k, in[2], first = diff;
    CRow r;

    at[0] = from[0];
    at[1] = from[1];
    while (at[0] < to[0] || at[1] < to[1]) {
        for (k = 0; k < 2; k++) {
            in[k] = at[k] < to[k];
            stop[k] = in[k] ? tx_para_end(c->s[k].text, at[k]) : at[k];
        }
        /* One paragraph of each, as many rows as the longer one takes. */
        while (in[0] || in[1]) {
            memset(&r, 0, sizeof r);
            r.flags = (u8)((diff ? CR_DIFF : 0) | (first ? CR_FIRST : 0));
            first = 0;
            for (k = 0; k < 2; k++) {
                r.at[k] = at[k];
                if (!in[k])
                    continue;
                r.n[k] = fit(c, k, at[k], stop[k]);
                r.flags |= (u8)(k ? CR_RIGHT : CR_LEFT);
                at[k] += r.n[k];
                in[k] = at[k] < stop[k];
                if (!in[k])
                    at[k] = stop[k] + 1;        /* behind the mark */
            }
            if (!add_row(c, &r))
                return 0;
        }
    }
    return 1;
}

/* Where the line of a place begins, and whether it is one. */
static u32 line_at(const Cmp *c, int k, u32 at)
{
    return tx_para_start(c->s[k].text, at);
}

static void make_rows(Cmp *c, int width)
{
    u32 pos[2], from[2], to[2], len[2], at[2], end[2];
    const TxHunk *h = c->h;
    u16 left = c->nh;
    int k, whole, room = 1;

    c->pane = (u16)GUS_MIN(GUS_MAX((width - 3) / 2, 8), 250);
    c->rows = c->diffs = 0;
    for (k = 0; k < 2; k++) {
        pos[k] = 0;
        /* A text made here ends with an empty paragraph of no meaning. */
        len[k] = tx_len(c->s[k].text) - (c->s[k].t != NULL);
    }
    while (room && left > 0) {
        at[0] = h->a;
        at[1] = h->b;
        end[0] = h->a + h->an;
        end[1] = h->b + h->bn;
        h++;
        left--;
        whole = 1;
        for (k = 0; k < 2; k++) {
            from[k] = line_at(c, k, at[k]);
            whole &= from[k] == at[k] && end[k] < tx_len(c->s[k].text) &&
                     line_at(c, k, end[k]) == end[k];
        }
        for (k = 0; k < 2; k++)
            to[k] = whole ? end[k] : tx_para_end(c->s[k].text, end[k]) + 1;
        /* What was added at the end begins with the mark of the paragraph
         * before, which is the same in both. */
        if (at[0] == tx_para_end(c->s[0].text, at[0]) &&
            at[1] == tx_para_end(c->s[1].text, at[1]) &&
            to[0] == end[0] + 1 && to[1] == end[1] + 1 && !whole) {
            from[0] = at[0] + 1;
            from[1] = at[1] + 1;
        }
        /* Others in the same lines belong to it. */
        while (left > 0 && (h->a < to[0] || h->b < to[1])) {
            to[0] = GUS_MAX(to[0], tx_para_end(c->s[0].text,
                                               h->a + h->an) + 1);
            to[1] = GUS_MAX(to[1], tx_para_end(c->s[1].text,
                                               h->b + h->bn) + 1);
            h++;
            left--;
        }
        if (!c->only)
            room = add_block(c, pos, from, 0);
        if (room)
            room = add_block(c, from, to, 1);
        c->diffs++;
        pos[0] = to[0];
        pos[1] = to[1];
    }
    if (room && !c->only)
        room = add_block(c, pos, len, 0);
    if (!room)
        c->more = 1;
}

/* ================= the window ================= */

static Cmp *cmp_of(DkList *l)
{
    return (Cmp *)l->ctx;
}

static void cmp_head(DkList *l, char *buf, u16 size)
{
    const Cmp *c = cmp_of(l);

    gus_fmt(buf, size, tui_str((u16)(c->more ? STR_DC_HEAD_MORE :
                                     c->diffs == 1 ? STR_DC_HEAD_ONE
                                                   : STR_DC_HEAD)),
            c->s[0].name, c->s[1].name, c->diffs);
}

/* One side of a row: what differs has a look of its own. */
static void paint_side(DkList *l, const CRow *r, int k, int x, int y)
{
    const Cmp *c = cmp_of(l);
    const ScrAttr text = tui_attr(TR_TEXT);
    const ScrAttr mark = tui_attr(k ? TR_TEXT_INS : TR_TEXT_DEL);
    const TxHunk *h;
    u32 at, end;
    u8 buf[PIECE];
    u16 n = 0, i;
    int from, to;

    if (r->n[k] > 0)
        n = tx_read(c->s[k].text, r->at[k], buf, r->n[k]);
    for (i = 0; i < n; i++)
        if (buf[i] < 32)
            buf[i] = ' ';
    n = (u16)GUS_MIN(n, c->pane);
    tw_putn(l->win, x, y, buf, n, text);
    tw_fill(l->win, x + n, y, c->pane - n, 1, ' ', text);
    if (!(r->flags & CR_DIFF) || n == 0)
        return;
    for (i = 0; i < c->nh; i++) {
        h = &c->h[i];
        at = k ? h->b : h->a;
        end = at + (k ? h->bn : h->an);
        if (at >= r->at[k] + n)
            break;
        if (end <= r->at[k])
            continue;
        from = at > r->at[k] ? (int)(at - r->at[k]) : 0;
        to = (int)GUS_MIN(end - r->at[k], (u32)n);
        if (to > from)
            tw_putn(l->win, x + from, y, buf + from, to - from, mark);
    }
}

static void cmp_paint(DkList *l, u16 i, int y, int width)
{
    const Cmp *c = cmp_of(l);
    const ScrAttr mid = tui_attr(i == l->cur ? TR_TEXT_SEL : TR_TEXT_DIM);
    CRow r;
    char s[4];

    get_row(c, i, &r);
    paint_side(l, &r, 0, 0, y);
    s[0] = s[2] = ' ';
    s[1] = (char)(!(r.flags & CR_DIFF) ? '|' :
                  !(r.flags & CR_LEFT) ? '>' :
                  !(r.flags & CR_RIGHT) ? '<' : '*');
    s[3] = 0;
    tw_puts(l->win, c->pane, y, s, mid);
    paint_side(l, &r, 1, c->pane + 3, y);
    if (2 * (int)c->pane + 3 < width)
        tw_fill(l->win, 2 * c->pane + 3, y, width - 2 * c->pane - 3, 1, ' ',
                tui_attr(TR_TEXT));
}

/* The next row where a difference begins, that way. */
static int go_diff(DkList *l, int way)
{
    const Cmp *c = cmp_of(l);
    i32 i = l->cur;
    CRow r;

    for (i += way; i >= 0 && i < (i32)c->rows; i += way) {
        get_row(c, (u16)i, &r);
        if (r.flags & CR_FIRST) {
            /* With some of what follows. */
            dk_list_go(l, GUS_MIN(i + 5, (i32)c->rows - 1));
            dk_list_go(l, i);
            return GE_OK;
        }
    }
    tui_status_msg(tui_str(STR_DC_NO_MORE));
    return GE_OK;
}

static void again(DkList *l)
{
    Cmp *c = cmp_of(l);

    make_rows(c, tui_win_width(l->win));
    dk_list_count(l, c->rows);
    dk_list_refresh(l);
}

static int cmp_command(DkList *l, u16 cmd)
{
    Cmp *c = cmp_of(l);

    switch (cmd) {
    case CMD_LIST_NEXT:
        return go_diff(l, 1);
    case CMD_LIST_PREV:
        return go_diff(l, -1);
    case CMD_LIST_ONLY:
        c->only = !c->only;
        dk_list_go(l, 0);
        again(l);
        return GE_OK;
    case CMD_DESK_SELECT:
        return app_open(c->path);
    case CMD_FOUND_VIEW:
        return desk_view(c->path);
    }
    return GE_UNSUPPORTED;
}

static void cmp_destroy(DkList *l)
{
    free_cmp(cmp_of(l));
}

static int cmp_idle(DkList *l)
{
    (void)l;
    return 0;
}

/* The rows are made for the width. */
static int cmp_event(TuiWin *w, const TuiEvent *ev)
{
    DkList *l = (DkList *)tui_win_data(w);

    if (ev->type == TUI_EV_RESIZE && l != NULL && l->win != NULL &&
        l->count > 0)
        again(l);
    return dk_list_event(w, ev);
}

static const TuiWinClass cmp_class = {
    "compare", KC_DKLIST, MENU_DKLIST, dk_list_paint, cmp_event,
    dk_list_command, dk_list_state, NULL, dk_list_destroy, dk_list_idle
};
static const u16 cmp_commands[] = {
    CMD_LIST_NEXT, CMD_LIST_PREV, CMD_LIST_ONLY, CMD_DESK_SELECT,
    CMD_FOUND_VIEW, 0
};
static const u16 cmp_hint[] = {
    CMD_LIST_NEXT, CMD_LIST_PREV, CMD_LIST_ONLY, CMD_DESK_SELECT,
    CMD_WINDOW_CLOSE, 0
};
static const DkListHost cmp_host = {
    &cmp_class, STR_DC_HINT, cmp_hint, cmp_commands, cmp_head, NULL, cmp_paint,
    cmp_command, cmp_idle, cmp_destroy
};

/* ================= starting ================= */

static int make_texts(Cmp *c)
{
    void *m[2];
    int k, rc = GE_OK;

    if (kind_of(&c->s[0]) == K_TEXT) {
        for (k = 0; k < 2; k++)
            c->s[k].text = ((TxDoc *)c->s[k].model)->text;
        return tx_diff(c->s[0].text, c->s[1].text, &c->h, &c->nh);
    }
    for (k = 0; k < 2 && rc == GE_OK; k++) {
        rc = tx_new(&c->s[k].t);
        c->s[k].text = c->s[k].t;
        m[k] = c->s[k].model;
    }
    if (rc != GE_OK)
        return rc;
    if (kind_of(&c->s[0]) == K_BOOK) {
        CaBook *b[2];

        b[0] = (CaBook *)m[0];
        b[1] = (CaBook *)m[1];
        rc = compare_books(c, b);
    } else {
        RecSet *s[2];

        s[0] = (RecSet *)m[0];
        s[1] = (RecSet *)m[1];
        rc = compare_records(c, s);
    }
    drop_model(&c->s[0]);
    drop_model(&c->s[1]);
    return rc == GE_EOF ? GE_OK : rc;
}

/* Compares what was read, and shows it. c is taken over. */
static int show(Cmp *c, int rc)
{
    char title[90];
    DkList *l;

    if (rc == GE_OK && (kind_of(&c->s[0]) != kind_of(&c->s[1]) ||
                        (kind_of(&c->s[0]) == K_RECS &&
                         c->s[0].type != c->s[1].type)))
        rc = GE_FORMAT;
    if (rc == GE_OK) {
        tui_progress_begin(tui_str(STR_DC_TITLE), tui_str(STR_DC_WORKING));
        tx_diff_progress(tui_progress_update);
        rc = make_texts(c);
        tx_diff_progress(NULL);
        tui_progress_end();
    }
    if (rc != GE_OK || (c->nh == 0 && !c->more)) {
        if (rc == GE_FORMAT || rc == GE_UNSUPPORTED)
            tui_msgbox(tui_str(STR_DC_TITLE), tui_str(STR_DC_KINDS),
                       TUI_MB_OK);
        else if (rc == GE_OK)
            tui_msgboxf(tui_str(STR_DC_TITLE), TUI_MB_OK,
                        tui_str(STR_DC_SAME), c->s[0].name, c->s[1].name);
        else if (rc != GE_CANCEL)
            tui_error(tui_str(STR_DC_CANNOT), rc);
        free_cmp(c);
        return rc;
    }
    gus_fmt(title, sizeof title, tui_str(STR_DC_WINDOW), c->s[0].name,
            c->s[1].name);
    l = dk_list_open(&cmp_host, c, title);
    if (l == NULL) {
        free_cmp(c);
        return GE_NOMEM;
    }
    make_rows(c, tui_win_width(l->win));
    dk_list_count(l, c->rows);
    dk_list_refresh(l);
    l->cur = 0;
    if (c->rows > 0) {
        CRow r;

        get_row(c, 0, &r);
        if (!(r.flags & CR_FIRST))
            (void)go_diff(l, 1);
    }
    return GE_OK;
}

static Cmp *new_cmp(void)
{
    Cmp *c = (Cmp *)mem_pcalloc(sizeof *c);

    if (c == NULL)
        tui_error(tui_str(STR_DC_CANNOT), GE_NOMEM);
    return c;
}

int dk_compare(const char *a, const char *b)
{
    Cmp *c = new_cmp();
    int rc;

    if (c == NULL)
        return GE_NOMEM;
    if (b == NULL) {
        gus_strlcpy(c->path, a, sizeof c->path);
        dk_cut_last(c->path);
        if (tui_file_dialog(tui_str(STR_DC_OTHER), c->path, sizeof c->path,
                            NULL, TUI_FD_OPEN) != IDOK) {
            mem_pfree(c);
            return GE_CANCEL;
        }
    } else {
        gus_strlcpy(c->path, b, sizeof c->path);
    }
    rc = read_side(&c->s[0], a);
    if (rc == GE_OK)
        rc = read_side(&c->s[1], c->path);
    return show(c, rc);
}

/* ---- versions ---- */

static void when_text(char *buf, u32 t)
{
    GusDate d;

    gus_date_from_time(t + (u32)os_tz_offset(t), &d);
    gus_fmt_date(buf, &d);
    buf[10] = ' ';
    gus_fmt_hm(buf + 11, &d);
}

static u16 chosen;              /* in the dialog */

static void version_row(void *ctx, u16 row, char *buf, u16 size)
{
    DocVersion v;
    char when[20];

    buf[0] = 0;
    if (doc_hist_get((DocHist *)ctx, row, &v) != GE_OK)
        return;
    when_text(when, v.time);
    v.author[10] = 0;           /* the width of its column */
    gus_fmt(buf, size, "%s %-10s %5u  %s", when, v.author, (unsigned)v.ops,
            v.label);
}

static int versions_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    DocHist *h = (DocHist *)ctx;

    (void)id;
    if (msg == TUI_DM_INIT) {
        tui_dlg_list(d, ID_DC_LIST, doc_hist_count(h), version_row, h);
        /* The newest is the file itself. */
        tui_dlg_set_sel(d, ID_DC_LIST, 1);
    } else if (msg == TUI_DM_ACTIVATE) {
        tui_dlg_end(d, IDOK);
    } else if (msg == TUI_DM_BUTTON || msg == TUI_DM_CHANGE) {
        chosen = tui_dlg_get_sel(d, ID_DC_LIST);
    }
    return 0;
}

int desk_compare_version(const char *path, int version)
{
    DocOpenInfo info;
    DocVersion v;
    DocHist *h = NULL;
    Doc *d = NULL;
    Cmp *c;
    u16 i = (u16)GUS_MAX(version, 0);
    int rc;
    const DocType *type = type_for(path);

    if (type == NULL) {
        tui_msgbox(tui_str(STR_DC_TITLE), tui_str(STR_DC_NO_VERSIONS),
                   TUI_MB_OK);
        return GE_UNSUPPORTED;
    }
    c = new_cmp();
    if (c == NULL)
        return GE_NOMEM;
    gus_strlcpy(c->path, path, sizeof c->path);
    memset(&info, 0, sizeof info);
    rc = strcmp(type->ext, "grf") == 0
        ? rec_doc_open(&d, type, path, DOC_READONLY, &info)
        : doc_open(&d, type, path, DOC_READONLY, &info);
    if (rc == GE_OK)
        rc = doc_hist_open(&h, d);
    if (rc == GE_OK && doc_hist_count(h) < 2) {
        tui_msgbox(tui_str(STR_DC_TITLE), tui_str(STR_DC_NO_VERSIONS),
                   TUI_MB_OK);
        rc = GE_CANCEL;
    }
    if (rc == GE_OK && version < 0) {
        chosen = 1;
        if (dk_dialog(DLG_DC_VERSIONS, versions_proc, h, "compare") != IDOK)
            rc = GE_CANCEL;
        i = chosen;
    }
    if (rc == GE_OK)
        rc = doc_hist_get(h, i, &v);
    if (rc == GE_OK)
        rc = doc_hist_load(h, i, &c->s[0].doc);
    if (rc == GE_OK) {
        c->s[0].type = type;
        c->s[0].model = doc_model(c->s[0].doc);
        when_text(c->s[0].name, v.time);
        c->s[0].name[16] = 0;
    }
    doc_hist_close(h);
    if (d != NULL)
        doc_close(d);
    if (rc == GE_CANCEL) {
        free_cmp(c);
        return rc;
    }
    if (rc == GE_OK)
        rc = read_side(&c->s[1], path);
    return show(c, rc);
}

int dk_compare_version(const char *path)
{
    return desk_compare_version(path, -1);
}
