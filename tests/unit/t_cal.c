/* t_cal.c -- the window of a calendar: moving, events and their dialogs,
 * repeating ones and their exceptions, undo, several calendars. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"

static u16 count(void)
{
    return rec_count(cl_wins->cal[0]->set);
}

static void test_moving(void)
{
    ca_book("m.grf");
    ca_tty("m.grf");
    CHECK_EQ(cl_wins->day, TODAY);
    ca_key(SK_LEFT);
    CHECK_EQ(cl_wins->day, TODAY - 1);
    ca_key(SK_UP);
    CHECK_EQ(cl_wins->day, TODAY - 8);
    ca_key(SK_PGDN);
    CHECK(dt_sees("January 2027"));
    ca_key(SK_PGUP);
    ca_goto("2024-02-29");
    CHECK(dt_sees("February 2024"));
    CHECK_EQ(cl_wins->day, 19782);
    ca_key(SK_PGDN);
    ca_key(SK_PGDN);
    CHECK(dt_sees("April 2024"));
    ca_goto("+1");
    CHECK_EQ(cl_wins->day, TODAY + 1);
    ca_key('t');
    CHECK_EQ(cl_wins->day, TODAY);
    /* The day: rows are events and empty hours. */
    ca_key(SK_ENTER);
    CHECK_EQ(cl_wins->view, CL_DAY);
    CHECK_STR(ca_cur(), "Team meeting");
    ca_key(SK_DOWN);
    CHECK_STR(ca_cur(), "");
    ca_key(SK_DOWN);
    ca_key(SK_DOWN);
    CHECK_STR(ca_cur(), "Lunch with Grace");
    ca_key('n');
    CHECK_EQ(cl_wins->day, TODAY + 1);
    CHECK_STR(ca_cur(), "Night train");
    ca_key('p');
    ca_key('w');
    CHECK_EQ(cl_wins->view, CL_WEEK);
    ca_key(SK_PGDN);
    CHECK_EQ(cl_wins->day, TODAY + 7);
    CHECK(dt_sees("Week 1:"));
    ca_key('a');
    CHECK_EQ(cl_wins->view, CL_AGENDA);
    ca_key('t');
    CHECK_STR(ca_cur(), "Team meeting");
    ca_key(SK_DOWN);
    CHECK_STR(ca_cur(), "Lunch with Grace");
    /* The time a year begins. */
    ca_goto("1899-12-31");
    CHECK(dt_sees("1899-12-31"));
    /* Two windows have numbers. */
    CHECK_EQ(tui_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    CHECK(strstr(tui_stat_msg, "New view of ") == tui_stat_msg);
    CHECK_STR(tui_win_title(cl_wins->win) +
              strlen(tui_win_title(cl_wins->win)) - 2, ":2");
    CHECK_STR(tui_win_title(cl_wins->next->win) +
              strlen(tui_win_title(cl_wins->next->win)) - 2, ":1");
    tui_win_close(cl_wins->win);
    CHECK(strchr(tui_win_title(cl_wins->win), ':') == NULL);
    ca_end();
}

