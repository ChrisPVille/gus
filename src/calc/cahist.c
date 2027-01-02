/* cahist.c -- the past of a workbook; see ca_hist.h. The journal (gj.md) has
 * all operations with their time and author, and those of Calc have what was
 * in a cell before and after (gc.md). */
#include "ca_hist.h"
#include "ca_rule.h"
#include "caop.h"
#include "doc_int.h"

#define MOVES 2000              /* operations that move cells, at most */

/* ================= the changes of a cell ================= */

typedef struct Past {
    CaPast *p;
    Doc *d;
    Journal j;                  /* the document's, or one opened for this;
                                 * only f and size count */
    CaBook *b;
    FmCell at;                  /* where the cell is */
    u16 look;                   /* how it shows values now */
    u32 from;                   /* where the journal begins to count */
    u32 *move;                  /* offsets of the operations that move cells */
    u16 moves;
    const JrEntry *e;
} Past;

void ca_past_free(CaPast *p)
{
    u16 i;

    if (p == NULL)
        return;
    for (i = 0; i < p->n; i++)
        mem_pfree(p->change[i].text);
    for (i = 0; i < CA_AUTHORS; i++)
        mem_pfree(p->author[i]);
    mem_pfree(p);
}

static int find_journal(Past *t)
{
    Doc *d = t->d;
    i32 end;
    int rc;

    if (d->path[0] == 0 || d->later)
        return GE_NOTFOUND;
    t->j.f = d->j.f;
    if (d->j.f >= 0) {
        rc = jr_write(&d->j);
        t->j.size = d->j.size;
        return rc;
    }
    t->j.f = os_open(d->jpath, OS_RD);
    if (t->j.f < 0)
        return GE_NOTFOUND;
    end = os_seek(t->j.f, 0, OS_SEEK_END);
    t->j.size = end < 0 ? 0 : (u32)end;
    return end < 0 ? (int)end : GE_OK;
}

static int read_from(JrReader *jr, const Past *t, u32 off)
{
    const int rc = jr_rd_open(jr, t->j.f, off, t->j.size);

    jr->r.cap = sizeof doc_iobuf;
    return rc;
}

/* An AUTHOR entry: number, length, name. */
static int note_author(CaPast *p, const JrEntry *e)
{
    const u8 *q = e->data, *end = q + e->n;
    u32 i, len;
    int k = gus_vget(q, end, &i);

    q += k;
    if (k == 0 || (k = gus_vget(q, end, &len)) == 0 || i >= CA_AUTHORS ||
        len != (u32)(end - q - k))
        return GE_OK;
    mem_pfree(p->author[i]);
    p->author[i] = mem_palloc((u16)(len + 1));
    if (p->author[i] == NULL)
        return GE_NOMEM;
    memcpy(p->author[i], q + k, (u16)len);
    p->author[i][len] = 0;
    return GE_OK;
}

static int moves_cells(const u8 *op)
{
    const u8 kind = (u8)(op[0] & ~CO_REV);

    return kind == CO_SHIFT || kind == CO_PERM || kind == CO_SHEET;
}

