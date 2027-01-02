/* cafile.c -- reading the .gc format (docs/formats/gc.md).
 *
 * A line has either a property or a cell. In front of some lines with cells
 * there is one for the program, which has the same in a form that needs no
 * working out: the bits of numbers, the byte code of formulas. A checksum
 * over all of them tells whether somebody has edited the lines; then, or if
 * the code is of another version of the formula core, they are read as they
 * stand. */
#ifdef __GNUC__
/* As in txgw.c: opening is measured. */
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc", "no-tree-coalesce-vars")
/* Has registers of its own, and addresses in them. */
#define APART __attribute__((noinline, noclone))
#else
#define APART
#endif
#include "ca_int.h"
#include "caop.h"
#include "cafile.h"

#define LINE_MAX_ 3000          /* bytes of a line with its end */
#define GROUP_MAX 4000          /* of a group: two buffers of casave.c */
#define SPARE 48                /* bytes that may be looked at behind it */

/* ================= reading ================= */

typedef struct Loader {
    IoRd *r;
    CaBook *b;
    CaSheet *s;                 /* lines are of this sheet; NULL: the book */
    CaAdd add;                  /* its cells */
    u8 id;
    u8 code_ok;                 /* byte code is of this version */
    u8 broken;                  /* a group was not as it was written */
    u8 edited;                  /* there are cells outside of groups */
    u8 checked;                 /* %check was right */
    u32 sum;                    /* of the groups so far */
    const u8 *end;              /* behind the last line end in the buffer */
    const u8 *sub, *sub_end;    /* lines that are in `line`, or NULL */
    u16 nlooks;
    u16 *looks;                 /* numbers in the file to ours */
    CaBack *back;               /* [CA_BACKS]; the looks are ours */
} Loader;

static Loader ld;               /* one file is read at a time */
static u8 *line;                /* GROUP_MAX + SPARE */
static char *one_line;          /* LINE_MAX_ + 1 */
#define text_buf (ca_room->file_text)
#define code_buf (ca_room->file_code)

/* The next line, with a control character at its end. NULL: none, or an
 * error in *rc. */
static const u8 *next_line(Loader *l, int *rc)
{
    IoRd *r = l->r;
    const u8 *p, *q;
    u16 n = 0, k;

    *rc = GE_OK;
    if (l->sub) {                   /* a group that is in `line` */
        for (p = q = l->sub; q < l->sub_end && *q != '\n'; q++)
            ;
        if (q < l->sub_end)
            return p;
        n = (u16)(q - p);
        memmove(line, p, n);        /* its last line goes on in the buffer */
        l->sub = NULL;
    }
    p = r->data + r->pos;
    if (n == 0 && r->pos < r->len && p < l->end)
        return p;
    /* It goes on in the next piece of the file, or the piece is a new one. */
    for (;;) {
        if (io_peek(r) < 0) {
            *rc = io_rd_err(r);
            if (n == 0 || *rc)
                return NULL;
            line[n++] = '\n';
            l->end = NULL;
            return line;
        }
        p = r->data + r->pos;
        k = (u16)(r->len - r->pos);
        if (n == 0) {
            q = r->data + r->len;
            while (q > p && q[-1] != '\n')
                q--;
            l->end = q;
            if (q > p)
                return p;
        } else {
            for (q = p; q < p + k && *q != '\n'; q++)
                ;
            if (q < p + k)
                k = (u16)(q + 1 - p);
        }
        if (n + k > LINE_MAX_) {
            *rc = GE_FORMAT;
            return NULL;
        }
        memcpy(line + n, p, k);
        n = (u16)(n + k);
        r->pos = (u16)(r->pos + k);
        l->end = NULL;              /* to be found in the next piece */
        if (line[n - 1] == '\n')
            return line;
    }
}

