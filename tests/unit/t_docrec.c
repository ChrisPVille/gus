/* t_docrec.c -- gusdoc: crash recovery, damaged journals, locks, journal
 * tools. A crash is doc_abandon(): memory goes, files stay. */
#include "t_doctoy.h"
#include "t_child.h"
#ifdef GUS_UNIX
#include <signal.h>
#include <sys/resource.h>
#include <sys/time.h>
#endif

#define PAUSE 500

static u8 filebuf[4096];

/* Reads a whole small file into filebuf. */
static u16 get_file(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n;

    if (f < 0)
        return 0;
    n = os_read(f, filebuf, sizeof filebuf);
    os_close(f);
    return n > 0 ? (u16)n : 0;
}

/* A document with saved text "saved" and three unsaved operations that
 * reached the journal when the machine stopped. */
static void crash_doc(const char *path)
{
    Doc *d;

    make_doc(path, "saved");
    d = open_ok(path, 0, NULL);
    ins(d, 5, "1", 0);
    ins(d, 6, "2", 0);
    ins(d, 7, "3", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
}

static void test_recovery(void)
{
    DocOpenInfo info;
    Doc *d;

    crash_doc("a.ty");
    CHECK(os_names_83() ? held("a.ty") : !held("a.ty"));
    d = open_ok("a.ty", 0, &info);          /* DOS: takes over the lock */
    CHECK(info.recovered && !info.read_only && !info.journal_dropped);
    CHECK(!info.locked_by_other);
    CHECK_EQ(info.recovered_ops, 3);
    CHECK_STR(text(d), "saved123");
    CHECK_EQ(doc_revision(d), 4);
    CHECK(doc_modified(d));
    CHECK(!doc_can_undo(d));
    /* A second crash, with more work that includes undo. */
    ins(d, 8, "4", 0);
    del(d, 0, 5, 0);
    CHECK_STR(text(d), "1234");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    ins(d, 0, "lost", 0);                   /* never left the buffer */
    doc_abandon(d);
    d = open_ok("a.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 6);
    CHECK_STR(text(d), "saved1234");
    CHECK_EQ(doc_revision(d), 7);
    /* Closing without saving keeps the work for next time. */
    doc_close(d);
    CHECK(!held("a.ty"));
    d = open_ok("a.ty", 0, &info);
    CHECK(info.recovered);
    CHECK_STR(text(d), "saved1234");
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = open_ok("a.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "saved1234");
    doc_close(d);
    check_clean("a.ty");
}

static void test_recover_new_file(void)
{
    DocOpenInfo info;
    Doc *d;

    wipe("n.ty");
    d = open_ok("n.ty", DOC_CREATE, NULL);
    ins(d, 0, "never saved", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("n.ty", DOC_CREATE, &info);
    CHECK(info.recovered);
    CHECK_STR(text(d), "never saved");
    doc_discard(d);
    CHECK_EQ(fsize(side("n.ty", 'j')), -1);
    CHECK_EQ(fsize("n.ty"), -1);
    check_clean("n.ty");
}

static void test_discard(void)
{
    DocOpenInfo info;
    long before;
    Doc *d;

    make_doc("d.ty", "saved");
    before = fsize(side("d.ty", 'j'));
    d = open_ok("d.ty", 0, NULL);
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    ins(d, 0, "y", 0);
    doc_discard(d);
    CHECK_EQ(fsize(side("d.ty", 'j')), before);
    CHECK_EQ(fsize(side("d.ty", 'n')), -1);
    d = open_ok("d.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "saved");
    CHECK_EQ(doc_revision(d), 1);
    doc_close(d);
    /* Declining recovery when opening. */
    crash_doc("d.ty");
    d = open_ok("d.ty", DOC_NORECOVER, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "saved");
    CHECK_EQ(doc_revision(d), 1);
    CHECK(!doc_modified(d));
    doc_close(d);
    d = open_ok("d.ty", 0, &info);
    CHECK(!info.recovered);
    doc_close(d);
    check_clean("d.ty");
}

/* The journal cut at every length within its last two entries. */
static void test_torn_tail(void)
{
    DocOpenInfo info;
    long full, cut;
    Doc *d;

    crash_doc("t.ty");
    full = fsize(side("t.ty", 'j'));
    for (cut = 1; cut <= 38; cut += cut == 1 ? 9 : 7) {
        crash_doc("t.ty");
        CHECK_EQ(get_file(side("t.ty", 'j')), full);
        put_file(side("t.ty", 'j'), filebuf, (u16)(full - cut));
        d = open_ok("t.ty", 0, &info);
        CHECK(info.recovered && !info.journal_dropped);
        CHECK_EQ(info.recovered_ops, cut < 20 ? 2 : 1);
        CHECK_STR(text(d), cut < 20 ? "saved12" : "saved1");
        /* What is appended now must be readable: the tail is gone. */
        ins(d, 0, "+", 0);
        CHECK_EQ(doc_flush(d), GE_OK);
        doc_abandon(d);
        d = open_ok("t.ty", 0, &info);
        CHECK_STR(text(d), cut < 20 ? "+saved12" : "+saved1");
        doc_discard(d);
    }
    check_clean("t.ty");
}

/* Garbage after good entries, and damage in the middle. */
static void test_damage(void)
{
    DocOpenInfo info;
    u16 n;
    Doc *d;

    crash_doc("g.ty");
    n = get_file(side("g.ty", 'j'));
    memset(filebuf + n, 0xFF, 50);
    put_file(side("g.ty", 'j'), filebuf, (u16)(n + 50));
    d = open_ok("g.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 3);
    doc_abandon(d);
    CHECK_EQ(fsize(side("g.ty", 'j')), n);
    filebuf[n - 19 - 3] ^= 1;                   /* inside the second OP */
    put_file(side("g.ty", 'j'), filebuf, n);
    d = open_ok("g.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_STR(text(d), "saved1");
    doc_discard(d);
    /* An empty journal is a crash at the very start, not a mismatch. */
    put_file(side("g.ty", 'j'), "", 0);
    d = open_ok("g.ty", 0, &info);
    CHECK(!info.journal_dropped);
    doc_close(d);
    CHECK_EQ(fsize(side("g.ty", 'j')), -1);
    /* So is one with a header only, whoever began it, or with zeros where
     * the header should be. */
    for (n = 0; n < 3; n++) {
        static Journal j;

        if (n == 2 && os_names_83())
            break;
        put_file(side("g.ty", 'j'), filebuf, 0);
        CHECK_EQ(jr_create(&j, side("g.ty", 'j'), n ? "longername" : "toy",
                           OS_TRUNC), GE_OK);
        if (n == 2)
            memset(j.buf, 0, j.len);
        CHECK_EQ(jr_sync(&j), GE_OK);
        jr_close(&j);
        d = open_ok("g.ty", 0, &info);
        CHECK(!info.journal_dropped && !info.recovered && !info.read_only);
        CHECK(d->later);
        ins(d, 0, "x", 0);
        CHECK_EQ(doc_flush(d), GE_OK);
        doc_abandon(d);
        d = open_ok("g.ty", 0, &info);
        CHECK_EQ(info.recovered_ops, 1);
        CHECK_STR(text(d), "xsaved");
        doc_discard(d);
        os_remove(side("g.ty", 'j'));
    }
    check_clean("g.ty");
}

static void test_mismatch(void)
{
    DocOpenInfo info;
    Doc *d;
    long size;

    crash_doc("m.ty");
    size = fsize(side("m.ty", 'j'));
    put_file("m.ty", "toy 9\nother", 11);       /* same size as before */
    d = open_ok("m.ty", 0, &info);
    CHECK(info.journal_dropped && !info.recovered && !info.read_only);
    CHECK_STR(text(d), "other");
    CHECK_EQ(doc_revision(d), 9);
    CHECK_EQ(fsize(side("m.ty", 'o')), size);
    ins(d, 0, "an", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("m.ty", 0, &info);              /* the new journal works */
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "another");
    doc_discard(d);
    /* A file that is no journal, and one of another type. */
    put_file(side("m.ty", 'j'), "what is this", 12);
    d = open_ok("m.ty", 0, &info);
    CHECK(info.journal_dropped);
    CHECK_EQ(fsize(side("m.ty", 'o')), 12);
    doc_close(d);
    check_clean("m.ty");
}

/* An operation the model refuses: earlier work is kept, the journal too. */
static void test_replay_failure(void)
{
    DocOpenInfo info;
    u8 op[5];
    Doc *d;
    long size;

    make_doc("r.ty", "saved");
    d = open_ok("r.ty", 0, NULL);
    ins(d, 5, "1", 0);
    op[0] = 'd';
    gus_put16(op + 1, 500);
    gus_put16(op + 3, 1);
    CHECK_EQ(jr_append(&d->j, JR_OP, 0, 3, 0, 1, op, 5), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    size = fsize(side("r.ty", 'j'));
    d = open_ok("r.ty", 0, &info);
    CHECK(info.recovered && info.journal_dropped);
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_STR(text(d), "saved1");
    CHECK_EQ(doc_revision(d), 2);
    CHECK_EQ(fsize(side("r.ty", 'o')), size);
    doc_abandon(d);
    d = open_ok("r.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "saved1");
    doc_discard(d);
    /* No memory while replaying refuses the document, keeps everything. */
    crash_doc("r.ty");
    toy_fail = 2;
    CHECK_EQ(doc_open(&d, &toy_type, "r.ty", 0, &info), GE_NOMEM);
    CHECK(!held("r.ty"));
    d = open_ok("r.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 3);
    doc_discard(d);
    check_clean("r.ty");
}

#ifdef GUS_UNIX
/* No file may get longer than that (0: as before): the system refuses it as a
 * full disk does, on Linux in the middle of a write. */
static void limit(u32 bytes)
{
    struct rlimit r;

    getrlimit(RLIMIT_FSIZE, &r);
    r.rlim_cur = bytes != 0 ? (rlim_t)bytes : r.rlim_max;
    CHECK_EQ(setrlimit(RLIMIT_FSIZE, &r), 0);
}

/* The disk is full after the first of two entries. If the work is thrown away
 * then, that one must not come back. */
static void test_full_dropped(void)
{
    DocOpenInfo info;
    u32 size;
    Doc *d;

    signal(SIGXFSZ, SIG_IGN);
    make_doc("f.ty", "saved");
    d = open_ok("f.ty", 0, NULL);
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    d = open_ok("f.ty", 0, NULL);
    size = d->j.size;
    limit(size + 25);
    ins(d, 0, "y", 0);
    ins(d, 0, "0123456789", 0);
    CHECK(doc_flush(d) != GE_OK);
    CHECK_EQ(d->j.size, size);
#ifdef GUS_HOST         /* NetBSD writes nothing of what does not fit a limit */
    CHECK_EQ(fsize(side("f.ty", 'j')), size + 25);
#endif
    doc_discard(d);
    limit(0);
    CHECK_EQ(fsize(side("f.ty", 'j')), size);
    d = open_ok("f.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "xsaved");
    doc_close(d);
    check_clean("f.ty");
}
#endif

/* ---- locks ---- */

static void put_lock(const char *path, const char *host, u32 pid)
{
    char line[100];
    u16 n = gus_fmt(line, sizeof line, "gus-lock 1 someone %s %lu 1000\n",
                    host, (unsigned long)pid);

    put_file(side(path, 'l'), line, n);
}

/* Whether the document at path names this process as its holder, read as any
 * other program reads it. */
static int holder_is_me(const char *path)
{
    char line[JR_HEAD_MAX + 1], want[24];
    OsFile f = os_open(side(path, os_names_83() ? 'l' : 'j'), OS_RD);
    char *p = line;
    i16 n;

    if (f < 0)
        return 0;
    n = os_read(f, line, sizeof line - 1);
    os_close(f);
    if (n <= 0)
        return 0;
    line[n] = '\0';
    if (!os_names_83())
        p += 6 + line[5] + 2;               /* behind the type and the CRC */
    gus_fmt(want, sizeof want, " %lu ", (unsigned long)os_pid());
    return strncmp(p, "gus-lock 1 ", 11) == 0 && strstr(p, want) != NULL &&
           p[strlen(p) - 1] == '\n';
}

/* What does not depend on how the system locks. */
static void test_locks(void)
{
    DocLockInfo lock;
    DocOpenInfo info;
    Doc *d, *e;
    long size;

    make_doc("l.ty", "text");
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_NOTFOUND);
    CHECK_EQ(doc_lock_break("l.ty"), GE_NOTFOUND);
    d = open_ok("l.ty", 0, &info);
    CHECK(!info.read_only && info.lock.mine);
    /* It names its holder from the moment the document is open: no tick,
     * operation or query of ours has to come first. */
    CHECK(holder_is_me("l.ty"));
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);
    CHECK(lock.mine && !lock.stale);
    CHECK_EQ(lock.pid, os_pid());
    CHECK(lock.user[0] != '\0' && lock.time != 0);
    /* The same document a second time, even within one process. */
    e = open_ok("l.ty", 0, &info);
    CHECK(info.locked_by_other && info.read_only && info.lock.mine);
    CHECK_EQ(info.lock.pid, os_pid());
    CHECK(doc_read_only(e));
    CHECK_EQ(ins(e, 0, "x", 0), GE_PERM);
    CHECK_EQ(doc_save(e), GE_PERM);
    CHECK_EQ(doc_undo(e), GE_NOTFOUND);
    CHECK_EQ(doc_save_as(e, "l.ty"), GE_LOCKED);
    doc_close(e);
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);     /* still ours */
    /* The lock outlasts a save and what follows it. */
    ins(d, 0, "a", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK(holder_is_me("l.ty"));
    ins(d, 0, "b", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(holder_is_me("l.ty"));
    doc_close(d);
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_NOTFOUND);
    CHECK_EQ(fsize(side("l.ty", 'l')), -1);

    /* Another machine: nothing can be known. */
    size = fsize(side("l.ty", 'j'));
    other_lock("l.ty");
    d = open_ok("l.ty", 0, &info);
    CHECK(info.read_only && info.locked_by_other && !info.no_journal);
    CHECK_STR(text(d), "atext");
    CHECK_STR(info.lock.user, "someone");
    CHECK_STR(info.lock.host, "elsewhere");
    CHECK_EQ(info.lock.pid, 77);
    CHECK_EQ(info.lock.time, 1000);
    CHECK(!info.lock.stale && !info.lock.mine);
    doc_close(d);
    CHECK(held("l.ty"));                        /* not ours to remove */
    CHECK_EQ(fsize(side("l.ty", 'j')), size);
    other_unlock("l.ty");

    /* Someone takes our lock away, and then the document. */
    d = open_ok("l.ty", 0, &info);
    CHECK(!info.read_only);
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(os_names_83() ? doc_lock_break("l.ty")
                           : os_remove(side("l.ty", 'j')), GE_OK);
    other_lock("l.ty");
    CHECK_EQ(doc_save(d), GE_LOCKED);
    CHECK(doc_modified(d));
    other_unlock("l.ty");
    CHECK_EQ(doc_save(d), GE_OK);               /* free again: retaken */
    CHECK(!doc_modified(d));
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);
    CHECK(lock.mine);
    CHECK_EQ(doc_undo(d), GE_OK);               /* with its history */
    CHECK_STR(text(d), "atext");
    CHECK_EQ(doc_redo(d), GE_OK);
    ins(d, 0, "y", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("l.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "yxatext");
    /* Closing leaves the lock of a new owner alone. */
    CHECK_EQ(os_names_83() ? doc_lock_break("l.ty")
                           : os_remove(side("l.ty", 'j')), GE_OK);
    other_lock("l.ty");
    doc_discard(d);
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);
    CHECK_STR(lock.host, "elsewhere");
    other_unlock("l.ty");
    check_clean("l.ty");
}

/* Lock files can outlive their holder. */
static void test_lock_files(void)
{
    char host[32];
    DocLockInfo lock;
    DocOpenInfo info;
    Doc *d;

    make_doc("l.ty", "text");
    os_host_name(host, sizeof host);
    host[sizeof host - 1] = '\0';
    if (host[0] == '\0')
        gus_strlcpy(host, "-", sizeof host);    /* as the lock writes it */
    if (!os_names_83()) {
        /* One that an earlier version of GUS left means nothing. */
        put_lock("l.ty", host, 1);
        CHECK(!held("l.ty"));
        d = open_ok("l.ty", 0, &info);
        CHECK(!info.read_only);
        doc_close(d);
        check_clean("l.ty");
        return;
    }
    /* A process that is gone. */
    put_lock("l.ty", host, 0x7FFFFFF0UL);
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);
    CHECK(lock.stale && !lock.mine);
    CHECK_STR(lock.user, "someone");
    d = open_ok("l.ty", 0, &info);
    CHECK(!info.read_only && !info.locked_by_other && info.lock.mine);
    doc_close(d);
    /* The number of ours: DOS has only one process. */
    put_lock("l.ty", host, 1);
    d = open_ok("l.ty", 0, &info);
    CHECK(!info.read_only);
    doc_close(d);
    /* Nobody in particular: the program ended right after opening. */
    put_file(side("l.ty", 'l'), "", 0);
    d = open_ok("l.ty", 0, &info);
    CHECK(info.read_only && info.locked_by_other && !info.lock.stale);
    doc_close(d);
    /* A damaged lock is somebody's. */
    put_file(side("l.ty", 'l'), "gus-l", 5);
    CHECK_EQ(doc_lock_query("l.ty", &lock), GE_OK);
    CHECK(!lock.stale && !lock.mine);
    CHECK_STR(lock.user, "?");
    CHECK_EQ(doc_lock_break("l.ty"), GE_OK);
    check_clean("l.ty");
}

/* A session in another process holds the document, and then is killed: the
 * document is free at once, and its work is recovered. */
static const char *program;

static void child(void)
{
    Doc *d = open_ok("c.ty", 0, NULL);

    ins(d, 5, "!", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    child_ready();
}

static void test_killed_holder(void)
{
    DocOpenInfo info;
    DocLockInfo lock;
    Doc *d;

    if (os_names_83())
        return;
    make_doc("c.ty", "saved");
    child_start(program);
    d = open_ok("c.ty", 0, &info);
    CHECK(info.read_only && info.locked_by_other);
    CHECK(!info.lock.mine && !info.recovered);
    CHECK(info.lock.pid != 0 && info.lock.pid != os_pid());
    CHECK(info.lock.time != 0);
    CHECK_STR(text(d), "saved");
    CHECK_EQ(doc_lock_break("c.ty"), GE_LOCKED);
    CHECK_EQ(doc_save_as(d, "c.ty"), GE_LOCKED);
    doc_close(d);
    CHECK_EQ(doc_lock_query("c.ty", &lock), GE_OK);
    CHECK_EQ(lock.pid, info.lock.pid);
    child_kill();
    CHECK(!held("c.ty"));
    d = open_ok("c.ty", 0, &info);
    CHECK(!info.read_only && !info.locked_by_other && info.recovered);
    CHECK_STR(text(d), "saved!");
    CHECK(holder_is_me("c.ty"));
    doc_discard(d);
    check_clean("c.ty");
}

static u32 perm_of(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.perm : 0;
}

/* In a directory that several people share the journal can be used by all who
 * can use the document, and by nobody else. */
static void test_shared(void)
{
    static const char *const mode[] = { "664", "660", "600", "640", "644" };
    static const u32 perm[] = { 0664, 0660, 0600, 0640, 0644 };
    char cmd[40];
    DocOpenInfo info;
    OsFile f;
    Doc *d;
    int i;

    if (os_names_83())
        return;
    for (i = 0; i < (int)GUS_COUNT(mode); i++) {
        make_doc("s.ty", "text");
        gus_fmt(cmd, sizeof cmd, "chmod %s s.ty", mode[i]);
        CHECK_EQ(os_run(cmd, NULL, NULL), 0);
        d = open_ok("s.ty", 0, NULL);
        CHECK_EQ(perm_of(side("s.ty", 'j')), perm[i]);
        ins(d, 0, "a", 0);
        CHECK_EQ(doc_save(d), GE_OK);
        CHECK_EQ(perm_of("s.ty"), perm[i]);
        CHECK_EQ(perm_of(side("s.ty", 'j')), perm[i]);
        doc_close(d);
        /* The copy of a journal that does not fit is as private. */
        put_file("s.ty", "toy 9\nother", 11);
        d = open_ok("s.ty", 0, &info);
        CHECK(info.journal_dropped);
        CHECK_EQ(perm_of(side("s.ty", 'o')), perm[i]);
        doc_close(d);
    }
    /* A journal of somebody who does not let us write it. The superuser is
     * not stopped by that. */
    make_doc("s.ty", "text");
    d = open_ok("s.ty", 0, NULL);
    ins(d, 0, "a", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(os_run("chmod 444 .s.ty.gj", NULL, NULL), 0);
    f = os_open(side("s.ty", 'j'), OS_RDWR);
    if (f >= 0) {
        os_close(f);
        doc_close(d);
    } else {
        Doc *e = open_ok("s.ty", 0, &info);

        /* Who has the document is known all the same. */
        CHECK(info.read_only && info.locked_by_other && info.lock.mine);
        CHECK(!info.no_journal);
        doc_close(e);
        doc_close(d);
        d = open_ok("s.ty", 0, &info);
        CHECK(info.read_only && !info.locked_by_other && info.no_journal);
        CHECK_STR(text(d), "atext");
        CHECK_EQ(ins(d, 0, "x", 0), GE_PERM);
        doc_close(d);
        CHECK(fsize(side("s.ty", 'j')) > 0);
    }
    check_clean("s.ty");
}

static void test_read_only(void)
{
    DocOpenInfo info;
    Doc *d;
    u16 n;
    static u8 was[600];

    crash_doc("o.ty");
    CHECK_EQ(doc_lock_break("o.ty"), os_names_83() ? GE_OK : GE_NOTFOUND);
    n = get_file(side("o.ty", 'j'));
    CHECK(n > 0 && n <= sizeof was);
    memcpy(was, filebuf, n);
    d = open_ok("o.ty", DOC_READONLY, &info);
    CHECK(info.read_only && !info.locked_by_other && !info.recovered);
    CHECK_STR(text(d), "saved");
    CHECK_EQ(ins(d, 0, "x", 0), GE_PERM);
    CHECK_EQ(doc_save(d), GE_PERM);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_tick(d, os_ticks() + 5000);
    CHECK(!doc_modified(d) && !doc_can_undo(d));
    CHECK_EQ(fsize(side("o.ty", 'l')), -1);
    doc_discard(d);
    CHECK_EQ(get_file(side("o.ty", 'j')), n);
    CHECK_MEM(filebuf, was, n);
    /* No journal is made for a document that has none. */
    os_remove(side("o.ty", 'j'));
    d = open_ok("o.ty", DOC_READONLY, NULL);
    doc_close(d);
    CHECK_EQ(fsize(side("o.ty", 'j')), -1);
    check_clean("o.ty");
}

/* A directory nobody may write. Needs chmod, and a user it applies to: the
 * superuser and DOS are not stopped by it. */
static void test_read_only_dir(void)
{
    DocOpenInfo info;
    OsFile f;
    Doc *d;

    if (os_mkdir("ro") != GE_OK)
        return;
    make_doc("ro/a.ty", "text");
    os_remove(side("ro/a.ty", 'j'));
    if (os_run("chmod 555 ro", NULL, NULL) != 0)
        return;
    f = os_open("ro/probe", OS_WR | OS_CREATE);
    if (f >= 0) {
        os_close(f);
    } else {
        d = open_ok("ro/a.ty", 0, &info);
        CHECK(info.read_only && !info.locked_by_other && info.no_journal);
        CHECK_STR(text(d), "text");
        CHECK_EQ(ins(d, 0, "x", 0), GE_PERM);
        doc_close(d);
    }
    os_run("chmod 755 ro", NULL, NULL);
    os_remove("ro/probe");
    check_clean("ro/a.ty");
    CHECK_EQ(os_rmdir("ro"), GE_OK);
}

/* ---- tools ---- */

static u8 dump[2048];

static u16 dump_lines(const char *path, int want)
{
    IoWr w;
    u16 i, lines = 0;

    io_wr_mem(&w, dump, sizeof dump - 1);
    CHECK_EQ(doc_journal_dump(path, &w), want);
    dump[w.len] = '\0';
    for (i = 0; i < w.len; i++)
        lines = (u16)(lines + (dump[i] == '\n'));
    return lines;
}

static void test_tools(void)
{
    char j[GUS_PATH_MAX];
    u32 count;
    u16 n;

    crash_doc("j.ty");
    gus_strlcpy(j, side("j.ty", 'j'), sizeof j);
    n = get_file(j);
    CHECK_EQ(doc_journal_check(j, 0, &count), GE_OK);
    /* AUTHOR, SNAPSHOT of nothing, OP, SNAPSHOT, three OPs. */
    CHECK_EQ(count, 7);
    CHECK_EQ(dump_lines(j, GE_OK), 7);
    CHECK(strstr((char *)dump, " AUTHOR ---- rev=0 ") != NULL);
    CHECK(strstr((char *)dump, " SNAPSHOT ---- rev=1 ") != NULL);
    CHECK(strstr((char *)dump, " OP ---- rev=4 ") != NULL);
    CHECK(strstr((char *)dump, " author=1 490007000133\n") != NULL);
    /* Damage. */
    put_file(j, filebuf, (u16)(n - 5));
    CHECK_EQ(doc_journal_check(j, 0, &count), GE_FORMAT);
    CHECK_EQ(count, 6);
    CHECK_EQ(fsize(j), n - 5);
    CHECK_EQ(dump_lines(j, GE_FORMAT), 6);
    CHECK_EQ(doc_journal_check(j, 1, &count), GE_FORMAT);
    CHECK_EQ(count, 6);
    CHECK_EQ(fsize(j), n - 19);
    CHECK_EQ(doc_journal_check(j, 1, &count), GE_OK);
    CHECK_EQ(count, 6);
    /* Not journals. */
    CHECK_EQ(doc_journal_check("j.ty", 1, &count), GE_FORMAT);
    CHECK_EQ(count, 0);
    CHECK(fsize("j.ty") > 0);
    filebuf[4] = 9;
    put_file(j, filebuf, n);
    CHECK_EQ(doc_journal_check(j, 1, &count), GE_VERSION);
    CHECK_EQ(doc_journal_check("none.gj", 0, NULL), GE_NOTFOUND);
    check_clean("j.ty");
}

/* A journal another user started, and one user's entry found again. */
static void test_authors(void)
{
    static Journal j;
    static const u8 zoe[] = { 1, 3, 'z', 'o', 'e' };
    u8 snap[8];
    DocOpenInfo info;
    Doc *d;
    int i;

    wipe("w.ty");
    put_file("w.ty", "toy 5\nabc", 9);
    CHECK_EQ(jr_create(&j, side("w.ty", 'j'), "toy", OS_TRUNC), GE_OK);
    CHECK_EQ(jr_append(&j, JR_AUTHOR, 0, 5, 9, 1, zoe, 5), GE_OK);
    gus_put32(snap, 9);
    gus_put32(snap + 4, gus_crc32(0, (const u8 *)"toy 5\nabc", 9));
    CHECK_EQ(jr_append(&j, JR_SNAPSHOT, 0, 5, 9, 1, snap, 8), GE_OK);
    CHECK_EQ(jr_sync(&j), GE_OK);
    jr_close(&j);
    for (i = 0; i < 3; i++) {
        d = open_ok("w.ty", 0, &info);
        CHECK(!info.journal_dropped && !info.recovered);
        CHECK_EQ(d->author, 2);
        CHECK_EQ(doc_revision(d), 5 + i);
        ins(d, 0, "x", 0);
        CHECK_EQ(doc_save(d), GE_OK);
        doc_close(d);
    }
    CHECK_EQ(dump_lines(side("w.ty", 'j'), GE_OK), 12);
    check_clean("w.ty");
}

/* A journal of version 1 for the file w.ty: a CRC-32 in its SNAPSHOT, no
 * holder and one unsaved operation. */
static void old_journal(u32 crc)
{
    static Journal j;
    static const u8 zoe[] = { 1, 3, 'z', 'o', 'e' };
    static const u8 op[] = { 'I', 0, 3, 0, 1, 'd' };
    u8 snap[JR_ID1];
    u16 n;

    wipe("w.ty");
    put_file("w.ty", "toy 5\nabc", 9);
    CHECK_EQ(jr_create(&j, side("w.ty", 'j'), "toy", OS_TRUNC), GE_OK);
    j.len = (u16)(j.len - JR_HOLDER);
    n = (u16)(j.len - 2);
    j.buf[4] = 1;
    gus_put16(j.buf + n, gus_crc16(0xFFFF, j.buf, n));
    CHECK_EQ(jr_append(&j, JR_AUTHOR, 0, 5, 9, 1, zoe, 5), GE_OK);
    gus_put32(snap, 9);
    gus_put32(snap + 4, crc);
    CHECK_EQ(jr_append(&j, JR_SNAPSHOT, 0, 5, 9, 1, snap, JR_ID1), GE_OK);
    CHECK_EQ(jr_append(&j, JR_OP, 0, 6, 9, 1, op, sizeof op), GE_OK);
    CHECK_EQ(jr_sync(&j), GE_OK);
    jr_close(&j);
}

static void test_old_version(void)
{
    const u32 crc = gus_crc32(0, (const u8 *)"toy 5\nabc", 9);
    DocOpenInfo info;
    Doc *d;

    old_journal(crc);
    CHECK_EQ(dump_lines(side("w.ty", 'j'), GE_OK), 3);
    CHECK(strstr((char *)dump, " size=9 crc=") != NULL);
    d = open_ok("w.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_STR(text(d), "abcd");
    if (!os_names_83()) {
        /* It got room for the holder. */
        CHECK(holder_is_me("w.ty"));
        CHECK_EQ(fsize(side("w.ty", 't')), -1);
    }
    CHECK_EQ(doc_save(d), GE_OK);               /* a new entry in it */
    ins(d, 0, "x", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("w.ty", 0, &info);
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_STR(text(d), "xabcd");
    doc_discard(d);
    /* The file was changed. */
    old_journal(crc ^ 1);
    d = open_ok("w.ty", 0, &info);
    CHECK(info.journal_dropped && !info.recovered);
    CHECK_STR(text(d), "abc");
    doc_close(d);
    check_clean("w.ty");
}

/* Changes of a file that leave its length: the work must not be applied. */
static void test_changed_file(void)
{
    static const char *const other[] = {
        "toy 1\nsavee", "toy 1\nasved", "toy 1\ndaves", "toy 0\nsaved"
    };
    DocOpenInfo info;
    Doc *d;
    int i;

    if (os_names_83())
        return;                                 /* there with CR LF */
    for (i = 0; i < (int)GUS_COUNT(other); i++) {
        crash_doc("e.ty");
        CHECK_EQ(fsize("e.ty"), 11);
        put_file("e.ty", other[i], 11);
        d = open_ok("e.ty", 0, &info);
        CHECK(info.journal_dropped && !info.recovered);
        CHECK_STR(text(d), other[i] + 6);
        doc_close(d);
    }
    check_clean("e.ty");
}

/* Opening alone writes no entries, and on DOS no journal; the first operation
 * does, with nothing lost if the machine stops right after. */
static void test_journal_later(void)
{
    DocOpenInfo info;
    Doc *d;

    wipe("q.ty");
    put_file("q.ty", "toy 0\nabc", 9);
    d = open_ok("q.ty", 0, NULL);
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);               /* which changes the file */
    CHECK(d->later);
    CHECK_EQ(fsize(side("q.ty", 'j')), os_names_83() ? -1L : (long)d->j.size);
    ins(d, 3, "d", 0);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK(!doc_modified(d));
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_ok("q.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "abcd");
    doc_discard(d);
    os_remove(side("q.ty", 'j'));
    d = open_ok("q.ty", 0, NULL);
    CHECK_EQ(doc_save_as(d, "q2.ty"), GE_OK);
    ins(d, 0, "e", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    CHECK_EQ(fsize(side("q.ty", 'j')), -1);
    d = open_ok("q2.ty", 0, &info);
    CHECK_STR(text(d), "eabc");
    doc_discard(d);
    wipe("q2.ty");
    check_clean("q.ty");
}

/* ---- recovery snapshots ---- */

static u32 now = 1000;

static void pause_ticks(Doc *d)
{
    doc_tick(d, now += 1000);
    doc_tick(d, now += PAUSE);
    idle_all(d);
}

/* A document "saved" with n unsaved insertions, all in the journal. */
static Doc *long_session(const char *path, int n)
{
    Doc *d;
    int i;

    make_doc(path, "saved");
    d = open_ok(path, 0, NULL);
    for (i = 0; i < n; i++)
        ins(d, 0, i % 2 ? "b" : "a", 0);
    return d;
}

static void damage(const char *path)
{
    u16 n = get_file(path);

    CHECK(n > 100);
    filebuf[n / 2] ^= 1;
    put_file(path, filebuf, n);
}

static void test_snapshot(void)
{
    char gs[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;
    Toy *t;

    d = long_session("v.ty", SIDE_OPS);
    gus_strlcpy(gs, side("v.ty", 's'), sizeof gs);
    CHECK_STR(gs, os_names_83() ? "v.tyS" : ".v.ty.gs");
    pause_ticks(d);
    CHECK_EQ(fsize(gs), -1);                    /* not worth it yet */
    ins(d, 0, "c", 0);
    doc_tick(d, now += 1000);
    CHECK_EQ(fsize(gs), -1);                    /* the user is typing */
    doc_tick(d, now += PAUSE);
    idle_all(d);
    CHECK(fsize(gs) > SIDE_OPS);
    CHECK_EQ(fsize("v.ty"), os_names_83() ? 12 : 11);      /* as saved */
    CHECK(doc_modified(d));
    CHECK_EQ(fsize(side("v.ty", 't')), -1);
    ins(d, 0, "d", 0);
    ins(d, 0, "e", 0);
    CHECK_EQ(doc_undo(d), GE_OK);               /* across the RECOVER entry: */
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);

    d = open_ok("v.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_EQ(info.recovered_ops, 6);            /* the tail only */
    t = (Toy *)doc_model(d);
    CHECK_EQ(t->len, SIDE_OPS + 1 + 5);
    CHECK_MEM(t->data, "cbaba", 5);
    CHECK_MEM(t->data + SIDE_OPS + 1, "saved", 5);
    CHECK_EQ(doc_revision(d), 1 + SIDE_OPS + 1 + 6);
    CHECK(doc_modified(d));
    /* Closed without saving: it all stays for the next time. */
    doc_close(d);
    CHECK(fsize(gs) > 0);

    /* A damaged snapshot: everything is replayed. */
    damage(gs);
    d = open_ok("v.ty", 0, &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_EQ(info.recovered_ops, SIDE_OPS + 1 + 6);
    t = (Toy *)doc_model(d);
    CHECK_EQ(t->len, SIDE_OPS + 1 + 5);
    CHECK_MEM(t->data, "cbaba", 5);
    CHECK_EQ(doc_revision(d), 1 + SIDE_OPS + 1 + 6);
    /* The next pause writes a good one; nothing came after it. */
    pause_ticks(d);
    doc_abandon(d);
    d = open_ok("v.ty", 0, &info);
    CHECK(info.recovered);
    CHECK_EQ(info.recovered_ops, 0);
    CHECK_EQ(doc_revision(d), 1 + SIDE_OPS + 1 + 6);
    CHECK(doc_modified(d));
    CHECK_EQ(((Toy *)doc_model(d))->len, SIDE_OPS + 1 + 5);
    /* Saving makes it superfluous. */
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(fsize(gs), -1);
    doc_close(d);
    d = open_ok("v.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_EQ(((Toy *)doc_model(d))->len, SIDE_OPS + 1 + 5);
    doc_close(d);
    check_clean("v.ty");
}

/* A document whose journal holds a hand-made RECOVER entry, after two of
 * three operations: quicker than a thousand operations. */
static void snapped_doc_as(const char *path, int version)
{
    static const char body[] = "toy 3\nSNAP12";
    u8 b[JR_ID];
    GusSum s;
    Doc *d;

    make_doc(path, "saved");
    d = open_ok(path, 0, NULL);
    ins(d, 5, "1", 0);
    ins(d, 6, "2", 0);
    put_file(side(path, 's'), body, sizeof body - 1);
    gus_put32(b, sizeof body - 1);
    gus_sum_begin(&s);
    gus_sum_add(&s, (const u8 *)body, sizeof body - 1);
    gus_sum_end(&s);
    gus_put32(b + 4, s.a);
    gus_put32(b + 8, s.b);
    if (version == 1)
        gus_put32(b + 4, gus_crc32(0, (const u8 *)body, sizeof body - 1));
    CHECK_EQ(jr_append(&d->j, JR_RECOVER, 0, 3, 0, 1, b,
                       (u16)(version == 1 ? JR_ID1 : JR_ID)), GE_OK);
    ins(d, 0, "3", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
}

static void snapped_doc(const char *path)
{
    snapped_doc_as(path, 2);
}

static void test_snapshot_ends(void)
{
    DocOpenInfo info;
    Doc *d;

    snapped_doc("x.ty");
    CHECK_EQ(dump_lines(side("x.ty", 'j'), GE_OK), 8);
    CHECK(strstr((char *)dump, " RECOVER ---- rev=3 ") != NULL);
    CHECK(strstr((char *)dump, " size=12 sum=") != NULL);
    d = open_ok("x.ty", 0, &info);
    CHECK_STR(text(d), "3SNAP12");              /* it was used */
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_EQ(doc_revision(d), 4);
    doc_discard(d);
    CHECK_EQ(fsize(side("x.ty", 's')), -1);
    d = open_ok("x.ty", 0, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "saved");
    doc_close(d);

    snapped_doc("x.ty");                        /* gone */
    CHECK_EQ(os_remove(side("x.ty", 's')), GE_OK);
    d = open_ok("x.ty", 0, &info);
    CHECK_STR(text(d), "3saved12");
    CHECK_EQ(info.recovered_ops, 3);
    doc_discard(d);

    /* One of version 1, whose checksum is no longer computed: the same. */
    snapped_doc_as("x.ty", 1);
    d = open_ok("x.ty", 0, &info);
    CHECK_STR(text(d), "3saved12");
    CHECK_EQ(info.recovered_ops, 3);
    doc_discard(d);

    snapped_doc("x.ty");                        /* no longer a document */
    put_file(side("x.ty", 's'), "rubbish", 7);
    d = open_ok("x.ty", 0, &info);
    CHECK_STR(text(d), "3saved12");
    doc_discard(d);

    snapped_doc("x.ty");
    d = open_ok("x.ty", DOC_NORECOVER, &info);
    CHECK(!info.recovered);
    CHECK_STR(text(d), "saved");
    CHECK_EQ(fsize(side("x.ty", 's')), -1);
    doc_close(d);

    snapped_doc("x.ty");                        /* the file was changed */
    put_file("x.ty", "toy 9\nother", 11);
    d = open_ok("x.ty", 0, &info);
    CHECK(info.journal_dropped && !info.recovered);
    CHECK_STR(text(d), "other");
    CHECK_EQ(fsize(side("x.ty", 's')), -1);
    doc_close(d);

    snapped_doc("x.ty");                        /* saved under a new name */
    wipe("y.ty");
    d = open_ok("x.ty", 0, NULL);
    CHECK_EQ(doc_save_as(d, "y.ty"), GE_OK);
    CHECK_EQ(fsize(side("x.ty", 's')), -1);
    CHECK_EQ(fsize(side("y.ty", 's')), -1);
    doc_close(d);
    d = open_ok("y.ty", 0, &info);
    CHECK(!info.recovered && !info.journal_dropped);
    CHECK_STR(text(d), "3SNAP12");
    doc_close(d);
    wipe("y.ty");
    check_clean("x.ty");
}

/* On DOS the name may be taken: the document itself, or another file. */
static void test_snapshot_name_taken(void)
{
    Doc *d;

    if (!os_names_83())
        return;
    d = long_session("a.tys", 3);
    d->ops_since += SIDE_OPS;                   /* as if there were more */
    pause_ticks(d);
    CHECK(d->side_ops > 0 && !d->side);
    CHECK_EQ(fsize("a.tys"), 12);
    doc_discard(d);
    CHECK_EQ(fsize("a.tys"), 12);
    check_clean("a.tys");
    d = long_session("a.tyx", 3);
    put_file("a.tys", "mine", 4);
    d->ops_since += SIDE_OPS;
    pause_ticks(d);
    CHECK(d->side_ops > 0 && !d->side);
    doc_discard(d);
    CHECK_EQ(fsize("a.tys"), 4);
    os_remove("a.tys");
    check_clean("a.tyx");
}

/* The model without rev functions. */
static void test_no_rev(void)
{
    static DocType plain;
    DocOpenInfo info;
    Doc *d;

    plain = toy_type;
    plain.set_rev = NULL;
    plain.get_rev = NULL;
    wipe("p.ty");
    CHECK_EQ(doc_open(&d, &plain, "p.ty", DOC_CREATE, NULL), GE_OK);
    ins(d, 0, "abc", 0);
    CHECK_EQ(doc_save(d), GE_OK);
    ins(d, 0, "d", 0);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    CHECK_EQ(doc_open(&d, &plain, "p.ty", 0, &info), GE_OK);
    CHECK_EQ(info.recovered_ops, 1);
    CHECK_STR(text(d), "dabc");
    CHECK_EQ(doc_revision(d), 2);
    doc_discard(d);
    check_clean("p.ty");
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(100000UL, 60000UL, 0) != GE_OK)
        return 1;
    if (argc > 1) {                 /* see test_killed_holder */
        child();
        return GT_END();
    }
    program = argv[0];
    (void)to_disk;
    GT_RUN(test_recovery);
    GT_RUN(test_recover_new_file);
    GT_RUN(test_discard);
    GT_RUN(test_torn_tail);
    GT_RUN(test_damage);
    GT_RUN(test_mismatch);
    GT_RUN(test_replay_failure);
#ifdef GUS_UNIX
    GT_RUN(test_full_dropped);
#endif
    GT_RUN(test_locks);
    GT_RUN(test_lock_files);
    GT_RUN(test_killed_holder);
    GT_RUN(test_shared);
    GT_RUN(test_read_only);
    GT_RUN(test_read_only_dir);
    GT_RUN(test_tools);
    GT_RUN(test_authors);
    GT_RUN(test_old_version);
    GT_RUN(test_changed_file);
    GT_RUN(test_journal_later);
    GT_RUN(test_snapshot);
    toy_use = &toy_plain;
    GT_RUN(test_snapshot);
    toy_use = &toy_type;
    GT_RUN(test_snapshot_ends);
    GT_RUN(test_snapshot_name_taken);
    GT_RUN(test_no_rev);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
