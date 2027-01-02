/* t_notes.c -- the window of Notes: making, choosing, changing and leaving
 * notes, tags, filter, links, outline, export, what a crash leaves. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"
#include "t_noted.h"

static void set_up(void)
{
    tn_clear();
    tn_note("a.gw", "%gus write 1\n%tags red\n@h1 Apple\n"
            "@p see [[Cherry]] now\n");
    tn_note("b.gw", "%gus write 1\n@h1 Banana\n@p yellow\n");
    tn_note("c.gw", "%gus write 1\n@h1 Cherry\n@p small\n");
}

/* The number of files in the trash whose name begins like that. */
static int in_trash(const char *start)
{
    char dir[GUS_PATH_MAX], data[GUS_PATH_MAX];
    OsDir d;
    OsDirEnt e;
    int count = 0;

    os_dir_data(data, sizeof data);
    os_path_join(dir, sizeof dir, data, "trash");
    if (os_opendir(&d, dir) != GE_OK)
        return 0;
    while (os_readdir_quick(&d, &e) == GE_OK)
        count += gus_strnicmp(e.name, start, (u16)strlen(start)) == 0;
    os_closedir(&d);
    return count;
}

/* ---- browsing ---- */

static void test_browse(void)
{
    set_up();
    tn_open(0);
    CHECK(dt_sees("general (3)"));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry");
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now/");
    CHECK(dt_sees("Tags: red"));
    CHECK_EQ(nt_now->write, 0);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_text(), "Banana/yellow/");
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    CHECK_STR(tn_text(), "Cherry/small/");
    CHECK(dt_sees("Linked from: Apple"));
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_sel(), "Cherry");
    CHECK(tk_consistent());
    /* Nothing was written. */
    CHECK_STR(tn_read(tn_path("c.gw")), "%gus write 1\n@h1 Cherry\n@p small\n");
    /* The list can go; the text gets the whole width. */
    tn_cmd(CMD_NOTES_LIST, NULL);
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK(!dt_sees("Banana"));
    CHECK(tk_consistent());
    tn_cmd(CMD_NOTES_OTHER, NULL);
    CHECK(dt_sees("Banana"));
    tk_resize(60, 20);
    tn_settle();
    CHECK(tk_consistent());
    tk_resize(30, 8);
    tn_settle();
    CHECK(tk_consistent());
    tn_close();
}

static void test_edit(void)
{
    int i;

    set_up();
    tn_open(0);
    tk_type(SK_ENTER);
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK_EQ(nt_now->write, 1);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_type(" and then");
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now and then/");
    CHECK_EQ(doc_modified(nt_now->doc), 1);
    CHECK(!tn_has("a.gw", "then"));
    /* Undo, and again. */
    tn_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now/");
    CHECK(dt_sees("INS Saved"));
    tn_cmd(CMD_EDIT_REDO, NULL);
    CHECK(dt_sees("INS Changed"));
    tk_key(SK_CTRL | 'Z');              /* the last line does not wait */
    for (i = 0; i < 60; i++)
        (void)tui_step(0);
    CHECK(dt_sees("INS Saved"));
    tn_cmd(CMD_EDIT_REDO, NULL);
    /* Going back to the list does not leave the note, another one does. */
    tn_cmd(CMD_NOTES_OTHER, NULL);
    CHECK_EQ(nt_now->focus, NT_LIST);
    CHECK_EQ(doc_modified(nt_now->doc), 1);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_sel(), "Banana");
    CHECK_STR(tn_text(), "Banana/yellow/");
    CHECK(tn_has("a.gw", "now and then"));
    CHECK(tn_has("a.gw", "%tags red"));
    /* The first line is the title. */
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_TOP, NULL);
    tn_type("Big ");
    tn_cmd(CMD_FILE_SAVE, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Big Banana/Cherry");
    CHECK(dt_sees("Big Banana"));
    CHECK(tk_consistent());
    /* Closing the window saves, too. */
    tn_type("My ");
    tn_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(nt_now == NULL);
    CHECK(tn_has("b.gw", "Big My Banana"));
    /* And so does the end of the session. */
    CHECK_EQ(app_new("notes"), GE_OK);
    tn_settle();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("X");
    tui_cmd(CMD_APP_QUIT, NULL);
    CHECK(tn_has("a.gw", "XApple"));
    tn_close();
}