/* The line at p is done with; q points somewhere into it. */
static void end_line(Loader *l, const u8 *q)
{
    IoRd *r = l->r;

    if (l->sub == NULL && l->end == NULL)
        return;                 /* it is in `line`, taken out already */
    while (*q != '\n')
        q++;
    if (l->sub)
        l->sub = q + 1;
    else
        r->pos = (u16)(q + 1 - r->data);
}

static const u8 *read_num(const u8 *p, u16 *v)
{
    u16 n = 0;

    while ((u8)(*p - '0') < 10)
        n = (u16)(n * 10 + (*p++ - '0'));
    *v = n;
    return p;
}

/* Takes out what stands for other characters in a text, up to a control
 * character. Returns its end, or NULL. */
static const u8 *read_text(const u8 *p, CaCell *c)
{
    u16 n = 0;
    u8 ch;
    int i;

    for (; (ch = *p) >= ' '; p++) {
        if (ch == '\\') {
            ch = *++p;
            if (ch < ' ')
                return NULL;
            if (ch == 'x') {
                for (i = 0, ch = 0; i < 2; i++) {
                    if (!gus_isxdigit(*++p))
                        return NULL;
                    ch = (u8)(ch << 4 | (*p <= '9' ? *p - '0'
                                         : (*p | 32) - 'a' + 10));
                }
            } else if (ch == 't') {
                ch = '\t';
            } else if (ch == 'n') {
                ch = '\n';
            }
        }
        if (n == FM_TEXT_MAX)
            return NULL;
        text_buf[n++] = (char)ch;
    }
    c->v.type = FMV_TEXT;
    c->v.u.t = text_buf;
    c->v.len = n;
    return p;
}

/* Reads a value as a person writes it. Returns the end of the field, or NULL
 * if it is none. */
static const u8 *read_value(const u8 *p, CaCell *c)
{
    const u8 *s = p;
    FmNum x;
    u16 n;
    int i;

    if (*p == '"')
        return read_text(p + 1, c);
    while (*p >= ' ')
        p++;
    n = (u16)(p - s);
    if (n == 4 && memcmp(s, "TRUE", 4) == 0) {
        c->v.type = FMV_BOOL;
        c->v.err = 1;
        return p;
    }
    if (n == 5 && memcmp(s, "FALSE", 5) == 0) {
        c->v.type = FMV_BOOL;
        return p;
    }
    if (*s == '#') {
        for (i = 1; i < FME_COUNT_; i++)
            if (strlen(fm_err_text(i)) == n &&
                memcmp(fm_err_text(i), s, n) == 0) {
                c->v.type = FMV_ERR;
                c->v.err = (u8)i;
                return p;
            }
        return NULL;
    }
    if (n == 0 || fm_num_parse((const char *)s, n, &x) != (int)n)
        return NULL;
    fm_val_set(&c->v, &x);
    return p;
}

/* A line that is not understood goes with the sheet or the book as it is. */
static int keep_line(Loader *l, const u8 *p)
{
    char *const buf = one_line;
    u16 n = 0;

    while (p[n] != '\n' && !(p[n] == '\r' && p[n + 1] == '\n'))
        n++;
    memcpy(buf, p, n);
    buf[n] = 0;
    return ca_prop_set(l->b, l->s ? l->id : CA_BOOK, "", buf);
}

/* A look that a cell or a column has. */
static void use_look(Loader *l, u16 look)
{
    if (look)
        l->b->look[look >> 6][look & 63].used = 1;
}

/* A formula that is not compiled. */
static void to_do(Loader *l, u16 row, u16 col)
{
    FmCell at;
    FmRange r;

    at.sheet = l->id;
    at.row = row;
    at.col = (u8)col;
    ca_range_set(&r, l->id, row, col, row, col);
    ca_pend(l->b, &r);
    ca_source_seen(l->b, &at);
}

/* A cell as a person sees it: address, content, look, value. A formula is
 * compiled later. */
