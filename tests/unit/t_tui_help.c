/* t_tui_help.c -- the help viewer; recording and playing macros. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"

/* ================= help ================= */

static int help_open(void)
{
    TuiWin *w = tui_win_active();

    return w != NULL && strcmp(w->cls->name, "help") == 0;
}

static int titled(const char *title)
{
    int same = help_open() && strcmp(tui_win_title(tui_win_active()),
                                     title) == 0;

    if (!same)
        printf("title: %s\n", tui_win_active() == NULL ? "-" :
               tui_win_title(tui_win_active()));
    return same;
}

/* 1 if a word is drawn as the chosen link. */
static int chosen(const char *word)
{
    int y = 3, x;                       /* below the bar */
    ScrAttr a = tui_attr(TR_HELP_LINK_SEL);

    while (y < scr_rows() && !tk_shows(y, word))
        y++;
    if (y == scr_rows())
        return 0;
    x = (int)(gus_strstr(tk_row(y), word, 0) - tk_row(y));
    return scr_cell(x, y)->color == SCR_ATTR_COLOR(a) &&
        scr_cell(x, y)->mono == SCR_ATTR_MONO(a);
}

static void test_links(void)
{
    TuiWin *w;
    int i;

    CHECK(tk_open_mem(80, 25));
    tui_help(NULL);
    tui_update();
    CHECK(titled("Help: Contents"));
    CHECK(dt_sees("GUS is an office suite"));
    /* On every page the key that is Close everywhere else (UX2-136). */
    CHECK(tk_shows(scr_rows() - 1, "Esc Close"));
    tui_help("index");
    tui_update();
    CHECK(tk_shows(scr_rows() - 1, "Esc Close"));
    tk_type(SK_BKSP);
    CHECK(dt_sees("Contents   Index   Back   Close"));
    /* The programs come first (UX-046). */
    CHECK(dt_find("  Write ") < dt_find("  File Manager "));
    CHECK(dt_find("  File Manager ") < dt_find("  Keys"));
    CHECK(!chosen("Calc"));
    tk_type(SK_TAB);
    CHECK(chosen("Write"));
    tk_type(SK_DOWN);
    CHECK(chosen("Calc") && !chosen("Write"));
    tk_type(SK_UP);
    tk_type(SK_LEFT);
    CHECK(chosen("Index"));                 /* round the end: the last */
    tk_type(SK_SHIFT | SK_TAB);
    CHECK(chosen("Using help"));
    tk_type(SK_ENTER);
    CHECK(titled("Help: Using Help"));
    w = tui_win_active();
    tk_type(SK_BKSP);
    CHECK(titled("Help: Contents"));
    CHECK(chosen("Using help"));            /* as it was left */
    tk_type(SK_BKSP);                       /* nothing before that */
    CHECK(titled("Help: Contents"));
    tk_type(SK_ESC);                        /* Esc closes it */
    CHECK_EQ(tui_win_count(), 0);
    tui_help(NULL);
    w = tui_win_active();
    /* The same window is used again. */
    tui_help("windows");
    CHECK(titled("Help: Windows"));
    CHECK(tui_win_active() == w);
    CHECK_EQ(tui_win_count(), 1);
    tk_type('b');
    CHECK(titled("Help: Contents"));
    tui_help("no.such.topic");
    CHECK(titled("Help: Contents"));
    tk_type('i');
    CHECK(titled("Help: Index"));
    for (i = 0; i < 30 && !dt_sees("  Dialogs"); i++)
        tk_type(SK_PGDN);                   /* by title, over some pages */
    CHECK(dt_sees("  Dialogs"));
    CHECK(!dt_sees("  Contents") ||
          dt_find("  Contents") < dt_find("  Dialogs"));
    /* The history keeps the last 16 pages. */
    tk_type(SK_BKSP);
    for (i = 0; i < 20; i++)
        tui_help(i & 1 ? "index" : "keys");
    for (i = 0; i < 25; i++)
        tk_type(SK_BKSP);
    CHECK(titled("Help: Index"));
    CHECK(tk_consistent());
    tui_help("keys");
    tk_type('l');
    CHECK(!help_open() && tui_win_count() == 0);
    tk_close();
}