static void test_new(void)
{
    static const Step title[] = {
        { 'D', 0, 0 }, { 'a', 0, 0 }, { 't', 0, 0 }, { 'e', 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step esc[] = { { SK_ESC, 0, 0 } };
    static const Step yes[] = { { 'y', 0, 0 } };
    static const Step no[] = { { 'n', 0, 0 } };

    set_up();
    tn_open(0);
    ASKING(esc, tn_cmd(CMD_NOTES_NEW, NULL));
    CHECK_EQ(nt_now->book.n, 3);
    ASKING(title, tn_cmd(CMD_NOTES_NEW, NULL));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry/Date");
    CHECK_STR(tn_sel(), "Date");
    CHECK_EQ(nt_now->focus, NT_EDIT);
    tn_type("brown\nsweet");
    CHECK_STR(tn_text(), "Date/brown/sweet/");
    tn_cmd(CMD_NOTES_OTHER, NULL);
    tn_cmd(CMD_EDIT_TOP, NULL);
    CHECK(tn_has("date.gw", "sweet"));
    /* Delete: the first is refused by the user. */
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    ASKING(no, tn_cmd(CMD_NOTES_DELETE, NULL));
    CHECK_EQ(nt_now->book.n, 4);
    ASKING(yes, tn_cmd(CMD_NOTES_DELETE, NULL));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry");
    CHECK_STR(tn_sel(), "Cherry");
    CHECK_STR(tn_text(), "Cherry/small/");
    CHECK_EQ(in_trash("date"), 1);
    CHECK(!tn_has("date.gw", "sweet"));
    /* Changes not saved yet go along. */
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("Sour ");
    ASKING(yes, tn_cmd(CMD_NOTES_DELETE, NULL));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana");
    ASKING(yes, tn_cmd(CMD_NOTES_DELETE, NULL));
    ASKING(yes, tn_cmd(CMD_NOTES_DELETE, NULL));
    CHECK_EQ(nt_now->book.n, 0);
    CHECK(dt_sees("No notes yet"));
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_NOTES_PIN, NULL);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_EQ(nt_now->focus, NT_LIST);
    CHECK(tk_consistent());
    tn_close();
}

static void test_props(void)
{
    static const Step tags[] = {
        { SK_END, 0, 0 }, { ' ', 0, 0 }, { '#', 0, 0 }, { 'b', 0, 0 },
        { 'l', 0, 0 }, { 'u', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step yes[] = { { 'y', 0, 0 } };

    set_up();
    tn_open(0);
    ASKING(tags, tn_cmd(CMD_NOTES_TAGS, NULL));
    CHECK(tn_has("a.gw", "%tags red blu"));
    CHECK(dt_sees("Tags: red blu"));
    tn_cmd(CMD_NOTES_TAGS, "");
    CHECK(!tn_has("a.gw", "%tags"));
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_cmd(CMD_NOTES_PIN, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Cherry/Apple/Banana");
    CHECK_STR(tn_sel(), "Cherry");
    CHECK(dt_sees("*Cherry"));
    CHECK(tn_has("c.gw", "%pin 1"));
    tn_cmd(CMD_NOTES_PIN, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry");
    /* A new title, also in the note that links to it. */
    ASKING(yes, tn_cmd(CMD_NOTES_RENAME, "Wild Cherry"));
    CHECK(tn_has("c.gw", "@h1 Wild Cherry"));
    CHECK(tn_has("a.gw", "see [[Wild Cherry]] now"));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Wild Cherry");
    CHECK(dt_sees("Linked from: Apple"));
    CHECK_EQ(nt_now->book.dirty, 0);
    CHECK(tk_consistent());
    tn_close();
}

static void test_filter(void)
{
    set_up();
    tn_open(0);
    tn_type("an");
    CHECK(dt_sees("Find: an_"));
    CHECK_STR(tn_titles(&nt_now->book), "Banana");
    CHECK_STR(tn_text(), "Banana/yellow/");
    tn_type("x");
    CHECK(dt_sees("No such note"));
    tk_type(SK_BKSP);
    tui_no_char(0x141);                 /* a letter that GUS has not */
    tn_settle();
    CHECK(dt_sees("No such note"));
    tk_type(SK_BKSP);
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Banana");
    tk_type(SK_BKSP);
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana");
    /* Ctrl+U has no meaning here; Ctrl+A shows all, as in Cards and Plan. */
    CHECK(dt_sees("Ctrl+A Show all"));
    tk_type(SK_CTRL | 'U');
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana");
    tk_type(SK_CTRL | 'A');
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry");
    CHECK(!dt_sees("Show all") && dt_sees("Type to find"));
    CHECK_STR(tn_sel(), "Banana");
    tn_type("an");
    CHECK_STR(tn_titles(&nt_now->book), "Banana");
    tk_type(SK_ESC);
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry");
    /* Enter comes before the filter has looked at the notes. */
    nt_filter(&nt_now->book, "ch");
    CHECK_EQ(nt_command(nt_now, CMD_NOTES_SELECT, NULL), GE_OK);
    CHECK(strncmp(tn_text(), "Cherry/", 7) == 0);   /* typing goes there */
    tn_settle();
    CHECK_STR(tn_sel(), "Cherry");
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK(strncmp(tn_text(), "Cherry/", 7) == 0);
    CHECK(tk_consistent());
    tn_close();
}

/* Save says what, and the wheel moves the view of the note (UX2-094, UX2-141). */
static void test_wheel(void)
{
    u32 pos;
    int i;

    tn_clear();
    tn_note("a.gw", "%gus write 1\n@h1 Tank quotes\n@p one\n@p two\n@p three\n"
            "@p four\n@p five\n");
    tn_open(0);
    CHECK_EQ(tn_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(dt_sees("Saved Tank quotes"));
    CHECK(!dt_sees("%s"));
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    for (i = 0; i < 30; i++)
        tn_type("x\n");
    pos = ed_pos(nt_now->v);
    CHECK(!dt_sees("three"));
    for (i = 0; i < 12; i++)
        tk_mouse(SM_WHEEL_UP, 0, 50, 8);
    tn_settle();
    CHECK(dt_sees("three"));
    CHECK_EQ(ed_pos(nt_now->v), pos);
    tn_close();
}

/* A click selects a note, a double click goes into it (OWN-03). */
static void test_clicks(void)
{
    set_up();
    tn_open(0);
    dt_click("Apple");                  /* selected already */
    CHECK_EQ(nt_now->focus, NT_LIST);
    dt_click("Banana");
    tn_settle();
    CHECK_STR(tn_sel(), "Banana");
    CHECK_EQ(nt_now->focus, NT_LIST);
    dt_click("Banana");
    tn_settle();
    CHECK_EQ(nt_now->focus, NT_EDIT);
    tn_close();
}

/* Notes whose text has the words come behind those whose title has them. */
static void test_texts(void)
{
    set_up();
    tn_note("d.gw", "%gus write 1\n%tags red\n@h1 Damson\n@p yellow cherry\n");
    tn_open(0);
    tn_type("cherry");
    CHECK_STR(tn_titles(&nt_now->book), "Cherry/Apple/Damson");
    CHECK_STR(tn_sel(), "Cherry");
    /* They stay when the list changes: here the third one is changed. */
    tk_type(SK_DOWN);
    tk_type(SK_DOWN);
    tn_settle();
    CHECK_STR(tn_sel(), "Damson");
    tn_cmd(CMD_NOTES_PIN, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Cherry/Damson/Apple");
    CHECK_STR(tn_sel(), "Damson");
    /* A tag must be there all the same. */
    nt_filter(&nt_now->book, "#red yellow");
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "Damson");
    /* One letter is in every text. */
    nt_filter(&nt_now->book, "w");
    tn_settle();
    CHECK_STR(tn_titles(&nt_now->book), "");
    CHECK(nt_now->seek == NULL);
    /* Enter at once finds what idle time would have. */
    nt_filter(&nt_now->book, "smal");
    nt_command(nt_now, CMD_NOTES_SELECT, NULL);
    tn_settle();
    CHECK_STR(tn_sel(), "Cherry");
    CHECK_EQ(nt_now->focus, NT_EDIT);
    /* Another notebook or another word ends the search. */
    nt_focus(nt_now, NT_LIST);
    nt_filter(&nt_now->book, "yellow");
    CHECK_EQ(nt_texts_slice(nt_now, 1), 1);
    CHECK(nt_now->seek != NULL);
    tn_cmd(CMD_NOTES_UNFILTER, NULL);
    CHECK(nt_now->seek == NULL);
    CHECK_EQ(nt_rows(&nt_now->book), 4);
    CHECK(tk_consistent());
    tn_type("b");
    tk_type(SK_BKSP);
    tn_settle();
    CHECK(tk_consistent());
    tn_close();
}

/* No note: Enter looks for the words in all files. */
static void test_none(void)
{
    set_up();
    tn_open(0);
    tn_type("plum");
    CHECK(dt_sees("No such note"));
    CHECK(dt_sees("Enter: Find in Files"));
    tk_type(SK_ENTER);
    tn_settle();
    CHECK(tui_win_active() != nt_now->win);
    CHECK(dt_sees("plum"));
    CHECK(tk_consistent());
    tn_close();
}

/* A new note is for writing: the outline of the last one is left. */
static void test_new_outline(void)
{
    set_up();
    tn_open(0);
    tn_cmd(CMD_NOTES_OUTLINE, NULL);
    CHECK_EQ(nt_now->focus, NT_OUTLINE);
    tn_cmd(CMD_NOTES_NEW, "Damson");
    CHECK_EQ(nt_now->focus, NT_EDIT);
    tn_type("dark blue");
    CHECK_STR(tn_text(), "Damson/dark blue/");
    CHECK(dt_sees("dark blue"));
    CHECK(tk_consistent());
    tn_close();
}

static void test_links(void)
{
    static const Step yes[] = { { 'y', 0, 0 } };
    static const Step first[] = { { SK_ENTER, 0, 0 } };

    set_up();
    tn_open(0);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    CHECK(tn_cmd(CMD_NOTES_FOLLOW, NULL) != GE_OK);    /* behind it */
    tn_cmd(CMD_EDIT_HOME, NULL);
    CHECK_EQ(tn_cmd(CMD_NOTES_FOLLOW, NULL), GE_OK);
    CHECK_STR(tn_text(), "Cherry/small/");
    CHECK_EQ(nt_now->focus, NT_EDIT);
    /* One to a note that is not there makes it. */
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_type(" [[Plum]]");
    tn_cmd(CMD_EDIT_LEFT, NULL);
    ASKING(yes, tn_cmd(CMD_NOTES_FOLLOW, NULL));
    CHECK_STR(tn_sel(), "Plum");
    CHECK_STR(tn_text(), "Plum//");
    CHECK(tn_has("c.gw", "[[Plum]]"));
    CHECK(dt_sees("Linked from: Cherry"));
    ASKING(first, tn_cmd(CMD_NOTES_LINKS, NULL));
    CHECK_STR(tn_sel(), "Cherry");
    CHECK(tk_consistent());
    tn_close();
}

static void test_insert_link(void)
{
    static const Step pick[] = { { 'c', 0, 0 }, { 'H', 0, 0 },
                                 { SK_ENTER, 0, 0 } };
    static const Step down[] = { { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 } };
    static const Step none[] = { { 'q', 0, 0 }, { SK_ENTER, 0, 0 },
                                 { SK_ESC, 0, 0 } };

    set_up();
    tn_note("d.gw", "%gus write 1\n@h1 Plan [old]\n");
    tn_open(0);
    CHECK(!(nt_cmd_state(nt_now, CMD_NOTES_LINK) & TUI_CS_ENABLED));
    CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_UNSUPPORTED);
    nt_select(nt_now, "b.gw");
    tn_settle();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_type(" ");
    ASKING(pick, CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_OK));
    CHECK_STR(tn_text(), "Banana/yellow [[Cherry]]/");
    ASKING(down, CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_OK));
    CHECK_STR(tn_text(), "Banana/yellow [[Cherry]][[Banana]]/");
    ASKING(none, CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_CANCEL));
    /* Brackets in a title would end the link. */
    nt_filter(&nt_now->book, "");
    tn_cmd(CMD_EDIT_UNDO, NULL);
    tn_cmd(CMD_EDIT_UNDO, NULL);
    ed_select(nt_now->v, 7, 13);
    CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_OK);
    CHECK(strncmp(tn_text(), "Banana/[[yellow]]", 17) == 0);
    ed_select(nt_now->v, 3, 9);
    CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_RANGE);
    CHECK(tk_consistent());
    tn_close();
}

