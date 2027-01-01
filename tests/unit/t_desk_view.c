/* t_desk_view.c -- the viewer for all files (DK-4). */
#include "gus.h"
#include "gtest.h"
#include "t_desk.h"

/* A file of n lines "Line 00042 of the text". */
static void write_lines(const char *path, int n)
{
    char line[40];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    int i;

    for (i = 0; i < n; i++) {
        gus_fmt(line, sizeof line, "Line %05d of the text\n", i);
        os_write(f, line, 23);
    }
    os_close(f);
}

static void test_text(void)
{
    int i;

    write_lines("lines.txt", 500);
    td_mem();
    CHECK_EQ(desk_view("lines.txt"), GE_OK);
    tui_update();
    CHECK(dt_sees("View lines.txt") || dt_sees("View LINES.TXT"));
    CHECK(dt_sees("Text, 11500 bytes"));
    CHECK(tk_shows(3, "Line 00000"));
    CHECK(tk_consistent());
    tk_type(SK_DOWN);
    CHECK(tk_shows(3, "Line 00001"));
    CHECK(tk_consistent());
    tk_type(SK_UP);
    tk_type(SK_UP);
    CHECK(tk_shows(3, "Line 00000"));
    for (i = 0; i < 3; i++)
        tk_type(SK_PGDN);
    CHECK(tk_shows(3, "Line 00060"));
    for (i = 0; i < 2; i++)
        tk_type(SK_PGUP);
    CHECK(tk_shows(3, "Line 00020"));
    CHECK(tk_consistent());
    tk_type(SK_END);
    CHECK(dt_sees("Line 00499"));
    CHECK(!dt_sees("Line 00478"));
    i = dt_find("Line 00499");
    tk_type(SK_DOWN);
    CHECK_EQ(dt_find("Line 00499"), i);
    tk_type(SK_UP);
    CHECK(!dt_sees("Line 00499"));
    CHECK(tk_consistent());
    tk_type(SK_HOME);
    CHECK(tk_shows(3, "Line 00000"));
    tk_type('q');
    CHECK(!dt_sees("Line 00000"));
    td_end();
}

/* Long lines: broken at words, or cut and moved sideways. */
static void test_wrap(void)
{
    static char text[1200];
    int i;

    text[0] = 0;
    for (i = 0; i < 40; i++)
        gus_strlcat(text, i == 0 ? "first\tword " : "another word ",
                    sizeof text);
    gus_strlcat(text, "last\r\nsecond line\n", sizeof text);
    td_write("long.txt", text);
    td_mem();
    desk_view("long.txt");
    tui_update();
    CHECK(tk_shows(3, "first   word another word"));
    CHECK(tk_shows(4, "another word"));
    CHECK(dt_sees("last"));
    CHECK(dt_sees("second line"));
    CHECK(tk_consistent());
    tk_type('w');
    CHECK(tk_shows(4, "second line"));
    tk_type(SK_RIGHT);
    CHECK(tk_shows(3, "word another"));
    CHECK(!dt_sees("first"));
    CHECK(tk_consistent());
    tk_type(SK_LEFT);
    CHECK(tk_shows(3, "first"));
    tk_type('w');
    CHECK(!tk_shows(4, "second line"));
    CHECK(tk_consistent());
    tk_resize(40, 12);
    tk_drain();
    CHECK(tk_consistent());
    td_end();
}

