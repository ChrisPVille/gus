/* t_find_desk.c -- Find in Files in Desk: the dialog, the window with the
 * hits, opening them in Write. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "desk_int.h"
#include "wr_int.h"
#include "t_noted.h"
#include "t_hog.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &view_module, &last_module
};

static void put_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

/* Until the search is at its end and the screen shows it. */
static void settle(void)
{
    TuiWin *w;

    tk_drain();
    while (dk_search_busy())
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (strcmp(tui_win_class(w)->name, "search") == 0)
                tui_win_class(w)->idle(w);
    tk_drain();
    tui_update();
}

static void begin(int tty)
{
    CHECK(tty ? tk_open_tty("vt100", 80, 24, 19200) : tk_open_mem(80, 25));
    app_apply_look();
    app_setting_set("user.name", "Ada");
    CHECK_EQ(app_new("desk"), GE_OK);
    tui_update();
}

/* 2026-03-05 12:00, a Thursday. */
static u32 some_day(void)
{
    return 1772712000UL;
}

static void end(void)
{
    tk_close();
    app_reset();
}

static void cmd(u16 c)
{
    tui_cmd(c, NULL);
    settle();
}

/* The text selected in the active window, which is Write's. */
static const char *selected(void)
{
    static char buf[80];
    WrWin *w = (WrWin *)tui_win_data(tui_win_active());
    u32 a, b;
    u16 n = 0;

    CHECK_STR(tui_win_class(tui_win_active())->name, "write");
    if (ed_get_selection(w->v, &a, &b))
        n = tx_read(w->d->tx->text, a, (u8 *)buf,
                    (u16)GUS_MIN(b - a, sizeof buf - 1));
    buf[n] = 0;
    return buf;
}

/* What a dialog was left with is kept until the end of the session, and a search
 * that finds no memory says so. */
static void test_no_memory(void)
{
    char *s;

    begin(0);
    hog(100);
    CHECK_EQ(desk_search("docs", "fox"), GE_NOMEM);
    CHECK(app_kept(KEPT_RUN, 128, "Run") == NULL);
    unhog();
    s = (char *)app_kept(KEPT_RUN, 128, "Run");
    CHECK(s != NULL && s[0] == 0 && s[127] == 0);
    gus_strlcpy(s, "dir", 128);
    CHECK(app_kept(KEPT_TERM_LOG, 128, "Log") != s);
    CHECK_STR((char *)app_kept(KEPT_RUN, 128, "Run"), "dir");
    CHECK_EQ(desk_search("docs", "fox"), GE_OK);
    settle();
    CHECK(dt_sees("5 found, 3 files read"));
    end();
}

static void test_flow(void)
{
    begin(0);
    CHECK_EQ(desk_search("docs", "fox"), GE_OK);
    settle();
    CHECK(dt_sees("Found: fox"));
    CHECK(dt_sees("5 found, 3 files read"));
    CHECK(noted(": 5 found"));
    CHECK(tk_shows(3, "2  a fox"));
    CHECK(tk_shows(7, "just a fox"));
    CHECK(tk_consistent());
    /* A place in a document, a second one in it, one in a text file. */
    cmd(CMD_EDIT_DOWN);
    cmd(CMD_FOUND_OPEN);
    CHECK_STR(selected(), "FoX");
    CHECK(dt_sees("Second"));
    cmd(CMD_WINDOW_CLOSE);
    CHECK(dt_sees("Found: fox"));
    cmd(CMD_EDIT_BOTTOM);
    cmd(CMD_FOUND_OPEN);
    CHECK_STR(selected(), "fox");
    cmd(CMD_WINDOW_CLOSE);
    /* A click selects, a double click opens (OWN-03). */
    dt_click("just a fox");             /* selected already */
    CHECK(dt_sees("Found: fox"));
    dt_click("2  a fox");
    settle();
    CHECK(dt_sees("Found: fox"));
    dt_click("2  a fox");
    settle();
    CHECK_STR(selected(), "fox");
    cmd(CMD_WINDOW_CLOSE);
    cmd(CMD_EDIT_TOP);
    cmd(CMD_FOUND_VIEW);
    CHECK(dt_sees("%gus write"));
    cmd(CMD_WINDOW_CLOSE);
    /* A new search in the same window. */
    CHECK_EQ(desk_search(NULL, "nothing of this"), GE_OK);
    settle();
    CHECK(dt_sees("0 found, 3 files read"));
    CHECK_EQ(tui_win_count(), 2);
    cmd(CMD_EDIT_DOWN);
    cmd(CMD_FOUND_OPEN);
    CHECK(tk_consistent());
    cmd(CMD_WINDOW_CLOSE);
    CHECK_EQ(tui_win_count(), 1);
    end();
}

