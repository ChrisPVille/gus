/* caimpsy.c -- reading SYLK, the text file of Multiplan (CA-19).
 *
 * A line is a record: fields parted by semicolons, one in a text is doubled.
 * C has a cell (X and Y, which stay; K the value; E the formula, with places
 * as R1C1), F a format or a width, P the pictures F may name by number. */
#include "ca_int.h"
#include "ca_more.h"

#ifndef GUS_DOS

#define LINE_MAX_ 1400
#define PICTURES 200

typedef struct Slk {
    CaBook *b;
    u8 sheet;
    CaImp *im;
    u32 x, y;                   /* from 1 */
    u16 pics;
    u16 pic[PICTURES];          /* the look of a picture */
    char line[LINE_MAX_];
    char text[FM_SRC_MAX + 2];
    char value[FM_TEXT_MAX + 1];
} Slk;

/* The next field from *s on, with its doubled semicolons made single and
 * ended with a NUL. NULL at the end. */
static char *field(char **s)
{
    char *from = *s, *p = from, *q = from;

    if (from == NULL)
        return NULL;
    for (;; p++) {
        if (*p == ';' && p[1] == ';')
            p++;
        else if (*p == ';' || *p == 0)
            break;
        *q++ = *p;
    }
    *s = *p ? p + 1 : NULL;
    *q = 0;
    return from;
}

static u32 number(const char *s)
{
    i32 v;

    return gus_atoi(s, &v) > 0 && v > 0 ? (u32)v : 0;
}

/* One part of a place behind R or C: a number, [distance], or nothing (the
 * same). Returns the characters; *v is from 0, or -1. */
static u16 part(const char *s, u32 here, i32 *v, int *fixed)
{
    i32 d;
    int n;

    *fixed = 0;
    *v = (i32)here;
    if (*s == '[') {
        n = gus_atoi(s + 1 + (s[1] == '+'), &d) + (s[1] == '+');
        if (n > 0 && s[n + 1] == ']') {
            *v = (i32)here + d;
            return (u16)(n + 2);
        }
        *v = -1;
        return 0;
    }
    if (!gus_isdigit((u8)*s))
        return 0;
    *fixed = 1;
    n = gus_atoi(s, &d);
    *v = d - 1;
    return (u16)n;
}

static u16 put_place(char *buf, i32 row, i32 col, int fr, int fc)
{
    u16 n = 0;

    if (fc)
        buf[n++] = '$';
    n = (u16)(n + fm_col_name((u16)col, buf + n));
    if (fr)
        buf[n++] = '$';
    return (u16)(n + gus_utoa((u32)row + 1, buf + n));
}

static int joins(char c)
{
    return gus_isalnum((u8)c) || c == '_' || c == '.' || c == '[';
}

/* The formula s with its places as A1, into w->text. 0: it cannot be. */
static int formula(Slk *w, const char *s)
{
    char *const t = w->text;
    u16 n = 0, k, m;
    i32 row, col;
    int fr, fc, quoted = 0;
    char before = 0;

    t[n++] = '=';
    while (*s) {
        if (n > FM_SRC_MAX - 30)
            return 0;
        if (*s == '"')
            quoted = !quoted;
        if (!quoted && !joins(before) && (*s == 'R' || *s == 'C')) {
            const int is_row = *s == 'R';

            k = (u16)(1 + part(s + 1, is_row ? w->y - 1 : w->x - 1,
                               is_row ? &row : &col, is_row ? &fr : &fc));
            m = 0;
            if (is_row && s[k] == 'C') {
                m = (u16)(1 + part(s + k + 1, w->x - 1, &col, &fc));
                if (joins(s[k + m]) || s[k + m] == '(')
                    m = 0;
            }
            if (m > 0) {
                if (row < 0 || row >= FM_ROWS || col < 0 || col >= FM_COLS)
                    return 0;
                n = (u16)(n + put_place(t + n, row, col, fr, fc));
                s += k + m;
                before = '1';
                continue;
            }
            if (k > 1 && !joins(s[k]) && s[k] != '(') {
                /* a whole row or column */
                if (is_row ? row < 0 || row >= FM_ROWS
                           : col < 0 || col >= FM_COLS)
                    return 0;
                n = (u16)(n + put_place(t + n, is_row ? row : 0,
                                        is_row ? 0 : col, 1, 1));
                t[n++] = ':';
                n = (u16)(n + put_place(t + n, is_row ? row : FM_ROWS - 1,
                                        is_row ? FM_COLS - 1 : col, 1, 1));
                s += k;
                before = '1';
                continue;
            }
        }
        before = *s;
        t[n++] = *s++;
    }
    t[n] = 0;
    return 1;
}

