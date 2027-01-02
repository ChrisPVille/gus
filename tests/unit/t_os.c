/* t_os.c -- gusos: files, directories, paths, time, processes, raw memory.
 * Runs in an empty scratch directory. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "gtest.h"
#include "t_child.h"
#include <stdlib.h>

#ifdef GUS_DOS
#include <dos.h>
extern unsigned __near _STACKTOP;   /* of the C library: where its near heap begins */
#endif
#ifdef GUS_UNIX
extern int putenv(char *);          /* not declared in strict C89 mode */
#endif
#ifdef GUS_HOST
#include <sys/stat.h>
extern int chmod(const char *, unsigned);
#endif

static int put_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    u16 n = (u16)strlen(text);

    if (f < 0)
        return f;
    if (os_write(f, text, n) != (i16)n) {
        os_close(f);
        return GE_IO;
    }
    return os_close(f);
}

/* Contents of a small file as a string; "?" if it cannot be read. */
static const char *get_file(const char *path)
{
    static char buf[128];
    OsFile f = os_open(path, OS_RD);
    i16 n;

    if (f < 0)
        return "?";
    n = os_read(f, buf, sizeof buf - 1);
    os_close(f);
    buf[n < 0 ? 0 : n] = '\0';
    return buf;
}

static void test_files(void)
{
    OsFile f;
    OsStat st;
    char b[16];

    CHECK_EQ(os_open("none.txt", OS_RD), GE_NOTFOUND);
    CHECK_EQ(os_open("none.txt", OS_RDWR), GE_NOTFOUND);
    CHECK_EQ(os_open("none.txt", OS_CREATE), GE_RANGE);
    f = os_open("a.txt", OS_RDWR | OS_CREATE);
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, "one\r\ntwo\n\032x", 11), 11);     /* binary */
    CHECK_EQ(os_write(f, "", 0), 0);
    CHECK_EQ(os_seek(f, 0, OS_SEEK_CUR), 11);
    CHECK_EQ(os_seek(f, 3, OS_SEEK_SET), 3);
    CHECK_EQ(os_write(f, "", 0), 0);        /* must not cut the file */
    CHECK_EQ(os_read(f, b, 3), 3);
    CHECK_MEM(b, "\r\nt", 3);
    CHECK_EQ(os_seek(f, -2, OS_SEEK_END), 9);
    CHECK_EQ(os_read(f, b, sizeof b), 2);
    CHECK_MEM(b, "\032x", 2);
    CHECK_EQ(os_read(f, b, sizeof b), 0);
    CHECK_EQ(os_seek(f, -4, OS_SEEK_CUR), 7);
    CHECK_EQ(os_seek(f, -1, OS_SEEK_SET), GE_RANGE);
    CHECK_EQ(os_seek(f, -12, OS_SEEK_END), GE_RANGE);
    CHECK_EQ(os_seek(f, 0, OS_SEEK_CUR), 7);        /* not moved */
    CHECK_EQ(os_write(f, "WO", 2), 2);
    CHECK_EQ(os_read(f, b, 40000U), GE_RANGE);
    CHECK_EQ(os_write(f, b, 40000U), GE_RANGE);
    CHECK_EQ(os_sync(f), GE_OK);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_STR(get_file("a.txt"), "one\r\ntwWO\032x");

    CHECK_EQ(os_stat("a.txt", &st), GE_OK);
    CHECK_EQ(st.size, 11);
    CHECK_EQ(st.is_dir, 0);
    CHECK_EQ(st.read_only, 0);
    CHECK(st.mtime > 1577836800UL);
    CHECK_EQ(os_stat("none.txt", &st), GE_NOTFOUND);

    /* OS_CREATE keeps an existing file, OS_TRUNC empties it. */
    f = os_open("a.txt", OS_WR | OS_CREATE);
    CHECK_EQ(os_write(f, "ONE", 3), 3);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_STR(get_file("a.txt"), "ONE\r\ntwWO\032x");
    CHECK_EQ(put_file("a.txt", "new"), GE_OK);
    CHECK_STR(get_file("a.txt"), "new");

    f = os_open("a.txt", OS_RDWR | OS_APPEND);
    CHECK_EQ(os_write(f, "er", 2), 2);
    CHECK_EQ(os_seek(f, 0, OS_SEEK_SET), 0);
    CHECK_EQ(os_write(f, "!", 1), 1);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_STR(get_file("a.txt"), "newer!");

    CHECK_EQ(os_open("a.txt", OS_WR | OS_CREATE | OS_EXCL), GE_EXISTS);
    CHECK_STR(get_file("a.txt"), "newer!");
    f = os_open("x.txt", OS_WR | OS_CREATE | OS_EXCL);
    CHECK(f >= 0);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_EQ(os_stat("x.txt", &st), GE_OK);
    CHECK_EQ(st.size, 0);

    CHECK_EQ(os_rename("a.txt", "b.txt"), GE_OK);
    CHECK_EQ(os_stat("a.txt", &st), GE_NOTFOUND);
    CHECK_STR(get_file("b.txt"), "newer!");
    CHECK_EQ(put_file("a.txt", "second"), GE_OK);
    CHECK_EQ(os_rename("a.txt", "b.txt"), GE_OK);   /* replaces */
    CHECK_STR(get_file("b.txt"), "second");
    CHECK_EQ(os_rename("none.txt", "b.txt"), GE_NOTFOUND);
    CHECK_STR(get_file("b.txt"), "second");

    CHECK_EQ(os_remove("b.txt"), GE_OK);
    CHECK_EQ(os_remove("x.txt"), GE_OK);
    CHECK_EQ(os_remove("b.txt"), GE_NOTFOUND);
}

