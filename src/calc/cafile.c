/* cafile.c -- the .gc format (docs/formats/gc.md).
 *
 * A line has either a property or a cell. The line of a cell holds what a
 * person needs to read it, and behind that, in a field of its own, what the
 * program would have to work out again: the bits of numbers with a fraction
 * and the byte code of formulas. A check value over the readable part tells
 * whether somebody has edited it; then, or if the code is of another version
 * of the formula core, only the readable part counts. */
#ifdef __GNUC__
/* As in txgw.c: opening is measured. */
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc", "no-tree-coalesce-vars")
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif
#include "ca_int.h"
#include "caop.h"
#include "gustui.h"

#define LINE_MAX_ 3000          /* bytes of a line with its end */
/* Bytes that the program needs are written as two digits of four bits each.
 * These are the 16 characters from '0' on, 0-9 and :;<=>?, because then a
 * digit is read without asking what it is. */
#define DIGIT0 '0'
#define BYTE_AT(p) ((u8)((u8)((p)[0] << 4) | ((p)[1] & 15)))
#define ROLL(h, c) ((u16)(((u16)((h) << 1) | ((h) >> 15)) + (c)))

#define INT_HASH(v) ((u16)(v) ^ (u16)((v) >> 16))

/* ================= reading ================= */

typedef struct Loader {
    IoRd *r;
    CaBook *b;
    CaSheet *s;                 /* lines are of this sheet; NULL: the book */
    CaAdd add;                  /* its cells */
    u8 id;
    u8 code_ok;                 /* byte code is of this version */
    u8 checked;                 /* %check was right */
    u16 check;                  /* over all cells */
    const u8 *end;              /* behind the last line end in the buffer */
    const u8 *lim;              /* behind the bytes that may be looked at */
    u16 nlooks;
    u16 *looks;                 /* numbers in the file to ours */
} Loader;

static Loader ld;
/* Memory for one line, taken while a file is read or written: static data
 * would lie in the 640 KB of a PC all the time. */
static u8 *line;                /* one that goes on in the next buffer */
static char *one_line;          /* a copy without its end */
#define code_buf (ca_room->file_code)
#define text_buf (ca_room->file_text)

/* The next line, with a control character at its end. NULL: none, or an
 * error in *rc. */