static void test_insert_file(void)
{
    static const Step pick[] = { { 'p', 0, 0 }, { 'l', 0, 0 },
                                 { SK_ENTER, 0, 0 } };

    set_up();
    tn_note("d.gw", "%gus write 1\n@h1 Plan [old]\n");
    tn_open(0);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    ASKING(pick, CHECK_EQ(tn_cmd(CMD_NOTES_LINK, NULL), GE_OK));
    /* On DOS the name of the file is in capitals. */
    CHECK_EQ(gus_stricmp(tn_text(), "[[d]]Apple/see [[Cherry]] now/"), 0);
    tn_cmd(CMD_EDIT_LEFT, NULL);
    CHECK_EQ(tn_cmd(CMD_NOTES_FOLLOW, NULL), GE_OK);
    CHECK_STR(tn_sel(), "Plan [old]");
    tn_close();
}

/* What the screen shows as links. */
static void test_link_marks(void)
{
    EdMark m[4];

    set_up();
    tn_note("a.gw", "%gus write 1\n@h1 A\n@p x [[b]] [[]] [c] [[d e]] [[f\n");
    tn_open(0);
    CHECK_EQ(nt_link_marks(nt_now, NULL, 2, 99, m, 4), 2);
    CHECK_EQ(m[0].from, 4);
    CHECK_EQ(m[0].to, 9);
    CHECK_EQ(m[0].note, ED_MARK_LINK);
    CHECK_EQ(m[1].to - m[1].from, 7);
    /* On lines that begin in it, or end before it. */
    CHECK_EQ(nt_link_marks(nt_now, NULL, 7, 12, m, 4), 1);
    CHECK_EQ(m[0].from, 4);
    CHECK_EQ(nt_link_marks(nt_now, NULL, 9, 12, m, 4), 0);
    CHECK_EQ(nt_link_marks(nt_now, NULL, 2, 99, m, 1), 1);
    /* The last bracket makes a link of what was written before it. */
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_type("]");
    CHECK(tk_consistent());
    tn_type("]");
    CHECK_EQ(nt_link_marks(nt_now, NULL, 2, 99, m, 4), 3);
    CHECK(tk_consistent());
    tn_close();
}