static void test_truncate(void)
{
    OsFile f;
    OsStat st;

    f = os_open("cut.txt", OS_RDWR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(os_write(f, "0123456789", 10), 10);
    CHECK_EQ(os_truncate(f, 4), GE_OK);
    CHECK_EQ(os_seek(f, 0, OS_SEEK_END), 4);
    CHECK_EQ(os_write(f, "ab", 2), 2);
    CHECK_EQ(os_truncate(f, 6), GE_OK);         /* its size: no change */
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_STR(get_file("cut.txt"), "0123ab");
    f = os_open("cut.txt", OS_RDWR);
    CHECK_EQ(os_truncate(f, 0), GE_OK);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_EQ(os_stat("cut.txt", &st), GE_OK);
    CHECK_EQ(st.size, 0);
    CHECK_EQ(os_remove("cut.txt"), GE_OK);
    CHECK(os_truncate(55, 0) < 0);
}

static void test_copy_mode(void)
{
    CHECK_EQ(put_file("from.txt", "x"), GE_OK);
    CHECK_EQ(put_file("to.txt", "y"), GE_OK);
    CHECK_EQ(os_copy_mode("from.txt", "to.txt"), GE_OK);
    CHECK_EQ(os_copy_mode("none.txt", "to.txt"), GE_NOTFOUND);
    CHECK_EQ(os_copy_mode("from.txt", "none.txt"), GE_NOTFOUND);
    CHECK_STR(get_file("to.txt"), "y");
#ifdef GUS_HOST
    {
        struct stat sb;

        CHECK_EQ(chmod("from.txt", 0640), 0);
        CHECK_EQ(os_copy_mode("from.txt", "to.txt"), GE_OK);
        CHECK_EQ(stat("to.txt", &sb), 0);
        CHECK_EQ(sb.st_mode & 07777, 0640);
    }
#endif
    CHECK_EQ(os_remove("from.txt"), GE_OK);
    CHECK_EQ(os_remove("to.txt"), GE_OK);
}

static void test_big_file(void)
{
    static u8 buf[4096];
    OsFile f;
    OsStat st;
    u16 i;
    int ok = 1;

    f = os_open("big.dat", OS_RDWR | OS_CREATE | OS_TRUNC);
    for (i = 0; i < 20; i++) {              /* 80 KB: offsets need 32 bits */
        memset(buf, i + 1, sizeof buf);
        if (os_write(f, buf, sizeof buf) != (i16)sizeof buf)
            ok = 0;
    }
    CHECK_EQ(os_seek(f, 0, OS_SEEK_END), 81920L);
    CHECK_EQ(os_seek(f, 17L * 4096 - 1, OS_SEEK_SET), 17L * 4096 - 1);
    CHECK_EQ(os_read(f, buf, 2), 2);
    CHECK(buf[0] == 17 && buf[1] == 18);
    CHECK_EQ(os_seek(f, -70000L, OS_SEEK_END), 11920L);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_EQ(os_stat("big.dat", &st), GE_OK);
    CHECK_EQ(st.size, 81920L);
    CHECK_EQ(os_remove("big.dat"), GE_OK);
    CHECK(ok);
}

static void test_dirs(void)
{
    static const char *const names[5] = {
        "ONE.TXT", "TWO.TXT", "THREE.GW", "FOUR", "FIVE.X"
    };
    char path[GUS_PATH_MAX], cwd[GUS_PATH_MAX], cwd2[GUS_PATH_MAX];
    static OsDir d, d2;
    static OsDirEnt e;
    OsStat st;
    int i, seen[6], extra = 0, rc;

    CHECK_EQ(os_mkdir("sub"), GE_OK);
    CHECK_EQ(os_mkdir("sub"), GE_EXISTS);
    CHECK_EQ(os_stat("sub", &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_stat(".", &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_stat("/", &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_opendir(&d, "sub"), GE_OK);
    CHECK_EQ(os_readdir(&d, &e), GE_EOF);
    CHECK_EQ(os_readdir(&d, &e), GE_EOF);
    os_closedir(&d);
    CHECK_EQ(os_opendir(&d, "nodir"), GE_NOTFOUND);

    for (i = 0; i < 5; i++) {
        CHECK_EQ(os_path_join(path, sizeof path, "sub", names[i]), GE_OK);
        CHECK_EQ(put_file(path, "12345678" + i), GE_OK);
        seen[i] = 0;
    }
    seen[5] = 0;
    CHECK_EQ(os_mkdir("sub/DEEP"), GE_OK);
    CHECK_EQ(os_opendir(&d, "sub"), GE_OK);
    CHECK_EQ(os_opendir(&d2, "sub/DEEP"), GE_OK);       /* two at once */
    CHECK_EQ(os_readdir(&d2, &e), GE_EOF);
    os_closedir(&d2);
    while ((rc = os_readdir(&d, &e)) == GE_OK) {
        for (i = 0; i < 5; i++) {
            if (strcmp(e.name, names[i]) == 0) {
                seen[i]++;
                CHECK_EQ(e.size, 8 - i);
                CHECK_EQ(e.is_dir, 0);
                CHECK(e.mtime > 1577836800UL);
                break;
            }
        }
        if (i == 5) {
            if (strcmp(e.name, "DEEP") == 0 && e.is_dir)
                seen[5]++;
            else
                extra++;
        }
    }
    CHECK_EQ(rc, GE_EOF);
    os_closedir(&d);
    for (i = 0; i < 6; i++)
        CHECK_EQ(seen[i], 1);
    CHECK_EQ(extra, 0);

    CHECK(os_rmdir("sub") != GE_OK);                    /* not empty */
    CHECK_EQ(os_getcwd(cwd, sizeof cwd), GE_OK);
    CHECK_EQ(os_chdir("sub"), GE_OK);
    CHECK_EQ(os_getcwd(cwd2, sizeof cwd2), GE_OK);
    CHECK_EQ(gus_stricmp(os_path_base(cwd2), "sub"), 0);
    CHECK(strchr(cwd2, '\\') == NULL);
    CHECK_EQ(os_stat("one.txt", &st), os_names_83() ? GE_OK : GE_NOTFOUND);
    for (i = 0; i < 5; i++)
        CHECK_EQ(os_remove(names[i]), GE_OK);
    CHECK_EQ(os_chdir(cwd), GE_OK);
    CHECK_EQ(os_chdir("nodir"), GE_NOTFOUND);
    CHECK_EQ(os_rmdir("sub/DEEP"), GE_OK);
    CHECK_EQ(os_rmdir("sub"), GE_OK);
    CHECK_EQ(os_stat("sub", &st), GE_NOTFOUND);
}

static void test_paths(void)
{
    char b[GUS_PATH_MAX], c[GUS_PATH_MAX];
    char small[8];

    CHECK_EQ(os_path_join(b, sizeof b, "dir", "file"), GE_OK);
    CHECK_STR(b, "dir/file");
    CHECK_EQ(os_path_join(b, sizeof b, "dir/", "file"), GE_OK);
    CHECK_STR(b, "dir/file");
    CHECK_EQ(os_path_join(b, sizeof b, "/", "/file"), GE_OK);
    CHECK_STR(b, "/file");
    CHECK_EQ(os_path_join(b, sizeof b, "", "file"), GE_OK);
    CHECK_STR(b, "file");
    CHECK_EQ(os_path_join(small, sizeof small, "abc", "def"), GE_OK);
    CHECK_STR(small, "abc/def");
    CHECK_EQ(os_path_join(small, sizeof small, "abc", "defg"), GE_TOOBIG);
    CHECK_EQ(os_path_join(small, sizeof small, "abcdefg", ""), GE_TOOBIG);
    CHECK_EQ(os_path_join(small, sizeof small, "abcdefgh", "x"), GE_TOOBIG);

    CHECK_STR(os_path_base("/a/b/c.txt"), "c.txt");
    CHECK_STR(os_path_base("c.txt"), "c.txt");
    CHECK_STR(os_path_base("a\\b"), "b");
    CHECK_STR(os_path_base("dir/"), "");
    CHECK_STR(os_path_ext("a.b/c.txt"), "txt");
    CHECK_STR(os_path_ext("a.tar.gz"), "gz");
    CHECK_STR(os_path_ext("a.b/c"), "");
    CHECK_STR(os_path_ext(".profile"), "");
    CHECK_STR(os_path_ext("end."), "");

    CHECK_EQ(os_getcwd(c, sizeof c), GE_OK);
    CHECK_EQ(os_path_abs(b, sizeof b, "."), GE_OK);
    CHECK_STR(b, c);
    CHECK_EQ(os_path_abs(b, sizeof b, "./x.gw"), GE_OK);
    CHECK_STR(os_path_base(b), "x.gw");
    CHECK_EQ(memcmp(b, c, strlen(c)), 0);
    CHECK_EQ(strlen(b), strlen(c) + (c[strlen(c) - 1] == '/' ? 4 : 5));
    CHECK_EQ(os_path_abs(small, 3, "file"), GE_TOOBIG);
    if (os_names_83()) {
        CHECK_EQ(os_path_abs(b, sizeof b, "c:\\one\\.\\two\\..\\f.x"), GE_OK);
        CHECK_STR(b, "C:/one/f.x");
        CHECK_EQ(os_path_abs(b, sizeof b, "C:/../.."), GE_OK);
        CHECK_STR(b, "C:/");
        CHECK_STR(os_path_base("C:FILE"), "FILE");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "D/REPORT.GW", 'j'), GE_OK);
        CHECK_STR(b, "D/REPORT.GWJ");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "REPORT.GW", 'l'), GE_OK);
        CHECK_STR(b, "REPORT.GWL");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "NOTES.TXT", 'j'), GE_OK);
        CHECK_STR(b, "NOTES.TXJ");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "A.B/README", 'l'), GE_OK);
        CHECK_STR(b, "A.B/README.L");
        CHECK_EQ(os_path_sidecar(small, 5, "A.GW", 'j'), GE_TOOBIG);
        CHECK_EQ(os_path_sidecar(small, 6, "A.GW", 'j'), GE_OK);
    } else {
        CHECK_EQ(os_path_abs(b, sizeof b, "/a/b"), GE_OK);
        CHECK_STR(b, "/a/b");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "d/report.gw", 'j'), GE_OK);
        CHECK_STR(b, "d/.report.gw.gj");
        CHECK_EQ(os_path_sidecar(b, sizeof b, "report.gw", 'l'), GE_OK);
        CHECK_STR(b, ".report.gw.lk");
        CHECK_EQ(os_path_sidecar(small, 6, "a", 'j'), GE_OK);
        CHECK_EQ(os_path_sidecar(small, 5, "a", 'j'), GE_TOOBIG);
    }
    CHECK_EQ(os_path_sidecar(b, sizeof b, "a.gw", 'x'), GE_RANGE);
}

