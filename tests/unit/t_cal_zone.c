/* t_cal_zone.c -- Cal: time zones (CL-10), working hours and holidays (CL-14),
 * who takes part, invitations and answers (CL-11). */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"

#define BERLIN "Europe/Berlin CET-1CEST,M3.5.0,M10.5.0/3"
#define BERLIN_FILE "x/Berlin <+0100>-1:00<+0200>-2:00,M3.5.0/2:00," \
    "M10.5.0/3:00"
#define NEWYORK "America/New_York EST5EDT,M3.2.0,M11.1.0"
#define SYDNEY "Australia/Sydney AEST-10AEDT,M10.1.0,M4.1.0/3"
#define NUUK "x/Nuuk <-02>2<-01>,M3.5.0/-1,M10.5.0/0"

/* Minutes since 1970 of a date and time. */
static i32 at(int y, int m, int d, int h, int min)
{
    return gus_days_from_civil(y, m, d) * 1440 + h * 60 + min;
}

static void test_rules(void)
{
    static const struct {
        const char *zone;
        i16 y, m, d, h, min;    /* UTC */
        i16 off;
    } t[] = {
        { BERLIN, 2026, 3, 29, 0, 59, 60 }, { BERLIN, 2026, 3, 29, 1, 0, 120 },
        { BERLIN, 2026, 10, 25, 0, 59, 120 },
        { BERLIN, 2026, 10, 25, 1, 0, 60 }, { BERLIN, 2061, 7, 1, 0, 0, 120 },
        { NEWYORK, 2026, 3, 8, 6, 59, -300 },
        { NEWYORK, 2026, 3, 8, 7, 0, -240 },
        { NEWYORK, 2026, 11, 1, 5, 59, -240 },
        { NEWYORK, 2026, 11, 1, 6, 0, -300 },
        { SYDNEY, 2026, 1, 1, 0, 0, 660 }, { SYDNEY, 2026, 4, 4, 15, 59, 660 },
        { SYDNEY, 2026, 4, 4, 16, 0, 600 },
        { SYDNEY, 2026, 10, 3, 15, 59, 600 },
        { SYDNEY, 2026, 10, 3, 16, 0, 660 },
        { NUUK, 2026, 3, 29, 0, 59, -120 }, { NUUK, 2026, 3, 29, 1, 0, -60 },
        { "UTC UTC0", 2026, 7, 1, 0, 0, 0 },
        { "UTC+05:30 <+0530>-5:30", 2026, 7, 1, 0, 0, 330 },
        { "x JST-9", 2026, 7, 1, 0, 0, 540 },
        /* Days of the year: with and without the 29th of February. */
        { "x AAA0BBB,J60/0,J305/0", 2028, 2, 29, 23, 59, 0 },
        { "x AAA0BBB,J60/0,J305/0", 2028, 3, 1, 0, 0, 60 },
        { "x AAA0BBB,59/0,304/0", 2028, 2, 29, 0, 0, 60 }
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(t); i++) {
        const i32 utc = at(t[i].y, t[i].m, t[i].d, t[i].h, t[i].min);
        const ClZone *z = cl_zone(t[i].zone);

        CHECK(z != NULL);
        if (z == NULL)
            continue;
        if (cl_zone_wall(z, utc) - utc != t[i].off)
            printf("  row %u\n", (unsigned)i);
        CHECK_EQ(cl_zone_wall(z, utc) - utc, t[i].off);
    }
    CHECK(cl_zone("nonsense here") == NULL);
    CHECK(cl_zone("x EST5EDT,M13.1.0,M1.1.0") == NULL);
    CHECK(cl_zone("") == NULL);
}

/* From the wall to UTC: the hour that is left out, and the one that is there
 * twice. */