static int read_cell(Loader *l, const u8 *line_at)
{
    const u8 *p = line_at, *src = NULL;
    CaCell c;
    u16 row, col, look, src_len = 0, ch;
    int rc;

    memset(&c, 0, sizeof c);
    col = (u16)(*p++ - 'A');
    if ((u8)(*p - 'A') < 26)
        col = (u16)((col + 1) * 26 + (*p++ - 'A'));
    for (row = 0; (ch = (u16)(*p - '0')) < 10; p++)
        row = (u16)(row * 10 + ch);
    if (*p != '\t' || row == 0 || row > FM_ROWS || col >= FM_COLS)
        return keep_line(l, line_at);
    row--;
    p++;
    if (*p == '=') {
        src = p;
        while (*p >= ' ')
            p++;
        src_len = (u16)(p - src);
        if (src_len >= FM_SRC_MAX)
            return keep_line(l, line_at);
    } else if (*p >= ' ') {
        p = read_value(p, &c);
        if (!p)
            return keep_line(l, line_at);
    }
    if (*p == '\t') {
        p++;
        if (*p >= '0') {
            p = read_num(p, &look);
            if (look < l->nlooks)
                c.look = l->looks[look];
        }
    }
    if (*p == '\t' && p[1] >= ' ' &&    /* the last value of a formula */
        (!src || !(p = read_value(p + 1, &c))))
        return keep_line(l, line_at);
    if (src) {
        c.flags = CE_SOURCE | CE_STALE;
        c.code = src;
        c.clen = src_len;
    }
    l->edited = 1;
    use_look(l, c.look);
    rc = ca_add(&l->add, row, col, &c);
    if (src)
        to_do(l, row, col);
    return rc;
}

/* ---- groups of cells ---- */

/* 16 bits from three digits: what the digits are above their values is the
 * same number for all. */
#define WORD(p) ((u16)((u16)((u16)((u16)((u16)(p)[0] << 6) + (p)[1]) << 6) + \
                       (p)[2] - 3120U))
#define DIGIT(p) ((u8)((p)[0] - CA_DIGIT))

/* The code at p into the memory of the column, or code_buf. Returns where it
 * is; *p moves behind it. */
static const u8 *take_code(const u8 **at, const u8 *end, CaBack *back,
                           u16 *len)
{
    const u8 *p = *at;
    u16 n = DIGIT(p), w;
    u8 *to = back->code;
    i16 k;

    p++;
    if (n == 0) {
        *len = back->clen;
        *at = p;
        return to;
    }
    back->clen = (u8)n;
    if (n > CA_BACK_CODE) {
        if (n != CA_CODE_LONG)
            return NULL;
        n = WORD(p);
        p += 3;
        back->clen = 0;
        to = code_buf;
        if (n == 0 || n > FM_CODE_MAX)
            return NULL;
    }
    *len = n;
    k = (i16)((n + 1) >> 1);
    if (end - p < 3 * k)
        return NULL;
    do {
        w = WORD(p);
        p += 3;
        *to++ = (u8)(w >> 8);
        *to++ = (u8)w;
    } while (--k);
    *at = p;
    return to - ((n + 1) & ~1U);
}

/* n > 0 bytes, where a call of memcpy costs more than it does. */
static APART void copy_code(u8 *to, const u8 *from, i16 n)
{
    n--;
    do
        *to++ = *from++;                /* dbra: the 68010 is fast at this */
    while (--n != -1);
}

/* The usual cells: numbers with the look of the cell above, each at the right
 * of the one before or below the first of its row, and formulas like the one
 * above. They go directly to the end of the block, as ca_add does it. *at is
 * the key of the last cell. Returns where the first other cell begins. */
