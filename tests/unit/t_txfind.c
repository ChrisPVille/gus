/* t_txfind.c -- searching: plain strings, regular expressions, options,
 * filters, slices. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gustext.h"
#include "gtest.h"

static TxFind f;
static u32 seed = 1;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

/* Appends text; '\n' ends a paragraph with the attribute pattr. */
static void add(TxStore *t, const char *s, u16 attr, u16 pattr)
{
    const char *q;

    while (*s != '\0') {
        for (q = s; *q != '\0' && *q != '\n'; q++)
            ;
        CHECK_EQ(tx_insert(t, tx_len(t) - 1, (const u8 *)s, (u16)(q - s),
                           attr), GE_OK);
        if (*q == '\n') {
            CHECK_EQ(tx_insert(t, tx_len(t) - 1, (const u8 *)"\n", 1,
                               pattr), GE_OK);
            q++;
        }
        s = q;
    }
}

static TxStore *text(const char *s)
{
    TxStore *t;

    CHECK_EQ(tx_new(&t), GE_OK);
    add(t, s, 0, 0);
    return t;
}

/* All matches in t as "pos+len pos+len ...". */
static const char *all(const TxStore *t, const char *pat, u16 flags)
{
    static char out[400];
    char *q = out;
    int rc = tx_find_init(&f, pat, flags), n = 0;

    out[0] = '\0';
    if (rc != GE_OK) {
        gus_fmt(out, sizeof out, "error %d", rc);
        return out;
    }
    tx_find_start(&f, flags & TXF_BACK ? tx_len(t) : 0);
    while ((rc = tx_find_next(&f, t, 1000000UL)) == GE_OK && n++ < 30)
        q += gus_fmt(q, 20, "%lu+%lu ", (unsigned long)f.pos,
                     (unsigned long)f.len);
    if (q > out)
        q[-1] = '\0';
    CHECK_EQ(rc, GE_NOTFOUND);
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_NOTFOUND);
    CHECK_EQ(mem_locks(), 0);
    return out;
}

static void is(const char *s, const char *pat, u16 flags, const char *want)
{
    TxStore *t = text(s);
    const char *got = all(t, pat, flags);

    if (strcmp(got, want) != 0)
        printf("  /%s/ flags %x in \"%s\"\n", pat, (unsigned)flags, s);
    CHECK_STR(got, want);
    tx_free(t);
}

static void re(const char *s, const char *pat, const char *want)
{
    is(s, pat, TXF_REGEX, want);
}

static void test_plain(void)
{
    is("one two one", "one", 0, "0+3 8+3");
    is("one two one", "One", 0, "");
    is("One two oNE", "onE", TXF_NOCASE, "0+3 8+3");
    is("aaaaa", "aa", 0, "0+2 2+2");
    is("a.b*c", ".b*", 0, "1+3");
    is("ab\ncd", "bc", 0, "");
    is("ab\nab", "ab", 0, "0+2 3+2");
    is("x", "x", 0, "0+1");
    is("", "x", 0, "");
    is("caf\xC3\xA9", "\xA9", 0, "4+1");
    is("cat concat cat. cat_ (cat)", "cat", TXF_WORD, "0+3 11+3 22+3");
    is("Cat cats", "cat", TXF_WORD | TXF_NOCASE, "0+3");
    is("a-b a-bc", "a-b", TXF_WORD, "0+3");
}

static void test_back(void)
{
    is("one two one", "one", TXF_BACK, "8+3 0+3");
    is("aaaaa", "aa", TXF_BACK, "3+2 1+2");
    is("One oNE", "one", TXF_BACK | TXF_NOCASE, "4+3 0+3");
    is("cat cats cat", "cat", TXF_BACK | TXF_WORD, "9+3 0+3");
    is("ab12cd345", "\\d+", TXF_BACK | TXF_REGEX, "8+1 7+1 6+1 3+1 2+1");
    is("ab ab\nab", "^ab", TXF_BACK | TXF_REGEX, "6+2 0+2");
    is("ab\nb", "b*", TXF_BACK | TXF_REGEX, "4+0 3+1 2+0 1+1 0+0");
}

