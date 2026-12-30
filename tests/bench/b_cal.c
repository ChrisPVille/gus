
/* b_cal.c -- a calendar of 2,000 events in Cal on the CMMC-68 (8 cycles per
 * microsecond), as a user at a VT100 on a 19,200 baud line works with it.
 *
 *     make build/cmmc/bench/b_cal, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 *
 * The events lie in six years around today, one in twenty repeats (half of
 * them since 2015): 40 every year, 20 each every week, every month and on a day
 * of the month. With the argument "dense" one in ten repeats, 80 of them every
 * week or twice in two: a month then has 437 events and not 150.
 *
 * An action is timed from the key to the end of the work it causes; if that
 * goes on in idle slices the time to the first answer on the screen and the
 * longest slice, in which a key would wait, are given too. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "tui_int.h"
#include "app_int.h"
#include "cal_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &cal_module, &last_module };

#define EVENTS 2000
#define TODAY 20816L            /* 2026-12-29 */

static u32 sent;                /* bytes to the terminal */
static const char *keys = "";

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    sent += n;
}

/* A dialog has a loop of its own: when it has shown something and asks for
 * the next key, `modal` (if set) is typed to leave it. */
static const char *modal;
static u32 modal_bytes, modal_shown;

static i16 source(u8 *buf, u16 n, u16 timeout_ms)
{
    u16 k;

    (void)timeout_ms;
    if (modal != NULL && *keys == 0 && sent != modal_bytes) {
        modal_shown = os_ticks();
        modal_bytes = sent;
        keys = modal;
        modal = NULL;
    }
    k = (u16)GUS_MIN(strlen(keys), n);
    memcpy(buf, keys, k);
    keys += k;
    return (i16)k;
}

static void must(int rc, const char *what)
{
    if (rc == GE_OK)
        return;
    printf("FAILED: %s: %d\n", what, rc);
    os_exit(1);
}

static void say(const char *what, u32 ms, u16 times, u32 budget)
{
    u32 k = ms * 8 / times;

    printf("  %-46s %6lu K cycles", what, (unsigned long)k);
    if (budget)
        printf("  budget %5lu K%s", (unsigned long)budget,
               k > budget ? "  OVER" : "");
    printf("\n");
    fflush(stdout);
}

/* ---- the calendar ---- */