static void test_dialog(void)
{
    static const Step find[] = {
        { 'd', 0, 0 }, { 'o', 0, 0 }, { 'g', 0, 0 }, { 'g', 0, 0 },
        { SK_ALT | 'x', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wrong[] = {
        { SK_ALT | 'g', 0, 0 }, { 'x', 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step bad[] = {
        { '(', 0, 0 }, { SK_ENTER, 0, 0 }, { SK_ENTER, 0, 0 }
    };

    begin(0);
    desk_search("docs", "dog");
    settle();
    CHECK(dt_sees("2 found"));
    /* A regular expression in the same place: "dogg*". */
    SCRIPT(find);
    CHECK_EQ(desk_search(NULL, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    settle();
    CHECK(dt_sees("0 found"));
    SCRIPT(wrong);
    CHECK_EQ(desk_search(NULL, NULL), GE_CANCEL);
    CHECK_EQ(tk_left, 0);
    SCRIPT(bad);
    CHECK(desk_search(NULL, NULL) != GE_OK);
    CHECK_EQ(tk_left, 0);
    settle();
    end();
}

/* More hits than are kept, and stopping. */
static void test_many(void)
{
    char name[30];
    OsFile f;
    int i, k;

    os_mkdir("many");
    for (i = 0; i < 6; i++) {
        gus_fmt(name, sizeof name, "many/m%d.txt", i);
        f = os_open(name, OS_WR | OS_CREATE | OS_TRUNC);
        for (k = 0; k < 120; k++)
            os_write(f, "one more fox to be found in this line, and some "
                     "text to fill it\n", 65);
        os_close(f);
    }
    begin(0);
    desk_search("many", "fox");
    CHECK_EQ(dk_search_busy(), 1);
    tui_cmd(CMD_FOUND_STOP, NULL);
    CHECK_EQ(dk_search_busy(), 0);
    tk_drain();
    CHECK(dt_sees("Stopped: "));
    cmd(CMD_FOUND_STOP);
    /* DOS has less memory in the tests, so fewer are kept. */
    if (!dt_sees("The first "))
        printf("%s\n", tk_row(2));
    CHECK(dt_sees(" found, 5 files read") || dt_sees(" found, 6 files") ||
          sizeof(int) == 2);
    cmd(CMD_EDIT_BOTTOM);
    cmd(CMD_EDIT_PAGEUP);
    CHECK(tk_consistent());
    /* Quitting while it works. */
    desk_search("many", "fox");
    CHECK_EQ(dk_search_busy(), 1);
    end();
}

/* The file's date is not on the screen, so all of it can be compared. */
static void test_tty(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };

    begin(1);
    desk_search("docs", "fox");
    settle();
    dt_start();
    RUN(down);
    dt_bytes("highlight one row down", 60);
    CHECK(tk_consistent());
#ifdef GUS_HOST
    /* Only the last row depends on where the test runs. */
    os_chdir("docs");
    desk_search("/", "zzzz");
    cmd(CMD_FOUND_STOP);
    os_chdir("..");
#endif
    end();
}

static void type_hello(void)
{
    dt_gold("find_dialog_vt100");
}

/* The terminal without the path, which depends on where the test runs. */
static const ScrCell *masked(int x, int y)
{
    static ScrCell c;

    c = *vterm_cell(&tt_vt, x, y);
    if (y == 22)
        c.ch = ' ';
    return &c;
}

static void test_gold(void)
{
    static const Step steps[] = {
        { 0, 0, type_hello }, { 0, "\033", 0 }
    };

    begin(1);
    SCRIPT(steps);
    tui_cmd(CMD_DESK_SEARCH, NULL);
    CHECK_EQ(tk_left, 0);
    desk_search("docs", "fox");
    settle();
    golden_check("find_found_vt100", masked, 80, 24, tt_vt.cx, tt_vt.cy,
                 tt_vt.cursor_on);
    end();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    dk_now = some_day;
    dk_version = "1.0";
    os_mkdir("docs");
    os_mkdir("docs/sub");
    put_file("docs/one.gw", "%gus write 1\n@h1 Title\n@p a \\b{fo}x here\n"
             "@p nothing\n@p Second FoX here, and a dog\n");
    put_file("docs/two.txt", "A dog.\nNo fox.\n\nBut one fox\n");
    put_file("docs/sub/three.md", "# Head\n\njust a fox\n");
    GT_RUN(test_gold);
    GT_RUN(test_no_memory);
    GT_RUN(test_flow);
    GT_RUN(test_dialog);
    GT_RUN(test_many);
    GT_RUN(test_tty);
    tk_end();
    return GT_END();
}