static void test_scroll(void)
{
    TuiWin *w;
    int x;

    CHECK(tk_open_mem(80, 25));
    tui_help("macros");
    w = tui_win_active();
    tui_win_place(w, 0, 1, 40, 10);
    tui_update();
    CHECK(dt_sees("A macro is a list of commands"));
    tk_type(' ');
    CHECK(!dt_sees("A macro is a list"));
    tk_type(SK_PGUP);
    CHECK(dt_sees("A macro is a list"));
    tk_type(SK_CTRL | SK_END);              /* by its command */
    CHECK(w->vmax > 10 && w->vpos == w->vmax);
    tk_type(SK_DOWN);
    CHECK_EQ(w->vpos, w->vmax);
    tk_type(SK_HOME);
    CHECK(tk_consistent());
    /* A narrow window: the link goes over two lines. */
    for (x = 40; x > 12; x -= 3) {
        tui_win_place(w, 0, 1, x, 20);
        tk_type(SK_TAB);
        tk_type(SK_END);
        tk_type(SK_UP);
        CHECK(tk_consistent());
    }
    tui_win_place(w, 0, 1, 80, 22);
    tk_type(SK_HOME);
    tui_help("contents");
    tk_drain();
    x = dt_find("  Dialogs");
    tk_mouse(SM_PRESS, 1, 5, x);
    tk_drain();
    CHECK(titled("Help: Dialogs"));
    tk_mouse(SM_PRESS, 1, 5, 2);            /* the bar: Contents */
    tk_drain();
    CHECK(titled("Help: Contents"));
    tk_mouse(SM_PRESS, 1, 24, 2);
    tk_drain();
    CHECK(titled("Help: Dialogs"));         /* Back */
    CHECK(tk_consistent());
    tk_close();
}

/* ---- where help is called from ---- */

static void see_pop_dialogs(void)
{
    CHECK(tui_modal() != NULL && titled("Help: Dialogs"));
}

/* The page about the line that is highlighted, from that line on (UX-049). */
static void see_pop_line(void)
{
    CHECK(tui_modal() != NULL && titled("Help: Commands of Every Program"));
    CHECK(dt_find("  New, Open") == dt_find("Contents   Index") + 1);
    CHECK(tk_shows(scr_rows() - 1, "Esc Close"));
    if (tt_vt.cells != NULL)
        dt_gold("tuihelp_menu_vt100");
}

/* About menus, on a line that has no command but opens another menu. */
static void see_pop_menus(void)
{
    CHECK(tui_modal() != NULL && titled("Help: Menus"));
}

static void see_pop_palette(void)
{
    CHECK(titled("Help: The Command Palette"));
}

static void see_pop_files(void)
{
    CHECK(tui_modal() != NULL && titled("Help: Choosing Files"));
}

static void see_msg(void)
{
    CHECK(tui_modal() != NULL && dt_sees("Still here?"));
    CHECK(!help_open());
}

static void see_menu(void)
{
    CHECK(tui_modal() != NULL && dt_sees("Redraw Screen"));
    CHECK(!help_open());
    CHECK(!tk_shows(scr_rows() - 1, "Esc Close"));
}

static int no_cmd(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)cmd;
    (void)arg;
    return GE_UNSUPPORTED;
}