static void test_from(void)
{
    TxStore *t = text("one two one two");

    CHECK_EQ(tx_find_init(&f, "one", 0), GE_OK);
    tx_find_start(&f, 1);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_OK);
    CHECK_EQ(f.pos, 8);
    tx_find_start(&f, 9);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_NOTFOUND);
    tx_find_start(&f, 99);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_NOTFOUND);
    /* Backwards a match ends at the starting place at the latest. */
    CHECK_EQ(tx_find_init(&f, "one", TXF_BACK), GE_OK);
    tx_find_start(&f, 11);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_OK);
    CHECK_EQ(f.pos, 8);
    tx_find_start(&f, 10);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_OK);
    CHECK_EQ(f.pos, 0);
    tx_find_start(&f, 0);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_NOTFOUND);
    tx_find_start(&f, 9999);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_OK);
    CHECK_EQ(f.pos, 8);
    CHECK_EQ(tx_find_init(&f, "tw\\w*", TXF_BACK | TXF_REGEX), GE_OK);
    tx_find_start(&f, 6);
    CHECK_EQ(tx_find_next(&f, t, 100), GE_OK);
    CHECK_EQ(f.pos, 4);
    CHECK_EQ(f.len, 2);
    tx_free(t);
}

static void test_regex(void)
{
    re("abc", ".", "0+1 1+1 2+1");
    re("a\tb\n", "a.b", "0+3");
    re("cat cut cot", "c[au]t", "0+3 4+3");
    re("a1-]^", "[^a1]", "2+1 3+1 4+1");
    re("a]b", "[]]", "1+1");
    re("a]b", "[^]]+", "0+1 2+1");
    re("a-b", "[a-]+", "0+2");
    re("x\\y", "[\\\\]", "1+1");
    re("a9_ B", "[\\d_]+", "1+2");
    re("a9_ B\xE9", "\\w+", "0+3 4+2");
    re("a \t b", "\\s+", "1+3");
    re("a12b3", "\\d", "1+1 2+1 4+1");
    re("a.b", "\\.", "1+1");
    re("abbb ac a", "ab*", "0+4 5+1 8+1");
    re("abbb ac", "ab+", "0+4");
    re("abbb ac", "ab?", "0+2 5+1");
    re("ab", "ab?b", "0+2");
    re("aaab", "a*ab", "0+4");
    re("aaa", "a+a", "0+3");
    re("cat dog cow", "cat|cow", "0+3 8+3");
    re("abc", "a(b|x)c", "0+3");
    re("abab x ab", "(ab)+", "0+4 7+2");
    re("xababy", "x(ab)*y", "0+6");
    re("xy", "x(ab)*y", "0+2");
    re("xy xaby", "x(ab)?y", "0+2 3+4");
    re("foobar foo", "foo(bar|)", "0+6 7+3");
    re("abcd", "a(b(c|d))+", "0+3");
    re("aXbXc", "(a|b)X", "0+2 2+2");
    re("ab", "a||b", "0+1 1+0 2+0");
    re("2026-12-29", "\\d+-(\\d\\d)-\\d+", "0+10");
    re("x+y", "x\\+y", "0+3");
    /* The first alternative that works, not the longest. */
    re("abc", "a|ab|abc", "0+1");
    re("aabb", "(a|ab)(b|bb)", "1+2");
}

static void test_anchors(void)
{
    re("ab\nab ab\n\nb", "^ab", "0+2 3+2");
    re("ab\nab ab", "ab$", "0+2 6+2");
    re("a\n\nb", "^$", "2+0");
    re("a\n\nb", "^", "0+0 2+0 3+0");
    re("ab\nc", "$", "2+0 4+0");
    re("ab\nba", "^a|a$", "0+1 4+1");
    re("ab\ncd", "b.*c", "");
    re("ab\ncd", "b[^x]c", "");
    re("ab\ncd", "b\\sc", "");
    re("ab\ncd", ".*", "0+2 2+0 3+2 5+0");
}

