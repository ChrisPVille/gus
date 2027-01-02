/* txfind.c -- searching a text for plain strings and regular expressions.
 *
 * TxFind.prog holds
 *   0..3  where a match of a backward search must end, big-endian
 *   4     0 for a plain string, 1 for a regular expression
 *   5     length of the string           5..  the code (see txregex.c)
 *   6..   the string
 * With TXF_NOCASE, letters are stored in lower case.
 *
 * The text is looked at through a window, a static buffer that holds a
 * piece of it. */
#include "tx_fmt.h"
#include "tx_re.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define P_KIND 4
#define P_LEN 5
#define P_STR 6
#define STR_MAX (sizeof ((TxFind *)0)->prog - P_STR)

#define WIN TX_WIN
#define AFTER 128U          /* text kept behind the place looked at, */
#define BEFORE 64U          /* and before it, when searching backwards */

TxWin tx_win;
#define win tx_win

/* Regular expression: nonzero if a match can start with the byte. Plain
 * string: how far the place looked at can move on when this byte is found
 * at the string's last place (searching backwards: at its first); 0 if the
 * string may be here. (Horspool's algorithm.) */
static u8 *table;           /* 256 bytes */
static u16 next_step;       /* the same when it turns out not to be here */
static u8 other_end, other_upper;   /* character at the string's other end */

#ifdef __GNUC__             /* see txbuild.c */
#pragma GCC optimize ("no-ivopts", "no-tree-slsr", "no-tree-forwprop")
#endif

/* ---- the window ---- */

/* Fills the window from position base. */
static void win_load(u32 base)
{
    /* Copying is fast when both addresses are odd or both even. */
    tx_seek(win.t->self, base);
    win.p = win.buf + TX_WIN_PAD + ((base - win.t->self->c.start) & 1);
    win.base = base;
    win.n = tx_read(win.t, base, win.p, WIN);
}

u8 tx_win_at(u32 pos)
{
    if (pos < win.base || pos - win.base >= win.n)
        win_load(pos > BEFORE ? pos - BEFORE : 0);
    return win.p[pos - win.base];
}

int tx_win_word(u32 pos)
{
    u8 c = TX_WIN_AT(pos);

    return gus_isalnum(c) || c == '_' || c >= 128;
}

u32 tx_win_line(u32 pos, u32 limit)
{
    const u8 *p, *end;
    u32 n;

    while (pos < limit) {
        (void)tx_win_at(pos);
        p = win.p + (pos - win.base);
        n = win.n - (pos - win.base);
        n = GUS_MIN(n, limit - pos);
        end = p + n;
        end = tx_scan_byte(p, end, '\n');
        pos += (u32)(end - p);
        if (end < p + n)
            break;
    }
    return pos;
}

/* ---- setting up ---- */

int tx_find_init(TxFind *f, const char *pattern, u16 flags)
{
    size_t n = strlen(pattern), i;

    memset(f, 0, sizeof *f);
    f->flags = flags;
    f->style = -1;
    /* CONTRACT NOTE: an empty pattern, or one with a paragraph mark, which
     * could never match, is refused as malformed. */
    if (n == 0 || strchr(pattern, '\n') != NULL)
        return GE_FORMAT;
    if (flags & TXF_REGEX) {
        f->prog[P_KIND] = 1;
        return tx_re_compile(f->prog + TX_RE_CODE,
                             (u16)(sizeof f->prog - TX_RE_CODE), pattern,
                             flags & TXF_NOCASE);
    }
    if (n > STR_MAX)
        return GE_TOOBIG;
    f->prog[P_LEN] = (u8)n;
    for (i = 0; i < n; i++)
        f->prog[P_STR + i] = (u8)(flags & TXF_NOCASE ?
                                  gus_tolower((u8)pattern[i]) : pattern[i]);
    return GE_OK;
}

void tx_find_start(TxFind *f, u32 from)
{
    f->next = from;
    gus_put32(f->prog, from);
}

/* ---- matching at one place ---- */

typedef struct Search {
    TxFind *f;
    const TxStore *t;
    const u8 *str;          /* plain string */
    u16 len;                /* its length, 0 = regular expression */
    u32 limit;              /* matches end here at the latest */
    u32 left;               /* budget */
    u32 *work;              /* for tx_re_match */
} Search;

static Search se;

static void spend(u32 n)
{
    se.left = se.left > n ? se.left - n : 0;
}

static int match_string(u32 pos)
{
    const u8 *p;
    u16 i;

    if (pos + se.len > se.limit)
        return 0;
    if (pos < win.base || pos + se.len > win.base + win.n)
        win_load(pos > 0 ? pos - 1 : 0);
    p = win.p + (pos - win.base);
    if (se.f->flags & TXF_NOCASE) {
        for (i = 0; i < se.len; i++)
            if ((u8)gus_tolower(p[i]) != se.str[i])
                return 0;
        return 1;
    }
    return memcmp(p, se.str, se.len) == 0;
}

