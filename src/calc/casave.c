/* casave.c -- writing the .gc format (docs/formats/gc.md), at once or in
 * slices between two keys.
 *
 * Cells are written in groups of some lines: first a line for the program,
 * which has all that is in them in a form that needs no working out, then the
 * lines for people. A checksum over both tells whether somebody has edited
 * them, and goes on from one group to the next. */
#include "ca_int.h"
#include "caop.h"
#include "cafile.h"
#include "gustui.h"

#if defined(__GNUC__) && defined(__m68k__)
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc")          /* see fmnum.c */
#endif

#define GROUP 20                /* cells */
#define CELLS_IDLE 7            /* a slice between two keys */
#define LINE_ENOUGH 800U        /* and so many bytes of their lines */
#define LINE_ONE (8U + FM_SRC_MAX + 8U + 4U * FM_TEXT_MAX + 8U)
#define DATA_ENOUGH 500U
#define DATA_ONE (32U + 3U * (FM_CODE_MAX / 2U) + 8U)
#define ROWS_TEXT 6

/* Where a save is: in the memory of the document service. */
typedef struct Save {
    u32 sum;                    /* of the groups so far */
    u32 cells;                  /* so many are written */
    u16 row;                    /* the next cell, or the next look, name */
    u8 col;
    u8 stage;                   /* S_* */
    u8 place;                   /* of the sheet in the order */
    u8 crlf;
    u8 now;                     /* in one go: values as they are */
    u8 good;                    /* values are right, as far as is known */
    u16 nlooks;
} Save;

enum { S_HEAD, S_LOOKS, S_NAMES, S_SHEET, S_CELLS, S_DONE };

struct CaOut {
    CaBack back[CA_BACKS];      /* what the reader remembers, too */
    char line[LINE_ENOUGH + LINE_ONE];
    char data[DATA_ENOUGH + DATA_ONE];
    char text[FM_TEXT_MAX + 1];
    char row_text[ROWS_TEXT];   /* of the row before: usually the same */
    u16 row_is, row_len;
    u16 ncells, nline, ndata;   /* the group that is begun: so many, */
    FmCell last;                /* the last of them */
    u8 first;                   /* and the column where its row begins */
};

void ca_save_end(CaBook *b)
{
    mem_pfree(b->out);
    b->out = NULL;
}

/* ---- digits ---- */

#define PUT(d, v) (*(d)++ = (char)(CA_DIGIT + (v)))

/* 16 bits as three digits. */
static char *put_word(char *d, u16 v)
{
    PUT(d, v >> 12);
    PUT(d, (v >> 6) & 63);
    PUT(d, v & 63);
    return d;
}

static char *put_bytes(char *d, const u8 *p, u16 n)
{
    for (; n > 1; n = (u16)(n - 2), p += 2)
        d = put_word(d, (u16)((u16)p[0] << 8 | p[1]));
    return n ? put_word(d, (u16)((u16)p[0] << 8)) : d;
}

/* Small numbers have one digit; larger ones say how many follow. */
static char *put_int(char *d, i32 i)
{
    u32 v = i < 0 ? 0UL - (u32)i : (u32)i;
    u16 w;
    u8 n;

    if (v < 32 && i >= 0) {
        PUT(d, v);
        return d;
    }
    n = (u8)(v < 64 ? 1 : v < 4096 ? 2 : v < 0x40000UL ? 3
             : v < 0x1000000UL ? 4 : v < 0x40000000UL ? 5 : 6);
    PUT(d, 32 + (i < 0 ? 8 : 0) + n);
    if (n > 4) {
        if (n == 6)
            PUT(d, v >> 30);
        PUT(d, (v >> 24) & 63);
        n = 4;
    }
    if (n > 2) {
        if (n == 4)
            PUT(d, (v >> 18) & 63);
        PUT(d, (v >> 12) & 63);
        n = 2;
    }
    w = (u16)v;
    if (n == 2)
        PUT(d, (w >> 6) & 63);
    PUT(d, w & 63);
    return d;
}

