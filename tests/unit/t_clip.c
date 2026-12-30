/* t_clip.c -- the clipboard (DK-8): forms, converters, history, large clips,
 * two sessions, what a crash leaves, no memory. */
#include "clip_int.h"
#include "gtest.h"

static char buf[4000];

/* A form of clip i as a string. */
static const char *get(int i, int form)
{
    i16 n = app_clip_read(i, form, 0, buf, sizeof buf - 1);

    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

static void text(const char *s)
{
    CHECK_EQ(app_clip_put_text("test", s, (u16)strlen(s)), GE_OK);
}

static void idle(void)
{
    int n = 0;

    while (app_clip_idle(NULL) && n < 2000)
        n++;
    CHECK(n < 2000);
}

static int files(void)
{
    char dir[GUS_PATH_MAX];
    OsDir d;
    OsDirEnt e;
    int n = 0;

    os_dir_config(dir, sizeof dir);
    gus_strlcat(dir, "/clip", sizeof dir);
    if (os_opendir(&d, dir) != GE_OK)
        return 0;
    while (os_readdir(&d, &e) == GE_OK)
        n++;
    os_closedir(&d);
    return n;
}

static void t_text(void)
{
    AppClipInfo info;
    u32 a, b;

    CHECK_EQ(app_clip_serial(), 0);
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_NOTFOUND);
    CHECK(!app_clip_can(CLIP_TEXT));
    text("one\ntwo\n");
    a = app_clip_serial();
    CHECK(a != 0);
    CHECK(app_clip_can(CLIP_TEXT) && !app_clip_can(CLIP_RICH));
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_EQ(app_clip_want(CLIP_RICH), GE_NOTFOUND);
    CHECK_STR(get(0, CLIP_TEXT), "one\ntwo\n");
    CHECK_EQ(app_clip_len(0, CLIP_TEXT), 8);
    text("\n\n  second   clip\tof two\nlines");
    b = app_clip_serial();
    CHECK(b != a);
    CHECK_EQ(app_clip_count(), 2);
    CHECK_EQ(app_clip_info(0, &info), GE_OK);
    CHECK_STR(info.first, "second clip of two");
    CHECK_STR(info.from, "test");
    CHECK_EQ(app_clip_info(1, &info), GE_OK);
    CHECK_EQ(info.serial, a);
    CHECK_EQ(app_clip_info(2, &info), GE_RANGE);
    CHECK_EQ(app_clip_use(1), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT), "one\ntwo\n");
    CHECK(app_clip_serial() != a && app_clip_serial() != b);
    CHECK_EQ(app_clip_drop(0), GE_OK);
    CHECK_EQ(app_clip_count(), 1);
    CHECK_EQ(app_clip_drop(-1), GE_OK);
    CHECK_EQ(app_clip_count(), 0);
    app_clip_forget();
}

/* ================= offered clips ================= */

static int asked, lost;

/* Three pieces of a letter that tells the form. */
static int give(void *ctx, int form, u16 piece)
{
    char c[4];

    asked++;
    if (*(int *)ctx && form == CLIP_RICH)
        return GE_IO;
    c[0] = c[1] = c[2] = (char)('a' + clip_index(form));
    (void)app_clip_add(c, 3);
    return piece < 2 ? GE_BUSY : GE_OK;
}

static void t_offer(void)
{
    u32 a;

    lost = 0;
    asked = 0;
    a = app_clip_offer("mine", CLIP_TEXT | CLIP_RICH, give, &lost);
    CHECK_EQ(app_clip_serial(), a);
    CHECK(app_clip_can(CLIP_RICH));
    CHECK_EQ(asked, 0);
    CHECK_EQ(app_clip_want(CLIP_RICH), GE_OK);
    CHECK_EQ(asked, 3);
    CHECK_STR(get(0, CLIP_RICH), "bbbbbbbbb");
    CHECK_EQ(app_clip_len(0, CLIP_TEXT), 0);
    app_clip_settle(&asked);            /* somebody else's */
    CHECK_EQ(asked, 3);
    app_clip_settle(&lost);
    CHECK_STR(get(0, CLIP_TEXT), "aaaaaaaaa");
    CHECK_EQ(app_clip_serial(), a);
    /* The next clip has it written first; what fails is left out. */
    lost = 1;
    app_clip_offer("mine", CLIP_TEXT | CLIP_RICH, give, &lost);
    text("next");
    CHECK_STR(get(1, CLIP_TEXT), "aaaaaaaaa");
    CHECK_EQ(app_clip_len(1, CLIP_RICH), 0);
    CHECK_STR(get(2, CLIP_RICH), "bbbbbbbbb");
    app_clip_forget();
}