static void test_walls(void)
{
    const ClZone *z = cl_zone(BERLIN);
    i16 min = 23 * 60;
    i32 day = gus_days_from_civil(2026, 7, 1);

    CHECK_EQ(cl_zone_utc(z, at(2026, 1, 15, 8, 0)), at(2026, 1, 15, 7, 0));
    CHECK_EQ(cl_zone_utc(z, at(2026, 7, 1, 8, 0)), at(2026, 7, 1, 6, 0));
    CHECK_EQ(cl_zone_utc(z, at(2026, 3, 29, 1, 59)), at(2026, 3, 29, 0, 59));
    CHECK_EQ(cl_zone_utc(z, at(2026, 3, 29, 2, 30)), at(2026, 3, 29, 1, 30));
    CHECK_EQ(cl_zone_utc(z, at(2026, 3, 29, 3, 0)), at(2026, 3, 29, 1, 0));
    CHECK_EQ(cl_zone_utc(z, at(2026, 10, 25, 2, 30)),
             at(2026, 10, 25, 0, 30));
    CHECK_EQ(cl_zone_utc(z, at(2026, 10, 25, 3, 0)), at(2026, 10, 25, 2, 0));
    z = cl_zone(SYDNEY);
    CHECK_EQ(cl_zone_utc(z, at(2026, 4, 5, 2, 30)), at(2026, 4, 4, 15, 30));
    /* Over midnight. */
    cl_shift(&day, &min, cl_zone(NEWYORK), cl_zone(BERLIN));
    CHECK_EQ(day, gus_days_from_civil(2026, 7, 2));
    CHECK_EQ(min, 5 * 60);
}

/* A name is found as people write it. */
static void test_names(void)
{
    static const char *const tab[] = {
        "# places\n", "US\t+404251-0740023\tAmerica/New_York\tEastern\n",
        "JP\t+353916+1394441\tAsia/Tokyo\n", NULL
    };
    char buf[200];

    if (!ca_zones())
        return;
    ca_write("zones/zone.tab", tab, NULL);
    CHECK_EQ(cl_zone_list(buf, sizeof buf, "new_york"), 1);
    CHECK_STR(buf, "America/New_York\n");
    CHECK_EQ(cl_zone_list(buf, sizeof buf, "new york"), 1);
    CHECK_STR(buf, "America/New_York\n");
    CHECK_EQ(cl_zone_list(buf, sizeof buf, "a"), 2);
}

static void test_typed(void)
{
    char text[CL_ZONE_MAX], name[CL_ZONE_MAX];
    int rc;

    CHECK_EQ(cl_zone_make("+5:30", text, sizeof text), GE_OK);
    CHECK_STR(text, "UTC+05:30 <+0530>-5:30");
    CHECK_EQ(cl_zone_make("UTC-3", text, sizeof text), GE_OK);
    CHECK_STR(text, "UTC-03:00 <-0300>+3:00");
    CHECK_EQ(cl_zone_make("-0330", text, sizeof text), GE_OK);
    CHECK_STR(text, "UTC-03:30 <-0330>+3:30");
    CHECK_EQ(cl_zone_make("utc", text, sizeof text), GE_OK);
    CHECK_STR(text, "UTC UTC0");
    CHECK_EQ(cl_zone_make("", text, sizeof text), GE_OK);
    CHECK_STR(text, "");
    CHECK_EQ(cl_zone_make(BERLIN, text, sizeof text), GE_OK);
    CHECK_STR(text, BERLIN);
    cl_zone_name(text, name, sizeof name);
    CHECK_STR(name, "Europe/Berlin");
    CHECK_EQ(cl_zone_make("CET-1CEST,M3.5.0,M10.5.0/3", text, sizeof text),
             GE_OK);
    CHECK(cl_zone(text) != NULL);
    CHECK_EQ(cl_zone_make("Europe/Nowhere", text, sizeof text), GE_NOTFOUND);
    CHECK_EQ(cl_zone_make("../../etc/passwd", text, sizeof text),
             GE_NOTFOUND);
    /* What a file has that names a zone nobody has here means the same. */
    CHECK_EQ(cl_zone_make(BERLIN_FILE, text, sizeof text), GE_OK);
    for (rc = 0; rc < 366; rc++) {
        const i32 t = at(2028, 1, 1, 0, 59) + rc * 1440L;

        CHECK_EQ(cl_zone_wall(cl_zone(text), t),
                 cl_zone_wall(cl_zone(BERLIN), t));
        CHECK_EQ(cl_zone_wall(cl_zone(text), t + 1),
                 cl_zone_wall(cl_zone(BERLIN), t + 1));
    }
    /* A database. */
    if (!ca_zones())
        return;
    cl_zone_forget();
    CHECK_EQ(cl_zone_make("Europe/Berlin", text, sizeof text), GE_OK);
    CHECK_STR(text, BERLIN);
    /* The table knows what the rule does not: no summer time in 1979, and
     * until 1995 it ended in September. */
    CHECK_EQ(cl_zone_wall(cl_zone(text), at(1979, 7, 1, 0, 0)),
             at(1979, 7, 1, 1, 0));
    CHECK_EQ(cl_zone_wall(cl_zone(text), at(1995, 10, 10, 0, 0)),
             at(1995, 10, 10, 1, 0));
    CHECK_EQ(cl_zone_wall(cl_zone(text), at(1996, 10, 10, 0, 0)),
             at(1996, 10, 10, 2, 0));
}

