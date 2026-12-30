/* txtable.c -- tables in a text (WR-15): paragraphs of the styles tr and th
 * that follow each other, their cells separated by TABs, and in front of them,
 * if anything about the table was set, a paragraph of the style "table" whose
 * text says it (docs/formats/gw.md). */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define PIECE 128
#define DEF_MAX 200

int tx_is_row(u16 pattr)
{
    const u16 id = pattr & TXP_STYLE;

    return id == TXS_TR || id == TXS_TH;
}

int tx_is_table_def(const TxDoc *d, u16 pattr)
{
    const u16 id = pattr & TXP_STYLE;
    const char *s = id >= TXS_USER ? tx_style_name(d, id) : NULL;

    return s != NULL && strcmp(s, "table") == 0;
}

/* ================= words ================= */

/* The word "key=..." in s, or NULL; *n is its length. */
static const char *find_word(const char *s, const char *key, u16 *n)
{
    const u16 k = (u16)strlen(key);

    while (*s) {
        while (*s == ' ')
            s++;
        for (*n = 0; s[*n] && s[*n] != ' '; ++*n)
            ;
        if (*n > k && gus_strnicmp(s, key, k) == 0 && s[k] == '=')
            return s;
        s += *n;
    }
    return NULL;
}

int tx_word_get(const char *s, const char *key, char *buf, u16 size)
{
    u16 n, k = (u16)(strlen(key) + 1);

    s = find_word(s, key, &n);
    if (s == NULL)
        return 0;
    n = (u16)GUS_MIN(n - k, size - 1);
    memcpy(buf, s + k, n);
    buf[n] = 0;
    return 1;
}

int tx_word_set(char *s, u16 size, const char *key, const char *value)
{
    u16 n, len = (u16)strlen(s), at;
    const char *p = find_word(s, key, &n);

    if (p != NULL) {
        at = (u16)(p - s);
        if (s[at + n] == ' ')
            n++;
        else if (at > 0)
            at--, n++;
        memmove(s + at, s + at + n, (u16)(len - at - n + 1));
        len = (u16)(len - n);
    }
    if (value == NULL)
        return 1;
    if (len + strlen(key) + strlen(value) + 3 > size)
        return 0;
    gus_fmt(s + len, (u16)(size - len), "%s%s=%s", len ? " " : "", key,
            value);
    return 1;
}

/* ================= cells ================= */

u16 tx_row_cells(const TxStore *t, u32 pos)
{
    u8 buf[PIECE];
    u32 end = tx_para_end(t, pos);
    u16 n, i, cells = 1;

    pos = tx_para_start(t, pos);
    while (pos < end) {
        n = tx_read(t, pos, buf, (u16)GUS_MIN(end - pos, PIECE));
        for (i = 0; i < n; i++)
            cells = (u16)(cells + (buf[i] == '\t'));
        pos += n;
    }
    return cells;
}

u32 tx_cell_end(const TxStore *t, u32 pos)
{
    u8 buf[PIECE];
    u16 n, i;

    while ((n = tx_read(t, pos, buf, PIECE)) > 0) {
        for (i = 0; i < n; i++)
            if (buf[i] == '\t' || buf[i] == '\n')
                return pos + i;
        pos += n;
    }
    return pos;
}

u32 tx_cell_at(const TxStore *t, u32 pos, u16 *col)
{
    u32 at = tx_para_start(t, pos), end;

    for (*col = 0; (end = tx_cell_end(t, at)) < pos; ++*col)
        at = end + 1;
    return at;
}

int tx_cell_pos(const TxStore *t, u32 row, u16 col, u32 *from, u32 *to)
{
    *from = tx_para_start(t, row);
    *to = tx_cell_end(t, *from);
    while (col > 0 && tx_char(t, *to) == '\t') {
        *from = *to + 1;
        *to = tx_cell_end(t, *from);
        col--;
    }
    return col == 0;
}

/* ================= tables ================= */

/* A length in tenths of a millimetre: "20mm", "1.5in", "30pt"; 0 if it is
 * none. */
i32 tx_length(const char *s)
{
    u32 v = 0;
    int dot = 0;

    if (!gus_isdigit((u8)*s))
        return -1;
    for (; gus_isdigit((u8)*s) || (*s == '.' && !dot); s++) {
        if (*s == '.') {
            dot = 1;
            continue;
        }
        if (dot > 2 || v > 100000UL)
            return -1;
        v = v * 10 + (u32)(*s - '0');
        dot += dot != 0;
    }
    for (dot = dot == 0 ? 1 : dot; dot < 3; dot++)
        v *= 10;                /* hundredths */
    if (gus_stricmp(s, "in") == 0)
        v = v * 254 / 10;
    else if (gus_stricmp(s, "pt") == 0)
        v = v * 254 / 720;
    else if (gus_stricmp(s, "mm") != 0)
        return -1;
    v = (v + 5) / 10;
    return v > 9999 ? -1 : (i32)v;
}

/* Part i of a list with commas, "" if there is none. */
static void part_of(const char *s, int i, char *buf, u16 size)
{
    u16 n = 0;

    for (; i > 0 && *s; s++)
        i -= *s == ',';
    if (i == 0)
        for (; s[n] && s[n] != ',' && n < size - 1; n++)
            buf[n] = s[n];
    buf[n] = 0;
}