/* New events through the dialog, and what it refuses. */
static void test_events(void)
{
    static const Step plain[] = {
        { 0, "\0337", 0 }, { 0, "Tea\tKew\t", 0 }, { 0, "\t", 0 },
        { 0, "1615", 0 }, { 0, "\r", 0 }
    };
    static const Step wrong[] = {
        { 0, "\0337", 0 }, { 0, "X\t\t\t25:99\r", 0 },  /* a message */
        { 0, "\r", 0 }, { 0, "9:00\t\t\t8:00\r", 0 }, { 0, "\r", 0 },
        { 0, "\033", 0 }
    };
    static const Step allday[] = {
        { 0, "\0337", 0 }, { 0, "Trip", 0 }, { 0, "\033a", 0 },
        { 0, "\033e+3\r", 0 }
    };
    static const Step notes[] = {
        { 0, "\033" "3", 0 }, { 0, "By train.", 0 }, { 0, "\033-", 0 }
    };

    ca_write("e.grf", ca_head, NULL);
    ca_tty("e.grf");
    CHECK_EQ(count(), 0);
    RUN(plain);
    ca_drain();
    CHECK_EQ(count(), 1);
    CHECK_STR(ca_get(1, CF_TITLE), "Tea");
    CHECK_STR(ca_get(1, CF_PLACE), "Kew");
    CHECK_STR(ca_get(1, CF_START), "2026-12-29 16:15");
    CHECK_STR(ca_get(1, CF_END), "2026-12-29 17:15");
    CHECK(ca_get(1, CF_UID)[0] != 0);
    RUN(wrong);
    ca_drain();
    CHECK_EQ(count(), 1);
    RUN(allday);
    ca_drain();
    CHECK_EQ(count(), 2);
    CHECK_STR(ca_get(2, CF_START), "2026-12-29");
    CHECK_STR(ca_get(2, CF_END), "2027-01-01");
    CHECK(dt_sees("..Trip"));
    ca_key('d');
    ca_key(SK_END);
    ca_key(SK_HOME);
    CHECK_STR(ca_cur(), "Trip");
    RUN(notes);
    ca_drain();
    CHECK_STR(ca_get(2, CF_NOTE), "By train.");
    CHECK(dt_sees("By train."));
    ca_cmd(CMD_CAL_DELETE);
    CHECK_EQ(count(), 1);
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(count(), 2);
    CHECK_STR(ca_cur(), "Trip");
    ca_cmd(CMD_EDIT_UNDO);              /* the notes */
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(count(), 1);
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(count(), 0);
    CHECK(!doc_modified(cl_wins->cal[0]->doc));
    ca_cmd(CMD_EDIT_REDO);
    CHECK_STR(ca_get(1, CF_TITLE), "Tea");
    ca_end();
}

/* A rule through the dialogs. */
static void test_repeat(void)
{
    static const Step weekly[] = {
        { 0, "\0337", 0 }, { 0, "Yoga", 0 }, { 0, "\033h", 0 },
        { 0, "\033v2", 0 }, { 0, "\033b", 0 }, { 0, "10\r", 0 },
        { 0, "\r", 0 }
    };

    ca_write("r.grf", ca_head, NULL);
    ca_tty("r.grf");
    RUN(weekly);
    ca_drain();
    CHECK_EQ(count(), 1);
    CHECK_STR(ca_get(1, CF_REPEAT), "FREQ=WEEKLY;INTERVAL=2;COUNT=10");
    ca_goto("2027-01-12");
    ca_key('d');
    CHECK_STR(ca_cur(), "Yoga");
    CHECK(dt_sees("every 2 weeks"));
    ca_goto("2027-01-05");
    CHECK_STR(ca_cur(), "");
    ca_goto("2027-05-04");              /* the tenth */
    CHECK_STR(ca_cur(), "Yoga");
    ca_goto("2027-05-18");
    CHECK_STR(ca_cur(), "");
    ca_end();
}

/* "other..." in the list of rules asks for one; Cancel leaves what was there. */
static void test_other(void)
{
    static const Step other[] = {
        { 0, "\0337", 0 }, { 0, "Yoga", 0 }, { 0, "\033h", 0 }, { 0, "ow", 0 },
        { 0, "\033v3", 0 }, { 0, "\r", 0 }, { 0, "\r", 0 }
    };
    static const Step leave[] = {
        { 0, "\0337", 0 }, { 0, "Chess", 0 }, { 0, "\033h", 0 }, { 0, "o", 0 },
        { 0, "\033", 0 }, { 0, "\r", 0 }
    };

    ca_write("o.grf", ca_head, NULL);
    ca_tty("o.grf");
    RUN(leave);
    ca_drain();
    CHECK_EQ(count(), 1);
    CHECK_STR(ca_get(1, CF_TITLE), "Chess");
    CHECK_STR(ca_get(1, CF_REPEAT), "");
    RUN(other);
    ca_drain();
    CHECK_EQ(count(), 2);
    CHECK_STR(ca_get(2, CF_REPEAT), "FREQ=WEEKLY;INTERVAL=3");
    ca_end();
}

/* 1 if all cells of an area have the colours of a selection, and the cursor is not
 * to be seen in it. */
static int marked(int x, int y, int cw, int ch)
{
    const TuiWin *win = cl_wins->win;
    int i, k, cx, cy, shape;

    tui_update();
    scr_mem_cursor(&cx, &cy, &shape);
    for (k = y; k < y + ch; k++)
        for (i = x; i < x + cw; i++)
            if (scr_cell(win->client.x0 + i, win->client.y0 + k)->color !=
                SCR_ATTR_COLOR(tui_attr(TR_TEXT_SEL)))
                return 0;
    return shape == 0;
}

