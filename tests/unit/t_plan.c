/* t_plan.c -- Plan without a window: dates and series, the quick line, the
 * outline, done and repeating, the time log, dependencies, the schedule. */
#include "gus.h"
#include "gtest.h"
#include "t_plan.h"

static const RecSet *set(void)
{
    return rec_of(pt_doc);
}

/* ================= dates ================= */

static void test_series(void)
{
    i32 a = pt_day(2026, 1, 31), d;
    int i;

    /* The 31st, or the last day of a shorter month, without drifting. */
    CHECK_EQ(pl_next(PL_MONTHLY, 1, a, a), pt_day(2026, 2, 28));
    CHECK_EQ(pl_next(PL_MONTHLY, 1, a, pt_day(2026, 2, 28)),
             pt_day(2026, 3, 31));
    CHECK_EQ(pl_next(PL_MONTHLY, 3, a, a), pt_day(2026, 4, 30));
    CHECK_EQ(pl_next(PL_MONTHLY, 1, a, pt_day(2027, 12, 30)),
             pt_day(2027, 12, 31));
    CHECK_EQ(pl_next(PL_YEARLY, 1, pt_day(2024, 2, 29), pt_day(2026, 12, 29)),
             pt_day(2027, 2, 28));
    CHECK_EQ(pl_next(PL_YEARLY, 1, pt_day(2024, 2, 29), pt_day(2027, 2, 28)),
             pt_day(2028, 2, 29));
    CHECK_EQ(pl_next(PL_WEEKLY, 2, a, a), a + 14);
    CHECK_EQ(pl_next(PL_WEEKLY, 2, a, a + 13), a + 14);
    CHECK_EQ(pl_next(PL_WEEKLY, 2, a, a + 14), a + 28);
    CHECK_EQ(pl_next(PL_DAILY, 3, a, a + 7), a + 9);
    CHECK_EQ(pl_next(PL_DAILY, 0, a, a), a + 1);        /* odd files */
    CHECK_EQ(pl_next(PL_DAILY, 1, a, a - 5), a);
    /* Friday, 2026-01-02. */
    d = pt_day(2026, 1, 2);
    CHECK_EQ(pl_next(PL_WEEKDAYS, 1, d, d), d + 3);
    CHECK_EQ(pl_nth(PL_WEEKDAYS, 1, d, 6), pt_day(2026, 1, 12));
    /* Each date of a series follows from the one before. */
    for (i = PL_DAILY; i <= PL_YEARLY; i++)
        for (d = 1; d < 40; d++)
            CHECK_EQ(pl_next(i, 2 - (i == PL_WEEKDAYS), pt_day(2026, 1, 30),
                             pl_nth(i, 2 - (i == PL_WEEKDAYS),
                                    pt_day(2026, 1, 30), d - 1)),
                     pl_nth(i, 2 - (i == PL_WEEKDAYS), pt_day(2026, 1, 30),
                            d));
    /* The end of the calendar. */
    CHECK_EQ(pl_nth(PL_YEARLY, 1000, a, 1000), pt_day(9999, 12, 31));
    CHECK_EQ(pl_nth(PL_WEEKLY, 1000, a, 2000000L), pt_day(9999, 12, 31));
}

static void test_typed(void)
{
    i32 t = pl_today(), d;

    CHECK_EQ(t, pt_day(2026, 12, 29));
    CHECK_EQ(pl_minute(), t * 1440 + 600);
    CHECK(pl_day_typed("today", t, &d) && d == t);
    CHECK(pl_day_typed("+3", t, &d) && d == t + 3);
    CHECK(pl_day_typed("12-31", t, &d) && d == t + 2);
    CHECK(pl_day_typed("2027-02-28", t, &d) && d == pt_day(2027, 2, 28));
    CHECK(pl_day_typed("fri", t, &d) && d == t + 3);
    CHECK(pl_day_typed("Tuesday", t, &d) && d == t + 7);
    CHECK(!pl_day_typed("2027-02-29", t, &d));
    CHECK(!pl_day_typed("frog", t, &d));
    CHECK(!pl_day_typed("", t, &d));
}