static void test_special_dirs(void)
{
    char b[GUS_PATH_MAX], home[GUS_PATH_MAX];
    OsStat st;
    OsFile f;

    CHECK_EQ(os_dir_home(home, sizeof home), GE_OK);
    CHECK_EQ(os_stat(home, &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_dir_config(b, sizeof b), GE_OK);
    CHECK_EQ(memcmp(b, home, strlen(home)), 0);
    CHECK_STR(os_path_base(b), os_names_83() ? "GUSCFG" : ".gus");
    CHECK_EQ(os_stat(b, &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_dir_config(b, sizeof b), GE_OK);        /* already there */
    CHECK_EQ(os_dir_data(b, sizeof b), GE_OK);
    CHECK_STR(os_path_base(b), os_names_83() ? "GUSDATA" : "gus");
    CHECK_EQ(os_stat(b, &st), GE_OK);
    CHECK_EQ(st.is_dir, 1);
    CHECK_EQ(os_dir_home(b, 2), GE_TOOBIG);
    CHECK_EQ(os_dir_lib(b, sizeof b), GE_OK);
    CHECK(b[0] != '\0');

    CHECK_EQ(os_tmp_name(b, sizeof b), GE_OK);
    CHECK_EQ(os_stat(b, &st), GE_NOTFOUND);
    f = os_open(b, OS_WR | OS_CREATE | OS_EXCL);
    CHECK(f >= 0);
    CHECK_EQ(os_close(f), GE_OK);
    CHECK_EQ(os_tmp_name(home, sizeof home), GE_OK);
    CHECK(strcmp(b, home) != 0);
    CHECK_EQ(os_remove(b), GE_OK);
}

static void test_time(void)
{
    u32 t0, t, last;
    i32 off;
    int i, ok = 1;

    CHECK(os_time() > 1577836800UL);            /* 2020-01-01 */
    CHECK(os_time() < 4102444800UL);            /* 2100-01-01 */
    off = os_tz_offset(os_time());
    CHECK(off >= -50400L && off <= 50400L);
    last = t0 = os_ticks();
    for (i = 0; i < 200; i++) {
        t = os_ticks();
        if (t - last > 5000)
            ok = 0;
        last = t;
    }
    CHECK(ok);
    t0 = os_ticks();
    os_sleep(200);
    t = os_ticks() - t0;
    CHECK(t >= 140 && t < 5000);        /* DOS counts in steps of 55 ms */
}

static void test_identity(void)
{
    char b[64];

    CHECK_EQ(os_user_name(b, sizeof b), GE_OK);
    CHECK(b[0] != '\0');
    os_user_given("Ann Miller");
    CHECK_EQ(os_author_name(b, sizeof b), GE_OK);
    if (os_getenv("GUSUSER") == NULL)
        CHECK_STR(b, "Ann Miller");
    CHECK_EQ(os_author_name(b, 4), GE_TOOBIG);
    os_user_given("");
    CHECK_EQ(os_user_name(b, sizeof b), GE_OK);
    CHECK_EQ(os_author_name(b + 32, 32), GE_OK);
    CHECK_STR(b + 32, b);
    CHECK_EQ(os_host_name(b, sizeof b), GE_OK);
    CHECK(b[0] != '\0');                /* also where the system has none */
    if (os_names_83())
        CHECK_STR(b, os_getenv("GUSHOST") ? os_getenv("GUSHOST") : "dos");
    CHECK(os_pid() > 0);
    CHECK(os_getenv("GUS_NO_SUCH_VARIABLE") == NULL);
#ifdef GUS_UNIX
    CHECK_EQ(os_pid_alive(os_pid()), 1);
    CHECK_EQ(os_pid_alive(0), 0);
    CHECK_EQ(os_pid_alive(0x7FFFFFF0UL), 0);
#else
    CHECK_EQ(os_pid_alive(1), 0);
#endif
}

static void test_run(void)
{
#ifdef GUS_UNIX
    static char lpr[] = "GUSLPR=cat > spool.out; echo \"q=$1\" >> spool.out";
    static char bad[] = "GUSLPR=cat > /dev/null; exit 3";
    OsFile f;

    CHECK_EQ(put_file("in.txt", "hello\n"), GE_OK);
    CHECK_EQ(os_run("tr a-z A-Z", "in.txt", "out.txt"), 0);
    CHECK_STR(get_file("out.txt"), "HELLO\n");
    CHECK_EQ(os_run("exit 7", NULL, NULL), 7);
    /* An interrupt meant for the command leaves us alive. */
    CHECK_EQ(os_run("kill -INT $PPID; kill -QUIT $PPID; exit 3", NULL, NULL),
             3);
    CHECK_EQ(os_run("cat", "none.txt", "out.txt"), GE_NOTFOUND);

    putenv(lpr);
    f = os_spool_open("laser 1");
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, "page\f", 5), 5);
    CHECK_EQ(os_spool_close(f), GE_OK);
    CHECK_STR(get_file("spool.out"), "page\fq=laser 1\n");
    putenv(bad);
    f = os_spool_open(NULL);
    CHECK(f >= 0);
    CHECK(os_spool_close(f) < 0);
    CHECK_EQ(os_spool_close(f), GE_RANGE);
#else
    OsFile f;

    CHECK_EQ(os_run("dir", NULL, NULL), GE_UNSUPPORTED);
    f = os_spool_open("SPOOL.OUT");
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, "page\f", 5), 5);
    CHECK_EQ(os_spool_close(f), GE_OK);
    CHECK_STR(get_file("SPOOL.OUT"), "page\f");
