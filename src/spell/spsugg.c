/* spsugg.c -- suggestions for a misspelled word: every word one step away
 * is tried in the dictionary. */
#include "sp_int.h"
#include "guscore.h"
#include <string.h>

typedef struct Found {
    char (*out)[SP_WORD_MAX + 1];
    int count, max;
    const u8 *word;         /* the original, for its capitals */
    u8 n;
    u8 cls;
    u8 tail;                /* bytes of a possessive ending after word[n] */
} Found;

/* Changes in the first letter are tried last: they are rarer mistakes, and
 * cost a disk read each. This is the k-th of n positions to try. */
#define PLACE(k, n) ((u8)((k) + 1 == (n) ? 0 : (k) + 1))

/* Finds the letters text[0..n) in the dictionaries, in any form. */
static int find_form(const u8 *text, u8 n, u8 *out)
{
    SpWord w;

    return sp_prepare(&w, text, n) &&
           (spd_form(&w, out) == 1 || spl_form(&sp_personal, &w, out));
}

/* Adds a suggestion of n bytes unless it is there already. */
static void add(Found *f, const u8 *s, u8 n)
{
    char *o;
    u8 i, lower = 1;
    int k;

    if (n + f->tail > SP_WORD_MAX || f->count == f->max)
        return;
    o = f->out[f->count];
    for (i = 0; i < n; i++)
        if (gus_isupper(s[i]))
            lower = 0;
    for (i = 0; i < n; i++)
        o[i] = (char)(f->cls == SP_UPPER ||
                      (f->cls == SP_CAP && lower && i == 0)
                      ? gus_toupper(s[i]) : s[i]);
    memcpy(o + n, f->word + f->n, f->tail);
    o[n + f->tail] = '\0';
    if (n == f->n && memcmp(o, f->word, n) == 0)
        return;
    for (k = 0; k < f->count; k++)
        if (strcmp(f->out[k], o) == 0)
            return;
    f->count++;
}

/* Suggests the candidate if it is a word. Returns 0 when there is no need
 * to go on. */
static int attempt(Found *f, const u8 *cand, u8 n)
{
    u8 form[SP_WORD_MAX];

    if (n >= 2 && n <= SP_WORD_MAX && find_form(cand, n, form))
        add(f, form, n);
    return f->count < f->max;
}

static void apostrophes(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX + 1], i;

    for (i = 1; i < n; i++) {
        memcpy(c, low, i);
        c[i] = '\'';
        memcpy(c + i + 1, low + i, (u16)(n - i));
        if (!attempt(f, c, (u8)(n + 1)))
            return;
    }
}

static void swaps(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX], k, i;

    for (k = 0; k + 1 < n; k++) {
        i = PLACE(k, n - 1);
        if (low[i] == low[i + 1])
            continue;
        memcpy(c, low, n);
        c[i] = low[i + 1];
        c[i + 1] = low[i];
        if (!attempt(f, c, n))
            return;
    }
}

static void drops(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX], k, i;

    for (k = 0; k < n; k++) {
        i = PLACE(k, n);
        if (i + 1 < n && low[i] == low[i + 1])
            continue;           /* the same as dropping the next */
        memcpy(c, low, i);
        memcpy(c + i, low + i + 1, (u16)(n - i - 1));
        if (!attempt(f, c, (u8)(n - 1)))
            return;
    }
}

static void changes(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX], k, i, x;

    memcpy(c, low, n);
    for (k = 0; k < n; k++) {
        i = PLACE(k, n);
        for (x = 'a'; x <= 'z'; x++) {
            c[i] = x;
            if (x != low[i] && !attempt(f, c, n))
                return;
        }
        c[i] = low[i];
    }
}

static void inserts(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX + 1], k, i, x;

    for (k = 0; k <= n; k++) {
        i = PLACE(k, n + 1);
        memcpy(c, low, i);
        memcpy(c + i + 1, low + i, (u16)(n - i));
        for (x = 'a'; x <= 'z'; x++) {
            c[i] = x;           /* before the same letter: as after it */
            if ((i == n || x != low[i]) && !attempt(f, c, (u8)(n + 1)))
                return;
        }
    }
}

/* Half of a split word: of the many short entries of a dictionary only the
 * everyday ones make sense here. */
static int find_part(const u8 *p, u8 n, u8 *out)
{
    static const char ones[] = "ai";
    static const char twos[] =
        "am an as at be by do go he if in is it me my no of on or so to up us we ";
    u8 i;

    memcpy(out, p, n);
    if (n == 1)
        return strchr(ones, p[0]) != NULL;
    if (n > 2)
        return find_form(p, n, out);
    for (i = 0; twos[i] != '\0'; i = (u8)(i + 3))
        if ((u8)twos[i] == p[0] && (u8)twos[i + 1] == p[1])
            return 1;
    return 0;
}

static void splits(Found *f, const u8 *low, u8 n)
{
    u8 c[SP_WORD_MAX + 1], i;

    if (n >= SP_WORD_MAX)
        return;
    for (i = 1; i < n && f->count < f->max; i++) {
        if (find_part(low, i, c) &&
            find_part(low + i, (u8)(n - i), c + i + 1)) {
            c[i] = ' ';
            add(f, c, (u8)(n + 1));
        }
    }
}

/* CONTRACT NOTE: before the words at distance 1 come the word itself with
 * other capitals ("london": London) and with an apostrophe ("dont": don't).
 * The possessive of a misspelled word gets possessives. */
int sp_suggest(const u8 *word, u16 n, char out[][SP_WORD_MAX + 1], int max)
{
    typedef void Step(Found *f, const u8 *low, u8 n);
    static Step *const steps[] = {
        apostrophes, swaps, drops, changes, inserts, splits
    };
    Found f;
    SpWord w;
    u16 i;

    if (!sp_is_open() || max <= 0 || !sp_prepare(&w, word, n))
        return 0;
    f.out = out;
    f.count = 0;
    f.max = max;
    f.word = word;
    f.tail = (u8)(n > 3 && w.low[n - 2] == '\'' && w.low[n - 1] == 's' ? 2 : 0);
    if (!sp_prepare(&w, word, (u16)(n - f.tail)))
        return 0;
    f.n = w.n;
    f.cls = w.cls;
    attempt(&f, w.low, w.n);
    for (i = 0; i < GUS_COUNT(steps) && f.count < max; i++)
        steps[i](&f, w.low, w.n);
    return f.count;
}