/* ---- events in zones ---- */

static const char *const zhead[] = {
    "%gus rec 1\n",
    "%schema cal\n",
    "%field start stamp:16 Starts\n",
    "%field end stamp:16 Ends\n",
    "%field repeat text Repeats\n",
    "%field skip text Except\n",
    "%field title text:30 Title\n",
    "%field uid text UID\n",
    "%field zone text Time zone\n",
    "%field people memo Attendees\n",
    "%next 20\n",
    NULL
};
static const char *const zevents[] = {
    /* 18:00 in New York is 0:00 in Berlin, but 23:00 for three weeks. */
    "@1\t2026-03-02 18:00\t2026-03-02 19:00\tFREQ=WEEKLY\t2026-03-23\t"
    "Call home\tu1\t" NEWYORK "\n",
    "@2\t2026-12-29 09:00\t2026-12-29 10:00\t\t\tHere\n",
    "@3\t2026-12-29 09:00\t2026-12-29 10:00\t\t\tThere\tu3\t" SYDNEY
    "\t? Ada Lovelace <ada@example.org>\\n+ bob@example.org\n",
    "@4\t2026-12-29\t\t\t\tAll day\t\t" SYDNEY "\n",
    NULL
};

/* "title from-to" of what is on a day. */
static const char *on_day(ClCal *c, i32 day)
{
    static char buf[300];
    char title[40];
    ClGather g;
    const ClItem *t;
    u16 i;

    memset(&g, 0, sizeof g);
    cl_gather_begin(&g, &c, 1, 0, day - 3, 7);
    while (cl_gather_slice(&g, 1000))
        ;
    buf[0] = 0;
    for (i = g.head[3]; i != CL_NONE; i = t->next) {
        t = &g.item[i];
        cl_get(c, t->no, CF_TITLE, title, sizeof title);
        gus_fmt(buf + strlen(buf), (u16)(sizeof buf - strlen(buf)),
                "%s %u-%u;", title, (unsigned)t->from, (unsigned)t->to);
    }
    cl_gather_free(&g);
    return buf;
}

static ClCal *open_all(const char *path)
{
    ClCal *c = NULL;

    CHECK_EQ(cl_cal_open(&c, path, 0, 1), GE_OK);
    while (cl_index_slice(c, 1000))
        ;
    return c;
}

static void test_events(void)
{
    ClCal *c;

    CHECK_EQ(app_setting_set("cal.zone", BERLIN), GE_OK);
    ca_write("z.grf", zhead, zevents);
    c = open_all("z.grf");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 3)), "Call home 0-60;");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 2)), "");
    /* America has summer time already. */
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 9)),
              "Call home 1380-1440;");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 10)), "");
    /* The one that is left out is named by the date it has there. */
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 23)), "");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 24)), "");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 31)), "Call home 0-60;");
    /* 9:00 in Sydney is 23:00 the day before. */
    CHECK_STR(on_day(c, TODAY - 1), "There 1380-1440;");
    CHECK_STR(on_day(c, TODAY),
              "All day 0-1440;Call home 0-60;Here 540-600;");
    cl_cal_release(c);
    /* The user has gone to Sydney. */
    CHECK_EQ(app_setting_set("cal.zone", SYDNEY), GE_OK);
    c = open_all("z.grf");
    CHECK(strstr(on_day(c, TODAY), "There 540-600;") != NULL);
    CHECK(strstr(on_day(c, TODAY), "Here 540-600;") != NULL);
    cl_cal_release(c);
}

