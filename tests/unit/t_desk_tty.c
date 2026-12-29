/* t_desk_tty.c -- Desk on a VT100: stored screens and bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_desk.h"

/* Gives the files the date that the stored screens show. */
static void set_dates(void)
{
#ifdef GUS_HOST
    CHECK_EQ(system("find work other | xargs touch -d '2026-03-04 09:30'"),
             0);
#endif
}

/* The terminal without the row of directories, which differ from one
 * machine to the next. */
static const ScrCell *masked(int x, int y)
{
    static ScrCell c;

    c = *vterm_cell(&tt_vt, x, y);
    if (y == 2)
        c.ch = ' ';
    return &c;
}

static void gold_files(const char *name)
{
    CHECK(vterm_matches_screen(&tt_vt));
    golden_check(name, masked, 80, 24, tt_vt.cx, tt_vt.cy, tt_vt.cursor_on);
}

/* Until the dates and sizes are there. */
static void settle(void)
{
    while (dk_files_busy())
        tui_step(0);
    tui_update();
}

static void begin(void)
{
    td_tty();
    td_cmd(CMD_DESK_FILES, NULL);
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("other"));
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("work"));
    settle();
}

static void test_files(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step tab[] = { { 0, "\t", 0 } };
    static const Step tag[] = { { 0, " ", 0 } };

    begin();
    gold_files("desk_files_vt100");
    dt_start();
    RUN(down);
    dt_bytes("highlight one row down", 60);
    RUN(down);
    RUN(tag);
    dt_mark = tt_vt.bytes;
    RUN(tab);
    dt_bytes("other pane", 120);
    RUN(tab);
    dt_bytes("and back", 120);
    CHECK(vterm_matches_screen(&tt_vt));
    td_end();
}

static void test_view(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };
    static char text[2500];
    u8 all[256];
    char line[60];
    OsFile f;
    int i;

    text[0] = 0;
    for (i = 1; i <= 40; i++) {
        gus_fmt(line, sizeof line, "%3d  The quick brown fox jumps over the "
                "lazy dog.\n", i);
        gus_strlcat(text, line, sizeof text);
    }
    td_write("work/fox.txt", text);
    for (i = 0; i < 256; i++)
        all[i] = (u8)i;
    f = os_open("work/bytes.bin", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, all, sizeof all);
    os_close(f);
    set_dates();
    td_tty();
    desk_view("work/fox.txt");
    dt_gold("desk_view_vt100");
    dt_start();
    RUN(down);
    dt_bytes("one line down", 160);
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    desk_view("work/bytes.bin");
    dt_gold("desk_hex_vt100");
    td_end();
}

static void test_tree(void)
{
    begin();
    td_cmd(CMD_FILES_TREE, NULL);
    td_cmd(CMD_EDIT_RIGHT, NULL);
    /* Its rows depend on where the test runs; this one does not. */
    CHECK(sees("- work"));
    CHECK(sees("+ letters"));
    CHECK(vterm_matches_screen(&tt_vt));
    td_end();
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    td_tree();
    set_dates();
    GT_RUN(test_files);
    GT_RUN(test_view);
    GT_RUN(test_tree);
    (void)td_mem;
    tk_end();
    return GT_END();
}
