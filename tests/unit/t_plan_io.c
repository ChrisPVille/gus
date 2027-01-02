/* t_plan_io.c -- Plan without a screen: iCalendar, CSV, the command line,
 * pages, the time log. */
#include "gus.h"
#include "gtest.h"
#include "t_plan.h"

/* Tasks as other programs write them: a subtask before its parent, a folded
 * line, times, alarms, rules. */
#ifdef GUS_FULL
static const char *const foreign[] = {
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nX-WR-CALNAME:Garten\r\n",
    "BEGIN:VTIMEZONE\r\nTZID:Europe/Berlin\r\nEND:VTIMEZONE\r\n",
    "BEGIN:VTODO\r\nUID:kid@x\r\nSUMMARY:B\xC3\xA4ume sch\r\n",
    " neiden\\, zwei\r\nRELATED-TO:mom@x\r\nPRIORITY:2\r\n",
    "DUE;TZID=\"Europe/Berlin\":20270105T170000\r\nBEGIN:VALARM\r\n",
    "TRIGGER:-PT1H30M\r\nACTION:DISPLAY\r\nDESCRIPTION:no\r\n",
    "END:VALARM\r\nEND:VTODO\r\n",
    "BEGIN:VEVENT\r\nUID:ev@x\r\nSUMMARY:not a task\r\nEND:VEVENT\r\n",
    "BEGIN:VTODO\nUID:mom@x\nSUMMARY:Garden\nSTATUS:IN-PROCESS\n",
    "CATEGORIES:a,b\nCATEGORIES:c\nDESCRIPTION:One\\nTwo\\;\n",
    "DTSTART;VALUE=DATE:20261230\nPERCENT-COMPLETE:40\nEND:VTODO\n",
    "BEGIN:VTODO\nUID:rule@x\nSUMMARY:Water\nDUE;VALUE=DATE:20270104\n",
    "RRULE:FREQ=WEEKLY;INTERVAL=2;COUNT=3;BYDAY=MO\nPRIORITY:7\n",
    "RELATED-TO;RELTYPE=DEPENDS-ON:mom@x\nRELATED-TO;RELTYPE=SIBLING:q\n",
    "END:VTODO\nBEGIN:VTODO\nUID:odd@x\nSUMMARY:Odd\n",
    "DUE:20270104\nRRULE:FREQ=MONTHLY;BYDAY=2TU\nRELATED-TO:odd@x\n",
    "STATUS:COMPLETED\nCOMPLETED:20261201T120000Z\nEND:VTODO\n",
    "END:VCALENDAR\n",
    NULL
};
#endif

static Doc *plan(const char *path)
{
    Doc *d = NULL;

    CHECK_EQ(doc_open(&d, &pl_type, path, DOC_CREATE, NULL), GE_OK);
    pl_map(&pt_map, rec_of(d));
    return d;
}

static int import(Doc *d, const char *path, int fmt, u16 *added)
{
    OsFile f = os_open(path, OS_RD);
    u16 unknown;
    int rc = pl_import(d, f, fmt, 0, added, &unknown);

    os_close(f);
    CHECK_EQ(unknown, 0);
    return rc;
}

static const char *shape(Doc *d)
{
    const char *s;
    RecView *v;

    CHECK_EQ(rec_view_new(&v, rec_of(d), NULL), GE_OK);
    s = pt_shape(v);
    rec_view_free(v);
    return s;
}