/* Reads the journal once: authors, and what moves the cells of the sheet. */
static int look_over(Past *t)
{
    JrReader jr;
    JrHead head;
    JrEntry e;
    int rc = jr_rd_open(&jr, t->j.f, 0, t->j.size);
    u16 k = 0;

    if (rc == GE_OK)
        rc = jr_rd_header(&jr, &head);
    if (rc != GE_OK)
        return GE_NOTFOUND;
    t->from = head.len;
    rc = read_from(&jr, t, t->from);
    while (rc == GE_OK) {
        rc = jr_next(&jr, doc_opbuf, &e);
        if (rc == GE_FORMAT) {
            t->from = e.off + 1;
            rc = jr_resync(t->j.f, &t->from, t->j.size);
            if (rc != GE_OK)
                break;                  /* a torn end is no damage */
            t->p->damaged = 1;
            t->moves = 0;
            rc = read_from(&jr, t, t->from);
        } else if (rc == GE_OK && e.kind == JR_AUTHOR) {
            rc = note_author(t->p, &e);
        } else if (rc == GE_OK && e.kind == JR_OP && e.n > 2 &&
                   moves_cells(e.data) && e.data[1] == t->at.sheet) {
            if (t->moves == MOVES) {
                t->from = t->move[MOVES / 2];
                t->p->more = 1;
                t->moves = MOVES / 2;
                memmove(t->move, t->move + MOVES / 2, MOVES / 2 * 4);
            }
            t->move[t->moves++] = e.off;
        }
        if (rc == GE_OK && ++k % 64 == 0 && ca_say != NULL)
            rc = ca_say((u16)(e.end / (t->j.size / 500 + 1)));
    }
    return rc == GE_EOF || rc == GE_NOTFOUND ? GE_OK : rc;
}

/* Where a row (column) comes from, or goes to. 0: it is not there. */
static int shifted(u16 *v, u16 at, u16 n, int del, u16 size)
{
    if (*v < at)
        return 1;
    if (del) {
        if (*v - at < n)
            return 0;
        *v = (u16)(*v - n);
    } else {
        if ((u32)*v + n >= size)
            return 0;
        *v = (u16)(*v + n);
    }
    return 1;
}

/* Follows the cell through an operation, or (back) to where it was before. 0:
 * it was not there. */
static int follow(FmCell *at, const u8 *op, u16 n, int back)
{
    const int rev = ((op[0] & CO_REV) != 0) != back;
    u16 first, count, i, v;

    switch (op[0] & ~CO_REV) {
    case CO_SHIFT:
        if (n < 8)
            break;
        first = gus_get16(op + 4);
        count = gus_get16(op + 6);
        v = op[2] ? at->col : at->row;
        if (!shifted(&v, first, count, (op[3] != 0) != rev,
                     (u16)(op[2] ? FM_COLS : FM_ROWS)))
            return 0;
        if (op[2])
            at->col = (u8)v;
        else
            at->row = v;
        break;
    case CO_PERM:                       /* row i gets that of perm[i] */
        first = gus_get16(op + 2);
        count = n < 8 ? 0 : gus_get16(op + 6);
        if (at->row < first || at->row - first >= count ||
            n < 8 + 2 * (u32)count || at->col < op[4] || at->col > op[5])
            break;
        v = (u16)(at->row - first);
        if (rev) {
            v = gus_get16(op + 8 + 2 * v);
        } else {
            for (i = 0; i < count && gus_get16(op + 8 + 2 * i) != v; i++)
                ;
            v = i;
        }
        at->row = (u16)(first + v);
        break;
    case CO_SHEET:
        /* place, text, place, text: after, before */
        i = (u16)(4 + op[3]);
        if (i >= n)
            break;
        return op[rev ? i : 2] != 255;
    }
    return 1;
}

/* Goes back to where the cell was when the journal began. */
static int go_back(Past *t)
{
    JrReader jr;
    JrEntry e;
    FmCell to = t->at;
    u16 i;
    int rc;

    for (i = t->moves; i > 0; i--) {
        rc = jr_rd_near(&jr, &t->j, t->move[i - 1], t->j.size);
        if (rc == GE_OK)
            rc = jr_next(&jr, doc_opbuf, &e);
        if (rc != GE_OK)
            return rc == GE_EOF ? GE_FORMAT : rc;
        if (!follow(&to, e.data, e.n, 1)) {
            t->from = e.end;            /* it came with this */
            break;
        }
    }
    t->at = to;
    return GE_OK;
}

static void drop_first(CaPast *p)
{
    mem_pfree(p->change[0].text);
    p->n--;
    memmove(p->change, p->change + 1, (u16)(p->n * sizeof p->change[0]));
    p->more = 1;
}