#endif
}

static void test_memory(void)
{
    u8 *a, *b;

    CHECK(os_mem_budget() >= 200000UL);
    a = (u8 *)os_seg_alloc(32768U);
    b = (u8 *)os_seg_alloc(32768U);
    CHECK(a != NULL && b != NULL);
    if (a != NULL && b != NULL) {
        memset(a, 1, 32768U);
        memset(b, 2, 32768U);
        CHECK(a[0] == 1 && a[32767] == 1 && b[0] == 2);
        a[5000] = 7;
        os_seg_touch(a, 32768U);        /* keeps what is there */
        os_seg_touch(b + 3, 1);
        os_seg_touch(b, 0);
        CHECK(a[0] == 1 && a[5000] == 7 && a[32767] == 1 && b[3] == 2);
    }
    os_seg_free(a);
    os_seg_free(b);
    CHECK(os_seg_alloc(0) == NULL);
    CHECK(os_seg_alloc(32769U) == NULL);
}

static void test_wrong_console(void)
{
    int x, y, b;

#ifdef GUS_UNIX
    OsVideo v;

    CHECK_EQ(os_vid_open(&v), GE_UNSUPPORTED);
    CHECK_EQ(os_kbd_read(0), 0);
#else
    u8 c;

    CHECK_EQ(os_tty_open(), GE_UNSUPPORTED);
    CHECK_EQ(os_tty_read(&c, 1, 0), GE_UNSUPPORTED);
#endif
    CHECK_EQ(os_mouse_get(&x, &y, &b), 0);
    os_tty_size(&x, &y);
    CHECK(x > 0 && y > 0);
    CHECK(os_tty_type() != NULL);
}