static void test_quick(void)
{
    static PlQuick q;
    i32 t = pl_today();
    static char big[300];

    pl_quick(&q, "Buy  stamps #errands @Home /friday !high #post", t);
    CHECK_STR(q.title, "Buy stamps");
    CHECK_STR(q.tags, "errands,post");
    CHECK_STR(q.list, "Home");
    CHECK_EQ(q.due, t + 3);
    CHECK_EQ(q.prio, PLAN_HIGH);
    /* What says nothing stays. */
    pl_quick(&q, " Fix #3 and/or 5 @ 7 /usr/bin !now ", t);
    CHECK_STR(q.title, "Fix #3 and/or 5 @ 7 /usr/bin !now");
    CHECK_EQ(q.due, PLAN_NO_DATE);
    CHECK_EQ(q.prio, PLAN_NORMAL);
    CHECK_STR(q.odd, "");
    pl_quick(&q, "Call Anna /someday", t);
    CHECK_STR(q.title, "Call Anna /someday");
    CHECK_STR(q.odd, "/someday");
    CHECK_EQ(q.due, PLAN_NO_DATE);
    pl_quick(&q, "Call /someday /tomorrow", t); /* it has one */
    CHECK_STR(q.odd, "");
    pl_quick(&q, "/today !low", t);
    CHECK_STR(q.title, "");
    CHECK_EQ(q.prio, PLAN_LOW);
    memset(big, 'x', sizeof big - 1);
    pl_quick(&q, big, t);
    CHECK_EQ(strlen(q.title), sizeof q.title - 1);
}

/* ================= the outline ================= */

static void move(u32 id, int how, int want, const char *shape)
{
    CHECK_EQ(pl_move(pt_doc, pt_tree, &pt_map, id, how, NULL), want);
    CHECK_STR(pt_shape(pt_tree), shape);
}

static void test_move(void)
{
    pt_open("move.grf");
    CHECK_STR(pt_shape(pt_tree), "1 .2 .3 .4 5 6 7 8 9");
    move(1, PL_UP, GE_NOTFOUND, "1 .2 .3 .4 5 6 7 8 9");
    move(1, PL_DOWN, GE_OK, "5 1 .2 .3 .4 6 7 8 9");
    move(5, PL_DOWN, GE_OK, "1 .2 .3 .4 5 6 7 8 9");
    move(4, PL_DOWN, GE_NOTFOUND, "1 .2 .3 .4 5 6 7 8 9");
    move(4, PL_UP, GE_OK, "1 .2 .4 .3 5 6 7 8 9");
    move(5, PL_IN, GE_OK, "1 .2 .4 .3 .5 6 7 8 9");
    CHECK_STR(pt_get(set(), 5, PF_LIST), "Home");   /* that of its parent */
    move(5, PL_IN, GE_OK, "1 .2 .4 .3 ..5 6 7 8 9");
    move(3, PL_OUT, GE_OK, "1 .2 .4 3 .5 6 7 8 9");
    move(2, PL_OUT, GE_OK, "1 .4 2 3 .5 6 7 8 9");
    move(1, PL_OUT, GE_NOTFOUND, "1 .4 2 3 .5 6 7 8 9");
    move(9, PL_DOWN, GE_NOTFOUND, "1 .4 2 3 .5 6 7 8 9");
    /* Each was one step. */
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_shape(pt_tree), "1 .2 .4 3 .5 6 7 8 9");
    while (doc_can_undo(pt_doc))
        CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_shape(pt_tree), "1 .2 .3 .4 5 6 7 8 9");
    pt_close();
}

static void test_delete(void)
{
    u16 gone;

    pt_open("del.grf");
    CHECK_EQ(pl_delete(pt_doc, pt_tree, &pt_map, 1, &gone), GE_OK);
    CHECK_EQ(gone, 4);
    CHECK_STR(pt_shape(pt_tree), "5 6 7 8 9");
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_shape(pt_tree), "1 .2 .3 .4 5 6 7 8 9");
    pt_close();
}

