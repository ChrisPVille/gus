/* t_sync.c -- packets between two machines (LT-10, SY-8). Both are here, each
 * with a directory; they share the directory of the states, which tells them
 * apart by the name of the other. */
#include "gus.h"
#include "gtest.h"
#include "sy_int.h"
#include "gusrec.h"
#include "app_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GUS_UNIX
extern int putenv(char *);
#endif


static const GusModule none = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &sync_module, &none };

#define SCHEMA "%schema plan\n%sort pos\n%field pos text Position\n" \
    "%field title text Title\n%field after tags Depends on\n" \
    "%field note memo Notes"

static int create(void **m)
{
    return rec_type_create(m, SCHEMA);
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, SCHEMA);
}

static const DocType type = { "plan", "grf", create, load, REC_TYPE_REST };

static char said[3000];
static char alpha[SY_NAME];     /* what b's state calls a: this machine */

static void put(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), strlen(text));
    os_close(f);
}

static const char *get(const char *path)
{
    static char buf[4000];
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, buf, sizeof buf - 1) : 0;
    char *p, *q;

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    for (p = q = buf; *p; p++)
        if (*p != '\r')
            *q++ = *p;
    *q = 0;
    return buf;
}

static int there(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

static int send(const char *peer, const char *doc, int all)
{
    IoWr w;
    int rc;

    io_wr_mem(&w, (u8 *)said, sizeof said - 1);
    rc = sync_export("p.gsp", peer, &doc, 1, all, &w);
    said[w.len] = 0;
    return rc;
}

static int merge(const char *dir)
{
    IoWr w;
    int rc;

    io_wr_mem(&w, (u8 *)said, sizeof said - 1);
    rc = sync_import("p.gsp", dir, &w);
    said[w.len] = 0;
    return rc;
}

static int says(const char *s)
{
    if (gus_strstr(said, s, 0) != NULL)
        return 1;
    printf("said: %s\n", said);
    return 0;
}

/* ================= documents without records ================= */

#define A1 "%gus write 1\n%title A\n@p one\n"
#define A2 "%gus write 1\n%title A\n@p two, from a\n"
#define B2 "%gus write 1\n%title A\n@p two, from b\n"

static void test_whole(void)
{
    char copy[GUS_PATH_MAX];

    put("a/rep.gw", A1);
    CHECK_EQ(send("beta", "a/rep.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("rep.gw is new"));
    CHECK_STR(app_setting("sync.peer", ""), alpha);    /* for the way back */
    CHECK_STR(get("b/rep.gw"), A1);
    CHECK_EQ(merge("b"), GE_OK);                /* the same packet again */
    CHECK(says("merged before"));

    /* Changed on one side, twice, without an answer. */
    put("a/rep.gw", A2);
    CHECK_EQ(send("beta", "a/rep.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("replaced"));
    CHECK_STR(get("b/rep.gw"), A2);
    put("a/rep.gw", A1);
    CHECK_EQ(send("beta", "a/rep.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK_STR(get("b/rep.gw"), A1);

    /* Back: only on the other side. */
    put("b/rep.gw", B2);
    CHECK_EQ(send("gamma", "b/rep.gw", 0), GE_OK);
    CHECK_EQ(sy_beside(copy, sizeof copy, "b/rep.gw"), GE_OK);
}

static void test_both(void)
{
    put("a/two.gw", A1);
    CHECK_EQ(send("beta", "a/two.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    put("b/two.gw", B2);
    CHECK_EQ(send(alpha, "b/two.gw", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    CHECK_STR(get("a/two.gw"), B2);
    /* Now both. */
    put("a/two.gw", A2);
    put("b/two.gw", A1 "@p b\n");
    CHECK_EQ(send("beta", "a/two.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("Changed on both"));
    CHECK_STR(get("b/two.gw"), A1 "@p b\n");
    CHECK_STR(get("b/two-1.gw"), A2);
    /* b makes one of the two; a takes it. */
    put("b/two.gw", A2 "@p b\n");
    CHECK_EQ(send(alpha, "b/two.gw", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    CHECK_STR(get("a/two.gw"), A2 "@p b\n");
    CHECK(!there("a/two-1.gw"));
    CHECK_EQ(send("beta", "a/two.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("nothing new"));
    /* Another document of the same name. */
    put("a/other.gw", A1);
    put("b/other.gw", B2);
    CHECK_EQ(send("beta", "a/other.gw", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK_STR(get("b/other.gw"), B2);
    CHECK_STR(get("b/other-1.gw"), A1);
}

static void test_bad(void)
{
    static u8 buf[400];
    OsFile f;
    SyncIn in;
    i16 n;
    u16 i;

    put("a/bad.gw", A1);
    CHECK_EQ(send("beta", "a/bad.gw", 0), GE_OK);
    CHECK_EQ(sync_look("p.gsp", &in), GE_OK);
    CHECK_STR(in.to, "beta");
    CHECK_EQ(in.docs, 1);
    f = os_open("p.gsp", OS_RD);
    n = os_read(f, buf, sizeof buf);
    os_close(f);
    CHECK(n > 50 && n < 400);
    n = GUS_MAX(n, 0);
    for (i = 0; i < (u16)n; i++) {              /* every byte counts */
        buf[i] ^= 0x41;
        f = os_open("p.gsp", OS_WR | OS_CREATE | OS_TRUNC);
        os_write(f, buf, (u16)n);
        os_close(f);
        buf[i] ^= 0x41;
        CHECK(merge("b") != GE_OK);
    }
    for (i = 0; i < (u16)n; i += 7) {
        f = os_open("p.gsp", OS_WR | OS_CREATE | OS_TRUNC);
        os_write(f, buf, i);
        os_close(f);
        CHECK(merge("b") != GE_OK);
    }
    CHECK(!there("b/bad.gw"));
    CHECK(merge("nowhere") != GE_OK);
}

/* ================= records ================= */

static Doc *book(const char *path)
{
    Doc *d = NULL;

    CHECK_EQ(rec_doc_open(&d, &type, path, DOC_CREATE, NULL), GE_OK);
    return d;
}

static void done(Doc *d)
{
    CHECK_EQ(rec_doc_save(d, 0), GE_OK);
    doc_close(d);
}

static u32 add(Doc *d, const char *title, const char *after)
{
    RecDraft *r;
    u32 id = 0;

    CHECK_EQ(rec_draft_new(&r, rec_of(d), REC_NONE), GE_OK);
    rec_draft_set(r, 0, title);
    rec_draft_set(r, 1, title);
    rec_draft_set(r, 2, after);
    CHECK_EQ(rec_draft_commit(d, r, 0, &id), GE_OK);
    rec_draft_free(r);
    return id;
}

static RecNo titled(const RecSet *s, const char *title)
{
    char t[20];
    RecNo no;

    for (no = rec_next(s, REC_NONE); no != REC_NONE; no = rec_next(s, no)) {
        rec_get(s, no, 1, t, sizeof t);
        if (strcmp(t, title) == 0)
            return no;
    }
    return REC_NONE;
}

static const char *note(Doc *d, const char *title, int f)
{
    static char buf[200];
    RecNo no = titled(rec_of(d), title);

    buf[0] = 0;
    if (no == REC_NONE)
        return "(none)";
    rec_get(rec_of(d), no, f, buf, sizeof buf);
    return buf;
}

static void test_records(void)
{
    Doc *a, *b;
    char id[12];
    u32 k;

    a = book("a/plan.grf");
    k = add(a, "one", "");
    gus_fmt(id, sizeof id, "%lu", (unsigned long)k);
    add(a, "two", id);
    done(a);
    CHECK_EQ(send("beta", "a/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("2 records added"));

    /* New ones on both sides get the same id; one depends on the other. */
    a = book("a/plan.grf");
    k = add(a, "from a", "1");
    gus_fmt(id, sizeof id, "%lu", (unsigned long)k);
    add(a, "a last", id);
    rec_set(a, 1, 3, "changed\nby a", 0);
    done(a);
    b = book("b/plan.grf");
    CHECK_EQ(add(b, "from b", "2"), k);
    rec_set(b, 2, 3, "changed by b", 0);
    done(b);
    CHECK_EQ(send("beta", "a/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("2 records added"));
    CHECK(says("1 records changed"));
    b = book("b/plan.grf");
    CHECK_EQ(rec_count(rec_of(b)), 5);
    CHECK_STR(note(b, "one", 3), "changed\nby a");
    CHECK_STR(note(b, "two", 3), "changed by b");
    k = rec_id(rec_of(b), titled(rec_of(b), "from a"));
    gus_fmt(id, sizeof id, "%lu", (unsigned long)k);
    CHECK_STR(note(b, "a last", 2), id);
    doc_close(b);
    CHECK_EQ(send(alpha, "b/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    CHECK(says("1 records added"));
    CHECK(says("1 records changed"));
    a = book("a/plan.grf");
    CHECK_EQ(rec_count(rec_of(a)), 5);
    CHECK_STR(note(a, "two", 3), "changed by b");
    CHECK_STR(note(a, "from b", 2), "2");

    /* Both change one, and one is deleted here and changed there. */
    rec_set(a, 1, 3, "a's", 0);
    rec_delete(a, 2, 0);
    done(a);
    b = book("b/plan.grf");
    rec_set(b, 1, 3, "b's", 0);
    rec_set(b, 2, 3, "too late", 0);
    done(b);
    CHECK_EQ(send("beta", "a/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("1 records deleted"));
    CHECK(says("plan-1.grf: 2 records that"));
    b = book("b/plan.grf");
    CHECK_STR(note(b, "one", 3), "b's");
    CHECK_STR(note(b, "two", 3), "(none)");
    doc_close(b);
    b = book("b/plan-1.grf");
    CHECK_EQ(rec_count(rec_of(b)), 2);
    CHECK_STR(note(b, "one", 3), "a's");
    CHECK_STR(note(b, "two", 3), "too late");
    doc_close(b);
    CHECK_EQ(send(alpha, "b/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    a = book("a/plan.grf");
    CHECK_STR(note(a, "one", 3), "b's");
    /* It is open: left out, and nothing is lost. */
    CHECK_EQ(send(alpha, "b/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_LOCKED);
    CHECK(says("close it"));
    doc_close(a);
    CHECK_EQ(merge("a"), GE_OK);
    CHECK(says("nothing new"));

    /* The file is lost: a complete packet brings it back. */
    os_remove("a/plan.grf");
    CHECK_EQ(send(alpha, "b/plan.grf", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_NOTFOUND);
    CHECK_EQ(send(alpha, "b/plan.grf", 1), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    a = book("a/plan.grf");
    CHECK_EQ(rec_count(rec_of(a)), 4);
    doc_close(a);
}

/* The two had copies of one book before they met. */
static void test_kin(void)
{
    Doc *d;

    d = book("a/kin.grf");
    add(d, "one", "");
    add(d, "two", "");
    done(d);
    put("b/kin.grf", get("a/kin.grf"));
    d = book("b/kin.grf");
    add(d, "three", "");
    done(d);
    CHECK_EQ(send("beta", "a/kin.grf", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(says("nothing new"));
    CHECK(!there("b/kin-1.grf"));
    CHECK_EQ(send(alpha, "b/kin.grf", 0), GE_OK);
    CHECK_EQ(merge("a"), GE_OK);
    CHECK(says("1 records added"));
    /* And here not. */
    d = book("a/not.grf");
    add(d, "one", "");
    done(d);
    d = book("b/not.grf");
    add(d, "eins", "");
    done(d);
    CHECK_EQ(send("beta", "a/not.grf", 0), GE_OK);
    CHECK_EQ(merge("b"), GE_OK);
    CHECK(there("b/not-1.grf"));
    d = book("b/not.grf");
    CHECK_EQ(rec_count(rec_of(d)), 1);
    doc_close(d);
}

/* ================= random work on both sides ================= */

static u32 seed = 7;
static u16 titles;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static u32 some(Doc *d)
{
    const RecSet *s = rec_of(d);
    u16 k = rnd(GUS_MAX(rec_count(s), 1));
    RecNo no = rec_next(s, REC_NONE);

    while (no != REC_NONE && k-- > 0)
        no = rec_next(s, no);
    return no != REC_NONE ? rec_id(s, no) : 0;
}

static void work(const char *path)
{
    Doc *d = book(path);
    char t[20], after[12];
    u32 id;
    int i;

    for (i = rnd(5); i >= 0; i--) {
        id = some(d);
        gus_fmt(after, sizeof after, id ? "%lu" : "", (unsigned long)id);
        switch (rnd(4)) {
        case 0:
        case 1:
            gus_fmt(t, sizeof t, "t%u", (unsigned)titles++);
            add(d, t, after);
            break;
        case 2:
            gus_fmt(t, sizeof t, "n%u\tx", (unsigned)rnd(9999));
            if (id)
                rec_set(d, id, 3, t, 0);
            break;
        default:
            if (id && rnd(2))
                rec_delete(d, id, 0);
        }
    }
    done(d);
}

/* Whether both have the same, but for the ids. What a record depends on may
 * have been deleted on one side: only those that are there count. */
static int same(const char *one, const char *two)
{
    Doc *a = book(one), *b = book(two);
    const RecSet *s = rec_of(a), *t = rec_of(b);
    char ta[20], tb[20], na[60], nb[60];
    RecNo no, other, ra, rb;
    i32 k;
    int ok = rec_count(s) == rec_count(t);

    for (no = rec_next(s, REC_NONE); no != REC_NONE && ok;
         no = rec_next(s, no)) {
        rec_get(s, no, 1, ta, sizeof ta);
        other = titled(t, ta);
        if (other == REC_NONE) {
            ok = 0;
            break;
        }
        rec_get(s, no, 3, na, sizeof na);
        rec_get(t, other, 3, nb, sizeof nb);
        ok = strcmp(na, nb) == 0;
        rec_get(s, no, 2, na, sizeof na);
        rec_get(t, other, 2, nb, sizeof nb);
        ra = gus_atoi(na, &k) ? rec_find(s, (u32)k) : REC_NONE;
        rb = gus_atoi(nb, &k) ? rec_find(t, (u32)k) : REC_NONE;
        ta[0] = tb[0] = 0;
        if (ra != REC_NONE)
            rec_get(s, ra, 1, ta, sizeof ta);
        if (rb != REC_NONE)
            rec_get(t, rb, 1, tb, sizeof tb);
        ok = ok && strcmp(ta, tb) == 0;
    }
    doc_close(a);
    doc_close(b);
    return ok;
}

static void test_random(void)
{
    char a[20], b[20];
    Doc *d;
    int run, i;

    for (run = 0; run < (os_names_83() ? 3 : 12); run++) {
        gus_fmt(a, sizeof a, "a/r%d.grf", run);
        gus_fmt(b, sizeof b, "b/r%d.grf", run);
        d = book(a);
        add(d, "first", "");
        done(d);
        CHECK_EQ(send("beta", a, 0), GE_OK);
        CHECK_EQ(merge("b"), GE_OK);
        for (i = 0; i < 12; i++) {
            work(rnd(2) ? a : b);
            if (rnd(3) == 0)
                work(rnd(2) ? a : b);
            if (rnd(2)) {
                CHECK_EQ(send("beta", a, 0), GE_OK);
                if (rnd(4))             /* some are lost */
                    CHECK_EQ(merge("b"), GE_OK);
            } else {
                CHECK_EQ(send(alpha, b, 0), GE_OK);
                if (rnd(4))
                    CHECK_EQ(merge("a"), GE_OK);
            }
        }
        for (i = 0; i < 2; i++) {
            CHECK_EQ(send("beta", a, 0), GE_OK);
            CHECK_EQ(merge("b"), GE_OK);
            CHECK_EQ(send(alpha, b, 0), GE_OK);
            CHECK_EQ(merge("a"), GE_OK);
        }
        CHECK(same(a, b));
        CHECK_EQ(mem_check(), GE_OK);
    }
}

static void test_dump(void)
{
    IoWr w;
    static u8 buf[8000];

    /* Capitals of DOS do not go to the other machine. */
    CHECK_EQ(send("beta", os_names_83() ? "a/PLAN.GRF" : "a/plan.grf", 1),
             GE_OK);
    io_wr_mem(&w, buf, sizeof buf - 1);
    CHECK_EQ(sync_dump("p.gsp", &w), GE_OK);
    buf[w.len] = 0;
    CHECK(gus_strstr((char *)buf, "\nplan.grf plan id ", 0) != NULL);
    CHECK(gus_strstr((char *)buf, "to beta", 0) != NULL);
    CHECK(gus_strstr((char *)buf, "from b | from b", 0) != NULL);
    CHECK(gus_strstr((char *)buf, "\ncomplete\n", 0) != NULL);
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char env[] = "HOME=.";

    putenv(env);
#endif
    os_init(argc, argv);
    CHECK_EQ(mem_init(260000UL, 60000UL, 0), GE_OK);
    (void)none;
    os_mkdir("a");
    os_mkdir("b");
    if (os_host_name(alpha, sizeof alpha) != GE_OK)
        gus_strlcpy(alpha, "gus", sizeof alpha);
    GT_RUN(test_whole);
    GT_RUN(test_both);
    GT_RUN(test_bad);
    GT_RUN(test_records);
    GT_RUN(test_kin);
    GT_RUN(test_random);
    GT_RUN(test_dump);
    app_reset();
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
