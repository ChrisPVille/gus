/* plwatch.c -- what Plan prepares for when its window is not looked at: the
 * reminders (PL-4), which the session gives (app_remind_set) also when Plan is
 * not used in it, and the tasks that are due in Desk's home window.
 *
 * It follows the user's own plan while that is open. Some time after a change,
 * and once a day, it reads all tasks, a few in each idle slice, and keeps what
 * comes next. */
#include "pl_int.h"
#include "gusdate.h"
#include "gusdesk.h"
#include "gusres.h"
#include <string.h>

#define KEEP 8                  /* tasks due that are shown */
#define REMINDERS 24            /* given to the session at once */
#define AT_ONCE 10              /* tasks read in a slice */
#define QUIET_MS 2000           /* after the last change */
#define LOOK_MS 1000            /* between looks at the clock */
#define TITLE 48
#define LINE 120                /* of a reminder */

typedef struct Note {
    u32 id;
    i32 at;                     /* the day it is due; the minute to remind */
    i32 due;
    char title[TITLE];
} Note;

typedef struct Watch {
    RecBook *book;              /* the user's own plan while it is open */
    PlMap map;
    u16 ndue, ndue2, nremind;   /* the first ones, by `at` */
    Note due[KEEP];             /* as they are known */
    Note due2[KEEP];            /* as they are found */
    Note remind[REMINDERS];
    RecNo no;
    i32 today;                  /* of the lists */
    i32 now;                    /* the minute reading began */
    u8 stale;                   /* 1 changed, 2 being read */
    u8 changed;                 /* since it was read */
    u32 changed_at, looked_at;
} Watch;

static Watch *watch;

/* ================= the lists ================= */

/* Puts a note into a list of the first `most`. */
static void keep(Note *l, u16 *n, u16 most, u32 id, i32 at, i32 due,
                 const char *title)
{
    u16 i;

    if (*n == most && at >= l[most - 1].at)
        return;
    if (*n < most)
        (*n)++;
    for (i = (u16)(*n - 1); i > 0 && l[i - 1].at > at; i--)
        l[i] = l[i - 1];
    l[i].id = id;
    l[i].at = at;
    l[i].due = due;
    gus_strlcpy(l[i].title, title, TITLE);
}

static void look_at(Watch *w, RecNo no)
{
    const RecSet *s = w->book->set;
    char title[TITLE];
    i32 due, at;

    if (pl_status(s, &w->map, no) == PL_DONE)
        return;
    due = pl_date(s, &w->map, no, PF_DUE);
    at = pl_date(s, &w->map, no, PF_REMIND);
    title[0] = 0;
    if ((due != PLAN_NO_DATE && due <= w->today) || at > w->now)
        rec_get(s, no, w->map.f[PF_TITLE], title, sizeof title);
    if (due != PLAN_NO_DATE && due <= w->today)
        keep(w->due2, &w->ndue2, KEEP, rec_id(s, no), due, due, title);
    if (at != PLAN_NO_DATE && at > w->now)
        keep(w->remind, &w->nremind, REMINDERS, rec_id(s, no), at, due, title);
}

/* Gives the reminders to the session. */
static void give(Watch *w)
{
    char *s = (char *)mem_palloc(REMINDERS * LINE + 1), day[12];
    const Note *r;
    u16 i, n = 0;

    if (s == NULL)
        return;
    s[0] = 0;
    for (i = 0; i < w->nremind; i++) {
        r = &w->remind[i];
        n = (u16)(n + gus_fmt(s + n, 16, "%ld ", (long)r->at));
        if (r->due != PLAN_NO_DATE) {
            gus_date_text(day, r->due);
            n = (u16)(n + gus_fmt(s + n, LINE - 16, tui_str(STR_PL_REMIND_DUE),
                                  r->title, day));
        } else {
            n = (u16)(n + gus_fmt(s + n, LINE - 16, tui_str(STR_PL_REMIND),
                                  r->title));
        }
        s[n++] = '\n';
        s[n] = 0;
    }
    (void)app_remind_set("plan", s);
    mem_pfree(s);
}

