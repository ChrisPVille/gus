/* t_cal_io.c -- Cal without its window: iCalendar, the command line, pages,
 * reminders and Desk's home window. */
#include "gus.h"
#include "gtest.h"
#include "t_cal.h"
#include "gusdesk.h"
#include "t_noted.h"
#include "appprint.h"

/* As other programs write them. */
static const char *const foreign[] = {
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//x//EN\r\n",
    "BEGIN:VTIMEZONE\r\nTZID:Europe/Berlin\r\n",
    "BEGIN:DAYLIGHT\r\nTZOFFSETFROM:+0100\r\nTZOFFSETTO:+0200\r\n",
    "DTSTART:19700329T020000\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\r\n",
    "END:DAYLIGHT\r\nBEGIN:STANDARD\r\nTZOFFSETFROM:+0200\r\n",
    "TZOFFSETTO:+0100\r\nDTSTART:19701025T030000\r\n",
    "RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\r\nEND:STANDARD\r\n",
    "END:VTIMEZONE\r\n",
    "BEGIN:VEVENT\r\nUID:a@x\r\nDTSTART;TZID=Europe/Berlin:20260701T100000\r\n",
    "DURATION:PT1H30M\r\nSUMMARY:M\xC3\xBCnchen\\, B\xC3\xBCro\r\n",
    "LOCATION:Hof\r\nDESCRIPTION:one\\ntwo\r\n  words\r\n",
    "BEGIN:VALARM\r\nTRIGGER:-PT10M\r\nACTION:DISPLAY\r\n",
    "DESCRIPTION:not this\r\nEND:VALARM\r\nEND:VEVENT\r\n",
    "BEGIN:VEVENT\r\nUID:b@x\r\nDTSTART:20260115T080000Z\r\n",
    "DTEND:20260115T090000Z\r\nSUMMARY:Call\r\n",
    "RRULE:FREQ=DAILY;COUNT=5\r\nEXDATE:20260117T080000Z\r\n",
    "CLASS:PRIVATE\r\nEND:VEVENT\r\n",
    "BEGIN:VEVENT\r\nUID:b@x\r\nRECURRENCE-ID:20260118T080000Z\r\n",
    "DTSTART:20260118T100000Z\r\nDTEND:20260118T110000Z\r\n",
    "SUMMARY:Call later\r\nEND:VEVENT\r\n",
    "BEGIN:VEVENT\r\nUID:c@x\r\nDTSTART;VALUE=DATE:20260801\r\n",
    "DTEND;VALUE=DATE:20260815\r\nSUMMARY:Holiday\r\nEND:VEVENT\r\n",
    "BEGIN:VEVENT\r\nUID:d@x\r\nDTSTART:20260301T120000\r\n",
    "RRULE:FREQ=HOURLY\r\nSUMMARY:Pills\r\nEND:VEVENT\r\n",
    "END:VCALENDAR\r\n",
    NULL
};

static const char *field(const ClCal *c, u32 id, int f)
{
    static char buf[400];
    RecNo no = rec_find(c->set, id);

    buf[0] = 0;
    if (no != REC_NONE)
        rec_get(c->set, no, c->map.f[f], buf, sizeof buf);
    return buf;
}

static int zones;               /* there is a zone database */

static ClCal *open_cal(const char *path)
{
    ClCal *c = NULL;

    CHECK_EQ(cl_cal_open(&c, path, 0, 1), GE_OK);
    while (cl_index_slice(c, 1000))
        ;
    return c;
}

static int import(ClCal *c, const char *path, ClImport *res)
{
    OsFile f = os_open(path, OS_RD);
    int rc = cl_import_file(c, f, cl_format(os_path_ext(path)), 0, res);

    os_close(f);
    return rc;
}