#ifdef GUS_FULL
static void test_ical_read(void)
{
    static const char *const bad[] = { "Dear Sir\n", NULL };
    const RecSet *s;
    u16 added;
    Doc *d;

    pt_file("in.ics", foreign);
    d = plan("v.grf");
    s = rec_of(d);
    CHECK_EQ(import(d, "in.ics", PL_F_ICS, &added), GE_OK);
    CHECK_EQ(added, 4);
    CHECK_STR(shape(d), "2 .1 3 4");
    CHECK_STR(pt_get(s, 1, PF_TITLE), "B\xE4ume schneiden, zwei");
    CHECK_STR(pt_get(s, 1, PF_PRIO), "high");
    CHECK_STR(pt_get(s, 1, PF_DUE), "2027-01-05");
    CHECK_STR(pt_get(s, 1, PF_REMIND), "2027-01-05 15:30");
    CHECK_STR(pt_get(s, 1, PF_LIST), "Garten");
    CHECK_STR(pt_get(s, 1, PF_NOTE), "");
    CHECK_STR(pt_get(s, 2, PF_STATUS), "doing");
    CHECK_STR(pt_get(s, 2, PF_START), "2026-12-30");
    CHECK_STR(pt_get(s, 2, PF_TAGS), "a,b,c");
    CHECK_STR(pt_get(s, 2, PF_NOTE), "One\nTwo;");
    CHECK_STR(pt_get(s, 3, PF_REPEAT), "weekly");
    CHECK_STR(pt_get(s, 3, PF_EVERY), "2");
    CHECK_STR(pt_get(s, 3, PF_UNTIL), "2027-02-01");
    CHECK_STR(pt_get(s, 3, PF_PRIO), "low");
    CHECK_STR(pt_get(s, 3, PF_AFTER), "2");
    CHECK_STR(pt_get(s, 4, PF_REPEAT), "");
    CHECK_STR(pt_get(s, 4, PF_NOTE), "Repeats: FREQ=MONTHLY;BYDAY=2TU");
    CHECK_STR(pt_get(s, 4, PF_STATUS), "done");
    CHECK_STR(pt_get(s, 4, PF_DONE), "2026-12-01");
    CHECK_EQ(doc_undo(d), GE_OK);       /* all at once */
    CHECK_EQ(rec_count(s), 0);
    pt_file("bad.ics", bad);
    CHECK_EQ(import(d, "bad.ics", PL_F_ICS, &added), GE_FORMAT);
    doc_discard(d);
}
#endif