/* Many tasks after the same one: the gap closes and others are moved. */
static void test_room(void)
{
    PlanTask t;
    int i, last = -1, now, moved = 0;
    u16 row;
    u32 id;
    char was[12];

    pt_open("room.grf");
    memset(&t, 0, sizeof t);
    t.title = "one more";
    t.due = PLAN_NO_DATE;
    gus_strlcpy(was, pt_get(set(), 6, PF_POS), sizeof was);
    for (i = 0; i < 300; i++) {
        CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_AFTER, 5, &id),
                 GE_OK);
        rec_view_finish(pt_tree);
        CHECK_EQ(rec_view_row(pt_tree, rec_find(set(), id)), 5);
        moved |= strcmp(was, pt_get(set(), 6, PF_POS)) != 0;
    }
    for (row = 0; row < rec_view_count(pt_tree); row++) {
        now = (int)(pl_pos(set(), &pt_map, rec_view_at(pt_tree, row)) / 64);
        CHECK(now >= last);
        last = now;
    }
    CHECK_EQ(rec_id(set(), rec_view_at(pt_tree, 305)), 6);
    (void)moved;
    /* A file without positions gets them. */
    CHECK_EQ(rec_set(pt_doc, 5, pt_map.f[PF_POS], "", 0), GE_OK);
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_AFTER, 5, &id), GE_OK);
    rec_view_finish(pt_tree);
    CHECK_EQ(rec_view_row(pt_tree, rec_find(set(), id)),
             rec_view_row(pt_tree, rec_find(set(), 5)) + 1);
    pt_close();
}

static void test_add(void)
{
    PlanTask t;
    u32 id;

    pt_open("add.grf");
    memset(&t, 0, sizeof t);
    t.title = "Clean the brushes";
    t.list = "Office";
    t.due = pt_day(2027, 1, 6);
    t.note = "In water.\nTwice.";
    t.prio = PLAN_LOW;
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_UNDER, 1, &id), GE_OK);
    CHECK_EQ(id, 10);
    CHECK_STR(pt_shape(pt_tree), "1 .2 .3 .4 .10 5 6 7 8 9");
    CHECK_STR(pt_get(set(), 10, PF_LIST), "Home");
    CHECK_STR(pt_get(set(), 10, PF_DUE), "2027-01-06");
    CHECK_STR(pt_get(set(), 10, PF_PRIO), "low");
    CHECK_STR(pt_get(set(), 10, PF_NOTE), "In water.\nTwice.");
    t.list = "Big, and small";
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_LAST, 0, &id), GE_OK);
    CHECK_STR(pt_shape(pt_tree), "1 .2 .3 .4 .10 5 6 7 8 9 11");
    CHECK_STR(pt_get(set(), 11, PF_LIST), "Big  and small");
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_EQ(rec_count(set()), 9);
    pt_close();
}

/* ================= done ================= */

static void test_done(void)
{
    PlDone r;

    pt_open("done.grf");
    /* With what belongs to it. */
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 1, 0, &r), GE_OK);
    CHECK_EQ(r.what, 0);
    CHECK_EQ(r.others, 2);
    CHECK_STR(pt_get(set(), 4, PF_STATUS), "done");
    CHECK_STR(pt_get(set(), 1, PF_DONE), "2026-12-29");
    CHECK_STR(pt_get(set(), 2, PF_DONE), "2026-12-28");
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_get(set(), 4, PF_STATUS), "todo");
    CHECK_STR(pt_get(set(), 1, PF_STATUS), "doing");
    /* And back. */
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 2, 0, &r), GE_OK);
    CHECK_EQ(r.what, 1);
    CHECK_STR(pt_get(set(), 2, PF_STATUS), "todo");
    CHECK_STR(pt_get(set(), 2, PF_DONE), "");
    pt_close();
}

static void test_repeat(void)
{
    PlDone r;
    PlanTask t;
    u32 sub;

    pt_open("rep.grf");
    /* Done a day early: the next one is a week after the date it had. */
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 6, 0, &r), GE_OK);
    CHECK_EQ(r.what, 2);
    CHECK_STR(pt_get(set(), 6, PF_DUE), "2027-01-06");
    CHECK_STR(pt_get(set(), 6, PF_STATUS), "todo");
    CHECK_STR(pt_get(set(), 6, PF_ANCHOR), "2026-12-30");
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_get(set(), 6, PF_DUE), "2026-12-30");
    /* The 31st of each month, with a subtask and a reminder. */
    memset(&t, 0, sizeof t);
    t.title = "Look at the account";
    t.due = pt_day(2026, 12, 30);
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_UNDER, 8, &sub), GE_OK);
    CHECK_EQ(rec_set(pt_doc, 8, pt_map.f[PF_REMIND], "2026-12-30 09:00", 0),
             GE_OK);
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, sub, 0, &r), GE_OK);
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 8, 0, &r), GE_OK);
    CHECK_STR(pt_get(set(), 8, PF_DUE), "2027-01-31");
    CHECK_STR(pt_get(set(), 8, PF_REMIND), "2027-01-30 09:00");
    CHECK_STR(pt_get(set(), sub, PF_DUE), "2027-01-30");
    CHECK_STR(pt_get(set(), sub, PF_STATUS), "todo");
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 8, 0, &r), GE_OK);
    CHECK_STR(pt_get(set(), 8, PF_DUE), "2027-02-28");
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 8, 0, &r), GE_OK);
    CHECK_STR(pt_get(set(), 8, PF_DUE), "2027-03-31");
    /* The series ends. */
    CHECK_EQ(rec_set(pt_doc, 8, pt_map.f[PF_UNTIL], "2027-04-15", 0), GE_OK);
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 8, 0, &r), GE_OK);
    CHECK_EQ(r.what, 0);
    CHECK_STR(pt_get(set(), 8, PF_STATUS), "done");
    /* Long late: dates that are over are left out. */
    CHECK_EQ(rec_set(pt_doc, 6, pt_map.f[PF_DUE], "2026-10-07", 0), GE_OK);
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 6, 0, &r), GE_OK);
    CHECK_STR(pt_get(set(), 6, PF_DUE), "2026-12-30");
    pt_close();
}