static APART const u8 *take_usual(CaAdd *a, const CaBack *backs, const u8 *p,
                                  const u8 *end, u32 *at, u16 first)
{
    CaEnt *e = a->e;
    const CaBack *back;
    const u8 *q, *from;
    u8 *to;
    u32 key = *at, k, hi, lo, cols = 0;
    u16 room = a->room, n = 0, formulas = 0, clen, w;
    i16 i;
    u8 tag, d;

    if (!a->h || (key | 255) != a->last)
        return p;
    for (; p < end; p = q) {
        q = p;
        tag = DIGIT(q);
        q++;
        k = key + 0x100;
        if (tag & CA_T_PLACE) {
            if (DIGIT(q) != 63)
                break;
            q++;
            k = (key & 0xFFFF0000UL) + 0x10000UL + first;
            if (k >= CA_KEY(FM_ROWS, 0))
                break;
        } else if ((u16)k < 0x100) {
            break;
        }
        if (room < sizeof(CaEnt) + CA_VAR + CA_BACK_CODE)
            break;
        lo = 0;
        d = (u8)(tag & (7 | CA_T_LOOK));
        if (d == FMV_INT) {
            hi = DIGIT(q);
            q++;
            if (hi >= 32) {
                d = (u8)hi;
                hi = 0;
                for (i = (i16)(d & 7); i > 0; i--) {
                    hi = (hi << 6) + DIGIT(q);
                    q++;
                }
                if (d & 8)
                    hi = 0UL - hi;
            }
        } else if (d == FMV_NUM) {
            w = WORD(q);
            hi = (u32)w << 16 | WORD(q + 3);
            w = WORD(q + 6);
            lo = (u32)w << 16 | WORD(q + 9);
            q += 12;
        } else {
            break;
        }
        back = backs + ((u16)k >> 8 & (CA_BACKS - 1));
        clen = 0;
        if (tag & CA_T_CODE) {
            clen = back->clen;
            if (*q != CA_DIGIT || clen == 0)
                break;
            q++;
            room = (u16)(room - CA_VAR - clen);
            a->b->low = (u16)(a->b->low - CA_VAR - clen);
            to = (u8 *)a->b + a->b->low;
            *to++ = 0;                  /* clen is a byte here */
            *to++ = (u8)clen;
            *to++ = 0;
            from = back->code;
            copy_code(to, from, (i16)clen);
            formulas++;
            clen = a->b->low;
        }
        room -= sizeof(CaEnt);
        e->key = k | (tag & 7) | (tag & CA_T_CODE ? CE_FORMULA : 0);
        e->look = back->look;
        e->var = clen;
        e->n.hi = hi;
        e->n.lo = lo;
        e++;
        n++;
        cols |= (u32)1 << ((u16)k >> 8 & 31);
        key = k;
    }
    a->e = e;
    a->room = room;
    a->last = key | 255;
    a->cols |= cols;
    a->b->n = (u16)(a->b->n + n);
    a->s->cells += n;
    a->s->formulas += formulas;
    *at = key;
    return p;
}

/* All cells of a group: the digits from p to end, the lines from text on.
 * This is most of the work of opening a workbook. The checksum was right,
 * still nothing here can do harm if the digits are nonsense: 0 then, and the
 * lines are read. */