/* Tab in front of a list item lowers it, Shift+Tab raises it. */
static void test_tab(void)
{
    set_up();
    tn_note("a.gw", "%gus write 1\n@h1 A\n@li one\n@p two\n");
    tn_open(0);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    ed_goto(nt_now->v, 2);
    tn_cmd(CMD_EDIT_TAB, NULL);
    CHECK_EQ(tx_para_attr(nt_now->tx->text, 2) & TXP_STYLE, TXS_LI + 1);
    CHECK_STR(tn_text(), "A/one/two/");
    tk_type(SK_SHIFT | SK_TAB);
    CHECK_EQ(tx_para_attr(nt_now->tx->text, 2) & TXP_STYLE, TXS_LI);
    ed_goto(nt_now->v, 3);
    tn_cmd(CMD_EDIT_TAB, NULL);
    CHECK_STR(tn_text(), "A/o\tne/two/");
    ed_goto(nt_now->v, 7);
    tn_cmd(CMD_EDIT_TAB, NULL);
    CHECK_STR(tn_text(), "A/o\tne/\ttwo/");
    tn_close();
}

/* The File menu says what is true. */
static void file_menu(void)
{
    const int row = dt_find("New Note...");

    CHECK(row >= 0);
    CHECK(tk_shows(row, "Ctrl+N"));
    CHECK(dt_sees("Save Now"));
}