/* ---- locks ---- */

static const char *program;

/* The other process of test_lock_child(): holds the lock until it dies. */
static void child(void)
{
    OsFile f = os_open("lock.txt", OS_RDWR);

    CHECK_EQ(os_lock_try(f, 1), GE_OK);
    child_ready();
}

static void test_lock(void)
{
    OsFile f, g, h;
    OsStat st;

    CHECK_EQ(put_file("lock.txt", "text"), GE_OK);
    f = os_open("lock.txt", OS_RDWR);
    if (os_names_83()) {
        CHECK_EQ(os_lock_try(f, 1), GE_UNSUPPORTED);
        CHECK(os_is_file(f, "lock.txt"));
        CHECK_EQ(os_close_remove(f, "lock.txt"), GE_OK);
        CHECK_EQ(os_stat("lock.txt", &st), GE_NOTFOUND);
        f = os_create_like("lock.txt", NULL);
        CHECK(f >= 0);
        os_close(f);
        CHECK_EQ(os_create_like("lock.txt", NULL), GE_EXISTS);
        os_remove("lock.txt");
        return;
    }
    /* Each opening of the file counts, also within one process. */
    g = os_open("lock.txt", OS_RD);
    h = os_open("lock.txt", OS_RD);
    CHECK_EQ(os_lock_try(f, 1), GE_OK);
    CHECK_EQ(os_lock_try(f, 1), GE_OK);
    CHECK_EQ(os_lock_try(g, 1), GE_LOCKED);
    CHECK_EQ(os_lock_try(g, 0), GE_LOCKED);
    os_close(h);                        /* does not free the lock of f */
    CHECK_EQ(os_lock_try(g, 0), GE_LOCKED);
    CHECK_EQ(os_unlock(f), GE_OK);
    CHECK_EQ(os_lock_try(g, 0), GE_OK);
    h = os_open("lock.txt", OS_RD);
    CHECK_EQ(os_lock_try(h, 0), GE_OK);
    CHECK_EQ(os_lock_try(f, 1), GE_LOCKED);
    os_close(g);
    os_close(h);
    CHECK_EQ(os_lock_try(f, 1), GE_OK);
    /* A program we start does not inherit it. */
    g = os_open("lock.txt", OS_RD);
    CHECK_EQ(os_run("sleep 5 > /dev/null 2>&1 &", NULL, NULL), 0);
    os_close(f);
    CHECK_EQ(os_lock_try(g, 1), GE_OK);
    /* A name that is lost, or that another file has. */
    CHECK(os_is_file(g, "lock.txt"));
    CHECK_EQ(os_rename("lock.txt", "moved.txt"), GE_OK);
    CHECK(!os_is_file(g, "lock.txt"));
    CHECK(os_is_file(g, "moved.txt"));
    CHECK_EQ(put_file("lock.txt", "text"), GE_OK);
    CHECK(!os_is_file(g, "lock.txt"));
    CHECK_EQ(os_close_remove(g, "lock.txt"), GE_NOTFOUND);
    CHECK_STR(get_file("lock.txt"), "text");
    f = os_open("lock.txt", OS_RD);
    CHECK_EQ(os_close_remove(f, "lock.txt"), GE_OK);
    CHECK_EQ(os_stat("lock.txt", &st), GE_NOTFOUND);
    os_remove("moved.txt");
}

