/* t_cal_tty.c -- Cal on a VT100: stored screens of the views and dialogs, and
 * bytes on the line. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"
#include "appprint.h"
#include "t_peer.h"

/* A stored screen. The views fill in slices; where text has come and gone on
 * the way, a blank may be left bold, which nobody sees. So the screen is sent
 * anew, from what the program thinks is on it. */
static void gold(const char *name)
{
    tui_update();
    scr_invalidate();
    scr_flush();
    dt_gold(name);
}

static void test_views(void)
{
    static const Step left[] = { { 0, "\033[D", 0 } };
    static const Step down[] = { { 0, "\033[B", 0 } };
    static const Step day[] = { { 0, "\r", 0 } };
    static const Step week[] = { { 0, "w", 0 } };
    static const Step agenda[] = { { 0, "a", 0 } };

    ca_book("v.grf");
    ca_tty("v.grf");
    CHECK_EQ(cl_wins->view, CL_MONTH);
    gold("cal_month_vt100");
    dt_start();
    RUN(left);
    /* three lines of two days in reverse: 50 ms on this line */
    dt_bytes("a day to the left in the month", 110);
    CHECK_EQ(cl_wins->day, TODAY - 1);
    ca_cmd(CMD_CAL_TODAY);
    RUN(day);
    ca_drain();
    CHECK_EQ(cl_wins->view, CL_DAY);
    gold("cal_day_vt100");
    dt_start();
    RUN(down);
    dt_bytes("a row down in the day", 60);
    RUN(week);
    ca_drain();
    gold("cal_week_vt100");
    dt_start();
    RUN(down);
    dt_bytes("an event down in the week", 60);
    RUN(agenda);
    ca_drain();
    gold("cal_agenda_vt100");
    CHECK(vterm_matches_screen(&tt_vt));
    ca_end();
}

/* Colleagues in the lists: the day and the agenda have a column for them. */
static void test_colleagues(void)
{
    static const Step day[] = { { 0, "\r", 0 } };
    static const Step agenda[] = { { 0, "a", 0 } };
    static const Step month[] = { { 0, "m", 0 } };
    char where[40];

    ca_book("v.grf");
    ca_tty("v.grf");
    peer_begin(cl_wins->cal[0]->doc);
    who(2, 1);
    who(4, 1);
    at(2, 0, 2, 2, 0, 0, 0, 0);         /* the dentist */
    at(4, 0, 2, 2, 0, 0, 0, 0);
    who(3, 1);
    at(3, 0, 2, 9, 1, 0, 0, 0);         /* lunch */
    rest(600);
    gold("cal_peers_month_vt100");
    RUN(day);
    ca_drain();
    gold("cal_peers_day_vt100");
    dt_start();
    at(3, 0, 2, 10, 0, 0, 0, 0);
    rest(600);
    dt_bytes("a colleague goes to another event", 60);
    RUN(agenda);
    ca_drain();
    gold("cal_peers_agenda_vt100");
    /* His own, and going to where one is. */
    still = 0;
    rest(600);
    CHECK(mine.u.presence.at.p[0] != 0);
    app_peers.d = d;
    app_peers.p = doc_peers(d);         /* bertram */
    app_peers.buf = where;
    app_peers.size = sizeof where;
    CHECK_EQ(app_peers_top(PEERS_WHERE), 1);
    CHECK_STR(where, "Dentist");
    CHECK_EQ(app_peers_top(PEERS_GO), 1);
    ca_drain();
    CHECK(cl_marked(cl_wins) != NULL);
    CHECK_EQ(rec_id(cl_wins->cal[0]->set, cl_marked(cl_wins)->no), 2);
    RUN(month);
    ca_drain();
    peer_end();
    ca_drain();
    CHECK_EQ(cl_lead(cl_wins), 0);
    CHECK(vterm_matches_screen(&tt_vt));
    ca_end();
}

static void gold_event(void)
{
    gold("cal_event_vt100");
}

static void gold_repeat(void)
{
    gold("cal_repeat_vt100");
}

static void gold_find(void)
{
    gold("cal_find_vt100");
}

static void gold_cals(void)
{
    gold("cal_cals_vt100");
}

