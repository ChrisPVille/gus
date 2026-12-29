/* t_plan.h -- for the tests of Plan: a plan on a test screen, at 10:00 on
 * Tuesday, 2026-12-29. Include after gtest.h. */
#ifndef T_PLAN_H
#define T_PLAN_H

#include "tui_dt.h"
#include "pl_int.h"
#include "gusdate.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &plan_module, &last_module
};

static u32 pt_minutes;          /* since 10:00 */
static u32 pt_clock(void)
{
    u32 t = (u32)gus_days_from_civil(2026, 12, 29) * 86400UL + 36000UL +
        pt_minutes * 60;

    return t - (u32)os_tz_offset(t);
}

static i32 pt_day(int y, int m, int d)
{
    return gus_days_from_civil(y, m, d);
}

/* A house: what is late, done, repeats, depends on something. */
static const char *const pt_house[] = {
    "%gus rec 1\n",
    "%schema plan\n",
    "%sort pos\n",
    "%field pos text:10 Position\n",
    "%field level int:3 Level\n",
    "%field title text:30 Title\n",
    "%field status choice(todo|doing|waiting|done):8 Status\n",
    "%field prio choice(high|normal|low):8 Priority\n",
    "%field start date:10 Start\n",
    "%field due date:10 Due\n",
    "%field list text:12 List\n",
    "%field tags tags:14 Tags\n",
    "%field repeat choice(daily|weekdays|weekly|monthly|yearly):8 Repeats\n",
    "%field every int:3 Every\n",
    "%field until date:10 Until\n",
    "%field remind stamp:16 Remind at\n",
    "%field after tags Depends on\n",
    "%field done date:10 Done on\n",
    "%field anchor date Series from\n",
    "%field since stamp Clock since\n",
    "%field log memo Time spent\n",
    "%field source text Source\n",
    "%field note memo Notes\n",
    "%next 10\n",
    "@1\t0000065536\t\tPaint the fence\tdoing\thigh\t2026-12-28\t2027-01-08"
    "\tHome\tgarden\n",
    "@2\t0000131072\t1\tBuy paint\tdone\tnormal\t2026-12-28\t2026-12-28"
    "\tHome\tgarden,errands\t\t\t\t\t\t2026-12-28\n",
    "@3\t0000196608\t1\tSand the boards\ttodo\tnormal\t2026-12-29"
    "\t2026-12-31\tHome\t\t\t\t\t\t2\t\t\t\t2026-12-28 30 First board\\n"
    "2026-12-29 45\t\tCoarse paper first,\\nthen fine.\n",
    "@4\t0000262144\t1\tApply two coats\ttodo\tnormal\t2027-01-02"
    "\t2027-01-05\tHome\t\t\t\t\t\t3\n",
    "@5\t0000327680\t\tSend the report\twaiting\tnormal\t\t2026-12-22"
    "\tOffice\turgent\n",
    "@6\t0000393216\t\tWeekly meeting\ttodo\tnormal\t\t2026-12-30\tOffice"
    "\t\tweekly\n",
    "@7\t0000458752\t\tRead a book\ttodo\tlow\t\t\tHome\n",
    "@8\t0000524288\t\tPay the rent\t\tnormal\t\t2026-12-31\tHome\terrands"
    "\tmonthly\n",
    "@9\t0000589824\t\tCall Ada\ttodo\thigh\t\t2026-12-29\tOffice\n",
    NULL
};

/* Creates a file of these lines. */
static void pt_file(const char *path, const char *const *lines)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    for (; *lines != NULL; lines++)
        CHECK_EQ(os_write(f, *lines, (u16)strlen(*lines)), strlen(*lines));
    os_close(f);
}

/* The start of a file, up to 6000 bytes. */
static const char *pt_read(const char *path)
{
    static char buf[6001];
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, buf, 6000);

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

/* A plan of PT_MANY tasks, 1 .2 3 .4 ..., each even one after the odd one
 * before it. The file is so large that its records are found in idle time. */
#define PT_MANY 700
#define PT_FIRST 650            /* due before the others */
static char pt_head[3000];
static void pt_many(const char *path)
{
    OsFile f;
    char line[80];
    u16 i, n;

    pt_file(path, pt_house);            /* for the header */
    n = (u16)(strstr(pt_read(path), "@1\t") - pt_read(path));
    f = os_open(path, OS_RD);
    CHECK(f >= 0 && n > 100 && n < 3000);
    CHECK_EQ(os_read(f, pt_head, n), n);
    os_close(f);
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(os_write(f, pt_head, n), n);
    for (i = 1; i <= PT_MANY; i++) {
        n = gus_fmt(line, sizeof line, "@%u\t%010lu\t%s\tTask number %u\ttodo"
                    "\tnormal\t\t%s\tHome\n", i, (unsigned long)i * 65536UL,
                    i & 1 ? "" : "1", i, i == PT_FIRST ? "2026-12-30"
                    : "2027-02-01");
        CHECK_EQ(os_write(f, line, n), n);
    }
    os_close(f);
}

