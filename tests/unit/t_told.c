/* t_told.c -- what the user is told of a document that several people change
 * (src/app/appshare.c): on the last line, bold, while he goes on typing; and the box
 * with the progress when taking back takes long. */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "guscore.h"
#include "gusedit.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appshare.h"
#include "t_xf.h"

static const GusModule last = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &last };

static u8 op[DOC_OP_MAX];
static u32 now;
static int boxes, compares, joins, step;

static void none(Doc *d) { }
static void no_change(Doc *d, int who) { }
static int no_others(Doc *d, int who, int after) { return 1; }
static u32 all_of(Doc *d) { return doc_type(d)->checksum(doc_model(d)); }
static int fine(Doc *d) { return 1; }
static void took(int c) { }

static const XfType plain = {
    "write", &ed_doctype_write, none, none, no_change, no_others, all_of, fine,
    took, none
};

static int is_loud(void)
{
    const ScrAttr a = tui_attr(TR_ERROR);
    const ScrCell *c;
    int x, n = 0;

    for (x = 1; x < 20; x++) {
        c = scr_mem_cell(x, scr_rows() - 1);
        n += (c->mono & SCR_BOLD) && c->color == SCR_ATTR_COLOR(a);
    }
    return n == 19;
}

/* The last line shows it, and as what must not be missed or as usual. */
static void line(const char *want, int loud)
{
    char buf[100];

    tui_update();
    gus_strlcpy(buf, tk_row(scr_rows() - 1) + 1, sizeof buf);
    buf[GUS_MIN(strlen(buf), strlen(want))] = 0;
    CHECK_STR(buf, want);
    CHECK_EQ(is_loud(), loud);
}

static DocTold told(int what, int why, int steps, const char *who)
{
    DocTold t;

    memset(&t, 0, sizeof t);
    t.what = (u8)what;
    t.why = (u8)why;
    t.steps = (u16)steps;
    t.who = who;
    return t;
}

static void lost(Doc *d, int what, const char *who, const char *where,
                 const char *of, const char *was)
{
    DocTold t = told(DOC_L_NOTE, 0, 0, "");
    DocNote n;

    memset(&n, 0, sizeof n);
    n.what = (u8)what;
    gus_strlcpy(n.who, who, sizeof n.who);
    gus_strlcpy(n.where, where, sizeof n.where);
    gus_strlcpy(n.of, of, sizeof n.of);
    gus_strlcpy(n.was, was, sizeof n.was);
    t.note = &n;
    app_told(NULL, d, &t);
}