/* The lock of another process, and its end. */
static void test_lock_child(void)
{
    OsFile f;

    if (os_names_83())
        return;
    CHECK_EQ(put_file("lock.txt", "text"), GE_OK);
    f = os_open("lock.txt", OS_RDWR);
    child_start(program);
    CHECK_EQ(os_lock_try(f, 1), GE_LOCKED);
    CHECK_EQ(os_lock_try(f, 0), GE_LOCKED);
    child_kill();
    CHECK_EQ(os_lock_try(f, 1), GE_OK);
    CHECK_EQ(os_close_remove(f, "lock.txt"), GE_OK);
}

static void test_open_locked(void)
{
    OsStat like, st;
    OsFile f, g;
    u32 size = 99;

    if (os_names_83()) {
        CHECK_EQ(os_open_locked("ol.txt", NULL, &size), GE_UNSUPPORTED);
        return;
    }
    f = os_open_locked("ol.txt", NULL, &size);
    CHECK(f >= 0);
    CHECK_EQ(size, 0);
    CHECK_EQ(os_write(f, "text", 4), 4);
    CHECK_EQ(os_open_locked("ol.txt", NULL, &size), GE_LOCKED);
    os_close(f);
    CHECK_EQ(os_stat("ol.txt", &like), GE_OK);
    like.perm = 0600;
    f = os_open_locked("ol.txt", &like, &size);
    CHECK(f >= 0);
    CHECK_EQ(size, 4);
    CHECK_EQ(os_stat("ol.txt", &st), GE_OK);
    CHECK_EQ(st.perm, 0600);
    /* Whoever opened it before it was removed has a lock on nothing: a new
     * file is what counts. */
    CHECK_EQ(os_close_remove(f, "ol.txt"), GE_OK);
    g = os_open_locked("ol.txt", NULL, &size);
    CHECK(g >= 0);
    CHECK_EQ(size, 0);
    CHECK_EQ(os_close_remove(g, "ol.txt"), GE_OK);
    CHECK_EQ(os_open_locked("no/ol.txt", NULL, &size), GE_NOTFOUND);
}