static u16 rnd(u16 n)
{
    static u32 seed = 1;

    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

static int dense;               /* the argument "dense" */

static void make(const char *path)
{
    static u8 buf[4096];
    static const char *const what[] = {
        "Meeting", "Call", "Lunch", "Dentist", "Review", "Training",
        "Visit", "Deadline", "Interview", "Concert"
    };
    static const char *const who[] = {
        "Ada", "Grace", "Alan", "Charles", "the board", "sales", "Smith Ltd",
        "the bank", "the team", "Mary"
    };
    static const char *const rules[] = {
        "FREQ=WEEKLY", "FREQ=YEARLY", "FREQ=MONTHLY;BYDAY=1MO",
        "FREQ=YEARLY", "FREQ=MONTHLY"
    };
    static const char *const dense_rules[] = {
        "FREQ=WEEKLY", "FREQ=YEARLY", "FREQ=MONTHLY;BYDAY=1MO",
        "FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,TH;UNTIL=20271231", "FREQ=MONTHLY"
    };
    const u16 each = dense ? 10 : 20;
    char a[12], line[200], end[24];
    RecDraft *r;
    ClMap m;
    Doc *d;
    u16 i;
    IoWr w;
    OsFile f;

    must(doc_open(&d, &cl_type, path, DOC_CREATE, NULL), "create");
    must(doc_save(d), "save the empty calendar");
    doc_close(d);
    f = os_open(path, OS_WR | OS_CREATE | OS_APPEND);
    must(f < 0 ? (int)f : GE_OK, "append");
    io_wr_file(&w, f, buf, sizeof buf);
    for (i = 1; i <= EVENTS; i++) {
        int rep = i % each == 0, whole = i % 7 == 0, h = 8 + rnd(9);
        i32 day = TODAY - 1500 + (i32)rnd(2200);

        if (rep && i % (2 * each) == 0)
            day = 16436 + rnd(3000);
        gus_date_text(a, day);
        end[0] = 0;
        if (!whole)
            gus_fmt(end, sizeof end, "%s %02d:30", a, h + 1);
        gus_fmt(line, sizeof line,
                "@%u\t%s%s\t%s\t%s\t\t%s\t\t\t\t%s with %s\tRoom %u\t"
                "%u-1a2b3c@bench\t%s\n", i, a,
                whole ? "" : h < 10 ? " 09:00" : " 10:00", end,
                !rep ? "" : dense ? dense_rules[i / each % 5]
                    : rules[i / each % 5], i % 3 ? "" : "15",
                what[rnd(10)], who[rnd(10)], rnd(40) + 1, i,
                i % 4 ? "" : "Bring the papers of last time.");
        io_puts(&w, line);
    }
    must(io_flush(&w), "write");
    os_close(f);
    /* Saved once by Cal, it is in order. */
    must(doc_open(&d, &cl_type, path, 0, NULL), "open");
    cl_map(&m, rec_of(d));
    must(rec_draft_new(&r, rec_of(d), rec_find(rec_of(d), 1)), "draft");
    must(rec_draft_set(r, m.f[CF_PLACE], "Here"), "set");
    must(rec_draft_commit(d, r, 0, NULL), "commit");
    rec_draft_free(r);
    must(doc_save(d), "save");
    doc_close(d);
}

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses. */
volatile int prof_marks;
#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_on(void)
{
    prof_marks++;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_off(void)
{
    prof_marks += 2;
}

static int to_first;            /* the argument "first": the profile of a key
                                 * ends with its first answer */
static int trace;               /* the argument "trace": prints each slice */
static u32 begun;
static u16 pieces, over;        /* of idle work; those longer than 20 ms */
static u32 longest;

static void begin(void)
{
    begun = os_ticks();
    sim_on();
}

static u32 end(void)
{
    sim_off();
    return os_ticks() - begun;
}

static void slices_begin(void)
{
    pieces = over = 0;
    longest = 0;
}

static void say_slices(void)
{
    say("    longest slice", longest, 1, 160);
    printf("    %u slices, %u over 160 K\n", pieces, over);
}

/* Something of the window still has to be read or painted. The details beside
 * the day follow after a pause of the user: they are not counted. */
static int busy(void)
{
    const ClWin *w = cl_wins;

    return w->stale || w->g.busy || w->fill != 255 || w->wipe != 255 ||
        !w->cal[0]->ready;
}

/* Runs a key to the end of the work. *first: when the screen changed. */
static u32 key(const char *k, u32 *first)
{
    u32 t, now, bytes = sent;
    int was = 0;

    begin();
    t = begun;
    keys = k;
    *first = 0;
    do {
        (void)tui_step(0);
        now = os_ticks();
        if (pieces > 0 || *first != 0) {        /* the first is the key's */
            if (trace)
                printf("%lu:%d,%d,%d ", (unsigned long)(now - t) * 8, was,
                       cl_wins->fill, cl_wins->g.busy);
            was = cl_wins->wipe;
            now = trace ? os_ticks() : now;
            longest = GUS_MAX(longest, now - t);
            over = (u16)(over + (now - t > 20));
        }
        pieces++;
        t = now;
        if (sent != bytes && *first == 0) {
            *first = now - begun;
            if (to_first)
                sim_off();
        }
    } while (*keys || busy());
    if (!to_first || *first == 0)
        (void)end();
    return t - begun;
}

/* Lets idle work end, that for reminders too. */
static void settle(void)
{
    u32 from = os_ticks(), t = from, now;
    int more;

    do {
        more = tui_step(0);
        now = os_ticks();
        longest = GUS_MAX(longest, now - t);
        over = (u16)(over + (now - t > 20));
        pieces++;
        t = now;
    } while (more || now - from < 700);
}

/* The mean of `times` strokes of one key. */
static void many(const char *what, const char *k, u16 times, u32 budget)
{
    u32 bytes = sent, first, shown = 0, all = 0, most = 0;
    u16 i;

    slices_begin();
    for (i = 0; i < times; i++) {
        pieces = 0;
        all += key(k, &first);
        shown += first;
        most = GUS_MAX(most, first);
    }
    say(what, shown, times, budget);
    say("    the longest of them", most, 1, 0);
    if (all / times > shown / times + 4) {
        say("    to the last event on the screen", all, times, 0);
        say("    longest slice", longest, 1, 160);
    }
    printf("    %lu bytes each\n", (unsigned long)((sent - bytes) / times));
    settle();
}

static void view(const char *what, const char *k)
{
    many(what, k, 1, 2400);
}

/* Opening: the first stopwatch stops when the window is on the screen. The
 * month is there, but not its events: repeating ones may be anywhere in the
 * file, so all of it has to be read first. The second, from the same start,
 * stops when all events of the view are on the screen. What is not done then
 * are the reminders and the list for Desk: they follow in idle slices. */
static void open_cal(const char *what)
{
    u32 t, from;

    begin();
    from = begun;
    must(cl_open("bench.grf"), "open");
    tui_update();
    (void)end();
    say(what, os_ticks() - from, 1, 0);
    printf("    (the window and an empty month: %u events in it)\n",
           (unsigned)cl_wins->g.n);
    slices_begin();
    begin();
    while (busy()) {
        t = os_ticks();
        (void)tui_step(0);
        t = os_ticks() - t;
        if (trace)
            printf("%lu:%d,%d,%d ", (unsigned long)t * 8, cl_wins->wipe,
                   cl_wins->fill, cl_wins->cal[0]->ready);
        longest = GUS_MAX(longest, t);
        over = (u16)(over + (t > 20));
        pieces++;
    }
    tui_update();
    (void)end();
    say("    the month with all its events, from the key", os_ticks() - from,
        1, 8000);
    say_slices();
    printf("    %u events in it, %u today; heap: %lu bytes\n",
           (unsigned)cl_wins->g.n,
           (unsigned)cl_day_count(&cl_wins->g,
                                  (int)(TODAY - cl_wins->g.first)),
           (unsigned long)mem_used());
    settle();
}

/* A key that comes before all is read has to wait for it. */
static void open_impatient(void)
{
    u32 first;

    must(cl_open("bench.grf"), "open");
    tui_update();
    slices_begin();
    say("Enter right after opening, to the day's events",
        key("\r", &first), 1, 0);
    say("    its first answer on the screen", first, 1, 2400);
    printf("    %u events in it\n", (unsigned)cl_wins->g.n);
    (void)tui_cmd(CMD_CAL_MONTH, NULL);
    settle();
}

static void close_cal(void)
{
    ClCal *c = cl_wins->cal[0];

    c->book->drop = 1;
    c->book->drop_rev = doc_revision(c->doc);
    tui_win_destroy(cl_wins->win);
}

/* A command that shows a dialog: to the dialog, and out of it with `out`. */
static void dialog(const char *what, u16 cmd, const char *out)
{
    modal_bytes = sent;
    modal = out;
    begin();
    (void)tui_cmd(cmd, NULL);
    (void)end();
    say(what, modal_shown - begun, 1, 2400);
    settle();
}

/* A save: the time until the document is safe on the disk, which the user
 * waits for, and until its file and the index are written, in idle slices. */
static void save_it(RecBook *b, const char *name)
{
    char line[60];
    u32 t, most = 0, all = 0;
    u16 n = 0, many = 0;
    int more;

    begin();
    must(rec_book_save(b), "save");
    tui_update();
    say(name, end(), 1, 2400);
    while (doc_saving(b->doc)) {
        begin();
        more = doc_idle(b->doc);
        t = end();
        if (!more)
            doc_tick(b->doc, os_ticks());   /* it waits for a pause */
        all += t;
        most = GUS_MAX(most, t);
        many = (u16)(many + (t > 160));
        n++;
    }
    gus_fmt(line, sizeof line, "    its file written, in %u slices", n);
    say(line, all, 1, 0);
    say("    longest slice", most, 1, 160);
    printf("    %u over 160 K\n", many);
}

static void changes(void)
{
    ClCal *c = cl_wins->cal[0];
    u32 id, first;
    ClEvent e;
    RecDraft *r;

    memset(&e, 0, sizeof e);
    e.day = e.last = TODAY;
    e.from = 600;
    e.to = 660;
    must(rec_draft_new(&r, c->set, REC_NONE), "draft");
    must(cl_put_times(r, &c->map, &e), "times");
    must(rec_draft_set(r, c->map.f[CF_TITLE], "Tea"), "title");
    begin();
    must(rec_draft_commit(c->doc, r, 0, &id), "commit");
    cl_goto_event(cl_wins, 0, id, TODAY);
    cl_finish(cl_wins);
    tui_update();
    say("add an event, to its place on the screen", end(), 1, 2400);
    rec_draft_free(r);
    settle();
    begin();
    must(cl_delete_all(c, id), "delete");
    cl_sync(cl_wins);
    cl_finish(cl_wins);
    tui_update();
    say("delete it", end(), 1, 2400);
    settle();
    slices_begin();
    first = key("\032", &first);
    say("undo that", first, 1, 2400);
    settle();
    save_it(c->book, "save");
    settle();
}

static void files(void)
{
    ClCal *c = cl_wins->cal[0], *to;
    ClImport res;
    ClPrint p;
    static u8 buf[4096];
    OsFile f = os_open("out.ics", OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;
    u16 pages;

    begin();
    must(cl_export_file(c, f, CL_F_ICS), "export");
    say("export 2,001 events (iCalendar)", end(), 1, 0);
    os_close(f);
    must(cl_cal_open(&to, "in.grf", 0, 1), "open");
    f = os_open("out.ics", OS_RD);
    begin();
    must(cl_import_file(to, f, CL_F_ICS, 0, &res), "import");
    say("import them (a bar shows progress)", end(), 1, 0);
    os_close(f);
    printf("    %u added\n", (unsigned)res.added);
    to->drop = 1;
    cl_cal_release(to);
    f = os_open("out.ps", OS_WR | OS_CREATE | OS_TRUNC);
    io_wr_file(&w, f, buf, sizeof buf);
    memset(&p, 0, sizeof p);
    p.cal = cl_wins->cal;
    p.ncal = 1;
    p.view = CL_MONTH;
    p.day = TODAY;
    p.count = 1;
    begin();
    must(cl_print_run(&p, &pr_drv_ps, &w, 0, &pages), "print");
    say("print a month (PostScript)", end(), 1, 0);
    os_close(f);
}

int main(int argc, char **argv)
{
    ScrCaps caps;

    must(os_init(argc, argv), "os_init");
    must(mem_init(os_mem_budget(), 100000UL, 0), "mem_init");
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, source, &caps);
    must(tui_init(&scr_drv_tty), "tui_init");
    app_apply_look();
    tui_day_fixed = TODAY;
    must(app_module_use(&cal_module), "module");
    dense = argc > 1 && strcmp(argv[1], "dense") == 0;
    to_first = argc > 2 && strcmp(argv[2], "first") == 0;
    trace = argc > 2 && strcmp(argv[2], "trace") == 0;
    make("bench.grf");
    printf("%u events\n", (unsigned)EVENTS);
    open_cal("open, to the first screen");
    close_cal();
    open_impatient();
    close_cal();
    open_cal("open again (file in the system's cache)");
    many("month: a day to the left (mean of 10)", "\033[D", 10, 200);
    many("month: the next month (mean of 6)", "\033[6~", 6, 2400);
    (void)tui_cmd(CMD_CAL_TODAY, NULL);
    settle();
    view("the week", "w");
    many("week: an event down (mean of 5)", "\033[B", 5, 200);
    many("week: the next week (mean of 6)", "\033[6~", 6, 2400);
    (void)tui_cmd(CMD_CAL_TODAY, NULL);
    settle();
    view("the day", "d");
    many("day: a row down (mean of 8)", "\033[B", 8, 200);
    many("day: the next day (mean of 6)", "\033[6~", 6, 2400);
    (void)tui_cmd(CMD_CAL_TODAY, NULL);
    settle();
    view("the agenda", "a");
    many("agenda: a row down (mean of 10)", "\033[B", 10, 200);
    many("agenda: scrolling a row (mean of 20)", "\033[B", 20, 0);
    (void)tui_cmd(CMD_CAL_TODAY, NULL);
    view("the month", "m");
    dialog("the dialog of a new event", CMD_CAL_NEW, "\033");
    dialog("the dialog again", CMD_CAL_NEW, "\033");
    dialog("the dialog for finding", CMD_CAL_FIND, "\033");
    changes();
    slices_begin();
    begin();
    cl_watch_again();
    cl_watch_finish(cl_wins);
    say("reminders of 31 days (in idle slices)", end(), 1, 0);
    files();
    close_cal();
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