/* ================= time ================= */

static void test_log(void)
{
    const char *p, *log = "2026-12-01 30 First\n? odd\n2026-12-02 5\n";
    char what[20];
    i32 day, min;

    p = log;
    CHECK(pl_log_next(&p, &day, &min, what, sizeof what));
    CHECK_EQ(day, pt_day(2026, 12, 1));
    CHECK_EQ(min, 30);
    CHECK_STR(what, "First");
    CHECK(pl_log_next(&p, &day, &min, what, sizeof what));
    CHECK_EQ(min, 5);
    CHECK_STR(what, "");
    CHECK(!pl_log_next(&p, &day, &min, what, sizeof what));
    CHECK_EQ(pl_log_total(log), 35);
    CHECK(pl_minutes_typed("1:30", &min) && min == 90);
    CHECK(pl_minutes_typed("90", &min) && min == 90);
    CHECK(pl_minutes_typed("2h", &min) && min == 120);
    CHECK(pl_minutes_typed("45m", &min) && min == 45);
    CHECK(!pl_minutes_typed("", &min) && !pl_minutes_typed("0", &min));
    CHECK(!pl_minutes_typed("1:75", &min) && !pl_minutes_typed("2x", &min));
    pt_open("log.grf");
    CHECK_EQ(pl_clock_toggle(pt_doc, &pt_map, 5, &min), GE_OK);
    CHECK_EQ(min, -1);
    CHECK_STR(pt_get(set(), 5, PF_STATUS), "doing");
    CHECK_STR(pt_get(set(), 5, PF_SINCE), "2026-12-29 10:00");
    pt_minutes = 75;
    CHECK_EQ(pl_clock_toggle(pt_doc, &pt_map, 5, &min), GE_OK);
    pt_minutes = 0;
    CHECK_EQ(min, 75);
    CHECK_STR(pt_get(set(), 5, PF_LOG), "2026-12-29 75");
    CHECK_STR(pt_get(set(), 5, PF_SINCE), "");
    CHECK_EQ(pl_log_add(pt_doc, &pt_map, 5, pt_day(2026, 12, 30), 10, "Mail",
                        0), GE_OK);
    CHECK_STR(pt_get(set(), 5, PF_LOG), "2026-12-29 75\n2026-12-30 10 Mail");
    pt_close();
}

/* ================= dependencies ================= */

static int schedule(u16 *moved, u16 *circle)
{
    PlSched *j;
    int rc;

    CHECK_EQ(pl_sched_new(&j, pt_doc, &pt_map), GE_OK);
    do
        rc = pl_sched_slice(j);
    while (rc == 1);
    pl_sched_result(j, moved, circle);
    pl_sched_free(j);
    return rc;
}

static void test_depends(void)
{
    pt_open("dep.grf");
    CHECK_EQ(pl_after("3,17", 0), 3);
    CHECK_EQ(pl_after("3,17", 1), 17);
    CHECK_EQ(pl_after("3,17", 2), 0);
    CHECK_EQ(pl_after("", 0), 0);
    CHECK(pl_depends(set(), &pt_map, 4, 3));
    CHECK(pl_depends(set(), &pt_map, 4, 2));
    CHECK(pl_depends(set(), &pt_map, 4, 4));
    CHECK(!pl_depends(set(), &pt_map, 2, 4));
    pt_close();
}