static void test_ical_read(void)
{
    ClImport res;
    ClCal *c;

    ca_write("in.ics", foreign, NULL);
    c = open_cal("i.grf");
    CHECK_EQ(import(c, "in.ics", &res), GE_OK);
    CHECK_EQ(res.added, 5);
    CHECK_EQ(res.changed, 0);
    CHECK_EQ(res.odd, 1);
    CHECK_STR(field(c, 1, CF_TITLE), "M\xFCnchen, B\xFCro");
    CHECK_STR(field(c, 1, CF_PLACE), "Hof");
    CHECK_STR(field(c, 1, CF_NOTE), "one\ntwo words");
    CHECK_STR(field(c, 1, CF_REMIND), "10");
    CHECK_STR(field(c, 1, CF_UID), "a@x");
    /* It keeps its zone; so does one in UTC that repeats. */
    CHECK_STR(field(c, 1, CF_START), "2026-07-01 10:00");
    CHECK_STR(field(c, 1, CF_ZONE), zones
              ? "Europe/Berlin CET-1CEST,M3.5.0,M10.5.0/3"
              : "Europe/Berlin <+0100>-1:00<+0200>-2:00,M3.5.0/2:00,"
                "M10.5.0/3:00");         /* from the file alone */
    CHECK_STR(field(c, 2, CF_START), "2026-01-15 08:00");
    CHECK_STR(field(c, 2, CF_ZONE), "UTC UTC0");
    CHECK_STR(field(c, 2, CF_REPEAT), "FREQ=DAILY;COUNT=5");
    CHECK_STR(field(c, 2, CF_SKIP), "2026-01-17,2026-01-18");
    CHECK_STR(field(c, 2, CF_PRIVATE), "1");
    CHECK_STR(field(c, 3, CF_SERIES), "2");
    CHECK_STR(field(c, 3, CF_INSTEAD), "2026-01-18");
    CHECK_STR(field(c, 4, CF_START), "2026-08-01");
    CHECK_STR(field(c, 4, CF_END), "2026-08-14");
    CHECK_STR(field(c, 5, CF_START), "2026-03-01 12:00");
    /* The same file once more changes nothing in number. */
    CHECK_EQ(import(c, "in.ics", &res), GE_OK);
    CHECK_EQ(res.added, 0);
    CHECK_EQ(rec_count(c->set), 5);
    CHECK_STR(field(c, 2, CF_SKIP), "2026-01-17,2026-01-18");
    CHECK_EQ(doc_undo(c->doc), GE_OK);
    CHECK_EQ(doc_undo(c->doc), GE_OK);
    CHECK_EQ(rec_count(c->set), 0);
    c->drop = 1;
    cl_cal_release(c);
}

/* What Cal writes it reads again, field by field. */
static void round_trip(const char *file, const char *back)
{
    ClCal *a = open_cal("p.grf"), *b = open_cal(back);
    OsFile f = os_open(file, OS_WR | OS_CREATE | OS_TRUNC);
    char want[400];
    ClImport res;
    RecNo no;
    u32 id;
    int i;

    CHECK_EQ(cl_export_file(a, f, cl_format(os_path_ext(file))), GE_OK);
    os_close(f);
    CHECK_EQ(import(b, file, &res), GE_OK);
    CHECK_EQ(res.added, rec_count(a->set));
    CHECK_EQ(res.odd, 0);
    CHECK_EQ(rec_count(b->set), rec_count(a->set));
    for (no = rec_next(a->set, REC_NONE); no != REC_NONE;
         no = rec_next(a->set, no)) {
        gus_strlcpy(want, field(a, rec_id(a->set, no), CF_TITLE),
                    sizeof want);
        for (id = 1; id <= 20; id++)
            if (strcmp(field(b, id, CF_TITLE), want) == 0)
                break;
        for (i = 0; i < CF_COUNT; i++) {
            if (i == CF_SERIES || i == CF_UID)
                continue;               /* the numbers are new */
            gus_strlcpy(want, field(a, rec_id(a->set, no), i), sizeof want);
            if (i == CF_SKIP)
                CHECK_EQ(strlen(field(b, id, i)), strlen(want));
            else
                CHECK_STR(field(b, id, i), want);
        }
    }
    b->drop = 1;
    cl_cal_release(b);
    cl_cal_release(a);
}

