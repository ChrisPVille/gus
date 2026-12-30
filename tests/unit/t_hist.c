/* t_hist.c -- versions of a document: listed, read back, restored, thrown
 * away; and comments in a journal. With real text documents. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gusedit.h"
#include "doc_int.h"

#ifdef GUS_HOST
#define ROUNDS 12
#define VERSIONS 24
#else
#define ROUNDS 2
#define VERSIONS 10
#endif
#define OUT_MAX 6000

static u32 seed = 5;
static char was[VERSIONS][OUT_MAX / 2];
static char jpath[GUS_PATH_MAX];

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16 & 0x7FFF) % n);
}

/* The document as a file, from the first paragraph on: properties may
 * change their order, and every file has its own revision. */
static const char *content(Doc *d)
{
    static char out[OUT_MAX];
    IoWr w;
    char *p;

    io_wr_mem(&w, (u8 *)out, sizeof out - 1);
    CHECK_EQ(doc_write(d, &w, 0), GE_OK);
    out[w.len] = '\0';
    p = strchr(out, '@');
    return p != NULL ? p : out;
}

static TxDoc *tx(Doc *d)
{
    return (TxDoc *)doc_model(d);
}

static void insert(Doc *d, u32 pos, const char *s, u16 attr)
{
    u8 op[200];

    CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, pos,
                                           (const u8 *)s, (u16)strlen(s),
                                           attr), 0), GE_OK);
}