/* A slice of reading. */
static void read_on(Watch *w)
{
    int i;

    if (w->stale == 1) {
        w->stale = 2;
        w->no = REC_NONE;
        w->ndue2 = w->nremind = 0;
        w->now = pl_minute();
        w->today = w->now / 1440;
    }
    for (i = 0; i < AT_ONCE; i++) {
        w->no = rec_next(w->book->set, w->no);
        if (w->no == REC_NONE) {
            w->stale = w->changed = 0;
            w->ndue = w->ndue2;
            memcpy(w->due, w->due2, sizeof w->due);
            give(w);
            desk_home_changed();
            return;
        }
        look_at(w, w->no);
    }
}

/* A new day, or reminders that did not fit the last time. */
static void look(Watch *w)
{
    i32 now = pl_minute();

    if (w->book != NULL && !w->stale && (now / 1440 != w->today ||
        (w->nremind == REMINDERS && w->remind[REMINDERS - 1].at <= now)))
        w->stale = 1;
}

/* The file is still being looked through: walking its tasks would do all of
 * that at once. A slice of it, since the window may not be the active one. */
static int waits(const Watch *w)
{
    PlWin *p;

    for (p = pl_wins; p != NULL; p = p->next)
        if (p->book == w->book && rec_view_busy(p->tree)) {
            (void)rec_view_slice(p->tree, 10);
            return 1;
        }
    return 0;
}

int pl_watch_idle(void *ctx)
{
    Watch *w = watch;
    u32 now;

    (void)ctx;
    if (w == NULL)
        return 0;
    now = os_ticks();
    if (w->stale == 2 ||
        (w->stale == 1 && now - w->changed_at >= QUIET_MS)) {
        if (!waits(w))
            read_on(w);
        return 1;
    }
    if (now - w->looked_at >= LOOK_MS) {
        w->looked_at = now;
        look(w);
    }
    return 0;
}

/* ================= following the plan ================= */

static void on_op(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    Watch *w = (Watch *)ctx;

    (void)d;
    (void)op;
    (void)n;
    (void)origin;
    w->stale = w->changed = 1;
    w->changed_at = os_ticks();
}

static int is_own(const RecBook *b)
{
    char path[GUS_PATH_MAX];

    return pl_own_path(path, sizeof path) == GE_OK && rec_book_find(path) == b;
}

void pl_watch_open(RecBook *b)
{
    if (watch == NULL || watch->book != NULL || !is_own(b) ||
        doc_listen(b->doc, on_op, watch) != GE_OK)
        return;
    watch->book = b;
    pl_map(&watch->map, b->set);
    watch->stale = 1;
    watch->changed_at = os_ticks();
}

void pl_watch_close(RecBook *b)
{
    if (watch == NULL || watch->book != b)
        return;
    while (watch->stale && watch->changed)      /* just before the end */
        read_on(watch);
    watch->stale = watch->changed = 0;
    doc_unlisten(b->doc, on_op, watch);
    watch->book = NULL;
}

void pl_watch_added(const PlanTask *t, u32 id)
{
    if (watch == NULL || t->due == PLAN_NO_DATE || t->due > pl_today())
        return;
    keep(watch->due, &watch->ndue, KEEP, id, t->due, t->due, t->title);
    desk_home_changed();
}

/* ================= the home window ================= */

static int home_count(void *ctx)
{
    (void)ctx;
    return watch != NULL ? watch->ndue : 0;
}

static void home_row(void *ctx, int i, char *buf, u16 size)
{
    const Note *n = &watch->due[i];
    char day[12];

    (void)ctx;
    pl_short_date(n->due, watch->today, day);
    gus_fmt(buf, size, tui_str(n->due < watch->today ? STR_PL_HOME_LATE
                               : STR_PL_HOME_ROW), day, n->title);
}

static int home_open(void *ctx, int i)
{
    (void)ctx;
    return plan_show(watch->due[i].id);
}

static const DeskHomeProvider provider = {
    home_count, home_row, home_open, NULL
};

void pl_watch_end(void)
{
    mem_pfree(watch);
    watch = NULL;
}

int pl_watch_init(void)
{
    pl_watch_end();
    watch = (Watch *)mem_pcalloc(sizeof *watch);
    if (watch == NULL)
        return GE_NOMEM;
    watch->today = pl_today();
    desk_home_provider(DESK_HOME_TASKS, &provider);
    return tui_idle_add(pl_watch_idle, NULL);
}