static void test_round_trip(void)
{
    ca_book("p.grf");
    round_trip("out.ics", "b1.grf");
    CHECK(ca_has("out.ics", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"));
    CHECK(ca_has("out.ics", "RRULE:FREQ=WEEKLY\r\n"));
    CHECK(ca_has("out.ics", "RECURRENCE-ID"));
    CHECK(ca_has("out.ics", "DTSTART;VALUE=DATE:20261224\r\n"));
    CHECK(ca_has("out.ics", "DTEND;VALUE=DATE:20261228\r\n"));
    round_trip("out.csv", "b2.grf");
}

/* What GUS has not comes in as its number and goes out as itself. */
static void test_tags(void)
{
    static const char ics[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
        "BEGIN:VEVENT\r\nUID:p@x\r\nDTSTART:20260115T080000Z\r\n"
        "DTEND:20260115T090000Z\r\nSUMMARY:\xC5\x81\xC3\xB3""d\xC5\xBA {x}\\, \xF0\x9F\x98\x80\r\n"
        "END:VEVENT\r\nEND:VCALENDAR\r\n";
    ClImport res;
    ClCal *c = open_cal("t1.grf");
    OsFile f = os_open("t1.ics", OS_WR | OS_CREATE | OS_TRUNC);
    char buf[300];
    int n = gus_fmt(buf, sizeof buf, "%s", ics);

    CHECK_EQ(os_write(f, buf, n), n);
    os_close(f);
    CHECK_EQ(import(c, "t1.ics", &res), GE_OK);
    CHECK_STR(field(c, 1, CF_TITLE), "{u+0141}\363d{u+017a} {x}, {u+1f600}");
    f = os_open("t2.ics", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(cl_export_file(c, f, cl_format("ics")), GE_OK);
    os_close(f);
    CHECK(ca_has("t2.ics", "SUMMARY:\xC5\x81\xC3\xB3""d\xC5\xBA {x}\\, \xF0\x9F\x98\x80\r\n"));
    c->drop = 1;
    cl_cal_release(c);
}

/* Export right after opening, of a file that is not looked through yet. */
static void test_large(void)
{
    static const char *const file[] = { "big.ics", "big.csv" };
    ClImport res;
    ClCal *c;
    OsFile f;
    int i;

    ca_big("big.grf");
    for (i = 0; i < 2; i++) {
        CHECK_EQ(cl_cal_open(&c, "big.grf", 0, 1), GE_OK);
        f = os_open(file[i], OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(cl_export_file(c, f, cl_format(os_path_ext(file[i]))),
                 GE_OK);
        os_close(f);
        cl_cal_release(c);
        c = open_cal("copy.grf");
        CHECK_EQ(import(c, file[i], &res), GE_OK);
        CHECK_EQ(res.added, BIG);
        CHECK_EQ(rec_count(c->set), BIG);
        c->drop = 1;
        cl_cal_release(c);
    }
    CHECK_EQ(ca_batch("today -o t.txt big.grf"), 0);
    CHECK(ca_has("t.txt", "Event 376, Building 5"));
}

static void test_batch(void)
{
    ca_book("p.grf");
    CHECK_EQ(ca_batch("today -o t.txt p.grf"), 0);
    CHECK(ca_has("t.txt", "Tue 2026-12-29  9:00-10:00   Team meeting, Room 4"));
    CHECK(ca_has("t.txt", "Dentist, 12 Dorset Street"));
    CHECK(!ca_has("t.txt", "Night train"));
    CHECK_EQ(ca_batch("tomorrow -o t.txt p.grf"), 0);
    CHECK(ca_has("t.txt", "Night train"));
    CHECK(!ca_has("t.txt", "Dentist"));
    CHECK_EQ(ca_batch("--list --from 2026-12-14 --days 9 -o t.txt p.grf"), 0);
    CHECK(ca_has("t.txt", "Team meeting (moved)"));
    CHECK(!ca_has("t.txt", "2026-12-15"));
    CHECK(!ca_has("t.txt", "2026-12-22"));
    CHECK_EQ(ca_batch("--export ics -o b.ics p.grf"), 0);
    CHECK(ca_has("b.ics", "SUMMARY:Dentist"));
    CHECK_EQ(ca_batch("--export nix p.grf"), 1);
    CHECK_EQ(ca_batch("--list --days 0 p.grf"), 1);
    CHECK_EQ(ca_batch("--list --frob p.grf"), 1);
    CHECK_EQ(ca_batch("--list missing.grf"), 1);
    CHECK_EQ(ca_batch("--list --print p.grf"), 1);
}

#ifdef GUS_FULL
static void test_print(void)
{
    ca_book("p.grf");
    CHECK_EQ(ca_batch("--export prn --view day -o d.prn p.grf"), 0);
    CHECK(ca_has("d.prn", "Tuesday, 2026-12-29"));
    CHECK(ca_has("d.prn", "Dentist"));
    CHECK_EQ(ca_batch("--export prn --view week -o w.prn p.grf"), 0);
    CHECK(ca_has("w.prn", "Lunch"));
    CHECK_EQ(ca_batch("--export prn --view month -o m.prn p.grf"), 0);
    CHECK(ca_has("m.prn", "December 2026"));
    CHECK_EQ(ca_batch("--export prn --view agenda -o a.prn p.grf"), 0);
    CHECK(ca_has("a.prn", "New Year"));
    CHECK_EQ(ca_batch("--export ps --view month --count 2 -o m.ps p.grf"), 0);
    CHECK(ca_has("m.ps", "%!PS-Adobe"));
    CHECK_EQ(ca_batch("--export pdf --view week -o w.pdf p.grf"), 0);
    CHECK(ca_has("w.pdf", "%PDF-1."));
    CHECK_EQ(ca_batch("--export pcl --view agenda -o a.pcl p.grf"), 0);
    CHECK(ca_file("a.pcl")[0] == 27);
}

static void type_prn(void)
{
    const char *s = "x.prn";

    for (; *s; s++)
        tk_key((u8)*s);
}

/* The job is in the queue with the events as they were (PR-14). */
static void test_queue(void)
{
    static const Step day[] = {
        { SK_ALT | 'd', NULL, 0 }, { SK_ALT | 'f', NULL, 0 },
        { 0, NULL, type_prn }, { SK_ENTER, NULL, 0 }
    };

    ca_book("p.grf");
    ca_mem("p.grf");
    app_print_init();
    SCRIPT(day);
    tui_cmd(CMD_FILE_PRINT, NULL);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(rec_delete(cl_wins->cal[0]->doc, 1, 0), GE_OK);
    tk_drain();
    CHECK(noted("Exported x.prn"));
    CHECK(ca_has("x.prn", "Dentist"));
    /* A slow machine has rested long enough by now to save the book itself. */
    CHECK_EQ(rec_book_save(cl_wins->cal[0]->book), GE_OK);
    ca_end();
    os_remove("x.prn");

    /* Who leaves at once has the whole file, too, and is not asked. */
    ca_book("p.grf");
    ca_mem("p.grf");
    app_print_init();
    SCRIPT(day);
    tui_cmd(CMD_FILE_PRINT, NULL);
    CHECK_EQ(app_printing(), 1);
    CHECK(!noted("Exported x.prn"));    /* not before it is there */
    CHECK_EQ(tui_cmd(CMD_APP_QUIT, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    CHECK(tui_quitting());
    CHECK_EQ(app_printing(), 0);
    CHECK(noted("Exported x.prn"));
    CHECK(ca_has("x.prn", "Dentist"));
    ca_end();
    os_remove("x.prn");
}
#endif

/* Lets time go by for the last line, with a key or without one, and looks. */
static int tk_settles_to(const char *text, int key)
{
    const u16 was = tui_typing_ms;
    int i;

    tui_typing_ms = 0;
    for (i = 0; i < 8; i++)
        tui_status_tick();
    if (key)
        tk_type(SK_LEFT);
    for (i = 0; i < 3; i++) {
        (void)tui_step(300);
        app_remind_look();
    }
    tk_drain();
    tui_typing_ms = was;
    return tk_shows(24, text);
}

/* Reminders reach the session's list, and its notes when they are due. */
static void test_remind(void)
{
    char path[GUS_PATH_MAX], conf[GUS_PATH_MAX], line[120];
    static const char *const next[] = {
        "@1\t2026-12-31 09:00\t2026-12-31 10:00\tFREQ=DAILY;COUNT=3\t"
        "2027-01-01\t15\t\t\t\tPills\n",
        "@2\t2027-01-03\t\t\t\t-480\t\t\t\tAll day\n",
        "@3\t2026-12-01 09:00\t\t\t\t15\t\t\t\tLong ago\n",
        NULL
    };
    u32 t = os_time();
    long now = (long)(t / 60) + os_tz_offset(t) / 60;

    CHECK_EQ(rec_default_path(path, sizeof path, "cal.grf"), GE_OK);
    ca_write(path, ca_head, next);
    CHECK(tk_open_mem(80, 25));
    tui_day_fixed = TODAY;
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cal_show(TODAY), GE_OK);
    ca_drain();
    cl_watch_finish(cl_wins);
    CHECK_EQ(app_config_path(conf, sizeof conf, "remind"), GE_OK);
#define AT(day, min) ((long)(day) * 1440 + (min))
    if (AT(TODAY + 2, 525) > now) {     /* as long as they are to come */
        gus_fmt(line, sizeof line, "%ld cal 2026-12-31 9:00-10:00  Pills\n",
                AT(TODAY + 2, 525));
        CHECK(ca_has(conf, line));
        gus_fmt(line, sizeof line, "%ld cal 2027-01-02 9:00-10:00  Pills\n",
                AT(TODAY + 4, 525));
        CHECK(ca_has(conf, line));
        CHECK(!ca_has(conf, "2027-01-01"));
        gus_fmt(line, sizeof line, "%ld cal 2027-01-03", AT(TODAY + 5, 480));
        CHECK(ca_has(conf, line));
        CHECK(!ca_has(conf, "Long ago"));
    }
    ca_end();
    /* The next session: one is due, one is too old, one is to come. */
    gus_fmt(line, sizeof line, "%ld cal Now\n%ld cal Old\n%ld cal Two\n"
            "%ld plan Later\n", now - 5, now - 9000, now - 5, now + 9000);
    {
        OsFile f = os_open(conf, OS_WR | OS_CREATE | OS_TRUNC);

        CHECK_EQ(os_write(f, line, (u16)strlen(line)), strlen(line));
        os_close(f);
    }
    CHECK(tk_open_mem(80, 25));
    app_remind_look();
    CHECK(app_note(0) != NULL);
    CHECK_STR(app_note(0) != NULL ? app_note(0) : "", "Two");
    CHECK_STR(app_note(1) != NULL ? app_note(1) : "", "Now");
    CHECK(app_note(2) == NULL);
    /* One after the other, each until it is read; again after something else. */
    tk_drain();
    CHECK(tk_shows(24, "Now"));
    tui_status_msg("Saved");
    CHECK(tk_settles_to("Now", 0));
    CHECK(tk_settles_to("Two", 1));
    CHECK(tk_settles_to("F1 Help", 1));
    CHECK(!ca_has(conf, "Now"));
    CHECK(!ca_has(conf, "Old"));
    CHECK(ca_has(conf, "plan Later"));
    /* A module gives a new list: the others keep theirs. */
    gus_fmt(line, sizeof line, "%ld Soon\n%ld Past", now + 100, now - 100);
    CHECK_EQ(app_remind_set("cal", line), GE_OK);
    CHECK(ca_has(conf, "cal Soon"));
    CHECK(!ca_has(conf, "Past"));
    CHECK_EQ(app_remind_set("cal", ""), GE_OK);
    CHECK(!ca_has(conf, "cal"));
    CHECK(ca_has(conf, "plan Later"));
    tk_close();
    app_reset();
}

/* Import and export show how far they are, and Esc stops them (UX-029). */
static void test_stopped(void)
{
    char line[120];
    ClImport res;
    ClCal *c;
    OsFile f = os_open("many.ics", OS_WR | OS_CREATE | OS_TRUNC);
    int i, pass;

    CHECK(f >= 0);
    for (i = 0; i < 90; i++) {
        gus_fmt(line, sizeof line, "%sBEGIN:VEVENT\r\nUID:%d@x\r\nSUMMARY:"
                "Event %d\r\nDTSTART:20270104T090000\r\nEND:VEVENT\r\n",
                i == 0 ? "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n" : "", i, i);
        CHECK_EQ(os_write(f, line, (u16)strlen(line)), (i16)strlen(line));
    }
    CHECK_EQ(os_write(f, "END:VCALENDAR\r\n", 15), 15);
    os_close(f);
    CHECK(tk_open_mem(80, 25));
    c = open_cal("many.grf");
    for (pass = 0; pass < 2; pass++) {
        /* A box as after some time, and Esc in it or not. */
        tui_progress_begin("x", "x");
        os_sleep(400);
        CHECK_EQ(tui_progress_update(0), GE_OK);
        if (pass == 0)
            tk_key(SK_ESC);
        f = os_open("many.ics", OS_RD);
        CHECK_EQ(cl_import_file(c, f, CL_F_ICS, 1, &res),
                 pass == 0 ? GE_CANCEL : GE_OK);
        os_close(f);
        tui_progress_end();
        CHECK(pass == 0 ? res.added < 90 : rec_count(c->set) == 90);
    }
    tui_progress_begin("x", "x");
    os_sleep(400);
    CHECK_EQ(tui_progress_update(0), GE_OK);
    tk_key(SK_ESC);
    app_tell_begin("x", "x", 1000);
    f = os_open("many.out", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(cl_export_file(c, f, CL_F_ICS), GE_CANCEL);
    os_close(f);
    app_tell_end();
    tui_progress_end();
    cl_cal_release(c);
    tk_close();
}

int main(int argc, char **argv)
{
    ca_main(argc, argv);
    zones = ca_zones();
    GT_RUN(test_ical_read);
    GT_RUN(test_round_trip);
    GT_RUN(test_tags);
    GT_RUN(test_large);
    GT_RUN(test_stopped);
    GT_RUN(test_batch);
#ifdef GUS_FULL
    GT_RUN(test_print);
    GT_RUN(test_queue);
#endif
    GT_RUN(test_remind);
    tk_end();
    return GT_END();
}