static const u8 *next_line(Loader *l, int *rc)
{
    IoRd *r = l->r;
    const u8 *p, *q;
    u16 n = 0, k;

    *rc = GE_OK;
    p = r->data + r->pos;
    if (r->pos < r->len && p < l->end)
        return p;
    /* It goes on in the next piece of the file, or the piece is a new one. */
    for (;;) {
        if (io_peek(r) < 0) {
            *rc = io_rd_err(r);
            if (n == 0 || *rc)
                return NULL;
            line[n++] = '\n';
            l->lim = line + n;
            return line;
        }
        p = r->data + r->pos;
        k = (u16)(r->len - r->pos);
        if (n == 0) {
            q = r->data + r->len;
            while (q > p && q[-1] != '\n')
                q--;
            l->end = q;
            l->lim = r->data + r->len;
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
        if (line[n - 1] == '\n') {
            l->lim = line + n;
            return line;
        }
    }
}

/* The line at p is done with; q points somewhere into it. */
static void end_line(Loader *l, const u8 *q)
{
    IoRd *r = l->r;

    if (l->end == NULL)
        return;                 /* it is in `line`, taken out already */
    while (*q != '\n')
        q++;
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

/* Reads a value as a file has it. Returns the end of the field, or NULL if
 * it is none. *parse becomes 1 for a number that has to be parsed. */
static const u8 *read_value(const u8 *p, CaCell *c, u16 *hash, int *parse)
{
    const u8 *s = p;
    u16 h = *hash, n = 0;
    u32 v = 0;
    u8 ch = *p;
    int i;

    c->v.len = 0;
    c->v.err = 0;
    if (ch == '"') {
        for (p++; (ch = *p) >= ' '; p++) {
            h = ROLL(h, ch);
            if (ch == '\\') {
                ch = *++p;
                if (ch < ' ')
                    return NULL;
                h = ROLL(h, ch);
                if (ch == 'x') {
                    for (i = 0, ch = 0; i < 2; i++) {
                        if (!gus_isxdigit(*++p))
                            return NULL;
                        h = ROLL(h, *p);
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
        *hash = h;
        return p;
    }
    if (ch == '-')
        p++;
    while ((ch = (u8)(*p - '0')) < 10 && n < 9) {
        v = v * 10 + ch;
        p++;
        n++;
    }
    if (*p < ' ' && n > 0) {
        if (*s == '-')
            v = 0UL - v;
        c->v.type = FMV_INT;
        c->v.u.i = (i32)v;
        *hash = ROLL(h, INT_HASH(v));
        return p;
    }
    for (p = s; *p >= ' '; p++)
        h = ROLL(h, *p);
    *hash = h;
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
    *parse = 1;
    return p;
}

static int parse_num(const u8 *s, u16 n, CaCell *c)
{
    FmNum x;

    if (n == 0 || fm_num_parse((const char *)s, n, &x) != (int)n)
        return 0;
    fm_val_set(&c->v, &x);
    return 1;
}

/* The bits of a number from its 16 digits. Returns 0 if they are none. */
static APART int read_bits(const u8 *p, FmNum *n)
{
    u8 all = DIGIT0, c, d, i = 8;
#ifdef GUS_SUM_DIRECT                   /* big-endian: as they are */
    u8 *to = (u8 *)n;
#else
    u8 buf[8], *to = buf;
#endif

    do {
        c = *p++;
        d = *p++;
        all &= c;
        all &= d;
        d &= 15;
        c <<= 4;
        d |= c;
        *to++ = d;
    } while (--i);
#ifndef GUS_SUM_DIRECT
    n->hi = gus_get32(buf);
    n->lo = gus_get32(buf + 4);
#endif
    return all == DIGIT0;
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

/* A formula that was not calculated or not compiled when it was saved. */
static void to_do(Loader *l, u16 row, u16 col, int source)
{
    FmCell at;
    FmRange r;

    at.sheet = l->id;
    at.row = row;
    at.col = (u8)col;
    ca_range_set(&r, l->id, row, col, row, col);
    ca_pend(l->b, &r);
    if (source)
        ca_source_seen(l->b, &at);
}

/* A cell: address, content, look, value, what the program needs. This is
 * most of the work of opening a workbook, so the usual cases are written out
 * here instead of calling read_value. */
static int read_cell(Loader *l, const u8 *line_at)
{
    const u8 *p = line_at, *val, *src = NULL, *end;
    u8 *to;
    CaCell c;
    FmNum bits;
    u32 v;
    u16 row, col, hash = 0, look, n, src_len = 0, ch;
    u8 has_bits = 0, stale = 0;
    int parse = 0, rc;

    c.flags = 0;
    c.look = 0;
    c.clen = 0;
    c.v.type = FMV_EMPTY;
    c.v.err = 0;
    /* the address */
    col = (u16)(*p++ - 'A');
    if ((u8)(*p - 'A') < 26)
        col = (u16)((col + 1) * 26 + (*p++ - 'A'));
    for (row = 0; (ch = (u16)(*p - '0')) < 10; p++)
        row = (u16)(row * 10 + ch);
    if (*p != '\t' || row == 0 || row > FM_ROWS || col >= FM_COLS)
        return keep_line(l, line_at);
    row--;
    p++;
    /* the content */
    val = p;
    if (*p == '=') {
        src = p;
        while ((ch = *p) >= ' ') {
            hash = ROLL(hash, ch);
            p++;
        }
        src_len = (u16)(p - src);
        if (src_len >= FM_SRC_MAX)
            return keep_line(l, line_at);
    } else if ((ch = (u16)(*p - '0')) < 10) {
        n = ch;
        for (p++; (ch = (u16)(*p - '0')) < 10 && n < 1000; p++)
            n = (u16)(n * 10 + ch);
        v = n;
        for (; (ch = (u16)(*p - '0')) < 10; p++)
            v = v * 10 + ch;
        if (*p < ' ' && p - val < 10) {
            c.v.type = FMV_INT;
            c.v.u.i = (i32)v;
            hash = INT_HASH(v);
        } else {
            for (p = val; (ch = *p) >= ' '; p++)
                hash = ROLL(hash, ch);
            parse = 1;
        }
    } else if (*p >= ' ') {
        p = read_value(p, &c, &hash, &parse);
        if (!p)
            return keep_line(l, line_at);
    }
    end = p;
    /* the look */
    if (*p == '\t') {
        p++;
        if (*p >= '0') {
            p = read_num(p, &look);
            if (look < l->nlooks)
                c.look = l->looks[look];
        }
    }
    if (*p == '\t') {                   /* the last value of a formula */
        p++;
        if (*p >= ' ') {
            if (!src || !(p = read_value(val = p, &c, &hash, &parse)))
                return keep_line(l, line_at);
            end = p;
        }
        if (*p == '\t') {               /* and what the program needs */
            p++;
            n = (u16)(l->lim - p > 4 ? BYTE_AT(p) << 8 | BYTE_AT(p + 2)
                                     : ~hash);
            if (n == hash) {
                p += 4;
                if (*p == 'n' && l->lim - p > 17 &&
                    read_bits(p + 1, &bits)) {
                    has_bits = 1;
                    p += 17;
                }
                if (*p == 's') {
                    stale = CE_STALE;
                    p++;
                }
                if ((*p | 32) == 'c' && src && l->code_ok &&
                    l->lim - p > 5) {
                    n = BYTE_AT(p + 1);
                    if (*p == 'C') {            /* a long one */
                        n = (u16)(n << 8 | BYTE_AT(p + 3));
                        p += 2;
                    }
                    p += 3;
                    for (to = code_buf; p[0] >= ' ' && p[1] >= ' ' &&
                             to < code_buf + FM_CODE_MAX; p += 2)
                        *to++ = BYTE_AT(p);
                    if (n && n == (u16)(to - code_buf)) {
                        c.clen = n;
                        c.code = code_buf;
                        c.flags = (u8)(CE_FORMULA | stale);
                    }
                }
            }
        }
    }
    if (has_bits) {
        c.v.type = FMV_NUM;
        c.v.u.n = bits;
    } else if (parse && !parse_num(val, (u16)(end - val), &c)) {
        return keep_line(l, line_at);
    }
    if (src && !c.clen) {
        c.flags = CE_SOURCE | CE_STALE;
        c.code = src;
        c.clen = src_len;
    }
    hash = ROLL(l->check, hash);
    l->check = ROLL(hash, (u16)(row << 3 ^ col));
    rc = ca_add(&l->add, row, col, &c);
    if (c.flags & (CE_SOURCE | CE_STATE))
        to_do(l, row, col, c.flags & CE_SOURCE);
    end_line(l, p);
    return rc;
}

/* Reads cells as long as they are of the usual kind: numbers, and formulas
 * with a number as value whose code is there. Nearly all of a large sheet
 * goes through here, at half of what read_cell takes. Whatever is unusual is
 * left alone. Returns the start of the first line that was not read. */
static APART const u8 *quick_cells(Loader *l, const u8 *p)
{
    CaAdd *a = &l->add;
    CaEnt *e = a->e;
    const u8 *q, *val;
    u8 *to;
    u32 v, key;
    u16 row, col, ch, hash, n, look, clen, room = a->room;
    u16 check = l->check, count = 0, formulas = 0;
    u8 flags;

    if (!a->h || !l->code_ok || p < l->r->data || p >= l->end)
        return p;
    while (p < l->end && room >= sizeof(CaEnt)) {
        q = p;
        col = (u16)(*q++ - 'A');
        if (col >= 26)
            break;
        ch = (u16)(*q - 'A');
        if (ch < 26) {
            col = (u16)((col + 1) * 26 + ch);
            q++;
        }
        row = 0;
        while ((ch = (u16)(*q - '0')) < 10) {
            row = (u16)(row * 10 + ch);
            q++;
        }
        if (*q++ != '\t' || --row >= FM_ROWS || col >= FM_COLS)
            break;
        key = CA_KEY(row, col);
        if (key <= a->last)
            break;
        /* the content */
        hash = 0;
        flags = 0;
        clen = 0;
        val = q;
        if (*q == '=') {
            while ((ch = *q) >= ' ') {
                hash = ROLL(hash, ch);
                q++;
            }
            flags = CE_FORMULA;
        } else {
            n = (u16)(*q - '0');
            if (n >= 10)
                break;
            for (q++; (ch = (u16)(*q - '0')) < 10 && n < 1000; q++)
                n = (u16)(n * 10 + ch);
            if (ch < 10 || *q >= ' ') {
                if (ch < 10) {
                    v = n;
                    do {
                        v = v * 10 + ch;
                        q++;
                    } while ((ch = (u16)(*q - '0')) < 10);
                    if (q - val > 9)
                        break;
                    if (*q < ' ')
                        goto integer;
                }
                /* a fraction: the bits must follow */
                for (q = val; (ch = *q) >= ' '; q++)
                    hash = ROLL(hash, ch);
                flags = FMV_NUM;
            } else {
                v = n;
integer:
                e->n.hi = v;
                e->n.lo = 0;
                flags = FMV_INT;
                hash = INT_HASH(v);
            }
        }
        /* the look */
        look = 0;
        if (*q == '\t') {
            q++;
            while ((ch = (u16)(*q - '0')) < 10) {
                look = (u16)(look * 10 + ch);
                q++;
            }
            if (look >= l->nlooks)
                break;
            if (look)
                look = l->looks[look];
        }
        e->var = 0;
        if (flags != FMV_INT) {
            if (*q++ != '\t')
                break;
            /* the value of a formula, if it is an integer */
            n = (u16)(*q - '0');
            if (n < 10) {
                val = q;
                v = n;
                for (q++; (ch = (u16)(*q - '0')) < 10; q++)
                    v = v * 10 + ch;
                if (q - val > 9)
                    break;
                hash = ROLL(hash, INT_HASH(v));
                e->n.hi = v;
                e->n.lo = 0;
                flags |= FMV_INT;
            }
            if (*q++ != '\t' || l->lim - q < 24)
                break;
            n = (u16)(BYTE_AT(q) << 8 | BYTE_AT(q + 2));
            if (n != hash)
                break;
            q += 4;
            if (*q == 'n') {
                if (!read_bits(q + 1, &e->n))
                    break;
                q += 17;
                flags |= FMV_NUM;
            }
            if (flags & CE_FORMULA) {
                if (*q != 'c' || !(flags & (FMV_INT | FMV_NUM)))
                    break;
                clen = BYTE_AT(q + 1);
                q += 3;
                if (clen == 0 || l->lim - q <= clen + clen ||
                    clen + CA_VAR + sizeof(CaEnt) > room)
                    break;
                to = (u8 *)a->b + a->b->low - CA_VAR - clen;
                gus_put16(to, clen);
                to[2] = 0;
                to += CA_VAR;
                n = clen;
                do {
                    ch = *q++;
                    ch <<= 4;
                    ch |= (u16)(*q++ & 15);
                    *to++ = (u8)ch;
                } while (--n);
                n = (u16)(CA_VAR + clen);
                e->var = (u16)(a->b->low - n);
            } else if (!(flags & FMV_NUM)) {
                break;
            }
        }
        if (*q == '\r')
            q++;
        if (*q++ != '\n')
            break;
        /* it is one of them: now it counts */
        if (clen) {
            a->b->low = e->var;
            room = (u16)(room - n);
            formulas++;
        }
        room -= sizeof(CaEnt);
        e->key = key | flags;
        e->look = look;
        e++;
        a->last = key | 255;
        a->cols |= (u32)1 << (col & 31);
        count++;
        check = ROLL(check, hash);
        check = ROLL(check, (u16)(row << 3 ^ col));
        p = q;
    }
    a->e = e;
    a->room = room;
    a->b->n = (u16)(a->b->n + count);
    a->s->cells += count;
    a->s->formulas += formulas;
    l->check = check;
    l->r->pos = (u16)(p - l->r->data);
    return p;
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
    u16 n, i;
    int look;

    i = (u16)(read_num((const u8 *)v, &n) - (const u8 *)v);
    if (i == 0 || n >= CA_LOOKS || v[i] != ' ')
        return GE_RANGE;
    look = ca_look(l->b, v + i + 1, (u16)strlen(v + i + 1));
    if (look < 0)
        return look == GE_NOMEM ? look : GE_RANGE;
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
        (void)read_num((const u8 *)v, &n);
        l->checked = (u8)(n == l->check);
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
    const u8 *p, *q;
    CaBook *b;
    int rc;

    rc = ca_book_new(&b);
    if (rc)
        return rc;
    memset(l, 0, sizeof *l);
    l->looks = mem_palloc((u16)(CA_LOOKS * sizeof(u16)));
    line = mem_palloc(2 * LINE_MAX_ + 4);
    if (!l->looks || !line) {
        mem_pfree(l->looks);
        mem_pfree(line);
        ca_book_free(b);
        return GE_NOMEM;
    }
    one_line = (char *)line + LINE_MAX_ + 2;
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
            if ((u8)(*p - 'A') < 26 && l->s) {
                q = quick_cells(l, p);
                if (q == p)
                    rc = read_cell(l, p);
                continue;
            }
            if (*p == '%')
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
    if (rc) {
        ca_book_free(b);
        return rc;
    }
    b->clock = 1;
    if (!l->checked) {          /* somebody has changed a number, perhaps */
        b->npend = 0;
        b->all = 1;
    }
    *model = b;
    return GE_OK;
}

/* ================= writing ================= */

#define src_buf (ca_room->file_src)
static u16 check;

/* A line is put together here, which costs much less than io_write for each
 * of its pieces. */
#define OUT_MAX 1200U
static char *out;                /* OUT_MAX bytes */
static char *out_at;

/* Writes what there is if fewer than n bytes are free. */
static void need(IoWr *w, u16 n)
{
    if ((u16)(out + OUT_MAX - out_at) < n) {
        io_write(w, out, (u16)(out_at - out));
        out_at = out;
    }
}

/* n bytes that belong into the hash. */
static u16 put_all(IoWr *w, const char *s, u16 n, u16 h)
{
    char *t;
    u16 ch;

    need(w, n);                         /* n <= OUT_MAX */
    t = out_at;
    while (n--) {
        ch = (u8)*s++;
        *t++ = (char)ch;
        h = ROLL(h, ch);
    }
    out_at = t;
    return h;
}

/* A text; what would break the line is written as an escape. */
static u16 put_text(IoWr *w, const char *s, u16 n, u16 h)
{
    char esc[5];
    u16 k;
    u8 c;

    need(w, (u16)(4 * FM_TEXT_MAX + 1));
    *out_at++ = '"';
    for (; n--; s++) {
        c = (u8)*s;
        if (c >= ' ' && c != '\\') {
            h = ROLL(h, c);
            *out_at++ = (char)c;
            continue;
        }
        k = 2;
        esc[0] = '\\';
        if (c == '\\')
            esc[1] = '\\';
        else if (c == '\t')
            esc[1] = 't';
        else if (c == '\n')
            esc[1] = 'n';
        else
            k = gus_fmt(esc, sizeof esc, "\\x%02x", (unsigned)c);
        h = put_all(w, esc, k, h);
    }
    return h;
}

/* A value; returns the hash. */
static u16 put_value(IoWr *w, const FmVal *v, u16 h)
{
    char buf[FM_NUMTEXT];
    const char *s = buf;
    u16 n;

    switch (v->type) {
    case FMV_INT:
        if (v->u.i > 999999999L || v->u.i < -999999999L) {
            n = (u16)gus_itoa(v->u.i, buf);     /* as it is read */
            break;
        }
        need(w, 12);
        out_at += v->u.i >= 0
            ? fm_utext((u32)v->u.i, out_at) : gus_itoa(v->u.i, out_at);
        return ROLL(h, INT_HASH((u32)v->u.i));
    case FMV_NUM:
        n = (u16)fm_num_text(&v->u.n, buf);
        break;
    case FMV_BOOL:
        s = v->err ? "TRUE" : "FALSE";
        n = (u16)strlen(s);
        break;
    case FMV_ERR:
        s = fm_err_text(v->err);
        n = (u16)strlen(s);
        break;
    case FMV_TEXT:
        return put_text(w, v->u.t, v->len, h);
    default:
        return h;
    }
    return put_all(w, s, n, h);
}

static char *digits(char *to, const u8 *p, u16 n)
{
    u8 c;

    for (; n > 0; n--) {
        c = *p++;
        *to++ = (char)(DIGIT0 + (c >> 4));
        *to++ = (char)(DIGIT0 + (c & 15));
    }
    return to;
}

/* One cell: address, content, look, value, what the program needs. The last
 * fields that are empty are left out. */
static int save_cell(CaBook *b, const FmCell *at, const CaCell *c, IoWr *w,
                     u16 look, const char *eol)
{
    static char row_text[6];    /* of the row before: usually the same */
    static u16 row_is, row_len;
    char *t;
    u8 bits[8];
    u16 n, hash = 0;
    int num = c->v.type == FMV_NUM, rc;

    if (at->row + 1U != row_is || row_len == 0) {
        row_is = (u16)(at->row + 1U);
        row_len = (u16)fm_utext(row_is, row_text);
    }
    need(w, 16);
    t = out_at;
    t += fm_col_name(at->col, t);
    for (n = 0; n < row_len; n++)
        *t++ = row_text[n];
    *t++ = '\t';
    out_at = t;
    if (c->flags & CE_FORMULA) {
        rc = fm_source(&b->host, at, c->code, c->clen, src_buf);
        if (rc)
            return rc;
        hash = put_all(w, src_buf, (u16)strlen(src_buf), 0);
    } else if (c->flags & CE_SOURCE) {
        hash = put_all(w, (const char *)c->code, c->clen, 0);
    } else {
        hash = put_value(w, &c->v, 0);
    }
    need(w, 32);
    if (look || num || (c->flags & CE_CODE))
        *out_at++ = '\t';
    if (look)
        out_at += gus_utoa(look, out_at);
    if (num || (c->flags & CE_CODE))
        *out_at++ = '\t';
    if ((c->flags & CE_CODE) && !num && c->v.type != FMV_EMPTY)
        hash = put_value(w, &c->v, hash);
    check = ROLL(check, hash);
    check = ROLL(check, (u16)(at->row << 3 ^ at->col));
    if (num || (c->flags & CE_FORMULA)) {
        need(w, 40);
        t = out_at;
        *t++ = '\t';
        gus_put16(bits, hash);
        t = digits(t, bits, 2);
        if (num) {
            gus_put32(bits, c->v.u.n.hi);
            gus_put32(bits + 4, c->v.u.n.lo);
            *t++ = 'n';
            t = digits(t, bits, 8);
        }
        if (c->flags & CE_FORMULA) {
            if (c->flags & CE_STATE)
                *t++ = 's';
            gus_put16(bits, c->clen);
            if (c->clen < 256) {
                *t++ = 'c';
                t = digits(t, bits + 1, 1);
            } else {
                *t++ = 'C';
                t = digits(t, bits, 2);
            }
            out_at = t;
            for (n = 0; n < c->clen; n = (u16)(n + 128)) {
                need(w, 256);
                out_at = digits(out_at, c->code + n,
                                (u16)(c->clen - n < 128 ? c->clen - n : 128));
            }
            t = out_at;
        }
        out_at = t;
    }
    need(w, 2);
    while (*eol)
        *out_at++ = *eol++;
    return GE_OK;
}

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

/* Finds the looks that are in use, if there are many. */
static void used_looks(CaBook *b, u16 *map)
{
    FmRange all;
    FmCell at;
    CaCell c;
    CaCol col;
    u16 i, k, n = 1;
    u8 flags;

    if (b->nlooks <= 32) {
        for (i = 0; i < b->nlooks; i++)
            map[i] = i;
        return;
    }
    memset(map, 0, (u16)(CA_LOOKS * sizeof(u16)));
    for (i = 0; i < CA_SHEETS; i++) {
        if (!b->sheet[i])
            continue;
        ca_range_set(&all, (u8)i, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        memset(&at, 0, sizeof at);
        while (at.row < FM_ROWS &&
               ca_st_next(&b->sheet[i]->st, &all, &at, CA_ANY, &flags)) {
            (void)ca_st_value(&b->sheet[i]->st, at.row, at.col, &c);
            map[c.look] = 1;
            if (++at.col == 0)
                at.row++;
        }
        for (k = 0; k < FM_COLS; k++) {
            ca_col_get(b->sheet[i], k, &col);
            map[col.look] = 1;
        }
    }
    map[0] = 0;
    for (i = 1; i < b->nlooks; i++)
        if (map[i])
            map[i] = n++;
}

static int save_sheet(CaBook *b, u8 id, IoWr *w, const u16 *map,
                      const char *eol)
{
    CaSheet *s = b->sheet[id];
    CaWalk walk;
    FmCell at;
    CaCell c;
    CaCol col;
    char name[4];
    u16 i;
    int rc = GE_OK;

    io_printf(w, "%%sheet %u ", (unsigned)id);
    io_puts(w, s->name);
    io_puts(w, eol);
    for (i = 0; i < FM_COLS && s->cols; i++) {
        ca_col_get(s, i, &col);
        if (col.width || col.look) {
            fm_col_name(i, name);
            io_printf(w, "%%col %s %u %u", name, (unsigned)col.width,
                      (unsigned)map[col.look]);
            io_puts(w, eol);
        }
    }
    put_props(b, id, w, eol);
    at.sheet = id;
    out_at = out;
    ca_walk_begin(&walk, &s->st);
    while (rc == GE_OK && ca_walk(&walk, &at.row, &i, &c)) {
        at.col = (u8)i;
        rc = save_cell(b, &at, &c, w, map[c.look], eol);
        if (rc == GE_OK && walk.left == 0) {
            /* After each block, with none locked: the window may be painted.
             * If the user gives up, the old file stays as it is. */
            ca_walk_end(&walk);
            rc = tui_progress_update((u16)((u32)walk.di * 1000 / s->st.n));
        }
    }
    ca_walk_end(&walk);
    io_write(w, out, (u16)(out_at - out));
    return rc;
}

int ca_gc_save(void *model, IoWr *w, int crlf)
{
    CaBook *b = model;
    const char *eol = crlf ? "\r\n" : "\n";
    char *text = src_buf;
    const CaName *n;
    u16 *map, i;
    int rc = GE_OK;

    map = mem_palloc((u16)(CA_LOOKS * sizeof(u16) + OUT_MAX));
    if (!map)
        return GE_NOMEM;
    out = (char *)(map + CA_LOOKS);
    used_looks(b, map);
    check = 0;
    io_puts(w, "%gus calc 1");
    io_puts(w, eol);
    io_printf(w, "%%rev %lu", (unsigned long)b->rev);
    io_puts(w, eol);
    io_printf(w, "%%code %u", (unsigned)fm_code_version());
    io_puts(w, eol);
    put_props(b, CA_BOOK, w, eol);
    for (i = 1; i < b->nlooks; i++)
        if (map[i]) {
            (void)ca_look_text(b, i, text);
            io_printf(w, "%%look %u ", (unsigned)map[i]);
            io_puts(w, text);
            io_puts(w, eol);
        }
    for (i = 0; i < b->nnames; i++) {
        n = ca_name(b, i);
        if (!n->name[0])
            continue;
        io_printf(w, "%%name %u %s", (unsigned)i, n->name);
        if (n->set) {
            io_printf(w, " %u ", (unsigned)n->r.sheet);
            (void)ca_range_text(b, &n->r, 0, 0, text, FM_SRC_MAX);
            io_puts(w, text);
        }
        io_puts(w, eol);
    }
    for (i = 0; i < b->nsheets && rc == GE_OK; i++)
        rc = save_sheet(b, b->order[i], w, map, eol);
    mem_pfree(map);
    io_printf(w, "%%check %u", (unsigned)check);
    io_puts(w, eol);
    return rc ? rc : io_wr_err(w);
}
