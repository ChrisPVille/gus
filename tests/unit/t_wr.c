/* t_wr.c -- Write: documents, windows, styles, menus, the status line. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"
#include "t_lockhelp.h"
#include "t_noted.h"

static const Step esc[] = { { SK_ESC, 0, 0 } };
static const Step enter[] = { { SK_ENTER, 0, 0 } };
static const Step yes[] = { { 'y', 0, 0 } };
static const Step no[] = { { 'n', 0, 0 } };

static void new_doc(const char *text)
{
    CHECK_EQ(app_new("write"), GE_OK);
    wt_drain();
    wt_type(text);
}

/* ---- files ---- */

static void test_save(void)
{
    static const Step name[] = {
        { SK_HOME, 0, 0 }, { SK_SHIFT | SK_END, 0, 0 }, { 'a', 0, 0 },
        { '.', 0, 0 }, { 'g', 0, 0 }, { 'w', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static char was[600];

    wt_open_mem();
    new_doc("Hello world\nSecond");
    CHECK_STR(tui_win_title(tui_win_active()), "Untitled 1");
    CHECK_STR(wt_text(), "Hello world/Second");
    CHECK_EQ(wt_cmd(CMD_PARA_STYLE, "h2"), GE_OK);
    CHECK(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED);
    ASKING(name, tui_cmd(CMD_FILE_SAVE, NULL));
    CHECK(gus_stricmp(tui_win_title(tui_win_active()), "a.gw") == 0);
    CHECK(!doc_modified(wt_win()->d->doc));
    CHECK(!(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED));
    CHECK(gus_strstr(wt_read("a.gw"), "@h2 Second\n", 0) != NULL);
    wt_type("!");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    gus_strlcpy(was, wt_text(), sizeof was);
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    CHECK(wr_docs == NULL);

    CHECK_EQ(app_open("a.gw"), GE_OK);
    CHECK_STR(wt_text(), was);
    CHECK_STR(wt_text(), "Hello world/Second!");
    /* The same file again is the same window. */
    CHECK_EQ(app_open("a.gw"), GE_OK);
    CHECK_EQ(tui_win_count(), 1);

    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "b.gw"), GE_OK);
    CHECK(wt_exists("b.gw"));
    CHECK(gus_stricmp(tui_win_title(tui_win_active()), "b.gw") == 0);
    CHECK(app_recent_count() >= 2);
    /* Not under a name of another format. */
    ASKING(enter, CHECK(wt_cmd(CMD_FILE_SAVEAS, "b.md") != GE_OK));
    CHECK(!wt_exists("b.md"));
    wt_close();
}

static void test_missing(void)
{
    wt_open_mem();
    ASKING(no, CHECK_EQ(app_open("none.gw"), GE_CANCEL));
    CHECK(wr_docs == NULL);
    ASKING(yes, CHECK_EQ(app_open("fresh.gw"), GE_OK));
    CHECK(gus_stricmp(tui_win_title(tui_win_active()), "fresh.gw") == 0);
    wt_type("x");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(wt_exists("fresh.gw"));
    wt_write("bad.gw", "%gus write 99\n@p x\n");
    ASKING(enter, CHECK_EQ(app_open("bad.gw"), GE_VERSION));
    wt_close();
}

