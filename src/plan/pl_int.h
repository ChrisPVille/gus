/* pl_int.h -- private to Plan and its tests.
 *
 *   plmain.c   the module and its window: what is where, keys, idle work
 *   plcmd.c    commands: tasks, what is shown, files
 *   plkeys.c   status, dates and level of a task, from keys in the index
 *   pltext.c   how a task looks: cells of a list, the details
 *   plchart.c  the time chart: scale and bars as text
 *   plshow.c   order and filter of each view
 *   pltree.c   the outline: branches, moving them, room for new tasks
 *   pldone.c   done and to do again, repeating tasks, the time log
 *   plquick.c  tasks in one line, adding tasks from elsewhere
 *   plsched.c  moves tasks behind those they depend on
 *   plwatch.c  reminders, and the tasks in Desk's home window
 *   plical.c   iCalendar
 *   plprint.c  lists, boards and charts on paper
 *   plconv.c   import, export, the command line
 *   pldate.c   dates that are typed, dates of repeating tasks
 */
#ifndef PL_INT_H
#define PL_INT_H

#include "gusrec.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusplan.h"
#include "app_int.h"
#include "gusos.h"

/* ================= tasks =================
 * The fields, in the order of STR_PL_SCHEMA; a file may have them in another
 * order, and more. The outline is `pos`, the order of the tasks, and `level`,
 * their depth in it: a task belongs to the nearest one before it that has a
 * smaller level. `pos` is a number written with ten digits in a text field:
 * so a saved file is known to be in order and opens without being sorted. */
enum {
    PF_POS, PF_LEVEL, PF_TITLE, PF_STATUS, PF_PRIO, PF_START, PF_DUE, PF_LIST,
    PF_TAGS, PF_REPEAT, PF_EVERY, PF_UNTIL, PF_REMIND, PF_AFTER, PF_DONE,
    PF_ANCHOR, PF_SINCE, PF_LOG, PF_SOURCE, PF_NOTE, PF_COUNT
};
typedef struct PlMap {
    const RecKeys *keys;        /* of the tasks, or NULL */
    u8 f[PF_COUNT];             /* their numbers in a file */
} PlMap;
void pl_map(PlMap *m, const RecSet *s);

enum { PL_TODO, PL_DOING, PL_WAITING, PL_DONE, PL_STATES };
enum { PL_HIGH, PL_NORMAL, PL_LOW };                    /* as in the schema */
enum { PL_DAILY, PL_WEEKDAYS, PL_WEEKLY, PL_MONTHLY, PL_YEARLY };

#define PL_TITLE 120            /* bytes of a title shown, with NUL */
#define PL_NAME 32              /* of a list or a tag */

/* What there is of a task without looking at its text. */
typedef struct PlKey {
    u16 due, start;             /* days since 1970, or PL_NO_DAY */
    u8 look;                    /* PL_K_*, status and priority */
    u8 level;
} PlKey;
#define PL_KEYS "plan1"         /* their name in the index */
#define PL_NO_DAY 0xFFFFU
#define PL_K_REMIND 1
#define PL_K_AFTER 2            /* it comes after others */
#define PL_K_ODD 4              /* a date is not in 1970 .. 2149 */
#define PL_K_PRIO 3             /* these two are shifted by so much */
#define PL_K_STATUS 5
typedef struct PlKeyCtx {
    const RecSet *set;
    PlMap map;
} PlKeyCtx;
void pl_key(const RecSet *s, const PlMap *m, RecNo no, PlKey *k);

/* These take what the key has, some 400 cycles. */
int pl_status(const RecSet *s, const PlMap *m, RecNo no);
int pl_prio(const RecSet *s, const PlMap *m, RecNo no);
int pl_level(const RecSet *s, const PlMap *m, RecNo no);
i32 pl_pos(const RecSet *s, const PlMap *m, RecNo no);  /* -1: none */
/* A date field; PLAN_NO_DATE if empty. */
i32 pl_date(const RecSet *s, const PlMap *m, RecNo no, int f);
/* rec_find for ids that are asked for again and again. */
RecNo pl_find(const RecSet *s, u32 id);
/* Number i of the tasks this one comes after, 0 if there are no more. */
u32 pl_after(const char *list, int i);

extern const DocType pl_type;

