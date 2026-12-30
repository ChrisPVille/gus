/* pr_hyph.c -- hyphenation by Liang's algorithm (PR-15).
 *
 * The patterns are in pr_hytab.c, in the form that tools/mkhyph.py describes.
 * There they are constants of a section of GUS.EXE; a word is hyphenated at
 * most line ends, and the section would push the layout out of the overlay
 * area each time. So on DOS they are copied to a memory block when hyphenation
 * begins. The build host does the same, for its tests. */
#include "pr_int.h"
#include <string.h>

#define NO_NODE 0xFFFFU
#define E_LAST 0x80             /* the byte that begins an edge */
#define E_VALUE 0x40
#define E_NODE 0x20
#define E_LETTER 0x1F

static u8 opened;
#ifdef PR_COPY_TABLES
static MemH copy;
static u16 place[PR_HY_PARTS];
#endif

u8 pr_without_more;

int pr_hyph_open(void)
{
    if (pr_without_more) {
        opened++;
        return GE_OK;
    }
#ifdef PR_COPY_TABLES
    if (opened == 0) {
        copy = mem_alloc(PR_HYPH_SIZE);
        if (copy == 0)
            return GE_NOMEM;
        pr_hytab_copy((u8 *)mem_lock(copy), place);
        mem_unlock(copy);
    }
#endif
    opened++;
    return GE_OK;
}

void pr_hyph_close(void)
{
    if (opened == 0 || --opened > 0)
        return;
#ifdef PR_COPY_TABLES
    mem_free(copy);
    copy = 0;
#endif
}

/* The tables; good until tables_done(). */
static void tables(PrHyTab *t)
{
#ifdef PR_COPY_TABLES
    const u8 *p = (const u8 *)mem_lock(copy);

    t->root = (const u16 *)(const void *)(p + place[PR_HY_ROOT]);
    t->heads = (const u16 *)(const void *)(p + place[PR_HY_HEADS]);
    t->lists = p + place[PR_HY_LISTS];
    t->words = p + place[PR_HY_WORDS];
    t->trie = p + place[PR_HY_TRIE];
#else
    pr_hytab_get(t);
#endif
}

static void tables_done(void)
{
#ifdef PR_COPY_TABLES
    mem_unlock(copy);
#endif
}

/* Looks a word (letters 1..26) up among the exceptions. If it is there, puts
 * its breaks into v like the digits of patterns and returns 1. */
static int exception(const u8 *words, const u8 *w, u16 n, u8 *v)
{
    u16 i;

    for (; *words != 0; words += *words + 1) {
        if (*words != n)
            continue;
        for (i = 0; i < n && (words[i + 1] & E_LETTER) == w[i]; i++)
            ;
        if (i < n)
            continue;
        for (i = 0; i < n; i++)
            v[i + 2] = (u8)(words[i + 1] >> 7);
        return 1;
    }
    return 0;
}

/* Raises the numbers around a pattern that ends before position end. p is at
 * its value; returns where the edge goes on. */
static const u8 *apply(const PrHyTab *t, const u8 *p, u8 *v, u16 end)
{
    const u8 *l;
    u16 i = *p++;
    u8 b;

    if (i < 0x80) {
        v += end - (i & 7);
        i >>= 3;
        if (*v < i)
            *v = (u8)i;
        return p;
    }
    i &= 0x7F;
    if (i == 0x7F)
        i = (u16)(i + *p++);
    l = t->lists + t->heads[i];
    do {
        b = *l++;
        i = (u16)(end - (b & 15));
        if (v[i] < ((b >> 4) & 7))
            v[i] = (u8)((b >> 4) & 7);
    } while (!(b & 0x80));
    return p;
}

/* Applies all patterns that begin with the letter s[0]. s ends with a 0 and v
 * belongs to it: v[i] is what comes before letter i. */
static void match(const PrHyTab *t, const u8 *s, const u8 *end, u8 *v)
{
    const u8 *p;
    u16 at = t->root[*s], n = 1;
    u8 b, c;

    if (at == NO_NODE)
        return;
    p = t->trie + at;
    for (; s + n < end; n++) {
        c = s[n];
        for (;;) {              /* the edge with this letter */
            b = *p++;
            if ((b & E_LETTER) >= c)
                break;
            if (b & E_LAST)
                return;
            if ((b & E_VALUE) && *p++ == 0xFF)
                p++;
            if ((b & E_NODE) && !(*p++ & 0x80))
                p++;
        }
        if ((b & E_LETTER) != c)
            return;
        if (b & E_VALUE)
            p = apply(t, p, v, (u16)(n + 1));
        if (!(b & E_NODE))
            return;
        if (*p & 0x80)
            p += 1 + (*p & 0x7F);
        else
            p = t->trie + (u16)((u16)(p[0] << 8) | p[1]);
    }
}

int pr_hyph_word(const u8 *word, u16 n, u8 *at)
{
    static u8 w[PR_HYPH_WORD + 2], v[PR_HYPH_WORD + 3];
    PrHyTab t;
    u16 i;
    int found = 0;

    if (opened == 0 || pr_without_more || n < 5 || n > PR_HYPH_WORD)
        return 0;
    w[0] = w[n + 1] = 0;
    for (i = 0; i < n; i++) {
        w[i + 1] = (u8)((word[i] | 32) - 'a' + 1);
        if (w[i + 1] < 1 || w[i + 1] > 26)
            return 0;
    }
    memset(v, 0, sizeof v);
    tables(&t);
    if (!exception(t.words, w + 1, n, v))
        for (i = 0; i <= n; i++)
            match(&t, w + i, w + n + 2, v + i);
    tables_done();
    for (i = 2; i + 3 <= n; i++)
        if (v[i + 1] & 1)
            at[found++] = (u8)i;
    return found;
}