/* A file beside another one is as private, whatever the umask says. */
static void test_create_like(void)
{
    OsStat like, st;
    OsFile f;

    if (os_names_83())
        return;
    CHECK_EQ(put_file("like.txt", ""), GE_OK);
    CHECK_EQ(os_run("chmod 660 like.txt", NULL, NULL), 0);
    CHECK_EQ(os_stat("like.txt", &like), GE_OK);
    CHECK_EQ(like.perm, 0660);
    f = os_create_like("new.txt", &like);
    CHECK(f >= 0);
    CHECK_EQ(os_write(f, "x", 1), 1);
    os_close(f);
    CHECK_EQ(os_stat("new.txt", &st), GE_OK);
    CHECK_EQ(st.perm, 0660);
    CHECK_EQ(st.group, like.group);
    CHECK_EQ(os_create_like("new.txt", &like), GE_EXISTS);
    os_remove("new.txt");
    /* A group we are not in: our own group must not gain by it. */
    like.group = 54321UL;
    like.perm = 0664;
    f = os_create_like("new.txt", &like);
    CHECK(f >= 0);
    os_close(f);
    CHECK_EQ(os_stat("new.txt", &st), GE_OK);
    CHECK(st.group == like.group ? st.perm == 0664 : st.perm == 0644);
    os_remove("new.txt");
    os_remove("like.txt");
}