static void t_words(void)
{
    DocTold t;
    Doc *d;
    int i;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(doc_save_as(d, "plan.gw"), GE_OK);
    CHECK(tk_open_mem(100, 25));
    lost(d, DOC_LOST_VALUE, "bob", "B7", "", "1,250");
    line("B7 WAS OVERWRITTEN by bob (yours was: 1,250)", 1);
    lost(d, DOC_LOST_VALUE, "", "Phone", "Ada", "");
    line("Phone of Ada WAS OVERWRITTEN by somebody else and 1 more", 1);
    CHECK_STR(app_note(0), "Phone of Ada WAS OVERWRITTEN by somebody else");
    os_sleep(1100);
    lost(d, DOC_LOST_PLACE, "bob", "B7", "", "12");
    line("B7 WAS DELETED by bob, with your entry (yours was: 12)", 1);
    os_sleep(1100);
    lost(d, DOC_LOST_PLACE, "bob", "Phone", "Ada", "");
    line("Ada WAS DELETED by bob, with your Phone", 1);
    os_sleep(1100);
    lost(d, DOC_LOST_SHEET, "bob", "B7", "Costs", "");
    line("Costs WAS DELETED by bob, with your changes", 1);
    os_sleep(1100);
    lost(d, DOC_LOST_SET, "bob", "print", "", "A1:C3");
    line("print WAS CHANGED by bob, too: your setting is gone (yours was: A1:C3)",
         1);
    os_sleep(1100);
    lost(d, DOC_LOST_COMMENT, "bob", "", "", "");
    line("YOUR COMMENT WAS OVERWRITTEN by bob", 1);
    /* As long as they can be: nothing runs over. */
    for (i = 0; i < 3; i++)
        lost(d, 1 + i, "1234567890123456", "123456789012345678901",
             "1234567890123456789", "1234567890123456789");
    tui_update();
    t = told(DOC_L_BACK, 0, 3, "bob");
    app_told(NULL, d, &t);
    line("YOUR LAST 3 CHANGES WERE DROPPED: bob also edited content", 1);
    CHECK_STR(app_note(0), "YOUR LAST 3 CHANGES WERE DROPPED: bob also edited content");
    t = told(DOC_L_BACK, 0, 1, "bob");
    app_told(NULL, d, &t);
    line("YOUR LAST CHANGE WAS DROPPED: bob also edited content", 1);
    CHECK_STR(app_note(0), "YOUR LAST CHANGE WAS DROPPED: bob also edited content");
    t = told(DOC_L_BACK, -GE_PERM, 3, "");
    app_told(NULL, d, &t);
    line("YOUR LAST 3 CHANGES WERE DROPPED by the server:", 1);
    t = told(DOC_L_BACK, -GE_PERM, 1, "");
    app_told(NULL, d, &t);
    line("YOUR LAST CHANGE WAS DROPPED by the server:", 1);
    for (i = DOC_L_BROKEN; i <= DOC_L_STALE; i++) {
        t = told(i, 0, 0, "");
        app_told(NULL, d, &t);
        line("plan.gw COMES ANEW from the server:", 1);
    }
    t = told(DOC_L_STALE, 0, 0, "");
    t.name = "x/plan-1.gw";
    app_told(NULL, d, &t);
    line("plan.gw COMES ANEW from the server. YOUR VERSION IS IN plan-1.gw", 1);
    /* After he was away. */
    t = told(DOC_L_MERGED, 0, 12, "");
    t.lost = 2;
    t.name = "x/plan-1.gw";
    app_told(NULL, d, &t);
    line("2 CHANGES OF YOURS ARE NOT IN plan.gw. YOUR VERSION IS IN plan-1.gw",
         1);
    t.lost = 1;
    t.name = NULL;
    app_told(NULL, d, &t);
    line("1 CHANGE OF YOURS IS NOT IN plan.gw, as you chose", 1);
    t = told(DOC_L_LATER, -GE_NOMEM, 0, "");
    app_told(NULL, d, &t);
    line("plan.gw IS NOT TOGETHER with that of the others yet: there is not "
         "enough memory.", 1);
    t = told(DOC_L_LATER, -GE_CANCEL, 0, "");
    app_told(NULL, d, &t);
    line("plan.gw is not together with that of the others yet. Your work is", 0);
    t = told(DOC_L_MERGED, 0, 12, "");
    t.theirs = 7;
    t.both = 1;
    app_told(NULL, d, &t);
    line("plan.gw: 12 changes of yours are in, and 7 of others, 1 in the same "
         "place", 0);
    /* His own key. */
    t = told(DOC_L_GONE, 0, 0, "");
    app_told(NULL, d, &t);
    line("Nothing of this change is left to undo", 0);
    /* The next message is as any. */
    t = told(DOC_L_STALE, 0, 0, "");
    app_told(NULL, d, &t);
    tui_status_msg("Saved");
    line("Saved", 0);
    tk_close();
    doc_discard(d);
}

/* In the middle of a batch of a colleague, without a box, and typing goes on. */
static void t_live(void)
{
    int i;

    CHECK(tk_open_mem(100, 25));
    xf = &plain;
    xf_strict = 1;
    xf_told = app_told;
    app_notes_clear();
    CHECK(xf_open(2));
    CHECK_EQ(doc_apply(xf_c[0].d, op, tx_op_prop(op, sizeof op, "title",
                       "red"), 0), GE_OK);
    CHECK_EQ(doc_apply(xf_c[1].d, op, tx_op_prop(op, sizeof op, "title",
                       "blue"), 0), GE_OK);
    xf_send(0);
    xf_send(1);
    xf_quiet();
    CHECK(!tui_in_modal());
    line("title WAS CHANGED by bob, too: your setting is gone (yours was: red)",
         1);
    /* It is there for a moment even if he types. */
    tui_status_key();
    tui_status_idle();
    line("title WAS CHANGED by bob", 1);
    for (i = 0; i < 4; i++)
        tui_status_tick();
    CHECK(!tui_status_said());          /* then it goes in a pause */
    xf_same();
    app_notes_clear();
    xf_close();
    tk_close();
}

/* A machine on which each look at the clock takes `step` ms. */
static u32 slow(void)
{
    if (dt_sees("Dropping what the server refused"))
        boxes++;
    compares += dt_sees("Comparing your work with that of the others");
    joins += dt_sees("Putting your work together");
    now += (u32)step;
    return now;
}