static APART int take_cells(Loader *l, const u8 *p, const u8 *end,
                            const u8 *text, const u8 *text_end)
{
    CaAdd *const a = &l->add;
    CaBack *const backs = l->back;
    CaBack *back;
    CaEnt *e;
    CaCell c;
    FmNum n;
    u32 key;
    const u8 *code;
    u8 *to;
    u16 row = 0, col = 0, first = 0, clen, look, from, i;
    u8 tag, type, d, begun = 0;

    while (p < end) {
        if (begun) {                    /* it is not the first */
            key = CA_KEY(row, col);
            p = take_usual(a, backs, p, end, &key, (u16)(first << 8));
            if (p >= end)
                break;
            row = (u16)(key >> 16);
            col = (u16)((u16)key >> 8);
        }
        begun = 1;
        col++;
        tag = DIGIT(p);
        p++;
        if (tag & CA_T_PLACE) {
            d = DIGIT(p);
            p++;
            if (d == 63) {
                row++;
                col = first;
            } else if (d) {
                col = (u16)(col + d - 1);
            } else {
                row = WORD(p);
                first = col = WORD(p + 3);
                p += 6;
            }
        }
        if (row >= FM_ROWS || col >= FM_COLS)
            return 0;
        back = backs + (col & (CA_BACKS - 1));
        if (tag & CA_T_LOOK) {
            look = WORD(p);
            p += 3;
            if (look >= l->nlooks)
                return 0;
            back->look = l->looks[look];
            use_look(l, back->look);
        }
        type = (u8)(tag & 7);
        n.lo = 0;
        c.v.u.t = NULL;
        c.v.len = 0;
        if (type == FMV_INT) {
            d = DIGIT(p);
            p++;
            if (d < 32) {
                n.hi = d;
            } else {
                n.hi = 0;
                for (i = (u16)(d & 7); i > 0; i--) {
                    n.hi <<= 6;
                    n.hi += DIGIT(p);
                    p++;
                }
                if (d & 8)
                    n.hi = 0UL - n.hi;
            }
        } else if (type == FMV_NUM) {
            i = WORD(p);
            n.hi = (u32)i << 16 | WORD(p + 3);
            i = WORD(p + 6);
            n.lo = (u32)i << 16 | WORD(p + 9);
            p += 12;
        } else if (type == FMV_TEXT) {
            from = WORD(p);
            c.v.len = WORD(p + 3);
            p += 6;
            if (from >= (u16)(text_end - text))
                return 0;
            c.v.u.t = (const char *)text + from;
            if (c.v.len & CA_ESCAPED) {
                if (!read_text(text + from, &c))
                    return 0;
            } else if (c.v.len > FM_TEXT_MAX ||
                       c.v.len > (u16)(text_end - text) - from) {
                return 0;
            }
        } else if (type) {
            n.hi = DIGIT(p);
            p++;
            if (type > FMV_ERR || n.hi >= FME_COUNT_)
                return 0;
        }
        clen = 0;
        code = NULL;
        c.flags = 0;
        if (tag & CA_T_CODE) {
            c.flags = CE_FORMULA;
            if (DIGIT(p) == CA_SRC_THERE) {
                from = WORD(p + 1);
                clen = WORD(p + 4);
                p += 7;
                if (clen == 0 || clen >= FM_SRC_MAX ||
                    (u32)from + clen > (u16)(text_end - text))
                    return 0;
                code = text + from;
                c.flags = CE_SOURCE | CE_STALE;
            } else {
                code = take_code(&p, end, back, &clen);
                if (!code || clen == 0)
                    return 0;
            }
        }
        key = CA_KEY(row, col);
        if (a->h && key > a->last && type != FMV_TEXT &&
            sizeof(CaEnt) + CA_VAR + clen <= a->room) {
            e = a->e++;             /* as ca_add does it */
            e->var = 0;
            if (clen) {
                a->b->low = e->var = (u16)(a->b->low - CA_VAR - clen);
                to = (u8 *)a->b + e->var;
                to[0] = (u8)(clen >> 8);
                to[1] = (u8)clen;
                to[2] = 0;
                to += CA_VAR;
                memcpy(to, code, clen);
                a->room = (u16)(a->room - CA_VAR - clen);
                a->s->formulas++;
            }
            a->room -= sizeof(CaEnt);
            e->look = back->look;
            e->n = n;
            e->key = key | c.flags | type;
            a->last = key | 255;
            a->cols |= (u32)1 << (col & 31);
            a->b->n++;
            a->s->cells++;
        } else {
            c.v.type = type;
            c.v.err = (u8)n.hi;
            if (type == FMV_INT)
                c.v.u.i = (i32)n.hi;
            else if (type == FMV_NUM)
                c.v.u.n = n;
            c.look = back->look;
            c.kind = 0;
            c.clen = clen;
            c.code = code;
            if (ca_add(a, row, col, &c))
                return 0;
        }
        if (c.flags & CE_SOURCE)
            to_do(l, row, col);
    }
    return 1;
}