static void test_empty(void)
{
    re("abb", "b*", "0+0 1+2 3+0");
    re("", "x*", "0+0");
    /* Groups that can match nothing, repeated. */
    re("aab", "(a*)*b", "0+3");
    re("aab", "(a*)+b", "0+3");
    re("aab", "(a|)*b", "0+3");
    re("b", "(|a)+b", "0+1");
    re("xaay", "x((a?)*|q)*y", "0+4");
    re("ab", "()", "0+0 1+0 2+0");
    re("ab", "(^)*a", "0+1");
    is("ab c", "\\w*", TXF_REGEX | TXF_WORD, "0+2 3+1");
}

static void test_options(void)
{
    is("Foo FOO", "fo+", TXF_REGEX | TXF_NOCASE, "0+3 4+3");
    is("abC", "[A-B]+", TXF_REGEX | TXF_NOCASE, "0+2");
    is("aBc", "[^AB]", TXF_REGEX | TXF_NOCASE, "2+1");
    is("cat cats scat", "ca.", TXF_REGEX | TXF_WORD, "0+3");
    /* The end of the word makes the match give back. */
    is("ab-cd", "a[^x]*", TXF_REGEX | TXF_WORD, "0+5");
    is("foob foo", "foo|foob", TXF_REGEX | TXF_WORD, "0+4 5+3");
}

static void test_bad(void)
{
    static const char *const bad[] = {
        "", "a\nb", "*", "a**", "+a", "a|*", "(", "(a", "a)", ")", "[",
        "[a", "[]", "[^]", "[b-a]", "[a-\\d]", "\\", "[\\", "^*", "$+",
        "a?*", "(?a)"
    };
    static char big[600];
    u16 i;

    for (i = 0; i < GUS_COUNT(bad); i++) {
        if (tx_find_init(&f, bad[i], TXF_REGEX) != GE_FORMAT)
            printf("  /%s/\n", bad[i]);
        CHECK_EQ(tx_find_init(&f, bad[i], TXF_REGEX), GE_FORMAT);
    }
    CHECK_EQ(tx_find_init(&f, "", 0), GE_FORMAT);
    CHECK_EQ(tx_find_init(&f, "a\nb", 0), GE_FORMAT);
    memset(big, 'a', sizeof big - 1);
    CHECK_EQ(tx_find_init(&f, big, 0), GE_TOOBIG);
    CHECK_EQ(tx_find_init(&f, big, TXF_REGEX), GE_TOOBIG);
    big[250] = '\0';
    CHECK_EQ(tx_find_init(&f, big, 0), GE_OK);
    big[125] = '\0';
    CHECK_EQ(tx_find_init(&f, big, TXF_REGEX), GE_OK);
    CHECK_EQ(tx_find_init(&f, "((((((((a))))))))", TXF_REGEX), GE_OK);
    CHECK_EQ(tx_find_init(&f, "(((((((((a)))))))))", TXF_REGEX),
             GE_TOOBIG);
    /* Random patterns either compile or are refused, and come to an end. */
    for (i = 0; i < 300; i++) {
        static const char bits[] = "ab(()))||**++??[]^$.\\-dw";
        TxStore *t;
        u16 k, n = (u16)(1 + rnd(20));
        int rc;

        for (k = 0; k < n; k++)
            big[k] = bits[rnd(sizeof bits - 1)];
        big[n] = '\0';
        rc = tx_find_init(&f, big, (u16)(TXF_REGEX | (i & 1 ? TXF_BACK : 0)));
        CHECK(rc == GE_OK || rc == GE_FORMAT || rc == GE_TOOBIG);
        if (rc != GE_OK)
            continue;
        t = text("abab(a)\n\nb-w");
        tx_find_start(&f, i & 1 ? tx_len(t) : 0);
        for (k = 0; (rc = tx_find_next(&f, t, 5)) != GE_NOTFOUND; k++) {
            CHECK(rc == GE_BUSY || f.pos + f.len < tx_len(t));
            if (k > 200) {
                printf("  /%s/ does not end\n", big);
                CHECK(k <= 200);
                break;
            }
        }
        tx_free(t);
    }
}