/* Save, Don't save and Cancel. */
static void test_close(void)
{
    WrDoc *d;

    wt_open_mem();
    wt_write("c.gw", "%gus write 1\n@p one\n");
    CHECK_EQ(app_open("c.gw"), GE_OK);
    wt_type("A");
    d = wt_win()->d;
    ASKING(esc, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(wr_docs == d);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(wr_docs == NULL);
    CHECK(gus_strstr(wt_read("c.gw"), "@p one\n", 0) != NULL);
    /* Nothing is left to be restored. */
    CHECK_EQ(app_open("c.gw"), GE_OK);
    CHECK_STR(wt_text(), "one");
    CHECK(!doc_modified(wt_win()->d->doc));
    wt_type("A");
    ASKING(yes, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(wr_docs == NULL);
    CHECK(gus_strstr(wt_read("c.gw"), "@p Aone\n", 0) != NULL);

    /* An answer is forgotten when the user goes on. */
    new_doc("x");
    new_doc("y");
    {
        static const Step stay[] = { { 'n', 0, 0 }, { SK_ESC, 0, 0 } };

        ASKING(stay, tui_cmd(CMD_APP_QUIT, NULL));
    }
    CHECK(!tui_quitting());
    CHECK(wr_docs != NULL && wr_docs->next != NULL);
    {
        static const Step leave[] = { { 'n', 0, 0 }, { 'n', 0, 0 } };

        ASKING(leave, tui_cmd(CMD_APP_QUIT, NULL));
    }
    CHECK(tui_quitting());
    wt_close();
}

static void sees_holder(void)
{
    CHECK(dt_sees("Cannot save l.gw:"));
    CHECK(dt_sees("someone on elsewhere has it open"));
}

static void test_locked(void)
{
    static const Step holder[] = { { 0, 0, sees_holder }, { SK_ENTER, 0, 0 } };

    wt_open_mem();
    wt_write("l.gw", "%gus write 1\n@p text\n");
    other_lock("l.gw");
    SCRIPT(enter);
    CHECK_EQ(app_open("l.gw"), GE_OK);
    CHECK_EQ(tk_left, 0);
    wt_drain();
    CHECK(gus_strstr(tui_win_title(tui_win_active()), "(read only)", 0)
          != NULL);
    wt_type("no");
    CHECK_STR(wt_text(), "text");
    wt_pause();
    CHECK(tk_shows(24, " Read only"));
    CHECK(!(tui_cmd_state(CMD_EDIT_REPLACE) & TUI_CS_ENABLED));
    CHECK(!(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED));
    ASKING(holder, CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_PERM));
    CHECK(held("l.gw"));
    /* A copy of one's own can be changed. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "mine.gw"), GE_OK);
    wt_type("ok");
    CHECK_STR(wt_text(), "oktext");
    wt_close();
    CHECK(held("l.gw"));
    other_unlock("l.gw");
}

static void test_recovered(void)
{
    u8 op[40];
    Doc *doc;

    wt_open_mem();
    wt_write("r.gw", "%gus write 1\n@p text\n");
    CHECK_EQ(doc_open(&doc, &ed_doctype_write, "r.gw", 0, NULL), GE_OK);
    CHECK_EQ(doc_apply(doc, op, tx_op_insert(op, sizeof op, 0,
                       (const u8 *)"lost ", 5, 0), 0), GE_OK);
    doc_tick(doc, os_ticks() + 100000UL);
    doc_tick(doc, os_ticks() + 200000UL);
    doc_abandon(doc);
    ASKING(enter, CHECK_EQ(app_open("r.gw"), GE_OK));
    CHECK_STR(wt_text(), "lost text");
    CHECK(doc_modified(wt_win()->d->doc));
    wt_close();
}

/* Documents that were never saved; the second begins with a property that its
 * journal does not know. */
static void test_never_saved(void)
{
    static const char *const papers[] = { "a4", "letter" };
    char was[20];
    int i;

    wt_open_mem();
    gus_strlcpy(was, app_setting("paper", ""), sizeof was);
    for (i = 0; i < 2; i++) {
        app_setting_set("paper", papers[i]);
        CHECK_EQ(app_new("write"), GE_OK);
        wt_type("not yet\nsaved");
        wt_lost();
        CHECK_STR(wt_text(), "not yet/saved");
        CHECK_STR(i ? tx_prop_get(wt_win()->d->tx, "page") : "letter",
                  "letter");
        wt_type("!");
        CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "named.gw"), GE_OK);
        CHECK(!doc_modified(wt_win()->d->doc));
        CHECK(strstr(wt_read("named.gw"), "not yet") != NULL);
        wt_cmd(CMD_WINDOW_CLOSE, NULL);
        ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
        CHECK_EQ(doc_unsaved_list(NULL, 0), 0);
        os_remove("named.gw");
    }
    app_setting_set("paper", was);
    wt_close();
}