static void test_menu(void)
{
    static const Step open[] = {
        { SK_ALT | 'f', 0, 0 }, { 0, 0, file_menu }, { SK_ESC, 0, 0 },
        { SK_ESC, 0, 0 }
    };

    set_up();
    tn_open(0);
    RUN(open);
    tn_settle();
    CHECK_EQ(tk_left, 0);
    tn_close();
}

/* ---- quick notes ---- */

static void test_capture(void)
{
    static const Step note[] = {
        { 'B', 0, 0 }, { 'u', 0, 0 }, { 'y', 0, 0 }, { SK_TAB, 0, 0 },
        { SK_TAB, 0, 0 }, { 't', 0, 0 }, { 'o', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step esc[] = { { SK_ESC, 0, 0 } };

    set_up();
    tn_start(0);
    /* From the home window, which stays active. */
    tk_key(SK_ALT | '!');
    RUN(note);
    CHECK(nt_now == NULL);
    CHECK(tn_has("buy.gw", "@h1 Buy"));
    CHECK(tn_has("buy.gw", "%tags to"));
    CHECK_STR(tui_win_class(tui_win_active())->name, "desk");
    ASKING(esc, tn_cmd(CMD_NOTES_CAPTURE, NULL));
    tn_cmd(CMD_NOTES_OPEN, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Buy/Cherry");
    tn_cmd(CMD_NOTES_CAPTURE, "Aaa\nbbb");
    CHECK_STR(tn_titles(&nt_now->book), "Aaa/Apple/Banana/Buy/Cherry");
    CHECK_STR(tn_sel(), "Apple");
    CHECK(tn_has("aaa.gw", "bbb"));
    CHECK(tk_consistent());
    tn_close();
}

/* ---- after a crash ---- */

/* Changes the first note and ends the session without a word. */
static void crash(void)
{
    tn_open(0);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_type(" lost?");
    CHECK_EQ(doc_flush(nt_now->doc), GE_OK);
    nt_out_close(nt_now);
    ed_free(nt_now->v);
    nt_now->v = NULL;
    doc_abandon(nt_now->doc);
    nt_now->doc = NULL;
    nt_now->tx = NULL;
    nt_now->id = NT_NONE;
    tn_close();
    CHECK(!tn_has("a.gw", "lost?"));
}

static void test_crash(void)
{
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    u32 t;

    /* Opened, to be changed again, it is as it was. */
    set_up();
    crash();
    tn_start(0);
    SCRIPT(ok);
    CHECK_EQ(nt_open(tn_path("a.gw")), GE_OK);
    tn_settle();
    CHECK_EQ(tk_left, 0);
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now lost?/");
    tn_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(tn_has("a.gw", "now lost?"));
    tn_close();
    /* It comes back, too, when the highlight only comes by. The journal must
     * be newer than the note for that. */
    set_up();
    for (t = os_time(); os_time() < t + 4; )
        ;
    crash();
    tn_start(0);
    SCRIPT(ok);
    CHECK_EQ(app_new("notes"), GE_OK);
    tui_win_class(nt_now->win)->idle(nt_now->win);
    CHECK_EQ(tk_left, 0);
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now lost?/");
    CHECK_EQ(nt_now->focus, NT_LIST);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK(tn_has("a.gw", "now lost?"));
    CHECK_STR(tn_text(), "Banana/yellow/");
    tn_close();
}

/* ---- what others do ---- */

static void see_mine(void)
{
    CHECK(dt_sees("is open in a window of this GUS"));
    CHECK(dt_sees("Here it can only be read"));
}

static void test_locked(void)
{
    static const Step ok[] = { { 0, 0, see_mine }, { 'n', 0, 0 } };
    DocOpenInfo info;
    Doc *other;

    set_up();
    CHECK_EQ(nt_doc_open(&other, tn_path("a.gw"), 0, &info), GE_OK);
    tn_open(0);
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now/");  /* no question */
    ASKING(ok, tn_cmd(CMD_NOTES_SELECT, NULL));
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK_EQ(nt_now->write, 0);
    tn_type("x");
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now/");
    tn_cmd(CMD_NOTES_OTHER, NULL);
    ASKING(ok, tn_cmd(CMD_NOTES_PIN, NULL));
    CHECK(!tn_has("a.gw", "%pin"));
    doc_close(other);
    /* It can be changed as soon as the other one is gone. */
    tn_cmd(CMD_NOTES_PIN, NULL);
    CHECK(tn_has("a.gw", "%pin"));
    /* A file that goes away while it is only shown. */
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_sel(), "Banana");
    os_remove(tn_path("c.gw"));
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana");
    CHECK(tk_consistent());
    tn_close();
}

#ifdef GUS_HOST
extern int chmod(const char *, unsigned);

/* Notes are left in idle time. */
#define LEAVING(cmd, steps) \
    do { tui_cmd(cmd, NULL); SCRIPT(steps); \
        tui_win_class(nt_now->win)->idle(nt_now->win); \
        CHECK_EQ(tk_left, 0); tn_settle(); } while (0)

static void test_cannot_save(void)
{
    static const Step stay[] = {
        { SK_ENTER, 0, 0 }, { 'n', 0, 0 }
    };
    static const Step leave[] = {
        { SK_ENTER, 0, 0 }, { 'y', 0, 0 }
    };

    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    static DocType whole;

    set_up();
    tn_open(0);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("My ");
    tn_cmd(CMD_NOTES_OTHER, NULL);
    /* Not in the journal either: that would be good enough. */
    whole = *nt_now->doc->type;
    whole.steps = NULL;
    nt_now->doc->type = &whole;
    chmod(tn_dir, 0555);
    LEAVING(CMD_EDIT_DOWN, stay);
    CHECK_STR(tn_sel(), "Apple");
    CHECK_STR(tn_text(), "My Apple/see [[Cherry]] now/");
    LEAVING(CMD_EDIT_DOWN, leave);
    CHECK_STR(tn_text(), "Banana/yellow/");
    chmod(tn_dir, 0755);
    /* The journal has kept it. */
    CHECK(tn_has("a.gw", "@h1 Apple"));
    SCRIPT(ok);
    CHECK_EQ(nt_open(tn_path("a.gw")), GE_OK);
    CHECK_EQ(tk_left, 0);
    tn_settle();
    CHECK_STR(tn_text(), "My Apple/see [[Cherry]] now/");
    tn_close();
    CHECK(tn_has("a.gw", "@h1 My Apple"));
}
#endif

/* ---- the outline ---- */

static void test_outline(void)
{
    static const char text[] =
        "%gus write 1\n@h1 One\n@p text one\n@h2 Sub\n@li item\n@li2 deep\n"
        "@h1 Two\n@p text two\n";

    set_up();
    tn_note("a.gw", text);
    tn_open(0);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_STR(tn_sel(), "One");
    tn_cmd(CMD_NOTES_OUTLINE, NULL);
    CHECK_EQ(nt_now->focus, NT_OUTLINE);
    CHECK(dt_sees("- One"));
    CHECK(dt_sees("  - Sub"));
    CHECK(dt_sees("deep"));
    /* Closing a branch, and moving over it. */
    tn_cmd(CMD_EDIT_LEFT, NULL);
    CHECK(dt_sees("+ One"));
    CHECK(!dt_sees("deep"));
    tn_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_EQ(nt_now->lcur, 5);
    CHECK(tk_consistent());
    /* Two goes above One, which stays closed. */
    tn_cmd(CMD_EDIT_PARAUP, NULL);
    CHECK_STR(tn_text(), "Two/text two/One/text one/Sub/item/deep/");
    CHECK_EQ(nt_now->lcur, 0);
    CHECK(dt_sees("+ One"));
    CHECK_EQ(tx_attr(nt_now->tx->text, 3) & TXP_STYLE, TXS_H1);
    CHECK_EQ(tx_attr(nt_now->tx->text, tx_len(nt_now->tx->text) - 1) &
             TXP_STYLE, TXS_LI2);
    tn_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(tn_text(), "One/text one/Sub/item/deep/Two/text two/");
    CHECK_EQ(tx_attr(nt_now->tx->text, tx_len(nt_now->tx->text) - 1) &
             TXP_STYLE, TXS_P);
    tn_cmd(CMD_EDIT_REDO, NULL);
    tn_cmd(CMD_EDIT_PARADOWN, NULL);
    CHECK_STR(tn_text(), "One/text one/Sub/item/deep/Two/text two/");
    CHECK(tn_cmd(CMD_EDIT_PARADOWN, NULL) != GE_OK);
    /* Levels: the branch goes together. */
    tn_cmd(CMD_EDIT_TOP, NULL);
    tn_cmd(CMD_EDIT_RIGHT, NULL);
    tn_cmd(CMD_PARA_DEMOTE, NULL);
    CHECK_EQ(tx_attr(nt_now->tx->text, 3) & TXP_STYLE, TXS_H2);
    CHECK(tk_consistent());
    /* Enter goes into the text at that line. */
    tn_cmd(CMD_EDIT_BOTTOM, NULL);
    tn_cmd(CMD_NOTES_SELECT, NULL);
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK_EQ(nt_now->outline, 0);
    CHECK_EQ(tx_para_index(nt_now->tx->text, ed_pos(nt_now->v)), 6);
    tn_cmd(CMD_NOTES_OUTLINE, NULL);
    tn_cmd(CMD_NOTES_OTHER, NULL);
    tn_cmd(CMD_EDIT_UP, NULL);      /* another note, also as an outline */
    CHECK(tn_has("a.gw", "@h2 One"));
    CHECK(dt_sees("- Cherry"));
    CHECK(tk_consistent());
    tn_close();
}

/* ---- opening, finding, export ---- */

static void test_open(void)
{
    set_up();
    tn_start(0);
    CHECK_EQ(nt_open(tn_path("b.gw")), GE_OK);
    CHECK_EQ(nt_now->focus, NT_EDIT);
    CHECK_STR(tn_text(), "Banana/yellow/");
    /* What Find in Files does after that. */
    CHECK_EQ(tn_cmd(CMD_EDIT_GOTO, "par 2"), GE_OK);
    CHECK_EQ(ed_pos(nt_now->v), 7);
    CHECK_EQ(tn_cmd(CMD_EDIT_FIND, "LOW"), GE_OK);
    CHECK_EQ(tn_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    CHECK(tn_cmd(CMD_EDIT_FIND, "nothing") != GE_OK);
    /* Another notebook. */
    CHECK_EQ(tn_cmd(CMD_NOTES_BOOK, "work"), GE_OK);
    CHECK(dt_sees("work (0)"));
    CHECK_STR(nt_book_name(), "work");
    CHECK_EQ(notes_add("Job", "do it", NULL, NULL, 0), GE_OK);
    CHECK_STR(tn_titles(&nt_now->book), "Job");
    CHECK_EQ(nt_open(tn_path("c.gw")), GE_OK);
    tn_settle();
    CHECK_STR(nt_book_name(), "general");
    CHECK_STR(tn_text(), "Cherry/small/");
    CHECK(tk_consistent());
    tn_close();
}

static void test_export(void)
{
    set_up();
    tn_open(0);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORT, "one.md"), GE_OK);
    CHECK(noted("Exported one.md"));
    CHECK(strstr(tn_read("one.md"), "# Apple") != NULL);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORT, "one.txt"), GE_OK);
    CHECK(strstr(tn_read("one.txt"), "Apple") != NULL);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORT, "one.ps"), GE_OK);
    CHECK(strncmp(tn_read("one.ps"), "%!PS-Adobe-3.0\n", 15) == 0);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORTALL, "all.md"), GE_OK);
    CHECK(strstr(tn_read("all.md"), "# Banana") != NULL);
    CHECK(strstr(tn_read("all.md"), "# Cherry") != NULL);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORTALL, "all.gw"), GE_OK);
    CHECK_EQ(app_open("all.gw"), GE_OK);
    tn_settle();
    CHECK(dt_sees("Cherry"));
    CHECK(dt_sees("yellow"));
    tn_cmd(CMD_WINDOW_CLOSE, NULL);
    tn_close();
}

