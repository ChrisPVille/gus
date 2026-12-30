/* t_dockeep.c -- history thinned by age (SY-19): with Desk's settings only
 * some versions stay when a journal is made smaller, and each of those can be
 * read as it was. Needs doc_history_policy in gusdoc.h. */
#include "gus.h"
#include "gtest.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gustext.h"
#include "gusdoc.h"
#include "gusedit.h"
#include "doc_int.h"

#ifdef DOC_HISTORY_POLICY
#define VERSIONS 24

static int asked;

/* Every sixth that it is asked about stays. */
static int one_in_six(u32 now, u32 kept, u32 time)
{
    (void)now;
    (void)time;
    asked++;
    return kept == 0 || asked % 6 == 0;
}

static int none(u32 now, u32 kept, u32 time)
{
    (void)now;
    (void)kept;
    (void)time;
    return 0;
}

static TxDoc *tx(Doc *d)
{
    return (TxDoc *)doc_model(d);
}

static void insert(Doc *d, const char *s)
{
    u8 op[60];

    CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op,
                 tx_len(tx(d)->text) - 1, (const u8 *)s,
                                           (u16)strlen(s), 0), 0), GE_OK);
}

/* 24 versions of 40 letters each; number 5 has a label. */
static void make(const char *path)
{
    char j[GUS_PATH_MAX], s[2];
    int i, k;
    Doc *d;

    CHECK_EQ(os_path_sidecar(j, sizeof j, path, 'j'), GE_OK);
    os_remove(path);
    os_remove(j);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, path, DOC_CREATE, NULL), GE_OK);
    s[1] = 0;
    for (i = 0; i < VERSIONS; i++) {
        for (k = 0; k < 40; k++) {
            s[0] = (char)('a' + i);
            insert(d, s);
        }
        CHECK_EQ(i == 5 ? doc_save_version(d, "five") : doc_save(d), GE_OK);
    }
    CHECK_EQ(doc_finish(d), GE_OK);
    doc_close(d);
}

static Doc *shrink(const char *path)
{
    u32 now = os_ticks();
    int n;
    Doc *d;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, path, 0, NULL), GE_OK);
    for (n = 0; n < 3; n++)
        doc_tick(d, now += 1000);
    for (n = 0; doc_idle(d) && n < 5000; )
        n++;
    CHECK(n < 5000);
    return d;
}

/* Each version has whole groups of 40 letters; returns how many there are. */
static u16 check_all(Doc *d, int *label)
{
    DocVersion v;
    DocHist *h;
    Doc *old;
    u32 len, last = 0xffffffffUL;
    u16 i, n;

    *label = 0;
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    n = doc_hist_count(h);
    CHECK(!doc_hist_damaged(h));
    for (i = 0; i < n; i++) {
        CHECK_EQ(doc_hist_get(h, i, &v), GE_OK);
        CHECK_EQ(doc_hist_load(h, i, &old), GE_OK);
        len = tx_len(tx(old)->text);
        CHECK_EQ((len - 1) % 40, 0);
        CHECK(len < last);
        last = len;
        if (strcmp(v.label, "five") == 0) {
            *label = 1;
            CHECK_EQ(len, 6 * 40 + 1);
        }
        doc_close(old);
    }
    doc_hist_close(h);
    return n;
}

static void test_thin(void)
{
    int label;
    u16 n;
    Doc *d;

    doc_history_policy(65536UL, one_in_six);
    make("k.gw");
    d = shrink("k.gw");                 /* below the limit: all stay */
    CHECK_EQ(check_all(d, &label), VERSIONS);
    doc_close(d);
    doc_history_policy(4000, one_in_six);
    d = shrink("k.gw");
    n = check_all(d, &label);
    CHECK(n >= 4 && n <= 10);
    CHECK(label);
    insert(d, "y");                     /* and it goes on */
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_finish(d), GE_OK);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "k.gw", 0, NULL), GE_OK);
    CHECK_EQ(tx_len(tx(d)->text), VERSIONS * 40 + 2);
    doc_close(d);
}

/* The newest stays, and those with a label. */
static void test_none(void)
{
    int label;
    Doc *d;

    doc_history_policy(4000, none);
    make("n.gw");
    d = shrink("n.gw");
    CHECK_EQ(check_all(d, &label), 2);
    CHECK(label);
    doc_close(d);
    doc_history_policy(65536UL, NULL);
}
#endif

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    extern int putenv(char *);
    static char home[] = "HOME=.";

    putenv(home);
#endif
    os_init(argc, argv);
    CHECK_EQ(mem_init(170000UL, 60000UL, 0), GE_OK);
#ifdef DOC_HISTORY_POLICY
    GT_RUN(test_thin);
    GT_RUN(test_none);
#else
    printf("  gusdoc.h has no doc_history_policy: nothing to test\n");
#endif
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
