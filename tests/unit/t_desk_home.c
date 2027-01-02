/* t_desk_home.c -- the home window, the launcher and the settings dialog
 * (DK-1, DK-2, DK-5, DK-6). */
#include "gus.h"
#include "gtest.h"
#include "t_desk.h"
#include "t_noted.h"
#include "appacc.h"
#include "appman.h"

/* ---- home ---- */

static void test_empty(void)
{
    td_mem();
    CHECK(dt_sees("GUS Desk"));
    CHECK(dt_sees("Thursday, 2026-03-05"));
    CHECK(dt_sees("Recent documents"));
    CHECK(dt_sees("Due soon"));
    CHECK(!dt_sees("Mail"));
    CHECK(dt_sees("GUS 1.0"));
    CHECK(dt_sees("(none)"));
    CHECK(dt_sees("[ Toy ]"));
    CHECK(dt_sees("[ Settings ]"));
    CHECK(!dt_sees("[ View ]"));        /* has no documents of its own */
    CHECK(tk_consistent());
    tk_type(SK_ENTER);                  /* first thing to start */
    CHECK_EQ(toy_opens, 1);
    CHECK_STR(toy_path, "(new)");
    /* It cannot be closed, and opening it again shows the same. */
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    td_cmd(CMD_DESK_HOME, NULL);
    CHECK(tui_win_first() != NULL && tui_win_next(tui_win_first()) == NULL);
    td_end();
}

static int rows_of(void *ctx)
{
    return *(const int *)ctx;
}

static void row_of(void *ctx, int i, char *buf, u16 size)
{
    (void)ctx;
    gus_fmt(buf, size, "Event number %d", i);
}

static int picked = -1;

static int open_row(void *ctx, int i)
{
    (void)ctx;
    picked = i;
    return GE_OK;
}

static void test_recent(void)
{
    static int n = 2;
    static DeskHomeProvider events;

    events.count = rows_of;
    events.row = row_of;
    events.open = open_row;
    events.ctx = &n;
    td_write("work/old.toy", "old");
    app_recent_add("work/old.toy");
    app_recent_add("work/beta.toy");
    td_mem();
    CHECK(dt_sees("beta.toy") || dt_sees("BETA.TOY"));
    tk_type(SK_ENTER);
    CHECK_EQ(toy_opens, 2);
    CHECK(gus_stricmp(os_path_base(toy_path), "beta.toy") == 0);
    /* The other one comes to the top when it is opened. */
    tk_type(SK_DOWN);
    tk_type(SK_ENTER);
    CHECK_EQ(toy_opens, 3);
    CHECK(gus_stricmp(os_path_base(app_recent(0)), "old.toy") == 0);
    desk_home_changed();        /* it has opened no window */
    tui_update();
    CHECK(tk_consistent());
    /* Cal comes and goes. */
    desk_home_provider(DESK_HOME_TODAY, &events);
    tui_update();
    CHECK(dt_sees("Event number 1"));
    tk_type(SK_RIGHT);
    tk_type(SK_DOWN);
    tk_type(SK_ENTER);
    CHECK_EQ(picked, 1);
    desk_home_provider(DESK_HOME_TODAY, NULL);
    desk_home_provider(99, &events);
    CHECK(!dt_sees("Event number 1") || tk_consistent());
    tk_type(SK_TAB);
    CHECK(tk_consistent());
    tk_resize(50, 12);
    tk_drain();
    CHECK(tk_consistent());
    tk_resize(20, 6);
    tk_drain();
    CHECK(tk_consistent());
    td_end();
}

/* 1 if the cell with this text is highlighted. */
static int on(const char *text)
{
    const int y = dt_find(text);
    const char *at = y < 0 ? NULL : strstr(tk_row(y), text);

    return at != NULL && scr_cell((int)(at - tk_row(y)) + 1, y)->color ==
        SCR_ATTR_COLOR(tui_attr(TR_TEXT_SEL));
}