/* ================= dates (pldate.c) ================= */
i32 pl_today(void);
i32 pl_minute(void);            /* now: minutes since 1970, local time */
extern u32 (*pl_clock)(void);   /* gives both; for tests */
/* Date number k of a series that begins with day 0, k >= 0. */
i32 pl_nth(int rule, int every, i32 anchor, i32 k);
/* First date of it after `after`. */
i32 pl_next(int rule, int every, i32 anchor, i32 after);
/* "today", "+3", "12-31", a date, or the beginning of a day of the week, two
 * letters or more; 0 if it is none. */
int pl_day_typed(const char *s, i32 today, i32 *day);

/* ================= what is shown (plshow.c) ================= */

enum { PL_LIST, PL_OUTLINE, PL_BOARD, PL_CHART, PL_MODES };
enum { PL_OPEN, PL_DUE_TODAY, PL_DUE_WEEK, PL_ALL, PL_SCOPES };
enum { PL_BY_DUE, PL_BY_PRIO, PL_BY_TITLE, PL_BY_LIST, PL_BY_STATUS,
       PL_BY_START, PL_SORTS };
enum { PL_G_NONE, PL_G_LIST, PL_G_STATUS, PL_G_PRIO, PL_GROUPS };

typedef struct PlShow {
    u8 mode, scope, sort, group;
    char find[PL_NAME], list[PL_NAME], tag[PL_NAME];    /* "": any */
    i32 today;
} PlShow;
void pl_show_sort(const PlShow *w, const PlMap *m, RecSort *o);
/* Of column col of the board. Returns 0 if not all of it fits a filter. */
int pl_show_filter(const PlShow *w, const PlMap *m, int col, RecFilter *f);
/* The views that this needs: 1, or PL_STATES for a board. */
int pl_views_new(RecView **v, RecSet *s, const PlMap *m, const PlShow *w);
void pl_views_free(RecView **v);
#define PL_VIEWS(mode) ((mode) == PL_BOARD ? (int)PL_STATES : 1)

/* ================= the look of a task (pltext.c) ================= */

/* "[x] " and, if it is urgent, "! ". */
void pl_mark(const RecSet *s, const PlMap *m, RecNo no, char *buf, u16 size);
/* Mark and title, indented by its level if deep. Returns the length. */
u16 pl_head(const RecSet *s, const PlMap *m, RecNo no, int deep, char *buf,
            u16 size);
/* "12-31", or the whole date if it is not near. "" if none. */
void pl_short_date(i32 day, i32 today, char *buf);
/* The same of a field of a task. */
void pl_near_date(const RecSet *s, const PlMap *m, RecNo no, int f, i32 today,
                  char *buf);
/* A card of the board in `width` cells. */
void pl_card(const RecSet *s, const PlMap *m, RecNo no, i32 today, int width,
             char *buf, u16 size);
/* The task in a line: title, dates, list, what it comes after. */
void pl_foot(const RecSet *s, const PlMap *m, RecNo no, char *buf, u16 size);
int pl_role(const RecSet *s, const PlMap *m, RecNo no, i32 today);
/* "2026-12-31 (in 2 days)"; "" without a date. */
void pl_due_text(const RecSet *s, const PlMap *m, RecNo no, i32 today,
                 char *buf, u16 size);
/* All that is known of a task; w NULL: said in linear mode, not painted. */
void pl_details(TuiWin *w, const RecSet *s, const PlMap *m, RecNo no,
                i32 today, int x, int y, int width, int height);

/* ================= the chart (plchart.c) ================= */

typedef struct PlScale {
    i32 from;                   /* the day at the left */
    u8 unit;                    /* days in a cell */
    u8 cells;
} PlScale;
#define PL_CELLS 99             /* most cells */
extern const u8 pl_units[4];
/* The bar of a task: scale->cells characters and a NUL. ascii: no SG_*. */
void pl_bar(const RecSet *s, const PlMap *m, RecNo no, const PlScale *c,
            i32 today, int ascii, char *buf);
/* The dates above. */
void pl_scale(const PlScale *c, char *buf);
/* Days of a task: both ends, or what there is of them twice. 0: no dates. */
int pl_span(const RecSet *s, const PlMap *m, RecNo no, i32 *a, i32 *b);