static void test_dialogs(void)
{
    static const Step event[] = {
        { 0, "\0337", 0 }, { 0, NULL, gold_event }, { 0, "\033h", 0 },
        { 0, NULL, gold_repeat }, { 0, "\033", 0 }, { 0, "\033", 0 }
    };
    static const Step find[] = {
        { 0, "/", 0 }, { 0, "tr", 0 }, { 0, NULL, gold_find },
        { 0, "\r", 0 }
    };
    static const Step cals[] = {
        { 0, "\0334", 0 }, { 0, NULL, gold_cals }, { 0, "\033", 0 }
    };

    ca_book("d.grf");
    ca_tty("d.grf");
    RUN(event);
    ca_drain();
    CHECK(!doc_modified(cl_wins->cal[0]->doc));
    RUN(find);
    ca_drain();
    CHECK_EQ(cl_wins->day, TODAY);
    RUN(cals);
    ca_drain();
    ca_end();
}

static void gold_people(void)
{
    gold("cal_people_vt100");
}

#ifdef GUS_FULL
static void gold_options(void)
{
    gold("cal_options_vt100");
}
#endif

/* A new event with people and a zone; the invitation to it. */
static void test_people(void)
{
    static const Step event[] = {
        { 0, "Demo", 0 }, { 0, "\033d", 0 }, { 0, "\033w", 0 },
        { 0, "Ada <ada@example.org>", 0 }, { 0, "\r", 0 },
        { 0, "bob@example.org", 0 }, { 0, "\033a", 0 },
        { 0, "\033n", 0 }, { 0, "\033g", 0 }, { 0, "me@example.org", 0 },
        { 0, NULL, gold_people }, { 0, "\r", 0 },
#ifdef GUS_FULL
        { 0, "\033z", 0 }, { 0, "+2", 0 }, { 0, "\r", 0 },
#endif
        { 0, "\r", 0 }
    };
    static const Step invite[] = { { 0, "\025", 0 }, { 0, "inv.ics", 0 },
                                   { 0, "\r", 0 } };
    const ClItem *t;

    ca_book("i.grf");
    ca_tty("i.grf");
    ca_cmd(CMD_CAL_DAY);
    ASKING(event, tui_cmd(CMD_CAL_NEW, NULL));
    CHECK_STR(ca_get(20, CF_TITLE), "Demo");
    CHECK_STR(ca_get(20, CF_PEOPLE), "? Ada <ada@example.org>\n"
              "+ bob@example.org");
    CHECK_STR(ca_get(20, CF_ORGANIZER), "me@example.org");
#ifdef GUS_FULL
    CHECK_STR(ca_get(20, CF_ZONE), "UTC+02:00 <+0200>-2:00");
#endif
    cl_goto_event(cl_wins, 0, 20, TODAY);
    ca_drain();
    t = cl_marked(cl_wins);
    CHECK(t != NULL);
    CHECK_STR(ca_cur(), "Demo");
    ASKING(invite, tui_cmd(CMD_CAL_INVITE, NULL));
    CHECK(ca_has("inv.ics", "METHOD:REQUEST"));
    CHECK(ca_has("inv.ics", "SUMMARY:Demo"));
    CHECK(ca_has("inv.ics", "ORGANIZER"));
    ca_end();
}

/* Export: the type is chosen from the list, and a name chooses one, too; the
 * pages are those of the view. */
static void test_export(void)
{
    static const Step csv[] = { { 0, "\033[B", 0 }, { 0, "\r", 0 } };
    static const Step named[] = { { 0, "\025", 0 }, { 0, "x.ics\r", 0 } };
#ifdef GUS_FULL
    static const Step pages[] = { { 0, "\025", 0 }, { 0, "x.ps\r", 0 } };
#endif

    (void)os_remove("calendar.csv");
    ca_book("x.grf");
    ca_tty("x.grf");
    ca_cmd(CMD_CAL_MONTH);
    ASKING(csv, tui_cmd(CMD_CAL_EXPORT, NULL));
    CHECK(ca_has("calendar.csv", ","));
    ASKING(named, tui_cmd(CMD_CAL_EXPORT, NULL));
    CHECK(ca_has("x.ics", "BEGIN:VCALENDAR"));
#ifdef GUS_FULL
    app_print_init();
    ASKING(pages, tui_cmd(CMD_CAL_EXPORT, NULL));
    ca_drain();
    CHECK(ca_has("x.ps", "%!PS-Adobe"));
#endif
    ca_end();
}