/* The machine keeps the time of London, say, and the user is elsewhere: his day
 * begins when his clock says so. DOS has only his clock. */
static void test_now(void)
{
#ifndef GUS_DOS
    const i32 t = (i32)((os_time() + (u32)os_tz_offset(os_time())) / 60);
    static const char *const far[] = { "UTC+13", "UTC-11" };
    char text[CL_ZONE_MAX];
    i32 utc;
    int i;

    CHECK_EQ(app_setting_set("cal.zone", ""), GE_OK);
    CHECK_EQ(cl_from_system(t), t);
    CHECK_EQ(cl_to_system(t), t);
    CHECK_EQ(cl_today(), tui_today());
    for (i = 0; i < 2; i++) {
        CHECK_EQ(cl_zone_make(far[i], text, sizeof text), GE_OK);
        CHECK_EQ(app_setting_set("cal.zone", text), GE_OK);
        utc = cl_zone_utc(NULL, t);
        CHECK_EQ(cl_from_system(t), utc + (i ? -11 : 13) * 60);
        CHECK_EQ(cl_to_system(cl_from_system(t)), t);
        CHECK(cl_today() == cl_from_system(t) / 1440 ||
              cl_today() == cl_from_system(t + 1) / 1440);
    }
    CHECK_EQ(app_setting_set("cal.zone", ""), GE_OK);
#endif
}

/* ---- iCalendar ---- */

static int import(ClCal *c, const char *path, ClImport *res)
{
    OsFile f = os_open(path, OS_RD);
    int rc = cl_import_file(c, f, CL_F_ICS, 0, res);

    os_close(f);
    return rc;
}

static const char *get(const ClCal *c, u32 id, int f)
{
    static char buf[600];
    const RecNo no = rec_find(c->set, id);

    buf[0] = 0;
    if (no != REC_NONE)
        rec_get(c->set, no, c->map.f[f], buf, sizeof buf);
    return buf;
}

/* A name that no database has, so that it is the rules that are read. */
static const char *const odd_ics[] = {
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//x//EN\r\n",
    "BEGIN:VTIMEZONE\r\nTZID:Eastern Time (US)\r\n",
    "BEGIN:STANDARD\r\nDTSTART:16010101T020000\r\nTZOFFSETFROM:-0400\r\n",
    "TZOFFSETTO:-0500\r\nRRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=1SU;BYMONTH=11"
    "\r\nEND:STANDARD\r\n",
    "BEGIN:DAYLIGHT\r\nDTSTART:16010101T020000\r\nTZOFFSETFROM:-0500\r\n",
    "TZOFFSETTO:-0400\r\nRRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=2SU;BYMONTH=3"
    "\r\nEND:DAYLIGHT\r\nEND:VTIMEZONE\r\n",
    "BEGIN:VEVENT\r\nUID:w1\r\nSUMMARY:Standup\r\n",
    "DTSTART;TZID=\"Eastern Time (US)\":20260302T180000\r\n",
    "DTEND;TZID=\"Eastern Time (US)\":20260302T183000\r\n",
    "RRULE:FREQ=WEEKLY\r\n",
    "ATTENDEE;CN=\"Lovelace, Ada\";PARTSTAT=ACCEPTED:mailto:ada@example.org"
    "\r\nATTENDEE:mailto:bob@example.org\r\n",
    "ORGANIZER;CN=Grace:mailto:grace@example.org\r\nSEQUENCE:3\r\n",
    "END:VEVENT\r\nEND:VCALENDAR\r\n",
    NULL
};