/* A line for the program at p, "%m " and digits: the bytes that follow, those
 * of them up to the first line end, and the checksum. Takes the group, or
 * leaves its lines to be read. */
static int read_group(Loader *l, const u8 *p)
{
    IoRd *r = l->r;
    const u8 *q = p + 3, *at, *text;
    GusSum sum;
    u32 want;
    u16 all, data, have, k;

    for (k = 0; k < 12; k++)
        if (q[k] < CA_DIGIT)
            break;
    if (k < 12 || l->broken || !l->code_ok || !l->s || l->sub) {
        l->broken = 1;
        end_line(l, p);
        return GE_OK;
    }
    all = WORD(q);
    data = WORD(q + 3);
    want = (u32)WORD(q + 6) << 16 | WORD(q + 9);
    q += 12;
    if (*q == ' ')
        q++;
    /* Looking for the end of this line would take as long as its checksum. */
    if (l->end) {
        have = (u16)(l->end - q);
    } else {
        for (at = q; *at != '\n'; at++)
            ;
        have = (u16)(at + 1 - q);
    }
    at = q + data;
    if (data < 2 || data > have || at[-1] != '\n' || all < data ||
        all > GROUP_MAX) {
        l->broken = 1;
        end_line(l, p);
        return GE_OK;
    }
    if (l->end) {
        have = (u16)(r->len - (u16)(q - r->data));
        r->pos = (u16)(at - r->data);
    } else {
        have = data;                /* the line was in two pieces */
    }
    if (have < all + SPARE) {       /* together with what follows */
        have = GUS_MIN(have, all);
        if (l->end)
            r->pos = (u16)(r->pos + have - data);
        memmove(line, q, have);
        while (have < all && io_peek(r) >= 0) {
            k = GUS_MIN((u16)(all - have), (u16)(r->len - r->pos));
            memcpy(line + have, r->data + r->pos, k);
            r->pos = (u16)(r->pos + k);
            have = (u16)(have + k);
        }
        q = line;
        l->end = NULL;
        l->sub = line + data;
        l->sub_end = line + have;
        if (have < all)
            l->broken = 1;
    }
    text = q + data;
    k = (u16)(q[data - 2] == '\r' ? data - 2 : data - 1);
    if (k > 0 && q[k - 1] == ' ')
        k--;
    gus_sum_begin(&sum);
    gus_sum_add(&sum, q, all);
    gus_sum_end(&sum);
    if (l->broken || l->sum + sum.a + sum.b != want ||
        !take_cells(l, q, q + k, text, q + all)) {
        l->broken = 1;
        return GE_OK;
    }
    l->sum = want;
    if (l->sub)
        l->sub = NULL;
    else
        r->pos = (u16)(r->pos + all - data);
    return GE_OK;
}

/* Copies a line without its end into buf. */
static u16 copy_line(const u8 *p, char *buf, u16 size)
{
    u16 n = 0;

    while (p[n] != '\n' && !(p[n] == '\r' && p[n + 1] == '\n') &&
           n + 1U < size) {
        buf[n] = (char)p[n];
        n++;
    }
    buf[n] = 0;
    return n;
}

static int read_look(Loader *l, const char *v)
{
    u16 n, i, k;
    int look;

    i = (u16)(read_num((const u8 *)v, &n) - (const u8 *)v);
    if (i == 0 || n >= CA_LOOKS || v[i] != ' ')
        return GE_RANGE;
    k = l->b->nlooks;
    look = ca_look(l->b, v + i + 1, (u16)strlen(v + i + 1));
    if (look < 0)
        return look == GE_NOMEM ? look : GE_RANGE;
    if (look == (int)k)         /* it was not there: nobody uses it yet */
        l->b->look[k >> 6][k & 63].used = 0;
    while (l->nlooks <= n)
        l->looks[l->nlooks++] = 0;
    l->looks[n] = (u16)look;
    return GE_OK;
}