#ifdef GUS_FULL
/* Working hours; holidays, which are only looked at; the next free time. */
static void test_hours(void)
{
    static const Step hours[] = {
        { 0, "10:00", 0 }, { 0, "\t", 0 }, { 0, "16:00", 0 },
        { 0, "\033g", 0 }, { 0, "utc", 0 }, { 0, "\r", 0 },
        { 0, NULL, gold_options }, { 0, "\r", 0 }
    };
    static const Step holidays[] = { { 0, "\r", 0 } };
    static const Step free_time[] = {
        { 0, "\025", 0 }, { 0, "90", 0 }, { 0, "\r", 0 },
        { 0, "Long talk", 0 }, { 0, "\r", 0 }
    };
    char path[GUS_PATH_MAX];

    CHECK_EQ(rec_default_path(path, sizeof path, "cal.grf"), GE_OK);
    ca_write(path, ca_head, ca_events);
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    tui_day_fixed = TODAY;
    app_apply_look();
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cal_show(TODAY), GE_OK);
    ca_drain();
    ASKING(hours, tui_cmd(CMD_CAL_OPTIONS, NULL));
    CHECK_STR(app_setting("cal.hours", ""), "10:00-16:00");
    CHECK_STR(app_setting("cal.zone", ""), "UTC UTC0");
    ASKING(holidays, tui_cmd(CMD_CAL_HOLIDAYS, NULL));
    CHECK_EQ(rec_default_path(path, sizeof path, "hol-us.grf"), GE_OK);
    CHECK(ca_has(path, "%holidays 1\n"));
    CHECK(ca_has(path, "Thanksgiving Day"));
    CHECK_EQ(cl_wins->cal[1]->holidays, 1);
    /* Night train on the 30th begins late; the day has room at ten. */
    ca_goto("2026-12-30");
    ASKING(free_time, tui_cmd(CMD_CAL_FREE, NULL));
    CHECK_STR(ca_get(20, CF_TITLE), "Long talk");
    CHECK_STR(ca_get(20, CF_START), "2026-12-30 10:00");
    CHECK_STR(ca_get(20, CF_END), "2026-12-30 11:30");
    ca_goto("2027-01-01");
    ca_cmd(CMD_CAL_WEEK);
    gold("cal_hours_vt100");
    ca_end();
}
#endif

/* ---- the month on a small screen ---- */

#define DEC1 (TODAY - 28)       /* 2026-12-01, a Tuesday */

/* A month with every case; a day of December from 1, minutes -1: all day. */
typedef struct Busy {
    i16 day, from, last, to;
    const char *rule, *title;
} Busy;
static const Busy busy[] = {
    { 1, 540, 1, 600, "FREQ=WEEKLY;COUNT=2", "Team meeting" },
    { 2, -1, 2, -1, "", "Ada's birthday" },
    { 2, 600, 2, 720, "", "Review" },           /* from edge to edge */
    { 3, -1, 3, -1, "", "Fair" },
    { 3, -1, 3, -1, "", "Payday" },
    { 4, -1, 4, -1, "", "Fair" },
    { 4, -1, 4, -1, "", "Holiday" },
    { 4, -1, 4, -1, "", "Jubilee" },
    { 7, -1, 7, -1, "", "Winter break" },
    { 7, 540, 7, 570, "FREQ=DAILY;COUNT=5", "Standup" },
    { 7, 600, 7, 660, "", "Call" },
    { 7, 720, 7, 780, "", "Lunch" },
    { 7, 840, 7, 930, "", "Dentist" },
    { 9, -1, 9, -1, "", "Fair" },
    { 9, -1, 9, -1, "", "Payday" },
    { 10, -1, 10, -1, "", "Fair" },
    { 10, -1, 10, -1, "", "Payday" },
    { 10, 480, 10, 720, "", "Workshop" },
    { 10, 1020, 10, 1020, "", "Call Alan" },
    { 11, 570, 11, 660, "", "Interview" },      /* over the one before */
    { 11, 690, 11, 750, "", "Early lunch" },
    { 11, 960, 11, 1050, "", "Dentist" },
    { 14, 540, 16, 720, "", "Conference" },
    { 15, 600, 15, 660, "", "Call" },
    { 15, 720, 15, 780, "", "Lunch" },
    { 17, 1335, 18, 460, "", "Night train" },
    { 19, 1320, 20, 0, "", "Party" },           /* to midnight */
    { 21, 540, 21, 660, "", "Review" },
    { 21, 600, 21, 720, "", "Interview" },
    { 22, 1200, 22, 1230, "", "Concert" },
    { 23, 360, 23, 420, "", "Swim" },
    { 24, 690, 24, 750, "", "Early lunch" },
    { 25, -1, 25, -1, "", "Christmas" },
    { 28, 600, 28, 689, "", "Dentist" },        /* a minute less than full */
    { 28, 720, 28, 810, "", "Lunch" },
    { 29, 480, 29, 600, "", "Standup" },
    { 29, 840, 29, 930, "", "Dentist" },
    { 29, 1020, 29, 1020, "", "Call Alan" },
    { 31, 480, 31, 1200, "", "Inventory" },
    { 31, -1, 31, -1, "", "New Year's Eve" }
};