static void test_ics(void)
{
    ClImport res;
    ClCal *c, *b;
    OsFile f;
    char people[200], zone[CL_ZONE_MAX];

    CHECK_EQ(app_setting_set("cal.zone", BERLIN), GE_OK);
    ca_write("odd.ics", odd_ics, NULL);
    c = open_all("i.grf");
    CHECK_EQ(import(c, "odd.ics", &res), GE_OK);
    CHECK_EQ(res.added, 1);
    CHECK_EQ(res.odd, 0);
    CHECK_STR(get(c, 1, CF_START), "2026-03-02 18:00");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 3)), "Standup 0-30;");
    CHECK_STR(on_day(c, gus_days_from_civil(2026, 3, 9)),
              "Standup 1380-1410;");
    CHECK_STR(get(c, 1, CF_PEOPLE),
              "+ Lovelace, Ada <ada@example.org>\n? bob@example.org");
    CHECK_STR(get(c, 1, CF_ORGANIZER), "Grace <grace@example.org>");
    CHECK_STR(get(c, 1, CF_SEQ), "3");
    gus_strlcpy(people, get(c, 1, CF_PEOPLE), sizeof people);
    gus_strlcpy(zone, get(c, 1, CF_ZONE), sizeof zone);
    /* And back. */
    f = os_open("back.ics", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(cl_export_file(c, f, CL_F_ICS), GE_OK);
    os_close(f);
    CHECK(ca_has("back.ics", "BEGIN:VTIMEZONE"));
    CHECK(ca_has("back.ics", "BEGIN:DAYLIGHT"));
    b = open_all("j.grf");
    CHECK_EQ(import(b, "back.ics", &res), GE_OK);
    CHECK_EQ(res.odd, 0);
    CHECK_STR(get(b, 1, CF_START), "2026-03-02 18:00");
    CHECK_STR(get(b, 1, CF_PEOPLE), people);
    CHECK_STR(get(b, 1, CF_ORGANIZER), "Grace <grace@example.org>");
    CHECK_STR(get(b, 1, CF_ZONE), zone);
    CHECK_STR(on_day(b, gus_days_from_civil(2026, 3, 9)),
              "Standup 1380-1410;");
    b->drop = c->drop = 1;
    cl_cal_release(b);
    cl_cal_release(c);
}

/* An invitation goes out, answers come back. */
static int home(ClCal *const *cal, const char *path)
{
    u8 buf[64];
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int i;

    io_rd_file(&r, f, buf, sizeof buf);
    i = cl_ical_home(cal, 2, &r);
    os_close(f);
    return i;
}