/* So that File New can be highlighted. */
static u8 new_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return (u8)(cmd == CMD_FILE_NEW ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

static void test_context(void)
{
    static const Step dlg[] = {
        { SK_F1, 0, 0 }, { 0, 0, see_pop_dialogs }, { SK_PGDN, 0, 0 },
        { SK_F1, 0, 0 }, { SK_ESC, 0, 0 }, { 0, 0, see_msg },
        { SK_ENTER, 0, 0 }
    };
    static const Step menu[] = {
        { SK_ALT | 'f', 0, 0 }, { SK_F1, 0, 0 }, { 0, 0, see_pop_line },
        { 'l', 0, 0 }, { 0, 0, see_menu }, { SK_F10, 0, 0 }
    };
    static const Step bar[] = {
        { SK_F10, 0, 0 }, { SK_F1, 0, 0 }, { 0, 0, see_pop_line },
        { SK_ESC, 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step sub[] = {
        { SK_ALT | 'e', 0, 0 }, { SK_END, 0, 0 }, { SK_F1, 0, 0 },
        { 0, 0, see_pop_menus }, { SK_ESC, 0, 0 }, { SK_ESC, 0, 0 }
    };
    static const Step own[] = {
        { SK_F1, 0, 0 }, { 0, 0, see_pop_files }, { SK_ESC, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    static const Step pal[] = {
        { SK_ALT | SK_F10, 0, 0 }, { SK_F1, 0, 0 },
        { 0, 0, see_pop_palette }, { SK_ESC, 0, 0 }, { SK_ESC, 0, 0 }
    };
    char path[GUS_PATH_MAX];

    CHECK(tk_open_mem(80, 25));
    tui_cmd_handler(no_cmd, new_state, NULL);
    tk_pane(0, 0, 1, 60, 15, TW_DOC);
    tk_type(SK_F1);                         /* no topic "pane" */
    CHECK(titled("Help: Contents"));
    tk_type(SK_F1);                         /* help on help */
    CHECK(titled("Help: Using Help"));
    tk_type('l');
    CHECK(tui_help_context("windows") == NULL);
    tk_type(SK_F1);
    CHECK(titled("Help: Windows"));
    tk_type('l');
    CHECK_STR(tui_help_context(NULL), "windows");
    CHECK_EQ(tui_cmd_line("app.help keys"), GE_OK);
    CHECK(titled("Help: Keys"));
    tk_type('l');
    SCRIPT(dlg);
    CHECK_EQ(tui_msgbox("Ask", "Still here?", TUI_MB_OK), IDOK);
    RUN(menu);
    RUN(bar);
    RUN(sub);
    RUN(pal);
    /* A dialog has its own page. */
    SCRIPT(own);
    path[0] = 0;
    CHECK(tui_file_dialog("Open", path, sizeof path, "", 0) != GE_OK);
    CHECK(!help_open());
    CHECK(tk_consistent());
    tk_close();
}

/* ---- the index (UX-050) ---- */

static void test_index(void)
{
    CHECK(tk_open_mem(80, 25));
    tui_help("index");
    tk_type('m');
    CHECK(titled("Help: Index"));
    CHECK(dt_sees("Find: m"));
    tk_type('a');
    tk_type('c');
    CHECK(chosen("Macros"));
    tk_type('q');                           /* nothing has that */
    CHECK(dt_sees("Find: mac ") && chosen("Macros"));
    tk_type(SK_BKSP);
    CHECK(dt_sees("Find: ma "));
    tk_type(SK_ESC);
    CHECK(!dt_sees("Find:") && titled("Help: Index"));
    /* Blanks and letters that have a meaning elsewhere; inside of a line. */
    tk_drain();
    tk_type('b');
    tk_type('l');
    CHECK(titled("Help: Index") && dt_sees("Find: bl"));
    tk_type(SK_DOWN);                       /* ends it */
    CHECK(!dt_sees("Find:"));
    /* What several programs have is told apart. */
    {
        static const char s[] = "export and import (calc";
        int i;

        for (i = 0; s[i]; i++)
            tk_type((u8)s[i]);
    }
    CHECK(dt_sees("Export and Import (Calc)"));
    CHECK(dt_sees("Export and Import (Show)"));
    tk_type(SK_ENTER);
    CHECK(titled("Help: Export and Import"));
    CHECK(dt_sees("CSV or TSV"));
    tk_type(SK_BKSP);
    CHECK(titled("Help: Index") && !dt_sees("Find:"));
    tk_type(SK_BKSP);                       /* nothing typed: goes back */
    CHECK(tk_consistent());
    tk_close();
}

/* ---- tables that are too wide (UX-048) ---- */

static void test_wrap(void)
{
    int w, x, y;

    CHECK(tk_open_mem(80, 25));
    tui_help("dialogs");
    for (w = 78; w > 20; w -= 7) {
        tui_win_place(tui_win_active(), 0, 1, w, 20);
        tk_type(SK_HOME);
        CHECK(tk_consistent());
    }
    tui_win_place(tui_win_active(), 0, 1, 60, 20);
    tk_type(SK_HOME);
    y = dt_find("press the button with");
    CHECK(y > 0);
    x = (int)(gus_strstr(tk_row(y), "press", 0) - tk_row(y));
    /* What is left stands below the second column. */
    CHECK(tk_row(y + 1)[x - 1] == ' ' && tk_row(y + 1)[x] != ' ');
    CHECK(dt_sees("you are on"));
    tk_close();
}

static void see_table(void)
{
    dt_gold("tuihelp_table_vt100");
}

static void test_help_gold(void)
{
    static const Step s[] = { { 0, "\t\t\t", 0 } };
    static const Step find[] = { { 0, "print", 0 } };
    static const Step menu[] = {
        { 0, "\033OP", 0 }, { 0, "f", 0 }, { 0, "\033OQ", 0 },
        { 0, 0, see_pop_line }, { 0, "l", 0 }, { 0, "\033OP", 0 }
    };
    static const Step box[] = {
        { 0, "\033OQ", 0 }, { 0, 0, see_table }, { 0, "l", 0 }, { 0, "\r", 0 }
    };

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    tui_cmd_handler(no_cmd, new_state, NULL);
    tk_pane(0, 0, 1, 60, 15, TW_DOC);
    RUN(menu);
    SCRIPT(box);
    CHECK_EQ(tui_msgbox("Ask", "Still here?", TUI_MB_OK), IDOK);
    tui_win_close(tui_win_active());
    tui_help("index");
    RUN(find);
    dt_gold("tuihelp_index_vt100");
    tui_win_close(tui_win_active());
    tui_help(NULL);
    RUN(s);
    dt_gold("tuihelp_vt100");
    dt_start();
    tui_help("dialogs");
    tui_update();
    dt_bytes("go to another help page", 2500);
    tk_close();
}

/* ================= macros ================= */

static char text[1200];

static const char *slurp(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;

    if (f >= 0) {
        n = os_read(f, text, sizeof text - 1);
        os_close(f);
    }
    text[n > 0 ? n : 0] = 0;
    return text;
}

static void spit(const char *path, const char *s)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0 && os_write(f, s, (u16)strlen(s)) == (i16)strlen(s));
    if (f >= 0)
        os_close(f);
}

static u16 opens;

static int file_cmd(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd == CMD_FILE_SAVE) {             /* runs another command */
        tui_cmd(CMD_FILE_OPEN, NULL);
        return GE_OK;
    }
    if (cmd != CMD_FILE_OPEN)
        return GE_UNSUPPORTED;
    opens++;
    CHECK(arg->str == NULL || strcmp(arg->str, "REPORT.GW") == 0);
    return GE_OK;
}

static u8 file_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return (u8)(cmd == CMD_FILE_OPEN ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

static void test_record(void)
{
    static const Step s[] = {
        { 'H', 0, 0 }, { 'i', 0, 0 }, { '"', 0, 0 }, { '\\', 0, 0 },
        { SK_CTRL | 'C', 0, 0 },                /* a key */
        { SK_ALT | 'e', 0, 0 }, { SK_DOWN, 0, 0 }, { SK_UP, 0, 0 },
        { 'p', 0, 0 },                          /* a menu */
        { SK_ALT | SK_F10, 0, 0 }, { 'z', 0, 0 }, { 'o', 0, 0 },
        { 'o', 0, 0 }, { SK_ENTER, 0, 0 },      /* the palette */
        { 'x', 0, 0 }, { SK_ALT | 'e', 0, 0 }, { 's', 0, 0 },
        { 'r', 0, 0 },                          /* one with an argument */
        { SK_CTRL | 'S', 0, 0 }, { SK_F1 + 1, 0, 0 }, { 'y', 0, 0 }
    };
    TuiWin *w;

    CHECK(tk_open_mem(80, 25));
    tui_cmd_handler(file_cmd, file_state, NULL);
    w = tk_pane(0, 0, 1, 40, 10, TW_DOC);
    CHECK_EQ(tui_macro_recording(), 0);
    CHECK(!(tui_cmd_state(CMD_MACRO_STOP) & TUI_CS_ENABLED));
    CHECK_EQ(tui_macro_record("m.gm"), GE_OK);
    CHECK_EQ(tui_macro_record("n.gm"), GE_BUSY);
    CHECK_EQ(tui_macro_recording(), 1);
    CHECK(!(tui_cmd_state(CMD_MACRO_RECORD) & TUI_CS_ENABLED));
    opens = 0;
    RUN(s);
    CHECK_EQ(opens, 2);
    tui_cmd_post(CMD_EDIT_UNDO, 7);
    tk_drain();
    tui_cmd(CMD_FILE_PRINT, NULL);              /* nobody does that */
    tui_macro_stop();
    CHECK_EQ(tui_macro_recording(), 0);
    CHECK_STR(slurp("m.gm"),
              "type \"Hi\\\"\\\\\"\n"
              "edit.copy\nedit.paste\nwindow.zoom\n"
              "type \"x\"\nfile.open \"REPORT.GW\"\nfile.save\n"
              "type \"y\"\nedit.undo 7\n");
    CHECK_STR(panes[0].line, "Hi\"\\xy");
    CHECK(w->flags & TW_ZOOMED);
    tui_win_close(w);

    /* The same effect on another window. */
    w = tk_pane(1, 0, 1, 40, 10, TW_DOC);
    opens = 0;
    CHECK_EQ(tui_macro_play("m.gm"), GE_OK);
    CHECK_STR(panes[1].line, panes[0].line);
    CHECK_EQ(panes[1].cmd, CMD_EDIT_UNDO);
    CHECK_EQ(panes[1].arg.num, 7);
    CHECK(w->flags & TW_ZOOMED);
    CHECK_EQ(opens, 2);

    /* Keys the window takes for itself; more than one line of text. */
    CHECK_EQ(tui_macro_record("k.gm"), GE_OK);
    panes[1].eat = TUI_EV_KEY;
    tk_type(SK_BKSP);
    tk_type(SK_ENTER);
    tk_type('a');
    panes[1].eat = 0;
    for (opens = 0; opens < 65; opens++)
        tk_type('b');
    tui_macro_stop();
    CHECK(strncmp(slurp("k.gm"), "key \"Bksp\"\ntype \"\\nab", 20) == 0);
    CHECK(strstr(text, "b\"\ntype \"b") != NULL);
    panes[1].len = 0;
    panes[1].eat = TUI_EV_KEY;
    CHECK_EQ(tui_macro_play("k.gm"), GE_OK);
    CHECK_EQ(panes[1].last, 'b');
    CHECK(panes[1].len == 0);                   /* all taken as keys */
    tk_close();
}

static void see_bad(void)
{
    CHECK(dt_sees("bad.gm, line 4: it was not found"));
    CHECK(dt_sees("no.such command"));
}

static u16 boxes;

static void see_deep(void)
{
    boxes++;
    CHECK(dt_sees("self.gm, line 2: it is too large"));
}

static void see_name(void)
{
    CHECK(dt_sees("Name of the macro:"));
}

static void test_play(void)
{
    static const Step bad[] = { { 0, 0, see_bad }, { SK_ENTER, 0, 0 } };
    static const Step deep[] = { { 0, 0, see_deep }, { SK_ENTER, 0, 0 } };
    static const Step record[] = {
        { 0, 0, see_name }, { 'h', 0, 0 }, { 'e', 0, 0 }, { 'y', 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step cancel[] = { { 0, 0, see_name }, { SK_ESC, 0, 0 } };
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX];

    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_cmd_line("type \"nobody\""), GE_UNSUPPORTED);
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    CHECK_EQ(tui_macro_play("missing.gm"), GE_NOTFOUND);
    spit("bad.gm", "# a comment\n\n  type 42\nno.such command\nedit.cut\n");
    SCRIPT(bad);
    CHECK_EQ(tui_macro_play("bad.gm"), GE_NOTFOUND);
    CHECK_STR(panes[0].line, "42");
    CHECK_EQ(panes[0].cmd, 0);                  /* it stopped there */

    /* Through the commands: files in the settings directory. */
    SCRIPT(record);
    CHECK_EQ(tui_cmd(CMD_MACRO_RECORD, NULL), GE_OK);
    CHECK(tui_macro_recording());
    tk_type('!');
    CHECK_EQ(tui_cmd(CMD_MACRO_STOP, NULL), GE_OK);
    tui_update();
    CHECK(dt_sees("Recorded: hey") && !dt_sees("hey.gm"));
    CHECK(!tui_macro_recording());
    CHECK_EQ(os_dir_config(dir, sizeof dir), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, dir, "macros/hey.gm"), GE_OK);
    CHECK_STR(slurp(path), "type \"!\"\n");
    SCRIPT(record);
    CHECK_EQ(tui_cmd(CMD_MACRO_PLAY, NULL), GE_OK);
    CHECK_STR(panes[0].line, "42!!");
    /* Recorded as one command, with the name the user gave. */
    CHECK_EQ(tui_macro_record("p.gm"), GE_OK);
    SCRIPT(record);
    CHECK_EQ(tui_cmd(CMD_MACRO_PLAY, NULL), GE_OK);
    tui_macro_stop();
    CHECK_STR(slurp("p.gm"), "macro.play \"hey\"\n");
    SCRIPT(cancel);
    CHECK_EQ(tui_cmd(CMD_MACRO_PLAY, NULL), GE_CANCEL);
    SCRIPT(ok);
    CHECK_EQ(tui_cmd_line("macro.play nothere"), GE_NOTFOUND);
    SCRIPT(ok);
    CHECK_EQ(tui_cmd_line("macro.play \"../x\""), GE_RANGE);

    /* A macro that plays itself is stopped, with one message. */
    CHECK_EQ(os_path_join(path, sizeof path, dir, "macros/self.gm"), GE_OK);
    spit(path, "type s\nmacro.play self\n");
    SCRIPT(deep);
    CHECK_EQ(tui_cmd_line("macro.play self"), GE_TOOBIG);
    CHECK_EQ(boxes, 1);
    CHECK_STR(panes[0].line, "42!!!ssss");
    CHECK(tk_consistent());
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_links);
    GT_RUN(test_scroll);
    GT_RUN(test_context);
    GT_RUN(test_index);
    GT_RUN(test_wrap);
    GT_RUN(test_help_gold);
    GT_RUN(test_record);
    GT_RUN(test_play);
    tk_end();
    return GT_END();
}