/* ---- lines ---- */

/* A text; what would break the line is written as an escape. */
static char *put_text(char *t, const char *s, u16 n)
{
    u8 c;

    *t++ = '"';
    for (; n--; s++) {
        c = (u8)*s;
        if (c >= ' ' && c != '\\') {
            *t++ = (char)c;
            continue;
        }
        *t++ = '\\';
        if (c == '\\')
            *t++ = '\\';
        else if (c == '\t')
            *t++ = 't';
        else if (c == '\n')
            *t++ = 'n';
        else
            t += gus_fmt(t, 4, "x%02x", (unsigned)c);
    }
    return t;
}

/* result: of a formula. 15 digits of it do: it is there for people, and until
 * it is calculated again if somebody edits the file. */
static char *put_value(char *t, const FmVal *v, int result)
{
    const char *s;

    switch (v->type) {
    case FMV_INT:
        return t + (v->u.i >= 0 ? fm_utext((u32)v->u.i, t)
                                : gus_itoa(v->u.i, t));
    case FMV_NUM:
        return t + (result ? fm_general(&v->u.n, 0, t)
                           : (u16)fm_num_text(&v->u.n, t));
    case FMV_BOOL:
        s = v->err ? "TRUE" : "FALSE";
        break;
    case FMV_ERR:
        s = fm_err_text(v->err);
        break;
    case FMV_TEXT:
        return put_text(t, v->u.t, v->len);
    default:
        return t;
    }
    while (*s)
        *t++ = *s++;
    return t;
}

static char *put_eol(char *t, const Save *s)
{
    if (s->crlf)
        *t++ = '\r';
    *t++ = '\n';
    return t;
}

/* ---- groups of cells ---- */

/* The value of a cell for the program. Where a text is said by its place
 * behind the first line. */
static char *data_value(char *d, const FmVal *v, u16 from, u16 to)
{
    switch (v->type) {
    case FMV_INT:
        return put_int(d, v->u.i);
    case FMV_NUM:
        d = put_word(d, (u16)(v->u.n.hi >> 16));
        d = put_word(d, (u16)v->u.n.hi);
        d = put_word(d, (u16)(v->u.n.lo >> 16));
        return put_word(d, (u16)v->u.n.lo);
    case FMV_BOOL:
    case FMV_ERR:
        PUT(d, v->err);
        return d;
    case FMV_TEXT:
        d = put_word(d, from);
        return put_word(d, (u16)(v->len |
                                 (to - from > v->len ? CA_ESCAPED : 0)));
    }
    return d;
}

static char *data_code(char *d, CaBack *back, const CaCell *c)
{
    if (back->clen == c->clen && memcmp(back->code, c->code, c->clen) == 0) {
        PUT(d, 0);
        return d;
    }
    if (c->clen <= CA_BACK_CODE) {
        PUT(d, c->clen);
        back->clen = (u8)c->clen;
        memcpy(back->code, c->code, c->clen);
    } else {
        PUT(d, CA_CODE_LONG);
        d = put_word(d, c->clen);
        back->clen = 0;
    }
    return put_bytes(d, c->code, c->clen);
}