static void stamp(char *buf, i16 day, i16 min)
{
    gus_date_text(buf, DEC1 - 1 + day);
    if (min >= 0)
        gus_fmt(buf + 10, 8, " %02d:%02d", min / 60, min % 60);
}

static void write_busy(const char *path)
{
    char line[120], a[20], b[20];
    OsFile f;
    u16 i;

    ca_write(path, ca_head, NULL);
    f = os_open(path, OS_WR | OS_APPEND);
    CHECK(f >= 0);
    for (i = 0; i < GUS_COUNT(busy); i++) {
        stamp(a, busy[i].day, busy[i].from);
        stamp(b, busy[i].last, busy[i].to);
        gus_fmt(line, sizeof line, "@%u\t%s\t%s\t%s\t\t\t\t\t\t%s\n", i + 1,
                a, b, busy[i].rule, busy[i].title);
        CHECK_EQ(os_write(f, line, (u16)strlen(line)), strlen(line));
    }
    os_close(f);
}

/* The levels of a day of December, "" if it has no strip. */
static const char *strip(int day)
{
    static char buf[CL_STRIP + 1];
    u8 level[CL_STRIP];
    int k;

    buf[0] = 0;
    if (cl_strip(&cl_wins->g, (int)(DEC1 - 1 + day - cl_wins->g.first), level))
        for (k = 0; k < CL_STRIP; k++) {
            buf[k] = (char)('0' + level[k]);
            buf[k + 1] = 0;
        }
    return buf;
}

/* A line of the cell of a day, as on the screen, without blanks at its end. */
static const char *cell(int day, int line)
{
    static char buf[40];
    const TuiWin *win = cl_wins->win;
    int x, y, cw, ch, i, n = 0;
    u8 c;

    tui_update();
    cl_cell(cl_wins, (int)(DEC1 - 1 + day - cl_wins->g.first), &x, &y, &cw,
            &ch);
    for (i = 0; i < cw && i < 39; i++) {
        c = scr_cell(win->client.x0 + x + i, win->client.y0 + y + line)->ch;
        buf[i] = (char)(c < 32 ? scr_sg_ascii[c] : c);
        if (c != ' ')
            n = i + 1;
    }
    buf[n] = 0;
    return buf;
}

static void test_strip(void)
{
    ClGather *g;

    write_busy("st.grf");
    ca_tty("st.grf");
    g = &cl_wins->g;
    CHECK_STR(strip(1), "100000");
    CHECK_STR(strip(8), "100000");      /* repeated: with the one below */
    CHECK_STR(strip(2), "020000");      /* and nothing in its neighbours */
    CHECK_STR(strip(3), "");            /* all day only */
    CHECK_STR(strip(5), "");
    CHECK_STR(strip(7), "111200");
    CHECK_STR(strip(10), "220010");     /* one without a length */
    CHECK_STR(strip(11), "121020");     /* three of them in the second */
    CHECK_STR(strip(14), "122222");     /* over three days */
    CHECK_STR(strip(15), "222222");
    CHECK_STR(strip(16), "220000");
    CHECK_STR(strip(17), "000002");     /* over midnight */
    CHECK_STR(strip(18), "200000");
    CHECK_STR(strip(19), "000002");
    CHECK_STR(strip(20), "");           /* until 0:00 */
    CHECK_STR(strip(21), "120000");     /* what two take counts once */
    CHECK_STR(strip(22), "000001");     /* after 20:00 */
    CHECK_STR(strip(23), "100000");     /* before 8:00 */
    CHECK_STR(strip(24), "011000");     /* half an hour of each */
    CHECK_STR(strip(28), "012000");     /* 89 and 90 minutes */
    CHECK_STR(strip(31), "222222");
    CHECK_EQ(g->busy, 0);
    ca_end();
}