static int read_sheet(Loader *l, const char *v)
{
    u16 n, i;
    int rc;

    i = (u16)(read_num((const u8 *)v, &n) - (const u8 *)v);
    if (i == 0 || n >= CA_SHEETS || v[i] != ' ' || l->b->sheet[n] ||
        !ca_sheet_name_ok(v + i + 1) ||
        ca_sheet_find(l->b, v + i + 1, (u16)strlen(v + i + 1)) >= 0)
        return GE_FORMAT;
    rc = ca_sheet_make(l->b, (u8)n, v + i + 1, l->b->nsheets);
    if (rc)
        return rc;
    if (l->s)
        ca_add_end(&l->add);
    l->id = (u8)n;
    l->s = ca_sheet(l->b, (u8)n);
    ca_add_begin(&l->add, &l->s->st);
    return GE_OK;
}

/* "3 rate 0 B7:B9", or "3 rate" if it is not defined. */
static int read_name(Loader *l, const char *v)
{
    char name[FM_NAME_MAX + 1];
    u16 id, i, n = 0;
    CaName *t;
    int rc;

    i = (u16)(read_num((const u8 *)v, &id) - (const u8 *)v);
    if (i == 0 || v[i] != ' ')
        return GE_RANGE;
    v += i + 1;
    while (*v > ' ' && n < FM_NAME_MAX)
        name[n++] = *v++;
    name[n] = 0;
    if (!ca_name_ok(name) || id >= CA_NAMES)
        return GE_RANGE;
    while (l->b->nnames <= id) {
        rc = ca_name_make(l->b, l->b->nnames);
        if (rc)
            return rc;
    }
    t = ca_name(l->b, id);
    if (t->name[0])
        return GE_RANGE;
    strcpy(t->name, name);
    if (*v != ' ')
        return GE_OK;
    i = (u16)(read_num((const u8 *)v + 1, &n) - (const u8 *)v);
    if (v[i] == ' ' && n < CA_SHEETS &&
        ca_range_parse(l->b, v + i + 1, (u8)n, &t->r) == GE_OK)
        t->set = 1;
    return GE_OK;
}

/* "B 12 3": width and look, 0 for the usual ones. */
static int read_col(Loader *l, const char *v)
{
    CaCol c;
    FmCell at;
    char buf[8];
    u16 i, w, look;

    for (i = 0; gus_isupper((u8)v[i]) && i < 2; i++)
        buf[i] = v[i];
    buf[i] = '1';
    buf[i + 1] = 0;
    if (i == 0 || fm_cell_parse(buf, (u16)(i + 1), &at) == 0 ||
        v[i] != ' ')
        return GE_RANGE;
    v = (const char *)read_num((const u8 *)v + i + 1, &w);
    look = 0;
    if (*v == ' ')
        (void)read_num((const u8 *)v + 1, &look);
    if (w > CA_WIDTH_MAX)
        w = CA_WIDTH_MAX;
    c.width = (u8)w;
    c.look = (u16)(look < l->nlooks ? l->looks[look] : 0);
    c.pad = 0;
    use_look(l, c.look);
    return ca_col_set(l->s, at.col, &c);
}