static void test_filters(void)
{
    TxStore *t;

    CHECK_EQ(tx_new(&t), GE_OK);
    add(t, "key ", 0, 0);
    add(t, "key ", TXA_BOLD, 0);
    add(t, "key\n", TXA_BOLD | TXA_ITALIC, TXS_H1);
    add(t, "key key\n", 0, TXS_LI);
    add(t, "key\n", TXA_ITALIC, TXS_H1);
    add(t, "key", 0, 0);

    CHECK_EQ(tx_find_init(&f, "key", 0), GE_OK);
    f.attr_mask = f.attr_value = TXA_BOLD;
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 4);
    f.attr_mask = TXA_BOLD | TXA_ITALIC;
    f.attr_value = TXA_ITALIC;
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 20);
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_NOTFOUND);

    CHECK_EQ(tx_find_init(&f, "k\\w+", TXF_REGEX), GE_OK);
    f.style = TXS_LI;
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 12);
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 16);
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_NOTFOUND);

    CHECK_EQ(tx_find_init(&f, "key", TXF_BACK), GE_OK);
    f.style = TXS_H1;
    tx_find_start(&f, tx_len(t));
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 20);
    f.attr_mask = TXA_BOLD;
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_OK);
    CHECK_EQ(f.pos, 0);
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_NOTFOUND);
    /* An empty match at a paragraph mark has no character attributes. */
    CHECK_EQ(tx_find_init(&f, "$", TXF_REGEX), GE_OK);
    f.attr_mask = f.attr_value = 1;
    CHECK_EQ(tx_find_next(&f, t, 1000), GE_NOTFOUND);
    tx_free(t);
}

/* A text over many chunks, with something to find at every distance from
 * their edges and from those of the search's window. */
static void test_borders(void)
{
    TxStore *t;
    static u8 fill[1000];
    u32 pos;
    u16 i, step;
    static const u16 flags[] = { 0, TXF_NOCASE, TXF_REGEX, TXF_BACK,
        TXF_BACK | TXF_NOCASE, TXF_BACK | TXF_REGEX, TXF_WORD };

    memset(fill, '.', sizeof fill);
    for (i = 0; i < sizeof fill; i += 7)
        fill[i] = 'n';
    CHECK_EQ(tx_new(&t), GE_OK);
    for (i = 0; i < 12; i++)
        CHECK_EQ(tx_insert(t, 0, fill, sizeof fill, i & 1), GE_OK);
    step = 1;
#ifndef GUS_HOST
    step = 97;
#endif
    for (pos = 0; pos < 6200; pos += step) {
        CHECK_EQ(tx_insert(t, pos, (const u8 *)"needle", 6, 2), GE_OK);
        i = (u16)(pos % GUS_COUNT(flags));
        CHECK_EQ(tx_find_init(&f, "needle", flags[i]), GE_OK);
        tx_find_start(&f, flags[i] & TXF_BACK ? tx_len(t) : 0);
        if (flags[i] & TXF_WORD && ((pos > 0 && tx_char(t, pos - 1) == 'n')
                                    || tx_char(t, pos + 6) == 'n')) {
            CHECK_EQ(tx_find_next(&f, t, 100000UL), GE_NOTFOUND);
        } else {
            CHECK_EQ(tx_find_next(&f, t, 100000UL), GE_OK);
            CHECK_EQ(f.pos, pos);
            CHECK_EQ(f.len, 6);
        }
        CHECK_EQ(tx_delete(t, pos, 6), GE_OK);
    }
    /* A match longer than the window. */
    CHECK_EQ(tx_find_init(&f, "n.*", TXF_REGEX), GE_OK);
    CHECK_EQ(tx_find_next(&f, t, 100000UL), GE_OK);
    CHECK_EQ(f.len, 12000);
    tx_free(t);
}