static void style_para(u32 para, const char *name)
{
    WrWin *w = wt_win();

    ed_goto(w->v, tx_para_pos(w->d->tx->text, para));
    CHECK_EQ(ed_set_style(w->v, tx_style_id(w->d->tx, name, 1)), GE_OK);
}

/* Name of a paragraph's style. */
static const char *para_style(u32 para)
{
    const TxDoc *tx = wt_win()->d->tx;
    const char *s = tx_style_name(tx, tx_para_attr(tx->text,
                        tx_para_pos(tx->text, para)) & TXP_STYLE);

    return s != NULL ? s : "(none)";
}

/* The journal has numbers for styles; recovery must find the names. */
static void test_recovered_styles(void)
{
    wt_open_mem();
    wt_write("rs.gw", "%gus write 1\n@p one\n@p two\n@aa three\n@p four\n");
    CHECK_EQ(app_open("rs.gw"), GE_OK);
    /* A name used for the first time since the last save. */
    style_para(0, "bb");
    wt_crash_copy("rs.gw", "rs1.gw");
    /* A save after which the file has the names in another order. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    style_para(1, "aa");
    style_para(3, "cc");
    wt_crash_copy("rs.gw", "rs2.gw");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);

    ASKING(enter, CHECK_EQ(app_open("rs1.gw"), GE_OK));
    CHECK_STR(para_style(0), "bb");
    CHECK_STR(para_style(2), "aa");
    /* And a crash after that recovery. */
    style_para(3, "dd");
    wt_crash_copy("rs1.gw", "rs3.gw");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK_STR(wt_read("rs1.gw") + 13,
              "%rev 2\n@bb one\n@p two\n@aa three\n@dd four\n");
    ASKING(enter, CHECK_EQ(app_open("rs2.gw"), GE_OK));
    CHECK_STR(para_style(0), "bb");
    CHECK_STR(para_style(1), "aa");
    CHECK_STR(para_style(2), "aa");
    CHECK_STR(para_style(3), "cc");
    ASKING(enter, CHECK_EQ(app_open("rs3.gw"), GE_OK));
    CHECK_STR(para_style(0), "bb");
    CHECK_STR(para_style(2), "aa");
    CHECK_STR(para_style(3), "dd");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(gus_strstr(wt_read("rs3.gw"), "@dd four", 0) != NULL);
    wt_close();
}

static void test_import(void)
{
    wt_open_mem();
    wt_write("n.md", "# Title\n\nSome *slanted* text\nhere\n\n- one\n");
    CHECK_EQ(app_open("n.md"), GE_OK);
    CHECK_STR(wt_text(), "Title/Some slanted text here/one");
    CHECK(gus_strstr(tui_win_title(tui_win_active()), "Untitled", 0)
          != NULL);
    CHECK(gus_stricmp(os_path_base(wt_win()->d->source), "n.md") == 0);
    /* Save offers a .gw file and leaves the source alone. */
    ASKING(enter, tui_cmd(CMD_FILE_SAVE, NULL));
    CHECK(wt_exists("n.gw"));
    CHECK(gus_strstr(wt_read("n.md"), "# Title", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "out.md"), GE_OK);
    CHECK(noted("Saved out.md"));
    CHECK(gus_strstr(wt_read("out.md"), "# Title", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "out.txt"), GE_OK);
    CHECK(gus_strstr(wt_read("out.txt"), "Some slanted text here", 0)
          != NULL);

    wt_write("n.txt", "one\ntwo\n\nthree\n");
    CHECK_EQ(app_open("n.txt"), GE_OK);
    CHECK_STR(wt_text(), "one two/three");
    ASKING(enter, CHECK_EQ(wr_import("gone.txt", 1), GE_NOTFOUND));
    wt_close();
}

