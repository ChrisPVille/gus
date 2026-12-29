/* t_cards_tty.c -- Cards on a VT100: stored screens, keys as the terminal
 * sends them, and bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_cards.h"

static void test_screens(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step find[] = { { 0, "\006", 0 }, { 0, "lo", 0 } };
    static const Step more[] = { { 0, "v", 0 } };

    ct_book("t.grf", ct_people);
    ct_tty("t.grf");
    dt_gold("cd_main_vt100");
    /* As long as the user goes on, only the highlight is sent. */
    dt_start();
    RUN(down);
    dt_bytes("highlight one row down", 60);
    CHECK(cd_wins->due);
    ct_drain();
    CHECK(!cd_wins->due);
    CHECK(dt_sees("grace@example.org"));
    dt_bytes("the card, after a pause", 900);
    RUN(find);
    ct_drain();
    CHECK_EQ(rec_view_count(cd_wins->view), 2);
    dt_gold("cd_find_vt100");
    dt_start();
    RUN(more);
    while (rec_list_idle(&cd_wins->list))
        ;
    tui_update();
    dt_bytes("a letter that leaves one row of two", 160);
    CHECK_EQ(rec_view_count(cd_wins->view), 1);
    ct_drain();
    CHECK(vterm_matches_screen(&tt_vt));
    ct_end();
}

static void gold_form(void)
{
    dt_gold("cd_form_vt100");
}

static void gold_pick(void)
{
    dt_gold("cd_pick_vt100");
}

static void gold_notes(void)
{
    dt_gold("cd_notes_vt100");
}

/* The commands by the keys a VT100 has. */
static void test_keys(void)
{
    static const Step edit[] = {
        { 0, "\r", 0 }, { 0, NULL, gold_form }, { 0, "Q", 0 }, { 0, "\r", 0 }
    };
    static const Step notes[] = {
        { 0, "\033" "3", 0 }, { 0, NULL, gold_notes }, { 0, "Hello. ", 0 },
        { 0, "\027", 0 }
    };
    static const Step del[] = { { 0, "\033" "8", 0 } };
    static const Step undo[] = { { 0, "\032", 0 } };
    char buf[80];

    ct_book("k.grf", ct_people);
    ct_tty("k.grf");
    RUN(edit);
    ct_drain();
    rec_get(cd_wins->book->set, rec_find(cd_wins->book->set, 1),
            cd_wins->map.f[CF_NAME], buf, sizeof buf);
    CHECK_STR(buf, "Q");
    RUN(notes);
    ct_drain();
    rec_get(cd_wins->book->set, rec_find(cd_wins->book->set, 1),
            cd_wins->map.f[CF_NOTE], buf, sizeof buf);
    CHECK_STR(buf, "Hello. Owes me a machine.\nAsk again.");
    RUN(del);
    ct_drain();
    CHECK_EQ(rec_count(cd_wins->book->set), 4);
    RUN(undo);
    ct_drain();
    CHECK_EQ(rec_count(cd_wins->book->set), 5);
    ct_end();
}

static void test_pick(void)
{
    static const Step pick[] = {
        { 0, "example", 0 }, { 0, NULL, gold_pick }, { 0, "\033[B", 0 },
        { 0, "\r", 0 }
    };
    char path[GUS_PATH_MAX], buf[80];

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    ct_book(path, ct_people);
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    app_apply_look();
    SCRIPT(pick);
    CHECK_EQ(cards_pick(CARDS_NAME, buf, sizeof buf), 1);
    CHECK_STR(buf, "Grace Hopper");
    ct_end();
}

int main(int argc, char **argv)
{
    ct_main(argc, argv);
    GT_RUN(test_screens);
    GT_RUN(test_keys);
    GT_RUN(test_pick);
    tk_end();
    return GT_END();
}