/* Shift+Tab, letters and the mouse (UX-016, UX-017, OWN-03). */
static void test_moving(void)
{
    int opens;

    app_recent_free();
    app_recent_add("work/old.toy");
    app_recent_add("work/beta.toy");
    td_mem();
    opens = toy_opens;
    tk_type(SK_SHIFT | SK_TAB);             /* round to the last section */
    CHECK(on("[ Toy ]"));
    tk_type(SK_SHIFT | SK_TAB);
    CHECK(!on("[ Toy ]") && on("beta.toy"));
    tk_type('e');
    CHECK(on("[ Settings ]"));
    tk_type('F');
    CHECK(on("[ Files ]"));
    tk_type('s');                           /* nor is its first letter one */
    CHECK(on("[ Files ]"));
    tk_type('q');                           /* nothing is marked with it */
    CHECK(on("[ Files ]"));
    tk_type('t');
    CHECK(on("[ Toy ]"));
    CHECK_EQ(toy_opens, opens);
    tk_type(SK_ENTER);
    CHECK_EQ(toy_opens, opens + 1);
    CHECK(tk_consistent());
    /* A click selects a document, a double click opens it. */
    dt_click("old.toy");
    CHECK(on("old.toy"));
    CHECK_EQ(toy_opens, opens + 1);
    dt_click("old.toy");
    CHECK_EQ(toy_opens, opens + 2);
    dt_click("[ Toy ]");                    /* one click starts it */
    CHECK_EQ(toy_opens, opens + 3);
    CHECK_STR(toy_path, "(new)");
    td_end();
}

/* Files that were looked at are not recent documents (UX-106), nor are those
 * that an older version has noted. */
static void test_viewed(void)
{
    char path[GUS_PATH_MAX];

    app_recent_free();
    CHECK_EQ(app_config_path(path, sizeof path, "recent"), GE_OK);
    td_write(path, "/home/ann/letter.pdf\n/home/ann/plan.toy\tA Plan\n"
                   "/home/ann/readme\n");
    td_mem();
    CHECK_EQ(app_recent_count(), 1);
    CHECK(dt_sees("plan.toy"));
    CHECK(!dt_sees("letter.pdf"));
    CHECK_EQ(app_open("work/gamma.c"), GE_OK);
    CHECK_STR(tui_win_class(tui_win_active())->name, "view");
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    app_recent_add("work/gamma.c");     /* a name for the viewer */
    CHECK_EQ(app_recent_count(), 1);
    CHECK(!dt_sees("gamma.c"));
    CHECK_EQ(app_open("work/beta.toy"), GE_OK);
    CHECK_EQ(app_recent_count(), 2);
    app_recent_flush();
    CHECK(!td_has(path, "letter.pdf"));
    td_end();
}

/* ---- launcher ---- */

static int keys_waited;

static void no_key(void)
{
    keys_waited++;
}

static void see_status(void)
{
    CHECK(tui_modal() != NULL);
}