/* A document that does not fit is refused with a message. */
static void test_nomem(void)
{
    static const char line[] =
        "@p A paragraph with some text in it, to fill the memory.\n";
    MemH h[200];
    int n = 0, i;
    OsFile f;

    f = os_open("big.gw", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, "%gus write 1\n", 13);
    for (i = 0; i < 700; i++)
        os_write(f, line, sizeof line - 1);
    os_close(f);
    wt_open_mem();
    while (n < 200 && mem_avail() > 45000UL &&
           (h[n] = mem_alloc(4000)) != 0)
        n++;
    ASKING(enter, CHECK_EQ(app_open("big.gw"), GE_NOMEM));
    CHECK(wr_docs == NULL);
    while (n > 0)
        mem_free(h[--n]);
    CHECK_EQ(app_open("big.gw"), GE_OK);
    wt_close();
}

/* ---- windows ---- */

static void test_windows(void)
{
    WrWin *a, *b;

    wt_open_mem();
    new_doc("shared");
    a = wt_win();
    CHECK_EQ(wt_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    b = wt_win();
    CHECK(a != b && a->d == b->d);
    CHECK(tk_shows(24, "New view of Untitled 1: a change shows in both"));
    CHECK_STR(tui_win_title(a->win), "Untitled 1:1");
    CHECK_STR(tui_win_title(b->win), "Untitled 1:2");
    CHECK_EQ(ed_pos(b->v), 6);
    wt_type("!");
    CHECK_EQ(ed_pos(a->v), 6);
    new_doc("other");
    CHECK_STR(tui_win_title(tui_win_active()), "Untitled 2");
    tui_win_activate(b->win);
    /* Only the last window asks. */
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    CHECK_EQ(a->d->views, 1);
    CHECK_STR(tui_win_title(a->win), "Untitled 1");
    tui_win_activate(a->win);
    CHECK_STR(wt_text(), "shared!");
    /* One more than a document can have. */
    while (a->d->views < 7)
        CHECK_EQ(wt_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    ASKING(enter, CHECK(wt_cmd(CMD_VIEW_NEWWINDOW, NULL) != GE_OK));
    CHECK_EQ(a->d->views, 7);
    CHECK(tk_consistent());
    wt_close();
}

/* ---- styles, menus, the status line ---- */

static u16 style_at_cursor(void)
{
    EdInfo in;

    ed_info(wt_win()->v, &in);
    return (u16)(in.pattr & TXP_STYLE);
}

static void test_styles(void)
{
    static const Step pick[] = {
        { SK_HOME, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }
    };

    wt_open_mem();
    new_doc("one\ntwo\nthree");
    CHECK_EQ(wt_cmd(CMD_PARA_STYLE, "li"), GE_OK);
    CHECK_EQ(style_at_cursor(), TXS_LI);
    tk_type(SK_ALT | '\'');
    CHECK_EQ(style_at_cursor(), TXS_LI2);
    wt_cmd(CMD_PARA_DEMOTE, NULL);
    wt_cmd(CMD_PARA_DEMOTE, NULL);
    CHECK_EQ(style_at_cursor(), TXS_LI3);
    tk_type(SK_ALT | ';');
    CHECK_EQ(style_at_cursor(), TXS_LI2);
    /* So do Tab and Shift+Tab, but only in front of the text. */
    wt_cmd(CMD_EDIT_HOME, NULL);
    tk_type(SK_TAB);
    CHECK_EQ(style_at_cursor(), TXS_LI3);
    tk_type(SK_SHIFT | SK_TAB);
    CHECK_EQ(style_at_cursor(), TXS_LI2);
    CHECK_STR(wt_text(), "one/two/three");
    wt_cmd(CMD_EDIT_END, NULL);
    tk_type(SK_TAB);
    CHECK_EQ(style_at_cursor(), TXS_LI2);
    CHECK_STR(wt_text(), "one/two/three\t");
    tk_type(SK_BKSP);
    /* All paragraphs selected, one undo step; others are left alone. */
    wt_cmd(CMD_EDIT_TOP, NULL);
    wt_cmd(CMD_PARA_STYLE, "h1");
    wt_cmd(CMD_EDIT_SELECTALL, NULL);
    wt_cmd(CMD_PARA_DEMOTE, NULL);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, 0) & TXP_STYLE, TXS_H2);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, 4) & TXP_STYLE, TXS_P);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, 9) & TXP_STYLE, TXS_LI3);
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, 0) & TXP_STYLE, TXS_H1);
    CHECK_EQ(tx_para_attr(wt_win()->d->tx->text, 9) & TXP_STYLE, TXS_LI2);

    wt_cmd(CMD_EDIT_BOTTOM, NULL);
    ASKING(pick, tui_cmd(CMD_PARA_PICK, NULL));
    CHECK_EQ(style_at_cursor(), TXS_H1);
    CHECK_EQ(wt_cmd(CMD_PARA_CENTER, NULL), GE_OK);
    CHECK(tui_cmd_state(CMD_PARA_CENTER) & TUI_CS_CHECKED);
    CHECK(!(tui_cmd_state(CMD_TEXT_BOLD) & TUI_CS_CHECKED));
    wt_cmd(CMD_TEXT_BOLD, NULL);
    CHECK(tui_cmd_state(CMD_TEXT_BOLD) & TUI_CS_CHECKED);
    wt_close();
}