static int day_marked(i32 day)
{
    int x, y, cw, ch;

    cl_cell(cl_wins, (int)(day - cl_wins->g.first), &x, &y, &cw, &ch);
    return marked(x, y, cw - 1, ch);
}

/* The highlight is one area: all of the day in the month, all of the line in the
 * other views. */
static void test_highlight(void)
{
    int x, y, cw, ch;

    ca_book("hl.grf");
    ca_mem("hl.grf");
    CHECK_EQ(cl_wins->view, CL_MONTH);
    CHECK(day_marked(TODAY) && !day_marked(TODAY - 1));
    CHECK(dt_sees("12 Lunch w"));               /* no minutes at a full hour */
    ca_cmd(CMD_EDIT_LEFT);
    CHECK(day_marked(TODAY - 1) && !day_marked(TODAY));
    tui_damage_all();
    CHECK(day_marked(TODAY - 1) && !day_marked(TODAY));
    ca_goto("2026-12-30");
    CHECK(dt_sees("22:15 Nigh"));
    CHECK(day_marked(TODAY + 1) && !day_marked(TODAY - 1));
    ca_goto("2027-02-03");
    CHECK(day_marked(TODAY + 36));
    ca_cmd(CMD_CAL_TODAY);
    ca_cmd(CMD_CAL_WEEK);
    cl_cell(cl_wins, (int)(TODAY - cl_wins->g.first), &x, &y, &cw, &ch);
    CHECK(marked(x, y, cw, 1) || marked(x, y + 1, cw, 1));
    ca_cmd(CMD_EDIT_DOWN);
    CHECK(marked(x, y + cl_wins->pick + 1, cw, 1));
    ca_cmd(CMD_CAL_AGENDA);
    CHECK(marked(0, CL_HEAD + cl_wins->cur - cl_wins->top,
                 tui_win_width(cl_wins->win), 1));
    ca_cmd(CMD_CAL_DAY);
    CHECK(marked(0, CL_HEAD + cl_wins->cur - cl_wins->top,
                 cl_right(cl_wins) ? cl_right(cl_wins) - 2
                                   : tui_win_width(cl_wins->win), 1));
    ca_end();
}

/* One date of a series, and all of them. */
static i32 day_of(const char *text)
{
    i32 day = 0;

    CHECK_EQ(gus_date_read(text, &day), 10);
    return day;
}

static u32 newest(void)
{
    const RecSet *s = cl_wins->cal[0]->set;
    u32 id = 0;
    RecNo no;

    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; )
        id = GUS_MAX(id, rec_id(s, no));
    return id;
}

/* From one date on a series is another one. n events. */
static void test_later(u16 n)
{
    static const Step later[] = {
        { 0, "\r", 0 }, { 0, "\033[B\033[B\r", 0 }, { 0, "Later", 0 },
        { 0, "\033s2026-12-17\r", 0 }
    };
    static const Step rest[] = {
        { 0, "\0338", 0 }, { 0, "\033[B\033[B\r", 0 }
    };
    static const Step nine[] = {
        { 0, "\r", 0 }, { 0, "\033[B\033[B\r", 0 }, { 0, "Later\r", 0 }
    };

    ca_book("s.grf");
    ca_tty("s.grf");
    ca_key('d');
    CHECK_EQ(cl_skip_add(cl_wins->cal[0], 1, day_of("2027-01-05"), 0), GE_OK);
    ca_goto("2026-12-08");
    CHECK_STR(ca_cur(), "Team meeting");
    RUN(later);
    ca_drain();
    CHECK_EQ(count(), n + 1);
    CHECK_STR(ca_cur(), "Later");
    CHECK_STR(ca_get(1, CF_REPEAT), "FREQ=WEEKLY;UNTIL=20261207");
    CHECK_STR(ca_get(1, CF_SKIP), "");
    CHECK_STR(ca_get(20, CF_TITLE), "Later");
    CHECK_STR(ca_get(20, CF_START), "2026-12-17 09:00");
    CHECK_STR(ca_get(20, CF_REPEAT), "FREQ=WEEKLY");
    CHECK_STR(ca_get(20, CF_SKIP), "2026-12-31,2026-12-24,2027-01-14");
    CHECK_STR(ca_get(6, CF_SERIES), "20");
    CHECK_STR(ca_get(6, CF_INSTEAD), "2026-12-24");
    CHECK(strcmp(ca_get(20, CF_UID), "") != 0);
    ca_cmd(CMD_EDIT_UNDO);              /* all at once */
    CHECK_EQ(count(), n);
    CHECK_STR(ca_get(1, CF_REPEAT), "FREQ=WEEKLY");
    CHECK_STR(ca_get(6, CF_SERIES), "1");
    /* A series of so many dates keeps their number. */
    CHECK_EQ(rec_set(cl_wins->cal[0]->doc, 1,
                     cl_wins->cal[0]->map.f[CF_REPEAT],
                     "FREQ=WEEKLY;COUNT=9", 0), GE_OK);
    ca_goto("2027-01-12");
    RUN(nine);
    ca_drain();
    CHECK_STR(ca_get(1, CF_REPEAT), "FREQ=WEEKLY;UNTIL=20270111");
    CHECK_STR(ca_get(newest(), CF_REPEAT), "FREQ=WEEKLY;COUNT=3");
    CHECK_STR(ca_get(6, CF_SERIES), "1");
    ca_cmd(CMD_EDIT_UNDO);
    ca_goto("2026-12-08");
    RUN(rest);
    ca_drain();
    CHECK_STR(ca_get(6, CF_TITLE), ""); /* it took the place of a later one */
    CHECK_EQ(count(), n - 1);
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(count(), n);
    ca_end();
}