/* What Plan writes it reads again. */
static void round_trip(const char *fmt)
{
    static const u8 lost[] = { PF_POS, PF_LEVEL, PF_AFTER, PF_ANCHOR,
                               PF_LOG };
    char out[16], back[16], a[300];
    PlShow show;
    u16 added;
    OsFile f;
    Doc *d;
    int i;
    u32 id;

    gus_fmt(out, sizeof out, "out.%s", fmt);
    gus_fmt(back, sizeof back, "b%s.grf", fmt);
    pt_open("p.grf");
    CHECK_EQ(rec_set(pt_doc, 9, pt_map.f[PF_REMIND], "2026-12-29 08:15", 0),
             GE_OK);
    CHECK_EQ(rec_set(pt_doc, 8, pt_map.f[PF_STATUS], "todo", 0), GE_OK);
    memset(&show, 0, sizeof show);
    show.mode = PL_OUTLINE;
    show.scope = PL_ALL;
    show.today = pl_today();
    f = os_open(out, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(pl_export(pt_doc, &show, f, fmt, 0), GE_OK);
    os_close(f);
    d = plan(back);
    CHECK_EQ(import(d, out, pl_format(fmt), &added), GE_OK);
    CHECK_EQ(added, 9);
    CHECK_STR(shape(d), "1 .2 .3 .4 5 6 7 8 9");
    for (id = 1; id <= 9; id++)
        for (i = 0; i < PF_COUNT; i++) {
            if (memchr(lost, i, sizeof lost) != NULL)
                continue;
            gus_strlcpy(a, pt_get(rec_of(pt_doc), id, i), sizeof a);
            CHECK_STR(pt_get(rec_of(d), id, i), a);
        }
    if (pl_format(fmt) == PL_F_ICS)
        CHECK_STR(pt_get(rec_of(d), 4, PF_AFTER), "3");
    doc_discard(d);
    pt_close();
}

static void test_round_trips(void)
{
#ifdef GUS_UNIX
    static char east[] = "TZ=NZDT-13", west[] = "TZ=SST11", utc[] = "TZ=UTC";

    /* The day on which a task was done stays the same everywhere. */
    putenv(east);
    round_trip("ics");
    putenv(west);
    round_trip("ics");
    putenv(utc);
    round_trip("ics");
#endif
    round_trip("csv");
}

#ifdef GUS_FULL
/* Months that end early, as other programs understand them. */
static void test_rules(void)
{
    static const struct {
        const char *repeat, *every, *due, *rule;
    } r[] = {
        { "monthly", "", "2026-12-31",
          "RRULE:FREQ=MONTHLY;BYMONTHDAY=28,29,30,31;BYSETPOS=-1\r\n" },
        { "monthly", "3", "2026-12-15", "RRULE:FREQ=MONTHLY;INTERVAL=3\r\n" },
        { "weekdays", "", "2026-12-29",
          "RRULE:FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR\r\n" },
        { "yearly", "", "2028-02-29",
          "RRULE:FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=28,29;BYSETPOS=-1\r\n" },
        { "daily", "2", "2026-12-29", "RRULE:FREQ=DAILY;INTERVAL=2\r\n" }
    };
    PlShow show;
    u16 i, added;
    OsFile f;
    Doc *d;

    memset(&show, 0, sizeof show);
    show.scope = PL_ALL;
    for (i = 0; i < GUS_COUNT(r); i++) {
        pt_open("r.grf");
        CHECK_EQ(rec_set(pt_doc, 9, pt_map.f[PF_REPEAT], r[i].repeat, 0),
                 GE_OK);
        CHECK_EQ(rec_set(pt_doc, 9, pt_map.f[PF_EVERY], r[i].every, 0),
                 GE_OK);
        CHECK_EQ(rec_set(pt_doc, 9, pt_map.f[PF_DUE], r[i].due, 0), GE_OK);
        gus_strlcpy(show.find, "Ada", sizeof show.find);
        f = os_open("r.ics", OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(pl_export(pt_doc, &show, f, "ics", 0), GE_OK);
        os_close(f);
        pt_close();
        CHECK(pt_has("r.ics", r[i].rule));
        d = plan("r2.grf");
        CHECK_EQ(import(d, "r.ics", PL_F_ICS, &added), GE_OK);
        CHECK_EQ(added, 1);
        CHECK_STR(pt_get(rec_of(d), 1, PF_REPEAT), r[i].repeat);
        CHECK_STR(pt_get(rec_of(d), 1, PF_EVERY), r[i].every);
        CHECK_STR(pt_get(rec_of(d), 1, PF_DUE), r[i].due);
        CHECK_STR(pt_get(rec_of(d), 1, PF_START), "");
        doc_discard(d);
    }
}
#endif

#ifdef GUS_FULL
/* What GUS has not comes in as its number and goes out as itself. */
static void test_tags(void)
{
    static const char ics[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
        "BEGIN:VTODO\r\nUID:p@x\r\nSUMMARY:\xC5\x81\xC3\xB3""d\xC5\xBA {x}\r\n"
        "END:VTODO\r\nEND:VCALENDAR\r\n";
    PlShow show;
    u16 added;
    OsFile f = os_open("t1.ics", OS_WR | OS_CREATE | OS_TRUNC);
    Doc *d;

    CHECK_EQ(os_write(f, ics, sizeof ics - 1), (long)sizeof ics - 1);
    os_close(f);
    d = plan("t1.grf");
    CHECK_EQ(import(d, "t1.ics", PL_F_ICS, &added), GE_OK);
    CHECK_STR(pt_get(rec_of(d), 1, PF_TITLE), "{u+0141}\363d{u+017a} {x}");
    memset(&show, 0, sizeof show);
    show.scope = PL_ALL;
    f = os_open("t2.ics", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(pl_export(d, &show, f, "ics", 0), GE_OK);
    os_close(f);
    CHECK(pt_has("t2.ics", "SUMMARY:\xC5\x81\xC3\xB3""d\xC5\xBA {x}\r\n"));
    doc_discard(d);
}
#endif

/* ================= the command line ================= */

static void test_batch(void)
{
    static char list[] = "waiting\t2026-12-22\tOffice\tSend the report";
    char want[80];

    pt_file("c.grf", pt_house);
    CHECK_EQ(pt_batch("--add Buy_nails_@Home_/+1_#shop c.grf"), 0);
    CHECK(pt_has("c.grf", "\tBuy nails\ttodo\tnormal\t\t2026-12-30\tHome"
                 "\tshop"));
    CHECK_EQ(pt_batch("--list -o l.txt --due c.grf"), 0);
    CHECK(strncmp(pt_read("l.txt"), list, strlen(list)) == 0);
    CHECK(pt_has("l.txt", "Call Ada"));
    CHECK(!pt_has("l.txt", "Weekly"));
    CHECK_EQ(pt_batch("--list -o l.txt --in Home --tag garden --all c.grf"),
             0);
    CHECK(pt_has("l.txt", "Buy paint") && pt_has("l.txt", "Paint the fence"));
    CHECK(!pt_has("l.txt", "Sand"));
    CHECK_EQ(pt_batch("--export log -o t.csv c.grf"), 0);
    gus_fmt(want, sizeof want, "Date,List,Task,Minutes,What%s",
            os_names_83() ? "\r\n" : "\n");
    CHECK(strncmp(pt_read("t.csv"), want, strlen(want)) == 0);
    CHECK(pt_has("t.csv", "2026-12-28,\"Home\",\"Sand the boards\",30,"
                 "\"First board\""));
    CHECK(pt_has("t.csv", "2026-12-29,\"Home\",\"Sand the boards\",45,\"\""));
    /* What cannot be done says so. */
    CHECK_EQ(pt_batch("--frob c.grf"), 1);
    CHECK_EQ(pt_batch("c.grf"), 1);
    CHECK_EQ(pt_batch("--list --print c.grf"), 1);
    CHECK_EQ(pt_batch("--export doc c.grf"), 1);
    CHECK_EQ(pt_batch("--import ps c.grf"), 1);
    CHECK_EQ(pt_batch("--list --view circle c.grf"), 1);
    CHECK_EQ(pt_batch("--export"), 1);
    CHECK_EQ(pt_batch("--list missing.grf"), 1);
    CHECK_EQ(pt_batch("--add /today c.grf"), 1);
}

#ifdef GUS_FULL
/* The pages of a line printer, line by line. */
static void test_pages(void)
{
    static const char *const views[] = { "list", "outline", "board",
                                         "chart" };
    static const char *const forms[] = { "ps", "pdf", "pcl" };
    char line[80];
    u16 i, k;

    pt_file("q.grf", pt_house);
    pr_compress = 0;            /* the files are read as strings here */
    for (i = 0; i < GUS_COUNT(views); i++)
        for (k = 0; k < GUS_COUNT(forms); k++) {
            gus_fmt(line, sizeof line,
                    "--export %s --view %s -o q.%s --all q.grf", forms[k],
                    views[i], forms[k]);
            CHECK_EQ(pt_batch(line), 0);
            gus_fmt(line, sizeof line, "q.%s", forms[k]);
            CHECK(strlen(pt_read(line)) > 500);
        }
    CHECK_EQ(pt_batch("--export prn --view chart -o q.prn --all q.grf"), 0);
    CHECK(pt_has("q.prn", "  [ ] Apply two coats"));
    CHECK(pt_has("q.prn", "12-21  12-28  01-04"));
    CHECK(pt_has("q.prn", " | +>####"));
    CHECK_EQ(pt_batch("--export prn --view board -o q.prn --all q.grf"), 0);
    CHECK(pt_has("q.prn", "Waiting"));
    CHECK(pt_has("q.prn", "|Call Ada, 12-29 (!)"));
    CHECK_EQ(pt_batch("--export prn --view outline -o q.prn q.grf"), 0);
    CHECK(pt_has("q.prn", "  [ ] Sand the boards"));
    CHECK(pt_has("q.prn", "2026-12-31"));
}
#endif

/* Esc in the box of an export stops it (UX-029). */
static void test_export_stopped(void)
{
    PlShow show;
    OsFile f;
    int esc;

    CHECK(tk_open_mem(80, 25));
    pt_open("p.grf");
    memset(&show, 0, sizeof show);
    show.mode = PL_OUTLINE;
    show.scope = PL_ALL;
    show.today = pl_today();
    for (esc = 1; esc >= 0; esc--) {
        tui_progress_begin("x", "x");
        os_sleep(400);
        CHECK_EQ(tui_progress_update(0), GE_OK);
        if (esc)
            tk_key(SK_ESC);
        f = os_open("stop.csv", OS_WR | OS_CREATE | OS_TRUNC);
        CHECK_EQ(pl_export(pt_doc, &show, f, "csv", 1),
                 esc ? GE_CANCEL : GE_OK);
        os_close(f);
        tui_progress_end();
    }
    pt_close();
    tk_close();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char utc[] = "TZ=UTC";       /* some files have times in UTC */

    putenv(utc);
#endif
    pt_main(argc, argv);
#ifdef GUS_FULL
    GT_RUN(test_ical_read);
#endif
    GT_RUN(test_round_trips);
    GT_RUN(test_export_stopped);
#ifdef GUS_FULL
    GT_RUN(test_rules);
#endif
#ifdef GUS_FULL
    GT_RUN(test_tags);
#endif
    GT_RUN(test_batch);
#ifdef GUS_FULL
    GT_RUN(test_pages);
#endif
    tk_end();
    return GT_END();
}