/* Styles that only the sheet knows are offered too. */
static void test_sheet_styles(void)
{
    int i, found = 0;
    const char *s;

    wt_write("s.gss", "%gus style 1\n@byline font=times size=11\n");
    wt_write("s.gw", "%gus write 1\n%style s.gss\n@p text\n");
    wt_open_mem();
    CHECK_EQ(app_open("s.gw"), GE_OK);
    for (i = 0; (s = wr_style_name(wt_win()->d, i)) != NULL; i++)
        found |= strcmp(s, "byline") == 0;
    CHECK(found);
    wt_close();
}

static void test_status(void)
{
    wt_open_mem();
    new_doc("Hello");
    wt_pause();
    CHECK(tk_shows(24, "Pg   1 Par   1 Ln  1 Col 6        Body                 INS Changed"));
    /* While a macro is recorded it says so, in the place of INS (UX2-012). */
    CHECK_EQ(tui_cmd_line("macro.record rec"), GE_OK);
    tui_update();
    CHECK(tk_shows(24, "Recording: "));
    tui_status_msg("");
    wt_pause();
    CHECK(tk_shows(24, "Body                 REC Changed"));
    CHECK_EQ(tui_cmd_line("macro.stop"), GE_OK);
    tui_update();
    CHECK(tk_shows(24, "Recorded: rec"));
    tui_status_msg("");
    wt_pause();
    CHECK(tk_shows(24, "Body                 INS Changed"));
    /* Typing leaves it alone until there is a pause. */
    tk_key('!');
    while (tui_step(0))
        ;
    CHECK(tk_shows(24, "Col 6 "));
    wt_pause();
    CHECK(tk_shows(24, "Col 7 "));
    /* A movement shows at once. */
    tk_type(SK_LEFT);
    wt_drain();
    CHECK(tk_shows(24, "Col 6 "));
    tk_type(SK_INS);
    wt_drain();
    CHECK(tk_shows(24, "OVR"));
    /* No idle work is left. */
    wt_pause();
    CHECK_EQ(wr_idle(NULL), 0);
    CHECK_EQ(tui_win_class(wt_win()->win)->idle(wt_win()->win), 0);
    /* It goes with the window. */
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK(!tk_shows(24, "OVR"));
    wt_close();
}

/* Idle work as there is between two keys: no pause. */
static void some_idle(void)
{
    int i;

    for (i = 0; i < 60; i++)
        (void)tui_step(0);
}

/* Undo and redo are no typing: place, style and whether the document is as it was
 * saved show at once, and a message makes room for them. */
