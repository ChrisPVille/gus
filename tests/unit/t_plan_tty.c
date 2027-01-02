/* t_plan_tty.c -- Plan on a VT100: stored screens, keys as the terminal sends
 * them, and bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_plan.h"
#include "t_peer.h"

static u32 cur(void)
{
    return pt_cur();
}

static const char *get(u32 id, int f)
{
    return pt_get(pl_wins->book->set, id, f);
}

/* Colleagues on the tasks: a list has a column for them while they are there. */
static void test_colleagues(void)
{
    static const Step board[] = { { 0, "3", 0 } };
    static const DocType shared = { "rec", "grf", NULL, NULL, REC_TYPE_REST };
    DocType type = pl_type;
    Doc *doc;

    /* Plan cannot be attached to a server yet: its type lacks the last members. */
    CHECK(pl_type.co == NULL);
    type.transform = shared.transform;
    type.bare = shared.bare;
    type.checksum = shared.checksum;
    type.whole_steps = shared.whole_steps;
    type.co = shared.co;
    pt_file("t.grf", pt_house);
    pt_tty("t.grf");
    doc = pl_wins->book->doc;
    doc->type = &type;
    peer_begin(doc);
    who(1, 1);
    who(2, 1);
    at(1, 0, 2, 2, 0, 0, 0, 0);
    at(2, 0, 2, 3, 0, 0, 0, 0);
    rest(600);
    dt_gold("plan_peers_list_vt100");
    dt_start();
    at(1, 0, 2, 4, 0, 0, 0, 0);
    rest(600);
    dt_bytes("a colleague goes to another task", 60);
    RUN(board);
    pt_drain();
    dt_gold("plan_peers_board_vt100");
    app_peers.d = d;
    app_peers.p = doc_peers(d);
    CHECK_EQ(app_peers_top(PEERS_GO), 1);
    pt_drain();
    still = 0;
    rest(600);
    CHECK_EQ(mine.u.presence.at.p[0], 4);
    peer_end();
    doc->type = &pl_type;
    pt_drain();
    CHECK_EQ(pl_wins->list[0].lead, 0);
    CHECK(vterm_matches_screen(&tt_vt));
    pt_end();
}

static void test_screens(void)
{
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step outline[] = { { 0, "2", 0 } };
    static const Step board[] = { { 0, "3", 0 } };
    static const Step right[] = { { 0, "\033[C", 0 } };
    static const Step chart[] = { { 0, "4", 0 } };
    static const Step find[] = { { 0, "\006" "re", 0 } };

    pt_file("t.grf", pt_house);
    pt_tty("t.grf");
    dt_gold("plan_list_vt100");
    /* As long as the user goes on, only the highlight is sent. */
    dt_start();
    RUN(down);
    dt_bytes("highlight one row down", 60);
    CHECK(pl_wins->due);
    pt_drain();
    dt_bytes("the details, after a pause", 500);
    RUN(outline);
    pt_drain();
    dt_gold("plan_outline_vt100");
    RUN(board);
    pt_drain();
    dt_gold("plan_board_vt100");
    dt_start();
    RUN(right);
    pt_drain();
    dt_bytes("the next column of the board", 250);
    RUN(chart);
    pt_drain();
    dt_gold("plan_chart_vt100");
    dt_start();
    RUN(right);
    pt_drain();
    dt_bytes("the chart, a quarter to the right", 800);
    RUN(find);
    pt_drain();
    CHECK(dt_sees("with: re"));
    CHECK(vterm_matches_screen(&tt_vt));
    pt_end();
}

static void gold_form(void)
{
    dt_gold("plan_form_vt100");
}

static void gold_quick(void)
{
    dt_gold("plan_quick_vt100");
}

static void gold_after(void)
{
    dt_gold("plan_after_vt100");
}

/* The commands by the keys a VT100 has. */
static void test_keys(void)
{
    static const Step edit[] = {
        { 0, "\r", 0 }, { 0, NULL, gold_form }, { 0, "Post it", 0 },
        { 0, "\r", 0 }
    };
    static const Step add[] = {
        { 0, "\033" "7", 0 }, { 0, "Buy nails /+2 #shop", 0 },
        { 0, NULL, gold_quick }, { 0, "\r", 0 }
    };
    static const Step in[] = { { 0, "\033'", 0 } };
    static const Step out[] = { { 0, "\033;", 0 } };
    static const Step up[] = { { 0, "\033{", 0 } };
    static const Step done[] = { { 0, " ", 0 } };
    static const Step after[] = {
        { 0, "\004", 0 }, { 0, "\033[B", 0 }, { 0, NULL, gold_after },
        { 0, "\r", 0 }, { 0, "\t\t\t\r", 0 }
    };
    static const Step outline[] = { { 0, "2", 0 } };
    static const Step del[] = { { 0, "\033" "8", 0 } };
    static const Step undo[] = { { 0, "\032", 0 } };

    pt_file("k.grf", pt_house);
    pt_tty("k.grf");
    RUN(edit);
    pt_drain();
    CHECK_STR(get(5, PF_TITLE), "Post it");
    RUN(outline);
    pt_drain();
    RUN(add);
    pt_drain();
    CHECK_EQ(cur(), 10);
    CHECK_STR(get(10, PF_DUE), "2026-12-31");
    CHECK_STR(get(10, PF_TAGS), "shop");
    CHECK_STR(pt_shape(pl_wins->tree), "1 .2 .3 .4 5 10 6 7 8 9");
    RUN(in);
    pt_drain();
    CHECK_STR(pt_shape(pl_wins->tree), "1 .2 .3 .4 5 .10 6 7 8 9");
    RUN(out);
    RUN(up);
    pt_drain();
    CHECK_STR(pt_shape(pl_wins->tree), "1 .2 .3 .4 10 5 6 7 8 9");
    RUN(after);
    pt_drain();
    CHECK_STR(get(10, PF_AFTER), "2");
    RUN(done);
    pt_drain();
    CHECK_STR(get(10, PF_STATUS), "done");
    pt_go(5);
    RUN(del);
    pt_drain();
    CHECK_EQ(rec_count(pl_wins->book->set), 9);
    RUN(undo);
    pt_drain();
    CHECK_EQ(rec_count(pl_wins->book->set), 10);
    pt_end();
}

int main(int argc, char **argv)
{
    pt_main(argc, argv);
    GT_RUN(test_screens);
    GT_RUN(test_colleagues);
    GT_RUN(test_keys);
    tk_end();
    return GT_END();
}