static void ask_print(void)
{
    CHECK(dt_sees("Printer:"));
}

#ifdef GUS_UNIX
static char spool_env[] = "GUSLPR=cat > spooled.out";
#endif

static void test_print(void)
{
    static const Step steps[] = {
        { 0, 0, ask_print }, { SK_ESC, 0, 0 }
    };
    static const Step ok[] = { { SK_ENTER, 0, 0 } };

    set_up();
    tn_open(0);
    ASKING(steps, tn_cmd(CMD_FILE_PRINT, NULL));
    CHECK(wr_docs == NULL);
    /* The job goes on when the note is no longer open in Write. */
#ifdef GUS_UNIX
    putenv(spool_env);
#else
    app_setting_set("printer", "spooled.out");
#endif
    ASKING(ok, tn_cmd(CMD_FILE_PRINT, NULL));
    CHECK_EQ(app_printing(), 0);
    CHECK(strstr(tn_read("spooled.out"), "%!PS") != NULL);
    app_setting_set("printer", "");
    tn_close();
}

/* What Find in Files finds in a note opens here, not in Write. */
static void test_found(void)
{
    u32 a, b;

    set_up();
    tn_start(0);
    CHECK_EQ(desk_search(tn_dir, "yellow"), GE_OK);
    tn_settle();
    CHECK(dt_sees("1 found"));
    tn_cmd(CMD_FOUND_OPEN, NULL);
    CHECK(nt_now != NULL && tui_win_active() == nt_now->win);
    CHECK_STR(tn_text(), "Banana/yellow/");
    CHECK_EQ(ed_get_selection(nt_now->v, &a, &b), 1);
    CHECK_EQ(a, 7);
    CHECK_EQ(b, 13);
    tn_close();
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    GT_RUN(test_browse);
    GT_RUN(test_edit);
    GT_RUN(test_new);
    GT_RUN(test_props);
    GT_RUN(test_filter);
    GT_RUN(test_clicks);
    GT_RUN(test_wheel);
    GT_RUN(test_texts);
    GT_RUN(test_none);
    GT_RUN(test_new_outline);
    GT_RUN(test_links);
    GT_RUN(test_insert_link);
    GT_RUN(test_insert_file);
    GT_RUN(test_link_marks);
    GT_RUN(test_tab);
    GT_RUN(test_menu);
    GT_RUN(test_capture);
    GT_RUN(test_crash);
    GT_RUN(test_locked);
#ifdef GUS_HOST
    GT_RUN(test_cannot_save);
#endif
    GT_RUN(test_outline);
    GT_RUN(test_open);
    GT_RUN(test_export);
    GT_RUN(test_print);
    GT_RUN(test_found);
    tk_end();
    return GT_END();
}