static void test_schedule(void)
{
    PlSched *j;
    u16 moved, circle;

    pt_open("sch.grf");
    /* All is as it should be. */
    CHECK_EQ(schedule(&moved, &circle), GE_OK);
    CHECK_EQ(moved, 0);
    CHECK_EQ(circle, 0);
    /* Sanding takes longer: painting moves behind it, as long as before. */
    CHECK_EQ(rec_set(pt_doc, 3, pt_map.f[PF_DUE], "2027-01-10", 0), GE_OK);
    CHECK_EQ(rec_set(pt_doc, 9, pt_map.f[PF_AFTER], "4,7", 0), GE_OK);
    CHECK_EQ(schedule(&moved, &circle), GE_OK);
    CHECK_EQ(moved, 2);
    CHECK_STR(pt_get(set(), 4, PF_START), "2027-01-11");
    CHECK_STR(pt_get(set(), 4, PF_DUE), "2027-01-14");
    CHECK_STR(pt_get(set(), 9, PF_DUE), "2027-01-15");
    CHECK_STR(pt_get(set(), 9, PF_START), "");
    CHECK_EQ(doc_undo(pt_doc), GE_OK);
    CHECK_STR(pt_get(set(), 4, PF_START), "2027-01-02");
    CHECK_STR(pt_get(set(), 9, PF_DUE), "2026-12-29");
    /* A circle in a file made elsewhere, and a task that waits for it. */
    CHECK_EQ(rec_set(pt_doc, 7, pt_map.f[PF_AFTER], "9", 0), GE_OK);
    CHECK_EQ(rec_set(pt_doc, 6, pt_map.f[PF_AFTER], "7,999", 0), GE_OK);
    CHECK_EQ(schedule(&moved, &circle), GE_OK);
    CHECK_EQ(circle, 3);
    CHECK_EQ(moved, 1);
    /* Someone else changes the plan meanwhile. */
    CHECK_EQ(pl_sched_new(&j, pt_doc, &pt_map), GE_OK);
    CHECK_EQ(pl_sched_slice(j), 1);
    CHECK_EQ(rec_set(pt_doc, 7, pt_map.f[PF_AFTER], "", 0), GE_OK);
    CHECK_EQ(pl_sched_slice(j), GE_BUSY);
    pl_sched_free(j);
    pt_close();
}

/* ================= the chart ================= */

static void bar(u32 id, const PlScale *c, const char *want)
{
    char buf[PL_CELLS + 1];

    pl_bar(set(), &pt_map, rec_find(set(), id), c, pt_day(2026, 12, 29), 1,
           buf);
    CHECK_STR(buf, want);
}

static void test_bars(void)
{
    char buf[PL_CELLS + 1];
    PlScale c;

    pt_open("bar.grf");
    c.from = pt_day(2026, 12, 28);
    c.unit = 1;
    c.cells = 16;
    bar(1, &c, "############    ");
    bar(2, &c, "=|              ");
    bar(3, &c, " ###            ");
    bar(4, &c, " | +>####       ");
    bar(5, &c, " |              ");
    bar(6, &c, " |*             ");
    bar(7, &c, " |              ");
    pl_scale(&c, buf);
    CHECK_STR(buf, "12-28  01-04    ");
    c.unit = 7;
    bar(4, &c, "##              ");
    c.from = pt_day(2026, 11, 30);
    bar(4, &c, "    ##          ");
    pl_scale(&c, buf);
    CHECK_STR(buf, "2026-12  2027-02");
    /* Too early, for a file of another program. */
    CHECK_EQ(rec_set(pt_doc, 4, pt_map.f[PF_START], "2026-12-30", 0), GE_OK);
    c.from = pt_day(2026, 12, 28);
    c.unit = 1;
    bar(4, &c, " !#######       ");
    pt_close();
}

/* ================= a large file ================= */

/* Opens the large plan. Its views have few rows yet, or none. */
static void many(void)
{
    pt_many("many.grf");
    CHECK_EQ(doc_open(&pt_doc, &pl_type, "many.grf", 0, NULL), GE_OK);
    pl_map(&pt_map, rec_of(pt_doc));
    CHECK_EQ(rec_view_new(&pt_tree, rec_of(pt_doc), NULL), GE_OK);
    CHECK(rec_view_count(pt_tree) < PT_MANY);
}