static void test_status_undo(void)
{
    wt_write("u.gw", "%gus write 1\n@li one\n@p two\n");
    wt_open_mem();
    CHECK_EQ(app_open("u.gw"), GE_OK);
    wt_type("Hello ");
    wt_pause();
    CHECK(tk_shows(24, "Par   1 Ln  1 Col 7        Bullet               INS Changed"));
    ed_goto(wt_win()->v, tx_len(wt_win()->d->tx->text) - 1);
    tui_status_msg("Something");
    wt_drain();
    tk_key(SK_CTRL | 'Z');
    some_idle();
    CHECK(tk_shows(24, "Par   1 Ln  1 Col 1        Bullet               INS Saved"));
    tk_key(SK_CTRL | 'Y');
    some_idle();
    CHECK(tk_shows(24, "Par   1 Ln  1 Col 7        Bullet               INS Changed"));
    tk_key(SK_CTRL | 'Z');
    wt_close();
}

/* The fields for a selection, docs/phase2a/lastline.md. */
static void sel(u32 from, u32 to, const char *want)
{
    ed_select(wt_win()->v, from, to);
    wt_drain();
    if (!tk_shows(24, want))
        printf("%lu-%lu: %s\n", (unsigned long)from, (unsigned long)to,
               tk_row(24));
    CHECK(tk_shows(24, want));
}

static void at(u32 pos, const char *want)
{
    sel(pos, pos, want);
}

/* Cell x of the line "one bold ...". */
static const ScrCell *one(int x)
{
    int y = 0, at;

    while (strstr(tk_row(y), "one bold") == NULL)
        y++;
    at = (int)(strstr(tk_row(y), "one bold") - tk_row(y));
    return scr_cell(at + x, y);
}

static void test_fields(void)
{
    char buf[12];
    int i;

    wt_write("f.gw", "%gus write 1\n@h2 Heading\n@p one \\b{bold} "
             "\\b{\\i{\\u{\\m{\\s{\\sup{all}}}}}} \\sub{2}\n@p\n"
             "@quote said\\fn{who}\n@li2 point\n");
    wt_open_mem();
    CHECK_EQ(app_open("f.gw"), GE_OK);
    wt_pause();
    CHECK_STR(wt_text(), "Heading/one bold all 2//saidwho/point");
    /* Letters: what a typed letter will get. */
    at(3, "Par   1 Ln  1 Col 4        Heading 2            INS Saved");
    at(9, "Par   2 Ln  1 Col 2        Body                 INS Saved");
    at(14, "Col 7        Body       b         INS Saved");
    at(19, "Col 12       Body       biutx su  INS Saved");
    at(22, "Col 15       Body       ss        INS Saved");
    at(28, "Quotation ");
    at(29, "Footnote ");
    at(33, "Bullet 2 ");
    CHECK(tk_consistent());
    /* A selection: the last character, not the place behind it. */
    sel(12, 14, "Ln  1 Col 5-6      Body       b         INS");
    sel(14, 12, "Ln  1 Col 5-6      Body       b         INS");
    sel(12, 13, "Ln  1 Col 5-5      Body");
    sel(2, 12, "  Par 1-2 Ln 1-1 Col 3-4            Heading 2  ");
    CHECK(tk_consistent());
    /* The cell of the cursor has a look of its own, at either end. */
    sel(12, 14, "Col 5-6");
    CHECK_EQ(one(6)->color, SCR_ATTR_COLOR(tui_attr(TR_TEXT_HEAD)));
    CHECK_EQ(one(6)->mono, SCR_BOLD | SCR_UNDER);
    sel(14, 12, "Col 5-6");
    CHECK_EQ(one(4)->mono, SCR_BOLD | SCR_UNDER);
    CHECK_EQ(one(5)->mono & SCR_REVERSE, SCR_REVERSE);
    CHECK(one(6)->mono != (SCR_BOLD | SCR_UNDER));
    at(13, "Col 6 ");
    CHECK(one(4)->mono != (SCR_BOLD | SCR_UNDER));
    CHECK(tk_consistent());
    /* Modes. */
    wt_cmd(CMD_SUG_MODE, NULL);
    tui_status_msg("");
    wt_drain();
    CHECK(tk_shows(24, "SUG Saved"));
    wt_cmd(CMD_EDIT_OVERTYPE, NULL);
    wt_drain();
    CHECK(tk_shows(24, "S+O Saved"));
    wt_cmd(CMD_EDIT_OVERTYPE, NULL);
    wt_cmd(CMD_SUG_MODE, NULL);
    /* Every letter for itself. */
    for (i = 0; i < 9; i++) {
        static const u16 bit[9] = {
            0, TXA_BOLD, TXA_ITALIC, TXA_UNDER, TXA_MONO, TXA_STRIKE,
            TXA_SUPER, TXA_SUB, TXA_BOLD | TXA_SUB
        };
        static const char *const want[9] = {
            "", "b", "i", "u", "t", "x", "su", "ss", "b ss"
        };

        ed_letters(bit[i], buf);
        CHECK_STR(buf, want[i]);
    }
    wt_close();
}