/* The first character from pos to end-1 that is suggested to be deleted, or
 * end. */
static u32 first_deleted(u32 pos, u32 end)
{
    u16 n, attr;

    for (; pos < end; pos += n) {
        n = tx_run(se.t, pos, NULL, (u16)GUS_MIN(end - pos, 0x4000UL), &attr);
        if (n == 0 || (attr & TXA_SUG_DEL))
            break;
    }
    return GUS_MIN(pos, end);
}

/* 1 if the match has a part of a tag like {u+0141}: "1" is not in that. If whole
 * words are wanted, a tag is a letter. */
static int cuts_tag(u32 pos, u32 end, int word)
{
    return tx_tag_edge(se.t, pos, 0) != pos ||
           tx_tag_edge(se.t, end, 0) != end ||
           (word && ((pos > 0 && tx_tag_edge(se.t, pos - 1, 0) != pos - 1) ||
                     tx_tag_edge(se.t, end + 1, 0) != end + 1));
}

/* Tries a match at pos, with all conditions. If only the paragraph's style
 * is wrong, *skip is set: nothing else in the paragraph needs a look. */
static int match_at(u32 pos, int *skip)
{
    TxFind *f = se.f;
    u32 len = se.len, stop;
    u16 steps = 0, attr;
    int ok;

    if ((f->flags & TXF_WORD) && pos > 0 && tx_win_word(pos - 1))
        return 0;
    if (se.len > 0) {
        ok = match_string(pos) &&
             (!(f->flags & TXF_WORD) || !tx_win_word(pos + len));
    } else {
        ok = tx_re_match(f->prog + TX_RE_CODE, f->flags, pos, se.limit,
                         &len, &steps, se.work);
        spend(steps / 4);
    }
    if (!ok)
        return 0;
    if ((f->flags & TXF_NODEL) && len > 0 &&
        (stop = first_deleted(pos, pos + len)) != pos + len) {
        /* An expression may match less than that, too. */
        if (se.len > 0 || stop == pos ||
            !tx_re_match(f->prog + TX_RE_CODE, f->flags, pos, stop, &len,
                         &steps, se.work))
            return 0;
        spend(steps / 4);
    }
    if (cuts_tag(pos, pos + len, (f->flags & TXF_WORD) != 0))
        return 0;
    if (f->attr_mask != 0) {
        attr = TX_WIN_AT(pos) == '\n' ? 0 : tx_attr(se.t, pos);
        if ((attr & f->attr_mask) != f->attr_value)
            return 0;
    }
    if (f->style >= 0 &&
        (tx_para_attr(se.t, pos) & TXP_STYLE) != (u16)f->style) {
        *skip = 1;
        return 0;
    }
    f->pos = pos;
    f->len = len;
    return 1;
}

/* ---- scanning ---- */

static void set_step(u8 c, u16 step)
{
    table[c] = (u8)step;
    if (se.f->flags & TXF_NOCASE)
        table[gus_toupper(c)] = (u8)step;
}

/* Fills the table. Returns 0 if a match need not start with any byte. */
static int make_table(int back)
{
    const u16 n = se.len;
    u16 i;
    u8 c;

    if (n == 0)
        return tx_re_first(se.f->prog + TX_RE_CODE, se.f->flags, table);
    memset(table, n, 256);
    next_step = n;
    for (i = n; i > 0; i--) {
        c = se.str[back ? i - 1 : n - i];
        if (i > 1 && c == se.str[back ? 0 : n - 1])
            next_step = (u16)(i - 1);
        set_step(c, (u16)(i - 1));
    }
    other_end = other_upper = se.str[back ? n - 1 : 0];
    if (se.f->flags & TXF_NOCASE)
        other_upper = (u8)gus_toupper(other_end);
    return 1;
}

/* First byte in [p, end) whose place in the table is not 0, or end. */
static const u8 *skip_zero(const u8 *p, const u8 *end, const u8 *tab)
{
    u16 k;

    for (k = (u16)((u16)(end - p) >> 2); k != 0; k--) {
        if (tab[*p] != 0)
            return p;
        p++;
        if (tab[*p] != 0)
            return p;
        p++;
        if (tab[*p] != 0)
            return p;
        p++;
        if (tab[*p] != 0)
            return p;
        p++;
    }
    while (p < end && tab[*p] == 0)
        p++;
    return p;
}

/* Moves p, the place of the string's last character, to where its last and
 * its first character match; or to end or beyond. */
static const u8 *skip_string(const u8 *p, const u8 *end, const u8 *tab,
                             u16 last)
{
    const u8 a = other_end, b = other_upper;
    const i16 back = (i16)-(i16)last;
    const u16 again = next_step;
    u16 step;
    u8 c;

    while (p < end) {
        step = tab[*p];
        if (step == 0) {
            c = p[back];
            if (c == a || c == b)
                break;
            step = again;
        }
        p += step;
    }
    return p;
}