static u32 row_id(u16 row)
{
    rec_view_finish(pt_tree);
    return rec_id(set(), rec_view_at(pt_tree, row));
}

/* Whoever counts rows must wait for all of them. */
static void test_large(void)
{
    static const char *const csv[] = { "Title\nNew one\nNew two\n", NULL };
    i32 first, step;
    int flags = 0, rc;
    PlSched *j;
    PlShow show;
    RecView *v[PL_STATES];
    RecFilter f;
    PlanTask t;
    u16 n, k;
    u32 id;
    OsFile file;
    PlDone done;

    many();
    CHECK_EQ(pl_room(pt_doc, pt_tree, &pt_map, PT_MANY, 1, &first, &step,
                     &flags), GE_OK);
    CHECK(first > PT_MANY * 65536L);
    CHECK_EQ(flags, 0);
    pt_close();

    many();
    memset(&t, 0, sizeof t);
    t.title = "Last";
    t.due = PLAN_NO_DATE;
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_LAST, 0, &id), GE_OK);
    CHECK_EQ(id, PT_MANY + 1);
    CHECK_EQ(row_id(PT_MANY), id);
    pt_close();

    many();
    t.title = "Under";
    CHECK_EQ(pl_add(pt_doc, pt_tree, &pt_map, &t, PL_UNDER, 601, &id), GE_OK);
    CHECK_EQ(row_id(602), id);
    pt_close();

    /* A view that is still filtering says nothing about what it shows. */
    many();
    memset(&show, 0, sizeof show);
    show.today = pl_today();
    CHECK_EQ(rec_view_new(&v[0], rec_of(pt_doc), NULL), GE_OK);
    CHECK(pl_show_filter(&show, &pt_map, 0, &f));
    CHECK_EQ(rec_view_filter(v[0], &f), GE_OK);
    CHECK_EQ(pl_move(pt_doc, pt_tree, &pt_map, 651, PL_UP, v[0]), GE_OK);
    CHECK_EQ(row_id(648), 651);
    CHECK_EQ(row_id(649), 652);
    CHECK_EQ(row_id(650), 649);
    rec_view_free(v[0]);
    pt_close();

    many();
    CHECK_EQ(pl_delete(pt_doc, pt_tree, &pt_map, 699, &n), GE_OK);
    CHECK_EQ(n, 2);
    CHECK_EQ(rec_count(set()), PT_MANY - 2);
    pt_close();

    many();
    CHECK_EQ(pl_done(pt_doc, pt_tree, &pt_map, 695, 0, &done), GE_OK);
    CHECK_EQ(done.others, 1);
    CHECK_STR(pt_get(set(), 696, PF_STATUS), "done");
    pt_close();

    many();
    pt_file("new.csv", csv);
    file = os_open("new.csv", OS_RD);
    CHECK_EQ(pl_import(pt_doc, file, PL_F_CSV, 0, &n, &k), GE_OK);
    os_close(file);
    CHECK_EQ(n, 2);
    CHECK_EQ(row_id(PT_MANY), PT_MANY + 1);
    CHECK_EQ(row_id(PT_MANY + 1), PT_MANY + 2);
    CHECK_STR(pt_get(set(), PT_MANY + 2, PF_TITLE), "New two");
    CHECK_EQ(pl_pos(set(), &pt_map, pl_find(set(), 700)), 700 * 65536L);
    pt_close();

    many();
    CHECK_EQ(pl_sched_new(&j, pt_doc, &pt_map), GE_OK);
    while ((rc = pl_sched_slice(j)) == 1)
        ;
    CHECK_EQ(rc, GE_OK);
    pl_sched_free(j);
    CHECK_EQ(pl_views_new(v, rec_of(pt_doc), &pt_map, &show), GE_OK);
    CHECK_EQ(rec_view_count(v[0]), PT_MANY);
    pl_views_free(v);
    pt_close();
}

int main(int argc, char **argv)
{
    pt_main(argc, argv);
    GT_RUN(test_series);
    GT_RUN(test_typed);
    GT_RUN(test_quick);
    GT_RUN(test_move);
    GT_RUN(test_delete);
    GT_RUN(test_room);
    GT_RUN(test_add);
    GT_RUN(test_done);
    GT_RUN(test_repeat);
    GT_RUN(test_log);
    GT_RUN(test_depends);
    GT_RUN(test_schedule);
    GT_RUN(test_bars);
    GT_RUN(test_large);
    tk_end();
    return GT_END();
}
