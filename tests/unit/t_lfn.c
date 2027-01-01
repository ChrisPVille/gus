/* t_lfn.c -- long file names under DOS (os_lfn_dos.c). The functions are called with
 * the registers of the documented interface; here a small DOS stands behind it
 * that checks them and holds a few files. Under DOS itself: whether the system
 * has them, and that names work as it says. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "os_lfn.h"
#include "gtest.h"
#include <string.h>

#ifndef GUS_DOS
#include "os_lfn_dos.c"        /* which only the library for DOS has */

#define NONE 0                  /* no such function: as DOS 6 answers */
#define OLDER 1                 /* DOS 3: leaves the registers as they are */
#define GOOD 2
#define MIXED 3                 /* long names, but none on drive D */
static int kind;
static OsLfnRegs was;           /* the last call */
static char path[GUS_PATH_MAX], other[GUS_PATH_MAX];
static int closed, finds;

/* What a find has: attributes, size, names. */
static const struct {
    u16 attr;
    u32 size;
    const char *name, *alias;
} files[] = {
    { 0x10, 0, ".", "" },
    { 0x20, 70000UL, "Annual report 2027.gw", "ANNUAL~1.GW" },
    { 0x10, 0, "My Letters", "MYLETT~1" },
    { 0x21, 5, "SHORT.TXT", "" },
    { 0x20, 6, "A name that is much longer than the sixty-three letters that "
      "GUS has room for.gw", "ANAMET~1.GW" },
    { 0x20, 7, "What ? is this.gw", "WHATIS~1.GW" }
};

static void give(u8 *b, int i)
{
    memset(b, 0xEE, 318);
    b[0] = (u8)files[i].attr;
    b[1] = b[2] = b[3] = 0;
    b[20] = 0x62;               /* 12:35:04, in DOS form: 0x6462 */
    b[21] = 0x64;
    b[22] = 0x21;               /* 2027-01-01: 0x5E21 */
    b[23] = 0x5E;
    memset(b + 28, 0, 8);
    b[32] = (u8)files[i].size;
    b[33] = (u8)(files[i].size >> 8);
    b[34] = (u8)(files[i].size >> 16);
    strcpy((char *)b + 44, files[i].name);
    strcpy((char *)b + 304, files[i].alias);
}

static void fail(OsLfnRegs *r, u16 e)
{
    r->ax = e;
    r->cf = 1;
}

void os_lfn_int(OsLfnRegs *r)
{
    const char *p = (const char *)r->ds;
    char *out = (char *)r->es;

    was = *r;
    if (kind == OLDER)
        return;
    if (kind == NONE || (kind == MIXED && p != NULL && r->ax != 0x7147 &&
                         p[0] == 'D')) {
        fail(r, 0x7100);
        return;
    }
    r->cf = 0;
    if (r->ax != 0x7147 && p != NULL)
        gus_strlcpy(path, p, sizeof path);
    switch (r->ax) {
    case 0x71A0:
        CHECK_EQ(strlen(p), 3);
        r->ax = 0;
        r->bx = 0x4006;
        r->cx = 255;
        r->dx = 260;
        break;
    case 0x716C:
        CHECK(r->in_si);
        if (strstr(p, "none") != NULL && r->dx == 1)
            fail(r, 2);
        else
            r->ax = 9;
        break;
    case 0x7156:
        gus_strlcpy(other, out, sizeof other);
        break;
    case 0x7143:
        if (r->bx == 0)
            r->cx = 0x21;
        break;
    case 0x714E:
        CHECK_EQ(r->si, 1);
        finds = 0;
        give((u8 *)r->es, 0);
        r->ax = 0x1234;
        break;
    case 0x714F:
        CHECK_EQ(r->bx, 0x1234);
        CHECK_EQ(r->si, 1);
        if (++finds == (int)GUS_COUNT(files))
            fail(r, 18);
        else
            give((u8 *)r->es, finds);
        break;
    case 0x71A1:
        CHECK_EQ(r->bx, 0x1234);
        closed++;
        break;
    case 0x7147:
        CHECK(r->in_si);
        strcpy((char *)r->ds, r->dx == 3 ? "Documents\\My Letters" : "");
        break;
    case 0x7160:
        CHECK(r->in_si);
        CHECK_EQ(r->cx, 0x8002);
        if (strcmp(p, "C:\\MYLETT~1") == 0)
            strcpy(out, "C:\\My Letters");
        else if (strcmp(p, "C:\\MYLETT~1\\ANNUAL~1.GW") == 0)
            strcpy(out, "C:\\My Letters\\Annual report 2027.gw");
        else if (strcmp(p, "C:\\WHATIS~1.GW") == 0)
            strcpy(out, "C:\\What ? is this.gw");
        else
            fail(r, 2);
        break;
    case 0x7139:
    case 0x713A:
    case 0x713B:
    case 0x7141:
        CHECK_EQ(r->si, 0);     /* no wildcards */
        break;
    default:
        CHECK(0);
    }
}

static u8 room[OS_LFN_DATA];

static void test_detect(void)
{
    for (kind = NONE; kind <= OLDER; kind++) {
        os_lfn_init(room, 3);
        CHECK_EQ(os_lfn_on, 0);
    }
    kind = MIXED;
    os_lfn_init(room, 3);
    CHECK_EQ(os_lfn_on, 1);
    CHECK_STR(path, "C:\\");
    CHECK(os_lfn_volume(3));
    CHECK(!os_lfn_volume(4));
}