/* ================= converters ================= */

static int shout(void)
{
    char c[40];
    i16 n = app_clip_read(0, CLIP_TEXT, 0, c, sizeof c), i;

    for (i = 0; i < n; i++)
        c[i] = (char)gus_toupper((u8)c[i]);
    return app_clip_add(c, (u16)n);
}

static void cell(const char *at, const char *value, const char *rest)
{
    app_clip_add(at, (u16)strlen(at));
    app_cells_field(value, (u16)strlen(value), '\t');
    app_clip_add(rest, (u16)strlen(rest));
}

static void t_convert(void)
{
    AppCell c;
    const char *origin;
    u32 pos = 0;
    u16 rows, cols;

    CHECK_EQ(app_clip_begin("calc", CLIP_CELLS), GE_OK);
    app_clip_add("cells\t1\t4\t3\tB7\n", 15);
    cell("0\t0\tt\t", "Bolt {1\\2}", "\t\n");
    cell("0\t1\tn\t", "1.5", "\t0.00\\tbold\n");
    cell("1\t2\tn\t", "3", "=C7*2\t\n");
    cell("3\t1\tt\t", "a\tb", "\t\n");
    CHECK_EQ(app_clip_end(), GE_OK);
    CHECK(app_clip_can(CLIP_TEXT) && app_clip_can(CLIP_RICH));
    CHECK(!app_clip_can(CLIP_RECORDS));
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT),
              "Bolt {1\\2}\t1.5\t\n\t\t3\n\t\t\n\ta b\t\n");
    CHECK_EQ(app_clip_want(CLIP_RICH), GE_OK);
    CHECK_STR(get(0, CLIP_RICH),
              "%gus write 1\n@tr Bolt \\{1\\\\2\\}\t1.5\t\n@tr \t\t3\n"
              "@tr \t\t\n@tr \ta b\t\n@p\n");
    CHECK(app_clip_line(CLIP_CELLS, &pos, buf, sizeof buf) > 0);
    CHECK_EQ(app_cells_head(buf, &rows, &cols, &origin), GE_OK);
    CHECK_EQ(rows, 4);
    CHECK_EQ(cols, 3);
    CHECK_STR(origin, "B7");
    CHECK(app_clip_line(CLIP_CELLS, &pos, buf, sizeof buf) > 0);
    CHECK_EQ(app_cells_line(buf, &c), GE_OK);
    CHECK_STR(c.value, "Bolt {1\\2}");
    CHECK(app_clip_line(CLIP_CELLS, &pos, buf, sizeof buf) > 0);
    CHECK_EQ(app_cells_line(buf, &c), GE_OK);
    CHECK_EQ(c.kind, 'n');
    CHECK_STR(c.format, "0.00\tbold");
    CHECK_EQ(app_clip_line(CLIP_CELLS, &pos, buf, 6), GE_TOOBIG);
    CHECK(app_clip_line(CLIP_CELLS, &pos, buf, sizeof buf) > 0);
    CHECK_EQ(app_cells_line(buf, &c), GE_OK);
    CHECK_STR(c.value, "a\tb");
    CHECK_EQ(app_clip_line(CLIP_CELLS, &pos, buf, sizeof buf), GE_EOF);
    CHECK_EQ(app_cells_line(strcpy(buf, "1\tx\tn\t"), &c), GE_FORMAT);
    CHECK_EQ(app_cells_line(strcpy(buf, "1\t1\tq\t"), &c), GE_FORMAT);
    CHECK_EQ(app_cells_head(strcpy(buf, "cells\t2\t1\t1\tA1"), &rows, &cols,
                            &origin), GE_VERSION);

    /* One cell is a word. */
    app_clip_begin("calc", CLIP_CELLS);
    app_clip_add("cells\t1\t1\t1\tA1\n", 15);
    cell("0\t0\tn\t", "7", "\t\n");
    app_clip_end();
    CHECK_EQ(app_clip_want(CLIP_RICH), GE_NOTFOUND);
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT), "7\n");

    /* Records, and a converter of a module. */
    app_clip_begin("cards", CLIP_RECORDS);
    app_clip_add("BEGIN:VCARD\r\nEND:VCARD\r\n", 24);
    app_clip_end();
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT), "BEGIN:VCARD\nEND:VCARD\n");
    text("quiet");
    CHECK_EQ(app_clip_conv_add(CLIP_TEXT, CLIP_RECORDS, shout), GE_OK);
    CHECK_EQ(app_clip_conv_add(CLIP_TEXT, CLIP_RECORDS, shout), GE_OK);
    CHECK_EQ(app_clip_want(CLIP_RECORDS), GE_OK);
    CHECK_STR(get(0, CLIP_RECORDS), "QUIET");
    CHECK_STR(get(0, CLIP_TEXT), "quiet");
    app_clip_forget();
}