/* One cell into the buffers. Returns GE_OK or an error. */
static int put_cell(CaBook *b, const Save *s, const FmCell *at, CaCell *c,
                    char **line, char **data, FmCell *last, u8 *first)
{
    struct CaOut *o = b->out;
    CaBack *back = &o->back[at->col & (CA_BACKS - 1)];
    const u8 formula = c->flags & CE_CODE;
    char *t = *line, *d = *data, *from = t, *text, *src;
    u16 i;
    u8 tag = (u8)(c->v.type | (formula ? CA_T_CODE : 0));
    int rc;

    if (formula && !s->now)
        (void)ca_keep_get(b, at, &c->v, o->text);
    tag = (u8)(c->v.type | (formula ? CA_T_CODE : 0));
    /* for people */
    if (at->row + 1U != o->row_is) {
        o->row_is = (u16)(at->row + 1U);
        o->row_len = (u16)fm_utext(o->row_is, o->row_text);
    }
    t += fm_col_name(at->col, t);
    for (i = 0; i < o->row_len; i++)
        *t++ = o->row_text[i];
    *t++ = '\t';
    src = t;
    if (c->flags & CE_FORMULA) {
        rc = fm_source(&b->host, at, c->code, c->clen, t);
        if (rc)
            return rc;
        t += strlen(t);
    } else if (formula) {
        memcpy(t, c->code, c->clen);
        t += c->clen;
    }
    if (!formula) {
        from = t;
        t = put_value(t, &c->v, 0);
    }
    text = t;
    if (c->look || formula)
        *t++ = '\t';
    if (c->look)
        t += fm_utext(c->look, t);
    if (formula && c->v.type != FMV_EMPTY) {
        *t++ = '\t';
        from = t;
        text = t = put_value(t, &c->v, 1);
    } else if (formula && !c->look) {
        t--;
    }
    t = put_eol(t, s);
    *line = t;
    /* for the program */
    if (at->row == last->row && at->col > last->col &&
        at->col - last->col < 62)
        i = (u16)(at->col - last->col);
    else
        i = (u16)(at->row == last->row + 1U && at->col == *first ? 63 : 0);
    if (i != 1)
        tag |= CA_T_PLACE;
    if (c->look != back->look)
        tag |= CA_T_LOOK;
    PUT(d, tag);
    if (i != 1) {
        PUT(d, i);
        if (i == 0) {
            d = put_word(d, at->row);
            d = put_word(d, at->col);
        }
        if (i == 0 || i == 63)
            *first = at->col;
    }
    *last = *at;
    if (tag & CA_T_LOOK) {
        d = put_word(d, c->look);
        back->look = c->look;
    }
    d = data_value(d, &c->v, (u16)(from - o->line + 1),
                   (u16)(text - o->line));
    if (c->flags & CE_FORMULA) {
        d = data_code(d, back, c);
    } else if (formula) {           /* not compiled: it is in the line */
        PUT(d, CA_SRC_THERE);
        d = put_word(d, (u16)(src - o->line));
        d = put_word(d, c->clen);
    }
    *data = d;
    return GE_OK;
}

/* Writes the group in the buffers. */
static void end_group(struct CaOut *o, Save *s, IoWr *w)
{
    GusSum sum;
    char *data = o->data + o->ndata, head[18], *h;
    u16 n;

    if ((o->ndata + 1U + s->crlf) & 1)
        *data++ = ' ';
    data = put_eol(data, s);
    n = (u16)(data - o->data);
    /* The checksum is fast from even addresses on. In a buffer of the reader
     * a byte is at one if it is at an even place of the file. */
    head[0] = '%';
    head[1] = 'm';
    head[2] = ' ';
    h = put_word(head + 3, (u16)(n + o->nline));
    h = put_word(h, n);
    gus_sum_begin(&sum);
    gus_sum_add(&sum, (const u8 *)o->data, n);
    gus_sum_add(&sum, (const u8 *)o->line, o->nline);
    gus_sum_end(&sum);
    s->sum += sum.a + sum.b;
    h = put_word(h, (u16)(s->sum >> 16));
    h = put_word(h, (u16)s->sum);
    if (((u16)io_wr_tell(w) + (u16)(h - head)) & 1)
        *h++ = ' ';
    io_write(w, head, (u16)(h - head));
    io_write(w, o->data, n);
    io_write(w, o->line, o->nline);
    o->ncells = o->nline = o->ndata = 0;
}

/* Puts the next cells of the sheet into the group, at most so many, or writes
 * it if it is full. GE_BUSY: that was not the last of the sheet. */