/* What undo brings back has the highlight: an event, a date of a series. */
static void test_back(void)
{
    static const Step one[] = { { 0, "\0338", 0 }, { 0, "\r", 0 } };
    int n, i;

    ca_book("bk.grf");
    ca_tty("bk.grf");
    n = count();
    ca_cmd(CMD_CAL_AGENDA);
    ca_goto("2026-12-29");
    for (i = 0; i < 9 && strcmp(ca_cur(), "Dentist") != 0; i++)
        ca_cmd(CMD_EDIT_DOWN);
    ca_cmd(CMD_CAL_DELETE);
    CHECK_STR(ca_cur(), "Call Alan");
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_STR(ca_cur(), "Dentist");
    ca_cmd(CMD_CAL_DELETE);
    CHECK_STR(ca_get(2, CF_TITLE), "");
    ca_cmd(CMD_EDIT_UNDO);
    ca_goto("2027-01-05");
    CHECK_STR(ca_cur(), "Team meeting");
    RUN(one);
    ca_drain();
    CHECK(strcmp(ca_cur(), "Team meeting") != 0 ||
          cl_wins->day != TODAY + 7);
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_STR(ca_cur(), "Team meeting");
    CHECK_EQ(cl_wins->day, TODAY + 7);
    CHECK_EQ(count(), n);
    ca_end();
}

static void test_series(void)
{
    static const Step one[] = {
        { 0, "\r", 0 }, { 0, "\r", 0 }, { 0, "Moved", 0 },
        { 0, "\033s2027-01-06\r", 0 }
    };
    static const Step out[] = { { 0, "\0338", 0 }, { 0, "\r", 0 } };
    static const Step all[] = {
        { 0, "\r", 0 }, { 0, "\033[B\r", 0 },
        { 0, "\033s2026-12-02\r", 0 }
    };
    static const Step gone[] = { { 0, "\0338", 0 }, { 0, "\033[B\r", 0 } };
    u16 n;

    ca_book("s.grf");
    ca_tty("s.grf");
    n = count();
    ca_goto("2027-01-05");
    ca_key('d');
    CHECK_STR(ca_cur(), "Team meeting");
    RUN(one);
    ca_drain();
    CHECK_EQ(count(), n + 1);
    CHECK_EQ(cl_wins->day, TODAY + 8);
    CHECK_STR(ca_cur(), "Moved");
    CHECK_STR(ca_get(20, CF_START), "2027-01-06 09:00");
    CHECK_STR(ca_get(20, CF_SERIES), "1");
    CHECK_STR(ca_get(20, CF_INSTEAD), "2027-01-05");
    CHECK_STR(ca_get(20, CF_REPEAT), "");
    CHECK_STR(ca_get(1, CF_SKIP), "2026-12-22,2026-12-15,2027-01-05");
    ca_goto("2027-01-05");
    CHECK_STR(ca_cur(), "");
    ca_cmd(CMD_EDIT_UNDO);              /* both at once */
    CHECK_EQ(count(), n);
    CHECK_STR(ca_get(1, CF_SKIP), "2026-12-22,2026-12-15");
    /* Leave one out. */
    ca_goto("2027-01-12");
    CHECK_STR(ca_cur(), "Team meeting");
    RUN(out);
    ca_drain();
    CHECK_STR(ca_cur(), "");
    CHECK_STR(ca_get(1, CF_SKIP), "2026-12-22,2026-12-15,2027-01-12");
    ca_cmd(CMD_EDIT_UNDO);
    /* The series on another day of the week takes its exceptions along. */
    ca_goto("2026-12-29");
    CHECK_STR(ca_cur(), "Team meeting");
    RUN(all);
    ca_drain();
    CHECK_STR(ca_get(1, CF_START), "2026-12-02 09:00");
    CHECK_STR(ca_get(1, CF_SKIP), "2026-12-23,2026-12-16");
    CHECK_STR(ca_get(6, CF_INSTEAD), "2026-12-16");
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_STR(ca_get(1, CF_START), "2026-12-01 09:00");
    CHECK_STR(ca_get(6, CF_INSTEAD), "2026-12-15");
    /* All of it goes with what replaced one of its dates. */
    ca_goto("2026-12-29");
    RUN(gone);
    ca_drain();
    CHECK_EQ(count(), n - 2);
    CHECK_STR(ca_get(6, CF_TITLE), "");
    ca_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(count(), n);
    ca_end();
    test_later(n);
}