static void t_slow(void)
{
    u32 (*const was)(void) = tui_progress_clock;
    int i, pass;

    CHECK(tk_open_mem(100, 25));
    doc_progress_set(app_doc_progress);
    tui_progress_clock = slow;
    for (pass = 0; pass < 2; pass++) {
        step = pass == 0 ? 0 : 60;
        boxes = 0;
        app_notes_clear();
        CHECK(xf_open(1));
        for (i = 0; i < 1000; i++)      /* one operation for the server */
            CHECK_EQ(doc_apply(xf_c[0].d, op, tx_op_insert(op, sizeof op,
                     (u32)i, (const u8 *)"a", 1, 0), i ? DOC_JOIN : 0), GE_OK);
        xf_send(0);
        xf_refuse = GE_PERM;
        xf_quiet();
        xf_same();
        CHECK_EQ(tx_len(((const TxDoc *)doc_model(xf_c[0].d))->text), 1);
        CHECK(pass == 0 ? boxes == 0 : boxes > 3);
        tui_update();
        CHECK(!dt_sees("Dropping"));
        line("YOUR LAST CHANGE WAS DROPPED by the server:", 1);
        app_notes_clear();
        xf_close();
    }
    tui_progress_clock = was;
    doc_progress_set(NULL);
    tk_close();
}

/* Away for long: a box for each of the two parts, if they take long. */
static void t_long(void)
{
    u32 (*const was)(void) = tui_progress_clock;
    int i, pass;

    CHECK(tk_open_mem(100, 25));
    doc_progress_set(app_doc_progress);
    tui_progress_clock = slow;
    for (pass = 0; pass < 2; pass++) {
        step = pass == 0 ? 0 : 60;
        compares = joins = 0;
        app_notes_clear();
        xf_strict = 1;
        CHECK(xf_open(2));
        xf_break(0);
        for (i = 0; i < 80; i++) {
            CHECK_EQ(doc_apply(xf_c[0].d, op, tx_op_insert(op, sizeof op, 0,
                     (const u8 *)"a", 1, 0), 0), GE_OK);
            CHECK_EQ(doc_apply(xf_c[1].d, op, tx_op_insert(op, sizeof op,
                     (u32)i, (const u8 *)"b", 1, 0), 0), GE_OK);
            xf_send(1);
            xf_server_step();
            xf_client_step(1);
        }
        xf_quiet();
        xf_same();
        CHECK_EQ(tx_len(((const TxDoc *)doc_model(xf_c[0].d))->text), 161);
        CHECK(pass == 0 ? compares + joins == 0 : compares > 3 && joins > 3);
        tui_update();
        CHECK(!dt_sees("your work"));
        line(": 80 changes of yours are in, and 80 of othe", 0);
        app_notes_clear();
        xf_close();
    }
    tui_progress_clock = was;
    doc_progress_set(NULL);
    tk_close();
}

/* What does not go together: keep a copy, drop it, or not now. */
static void asks(void)
{
    CHECK(dt_sees("5 changes of yours on sheet Costs cannot be put together"));
    CHECK(dt_sees("Keep your version as BOOK-1.gc, or drop them?"));
}

static void asks_one(void)
{
    CHECK(dt_sees("1 change of yours cannot be put together"));
    CHECK(dt_sees("or drop it?"));
}

static void t_choice(void)
{
    static const Step keep[] = { { 0, 0, asks }, { SK_ENTER, 0, 0 } };
    static const Step drop[] = { { 0, 0, asks }, { SK_ALT | 'd', 0, 0 } };
    static const Step wait[] = { { 0, 0, asks_one }, { SK_ESC, 0, 0 } };
    DocAsk a;

    CHECK(tk_open_mem(80, 25));
    memset(&a, 0, sizeof a);
    a.steps = 5;
    gus_strlcpy(a.of, "Costs", sizeof a.of);
    a.name = "BOOK-1.gc";
    SCRIPT(keep);
    CHECK_EQ(app_merge_ask(NULL, NULL, &a), DOC_ASK_KEEP);
    SCRIPT(drop);
    CHECK_EQ(app_merge_ask(NULL, NULL, &a), DOC_ASK_DROP);
    a.steps = 1;
    a.of[0] = '\0';
    SCRIPT(wait);
    CHECK_EQ(app_merge_ask(NULL, NULL, &a), DOC_ASK_LATER);
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(t_words);
    GT_RUN(t_live);
    GT_RUN(t_slow);
    GT_RUN(t_long);
    GT_RUN(t_choice);
    app_notes_clear();
    tk_end();
    return GT_END();
}