static int put_cells(CaBook *b, Save *s, u8 id, IoWr *w, u16 most)
{
    struct CaOut *o = b->out;
    CaWalk walk;
    FmCell at;
    CaCell c;
    char *line = o->line + o->nline, *data = o->data + o->ndata;
    u16 col, n = 0;
    int rc = GE_OK;

    if (o->ncells == 0) {
        o->last.row = FM_ROWS;      /* the first one says where it is */
        o->last.col = 0;
        o->first = 0;
    }
    at.sheet = id;
    ca_walk_at(&walk, &b->sheet[id]->st, s->row, s->col);
    while (rc == GE_OK && n < most && o->ncells + n < GROUP &&
           line < o->line + LINE_ENOUGH && data < o->data + DATA_ENOUGH &&
           s->row < FM_ROWS && ca_walk(&walk, &at.row, &col, &c)) {
        at.col = (u8)col;
        rc = put_cell(b, s, &at, &c, &line, &data, &o->last, &o->first);
        n++;
    }
    ca_walk_end(&walk);
    if (rc)
        return rc;
    o->nline = (u16)(line - o->line);
    o->ndata = (u16)(data - o->data);
    o->ncells = (u16)(o->ncells + n);
    if (n) {
        s->cells += n;
        s->col = (u8)(at.col + 1);
        s->row = (u16)(at.row + (s->col == 0));
        if (n == most)
            return GE_BUSY;
    }
    if (o->ncells) {                /* full, or there are no more */
        end_group(o, s, w);
        return GE_BUSY;
    }
    return GE_OK;
}

/* ---- the rest ---- */

static void put_props(const CaBook *b, u8 sheet, IoWr *w, const char *eol)
{
    const CaProp *p;

    for (p = b->props; p; p = p->next)
        if (p->sheet == sheet) {
            if (p->key[0]) {
                io_putc(w, '%');
                io_puts(w, p->key);
                io_putc(w, ' ');
            }
            io_puts(w, p->value);
            io_puts(w, eol);
        }
}

static void put_look(CaBook *b, u16 i, IoWr *w, const char *eol)
{
    if (!ca_look_get(b, i)->used)
        return;
    (void)ca_look_text(b, i, b->out->line);
    io_printf(w, "%%look %u ", (unsigned)i);
    io_puts(w, b->out->line);
    io_puts(w, eol);
}

static void put_name(CaBook *b, u16 i, IoWr *w, const char *eol)
{
    const CaName *n = ca_name(b, i);

    if (!n->name[0])
        return;
    io_printf(w, "%%name %u %s", (unsigned)i, n->name);
    if (n->set) {
        io_printf(w, " %u ", (unsigned)n->r.sheet);
        (void)ca_range_text(b, &n->r, 0, 0, b->out->line, FM_SRC_MAX);
        io_puts(w, b->out->line);
    }
    io_puts(w, eol);
}

static void put_sheet(CaBook *b, u8 id, IoWr *w, const char *eol)
{
    CaSheet *s = b->sheet[id];
    CaCol col;
    char name[4];
    u16 i;

    io_printf(w, "%%sheet %u ", (unsigned)id);
    io_puts(w, s->name);
    io_puts(w, eol);
    for (i = 0; i < FM_COLS && s->cols; i++) {
        ca_col_get(s, i, &col);
        if (col.width || col.look) {
            fm_col_name(i, name);
            io_printf(w, "%%col %s %u %u", name, (unsigned)col.width,
                      (unsigned)col.look);
            io_puts(w, eol);
        }
    }
    put_props(b, id, w, eol);
}