static int scan_forward(void)
{
    TxFind *f = se.f;
    const u8 *p, *q, *end, *const tab = table;
    u32 pos = f->next, n;
    const u32 stop = tx_len(se.t);
    const u16 last = (u16)(se.len > 0 ? se.len - 1 : 0);
    const int by_byte = make_table(0);
    int skip;

    while (pos + last < stop) {
        if (se.left == 0) {
            f->next = pos;
            return GE_BUSY;
        }
        /* p is the byte that decides about a match at pos. */
        if (pos < win.base || pos + last - win.base >= win.n)
            win_load(pos > 0 ? pos - 1 : 0);
        p = win.p + (pos + last - win.base);
        n = win.n - (pos + last - win.base);
        end = p + GUS_MIN(n, se.left);
        q = p;
        if (last > 0)
            q = skip_string(p, end, tab, last);
        else if (se.len > 0 && !(f->flags & TXF_NOCASE))
            q = tx_scan_byte(p, end, se.str[0]);
        else if (se.len > 0)
            while (q < end && tab[*q] != 0)
                q++;
        else if (by_byte)
            q = skip_zero(p, end, tab);
        pos += (u32)(q - p);
        spend((u32)(q - p));
        if (q >= end)
            continue;
        skip = 0;
        if (match_at(pos, &skip)) {
            f->next = pos + (f->len > 0 ? f->len : 1);
            return GE_OK;
        }
        spend(1);
        pos = skip ? tx_para_end(se.t, pos) + 1 : pos + 1;
    }
    f->next = stop;
    return GE_NOTFOUND;
}

/* The same backwards: p is one past the place of the first character. */
static const u8 *skip_back(const u8 *p, const u8 *begin, const u8 *tab)
{
    const u8 a = other_end, b = other_upper;
    const u8 *const stop = win.p + win.n;
    const u16 ahead = (u16)(se.len - 1), again = next_step;
    u16 step;

    while (p > begin) {
        step = tab[*--p];
        if (step == 0) {
            if (p + ahead >= stop || p[ahead] == a || p[ahead] == b)
                return p + 1;
            step = again;
        }
        p -= step;
        p++;
    }
    return p;
}

/* f->next is one past the next place to try. */
static int scan_back(void)
{
    TxFind *f = se.f;
    const u8 *p, *q, *begin, *const tab = table;
    u32 pos = GUS_MIN(f->next, tx_len(se.t)), n;
    const int by_byte = make_table(1);
    int skip;

    while (pos > 0) {
        if (se.left == 0) {
            f->next = pos;
            return GE_BUSY;
        }
        if (pos - 1 < win.base || pos - 1 - win.base >= win.n)
            win_load(pos + AFTER > WIN ? pos + AFTER - WIN : 0);
        p = win.p + (pos - win.base);
        n = pos - win.base;
        begin = p - GUS_MIN(n, se.left);
        q = p;
        if (se.len > 0) {
            q = skip_back(p, begin, tab);
        } else if (by_byte) {
            while (q > begin && tab[q[-1]] == 0)
                q--;
        }
        n = (u32)(p - q);
        pos -= GUS_MIN(n, pos);
        spend(n);
        if (q <= begin)
            continue;
        pos--;
        skip = 0;
        if (match_at(pos, &skip)) {
            tx_find_start(f, pos);      /* the next one ends before it */
            return GE_OK;
        }
        spend(1);
        if (skip)
            pos = tx_para_start(se.t, pos);
    }
    f->next = 0;
    return GE_NOTFOUND;
}

/* The memory of a slice: expressions need more. */
static int begin(int is_re)
{
    u8 *p = (u8 *)mem_palloc((u16)(is_re ? TX_WIN_ALL + 256 + TX_RE_WORK
                                         : TX_WIN_ALL + 256));

    if (p == NULL)
        return 0;
    win.buf = p;
    table = p + TX_WIN_ALL;
    se.work = (u32 *)(void *)(table + 256);
    return 1;
}

int tx_find_next(TxFind *f, const TxStore *t, u32 budget)
{
    int rc;

    if (!begin(f->prog[P_KIND]))
        return GE_NOMEM;
    se.f = f;
    se.t = t;
    se.str = f->prog + P_STR;
    se.len = f->prog[P_KIND] ? 0 : f->prog[P_LEN];
    se.limit = tx_len(t);
    se.left = GUS_MAX(budget, 1);
    win.t = t;
    win.base = 0;
    win.n = 0;
    if (!(f->flags & TXF_BACK)) {
        rc = scan_forward();
    } else {
        se.limit = GUS_MIN(se.limit, gus_get32(f->prog));
        rc = scan_back();
    }
    mem_pfree(win.buf);
    win.n = 0;
    return rc;
}