/* UTF-8 is one column a character, also where a piece of the file ends. */
static void test_chars(void)
{
    static char text[1200];
    int i;

    gus_strlcpy(text, "x", sizeof text);
    for (i = 0; i < 300; i++)
        gus_strlcat(text, "\xC3\xA9", sizeof text);
    gus_strlcat(text, "#\nna\xC3\xAFve \xC5\x99\n", sizeof text);
    td_write("utf.txt", text);
    td_mem();
    desk_view("utf.txt");
    tui_update();
    CHECK(tk_shows(3, "x\xE9\xE9\xE9"));
    CHECK(tk_shows(6, "\xE9\xE9#") || tk_shows(7, "\xE9\xE9#"));
    CHECK(dt_sees("na\xEFve ?"));
    CHECK(tk_consistent());
    tk_type('w');
    CHECK(tk_shows(3, "x\xE9\xE9\xE9"));
    CHECK(tk_shows(4, "na\xEFve ?"));
    for (i = 0; i < 300 && !dt_sees("\xE9#"); i++)
        tk_type(SK_RIGHT);
    CHECK(i < 300);
    CHECK(tk_consistent());
    td_end();
}

static void test_binary(void)
{
    static u8 b[600];
    OsFile f;
    int i;

    for (i = 0; i < 600; i++)
        b[i] = (u8)i;
    f = os_open("data.bin", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, b, sizeof b);
    os_close(f);
    td_mem();
    desk_view("data.bin");
    tui_update();
    CHECK(dt_sees("Binary file, 600 bytes"));
    CHECK(tk_shows(3, "00000000  00 01 02 03 04 05 06 07  08 09"));
    CHECK(tk_shows(7, "00000040  40 41 42"));
    CHECK(tk_shows(7, "@ABCDEFG"));
    CHECK(tk_consistent());
    tk_type(SK_END);
    CHECK(dt_sees("00000250  50 51 52 53 54 55 56 57 "));
    tk_type('h');                       /* as text after all */
    CHECK(!dt_sees("00000250"));
    CHECK(tk_consistent());
    tk_type('h');
    tk_type(SK_HOME);
    CHECK(tk_shows(3, "00000000  00"));
    td_end();
}

static void see_error(void)
{
    CHECK(dt_sees("Cannot"));
}

static void test_odd(void)
{
    static const Step error[] = { { 0, 0, see_error }, { SK_ENTER, 0, 0 } };

    td_write("empty.txt", "");
    td_write("a.toy", "toy");
    td_mem();
    CHECK_EQ(desk_view("empty.txt"), GE_OK);
    tui_update();
    tk_type(SK_DOWN);
    tk_type(SK_END);
    tk_type('h');
    tk_type(SK_END);
    CHECK(tk_consistent());
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    /* The module of the file says what it is. */
    CHECK_EQ(desk_view("a.toy"), GE_OK);
    tui_update();
    CHECK(dt_sees("Toy document a"));
    os_remove("a.toy");                 /* meanwhile */
    CHECK(tk_consistent());
    ASKING(error, desk_view("nothere.txt"));
    td_end();
}

/* The whole of a megabyte is not read. */
static void test_big(void)
{
    static char block[2048];
    OsFile f;
    u32 t;
    int i;

#ifdef GUS_HOST
    const int blocks = 1024;
#else
    const int blocks = 50;
#endif
    memset(block, 'x', sizeof block);   /* and no line end anywhere */
    f = os_open("big.txt", OS_WR | OS_CREATE | OS_TRUNC);
    for (i = 0; i < blocks; i++)
        os_write(f, block, sizeof block);
    os_close(f);
    td_mem();
    t = os_ticks();
    CHECK_EQ(desk_view("big.txt"), GE_OK);
    tui_update();
    tk_type(SK_END);
    tk_type(SK_UP);
    CHECK(tk_consistent());
    tk_type('w');
    tk_type(SK_END);
    tk_type(SK_UP);
    CHECK(tk_consistent());
    printf("  %d KB: %lu ms\n", blocks * 2, (unsigned long)(os_ticks() - t));
    td_end();
    os_remove("big.txt");
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    GT_RUN(test_text);
    GT_RUN(test_wrap);
    GT_RUN(test_chars);
    GT_RUN(test_binary);
    GT_RUN(test_odd);
    GT_RUN(test_big);
    (void)td_tty;
    tk_end();
    return GT_END();
}