static void test_calls(void)
{
    int fd = -1;
    u16 a = 0;

    kind = GOOD;
    os_lfn_init(room, 3);
    CHECK_EQ(os_lfn_path(0x4100, "C:/My Letters/a b.gw"), 0);
    CHECK_EQ(was.ax, 0x7141);
    CHECK_STR(path, "C:\\My Letters\\a b.gw");
    CHECK_EQ(os_lfn_path(0x3900, "x"), 0);
    CHECK_EQ(was.ax, 0x7139);
    CHECK_EQ(os_lfn_path(0x3A00, "x"), 0);
    CHECK_EQ(os_lfn_path(0x3B00, "x"), 0);
    CHECK_EQ(os_lfn_open("C:/a b.gw", 2, 1, &fd), 0);
    CHECK_EQ(fd, 9);
    CHECK(was.bx == 2 && was.dx == 1 && was.cx == 0);
    CHECK_EQ(os_lfn_open("C:/none", 0, 1, &fd), 2);
    CHECK_EQ(os_lfn_open("C:/none", 2, 0x10, &fd), 0);
    CHECK_EQ(was.dx, 0x10);
    CHECK_EQ(os_lfn_rename("C:/a", "C:/b c"), 0);
    CHECK_STR(path, "C:\\a");
    CHECK_STR(other, "C:\\b c");
    CHECK_EQ(os_lfn_attr("C:/a", 0, &a), 0);
    CHECK_EQ(a, 0x21);
    CHECK_EQ(os_lfn_attr("C:/a", 1, &a), 0);
    CHECK(was.bx == 1 && was.cx == 0x21);
    /* A drive without them: the old function is to be used. */
    kind = MIXED;
    CHECK_EQ(os_lfn_path(0x4100, "D:/a"), OS_LFN_NONE);
    CHECK_EQ(os_lfn_open("D:/a", 2, 1, &fd), OS_LFN_NONE);
    CHECK_EQ(os_lfn_rename("D:/a", "D:/b"), OS_LFN_NONE);
}

static void test_find(void)
{
    OsLfnFound f;
    u16 h = 0;

    kind = GOOD;
    os_lfn_init(room, 3);
    CHECK_EQ(os_lfn_first("C:/*", 0x16, &h, &f), 0);
    CHECK_STR(path, "C:\\*");
    CHECK_EQ(was.cx, 0x16);
    CHECK_STR(f.name, ".");
    CHECK_EQ(os_lfn_next(h, &f), 0);
    CHECK_STR(f.name, "Annual report 2027.gw");
    CHECK(f.size == 70000UL && f.attr == 0x20);
    CHECK(f.date == 0x5E21 && f.time == 0x6462);
    CHECK_EQ(os_lfn_next(h, &f), 0);
    CHECK_STR(f.name, "My Letters");
    CHECK_EQ(f.attr, 0x10);
    CHECK_EQ(os_lfn_next(h, &f), 0);
    CHECK_STR(f.name, "SHORT.TXT");
    /* Names that GUS cannot take have a short one. */
    CHECK_EQ(os_lfn_next(h, &f), 0);
    CHECK_STR(f.name, "ANAMET~1.GW");
    CHECK_EQ(os_lfn_next(h, &f), 0);
    CHECK_STR(f.name, "WHATIS~1.GW");
    CHECK_EQ(os_lfn_next(h, &f), 18);
    closed = 0;
    os_lfn_close(h);
    CHECK_EQ(closed, 1);
}

static void whole_is(const char *from, const char *to)
{
    char buf[GUS_PATH_MAX];

    gus_strlcpy(buf, from, sizeof buf);
    os_lfn_whole(buf, sizeof buf);
    CHECK_STR(buf, to);
}

static void test_paths(void)
{
    char buf[GUS_PATH_MAX];

    kind = GOOD;
    os_lfn_init(room, 3);
    CHECK_EQ(os_lfn_cwd(buf, sizeof buf, 3), GE_OK);
    CHECK_STR(buf, "C:/Documents/My Letters");
    CHECK_EQ(os_lfn_cwd(buf, sizeof buf, 1), GE_OK);
    CHECK_STR(buf, "A:/");
    CHECK_EQ(os_lfn_cwd(buf, 20, 3), GE_TOOBIG);
    /* One document, one name: that of its journal and its lock. */
    whole_is("C:/MYLETT~1/ANNUAL~1.GW", "C:/My Letters/Annual report 2027.gw");
    /* Not there yet: then the directory is. */
    whole_is("C:/MYLETT~1/new one.gw", "C:/My Letters/new one.gw");
    whole_is("C:/NOWHERE~/a.gw", "C:/NOWHERE~/a.gw");
    whole_is("C:/A~1", "C:/A~1");
    /* As the directory names it. */
    whole_is("C:/WHATIS~1.GW", "C:/WHATIS~1.GW");
    was.ax = 0;
    whole_is("C:/plain.gw", "C:/plain.gw");
    CHECK_EQ(was.ax, 0);                /* without a call */
}

#else

static void test_names(void)
{
    char path[] = "a/b\\c/";
    const int has = os_names_long(".");
    OsFile f;

    CHECK_STR(os_path_show(path), "a\\b\\c\\");
    printf("long file names: %s\n", has ? "yes" : "no");
    if (has) {
        f = os_open("A long name.text", OS_RDWR | OS_CREATE);
        CHECK(f >= 0);
        os_close(f);
        CHECK_EQ(os_remove("A long name.text"), GE_OK);
    }
}

#endif

int main(int argc, char **argv)
{
    (void)os_init(argc, argv);
#ifndef GUS_DOS
    GT_RUN(test_detect);
    GT_RUN(test_calls);
    GT_RUN(test_find);
    GT_RUN(test_paths);
#else
    GT_RUN(test_names);
#endif
    return GT_END();
}