/* Strings of few different letters against a search by trying every place. */
static void test_brute(void)
{
    static u8 s[600];
    static char pat[60];
    TxStore *t;
    u16 k, i, n, m, flags;
    i16 at;
    const u16 rounds = sizeof(void *) > 4 ? 20000 : 150;

    for (i = 0; i < sizeof s; i++)
        s[i] = (u8)("abAB"[rnd(20) > 0 ? rnd(2) : 2 + rnd(2)]);
    CHECK_EQ(tx_new(&t), GE_OK);
    CHECK_EQ(tx_insert(t, 0, s, sizeof s, 0), GE_OK);
    CHECK_EQ(tx_insert(t, 0, s, 1, 0), GE_OK);
    CHECK_EQ(tx_delete(t, 0, 1), GE_OK);
    for (k = 0; k < rounds; k++) {
        m = (u16)(1 + rnd(k % 4 == 0 ? 59 : 8));
        i = rnd((u16)(sizeof s - m));
        memcpy(pat, s + i, m);
        pat[m] = '\0';
        if (k & 1)
            pat[rnd(m)] ^= 3;               /* 'a' and 'b' change places */
        flags = (u16)((k & 2 ? TXF_BACK : 0) | (k & 4 ? TXF_NOCASE : 0));
        n = rnd(sizeof s + 1);              /* where it starts */
        for (at = (i16)(flags & TXF_BACK ? (i16)n - (i16)m : (i16)n);
             at >= 0 && at + m <= (i16)sizeof s;
             at = (i16)(flags & TXF_BACK ? at - 1 : at + 1))
            if (flags & TXF_NOCASE ?
                gus_strnicmp(pat, (char *)s + at, m) == 0 :
                memcmp(pat, s + at, m) == 0)
                break;
        if (at + (i16)m > (i16)sizeof s)
            at = -1;
        CHECK_EQ(tx_find_init(&f, pat, flags), GE_OK);
        tx_find_start(&f, n);
        while ((i = (u16)(tx_find_next(&f, t, 1 + rnd(900)) - GE_BUSY)) == 0)
            ;
        CHECK_EQ((i16)i + GE_BUSY, at < 0 ? GE_NOTFOUND : GE_OK);
        if (at >= 0)
            CHECK_EQ(f.pos, at);
        if (gt_fails > 5)
            break;
    }
    tx_free(t);
}

/* A search in slices gives the same matches as one without. */
static void test_slices(void)
{
    static const char *const pats[] = { "ab", "a|b+", "(ab)*c", "c$", "^",
                                        "a.*b", "x" };
    TxStore *t;
    TxFind g;
    u8 s[60];
    u16 i, k, n, flags, slice;
    int rc, busy = 0;
    const u16 rounds = sizeof(void *) > 4 ? 300 : 28;

    for (k = 0; k < rounds; k++) {
        CHECK_EQ(tx_new(&t), GE_OK);
        for (i = 0; i < 6; i++) {
            for (n = 0; n < sizeof s; n++)
                s[n] = (u8)("abcABC "[rnd(7)]);
            CHECK_EQ(tx_insert(t, 0, s, sizeof s, 0), GE_OK);
            CHECK_EQ(tx_insert(t, rnd(sizeof s), (const u8 *)"\n", 1, 0),
                     GE_OK);
        }
        n = (u16)(k % GUS_COUNT(pats));
        flags = (u16)(rnd(4) | (rnd(2) ? TXF_BACK : 0) |
                      (n > 0 ? TXF_REGEX : 0));
        slice = (u16)(1 + rnd(40));
        CHECK_EQ(tx_find_init(&f, pats[n], flags), GE_OK);
        CHECK_EQ(tx_find_init(&g, pats[n], flags), GE_OK);
        tx_find_start(&f, flags & TXF_BACK ? tx_len(t) : 0);
        tx_find_start(&g, flags & TXF_BACK ? tx_len(t) : 0);
        for (i = 0; i < 500; i++) {
            rc = tx_find_next(&f, t, 1000000UL);
            CHECK(rc == GE_OK || rc == GE_NOTFOUND);
            while ((n = (u16)(tx_find_next(&g, t, slice) - GE_BUSY)) == 0)
                busy++;
            CHECK_EQ((i16)n + GE_BUSY, rc);
            if (rc != GE_OK)
                break;
            CHECK_EQ(g.pos, f.pos);
            CHECK_EQ(g.len, f.len);
        }
        CHECK(i < 500);
        tx_free(t);
    }
    CHECK(busy > rounds);
}

