/* b_plan.c -- a plan of 2,000 tasks on the CMMC-68 (8 cycles per
 * microsecond), as a user at a VT100 on a 19,200 baud line works with it.
 *
 *     make build/cmmc/bench/b_plan, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 *
 * Each action is timed from the key to the end of the work it causes: "all of
 * it". If that goes on in idle slices, the time to the first answer on the
 * screen and the longest slice, in which a key would wait, are given too. Only
 * the details at the right are not in it: they wait for a pause on purpose. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "tui_int.h"
#include "app_int.h"
#include "pl_int.h"
#include "gusdate.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &plan_module, &last_module };

#define TASKS 2000
#define L1 200
#define L2 2400

static u32 sent;                /* bytes to the terminal */
static const char *keys = "";
static u32 modal_bytes, modal_shown;    /* see dialog() */
static int modal_wait;

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    sent += n;
}

static i16 source(u8 *buf, u16 n, u16 timeout_ms)
{
    u16 k;

    (void)timeout_ms;
    if (modal_wait && sent != modal_bytes) {
        modal_shown = os_ticks();
        modal_wait = 0;
        keys = "\033";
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

/* ---- the plan: 2,000 tasks, a third done, four lists, a subtask in every
 * other, a chain of dependencies in every fifth ---- */

static u16 rnd(u16 n)
{
    static u32 seed = 1;

    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

static void make(const char *path)
{
    static const char *const verb[] = { "Call", "Write to", "Check", "Order",
        "Repair", "Pay", "Read", "Plan", "Send", "Clean" };
    static const char *const thing[] = { "the printer", "Mr Miller",
        "the invoice", "the garden", "the report", "paper", "the meeting",
        "the car", "the minutes", "the fence" };
    static const char *const list[] = { "Home", "Office", "Garden", "Club" };
    static const char *const prio[] = { "normal", "normal", "high", "low" };
    static const char *const state[] = { "todo", "todo", "doing", "waiting",
        "done", "done" };
    static u8 buf[4096];
    char line[240], start[12], due[12], after[8];
    i32 day, today = pl_today();
    u16 i, st;
    OsFile f;
    IoWr w;
    Doc *d;

    must(doc_open(&d, &pl_type, path, DOC_CREATE, NULL), "create");
    must(doc_save(d), "save the empty plan");
    doc_close(d);
    f = os_open(path, OS_WR | OS_CREATE | OS_APPEND);
    must(f < 0 ? (int)f : GE_OK, "append");
    io_wr_file(&w, f, buf, sizeof buf);
    for (i = 1; i <= TASKS; i++) {
        st = rnd(6);
        day = today - 100 + rnd(300);
        gus_date_text(due, day);
        gus_date_text(start, day - rnd(9));
        after[0] = 0;
        if (i % 5 == 0)
            gus_fmt(after, sizeof after, "%u", i - 1);
        gus_fmt(line, sizeof line, "@%u\t%010lu\t%u\t%s %s %u\t%s\t%s\t%s\t%s"
                "\t%s\t%s\t\t\t\t\t%s\t%s\n", i, (unsigned long)i * 65536UL,
                i % 2 ? 0 : 1, verb[rnd(10)], thing[rnd(10)], i, state[st],
                prio[rnd(4)], i % 3 ? start : "", i % 7 ? due : "",
                list[rnd(4)], i % 4 ? "" : "phone,urgent", after,
                st > 3 ? due : "");
        io_puts(&w, line);
    }
    must(io_flush(&w), "write");
    os_close(f);
}

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses. */
volatile int prof_marks;
void sim_on(void);
void sim_off(void);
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

static int answers;             /* "first": profiles end at the first answer */
static int trace;               /* an argument: prints each step of opening */
static u32 match;               /* until a row was painted after a key */
static u32 begun;
static u16 pieces, over;        /* of idle work, and those over 20 ms */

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

/* Something of what the window shows has yet to come. */
static int busy(void)
{
    PlWin *w = pl_wins;
    int i;

    for (i = 0; i < PL_VIEWS(w->show.mode); i++)
        if (rec_view_busy(w->view[i]) || w->list[i].stale ||
            w->list[i].from < w->list[i].to)
            return 1;
    return w->job != NULL;
}

/* Runs a key to the end of the work. *first: when the screen changed. */
static u32 key(const char *k, u32 *first, u32 *slice)
{
    u32 t0, t, now, bytes = sent;
    const RecList *l;

    pieces = over = 0;
    begin();
    t0 = t = begun;
    match = 0;
    keys = k;
    *first = *slice = 0;
    do {
        (void)tui_step(0);
        now = os_ticks();
        l = pl_list(pl_wins);
        *slice = GUS_MAX(*slice, now - t);
        pieces++;
        over = (u16)(over + (now - t > 20));
        t = now;
        if (sent != bytes && *first == 0) {
            *first = now - t0;
            if (answers)
                sim_off();
        }
        if (match == 0 && rec_view_count(l->view) > 0 && !l->stale &&
            (l->from > 0 || l->from >= l->to))
            match = now - t0;
    } while (*keys || busy());
    if (!answers)
        sim_off();
    return t - t0;
}

/* Lets idle work end, the details and what the watcher reads too. Returns the
 * longest piece of it. */
static u32 settle(void)
{
    u32 from = os_ticks(), t = from, now, slice = 0;
    int more;

    if (trace)
        sim_on();                   /* the rests get profiles of their own */
    do {
        more = tui_step(0);
        now = os_ticks();
        slice = GUS_MAX(slice, now - t);
        if (trace && now - t > 20)
            printf("  [%lu after %lu ms]", (unsigned long)(now - t) * 8,
                   (unsigned long)(t - from));
        t = now;
    } while (more || busy() || now - from < 2600);
    if (trace)
        sim_off();
    return slice;
}

static void action(const char *what, const char *k, u32 budget)
{
    u32 first, slice, all = key(k, &first, &slice);

    say(what, first, 1, budget);
    printf("    all of it %lu K in %u steps, the longest %lu K, "
           "%u over 160 K\n", (unsigned long)all * 8, pieces,
           (unsigned long)slice * 8, over);
    settle();
}

/* The mean of `times` strokes of one key. */
static void many(const char *what, const char *k, u16 times, u32 budget)
{
    u32 bytes = sent, first, slice, shown = 0, all = 0, most = 0;
    u16 i;

    for (i = 0; i < times; i++) {
        all += key(k, &first, &slice);
        shown += first;
        most = GUS_MAX(most, first);
    }
    say(what, shown, times, budget);
    printf("    all of it %lu K, the longest answer %lu K, %lu bytes each\n",
           (unsigned long)all * 8 / times, (unsigned long)most * 8,
           (unsigned long)((sent - bytes) / times));
    settle();
}

/* A dialog has a loop of its own: `source` sees when it is there, and presses
 * Esc. */
static void dialog(const char *what, u16 cmd)
{
    modal_bytes = sent;
    modal_shown = 0;
    modal_wait = 1;
    begin();
    (void)tui_cmd(cmd, NULL);
    say(what, modal_shown - begun, 1, L2);
    sim_off();
    settle();
}

static void open_plan(const char *what)
{
    u32 t, now, slice = 0;

    u32 rows = 0, t0;

    begin();
    t0 = begun;
    must(pl_open("bench.grf"), "open");
    tui_update();
    say("    the window", end(), 1, 0);
    begin();
    t = begun;
    do {
        (void)tui_step(0);
        now = os_ticks();
        slice = GUS_MAX(slice, now - t);
        if (trace)
            printf("%lu:%u%s ", (unsigned long)(now - t) * 8,
                   (unsigned)rec_view_count(pl_wins->view[0]),
                   rows != 0 ? "" : "-");
        t = now;
        /* The user sees tasks, not only a frame around nothing. */
        if (rows == 0 && rec_view_count(pl_wins->view[0]) > 0 &&
            !pl_wins->list[0].stale &&
            pl_wins->list[0].from >= pl_wins->list[0].to)
            rows = now - t0;
    } while (busy() || rec_view_busy(pl_wins->tree));
    say(what, rows, 1, 8000);
    say("    work in idle time after that", end(), 1, 0);
    say("    the longest slice", slice, 1, 160);
    printf("    %u of %u tasks shown; heap: %lu bytes, at most %lu\n",
           (unsigned)rec_view_count(pl_wins->view[0]),
           (unsigned)rec_count(pl_wins->book->set),
           (unsigned long)mem_used(), (unsigned long)mem_peak());
    settle();
}

static void close_plan(void)
{
    pl_wins->book->drop = 1;
    pl_wins->book->drop_rev = doc_revision(pl_wins->book->doc);
    tui_win_destroy(pl_wins->win);
}

/* A key that needs all tasks, pressed as soon as the window is there. */
static void early(const char *what, u16 cmd)
{
    u32 bytes, first, slice, t, was;

    must(pl_open("bench.grf"), "open");
    tui_update();
    /* a change needs a task to be seen first */
    while (cmd == CMD_PLAN_DONE && (rec_view_count(pl_wins->view[0]) < 20 ||
                                    pl_wins->list[0].cur_id == 0))
        (void)tui_step(0);
    was = doc_revision(pl_wins->book->doc);
    bytes = sent;
    begin();
    (void)tui_cmd(cmd, NULL);
    t = os_ticks() - begun;
    (void)key("", &first, &slice);
    must(cmd != CMD_PLAN_DONE || doc_revision(pl_wins->book->doc) != was
         ? GE_OK : GE_RANGE, what);
    say(what, t, 1, L2);
    printf("    %lu bytes sent meanwhile\n", (unsigned long)(sent - bytes));
    settle();
    close_plan();
}

static void views(void)
{
    u32 id;

    many("list: highlight one row down (10)", "\033[B", 10, L1);
    many("list: one row down, scrolling (30)", "\033[B", 30, L1);
    many("list: a page down (10)", "\033[6~", 10, L2);
    action("to the outline", "2", L2);
    many("outline: one row down (10)", "\033[B", 10, L1);
    many("outline: a page down (5)", "\033[6~", 5, L2);
    action("to the board", "3", L2);
    many("board: one card down (10)", "\033[B", 10, L1);
    many("board: a page down (5)", "\033[6~", 5, L2);
    pl_seek(pl_wins, rec_id(pl_wins->book->set,
                            rec_view_at(pl_wins->view[PL_TODO], 3)));
    settle();
    action("board: the next column", "\033[C", L1);
    must(pl_wins->col == PL_DOING ? GE_OK : GE_RANGE, "the next column");
    id = rec_id(pl_wins->book->set, rec_list_at(pl_list(pl_wins)));
    action("board: the card to the next column", "\033'", L2);
    must(pl_status(pl_wins->book->set, &pl_wins->map,
                   pl_find(pl_wins->book->set, id)) == PL_WAITING ? GE_OK
         : GE_RANGE, "the card has moved");
    action("to the chart", "4", L2);
    many("chart: one row down (10)", "\033[B", 10, L1);
    many("chart: a page down (5)", "\033[6~", 5, L2);
    many("chart: later dates (4)", "\033[C", 4, L2);
    action("chart: smaller scale", "-", L2);
    action("to the list", "1", L2);
}

static void choosing(void)
{
    static const char *const text[] = { "p", "r", "i", "n" };
    char what[40];
    u16 i;

    (void)tui_cmd(CMD_PLAN_FIND, NULL);
    settle();
    for (i = 0; i < 4; i++) {
        gus_fmt(what, sizeof what, "find: letter %u", i + 1);
        action(what, text[i], L1);
        printf("    the first match on the screen after %lu K\n",
               (unsigned long)match * 8);
    }
    action("find: Backspace", "\177", L1);
    (void)tui_cmd(CMD_PLAN_ALL, NULL);
    settle();
    dialog("the names of the lists, to choose", CMD_PLAN_LISTS);
    dialog("the names of the tags", CMD_PLAN_TAGS);
    dialog("tasks this one depends on", CMD_PLAN_AFTER);
    dialog("the form of a task", CMD_PLAN_EDIT);
}

/* A command that changes something, to the end of the work. */
static void change(const char *what, u16 cmd, const char *text)
{
    TuiArg a;
    u32 first, slice, t, was;

    memset(&a, 0, sizeof a);
    a.str = text;
    was = doc_revision(pl_wins->book->doc);
    begin();
    (void)tui_cmd(cmd, text != NULL ? &a : NULL);
    tui_update();
    t = end();
    must(doc_revision(pl_wins->book->doc) != was ? GE_OK : GE_RANGE, what);
    say(what, t, 1, L2);
    (void)key("", &first, &slice);
    t = settle();
    say("    the longest slice after it", GUS_MAX(slice, t), 1, 160);
}

static void changes(void)
{
    change("done", CMD_PLAN_DONE, NULL);
    change("undo", CMD_EDIT_UNDO, NULL);
    change("a new task, in the list", CMD_PLAN_NEW, "Buy stamps /+3 @Home");
    (void)tui_cmd(CMD_PLAN_OUTLINE, NULL);
    settle();
    pl_seek(pl_wins, 1001);
    settle();
    change("outline: move a branch up", CMD_PLAN_UP, NULL);
    change("outline: move it down", CMD_PLAN_DOWN, NULL);
    change("outline: a level in", CMD_PLAN_RIGHT, NULL);
    change("outline: a new task in the middle", CMD_PLAN_NEW, "In between");
    change("outline: delete it", CMD_PLAN_DELETE, NULL);
}

static void schedule(void)
{
    u32 t, now, slice = 0;
    u16 n = 0;

    begin();
    (void)tui_cmd(CMD_PLAN_SCHEDULE, NULL);
    t = os_ticks();
    say("schedule: begun after", t - begun, 1, L2);
    while (pl_wins->job != NULL) {
        (void)pl_sched_idle(pl_wins);
        now = os_ticks();
        slice = GUS_MAX(slice, now - t);
        t = now;
        n++;
    }
    say("    all of it", end(), 1, 0);
    say("    the longest slice", slice, 1, 160);
    printf("    %u slices\n", n);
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

static void files(void)
{
    u32 id;
    PlanTask t;
    OsFile f;
    Doc *d;
    u16 n, unknown;

    save_it(pl_wins->book, "save");
    settle();
    f = os_open("bench.ics", OS_WR | OS_CREATE | OS_TRUNC);
    begin();
    must(pl_export(pl_wins->book->doc, &pl_wins->show, f, "ics", 0),
         "export");
    say("export to iCalendar, what is shown", end(), 1, 0);
    os_close(f);
    settle();
    close_plan();
    must(doc_open(&d, &pl_type, "import.grf", DOC_CREATE, NULL), "create");
    must(doc_save(d), "save the empty plan");
    f = os_open("bench.ics", OS_RD);
    begin();
    must(pl_import(d, f, PL_F_ICS, 0, &n, &unknown), "import");
    say("import of that", end(), 1, 80000UL);
    os_close(f);
    printf("    %u tasks\n", n);
    doc_discard(d);
    memset(&t, 0, sizeof t);
    t.title = "From elsewhere";
    t.due = PLAN_NO_DATE;
    begin();
    must(plan_add(&t, &id), "add");
    say("plan_add to an empty plan, no window", end(), 1, 0);
}

int main(int argc, char **argv)
{
    ScrCaps caps;

    answers = argc > 1 && strcmp(argv[1], "first") == 0;
    trace = argc > 1 && !answers;
    must(os_init(argc, argv), "os_init");
    must(mem_init(os_mem_budget(), 100000UL, 0), "mem_init");
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, source, &caps);
    must(tui_init(&scr_drv_tty), "tui_init");
    app_apply_look();
    must(app_module_use(&plan_module), "module");
    make("bench.grf");
    printf("%u tasks\n", (unsigned)TASKS);
    open_plan("open, until tasks are shown");
    close_plan();
    early("End, at once after opening", CMD_EDIT_BOTTOM);
    early("to the chart, at once after opening", CMD_PLAN_CHART);
    early("done, as soon as tasks are shown", CMD_PLAN_DONE);
    open_plan("open again (file in the system's cache)");
    views();
    choosing();
    changes();
    schedule();
    files();
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