/* A cell in an operation. */
static int seen(void *ctx, const FmCell *at, CaCell *c)
{
    Past *t = ctx;
    CaPast *p = t->p;
    CaChange *q;
    char *const was = ca_room->find_from, *const is = ca_room->find_to;
    u16 n;
    const int rev = (t->e->data[0] & CO_REV) != 0;

    if (at->row != t->at.row || at->col != t->at.col)
        return GE_OK;
    c[0].look = c[1].look = t->look;
    ca_edit_text(t->b, at, &c[rev ^ 1], was);
    ca_edit_text(t->b, at, &c[rev], is);
    if (strcmp(was, is) == 0)
        return GE_OK;                   /* its look alone */
    if (p->n == CA_PAST_MAX)
        drop_first(p);
    q = &p->change[p->n];
    n = (u16)(strlen(was) + 1);
    q->text = mem_palloc((u16)(n + strlen(is) + 1));
    if (q->text == NULL)
        return GE_NOMEM;
    strcpy(q->text, was);
    strcpy(q->text + n, is);
    q->time = t->e->time;
    q->author = (u8)GUS_MIN(t->e->author, 255UL);
    q->undo = (u8)rev;
    p->n++;
    return GE_OK;
}

/* Reads it again, and lists what happens to the cell. */
static int list(Past *t)
{
    JrReader jr;
    JrEntry e;
    int rc = read_from(&jr, t, t->from);
    u16 k = 0;

    t->e = &e;
    while (rc == GE_OK && (rc = jr_next(&jr, doc_opbuf, &e)) == GE_OK) {
        if (e.kind == JR_OP && e.n > 2 && e.data[1] == t->at.sheet) {
            if (moves_cells(e.data)) {
                if (!follow(&t->at, e.data, e.n, 0))
                    break;
            } else if ((e.data[0] & ~CO_REV) == CO_CELLS) {
                rc = ca_op_each(e.data, e.n, seen, t);
                if (rc == GE_VERSION) {
                    t->p->more = 1;
                    rc = GE_OK;
                }
            }
        }
        if (rc == GE_OK && ++k % 64 == 0 && ca_say != NULL)
            rc = ca_say((u16)(500 + e.end / (t->j.size / 500 + 1)));
    }
    t->e = NULL;
    return rc == GE_EOF || rc == GE_FORMAT ? GE_OK : rc;
}

int ca_past_open(CaPast **out, Doc *d, const FmCell *at)
{
    Past *t = mem_pcalloc(sizeof *t);
    CaSheet *s;
    CaCell c;
    int rc = GE_NOMEM;

    *out = NULL;
    if (t == NULL)
        return GE_NOMEM;
    t->j.f = -1;
    t->d = d;
    t->b = doc_model(d);
    t->at = *at;
    s = ca_sheet(t->b, at->sheet);
    (void)ca_st_value(&s->st, at->row, at->col, &c);
    t->look = c.look;
    t->p = mem_pcalloc(sizeof(CaPast));
    t->move = mem_palloc(MOVES * 4);
    if (t->p != NULL && t->move != NULL) {
        rc = find_journal(t);
        if (rc == GE_OK)
            rc = look_over(t);
        if (rc == GE_OK)
            rc = go_back(t);
        if (rc == GE_OK)
            rc = list(t);
        if (t->j.f >= 0 && t->j.f != d->j.f)
            os_close(t->j.f);
    }
    if (rc == GE_OK)
        *out = t->p;
    else
        ca_past_free(t->p);
    mem_pfree(t->move);
    mem_pfree(t);
    return rc;
}

/* ================= two versions ================= */

/* What a cell has, or the text of its look. */
static void text_of(CaBook *b, const FmCell *at, int look, char *buf)
{
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell c;

    buf[0] = 0;
    if (s == NULL || !ca_st_read(&s->st, at->row, at->col, &c))
        return;
    if (look)
        (void)ca_look_text(b, c.look, buf);
    else
        ca_edit_text(b, at, &c, buf);
}