#ifdef GUS_DOS
/* os_init() gave the near heap back but for the arguments and the environment. They stay
 * good when all memory is taken, and files still open. */
static void test_near_heap(int argc, char **argv)
{
    static void *taken[128];
    const u16 __far *mcb = (const u16 __far *)MK_FP(_psp - 1, 3);
    u16 end = (u16)(_psp + *mcb), heap, n = 0, size;

    heap = (u16)(FP_SEG(&gt_checks) + (_STACKTOP >> 4));
    CHECK(end >= heap && end - heap < 1024 / 16);
    for (size = 32000; size >= 16; size /= 2)
        while (n < GUS_COUNT(taken) && (taken[n] = os_seg_alloc(size)) != NULL)
            memset(taken[n++], 0xDD, size);
    CHECK(os_mem_budget() == 0);
    CHECK_EQ(argc, 1);
    CHECK_STR(argv[0] + strlen(argv[0]) - 4, ".EXE");
    CHECK(os_getenv("PATH") != NULL);
    CHECK_EQ(put_file("full.txt", "full"), GE_OK);
    CHECK_STR(get_file("full.txt"), "full");
    CHECK_EQ(os_remove("full.txt"), GE_OK);
    while (n > 0)
        os_seg_free(taken[--n]);
}
#endif

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    /* Everything below $HOME stays in the scratch directory. */
    static char env[GUS_PATH_MAX + 8] = "HOME=";

    CHECK_EQ(os_getcwd(env + 5, GUS_PATH_MAX), GE_OK);
    putenv(env);
#endif
    CHECK_EQ(os_init(argc, argv), GE_OK);
    if (argc > 1) {                     /* see test_lock_child */
        child();
        return GT_END();
    }
    program = argv[0];
#ifdef GUS_DOS
    test_near_heap(argc, argv);
#endif
    GT_RUN(test_files);
    GT_RUN(test_truncate);
    GT_RUN(test_copy_mode);
    GT_RUN(test_big_file);
    GT_RUN(test_dirs);
    GT_RUN(test_paths);
    GT_RUN(test_special_dirs);
    GT_RUN(test_time);
    GT_RUN(test_identity);
    GT_RUN(test_run);
    GT_RUN(test_lock);
    GT_RUN(test_lock_child);
    GT_RUN(test_open_locked);
    GT_RUN(test_create_like);
    GT_RUN(test_memory);
    GT_RUN(test_wrong_console);
    os_shutdown();
    return GT_END();
}