static void test_run(void)
{
    static const Step typed[] = {
        { 'e', 0, 0 }, { 'c', 0, 0 }, { 'h', 0, 0 }, { 'o', 0, 0 },
        { ' ', 0, 0 }, { 'h', 0, 0 }, { 'i', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step ok[] = { { 0, 0, see_status }, { SK_ENTER, 0, 0 } };
    static const Step second[] = { { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 } };
    OsStat st;

    td_mem();
    dk_wait_key = no_key;
    fflush(stdout);
    if (os_names_83()) {        /* not on DOS: says so */
        ASKING(ok, td_cmd(CMD_DESK_RUN, "echo hi"));
        td_end();
        return;
    }
    CHECK_EQ(td_cmd(CMD_DESK_RUN, "echo one > ran.txt"), GE_OK);
    CHECK_EQ(keys_waited, 1);
    CHECK(td_has("ran.txt", "one\n"));
    CHECK(noted("Command ended: echo one > ran.txt (exit status 0)"));
    CHECK(tk_consistent());
    ASKING(typed, td_cmd(CMD_DESK_RUN, NULL));
    CHECK_EQ(keys_waited, 2);
    /* The user's own commands. */
    ASKING(ok, td_cmd(CMD_DESK_TOOLS, NULL));
    app_setting_set("run.1", "Make one|echo 1 > t1.txt");
    app_setting_set("run.4", "echo 4 > t4.txt");
    ASKING(second, td_cmd(CMD_DESK_TOOLS, NULL));
    CHECK_EQ(os_stat("t4.txt", &st), GE_OK);
    CHECK(os_stat("t1.txt", &st) != GE_OK);
    td_end();
}

static void see_open(void)
{
    CHECK(dt_sees(" Open "));
}

static void test_open_new(void)
{
    static const Step cancel[] = { { 0, 0, see_open }, { SK_ESC, 0, 0 } };
    static const Step song[] = {
        { 0, 0, see_open }, { 'w', 0, 0 }, { 'o', 0, 0 }, { 'r', 0, 0 },
        { 'k', 0, 0 }, { '/', 0, 0 }, { 's', 0, 0 }, { 'o', 0, 0 },
        { 'n', 0, 0 }, { 'g', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    int before = toy_opens;

    td_mem();
    ASKING(cancel, td_cmd(CMD_FILE_OPEN, NULL));
    /* A name without an ending may be a document of any program (UX2-018). */
    td_write("work/song.md", "# text\n");
    td_write("work/song.txt", "text\n");
    ASKING(song, td_cmd(CMD_FILE_OPEN, NULL));
    CHECK(dt_sees("song.txt") && !dt_sees("song.md"));
    tui_win_close(tui_win_active());
    os_remove("work/song.md");
    os_remove("work/song.txt");
    td_cmd(CMD_FILE_OPEN, "work/beta.toy");
    CHECK_EQ(toy_opens, before + 1);
    /* With one kind of document there is nothing to choose. */
    td_cmd(CMD_FILE_NEW, NULL);
    CHECK_EQ(toy_opens, before + 2);
    CHECK_STR(toy_path, "(new)");
    td_end();
}

/* ---- settings ---- */

/* Only a CMMC-68 has the card (UX-037). */
#if defined(__NetBSD__) && defined(__m68k__)
#define FPU_LINE 1
#else
#define FPU_LINE 0
#endif

static void see_settings(void)
{
    if (tt_vt.cells != NULL)
        dt_gold("desk_set_vt100");
    CHECK(dt_sees("Theme:"));
    CHECK(dt_sees("Print queue") || dt_sees("Printer:"));
    CHECK(FPU_LINE == dt_sees("FPU card: turned off"));
    CHECK(dt_sees("Plain text") || dt_sees("PostScript"));
}

static void test_settings(void)
{
    static const Step theme[] = {
        { 0, 0, see_settings },
        { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 },
        /* Opens the list of themes and takes the fourth. */
        { ' ', 0, 0 }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_DOWN, 0, 0 },                      /* to the key map: classic */
        { ' ', 0, 0 }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_ENTER, 0, 0 },
        { SK_ALT | 'p', 0, 0 }, { 'l', 0, 0 }, { 'p', 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step cancel[] = {
        { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 }, { SK_TAB, 0, 0 },
        { SK_ALT | SK_DOWN, 0, 0 }, { SK_ESC, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    ScrAttr was;

    app_setting_set("print.driver", "own");     /* a value of the user's */
    app_setting_set("fpu", "off");      /* the same on every machine */
    td_mem();
    was = tui_attr(TR_TEXT);
    ASKING(theme, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("theme", ""), "dark");
    CHECK_STR(app_setting("keymap", ""), "classic");
    CHECK_STR(app_setting("printer", ""), "lp");
    CHECK_STR(app_setting("print.driver", ""), "own");
    CHECK_STR(app_setting("term", "none"), "none");
    CHECK(tui_attr(TR_TEXT) != was);
    CHECK(tk_consistent());
    ASKING(cancel, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("theme", ""), "dark");
    app_setting_set("theme", "auto");
    app_setting_set("keymap", "auto");
    app_setting_set("fpu", "auto");
    td_end();
}

static void see_keep(void)
{
    CHECK(dt_sees("History Settings"));
    CHECK(dt_sees("KB of history"));
}

/* The other settings are reached from here; days ahead are kept. */
static void test_settings_more(void)
{
    static const Step keep[] = {
        { SK_ALT | 's', 0, 0 }, { 0, 0, see_keep }, { SK_ESC, 0, 0 },
        { 0, 0, see_settings }, { SK_ESC, 0, 0 }
    };
    static const Step days[] = {
        { SK_ALT | 'u', 0, 0 }, { '1', 0, 0 }, { '4', 0, 0 },
        { SK_ENTER, 0, 0 }
    };

    app_setting_set("fpu", "off");
    td_mem();
    CHECK_EQ(dk_days(), 7);
    ASKING(keep, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("desk.days", "none"), "none");
    ASKING(days, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_EQ(dk_days(), 14);
    app_setting_set("desk.days", NULL);
    app_setting_set("fpu", "auto");
    td_end();
}

/* The order of typed dates counts at once; the helper of Calc can be off. */
static void test_settings_dates(void)
{
    static const Step turn[] = {
        { SK_ALT | 'r', 0, 0 }, { ' ', 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_ENTER, 0, 0 }, { SK_ALT | 'm', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step only[] = { { SK_ENTER, 0, 0 } };
    i32 day = 0;

    td_mem();
    CHECK_EQ(tui_date_dmy, 0);
    ASKING(only, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("date.order", "none"), "none");
    CHECK_STR(app_setting("calc.helper", "none"), "none");
    ASKING(turn, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("date.order", ""), "dmy");
    CHECK_STR(app_setting("calc.helper", ""), "0");
    CHECK(tui_date_read("12/3/1980", 0, &day));
    CHECK_EQ(day, gus_days_from_civil(1980, 3, 12));
    /* The dialog shows both, so OK alone keeps them, and back again. */
    ASKING(only, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("date.order", ""), "dmy");
    CHECK_STR(app_setting("calc.helper", ""), "0");
    {
        static const Step back[] = {
            { SK_ALT | 'r', 0, 0 }, { ' ', 0, 0 }, { SK_UP, 0, 0 },
            { SK_ENTER, 0, 0 }, { SK_ALT | 'm', 0, 0 }, { SK_ENTER, 0, 0 }
        };

        ASKING(back, td_cmd(CMD_DESK_SETTINGS, NULL));
    }
    CHECK_STR(app_setting("date.order", ""), "mdy");
    CHECK_STR(app_setting("calc.helper", ""), "1");
    CHECK_EQ(tui_date_dmy, 0);
    app_setting_set("date.order", NULL);
    app_setting_set("calc.helper", NULL);
    CHECK(tk_consistent());
    td_end();
}

static void see_classic(void)
{
    CHECK(dt_sees("Classic"));
}

#ifndef GUS_DOS
static void see_plain(void)
{
    CHECK(dt_sees("Only Esc"));
}
#endif

/* What the keys are set to, and the names that a key map had before. */
static void test_key_settings(void)
{
#ifndef GUS_DOS
    static const Step esc[] = {
        { SK_ALT | 'e', 0, 0 },                 /* Esc key: the third */
        { ' ', 0, 0 }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_ENTER, 0, 0 }, { 0, 0, see_plain }, { SK_ENTER, 0, 0 }
    };
#endif
    static const Step ok[] = { { 0, 0, see_classic }, { SK_ALT | 'o', 0, 0 } };
    char key[16];

    td_mem();
    app_setting_set("keymap", "cua");           /* as GUS 1.0 wrote it */
    app_apply_look();
    tui_key_label(CMD_FILE_SAVE, KC_GLOBAL, key, sizeof key);
    CHECK_STR(key, "Ctrl+W");
    tui_key_label(CMD_WINDOW_CLOSE, KC_GLOBAL, key, sizeof key);
    CHECK_STR(key, "Ctrl+F4");
    ASKING(ok, td_cmd(CMD_DESK_SETTINGS, NULL));
    app_setting_set("keymap", "auto");
    app_apply_look();
    tui_key_label(CMD_WINDOW_CLOSE, KC_GLOBAL, key, sizeof key);
    CHECK_STR(key, "Ctrl+W");
#ifndef GUS_DOS
    ASKING(esc, td_cmd(CMD_DESK_SETTINGS, NULL));
    CHECK_STR(app_setting("esc", ""), "plain");
    app_setting_set("esc", "prefix");
    app_apply_look();
    CHECK(tui_esc_first());
    app_setting_set("esc", "auto");
    app_apply_look();
    CHECK(!tui_esc_first());
#endif

    /* What has to be said once is not said again. */
    app_setting_set("told.close", "0");
    tui_status_msg("");
    app_key_note(APP_NOTE_CLOSE);
    tui_update();
    CHECK(dt_sees("Ctrl+W closes now. Save is Ctrl+S"));
    tui_status_msg("");
    app_key_note(APP_NOTE_CLOSE);
    tui_update();
    CHECK(!dt_sees("closes now"));
    td_end();
}

static const char *fpu_text;

static void see_fpu(void)
{
    CHECK(FPU_LINE == dt_sees(fpu_text));
}

/* The dialog says what the card is used for. */
static void test_fpu(void)
{
    static const Step look[] = { { 0, 0, see_fpu }, { SK_ESC, 0, 0 } };
    const int card = os_fpu_probe();

    td_mem();
    app_setting_set("fpu", "auto");
    fpu_text = card ? "does SIN, LN, powers" : "FPU card: none";
    ASKING(look, td_cmd(CMD_DESK_SETTINGS, NULL));
    app_setting_set("fpu.functions", "off");
    fpu_text = card ? "for SIN, LN, powers" : "FPU card: none";
    ASKING(look, td_cmd(CMD_DESK_SETTINGS, NULL));
    app_setting_set("fpu.functions", NULL);
    td_end();
}

/* ---- help ---- */

/* Every window of Desk has a page of its own. */
static void test_help(void)
{
    if (os_names_83())
        return;                 /* the file is where the program lies */
    td_mem();
    td_cmd(CMD_APP_HELP, NULL);
    CHECK(sees("home window"));
    CHECK_STR(tui_win_class(tui_win_active())->name, "help");
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    td_cmd(CMD_DESK_FILES, NULL);
    td_cmd(CMD_APP_HELP, NULL);
    CHECK_STR(tui_win_class(tui_win_active())->name, "help");
    CHECK(sees("pane"));
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    desk_view("work/alpha.txt");
    td_cmd(CMD_APP_HELP, NULL);
    CHECK_STR(tui_win_class(tui_win_active())->name, "help");
    CHECK(sees("hexadecimal"));
    td_end();
}

/* ---- paths (UX-015) ---- */

static void test_paths(void)
{
    static char ann[] = "HOME=/home/ann", back[] = "HOME=.";
    char buf[40];

    app_dir_text(buf, sizeof buf, "/usr/share/", 11);
    CHECK_STR(buf, os_names_83() ? "\\usr\\share" : "/usr/share");
    app_dir_text(buf, sizeof buf, "/", 1);
    CHECK_STR(buf, os_names_83() ? "\\" : "/");
    app_dir_text(buf, 11, "/usr/share/dict/", 16);
    CHECK_STR(buf, os_names_83() ? ">hare\\dict" : ">hare/dict");
    if (os_names_83())
        return;
    putenv(ann);
    app_dir_text(buf, sizeof buf, "/home/ann/gus/", 14);
    CHECK_STR(buf, "~/gus");
    app_dir_text(buf, sizeof buf, "/home/ann", 9);
    CHECK_STR(buf, "~");
    app_dir_text(buf, 8, "/home/ann/gus/letters", 21);
    CHECK_STR(buf, ">etters");
    app_dir_text(buf, sizeof buf, "/home/anna", 10);    /* another one's */
    CHECK_STR(buf, "/home/anna");
    putenv(back);
}

/* ---- About GUS (UX-034) ---- */

static void about_fixed(char *buf, u16 size)
{
    gus_fmt(buf, size, tui_str(STR_AB_ABOUT), "1.0", "Unix", "vt100", 80, 24,
            1234UL, 2048UL, "~/.gus", "~/gus");
}

static void see_about(void)
{
    if (tt_vt.cells != NULL && !os_names_83())
        dt_gold("desk_about_vt100");
    CHECK(dt_sees("About GUS"));
    CHECK(dt_sees("Edition:"));
    CHECK(dt_sees("KB free of"));
    CHECK(dt_sees("General Public License, version 3"));
}

static void test_about(void)
{
    static const Step look[] = { { 0, 0, see_about }, { SK_ESC, 0, 0 } };
    static char buf[700];

    app_about_text(buf, sizeof buf);
    CHECK(strstr(buf, GUS_VERSION_STR) != NULL);
    CHECK(strstr(buf, os_names_83() ? "DOS" : "Unix") != NULL);
    td_mem();
    app_about_text(buf, sizeof buf);
    CHECK(strstr(buf, "80 by 25") != NULL);
    app_acc_init();
    ASKING(look, td_cmd(CMD_APP_ABOUT, NULL));
    td_end();
}

/* ---- the terminal ---- */

static void test_golden(void)
{
    static const Step escape[] = {
        { 0, 0, see_settings }, { 0, "\033", 0 }
    };
    static const Step about[] = { { 0, 0, see_about }, { 0, "\033", 0 } };

    char path[GUS_PATH_MAX];

    app_setting_set("user.name", "Ann Example");
    app_setting_set("printer", "");
    app_setting_set("fpu", "off");
    CHECK_EQ(app_config_path(path, sizeof path, "recent"), GE_OK);
    os_remove(path);
    app_recent_free();
    if (!os_names_83()) {       /* what the stored screens show */
        app_recent_add("/home/ann/work/budget.gc");
        app_recent_add("/home/ann/plan.toy");
    }
    td_tty();
    if (!os_names_83())
        dt_gold("desk_home_vt100");
    dt_start();
    td_cmd(CMD_EDIT_DOWN, NULL);
    dt_bytes("next recent document", 120);
    ASKING(escape, td_cmd(CMD_DESK_SETTINGS, NULL));
    app_acc_init();
    app_about_fill = about_fixed;
    ASKING(about, td_cmd(CMD_APP_ABOUT, NULL));
    app_about_fill = app_about_text;
    td_end();
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    td_tree();
    GT_RUN(test_empty);
    GT_RUN(test_recent);
    GT_RUN(test_moving);
    GT_RUN(test_viewed);
    GT_RUN(test_run);
    GT_RUN(test_open_new);
    GT_RUN(test_settings);
    GT_RUN(test_settings_more);
    GT_RUN(test_settings_dates);
    GT_RUN(test_key_settings);
    GT_RUN(test_fpu);
    GT_RUN(test_paths);
    GT_RUN(test_about);
    GT_RUN(test_help);
    GT_RUN(test_golden);
    tk_end();
    return GT_END();
}