/* ================= the outline (pltree.c) =================
 * tree is a view of all tasks in the order of `pos`, without a filter. A view
 * may lack rows that have yet to be found in the file: the calls that take a
 * const one want it finished (rec_view_finish), the others see to it. The
 * calls that change something apply operations: *flags are those of the next
 * one, DOC_JOIN after the first, so that all of it is one undo step. */

/* The row after the last subtask of the task in this row. */
u16 pl_branch_end(const RecView *tree, const PlMap *m, u16 row);
/* The row of the task it belongs to, REC_NONE. */
u16 pl_parent(const RecView *tree, const PlMap *m, u16 row);
/* Positions for n tasks in front of a row: the i-th gets *first + i * *step.
 * Others may be given new ones to make room. */
int pl_room(Doc *d, RecView *tree, const PlMap *m, u16 row, u16 n, i32 *first,
            i32 *step, int *flags);
enum { PL_UP, PL_DOWN, PL_IN, PL_OUT };
/* Moves a task with its subtasks. shown (may be NULL): tasks that it does not
 * show are passed over. GE_NOTFOUND: there is nowhere to go. */
int pl_move(Doc *d, RecView *tree, const PlMap *m, u32 id, int how,
            RecView *shown);
int pl_delete(Doc *d, RecView *tree, const PlMap *m, u32 id, u16 *gone);
i32 pl_last_pos(const RecSet *s, const PlMap *m);
#define PL_STEP 4096L           /* between tasks that are imported */
/* Tasks that were read from a table, the n added last: gives them places after
 * `last`. */
int pl_settle(Doc *d, const PlMap *m, u16 n, i32 last, int flags);
/* 1 if task `id` comes, directly or not, after task `of`. */
int pl_depends(const RecSet *s, const PlMap *m, u32 id, u32 of);

/* ================= done (pldone.c) ================= */

typedef struct PlDone {
    u8 what;                    /* 0 done, 1 to do again, 2 repeats */
    u16 others;                 /* subtasks that were done with it */
    i32 next;                   /* when it is due again */
} PlDone;
int pl_done(Doc *d, RecView *tree, const PlMap *m, u32 id, int flags,
            PlDone *r);
/* Before a draft is kept: if a date of a repeating task was changed the series
 * begins there; the name of a list has no comma. no: the record that the draft
 * was made of, REC_NONE for a new one. */
int pl_tidy(RecDraft *r, const PlMap *m, const RecSet *s, RecNo no);

/* The time log is a memo with lines "2026-12-29 45 What was done". */
int pl_log_add(Doc *d, const PlMap *m, u32 id, i32 day, i32 minutes,
               const char *what, int flags);
/* Entry at *p, which is moved on; 0 at the end. */
int pl_log_next(const char **p, i32 *day, i32 *minutes, char *what, u16 size);
i32 pl_log_total(const char *log);
int pl_log_write(Doc *d, IoWr *w, int crlf);    /* all, as CSV */
/* "1:30", "90", "1h", "45m" */
int pl_minutes_typed(const char *s, i32 *minutes);
/* Starts the clock (*minutes = -1), or stops it and logs the time. */
int pl_clock_toggle(Doc *d, const PlMap *m, u32 id, i32 *minutes);

/* ================= a line for a task (plquick.c) =================
 * "Buy stamps #errands @Home !high /friday". Words that do not say anything
 * valid stay in the title. */
typedef struct PlQuick {
    char title[200], list[PL_NAME], tags[80];
    i32 due;
    u8 prio;                    /* PLAN_* */
    char odd[24];               /* "/someday", which is no day, or "" */
} PlQuick;
void pl_quick(PlQuick *q, const char *text, i32 today);

enum { PL_LAST, PL_AFTER, PL_UNDER };   /* where a new task goes */
/* near: the task it goes after or under. */
int pl_add(Doc *d, RecView *tree, const PlMap *m, const PlanTask *t,
           int where, u32 near_id, u32 *id);
int pl_capture(const char *text);
/* Asks for the line, or takes `text`. Returns 0 if there is no title.
 * title: a STR_*. */
int pl_ask(PlQuick *q, const char *text, u16 title);
int pl_own_path(char *buf, u16 size);

