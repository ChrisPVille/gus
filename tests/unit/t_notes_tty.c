/* t_notes_tty.c -- Notes on a VT100 at 19200 baud: goldens, and the bytes
 * that moving about takes. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"

/* Files get the time of the test run; the list is to show one that stays. */
static void set_dates(void)
{
    static NtInfo info;
    u16 id;

    for (id = 0; nt_get(&nt_now->book, id, &info) == GE_OK; id++) {
        info.mtime = 1772712000UL - 86400UL * 40 * id - 5400;
        nt_put(&nt_now->book, &info);
    }
    nt_list_changed(nt_now);
    tui_update();
}

static void set_up(void)
{
    tn_clear();
    tn_note("a.gw", "%gus write 1\n%tags home red\n%pin 1\n@h1 Apple cake\n"
            "@p Three apples, \\b{no} sugar. See [[Cherry pie]].\n"
            "@h2 What to buy\n@li apples\n@li flour\n@li2 white\n"
            "@h2 How long\n@p An hour.\n");
    tn_note("b.gw", "%gus write 1\n@h1 Banana\n@p Yellow, and bent.\n");
    tn_note("c.gw", "%gus write 1\n%tags home\n@h1 Cherry pie\n"
            "@p Without stones.\n");
    tn_note("d.gw", "%gus write 1\n@h1 Dates and other long words\n"
            "@p Brown.\n");
}

static void type_buy(void)
{
    dt_gold("notes_capture_vt100");
}

static void test_gold(void)
{
    static const Step quick[] = {
        { 0, "Eggs", 0 },
        { 0, 0, type_buy }, { 0, "\033", 0 }
    };

    set_up();
    tn_open(1);
    set_dates();
    dt_gold("notes_list_vt100");
    tn_cmd(CMD_NOTES_OUTLINE, NULL);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    tn_cmd(CMD_EDIT_DOWN, NULL);
    tn_cmd(CMD_EDIT_LEFT, NULL);
    dt_gold("notes_outline_vt100");
    ASKING(quick, tn_cmd(CMD_NOTES_CAPTURE, NULL));
    tn_close();
}

static void choosing(void)
{
    dt_gold("notes_link_vt100");
}

/* The dialog, the line for no note, and the File menu. */
static void test_finding(void)
{
    static const Step link[] = {
        { 0, "a", 0 }, { 0, 0, choosing }, { 0, "\r", 0 }
    };
    static const Step words[] = { { 0, "zzz", 0 } };

    set_up();
    tn_open(1);
    set_dates();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    ASKING(link, tn_cmd(CMD_NOTES_LINK, NULL));
    CHECK(strncmp(tn_text(), "[[Apple cake]]", 14) == 0);
    tn_cmd(CMD_EDIT_UNDO, NULL);
    nt_focus(nt_now, NT_LIST);
    RUN(words);
    tn_settle();
    dt_gold("notes_none_vt100");
    CHECK(tk_consistent());
    tn_close();
}

static void test_bytes(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };

    set_up();
    tn_open(1);
    set_dates();
    dt_start();
    /* Only the list: idle work, which shows the note, comes after that. */
    nt_go(nt_now, 1);
    nt_now->behind = 0;
    tui_update();
    dt_bytes("highlight one row down", 60);
    nt_now->behind = 1;
    tn_settle();
    dt_bytes("the note beside it", 700);
    RUN(down);
    tn_settle();
    dt_bytes("one row down, all of it", 700);
    CHECK_STR(tn_text(), "Cherry pie/Without stones./");
    CHECK(tk_consistent());
    tn_cmd(CMD_NOTES_SELECT, NULL);
    dt_bytes("into the text, with the hints", 260);
    tn_close();
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    GT_RUN(test_gold);
    GT_RUN(test_finding);
    GT_RUN(test_bytes);
    tk_end();
    return GT_END();
}