static int differs(CaBook *a, CaBook *b, const FmCell *at, int look)
{
    text_of(a, at, look, ca_room->find_from);
    text_of(b, at, look, ca_room->find_to);
    return strcmp(ca_room->find_from, ca_room->find_to) != 0;
}

/* The next cell that one of them has, at or after *at. */
static int either(CaBook *a, CaBook *b, FmCell *at)
{
    CaSheet *s = ca_sheet(a, at->sheet), *t = ca_sheet(b, at->sheet);
    FmRange all;
    FmCell x = *at, y = *at;
    u8 flags;
    int p, q;

    if (at->row >= FM_ROWS)
        return 0;
    ca_range_set(&all, at->sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    p = s != NULL && ca_st_next(&s->st, &all, &x, CA_ANY, &flags);
    q = t != NULL && ca_st_next(&t->st, &all, &y, CA_ANY, &flags);
    if (!p && !q)
        return 0;
    *at = !q || (p && CA_KEY(x.row, x.col) < CA_KEY(y.row, y.col)) ? x : y;
    return 1;
}

static void step(FmCell *at)
{
    if (++at->col == 0)
        at->row++;
}

int ca_diff(CaBook *a, CaBook *b, CaDiff *d)
{
    FmCell at;
    u16 k = 0;
    int rc;

    d->n = 0;
    d->more = 0;
    memset(&at, 0, sizeof at);
    for (at.sheet = 0; at.sheet < CA_SHEETS; at.sheet++)
        for (at.row = at.col = 0; either(a, b, &at); step(&at)) {
            if (++k % 64 == 0 && ca_say != NULL &&
                (rc = ca_say((u16)(at.row / 9))) != GE_OK)
                return rc;
            if (!differs(a, b, &at, 0))
                continue;
            if (d->n == CA_DIFFS) {
                d->more = 1;
                return GE_OK;
            }
            d->at[d->n++] = at;
        }
    return GE_OK;
}

/* ---- going back ---- */

static void morph_sheets(CaEdit *e, CaBook *old)
{
    char name[FM_NAME_MAX + 1];
    CaSheet *s, *t;
    int i, is;

    for (i = 0; i < CA_SHEETS; i++)
        if (e->b->sheet[i] != NULL && old->sheet[i] == NULL &&
            e->b->nsheets > 1)
            ca_set_sheet(e, (u8)i, NULL, -1);
    for (i = 0; i < old->nsheets && e->rc == GE_OK; i++) {
        s = ca_sheet(old, old->order[i]);
        t = ca_sheet(e->b, old->order[i]);
        /* Another one that has the name gets one that nobody has. */
        is = ca_sheet_find(e->b, s->name, (u16)strlen(s->name));
        if (is >= 0 && is != old->order[i]) {
            gus_fmt(name, sizeof name, "%u %u", (unsigned)is, (unsigned)i);
            ca_set_sheet(e, (u8)is, name, ca_sheet_place(e->b, (u8)is));
        }
        if (t == NULL || strcmp(t->name, s->name) != 0 ||
            ca_sheet_place(e->b, old->order[i]) != i)
            ca_set_sheet(e, old->order[i], s->name, i);
    }
    for (i = 0; i < CA_SHEETS; i++)
        if (e->b->sheet[i] != NULL && old->sheet[i] == NULL)
            ca_set_sheet(e, (u8)i, NULL, -1);
}

static void morph_names(CaEdit *e, CaBook *old)
{
    const CaName *n;
    u16 i;
    int id;

    for (i = 0; i < e->b->nnames; i++) {
        n = ca_name(e->b, i);
        id = ca_name_find(old, n->name, (u16)strlen(n->name));
        if (n->set && (id < 0 || !ca_name(old, (u16)id)->set))
            ca_set_name(e, i, NULL, NULL);
    }
    for (i = 0; i < old->nnames; i++) {
        n = ca_name(old, i);
        if (!n->set)
            continue;
        id = ca_name_find(e->b, n->name, (u16)strlen(n->name));
        ca_set_name(e, id < 0 ? ca_name_free_id(e->b) : (u16)id, n->name, &n->r);
    }
}

/* The number that a look of `old` has in the workbook, or an error. */
static int look_in(CaBook *b, CaBook *old, u16 look)
{
    char *const buf = ca_room->find_text;

    return ca_look(b, buf, ca_look_text(old, look, buf));
}

static void morph_cell(CaEdit *e, CaBook *old, const FmCell *at)
{
    char *const src = ca_room->find_from;
    CaCell c;
    int look, rc;

    (void)ca_st_read(&ca_sheet(old, at->sheet)->st, at->row, at->col, &c);
    look = look_in(e->b, old, c.look);
    if (look < 0) {
        e->rc = look;
        return;
    }
    c.look = (u16)look;
    if (c.flags & CE_FORMULA) {         /* names and sheets by their text */
        rc = fm_source(&old->host, at, c.code, c.clen, src);
        if (rc == GE_OK)
            rc = fm_compile(&e->b->host, at, src, ca_room->rule_code, &c.clen,
                            NULL);
        if (rc != GE_OK) {
            e->rc = rc;
            return;
        }
        c.code = ca_room->rule_code;
        c.v.type = FMV_EMPTY;
    }
    ca_put(e, at, &c);
}

static void morph_props(CaEdit *e, CaBook *old)
{
    const CaProp *p;
    const char *v;
    int again;

    do {                                /* the list changes */
        again = 0;
        for (p = e->b->props; p != NULL && !again; p = p->next)
            if (p->key[0] && ca_prop(old, p->sheet, p->key) == NULL) {
                ca_set_prop(e, p->sheet, p->key, NULL);
                again = 1;
            }
    } while (again && e->rc == GE_OK);
    for (p = old->props; p != NULL && e->rc == GE_OK; p = p->next) {
        v = p->key[0] ? ca_prop(e->b, p->sheet, p->key) : p->value;
        if (v == NULL || strcmp(v, p->value) != 0)
            ca_set_prop(e, p->sheet, p->key, p->value);
    }
}

int ca_morph(Doc *live, Doc *was)
{
    CaBook *old = doc_model(was), *b = doc_model(live);
    CaEdit e;
    CaCol c;
    FmCell at;
    u16 i, k = 0;
    int look;

    ca_compile_all(old);
    ca_begin(&e, live);
    e.force = 1;
    e.done = 1;                         /* one step with the others */
    morph_sheets(&e, old);
    morph_names(&e, old);
    for (at.sheet = 0; at.sheet < CA_SHEETS && e.rc == GE_OK; at.sheet++) {
        if (old->sheet[at.sheet] == NULL)
            continue;
        for (i = 0; i < FM_COLS && e.rc == GE_OK; i++) {
            ca_col_get(old->sheet[at.sheet], i, &c);
            look = look_in(b, old, c.look);
            if (look < 0)
                e.rc = look;
            c.look = (u16)look;
            ca_col(&e, at.sheet, i, &c);
        }
        for (at.row = at.col = 0; e.rc == GE_OK && either(b, old, &at);
             step(&at)) {
            if (differs(b, old, &at, 0) || differs(b, old, &at, 1))
                morph_cell(&e, old, &at);
            if (++k % 64 == 0 && ca_say != NULL && e.rc == GE_OK)
                e.rc = ca_say((u16)(at.row / 9));
        }
    }
    morph_props(&e, old);
    ca_flush(&e);
    mem_pfree(e.buf);
    return e.rc;                        /* doc_restore takes back the rest */
}