static int one_part(CaBook *b, Save *s, IoWr *w, u16 most)
{
    const char *eol = s->crlf ? "\r\n" : "\n";
    u16 n;
    int rc;

    switch (s->stage) {
    case S_HEAD:
        io_puts(w, "%gus calc 1");
        io_puts(w, eol);
        io_printf(w, "%%rev %lu", (unsigned long)b->rev);
        io_puts(w, eol);
        io_printf(w, "%%code %u", (unsigned)fm_code_version());
        io_puts(w, eol);
        put_props(b, CA_BOOK, w, eol);
        s->stage = S_LOOKS;
        s->row = 1;
        break;
    case S_LOOKS:
        for (n = 0; n < 16 && s->row < s->nlooks; n++)
            put_look(b, s->row++, w, eol);
        if (n == 0) {
            s->stage = S_NAMES;
            s->row = 0;
        }
        break;
    case S_NAMES:
        for (n = 0; n < 16 && s->row < b->nnames; n++)
            put_name(b, s->row++, w, eol);
        if (n == 0)
            s->stage = S_SHEET;
        break;
    case S_SHEET:
        if (s->place == b->nsheets) {
            if (s->good && (s->now || (b->keep && !b->keep->lost))) {
                io_printf(w, "%%check %u", (unsigned)CA_CHECK(s->sum));
                if (b->lite) {
                    io_putc(w, ' ');
                    io_puts(w, fm_err_text(FME_LITE));
                }
                io_puts(w, eol);
            }
            s->stage = S_DONE;
            return GE_OK;
        }
        put_sheet(b, b->order[s->place], w, eol);
        s->stage = S_CELLS;
        s->row = 0;
        s->col = 0;
        break;
    case S_CELLS:
        rc = put_cells(b, s, b->order[s->place], w, most);
        if (rc != GE_OK)
            return rc;
        s->stage = S_SHEET;
        s->place++;
        break;
    default:
        return GE_OK;
    }
    return GE_BUSY;
}

static void begin(CaBook *b, Save *s, int crlf)
{
    memset(s, 0, sizeof *s);
    s->crlf = (u8)(crlf || b->crlf);
    s->nlooks = b->nlooks;
}

static int out_new(CaBook *b)
{
    ca_save_end(b);
    b->out = (struct CaOut *)mem_pcalloc(sizeof(struct CaOut));
    return b->out ? GE_OK : GE_NOMEM;
}

/* ---- in slices ---- */

static void steps_begin(void *model, void *state, int crlf)
{
    CaBook *b = model;
    Save *s = state;

    begin(b, s, crlf);
    s->good = 1;
    if (b->keep == NULL) {
        /* The values are of now. If operations have been undone to begin,
         * they are not those of the cells. */
        s->good = (u8)(ca_keep_start(b) == GE_OK && b->away == 0);
    }
    (void)out_new(b);
}

static int steps_step(void *model, void *state, IoWr *w, u16 bytes)
{
    CaBook *b = model;
    const u32 to = io_wr_tell(w) + bytes;
    int rc;

    if (b->out == NULL)
        return GE_NOMEM;
    /* A slice of the idle time has some cells: they are what takes time. */
    do
        rc = one_part(b, state, w, (u16)(bytes > 4096 ? GROUP : CELLS_IDLE));
    while (rc == GE_BUSY && bytes > 4096 && io_wr_tell(w) < to);
    return rc;
}

static void steps_end(void *model, void *state, int done)
{
    (void)state;
    (void)done;
    ca_keep_end(model);
    ca_save_end(model);
}

const DocSteps ca_gc_steps = { steps_begin, steps_step, steps_end };

/* ---- in one go ---- */

int ca_gc_save(void *model, IoWr *w, int crlf)
{
    CaBook *b = model;
    struct CaOut *was = b->out;     /* a save in slices may be under way */
    Save s;
    u32 all = 1;
    u16 i, n = 0;
    int rc;

    begin(b, &s, crlf);
    s.now = 1;
    s.good = (u8)(!ca_calc_pending(b) && !b->full);
    for (i = 0; i < CA_SHEETS; i++)
        if (b->sheet[i])
            all += b->sheet[i]->st.cells;
    b->out = NULL;
    rc = out_new(b);
    while (rc == GE_OK && (rc = one_part(b, &s, w, GROUP)) == GE_BUSY) {
        rc = GE_OK;
        /* None of the cells is locked: the window may be painted. If the user
         * gives up, the old file stays as it is. */
        if (++n % 8 == 0)
            rc = tui_progress_update((u16)(all < 60000UL
                     ? s.cells * 1000 / all : s.cells / (all / 1000)));
    }
    ca_save_end(b);
    b->out = was;
    return rc ? rc : io_wr_err(w);
}