/* ================= files ================= */

/* n bytes that depend on the place and on a letter. */
static int put_large(u32 n, int letter)
{
    char line[50];
    u32 at;
    u16 k;

    CHECK_EQ(app_clip_begin("test", CLIP_TEXT), GE_OK);
    for (at = 0; at < n; at += k) {
        gus_fmt(line, sizeof line, "%c%08lu 0123456789012345678901234567890",
                letter, at);
        k = (u16)GUS_MIN(n - at, 40);
        line[39] = '\n';
        if (app_clip_add(line, k) != GE_OK)
            break;
    }
    return app_clip_end();
}

static int same_large(int i, u32 n, int letter)
{
    char line[50], got[50];
    u32 at;

    if (app_clip_len(i, CLIP_TEXT) != n)
        return 0;
    for (at = 0; at + 40 <= n; at += 40 * 97UL) {
        gus_fmt(line, sizeof line, "%c%08lu", letter, at);
        if (app_clip_read(i, CLIP_TEXT, at, got, 9) != 9 ||
            memcmp(got, line, 9) != 0)
            return 0;
    }
    return 1;
}

#ifdef GUS_HOST
#define LARGE 200000UL
#else
#define LARGE 80000UL
#endif

static void t_large(void)
{
    IoRd *r;
    u32 n, sum;
    int c, rc, i;

    /* Without files the memory is the limit; the clip before stays. */
    text("before");
    CHECK_EQ(put_large(LARGE, 'x'), GE_TOOBIG);
    CHECK_STR(get(0, CLIP_TEXT), "before");
    app_clip_forget();

    app_clip_open();
    text("before");
    CHECK_EQ(put_large(LARGE, 'x'), GE_OK);
    CHECK(same_large(0, LARGE, 'x'));
    CHECK(mem_used() < 40000);
    r = app_clip_rd(CLIP_TEXT, &rc);
    CHECK_EQ(rc, GE_OK);
    for (n = sum = 0; r != NULL && (c = io_getc(r)) >= 0; n++)
        sum += (u32)c == '\n';
    CHECK_EQ(n, LARGE);
    CHECK_EQ(sum, LARGE / 40);
    app_clip_rd_end(r);
    /* A form added to one that is in its file. */
    app_clip_conv_add(CLIP_TEXT, CLIP_RECORDS, shout);
    CHECK_EQ(app_clip_want(CLIP_RECORDS), GE_OK);
    CHECK_STR(get(0, CLIP_RECORDS),
              "X00000000 01234567890123456789012345678\n");
    CHECK(same_large(0, LARGE, 'x'));
    /* Older ones leave the memory. */
    for (i = 0; i < 6; i++)
        CHECK_EQ(put_large(30000, 'a' + i), GE_OK);
    CHECK(mem_used() < CLIP_PIECES * 3UL * CLIP_PIECE + 6000);
    CHECK_EQ(app_clip_count(), 8);
    for (i = 0; i < 6; i++)
        CHECK(same_large(5 - i, 30000, 'a' + i));
    CHECK(same_large(6, LARGE, 'x'));
    CHECK_STR(get(7, CLIP_TEXT), "before");
    CHECK_EQ(app_clip_use(6), GE_OK);
    CHECK(same_large(0, LARGE, 'x'));
    text("y");
    text("z");
    CHECK_EQ(app_clip_count(), CLIP_KEEP);
    app_clip_close();
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(files(), CLIP_KEEP);

    /* The next session has them all. */
    app_clip_open();
    CHECK_EQ(app_clip_count(), CLIP_KEEP);
    CHECK_STR(get(0, CLIP_TEXT), "z");
    CHECK_STR(get(1, CLIP_TEXT), "y");
    CHECK(same_large(2, LARGE, 'x'));
    CHECK(same_large(8, 30000, 'a'));
    CHECK_EQ(app_clip_drop(-1), GE_OK);
    CHECK_EQ(files(), 0);
    app_clip_forget();
}

/* Two sessions by turns: each has a state of its own. */
static ClipState *other;

static void turn(void)
{
    ClipState *s = clip_st;

    if (s != NULL)
        s->settled = 0;         /* the test is faster than the clock */
    clip_st = other;
    other = s;
    if (clip_st != NULL)
        clip_st->settled = 0;
}