static int pt_has(const char *path, const char *text)
{
    return gus_strstr(pt_read(path), text, 0) != NULL;
}

/* ---- without a window ---- */

static Doc *pt_doc;
static RecView *pt_tree;
static PlMap pt_map;

static void pt_open(const char *path)
{
    pt_file(path, pt_house);
    CHECK_EQ(doc_open(&pt_doc, &pl_type, path, 0, NULL), GE_OK);
    pl_map(&pt_map, rec_of(pt_doc));
    CHECK_EQ(rec_view_new(&pt_tree, rec_of(pt_doc), NULL), GE_OK);
    rec_view_finish(pt_tree);
}

static void pt_close(void)
{
    rec_view_free(pt_tree);
    doc_discard(pt_doc);
}

/* Field f of a task. */
static const char *pt_get(const RecSet *s, u32 id, int f)
{
    static char buf[300];

    rec_get(s, rec_find(s, id), pt_map.f[f], buf, sizeof buf);
    return buf;
}

/* The outline as "1 .2 .3 5": ids, a dot for each level. */
static const char *pt_shape(RecView *tree)
{
    static char buf[200];
    const RecSet *s = rec_view_set(tree);
    u16 i, n = 0;
    int k;

    rec_view_finish(tree);
    buf[0] = 0;
    for (i = 0; i < rec_view_count(tree); i++) {
        if (i > 0)
            buf[n++] = ' ';
        for (k = pl_level(s, &pt_map, rec_view_at(tree, i)); k > 0; k--)
            buf[n++] = '.';
        n = (u16)(n + gus_utoa(rec_id(s, rec_view_at(tree, i)), buf + n));
    }
    return buf;
}

/* ---- the session ---- */

/* Handles all input and does all idle work that is due now. */
static void pt_drain(void)
{
    TuiWin *w;
    u32 from = os_ticks();
    int busy;

    tk_drain();
    do {
        busy = 0;
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    } while (busy && os_ticks() - from < 20000UL);
    tui_update();
}

static void pt_begin(const char *path)
{
    app_apply_look();
    CHECK_EQ(app_module_use(&plan_module), GE_OK);
    CHECK_EQ(pl_open(path), GE_OK);
    pt_drain();
    pt_map = pl_wins->map;
}

static void pt_mem(const char *path)
{
    CHECK(tk_open_mem(80, 25));
    pt_begin(path);
}

static void pt_tty(const char *path)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    pt_begin(path);
}

/* Ends the session; changes are dropped as if the user had said so. */
static void pt_end(void)
{
    while (pl_wins != NULL) {
        pl_wins->book->drop = 1;
        pl_wins->book->drop_rev = doc_revision(pl_wins->book->doc);
        tui_win_destroy(pl_wins->win);
    }
    tk_close();
    pl_watch_end();
    app_reset();
}

static int pt_cmd(u16 cmd)
{
    int r = tui_cmd(cmd, NULL);

    pt_drain();
    return r;
}

/* A command with a text, as from the palette. */
static void pt_with(u16 cmd, const char *text)
{
    TuiArg a;

    memset(&a, 0, sizeof a);
    a.str = text;
    CHECK_EQ(tui_cmd(cmd, &a), GE_OK);
    pt_drain();
}

static void pt_type(const char *s)
{
    for (; *s; s++)
        tk_key((u8)*s);
    pt_drain();
}

static void pt_key(u16 key)
{
    tk_key(key);
    pt_drain();
}

/* The highlighted task. */
static u32 pt_cur(void)
{
    return rec_id(pl_wins->book->set, rec_list_at(pl_list(pl_wins)));
}

static void pt_go(u32 id)
{
    pl_seek(pl_wins, id);
    pt_drain();
    CHECK_EQ(pt_cur(), id);
}

/* A command that shows a dialog answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); pt_drain(); } while (0)

/* Runs a command line; words are separated by one blank, '_' is a blank in
 * a word. */
static int pt_batch(const char *line)
{
    static char buf[200], name[] = "plan";
    char *argv[16], *p = buf;
    int argc = 1;

    argv[0] = name;
    gus_strlcpy(buf, line, sizeof buf);
    while (*p) {
        argv[argc++] = p;
        for (; *p && *p != ' '; p++)
            if (*p == '_')
                *p = ' ';
        if (*p)
            *p++ = 0;
    }
    argv[argc] = NULL;
    return plan_module.batch(argc, argv);
}

static void pt_main(int argc, char **argv)
{
    dt_main(argc, argv);
    pl_clock = pt_clock;
    (void)pt_day;
    (void)pt_has;
    (void)pt_open;
    (void)pt_close;
    (void)pt_get;
    (void)pt_shape;
    (void)pt_mem;
    (void)pt_tty;
    (void)pt_end;
    (void)pt_cmd;
    (void)pt_with;
    (void)pt_type;
    (void)pt_key;
    (void)pt_go;
    (void)pt_batch;
    (void)pt_many;
}

#endif
