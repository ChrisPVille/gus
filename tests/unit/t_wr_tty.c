/* t_wr_tty.c -- Write on a VT100: stored screens and bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

static const char letter[] =
    "%gus write 1\n%title The Mill\n"
    "@title The Mill at Aldermoor\n"
    "@h1 Its History\n"
    "@p The mill was built in \\b{1742} by the river, and it has been "
    "\\i{in use} ever since. Its wheel turns \\u{slowly}, as the miller "
    "likes it, and the flour is sold in the villages around.\n"
    "@li Wheat from the farms\n@li2 mostly in autumn\n@li Barley\n"
    "@ol Clean the grain\n@ol Grind it\n"
    "@quote A mill needs water, and patience.\n"
    "@code run --fast\n"
    "@h2 Today\n@p It can be visited on Sundays.\n";

/* The document, with the spelling marks off so that the stored screens do not
 * depend on the dictionary. */
static void open_letter(void)
{
    CHECK_EQ(app_setting_set("spell.marks", "0"), GE_OK);
    wr_spell_reset();
    wt_write("mill.gw", letter);
    CHECK_EQ(app_open("mill.gw"), GE_OK);
    wt_pause();
}

static void gold_find(void)
{
    dt_gold("write_find_vt100");
}

static void gold_setup(void)
{
    dt_gold("write_setup_vt100");
}

static void gold_print(void)
{
    dt_gold("write_print_vt100");
}

static void test_screens(void)
{
    static const Step find[] = {
        { 0, "patience", 0 }, { 0, 0, gold_find }, { 0, "\033", 0 }
    };
    static const Step setup[] = { { 0, 0, gold_setup }, { 0, "\033", 0 } };
    static const Step print[] = { { 0, 0, gold_print }, { 0, "\033", 0 } };

    wt_open_tty();
    open_letter();
    wt_cmd(CMD_EDIT_DOWN, NULL);
    dt_gold("write_vt100");
    ASKING(find, tui_cmd(CMD_EDIT_FIND, NULL));
    ASKING(setup, tui_cmd(CMD_FILE_PAGESETUP, NULL));
    ASKING(print, tui_cmd(CMD_FILE_PRINT, NULL));
    CHECK_EQ(wt_cmd(CMD_FILE_PREVIEW, NULL), GE_OK);
    dt_gold("write_preview_vt100");
    wt_close();

    wt_open_mem();
    open_letter();
    dt_gold("write_colour");
    wt_close();
}

/* Show Marks: the tags of each format, a run over two lines, a table, and a
 * selection with a tag in it; then the same on a narrow screen. */
static void test_marks(void)
{
    static const char doc[] =
        "%gus write 1\n@h1 Formats\n"
        "@p Plain, \\b{bold}, \\i{italic}, \\u{underlined}, \\m{typewriter}, "
        "\\s{struck}, H\\sub{2}O and m\\sup{2}, \\b{\\i{bold italic}}.\n"
        "@p\n@li Here \\b{a long run in bold goes on and on, until it reaches "
        "the edge of the screen and the next line}, and ends.\n"
        "@p A\ttab and \\u{the middle}\n"
        "@table cols=*,*\n@th Name\tPlace\n@tr \\b{Bolt}\tShelf\n";

    wt_open_tty();
    CHECK_EQ(app_setting_set("spell.marks", "0"), GE_OK);
    wr_spell_reset();
    wt_write("marks.gw", doc);
    CHECK_EQ(app_open("marks.gw"), GE_OK);
    wt_cmd(CMD_VIEW_MARKS, NULL);
    ed_goto(wt_win()->v, tx_para_pos(wt_win()->v->t, 4));
    wt_cmd(CMD_PARA_CENTER, NULL);
    ed_select(wt_win()->v, 11, 24);
    wt_pause();
    dt_gold("write_marks_vt100");
    CHECK(ed_rows_check(wt_win()->v));
    wt_close();
}

/* The budget: 16 bytes for a character at the end of a line. */
static void test_keys(void)
{
    static const Step one[] = { { 0, "w", 0 } };
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step no[] = { { 0, "n", 0 } };
    WrWin *w;
    int i;

    wt_open_tty();
    open_letter();
    w = wt_win();
    ed_goto(w->v, tx_len(w->d->tx->text) - 1);
    wt_pause();
    dt_start();
    for (i = 0; i < 10; i++) {
        RUN(one);
        CHECK(tt_vt.bytes - dt_mark <= 16);
        dt_mark = tt_vt.bytes;
    }
    RUN(one);
    dt_bytes("a character, with idle work", 17);
    wt_pause();
    dt_bytes("the status line after a pause", 60);
    wt_cmd(CMD_EDIT_TOP, NULL);
    dt_start();
    RUN(down);
    wt_drain();
    dt_bytes("cursor down, with the status line", 60);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* GUS.EXE has no terminal: there the help text always wipes the whole line, which
 * only this test ever sends. */
#ifdef GUS_DOS
#define MENU_MOST 640
#else
#define MENU_MOST 600
#endif

static u32 menu_bytes;

static void menu_open(void)
{
    tui_update();
    menu_bytes = tt_vt.bytes - dt_mark;
    CHECK(tk_shows(23, " Create a new document"));
    CHECK(!tk_shows(23, "Par "));
#ifndef GUS_DOS
    CHECK(tk_shows(23, " INS Saved"));
#endif
}

#ifndef GUS_DOS
static char fields[81];         /* of the last line, as Write gives them */

static void take_fields(void)
{
    const char *row = tk_row(23), *at = strstr(row, "Pg ");
    const int x = at == NULL ? 0 : (int)(at - row);

    CHECK(at != NULL);
    memset(fields, ' ', sizeof fields);
    memcpy(fields, row + x, strlen(row + x));
    fields[79 - x] = 0;
}

/* A field changes while the menu is open. */
static void menu_field(void)
{
    memcpy(strstr(fields, "INS"), "OVR", 3);
    tui_status_info(fields);
    tui_update();
    CHECK(tk_shows(23, " Create a new document "));
    CHECK(tk_shows(23, " OVR Saved"));
    CHECK(!tk_shows(23, "Par "));
}
#endif

/* A hint that comes near them has the line for itself, and so have those after
 * it. */
static void menu_long(void)
{
    tui_status_menu("This one is as long as all the fields together, or nearly so");
    tui_update();
    CHECK(tk_shows(23, "nearly so"));
    CHECK(!tk_shows(23, "Saved"));
    tui_status_menu("Short");
    tui_update();
    CHECK(tk_shows(23, " Short"));
    CHECK(!tk_shows(23, "nearly so"));
    CHECK(!tk_shows(23, "Saved"));
}

static void test_menu(void)
{
    static const Step steps[] = {
        { 0, 0, menu_open },
#ifndef GUS_DOS
        { 0, 0, menu_field },
#endif
        { 0, 0, menu_long }, { 0, "\033", 0 }
    };

    wt_open_tty();
    open_letter();
#ifndef GUS_DOS
    take_fields();
#endif
    dt_start();
    SCRIPT(steps);
    tui_menu_bar('f');
    CHECK_EQ(tk_left, 0);
    printf("  File menu: %lu bytes\n", (unsigned long)menu_bytes);
    CHECK(menu_bytes > 200 && menu_bytes <= MENU_MOST);
    wt_drain();
    CHECK(vterm_matches_screen(&tt_vt));
    CHECK(tk_consistent());
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_screens);
    GT_RUN(test_marks);
    GT_RUN(test_keys);
    GT_RUN(test_menu);
    tk_end();
    return GT_END();
}