/* 80 x 24: the golden screens have all cases. 100 x 30: four lines. */
static void test_small(void)
{
    write_busy("sm.grf");
    ca_tty("sm.grf");
    CHECK_STR(cell(29, 0), "29* #..#:.");       /* all of its ten columns */
    CHECK_STR(cell(2, 1), "Ada's birt");        /* both fit */
    CHECK_STR(cell(2, 2), "10 Review");
    CHECK_STR(cell(3, 2), "Payday");
    CHECK_STR(cell(4, 0), " 4");
    CHECK_STR(cell(4, 1), "Fair");
    CHECK_STR(cell(4, 2), "+2 all day");
    CHECK_STR(cell(7, 1), "Winter bre");        /* one and four */
    CHECK_STR(cell(7, 2), "4 timed");
    CHECK_STR(cell(9, 1), "2 all day");         /* two and one */
    CHECK_STR(cell(9, 2), "9 Standup");
    CHECK_STR(cell(10, 1), "2 all day");        /* two and three */
    CHECK_STR(cell(10, 2), "3 timed");
    CHECK_STR(cell(11, 1), "9 Standup");        /* four with a time */
    CHECK_STR(cell(11, 2), "+3 timed");
    CHECK_STR(cell(15, 1), "..Conferen");       /* all of this day, and two */
    CHECK_STR(cell(15, 2), "2 timed");
    gold("cal_busy_vt100");
    ca_end();

    CHECK(tk_open_tty("xterm", 80, 24, 0));
    ca_begin("sm.grf");
    gold("cal_busy");
    ca_end();

    CHECK(tk_open_mem(100, 30));
    ca_begin("sm.grf");
    CHECK_STR(cell(29, 0), "29* #..#:.");
    CHECK_STR(cell(7, 1), "Winter break");
    CHECK_STR(cell(7, 2), "9 Standup");
    CHECK_STR(cell(7, 3), "10 Call");
    CHECK_STR(cell(7, 4), "+2 timed");
    CHECK_STR(cell(10, 1), "2 all day");
    CHECK_STR(cell(10, 2), "8 Workshop");
    CHECK_STR(cell(10, 4), "17 Call Alan");
    CHECK_STR(cell(11, 2), "9:30 Intervie");
    CHECK_STR(cell(11, 4), "16 Dentist");       /* four lines, four events */
    CHECK_STR(cell(4, 3), "Jubilee");
    ca_end();

    /* One line under the number. */
    CHECK(tk_open_mem(80, 17));
    ca_begin("sm.grf");
    CHECK_STR(cell(2, 0), " 2  .#....");
    CHECK_STR(cell(2, 1), "2 events");
    CHECK_STR(cell(4, 1), "3 all day");
    CHECK_STR(cell(11, 1), "4 timed");
    CHECK_STR(cell(22, 1), "20 Concert");
    ca_end();
}

/* From 120 x 40 on there is no strip, and the events are shown as they come. */
static void test_large(void)
{
    static const struct {
        u8 cols, rows, brief;
    } size[] = {
        { 132, 43, 0 }, { 120, 40, 0 }, { 119, 40, 1 }, { 120, 39, 1 }
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(size); i++) {
        write_busy("lg.grf");
        CHECK(tk_open_mem(size[i].cols, size[i].rows));
        ca_begin("lg.grf");
        CHECK_STR(cell(28, 0), size[i].brief ? "28  .:#..." : "28");
        CHECK_STR(cell(28, 1), "10 Dentist");
        CHECK_STR(cell(7, 1), "Winter break");
        CHECK_STR(cell(7, 2), "9 Standup");
        ca_end();
    }
}

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    GT_RUN(test_views);
    GT_RUN(test_colleagues);
    GT_RUN(test_strip);
    GT_RUN(test_small);
    GT_RUN(test_large);
    GT_RUN(test_dialogs);
    GT_RUN(test_people);
    GT_RUN(test_export);
#ifdef GUS_FULL
    GT_RUN(test_hours);
#endif
    tk_end();
    return GT_END();
}