/* A line that begins with a percent sign. */
static int read_prop(Loader *l, const u8 *p)
{
    char *const buf = one_line;
    char *v;
    int rc = GE_RANGE;
    u16 n;

    (void)copy_line(p, buf, LINE_MAX_ + 1);
    for (v = buf + 1; *v && *v != ' '; v++)
        ;
    n = (u16)(v - buf - 1);
    if (*v)
        *v++ = 0;
    if (strcmp(buf, "%sheet") == 0)
        rc = read_sheet(l, v);
    else if (l->s == NULL && strcmp(buf, "%look") == 0)
        rc = read_look(l, v);
    else if (l->s == NULL && strcmp(buf, "%rev") == 0) {
        for (; gus_isdigit((u8)*v); v++)
            l->b->rev = l->b->rev * 10 + (u8)(*v - '0');
        rc = GE_OK;
    } else if (l->s == NULL && strcmp(buf, "%code") == 0) {
        (void)read_num((const u8 *)v, &n);
        l->code_ok = (u8)(n == fm_code_version());
        rc = GE_OK;
    } else if (strcmp(buf, "%check") == 0) {
        v += read_num((const u8 *)v, &n) - (const u8 *)v;
        l->checked = (u8)(n == CA_CHECK(l->sum));
        if (*v)                 /* " #LITE!": some functions were missing */
#ifdef GUS_FULL
            l->checked = 0;
#else
            l->b->lite = 1;
#endif
        rc = GE_OK;
    } else if (l->s == NULL && strcmp(buf, "%name") == 0)
        rc = read_name(l, v);
    else if (l->s && strcmp(buf, "%col") == 0)
        rc = read_col(l, v);
    else if (n > 0 && n < 32 &&
             !ca_prop(l->b, l->s ? l->id : CA_BOOK, buf + 1))
        return ca_prop_set(l->b, l->s ? l->id : CA_BOOK, buf + 1, v);
    return rc == GE_RANGE ? keep_line(l, p) : rc;
}

int ca_gc_load(void **model, IoRd *r)
{
    Loader *l = &ld;
    const u8 *p;
    CaBook *b;
    int rc;

    rc = ca_book_new(&b);
    if (rc)
        return rc;
    memset(l, 0, sizeof *l);
    l->looks = mem_palloc((u16)(CA_LOOKS * sizeof(u16)));
    line = mem_palloc(GROUP_MAX + SPARE + LINE_MAX_ + 4);
    l->back = mem_pcalloc(CA_BACKS * sizeof(CaBack));
    if (!l->looks || !line || !l->back) {
        mem_pfree(l->looks);
        mem_pfree(line);
        mem_pfree(l->back);
        ca_book_free(b);
        return GE_NOMEM;
    }
    one_line = (char *)line + GROUP_MAX + SPARE;
    l->nlooks = 1;
    l->looks[0] = 0;
    l->r = r;
    l->b = b;
    p = next_line(l, &rc);
    if (!p || memcmp(p, "%gus calc ", 10) != 0) {
        rc = rc ? rc : GE_FORMAT;
    } else if (p[10] != '1' || (p[11] >= '0' && p[11] <= '9')) {
        rc = GE_VERSION;
    } else {
        while (*p >= ' ')
            p++;
        b->crlf = *p == '\r';
        end_line(l, p);
        while (rc == GE_OK && (p = next_line(l, &rc)) != NULL) {
            if (*p == '%' && p[1] == 'm' && p[2] == ' ') {
                rc = read_group(l, p);
                continue;
            }
            if ((u8)(*p - 'A') < 26 && l->s)
                rc = read_cell(l, p);
            else if (*p == '%')
                rc = read_prop(l, p);
            else if (*p >= ' ')
                rc = keep_line(l, p);
            end_line(l, p);
        }
        if (l->s)
            ca_add_end(&l->add);
        if (rc == GE_OK && b->nsheets == 0)
            rc = ca_sheet_make(b, 0, "Sheet1", 0);
    }
    mem_pfree(line);
    mem_pfree(l->looks);
    mem_pfree(l->back);
    if (rc) {
        ca_book_free(b);
        return rc;
    }
    b->clock = 1;
    /* Somebody has changed a number, perhaps, or it was saved while there was
     * something to calculate. */
    if (!l->checked || l->broken || l->edited) {
        b->npend = 0;
        b->all = 1;
    }
    *model = b;
    return GE_OK;
}