/* LibreOffice writes UTF-8, others the bytes of their machine. A text that
 * can be UTF-8 is taken for that; what Latin-1 does not have becomes ?.
 * Returns the new length. */
static u16 latin1(char *s, u16 n)
{
    const u8 *p = (const u8 *)s, *const end = p + n;
    char *q = s;
    u16 k, i;
    int round;

    for (round = 0; round < 2; round++) {
        for (p = (const u8 *)s; p < end; p += k) {
            k = (u16)(*p < 0x80 ? 1 : *p >= 0xC2 && *p < 0xE0 ? 2
                      : *p >= 0xE0 && *p < 0xF0 ? 3
                      : *p >= 0xF0 && *p < 0xF5 ? 4 : 0);
            if (round == 0) {
                if (k == 0 || k > (u16)(end - p))
                    return n;
                for (i = 1; i < k; i++)
                    if ((p[i] & 0xC0) != 0x80)
                        return n;
            } else {
                *q++ = (char)(k == 1 ? *p : *p < 0xC4
                              ? (*p & 3) << 6 | (p[1] & 0x3F) : '?');
            }
        }
    }
    return (u16)(q - s);
}

/* What stands behind K. */
static void value(Slk *w, char *s, CaCell *c)
{
    const char *fmt;
    char *p = s, *q = w->value;
    u16 n = (u16)strlen(s);

    if (*s == '"') {
        for (p = s + 1; *p && !(*p == '"' && p[1] == 0); p++) {
            if (*p == '"' && p[1] == '"')
                p++;
            if (q - w->value < FM_TEXT_MAX)
                *q++ = (char)((u8)*p < ' ' ? ' ' : *p);
        }
        ca_imp_text(c, w->value, latin1(w->value, (u16)(q - w->value)));
        return;
    }
    if (fm_num_parse(s, n, &c->v.u.n) == (int)n && n > 0) {
        FmNum x = c->v.u.n;

        fm_val_set(&c->v, &x);
    } else if (fm_entry(&w->b->host, s, &c->v, &fmt) != FM_ENT_VALUE) {
        n = (u16)GUS_MIN(n, FM_TEXT_MAX);
        memcpy(w->value, s, n);
        ca_imp_text(c, w->value, n);
    }
}

static int cell(Slk *w, char *s)
{
    CaStore *st = &w->b->sheet[w->sheet]->st;
    CaCell c;
    char *f, *k = NULL, *e = NULL;
    u16 look = 0;

    while ((f = field(&s)) != NULL) {
        if (*f == 'X')
            w->x = number(f + 1);
        else if (*f == 'Y')
            w->y = number(f + 1);
        else if (*f == 'K')
            k = f + 1;
        else if (*f == 'E')
            e = f + 1;
    }
    if (w->x == 0 || w->y == 0 || (k == NULL && e == NULL))
        return GE_OK;
    if (w->x <= FM_COLS && w->y <= FM_ROWS) {
        (void)ca_st_value(st, (u16)(w->y - 1), (u16)(w->x - 1), &c);
        look = c.look;                  /* an F record came before */
    }
    memset(&c, 0, sizeof c);
    c.look = look;
    if (k != NULL)
        value(w, k, &c);
    if (e != NULL)
        return ca_imp_formula(w->b, w->sheet, w->im, w->y - 1, w->x - 1,
                              formula(w, e) ? w->text : NULL, &c);
    return ca_imp_cell(w->b, w->sheet, w->im, w->y - 1, w->x - 1, &c);
}

/* The number format of a field like F2R: a kind, digits, where it goes. */
static const char *format_of(const char *s, char *buf, int *align)
{
    i32 digits = 0;
    const int n = gus_atoi(s + 1, &digits);
    const char kind = *s, a = s[1 + n];

    *align = a == 'C' ? FM_ALIGN_CENTER : a == 'L' ? FM_ALIGN_LEFT
        : a == 'R' ? FM_ALIGN_RIGHT : FM_ALIGN_AUTO;
    buf[0] = 0;
    if (strchr("EF$%", kind) == NULL)
        return buf;
    if (kind == '$')
        strcpy(buf, "$#,##");
    strcat(buf, "0");
    if (digits > 0)
        strcat(buf, ".");
    for (digits = GUS_MIN(digits, 15); digits > 0; digits--)
        strcat(buf, "0");
    strcat(buf, kind == 'E' ? "E+00" : kind == '%' ? "%" : "");
    return buf;
}