/* ================= scheduling (plsched.c) =================
 * A task that comes after others and is not done begins after the last of
 * them ends; it is moved as a whole, only to later dates. */
typedef struct PlSched PlSched;
int pl_sched_new(PlSched **out, Doc *d, const PlMap *m);
/* One slice. 1: there is more to do; else GE_OK or an error. GE_BUSY: the
 * plan was changed meanwhile. */
int pl_sched_slice(PlSched *j);
/* Tasks moved, and those that wait for each other in a circle. */
void pl_sched_result(const PlSched *j, u16 *moved, u16 *circle);
void pl_sched_free(PlSched *j);

/* ================= reminders (plwatch.c) ================= */
int pl_watch_init(void);
void pl_watch_end(void);        /* for tests; a session just ends */
/* A window has opened a plan, or the last one is about to close it. */
void pl_watch_open(RecBook *b);
void pl_watch_close(RecBook *b);
/* The user's own plan has changed while no window has it open: gives the
 * session its reminders and what is due at once. */
void pl_watch_tell(const RecSet *s);
int pl_watch_idle(void *ctx);

/* ================= files ================= */

int pl_ical_read(Doc *d, IoRd *r, u16 *added, RecStepFn step, void *ctx);
int pl_ical_write(Doc *d, RecView *const *v, int n, IoWr *w);

enum { PL_F_NONE, PL_F_CSV, PL_F_ICS, PL_F_LOG, PL_F_PAGES };
int pl_format(const char *name);
int pl_import(Doc *d, OsFile f, int fmt, int ui, u16 *added, u16 *unknown);
/* Writes what is shown; fmt is the extension of the file. */
int pl_export(Doc *d, const PlShow *w, OsFile f, const char *fmt, int ui);
int pl_batch(int argc, char **argv);

int pl_print_run(RecSet *s, const PlShow *w, const PrDriver *drv, IoWr *out,
                 int ui, u16 *pages);
void pl_print_dialog(RecSet *s, const PlShow *w);

/* ================= the window ================= */

typedef struct PlWin PlWin;
struct PlWin {
    PlWin *next;
    TuiWin *win;
    RecBook *book;
    PlMap map;
    PlShow show;
    RecView *view[PL_STATES];
    RecView *tree;              /* all tasks in the order of the outline */
    RecList list[PL_STATES];
    u8 col;                     /* column of the board */
    u8 finding;                 /* letters go to show.find */
    u8 told;                    /* linear mode: 1 + the view it was told */
    u8 early;                   /* the list has the order of the file until
                                 * the file is read and sorted; 2: and the
                                 * user has not moved the highlight */
    u8 due;                     /* the details are of another task */
    char sign;                  /* rec_book_sign() on the status line */
    u8 pane;                    /* their lines that have yet to be painted */
    PlScale scale;
    PlSched *job;
};
extern PlWin *pl_wins;

int pl_open(const char *path);
RecList *pl_list(PlWin *w);             /* the one with the highlight */
/* Line i of a resource text. */
void pl_line_of(u16 str, int i, char *buf, u16 size);
/* Linear mode (plsay.c): TUI_LN_*. */
void pl_ln(PlWin *w, u16 what);
/* The highlight goes to another column of the board. */
void pl_set_col(PlWin *w, int col);
void pl_layout(PlWin *w);
/* Order, filter and columns after w->show changed. */
void pl_show(PlWin *w);
void pl_hint(const PlWin *w);           /* the keys on the last line */
/* Highlights a task, also one that a search has yet to find. */
void pl_seek(PlWin *w, u32 id);
void pl_put_cursor(PlWin *w);
void pl_damage_head(PlWin *w);
/* Finds all tasks of the file and the rows of all views now, which can take
 * two seconds just after a large plan was opened: with a progress box, and Esc
 * ends it. Returns 0 then. */
int pl_ready(PlWin *w);
int pl_command(PlWin *w, u16 cmd, const TuiArg *arg);   /* plcmd.c */
u8 pl_state(PlWin *w, u16 cmd);
void pl_edit(PlWin *w, RecNo no);
int pl_sched_idle(PlWin *w);            /* a slice of w->job */
/* Another window on a book that has a use counted for it. show: like this. */
int pl_new_window(RecBook *b, const PlShow *show);

#endif