static void set_comment(Doc *d, u16 id, u32 from, u32 to, const char *s)
{
    u8 op[200];
    TxComment c;

    memset(&c, 0, sizeof c);
    c.id = id;
    c.from = from;
    c.to = to;
    c.author = "Ann";
    c.text = s;
    CHECK_EQ(doc_apply(d, op, tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
}

static const DocType *type = &ed_doctype_write;

/* A new file with some text. */
static Doc *start(const char *path)
{
    Doc *d;

    CHECK_EQ(os_path_sidecar(jpath, sizeof jpath, path, 'j'), GE_OK);
    os_remove(path);
    os_remove(jpath);
    CHECK_EQ(doc_open(&d, type, path, DOC_CREATE, NULL), GE_OK);
    insert(d, 0, "The mill stood by the river", 0);
    return d;
}

static Doc *reopen(const char *path)
{
    DocOpenInfo info;
    Doc *d;

    CHECK_EQ(doc_open(&d, type, path, 0, &info), GE_OK);
    CHECK(!info.recovered && !info.journal_dropped && !info.read_only);
    return d;
}

static u32 size_of(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

/* Content of version i of an open document. */
static const char *version(Doc *d, u16 i)
{
    static char out[OUT_MAX];
    DocHist *h;
    Doc *v = NULL;
    int rc;

    out[0] = '\0';
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    rc = doc_hist_load(h, i, &v);
    doc_hist_close(h);
    if (rc != GE_OK) {
        gus_fmt(out, sizeof out, "error %d", rc);
        return out;
    }
    CHECK(doc_read_only(v) && !doc_modified(v));
    CHECK_EQ(tx_check(tx(v)->text), GE_OK);
    strcpy(out, content(v));
    doc_close(v);
    return out;
}

static u16 count(Doc *d)
{
    DocHist *h;
    u16 n;

    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    n = doc_hist_count(h);
    doc_hist_close(h);
    return n;
}

/* Versions are signed as comments are: with the name in the settings. */
static void test_signed(void)
{
    DocVersion v;
    DocHist *h;
    Doc *d;

    if (os_getenv("GUSUSER") != NULL)
        return;                             /* DOS: that comes first */
    d = start("signed.gw");
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    os_user_given("Ann Miller");
    d = reopen("signed.gw");
    insert(d, 0, "1", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK_EQ(doc_hist_get(h, 0, &v), GE_OK);
    CHECK_STR(v.author, "Ann Miller");
    CHECK_EQ(doc_hist_get(h, 1, &v), GE_OK);
    CHECK(strcmp(v.author, "Ann Miller") != 0);
    doc_hist_close(h);
    doc_discard(d);
    os_user_given("");
}

static void test_list(void)
{
    char me[32], name[DOC_LABEL_MAX + 20];
    DocVersion v;
    DocHist *h;
    Doc *d = start("a.gw"), *r;
    u16 i;

    CHECK_EQ(count(d), 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(count(d), 1);
    CHECK_EQ(doc_save(d), GE_OK);           /* nothing new */
    CHECK_EQ(count(d), 1);
    insert(d, 0, "1", 0);
    insert(d, 1, "2", 0);
    CHECK_EQ(count(d), 1);                  /* not saved yet */
    CHECK_EQ(doc_save_version(d, "first draft"), GE_OK);
    CHECK(!doc_modified(d));
    insert(d, 0, "3", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_save_version(d, "named later"), GE_OK);
    CHECK_EQ(doc_save_version(d, "and again"), GE_OK);
    insert(d, 0, "unsaved", 0);
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK_EQ(doc_hist_count(h), 4);
    CHECK(!doc_hist_damaged(h));
    CHECK_EQ(os_user_name(me, sizeof me), GE_OK);
    CHECK_EQ(doc_hist_get(h, 0, &v), GE_OK);
    CHECK_STR(v.label, "and again");
    CHECK_EQ(v.ops, 0);
    CHECK_STR(v.author, me);
    CHECK_EQ(doc_hist_get(h, 1, &v), GE_OK);
    CHECK_STR(v.label, "named later");
    CHECK_EQ(v.ops, 1);
    CHECK_EQ(doc_hist_get(h, 2, &v), GE_OK);
    CHECK_STR(v.label, "first draft");
    CHECK_EQ(v.ops, 2);
    CHECK_EQ(v.rev, 3);
    CHECK_EQ(doc_hist_get(h, 3, &v), GE_OK);
    CHECK_STR(v.label, "");
    CHECK_EQ(doc_hist_get(h, 4, &v), GE_RANGE);
    CHECK_EQ(doc_hist_load(h, 4, &r), GE_RANGE);
    doc_hist_close(h);
    CHECK_STR(version(d, 0), "@p 312The mill stood by the river\n");
    CHECK_STR(version(d, 2), "@p 12The mill stood by the river\n");
    CHECK_STR(version(d, 3), "@p The mill stood by the river\n");
    CHECK_STR(content(d), "@p unsaved312The mill stood by the river\n");

    /* Someone who may only read sees the same. */
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(doc_open(&r, &ed_doctype_write, "a.gw", DOC_READONLY, NULL),
             GE_OK);
    CHECK_EQ(count(r), 4);
    CHECK_STR(version(r, 3), "@p The mill stood by the river\n");
    CHECK_EQ(doc_save_version(r, "x"), GE_PERM);
    doc_close(r);
    doc_discard(d);

    /* The next session goes on; a document that was never changed has none,
     * but can get one. */
    d = reopen("a.gw");
    CHECK_EQ(count(d), 4);
    for (i = 0; i < sizeof name - 1; i++)
        name[i] = 'n';
    name[i] = '\0';
    CHECK_EQ(doc_save_version(d, name), GE_OK);
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK_EQ(doc_hist_get(h, 0, &v), GE_OK);
    CHECK_EQ(strlen(v.label), DOC_LABEL_MAX - 1);
    doc_hist_close(h);
    doc_close(d);
    os_remove(jpath);
    d = reopen("a.gw");
    CHECK_EQ(count(d), 0);
    CHECK_EQ(doc_save_version(d, "found"), GE_OK);
    CHECK_EQ(count(d), 1);
    doc_close(d);
    d = reopen("a.gw");
    CHECK_EQ(count(d), 1);
    CHECK_STR(version(d, 0), "@p 312The mill stood by the river\n");
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    insert(d, 0, "x", 0);
    CHECK_EQ(count(d), 0);
    CHECK_EQ(doc_save_version(d, "x"), GE_NOTFOUND);
    doc_close(d);
}

/* A version saved as a file of its own. */
static void test_save_version_as(void)
{
    Doc *d = start("b.gw"), *v;
    DocHist *h;

    CHECK_EQ(doc_save(d), GE_OK);
    insert(d, 0, "New: ", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK_EQ(doc_hist_load(h, 1, &v), GE_OK);
    doc_hist_close(h);
    CHECK_EQ(doc_save(v), GE_PERM);
    os_remove("bold.gw");
    CHECK_EQ(doc_save_as(v, "bold.gw"), GE_OK);
    CHECK(!doc_read_only(v));
    insert(v, 0, "Old: ", 0);
    CHECK_EQ(doc_save(v), GE_OK);
    CHECK_STR(content(v), "@p Old: The mill stood by the river\n");
    doc_close(v);
    doc_close(d);
    d = reopen("bold.gw");
    CHECK_EQ(count(d), 2);
    doc_discard(d);
}

/* One change as a user makes it, sometimes undone. */
static void change(Doc *d)
{
    static const char *const more[] = { "zeta", "alpha", "gamma", "beta" };
    u8 op[300];
    u32 len = tx_len(tx(d)->text), pos = rnd((u16)len);
    u16 n = rnd(30), k = 0;

    n = (u16)GUS_MIN(n, len - 1 - pos);
    switch (rnd(8)) {
    case 0:
        if (n)
            k = tx_op_delete(op, sizeof op, pos, n);
        break;
    case 1:
        if (n)
            k = tx_op_attr(op, sizeof op, pos, n, 0xFFF, rnd(8));
        break;
    case 2:
        k = tx_op_pattr(op, sizeof op, pos, (u32)n + 1, 0xFFFF,
                        (u16)tx_style_id(tx(d), more[rnd(4)], 1));
        break;
    case 3:
        k = tx_op_prop(op, sizeof op, "title", more[rnd(4)]);
        break;
    case 4:
        set_comment(d, (u16)(1 + rnd(4)), pos, pos + n,
                    rnd(4) ? "a comment" : "another");
        break;
    case 5:
        k = tx_op_insert(op, sizeof op, pos, (const u8 *)"\n", 1, rnd(17));
        break;
    default:
        k = tx_op_insert(op, sizeof op, pos, (const u8 *)"some words ", 11,
                         rnd(4));
    }
    if (k)
        CHECK_EQ(doc_apply(d, op, k, rnd(3) ? 0 : DOC_JOIN), GE_OK);
    if (rnd(6) == 0 && doc_can_undo(d))
        CHECK_EQ(doc_undo(d), GE_OK);
    if (rnd(12) == 0 && doc_can_redo(d))
        CHECK_EQ(doc_redo(d), GE_OK);
}

/* Opens the document again and lets it make the journal smaller in idle
 * time. */
static Doc *shrink(const char *path, u32 limit)
{
    Doc *d = reopen(path);
    u32 now = os_ticks();
    int n = 0;

    doc_history_limit(d, limit);
    for (; n < 3; n++)          /* DOS has its lock file to force to disk */
        doc_tick(d, now += 1000);
    while (doc_idle(d) && n < 5000)
        n++;
    CHECK(n < 5000);
    return d;
}

/* The type of a text, but it is saved a line or two at a time. */
static DocType small;
static DocSteps small_steps;

static int small_step(void *model, void *state, IoWr *w, u16 bytes)
{
    (void)bytes;
    return ed_doctype_write.steps->step(model, state, w, 50);
}

/* The user pauses, and a slice of the file is written. */
static void slice(Doc *d)
{
    static char before[OUT_MAX];
    static u32 now;

    strcpy(before, content(d));
    doc_tick(d, now += 10);
    d->ticked = 0;
    doc_tick(d, now += 600);
    (void)doc_idle(d);
    CHECK_EQ(doc_save_error(d), GE_OK);
    CHECK_STR(content(d), before);
    CHECK_EQ(tx_check(tx(d)->text), GE_OK);
}

/* Every version of random work, over sessions and crashes, comes back as it
 * was; also from a journal that was made smaller. */
static void test_round_trip(void)
{
    DocOpenInfo info;
    Doc *d;
    u16 r, i, k, n;
    int bad = 0;

    small = ed_doctype_write;
    small_steps = *small.steps;
    small_steps.step = small_step;
    small.steps = &small_steps;
    type = &small;
    for (r = 0; r < ROUNDS; r++) {
        d = start("r.gw");
        for (n = 0; n < VERSIONS; n++) {
            for (k = (u16)(1 + rnd(12)); k > 0; k--) {
                change(d);
                while (rnd(3))
                    slice(d);
            }
            if (rnd(4) == 0) {              /* the machine stops */
                CHECK_EQ(doc_flush(d), GE_OK);
                doc_abandon(d);
                CHECK_EQ(doc_open(&d, type, "r.gw", DOC_CREATE,
                                  &info), GE_OK);
                CHECK(!info.journal_dropped);
            }
            insert(d, 0, "v", 0);           /* so that it differs */
            CHECK_EQ(rnd(4) ? doc_save_begin(d) : doc_save(d), GE_OK);
            strcpy(was[n], content(d));
            CHECK(strlen(was[n]) < sizeof was[n] - 200);
            if (rnd(3) == 0) {
                doc_close(d);
                d = reopen("r.gw");
            }
        }
        CHECK_EQ(count(d), VERSIONS);
        for (i = 0; i < VERSIONS; i++)
            if (strcmp(version(d, i), was[VERSIONS - 1 - i]) != 0)
                bad++;
        /* Joining operations must not change what is read back. */
        doc_close(d);
        d = shrink("r.gw", size_of(jpath) - 1);
        n = count(d);
        CHECK(n > 1 && n <= VERSIONS);
        for (i = 0; i < n; i++)
            if (strcmp(version(d, i), was[VERSIONS - 1 - i]) != 0)
                bad++;
        doc_close(d);
    }
    CHECK_EQ(bad, 0);
    type = &ed_doctype_write;
}

static void test_limit(void)
{
    Doc *d = start("l.gw");
    DocVersion v;
    DocHist *h;
    char s[2];
    u32 size;
    u16 i, k, n;

    s[1] = '\0';
    for (i = 0; i < 20; i++) {
        for (k = 0; k < 40; k++) {
            s[0] = (char)('a' + i);
            insert(d, k, s, 0);
        }
        CHECK_EQ(doc_save_version(d, s), GE_OK);
    }
    CHECK_EQ(doc_finish(d), GE_OK);
    size = d->j.size;
    CHECK(size > 12000);
    /* Typed text gets much smaller: nothing has to go. */
    doc_history_limit(d, 5000);
    doc_close(d);
    CHECK_EQ(size_of(jpath), size);         /* that is left for later */
    d = shrink("l.gw", 5000);
    CHECK(size_of(jpath) < 4000);
    CHECK_EQ(count(d), 20);
    /* The oldest go, whether they have a name or not. */
    insert(d, 0, "!", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = shrink("l.gw", 1200);
    CHECK(size_of(jpath) <= 900);
    n = count(d);
    CHECK(n > 3 && n < 20);
    CHECK_EQ(doc_hist_open(&h, d), GE_OK);
    CHECK_EQ(doc_hist_get(h, 1, &v), GE_OK);
    CHECK_STR(v.label, "t");
    CHECK_EQ(doc_hist_get(h, (u16)(n - 1), &v), GE_OK);
    CHECK_EQ(v.label[0], 'a' + 21 - n);
    CHECK(v.author[0] != '?');
    CHECK(!doc_hist_damaged(h));
    doc_hist_close(h);
    CHECK_EQ(strlen(version(d, (u16)(n - 1))),
             3 + 40 * (22 - n) + 27 + 1);
    /* One that is much too long is made smaller at once, also when work is
     * discarded, of which nothing is kept. */
    insert(d, 0, "never saved", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_history_limit(d, 150);
    doc_discard(d);
    CHECK(size_of(jpath) <= 300);
    d = reopen("l.gw");
    CHECK(count(d) >= 1);
    CHECK_EQ(content(d)[3], '!');
    /* None at all. */
    doc_history_limit(d, 0);
    insert(d, 0, "?", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    CHECK_EQ(size_of(jpath), 0);
    d = reopen("l.gw");
    CHECK_EQ(count(d), 0);
    CHECK_EQ(content(d)[3], '?');
    doc_close(d);
}

/* Changes a byte of a file. */
static void hurt(const char *path, u32 at)
{
    OsFile f = os_open(path, OS_RDWR);
    u8 b;

    CHECK(f >= 0);
    os_seek(f, (i32)at, OS_SEEK_SET);
    CHECK_EQ(os_read(f, &b, 1), 1);
    b ^= 0x55;
    os_seek(f, (i32)at, OS_SEEK_SET);
    CHECK_EQ(os_write(f, &b, 1), 1);
    os_close(f);
}

/* Wherever the journal is damaged, the document opens and saves, and a
 * version is right or is not there. */
static void test_damage(void)
{
    DocOpenInfo info;
    Doc *d = start("d.gw"), *v;
    DocHist *h;
    u32 size, at;
    u16 i, n, lost = 0;
    u8 op[8];
    int rc, bad = 0;

    for (i = 0; i < 8; i++) {
        CHECK_EQ(doc_save(d), GE_OK);
        strcpy(was[i], content(d));
        for (n = 0; n < 5; n++)
            CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                                         (const u8 *)"y", 1, 0), 0), GE_OK);
    }
    doc_discard(d);
    size = size_of(jpath);
    for (at = 0; at < size; at += ROUNDS > 5 ? 1 : 23) {
        hurt(jpath, at);
        CHECK_EQ(doc_open(&d, &ed_doctype_write, "d.gw", DOC_READONLY,
                          &info), GE_OK);
        CHECK_STR(content(d), was[7]);
        CHECK_EQ(doc_hist_open(&h, d), GE_OK);
        n = doc_hist_count(h);
        lost = (u16)(lost + 8 - n);
        for (i = 0; i < n; i++) {
            rc = doc_hist_load(h, i, &v);
            if (rc != GE_OK)
                continue;               /* refused, or damaged on the way */
            if (n == 8 && strcmp(content(v), was[7 - i]) != 0)
                bad++;
            doc_close(v);
        }
        doc_hist_close(h);
        doc_close(d);
        hurt(jpath, at);
    }
    CHECK_EQ(bad, 0);
    CHECK(lost > 0);
    /* Behind the damage it goes on. */
    hurt(jpath, size / 2);
    d = reopen("d.gw");
    CHECK_STR(version(d, 1), was[6]);
    insert(d, 0, "more", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_STR(version(d, 1), was[7]);
    /* What lies before it goes when the journal is made smaller. */
    doc_close(d);
    d = shrink("d.gw", 700);
    CHECK(size_of(jpath) < 700);
    n = count(d);
    CHECK(n >= 3 && n < 8);
    for (i = 1; i < n; i++)
        CHECK_STR(version(d, i), was[8 - i]);
    doc_close(d);
}

/* ---- restoring ---- */

static int emit(void *ctx, const u8 *op, u16 n)
{
    return n ? doc_apply((Doc *)ctx, op, n, DOC_JOIN) : GE_TOOBIG;
}

static int morph(Doc *live, Doc *old)
{
    return tx_morph(tx(live), tx(old), emit, live);
}

static int broken(Doc *live, Doc *old)
{
    insert(live, 0, "half", 0);
    (void)old;
    return GE_NOMEM;
}

static int stop_now(u16 permille)
{
    (void)permille;
    return 1;
}

static void test_restore(void)
{
    DocOpenInfo info;
    DocHist *h;
    Doc *d, *v;
    char title[20], now_title[20];
    u16 r, i, k;
    int bad = 0;

    for (r = 0; r < ROUNDS; r++) {
        d = start("s.gw");
        for (i = 0; i < 6; i++) {
            for (k = (u16)(1 + rnd(20)); k > 0; k--)
                change(d);
            insert(d, 0, "v", 0);
            if (i == 2) {
                strcpy(was[0], content(d));
                gus_strlcpy(title, tx_prop_get(tx(d), "title") != NULL ?
                            tx_prop_get(tx(d), "title") : "", sizeof title);
            }
            CHECK_EQ(doc_save(d), GE_OK);
        }
        change(d);
        strcpy(was[1], content(d));
        CHECK_EQ(doc_hist_open(&h, d), GE_OK);
        CHECK_EQ(doc_hist_load(h, 3, &v), GE_OK);
        doc_hist_close(h);
        CHECK_EQ(doc_restore(d, v, broken), GE_NOMEM);
        CHECK_STR(content(d), was[1]);
        tx_diff_progress(stop_now);
        CHECK_EQ(doc_restore(d, v, morph), GE_CANCEL);
        tx_diff_progress(NULL);
        CHECK_STR(content(d), was[1]);
        CHECK_EQ(doc_restore(d, v, morph), GE_OK);
        doc_close(v);
        if (strcmp(content(d), was[0]) != 0)
            bad++;
        gus_strlcpy(now_title, tx_prop_get(tx(d), "title") != NULL ?
                    tx_prop_get(tx(d), "title") : "", sizeof now_title);
        CHECK_STR(now_title, title);
        /* One step back, one forward; and after a crash it is still so. */
        CHECK_EQ(doc_undo(d), GE_OK);
        if (strcmp(content(d), was[1]) != 0)
            bad++;
        CHECK_EQ(doc_redo(d), GE_OK);
        if (strcmp(content(d), was[0]) != 0)
            bad++;
        CHECK_EQ(doc_flush(d), GE_OK);
        doc_abandon(d);
        CHECK_EQ(doc_open(&d, &ed_doctype_write, "s.gw", 0, &info), GE_OK);
        CHECK(info.recovered);
        if (strcmp(content(d), was[0]) != 0)
            bad++;
        CHECK_EQ(doc_save(d), GE_OK);
        CHECK_STR(version(d, 0), was[0]);
        CHECK_STR(version(d, 4), was[0]);
        doc_close(d);
    }
    CHECK_EQ(bad, 0);
}

/* A comment, the deletion of its text and the undo of that, in a session
 * that ended in a crash. */
static void test_comments(void)
{
    DocOpenInfo info;
    TxComment c;
    Doc *d = start("c.gw");
    u8 op[20];

    CHECK_EQ(doc_save(d), GE_OK);
    set_comment(d, 1, 4, 8, "Which one?");
    set_comment(d, 2, 9, 14, "Stands");
    CHECK_EQ(doc_apply(d, op, tx_op_delete(op, sizeof op, 2, 9), 0), GE_OK);
    CHECK_EQ(tx_cmt_get(tx(d), 0, &c), GE_OK);
    CHECK(c.from == 2 && c.to == 2);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(tx_cmt_count(tx(d)), 1);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "c.gw", 0, &info), GE_OK);
    CHECK(info.recovered);
    CHECK_STR(content(d),
              "@p The \\cs{1}mill\\ce{1} \\cs{2}stood\\ce{2} by the river\n"
              "@cm 1 0 open 0 Ann\tWhich one?\n@cm 2 0 open 0 Ann\tStands\n");
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(300000UL, 100000UL, 0), GE_OK);
    GT_RUN(test_list);
    GT_RUN(test_signed);
    GT_RUN(test_save_version_as);
    GT_RUN(test_round_trip);
    GT_RUN(test_limit);
    GT_RUN(test_damage);
    GT_RUN(test_restore);
    GT_RUN(test_comments);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_locks(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