static void test_invite(void)
{
    static const char *const reply[] = {
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nMETHOD:REPLY\r\n",
        "BEGIN:VEVENT\r\nUID:u3\r\nDTSTART:20261228T220000Z\r\n",
        "ATTENDEE;PARTSTAT=TENTATIVE:MAILTO:ADA@example.org\r\n",
        "END:VEVENT\r\n",
        "BEGIN:VEVENT\r\nUID:unknown\r\nDTSTART:20261228T220000Z\r\n",
        "ATTENDEE;PARTSTAT=ACCEPTED:mailto:x@example.org\r\n",
        "END:VEVENT\r\nEND:VCALENDAR\r\n",
        NULL
    };
    static const char *const folded[] = {
        "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\n", "UID:u\r\n 3\r\nEND:VEVENT\r\n",
        NULL
    };
    ClImport res;
    ClCal *c, *two[2];
    u8 buf[256];
    IoWr w;
    OsFile f;
    u32 count;

    ca_write("z.grf", zhead, zevents);
    c = open_all("z.grf");
    f = os_open("inv.ics", OS_WR | OS_CREATE | OS_TRUNC);
    io_wr_file(&w, f, buf, sizeof buf);
    CHECK_EQ(cl_invite_write(c, rec_find(c->set, 3), &w), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    CHECK(ca_has("inv.ics", "METHOD:REQUEST\r\n"));
    CHECK(ca_has("inv.ics", "UID:u3\r\n"));
    CHECK(ca_has("inv.ics", "RSVP=TRUE:mailto:ada@"));
    CHECK(ca_has("inv.ics", "PARTSTAT=ACCEPTED"));
    CHECK(ca_has("inv.ics", "TZID=Australia/Sydney"));
    CHECK(!ca_has("inv.ics", "Call home"));
    CHECK(!ca_has("inv.ics", "Here"));
    count = rec_count(c->set);
    ca_write("reply.ics", reply, NULL);
    CHECK_EQ(import(c, "reply.ics", &res), GE_OK);
    CHECK_EQ(res.answers, 1);
    CHECK_EQ(res.added, 0);
    CHECK_EQ(rec_count(c->set), count);
    CHECK_STR(get(c, 3, CF_PEOPLE),
              "~ Ada Lovelace <ada@example.org>\n+ bob@example.org");
    CHECK_STR(get(c, 3, CF_START), "2026-12-29 09:00");
    CHECK_EQ(doc_undo(c->doc), GE_OK);
    CHECK_STR(get(c, 3, CF_PEOPLE),
              "? Ada Lovelace <ada@example.org>\n+ bob@example.org");
    /* Of several calendars it goes to the one with the event. */
    two[0] = open_all("v9.grf");
    two[1] = c;
    CHECK_EQ(home(two, "reply.ics"), 1);
    ca_write("reply.ics", folded, NULL);
    CHECK_EQ(home(two, "reply.ics"), 1);
    ca_write("reply.ics", folded + 1, NULL);
    CHECK_EQ(home(two, "reply.ics"), 0);
    two[0]->drop = 1;
    cl_cal_release(two[0]);
    c->drop = 1;
    cl_cal_release(c);
}

/* The event u9 as somebody sends it. */
static int sent(ClCal *c, const char *method, int seq, const char *stamp,
                const char *title, ClImport *res)
{
    static char text[600];
    static const char *const lines[] = { text, NULL };

    gus_fmt(text, sizeof text, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            "METHOD:%s\r\nBEGIN:VEVENT\r\nUID:u9\r\nDTSTAMP:%s\r\n"
            "SEQUENCE:%d\r\nORGANIZER:mailto:grace@example.org\r\n"
            "ATTENDEE:mailto:me@example.org\r\nDTSTART:20261230T%02d0000\r\n"
            "SUMMARY:%s\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n",
            method, stamp, seq, 9 + seq, title);
    ca_write("sent.ics", lines, NULL);
    return import(c, "sent.ics", res);
}

/* The last version of an invitation counts, not the one imported last. */
static void test_versions(void)
{
    static const char early[] = "20261201T080000Z",
                      late[] = "20261201T093000Z";
    ClImport res;
    ClCal *c = open_all("v9.grf");

    CHECK_EQ(sent(c, "REQUEST", 1, early, "One", &res), GE_OK);
    CHECK_EQ(res.added, 1);
    CHECK_STR(get(c, 1, CF_STAMP), early);
    /* Changed, and the first one again. */
    CHECK_EQ(sent(c, "REQUEST", 10, late, "Ten", &res), GE_OK);
    CHECK_EQ(res.changed, 1);
    CHECK_EQ(res.older, 0);
    CHECK_EQ(sent(c, "REQUEST", 9, late, "Nine", &res), GE_OK);
    CHECK_EQ(res.older, 1);
    CHECK_EQ(res.changed, 0);
    CHECK_STR(get(c, 1, CF_TITLE), "Ten");
    CHECK_STR(get(c, 1, CF_START), "2026-12-30 19:00");
    /* The same number: when it was sent decides; twice the same is no harm. */
    CHECK_EQ(sent(c, "REQUEST", 10, early, "Before", &res), GE_OK);
    CHECK_EQ(res.older, 1);
    CHECK_STR(get(c, 1, CF_TITLE), "Ten");
    CHECK_EQ(sent(c, "REQUEST", 10, late, "Ten again", &res), GE_OK);
    CHECK_EQ(res.changed, 1);
    CHECK_STR(get(c, 1, CF_TITLE), "Ten again");
    /* Nor does an old cancellation take the event away. */
    CHECK_EQ(sent(c, "CANCEL", 9, early, "Off", &res), GE_OK);
    CHECK_EQ(res.older, 1);
    CHECK_EQ(rec_count(c->set), 1);
    CHECK_EQ(sent(c, "CANCEL", 11, late, "Off", &res), GE_OK);
    CHECK_EQ(res.older, 0);
    CHECK_EQ(rec_count(c->set), 0);
    c->drop = 1;
    cl_cal_release(c);
}

static void test_people(void)
{
    char text[200], words[120], name[40], mail[40];

    text[0] = 0;
    CHECK(cl_person_add(text, sizeof text, CLP_ASKED, "Ada L <a@x>"));
    CHECK(cl_person_add(text, sizeof text, CLP_YES, "Ben"));
    CHECK(cl_person_add(text, sizeof text, CLP_NO, "Ada <A@X>"));
    CHECK_STR(text, "- Ada L <a@x>\n+ Ben");
    CHECK(!cl_person_add(text, 24, CLP_NO, "Somebody else"));
    cl_people_words(text, words, sizeof words);
    CHECK_STR(words, "With Ada L (no), Ben (yes)");
    cl_person_split("Ada L <a@x>", name, sizeof name, mail, sizeof mail);
    CHECK_STR(name, "Ada L");
    CHECK_STR(mail, "a@x");
    cl_person_split("b@y", name, sizeof name, mail, sizeof mail);
    CHECK_STR(name, "");
    CHECK_STR(mail, "b@y");
}

/* ---- working hours, holidays, free time ---- */

static void test_hours(void)
{
    i16 a, b;

    cl_work_hours(&a, &b);
    CHECK_EQ(a, 540);
    CHECK_EQ(b, 1020);
    CHECK(cl_work_day(TODAY));
    CHECK(!cl_work_day(gus_days_from_civil(2026, 12, 27)));
    CHECK_EQ(app_setting_set("cal.hours", "8:30-12:00"), GE_OK);
    CHECK_EQ(app_setting_set("cal.workdays", "26"), GE_OK);
    cl_work_hours(&a, &b);
    CHECK_EQ(a, 510);
    CHECK_EQ(b, 720);
    CHECK(!cl_work_day(TODAY + 1));
    CHECK(cl_work_day(TODAY + 4));
    CHECK_EQ(app_setting_set("cal.hours", "17-9"), GE_OK);
    cl_work_hours(&a, &b);
    CHECK_EQ(a, 540);
    CHECK_EQ(app_setting_set("cal.hours", ""), GE_OK);
    CHECK_EQ(app_setting_set("cal.workdays", "12345"), GE_OK);
}

#ifdef GUS_FULL
static void test_free(void)
{
    ClCal *c[2];
    i32 day = TODAY;
    int from = 8 * 60;

    CHECK_EQ(app_setting_set("cal.zone", ""), GE_OK);
    ca_book("f.grf");
    c[0] = open_all("f.grf");
    c[1] = open_all("hol.grf");
    /* Team 9-10, lunch 12-13, dentist 14:30-15:15. */
    CHECK_EQ(cl_free_find(c, 2, 0, 60, &day, &from), GE_OK);
    CHECK_EQ(day, TODAY);
    CHECK_EQ(from, 600);
    from = 611;
    CHECK_EQ(cl_free_find(c, 2, 0, 90, &day, &from), GE_OK);
    CHECK_EQ(from, 615);
    from = 600;
    CHECK_EQ(cl_free_find(c, 2, 0, 180, &day, &from), GE_OK);
    CHECK_EQ(day, TODAY + 1);
    CHECK_EQ(from, 540);
    /* New Year is a holiday, then comes a weekend. */
    CHECK_EQ(cl_holidays_make(c[1], tui_str(STR_CL_H_US)), GE_OK);
    CHECK_EQ(rec_count(c[1]->set), 11);
    while (cl_index_slice(c[1], 1000))
        ;
    day = TODAY + 3;
    from = 0;
    CHECK_EQ(cl_free_find(c, 2, 0, 60, &day, &from), GE_OK);
    CHECK_EQ(day, TODAY + 6);
    CHECK_STR(on_day(c[1], gus_days_from_civil(2027, 11, 25)),
              "Thanksgiving Day 0-1440;");
    CHECK_STR(on_day(c[1], gus_days_from_civil(2027, 5, 31)),
              "Memorial Day 0-1440;");
    CHECK_STR(on_day(c[1], gus_days_from_civil(2027, 7, 4)),
              "Independence Day 0-1440;");
    day = TODAY;
    CHECK_EQ(cl_free_find(c, 2, 0, 24 * 60, &day, &from), GE_NOTFOUND);
    c[0]->drop = c[1]->drop = 1;
    cl_cal_release(c[0]);
    cl_cal_release(c[1]);
}
#endif

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    GT_RUN(test_rules);
    GT_RUN(test_walls);
    GT_RUN(test_typed);
    GT_RUN(test_names);
    GT_RUN(test_events);
    GT_RUN(test_now);
    GT_RUN(test_ics);
    GT_RUN(test_invite);
    GT_RUN(test_versions);
    GT_RUN(test_people);
    GT_RUN(test_hours);
#ifdef GUS_FULL
    GT_RUN(test_free);
#endif
    app_reset();
    tk_end();
    return GT_END();
}