/* The user's own calendars: two files, one hidden. */
static void test_own(void)
{
    static const Step hide[] = {
        { 0, "\0334", 0 }, { 0, "\033[B", 0 }, { 0, "\033s", 0 },
        { 0, "\033", 0 }
    };
    static const char *const work[] = {
        "@1\t2026-12-29 08:00\t2026-12-29 08:30\t\t\t\t\t\t\tStand-up\n",
        NULL
    };
    char path[GUS_PATH_MAX];

    CHECK_EQ(rec_default_path(path, sizeof path, "cal.grf"), GE_OK);
    ca_book(path);
    CHECK_EQ(rec_default_path(path, sizeof path, "work.grf"), GE_OK);
    ca_write(path, ca_head, work);
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    app_apply_look();
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cal_show(TODAY), GE_OK);
    ca_drain();
    CHECK(cl_wins->own);
    CHECK_EQ(cl_wins->ncal, 2);
    ca_key('d');
    CHECK(dt_sees("Stand-up"));
    CHECK(dt_sees("Dentist"));
    RUN(hide);
    ca_drain();
    CHECK(!dt_sees("Stand-up"));
    CHECK(dt_sees("Dentist"));
    CHECK(gus_strstr(app_setting("cal.hide", ""), "work", 1) != NULL);
    /* The window is the same one. */
    CHECK_EQ(cal_show(TODAY + 1), GE_OK);
    ca_drain();
    CHECK(cl_wins->next == NULL);
    CHECK(dt_sees("Night train"));
    ca_end();
}

/* A long file: what needs all of its records does not stop at those that are
 * known soon after opening. */
static void test_large(void)
{
    static const Step last[] = {
        { 0, "/", 0 }, { 0, "event 599\r", 0 }
    };

    ca_big("big.grf");
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    app_apply_look();
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cl_open("big.grf"), GE_OK);
    tui_update();
    /* A command at once: it waits for the events of the day. */
    CHECK_EQ(tui_cmd(CMD_CAL_DAY, NULL), GE_OK);
    CHECK_EQ(tui_cmd(CMD_CAL_DELETE, NULL), GE_OK);
    CHECK_EQ(count(), BIG - 1);
    CHECK_STR(ca_get(BIG - 376, CF_TITLE), "");
    ca_end();

    ca_tty("big.grf");
    CHECK_EQ(count(), BIG);
    CHECK(dt_sees("8 Event "));
    ca_key('d');
    CHECK_STR(ca_cur(), "Event 376");
    ca_goto("2025-12-18");              /* the first one */
    CHECK_STR(ca_cur(), "Event 0");
    RUN(last);
    ca_drain();
    CHECK_STR(ca_cur(), "Event 599");
    ca_end();
}

/* What the window has worked in after a change is what it would find if it
 * looked at everything. */