static int format(Slk *w, char *s)
{
    char *f, *q, buf[40];
    const char *code = NULL;
    u32 whole = 0, c0, c1, picture = 0;
    int align = FM_ALIGN_AUTO, any = 0, look = 0;
    CaStore *st = &w->b->sheet[w->sheet]->st;
    CaCell c;
    CaCol col;

    while ((f = field(&s)) != NULL)
        switch (*f) {
        case 'X':
            w->x = number(f + 1);
            break;
        case 'Y':
            w->y = number(f + 1);
            break;
        case 'P':
            picture = number(f + 1);
            any = 1;
            break;
        case 'F':
            if (f[1]) {
                code = format_of(f + 1, buf, &align);
                any = 1;
            }
            break;
        case 'C':
            whole = number(f + 1);
            break;
        case 'R':
            return GE_OK;               /* a whole row */
        case 'W':
            c0 = number(f + 1);
            q = strchr(f, ' ');
            c1 = q != NULL ? number(q + 1) : 0;
            q = q != NULL ? strchr(q + 1, ' ') : NULL;
            for (; q != NULL && c0 > 0 && c0 <= c1 && c0 <= FM_COLS; c0++)
                ca_imp_width(w->b, w->sheet, c0 - 1, number(q + 1));
            return GE_OK;
        }
    if (!any || (whole == 0 && (w->x == 0 || w->y == 0)))
        return GE_OK;
    if (picture > 0 && picture < w->pics)
        look = ca_look_with(w->b, w->pic[picture], NULL, CL_ALIGN, (u8)align);
    else
        look = ca_look_with(w->b, 0, code, CL_ALIGN, (u8)align);
    if (look <= 0)
        return GE_OK;
    if (whole > 0) {
        if (whole <= FM_COLS) {
            ca_col_get(w->b->sheet[w->sheet], (u16)(whole - 1), &col);
            col.look = (u16)look;
            return ca_col_set(w->b->sheet[w->sheet], (u16)(whole - 1), &col);
        }
        return GE_OK;
    }
    if (w->x > FM_COLS || w->y > FM_ROWS)
        return GE_OK;
    (void)ca_st_read(st, (u16)(w->y - 1), (u16)(w->x - 1), &c);
    c.look = (u16)look;
    return ca_st_write(st, (u16)(w->y - 1), (u16)(w->x - 1), &c);
}

int ca_slk_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im)
{
    Slk *w = mem_pcalloc(sizeof *w);
    char *s, *f;
    i16 n;
    int rc = GE_OK, more, first = 1, on = 0, skip;

    if (w == NULL)
        return GE_NOMEM;
    w->b = b;
    w->sheet = sheet;
    w->im = im;
    while (rc == GE_OK) {
        n = io_get_line(r, w->line, LINE_MAX_, &more);
        skip = on;                      /* the rest of a line too long */
        on = more && n != GE_EOF;
        if (n < 0 && n != GE_TOOBIG)
            break;
        if (skip)
            continue;
        s = w->line;
        f = field(&s);
        if (first) {
            if (strcmp(f, "ID") != 0)
                rc = GE_FORMAT;
            first = 0;
        } else if (strcmp(f, "C") == 0) {
            rc = cell(w, s);
        } else if (strcmp(f, "F") == 0) {
            rc = format(w, s);
        } else if (strcmp(f, "P") == 0 && s != NULL && *s == 'P') {
            f = field(&s);
            if (w->pics < PICTURES) {
                w->pic[w->pics] = fm_format_ok(f + 1)
                    ? ca_imp_look(b, gus_stricmp(f + 1, "General") == 0
                                  ? "" : f + 1, FM_ALIGN_AUTO) : 0;
                w->pics++;
            }
        } else if (strcmp(f, "E") == 0) {
            break;
        }
    }
    if (first && rc == GE_OK)
        rc = GE_FORMAT;
    mem_pfree(w);
    return rc;
}

#else
typedef int ca_slk_none;
#endif