void tx_table_parse(const char *def, TxTable *t)
{
    char v[DEF_MAX], one[12];
    const char *p;
    i32 k;
    int i;

    memset(t->width, 0, sizeof t->width);
    memset(t->part, 0, sizeof t->part);
    memset(t->align, 0, sizeof t->align);
    t->rules = TXR_ALL;
    if (tx_word_get(def, "rules", v, sizeof v))
        t->rules = (u8)(gus_stricmp(v, "none") == 0 ? TXR_NONE
                        : gus_stricmp(v, "rows") == 0 ? TXR_ROWS
                        : gus_stricmp(v, "box") == 0 ? TXR_BOX : TXR_ALL);
    if (tx_word_get(def, "cols", v, sizeof v))
        for (i = 0; i < TX_COLS; i++) {
            part_of(v, i, one, sizeof one);
            t->width[i] = (u16)GUS_MAX(tx_length(one), 0);
            p = one + strlen(one);
            if (p > one && p[-1] == '*') {
                k = 1;
                if (gus_isdigit((u8)one[0]))
                    (void)gus_atoi(one, &k);
                t->part[i] = (u8)GUS_MAX(1, GUS_MIN(k, 99));
            }
        }
    if (tx_word_get(def, "align", v, sizeof v))
        for (i = 0; i < TX_COLS; i++) {
            part_of(v, i, one, sizeof one);
            t->align[i] = (u8)(one[0] == 'l' ? 1 : one[0] == 'c' ? 2
                               : one[0] == 'r' ? 3 : 0);
        }
}

void tx_table_format(const TxTable *t, char *def, u16 size)
{
    char v[DEF_MAX];
    u16 n = 0;
    int i, any = 0;

    v[0] = 0;
    for (i = 0; i < (int)t->cols && i < TX_COLS; i++) {
        any |= t->width[i] != 0 || t->part[i] != 0;
        if (i > 0)
            v[n++] = ',';
        if (t->width[i] != 0)
            n = (u16)(n + gus_fmt(v + n, (u16)(DEF_MAX - n), "%u.%umm",
                                  (unsigned)t->width[i] / 10,
                                  (unsigned)t->width[i] % 10));
        else if (t->part[i] > 1)
            n = (u16)(n + gus_fmt(v + n, (u16)(DEF_MAX - n), "%u*",
                                  (unsigned)t->part[i]));
        else
            n = (u16)(n + gus_fmt(v + n, (u16)(DEF_MAX - n), "%s",
                                  t->part[i] ? "*" : "auto"));
    }
    (void)tx_word_set(def, size, "cols", any ? v : NULL);
    for (i = any = 0; i < (int)t->cols && i < TX_COLS; i++) {
        any |= t->align[i];
        v[2 * i] = "-lcr"[t->align[i]];
        v[2 * i + 1] = ',';
    }
    v[i > 0 ? 2 * i - 1 : 0] = 0;
    (void)tx_word_set(def, size, "align", any ? v : NULL);
    (void)tx_word_set(def, size, "rules", t->rules == TXR_ROWS ? "rows"
                      : t->rules == TXR_BOX ? "box"
                      : t->rules == TXR_NONE ? "none" : NULL);
}

u16 tx_def_text(const TxDoc *d, u32 pos, char *buf, u16 size)
{
    const u32 from = tx_para_start(d->text, pos);
    u16 n = tx_read(d->text, from, (u8 *)buf,
                    (u16)GUS_MIN(tx_para_end(d->text, pos) - from,
                                 (u32)size - 1));

    buf[n] = 0;
    return n;
}

int tx_table_at(const TxDoc *d, u32 pos, TxTable *t)
{
    const TxStore *s = d->text;
    char def[DEF_MAX];
    u32 at, len = tx_len(s);
    u16 n;

    memset(t, 0, sizeof *t);
    if (tx_is_table_def(d, tx_para_attr(s, pos))) {
        pos = tx_para_end(s, pos) + 1;
        if (pos >= len)
            return 0;
    }
    if (!tx_is_row(tx_para_attr(s, pos)))
        return 0;
    at = tx_para_start(s, pos);
    while (at > 0 && tx_is_row(tx_attr(s, at - 1)))
        at = tx_para_start(s, at - 1);
    t->from = t->def = at;
    def[0] = 0;
    if (at > 0 && tx_is_table_def(d, tx_attr(s, at - 1))) {
        t->def = tx_para_start(s, at - 1);
        (void)tx_def_text(d, t->def, def, sizeof def);
    }
    tx_table_parse(def, t);
    for (; at < len && tx_is_row(tx_para_attr(s, at));
         at = tx_para_end(s, at) + 1) {
        n = tx_row_cells(s, at);
        t->cols = (u8)GUS_MIN(GUS_MAX(n, (u16)t->cols), TX_COLS);
        if (t->rows == t->head &&
            (tx_para_attr(s, at) & TXP_STYLE) == TXS_TH)
            t->head++;
        t->rows++;
    }
    t->to = at;
    return 1;
}