static int same_as_fresh(void)
{
    ClWin *w = cl_wins;
    const ClItem *a, *b;
    ClGather g;
    u16 i, k;
    int off, same = 1;

    memset(&g, 0, sizeof g);
    cl_gather_begin(&g, w->cal, w->ncal, w->hidden, w->g.first,
                    (int)w->g.days);
    while (cl_gather_slice(&g, 1000))
        ;
    for (off = 0; same && off < (int)g.days; off++) {
        i = w->g.head[off];
        k = g.head[off];
        while (same && i != CL_NONE && k != CL_NONE) {
            a = &w->g.item[i];
            b = &g.item[k];
            same = a->no == b->no && a->day == b->day && a->from == b->from &&
                a->to == b->to && a->flags == b->flags;
            i = a->next;
            k = b->next;
        }
        same = same && i == k;
    }
    cl_gather_free(&g);
    return same && !w->g.busy;
}

static void test_follow(void)
{
    static const char *const rules[] = {
        "FREQ=WEEKLY", "", "", "FREQ=DAILY;COUNT=5", "", "FREQ=MONTHLY"
    };
    char a[20], b[20];
    RecDraft *r;
    const ClMap *m;
    ClCal *c;
    RecNo no;
    i32 day;
    u16 i, k, full = 0;

    ca_book("f.grf");
    ca_tty("f.grf");
    c = cl_wins->cal[0];
    m = &c->map;
    for (i = 0; i < 90; i++) {
        full = cl_wins->g.n;
        /* Up to three changes at once, and once too many. */
        for (k = i % 3 + (i == 50 ? 10 : 0) + 1; k > 0; k--) {
            no = (RecNo)((i * 37U + k * 11U) % 60U);
            day = TODAY - 40 + (i32)((i * 13U + k * 7U) % 70U);
            if (rec_id(c->set, no) != 0 && i % 5 == 1) {
                CHECK_EQ(rec_delete(c->doc, rec_id(c->set, no), 0), GE_OK);
                continue;
            }
            if (i % 7 == 6) {
                CHECK_EQ(doc_undo(c->doc), GE_OK);
                continue;
            }
            if (rec_id(c->set, no) == 0)
                no = REC_NONE;
            CHECK_EQ(rec_draft_new(&r, c->set, no), GE_OK);
            gus_date_text(a, day);
            gus_date_text(b, day + (i32)(i % 4));
            gus_strlcat(a, i & 1 ? " 09:30" : "", sizeof a);
            gus_strlcat(b, i & 1 ? " 11:00" : "", sizeof b);
            CHECK_EQ(rec_draft_set(r, m->f[CF_START], a), GE_OK);
            CHECK_EQ(rec_draft_set(r, m->f[CF_END], b), GE_OK);
            CHECK_EQ(rec_draft_set(r, m->f[CF_REPEAT],
                                   rules[(i + k) % 6]), GE_OK);
            CHECK_EQ(rec_draft_commit(c->doc, r, 0, NULL), GE_OK);
            rec_draft_free(r);
        }
        cl_sync(cl_wins);
        cl_finish(cl_wins);
        CHECK(same_as_fresh());
    }
    CHECK(cl_wins->g.n >= full);        /* it did not begin again each time */
    ca_end();
}

static void test_pick(void)
{
    static const Step pick[] = { { 0, "night", 0 }, { 0, "\r", 0 } };
    static const Step none[] = { { 0, "\033", 0 } };
    char path[GUS_PATH_MAX];
    CalChoice c;

    CHECK_EQ(rec_default_path(path, sizeof path, "cal.grf"), GE_OK);
    ca_book(path);
    CHECK_EQ(rec_default_path(path, sizeof path, "work.grf"), GE_OK);
    os_remove(path);
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    app_apply_look();
    SCRIPT(pick);
    CHECK_EQ(cal_pick(NULL, &c), 1);
    CHECK_STR(c.file, "cal.grf");
    CHECK_EQ(c.id, 5);
    CHECK_EQ(c.day, TODAY + 1);
    CHECK_EQ(c.last, TODAY + 2);
    CHECK_EQ(c.from, 22 * 60 + 15);
    CHECK_EQ(c.to, 7 * 60 + 40);
    CHECK_STR(c.ref, "5 Night train");
    SCRIPT(none);
    CHECK_EQ(cal_pick(NULL, &c), 0);
    ca_end();
}

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    GT_RUN(test_moving);
    GT_RUN(test_events);
    GT_RUN(test_repeat);
    GT_RUN(test_other);
    GT_RUN(test_highlight);
    GT_RUN(test_back);
    GT_RUN(test_series);
    GT_RUN(test_own);
    GT_RUN(test_large);
    GT_RUN(test_follow);
    GT_RUN(test_pick);
    tk_end();
    return GT_END();
}