static void t_sessions(void)
{
    u32 a;
    int i;

    if (os_names_83())
        return;
    other = NULL;
    app_clip_open();
    turn();
    app_clip_open();
    CHECK_EQ(app_clip_count(), 0);
    text("from B");
    a = app_clip_serial();
    CHECK_EQ(files(), 0);
    idle();
    CHECK_EQ(files(), 1);
    CHECK_EQ(app_clip_serial(), a);     /* its own file changes nothing */
    turn();
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT), "from B");
    /* One that is offered here is written before a newer one comes in. */
    lost = 0;
    app_clip_offer("mine", CLIP_TEXT, give, &lost);
    clip_st->c[0].time -= 5;
    clip_st->c[1].time -= 5;
    turn();
    text("newer");
    idle();
    turn();
    CHECK_EQ(app_clip_want(CLIP_TEXT), GE_OK);
    CHECK_STR(get(0, CLIP_TEXT), "newer");
    CHECK_STR(get(1, CLIP_TEXT), "aaaaaaaaa");
    idle();
    turn();
    CHECK_EQ(app_clip_count(), 3);
    /* What one session forgets the other does not show. */
    CHECK_EQ(app_clip_drop(1), GE_OK);
    turn();
    CHECK_EQ(app_clip_count(), 2);
    /* Never more than nine files. */
    for (i = 0; i < 14; i++) {
        gus_fmt(buf, sizeof buf, "clip %d", i);
        text(buf);
        idle();
        turn();
        (void)app_clip_count();
    }
    CHECK_STR(get(0, CLIP_TEXT), "clip 13");
    CHECK(files() <= CLIP_KEEP + 1);
    CHECK_EQ(app_clip_drop(-1), GE_OK);
    app_clip_forget();
    turn();
    app_clip_forget();
}

/* Files that are damaged or not complete are left out. */
static void t_damage(void)
{
    char path[GUS_PATH_MAX];
    u8 b;
    OsFile f;
    u16 n;

    app_clip_open();
    text("good");
    text("bad bad bad");
    app_clip_close();
    CHECK_EQ(files(), 2);
    for (n = 0; n < 4; n++) {
        os_dir_config(path, sizeof path);
        gus_strlcat(path, "/clip/00000002.gcb", sizeof path);
        f = os_open(path, OS_RDWR);
        CHECK(f >= 0);
        if (f < 0) {            /* the numbers go the other way round */
            break;
        }
        if (n < 3) {
            os_seek(f, n == 0 ? 0 : n == 1 ? 60 : 13, OS_SEEK_SET);
            os_read(f, &b, 1);
            b ^= 0x55;
            os_seek(f, n == 0 ? 0 : n == 1 ? 60 : 13, OS_SEEK_SET);
            os_write(f, &b, 1);
        } else {
            os_truncate(f, 121);
        }
        os_close(f);
        app_clip_open();
        CHECK_EQ(app_clip_count(), 1);
        app_clip_forget();
        f = os_open(path, OS_RDWR);
        if (n < 3) {            /* and back */
            b ^= 0x55;
            os_seek(f, n == 0 ? 0 : n == 1 ? 60 : 13, OS_SEEK_SET);
            os_write(f, &b, 1);
        }
        os_close(f);
    }
    app_clip_open();
    app_clip_drop(-1);
    app_clip_forget();
}

/* Memory that is full: a clip goes to its file, or is refused. */
static void t_memory(void)
{
    MemH h[300];
    int n = 0, i;

    text("kept");
    while (n < 300 && (h[n] = mem_alloc(1024)) != 0)
        n++;
    CHECK_EQ(put_large(30000, 'q'), GE_TOOBIG);
    CHECK_STR(get(0, CLIP_TEXT), "kept");
    app_clip_open();
    CHECK_EQ(put_large(30000, 'q'), GE_OK);
    CHECK(same_large(0, 30000, 'q'));
    for (i = 0; i < n; i++)
        mem_free(h[i]);
    app_clip_drop(-1);
    app_clip_forget();
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(260000UL, 60000UL, 0), GE_OK);
    GT_RUN(t_text);
    CHECK_EQ(mem_used(), 0);
    GT_RUN(t_offer);
    GT_RUN(t_convert);
    CHECK_EQ(mem_used(), 0);
    GT_RUN(t_large);
    GT_RUN(t_sessions);
    CHECK_EQ(mem_used(), 0);
    GT_RUN(t_damage);
    GT_RUN(t_memory);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