/* Where the last line of the text begins on the screen: "x [b]y" is given as
 * it looks, with the letters of the tags. */
static int row_of(const char *s)
{
    int y;

    for (y = 0; y < 24; y++)
        if (strstr(tk_row(y), s) != NULL)
            return y;
    printf("not on the screen: %s\n", s);
    CHECK(0);
    return 0;
}

static u32 slow_clock(void)
{
    static u32 at;

    return at += 1000;          /* no two clicks are a double click */
}

/* Show Marks: tags are cells of the line, and nothing of the document. */
static void test_marks(void)
{
    const ScrAttr tag = tui_attr(TR_TEXT_TAG);
    static const char doc[] = "%gus write 1\n@p a \\b{bold} word\n"
        "@p \\i{all}\n@p H\\sub{2}O \\b{b\\i{c}}\n";
    char before[300];
    EdView *v;
    int x0, y, i;
    u32 pos;

    wt_write("m.gw", doc);
    wt_open_mem();
    CHECK_EQ(app_open("m.gw"), GE_OK);
    v = wt_win()->v;
    gus_strlcpy(before, wt_read("m.gw"), sizeof before);
    CHECK_EQ(wt_cmd(CMD_VIEW_MARKS, NULL), GE_OK);
    wt_pause();
    y = row_of("a bbold/ word");
    (void)row_of("iall");
    (void)row_of("Hss2/O bbbic");
    x0 = (int)(strstr(tk_row(y), "a bbold/") - tk_row(y));
    CHECK_EQ(scr_cell(x0 + 2, y)->color, SCR_ATTR_COLOR(tag));
    CHECK_EQ(scr_cell(x0 + 2, y)->mono, SCR_REVERSE);
    CHECK(scr_cell(x0 + 3, y)->mono != SCR_REVERSE);
    CHECK_EQ(scr_cell(x0 + 7, y)->mono, SCR_REVERSE);
    /* The cursor goes from character to character, in front of the tags, and
     * Col counts characters. */
    ed_goto(v, 0);
    for (i = 0; i <= 11; i++) {
        static const u8 cell[12] = {
            0, 1, 2, 4, 5, 6, 7, 9, 10, 11, 12, 13
        };
        char col[12];

        wt_drain();
        CHECK_EQ(v->cx, cell[i]);
        gus_fmt(col, sizeof col, "Col %d ", i + 1);
        CHECK(tk_shows(24, col));
        tk_type(SK_RIGHT);
    }
    /* A line that begins with a tag: behind it. */
    ed_goto(v, 12);
    CHECK_EQ(v->cx, 1);
    /* A click on a tag goes to what is behind it. */
    tui_press_clock = slow_clock;
    for (i = 0; i < 9; i++) {
        static const u8 want[9] = { 0, 1, 2, 2, 3, 4, 5, 6, 6 };

        tk_mouse(SM_PRESS, 1, x0 + i, y);
        tk_mouse(SM_RELEASE, 1, x0 + i, y);
        wt_drain();
        CHECK_EQ(ed_pos(v), want[i]);
    }
    tui_press_clock = os_ticks;
    /* A letter typed at the end of the word is in front of the tag, one behind
     * it makes none; plain in the middle is a tag each. */
    ed_goto(v, 6);
    wt_type("er");
    (void)row_of("a bbolder/ word");
    ed_goto(v, 4);
    wt_cmd(CMD_TEXT_BOLD, NULL);
    wt_type("x");
    (void)row_of("a bbo/xblder/ word");
    wt_cmd(CMD_EDIT_UNDO, NULL);
    wt_cmd(CMD_EDIT_UNDO, NULL);
    ed_select(v, 2, 6);
    wt_cmd(CMD_TEXT_BOLD, NULL);
    wt_drain();
    (void)row_of("a bold word");
    wt_cmd(CMD_EDIT_UNDO, NULL);
    wt_drain();
    (void)row_of("a bbold/ word");
    CHECK(tk_consistent());
    CHECK(ed_rows_check(v));
    /* Nothing of it is in the document. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    wt_pause();
    CHECK_STR(strstr(wt_read("m.gw"), "@p"), strstr(before, "@p"));
    /* Lines: a run that goes on has its tag again, and no line is too long. */
    wt_cmd(CMD_EDIT_BOTTOM, NULL);
    wt_type("\n");
    wt_cmd(CMD_TEXT_PLAIN, NULL);
    wt_cmd(CMD_TEXT_UNDER, NULL);
    for (i = 0; i < 20; i++)
        wt_type("words ");
    wt_drain();
    (void)row_of("uwords words words words words words words words words words "
                 "words words");
    (void)row_of("uwords words words words words words words words");
    CHECK(ed_rows_check(v));
    pos = ed_pos(v);
    wt_cmd(CMD_VIEW_MARKS, NULL);
    wt_drain();
    CHECK_EQ(ed_pos(v), pos);
    (void)row_of("a bold word");
    CHECK(tk_consistent());
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* The cursor is off the screen: the fields go on telling its place. */
static void test_fields_away(void)
{
    char was[100];
    int i;

    wt_open_mem();
    new_doc("first ");
    for (i = 0; i < 60; i++)
        wt_type("words that fill more than one line of the screen ");
    for (i = 0; i < 40; i++)
        wt_type("\rmore");
    ed_goto(wt_win()->v, 200);
    wt_pause();
    CHECK(tk_shows(24, "Par   1 Ln  3 Col "));
    gus_strlcpy(was, tk_row(24), sizeof was);
    ed_scroll(wt_win()->v, 30);
    tui_update();
    wt_win()->due = 1;
    wt_pause();
    CHECK(!dt_sees("first words"));
    CHECK_STR(tk_row(24), was);
    wt_close();
}

static void test_describe(void)
{
    char buf[80];

    wt_write("d.gw", "%gus write 1\n%title Bridges\n@p text\n");
    CHECK_EQ(write_module.describe("d.gw", buf, sizeof buf), GE_OK);
    CHECK_STR(buf, "Write document, 36 bytes, \"Bridges\"");
    wt_write("d.txt", "text");
    CHECK_EQ(write_module.describe("d.txt", buf, sizeof buf), GE_OK);
    CHECK_STR(buf, "Plain text, 4 bytes");
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_save);
    GT_RUN(test_missing);
    GT_RUN(test_close);
    GT_RUN(test_locked);
    GT_RUN(test_recovered);
    GT_RUN(test_never_saved);
    GT_RUN(test_recovered_styles);
    GT_RUN(test_import);
    GT_RUN(test_nomem);
    GT_RUN(test_windows);
    GT_RUN(test_styles);
    GT_RUN(test_sheet_styles);
    GT_RUN(test_status);
    GT_RUN(test_status_undo);
    GT_RUN(test_fields);
    GT_RUN(test_marks);
    GT_RUN(test_fields_away);
    GT_RUN(test_describe);
    tk_end();
    return GT_END();
}