/* Patterns that would take for ever give up at a place, and go on. */
static void test_bounded(void)
{
    TxStore *t = text("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa b");
    int rc;
    u16 n = 0;

    CHECK_EQ(tx_find_init(&f, "(a*)*c|(a|a)*c|b", TXF_REGEX), GE_OK);
    while ((rc = tx_find_next(&f, t, 100)) == GE_BUSY && n < 1000)
        n++;
    CHECK(n > 2);
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(f.pos, 41);
    tx_free(t);
}

/* ---- a regular expression on bytes in memory ---- */

static const char *in_bytes(const char *pattern, u16 flags, const char *s)
{
    static char buf[80], out[20];
    static TxRegex re;
    const u8 *hit;
    u16 len = 0, n = (u16)strlen(s);
    int rc = tx_regex_init(&re, pattern, flags);

    if (rc != GE_OK) {
        gus_fmt(out, sizeof out, "error %d", rc);
        return out;
    }
    gus_strlcpy(buf + 1, s, sizeof buf - 1);
    buf[0] = 'x';
    hit = tx_regex_find(&re, (u8 *)buf + 1, n, &len);
    CHECK_STR(buf + 1, s);              /* as it was */
    if (hit == NULL)
        return "none";
    gus_fmt(out, sizeof out, "%u+%u",
            (unsigned)(hit - ((u8 *)buf + 1)), (unsigned)len);
    return out;
}

static void test_bytes(void)
{
    CHECK_STR(in_bytes("b+", 0, "aabbb"), "2+3");
    CHECK_STR(in_bytes("B+", 0, "aabbb"), "none");
    CHECK_STR(in_bytes("B+", TXF_NOCASE, "aabbb"), "2+3");
    CHECK_STR(in_bytes("^a", 0, "abca"), "0+1");
    CHECK_STR(in_bytes("a$", 0, "abca"), "3+1");
    CHECK_STR(in_bytes("cat", TXF_WORD, "concat cat"), "7+3");
    CHECK_STR(in_bytes(".*", 0, "ab"), "0+2");
    CHECK_STR(in_bytes("z*", 0, "ab"), "none");     /* only empty ones */
    CHECK_STR(in_bytes("a", 0, ""), "none");
    CHECK_STR(in_bytes("(", 0, "a"), "error -6");
}

/* A tag such as {u+0141} is one character, and a letter of its word. */
static void test_tags(void)
{
    is("10 {u+0141}01", "0", 0, "1+1 11+1");
    is("10 {u+0141}01", "1", 0, "0+1 12+1");
    is("{u+0141}{u+0141}", "{u+0141}", 0, "0+8 8+8");
    is("{u+0141}", "{u+01", 0, "");
    is("{u+0141}", "u+0141", TXF_BACK, "");
    is("lu lu{u+0142} {u+0142}lu", "lu", TXF_WORD, "0+2");
    re("aa{u+0141}{u+0141}b", "{u+0141}+", "2+16");
    re("x{u+0141}y xy", "x{u+0141}?y", "0+10 11+2");
    re("x{u+0141}y", "x.*y", "0+10");
    re("{u+0141}", "[0-9]", "");
    re("{U+0141}", "[0-9]", "3+1 4+1 5+1 6+1");
}

int main(int argc, char **argv)
{
    u32 used;

    os_init(argc, argv);
    CHECK_EQ(mem_init(160000UL, 60000UL, 0), GE_OK);
    used = mem_used();
    GT_RUN(test_plain);
    GT_RUN(test_tags);
    GT_RUN(test_back);
    GT_RUN(test_from);
    GT_RUN(test_regex);
    GT_RUN(test_anchors);
    GT_RUN(test_empty);
    GT_RUN(test_options);
    GT_RUN(test_bad);
    GT_RUN(test_filters);
    GT_RUN(test_borders);
    GT_RUN(test_brute);
    GT_RUN(test_slices);
    GT_RUN(test_bounded);
    GT_RUN(test_bytes);
    CHECK_EQ(mem_used(), used);
    mem_shutdown();
    return GT_END();
}
