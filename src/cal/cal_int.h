/* cal_int.h -- private to Cal and its tests.
 *
 *   clmain.c    the module; which calendars there are; opening
 *   clindex.c   an open calendar and what is where in it
 *   clgather.c  the events of some days, day by day
 *   clwin.c     the window: keys, moving, idle work
 *   clpaint.c   the views
 *   clcmd.c     commands that change something, files, calendars
 *   cldlg.c     the dialogs for an event and for how it repeats
 *   cltext.c    times, rules and events in words
 *   clfind.c    finding and choosing an event
 *   clical.c    iCalendar: reading      cliout.c  writing
 *   clprint.c   pages
 *   clbatch.c   the command line
 *   clwatch.c   reminders, and today's events for Desk's home window
 */
#ifndef CAL_INT_H
#define CAL_INT_H

#include "gusrec.h"
#include "gusdate.h"
#include "guscal.h"
#include "app_int.h"
#include "gusos.h"
#include "gusmem.h"

/* ================= events =================
 * The fields, in the order of STR_CL_SCHEMA; a file may have them in another
 * order, and more. */
enum {
    CF_START, CF_END, CF_REPEAT, CF_SKIP, CF_REMIND, CF_PRIVATE, CF_SERIES,
    CF_INSTEAD, CF_TITLE, CF_PLACE, CF_UID, CF_NOTE, CF_COUNT
};
#define CL_INDEXED CF_TITLE     /* those before it are read for the index */

typedef struct ClMap {
    u8 f[CF_COUNT];             /* their numbers in a file */
    u8 at[REC_FIELDS];          /* the inverse, CF_COUNT: another field */
    u8 last;                    /* the last column that is indexed */
    u8 plain;                   /* those are the first ones, in order */
} ClMap;

#define CL_ALLDAY (-1)
#define CL_SILENT 0x7FFFFFFFL   /* no reminder */

typedef struct ClEvent {
    i32 day, last;              /* first and last day, of the first date */
    i16 from, to;               /* minutes of these days, from -1: all day */
    i32 remind;                 /* minutes before the start (below 0: after
                                 * it), or CL_SILENT */
    u32 series;                 /* it takes the place of one date of this
                                 * event, 0: no */
    u8 rule, skips, secret;     /* it has a rule; dates left out; private */
} ClEvent;

/* ================= calendars (clindex.c) =================
 * The index has for each record number the first and the last day on which
 * there can be something of the event, as days since 1900 in 16 bits (what is
 * beyond them has the nearest value), so that the events of a month are found
 * by comparing numbers. Repeating events are also in a list with their rules
 * parsed. It is made in idle time and follows every change (doc_listen). */

#define CLX_RULE 0x01
#define CLX_LOOSE 0x02          /* a rule that is not in the list */
#define CLX_REMIND 0x04
#define CLX_PART 0x08           /* has a series */

#define CL_PAGE_BITS 9          /* record numbers in a page of the index */
#define CL_PAGE (1U << CL_PAGE_BITS)
#define CL_PAGES ((REC_MAX + CL_PAGE - 1) / CL_PAGE)
typedef struct ClPage {
    u16 first[CL_PAGE], last[CL_PAGE];    /* first > last: nothing */
    u8 flag[CL_PAGE];
} ClPage;

typedef struct ClRule {
    RecNo no;                   /* REC_NONE: not used */
    u16 span;                   /* days it goes on after the first */
    i32 start;
    i16 from, to;               /* as in ClEvent */
    u8 skips;
    GusRep rep;
} ClRule;
#define CL_RULES 64             /* in a block */
#define CL_RBLOCKS 16

#define CL_LOG 8
#define CL_LOG_ALL 0xFFFEU      /* it could have been anything */

typedef struct ClCal ClCal;
struct ClCal {
    ClCal *next;                /* all that are open */
    RecBook *book;              /* NULL in batch mode */
    Doc *doc;
    RecSet *set;
    ClMap map;
    u16 uses;
    MemH page[CL_PAGES];
    MemH rule[CL_RBLOCKS];
    u16 nrules;
    u16 loose;                  /* there may be so many CLX_LOOSE */
    u16 at;                     /* the next number to be indexed */
    RecView *view;              /* in the order of the file: with it saving
                                 * does not have to sort */
    u8 ready;
    u8 again;                   /* begin again: fields have changed */
    u8 drop;                    /* batch mode: throw the changes away */
    u8 lost;                    /* no memory: what is not indexed is not
                                 * shown */
    char mark[2];
    char title[28];
    u32 changes;                /* counts them */
    RecNo log[CL_LOG];          /* what each was, number k at k % CL_LOG: a
                                 * record, REC_NONE: one was deleted */
};
extern ClCal *cl_cals;
extern const DocType cl_type;

/* Opens a file, or shares the one that is open. ui: through gusrec's books,
 * with messages; else for reading, or with write for changes. */
int cl_cal_open(ClCal **out, const char *path, int ui, int write);
void cl_cal_release(ClCal *c);
/* Makes sure that all records of the file are known. */
int cl_all(ClCal *c);
/* Works on the index for about ms milliseconds. 1: there is more to do. */
int cl_index_slice(ClCal *c, u16 ms);
/* Reads an event. 0: it has no valid start and is shown nowhere. */
int cl_event(const ClCal *c, RecNo no, ClEvent *e);
/* Only its days and minutes. */
int cl_times(const ClCal *c, RecNo no, ClEvent *e);
/* The rule of an event. 0: none, or one that Cal does not know. */
int cl_rule(const ClCal *c, RecNo no, GusRep *r);
/* Rule i of the list. */
void cl_rule_at(const ClCal *c, u16 i, ClRule *r);
/* Flags of a record number, 0 beyond the last. */
u8 cl_flags(const ClCal *c, RecNo no);
u16 cl_short(i32 day);
/* Fills in m for a set. */
void cl_map(ClMap *m, const RecSet *s);
/* Days and minutes from the texts of start and end. */
int cl_read_times(const char *start, const char *end, ClEvent *e);
/* Writes the days and minutes of an event into a draft. */
int cl_put_times(RecDraft *r, const ClMap *m, const ClEvent *e);
/* Text of a field on one line. */
u16 cl_get(const ClCal *c, RecNo no, int f, char *buf, u16 size);
/* Dates of `skip` from `first` on, bit i of mask for first + i; n <= 64
 * days. */
void cl_skips(const ClCal *c, RecNo no, i32 first, int n, u8 *mask);
/* The date of an event that is nearest: the first that ends on or after
 * `from`, or else the last one. 0 if it has none. */
int cl_nearest(const ClCal *c, RecNo no, i32 from, i32 *day);

/* ================= the events of some days (clgather.c) ================= */

#define CL_DAYS 42
#define CL_NONE 0xFFFFU
#define CLI_ALL 0x01            /* all day */
#define CLI_BEFORE 0x02         /* began before this day */
#define CLI_AFTER 0x04          /* goes on after it */
#define CLI_REP 0x08

typedef struct ClItem {         /* an event on one of its days */
    i32 day;                    /* on which this date of it begins */
    RecNo no;
    u16 next;                   /* on the same day, CL_NONE: the last */
    u16 from, to;               /* minutes of this day */
    u8 off;                     /* the day, from the first one gathered */
    u8 cal;
    u8 flags;
} ClItem;

typedef struct ClGather {
    ClCal *const *cal;          /* the calendars; bit i of off: not that */
    u8 ncal, hidden;
    i32 first;
    u8 days;
    u8 busy;
    u8 full;                    /* there was no room for all */
    ClItem *item;
    u16 n, cap;
    u16 head[CL_DAYS];
    /* where it is */
    u8 c, stage;
    u16 at;
    u8 walking;                 /* the dates of a rule */
    ClRule rule;
    GusRepIt it;
    u8 mask[(CL_DAYS + 7) / 8];
    u8 touched[CL_DAYS];        /* days changed by cl_gather_fix */
} ClGather;

/* The calendars are used until the next begin or free. */
void cl_gather_begin(ClGather *g, ClCal *const *cal, int ncal, int hidden,
                     i32 first, int days);
/* 1: more to do. */
int cl_gather_slice(ClGather *g, u16 ms);
/* Follows the changes of calendar i since number `seen`, when all has been
 * gathered. 0: it cannot, gather again. */
int cl_gather_fix(ClGather *g, int i, u32 seen);
void cl_gather_free(ClGather *g);
u16 cl_day_count(const ClGather *g, int off);
/* Item i of a day, CL_NONE beyond the last. */
u16 cl_day_item(const ClGather *g, int off, int i);

/* ================= the window ================= */

enum { CL_DAY, CL_WEEK, CL_MONTH, CL_AGENDA, CL_VIEWS };
#define CL_CALS 8

typedef struct ClRow {          /* of the day view and the agenda */
    u16 item;                   /* CL_NONE: an hour without one */
    u8 hour;                    /* of the day view; CL_NOHOUR: all day */
    u8 head;                    /* the first one of its hour or day */
} ClRow;
#define CL_NOHOUR 24

typedef struct ClWin ClWin;
struct ClWin {
    ClWin *next;
    TuiWin *win;
    ClCal *cal[CL_CALS];
    u8 ncal;
    u8 own;                     /* the user's own calendars */
    u8 hidden;                  /* bit i: calendar i is not shown */
    u8 last;                    /* the calendar changed last */
    u8 view;
    u8 stale;                   /* gather again */
    u8 land;                    /* choose a row when all are there */
    u8 due;                     /* the details are of something else */
    u32 due_at;
    i32 day, today;
    i32 base;                   /* of the agenda: its first day */
    int pick;                   /* number of the highlighted event on its day
                                 * in the week, -1: none */
    ClGather g;
    u32 seen[CL_CALS];          /* ClCal.changes */
    ClRow *row;
    u16 nrows, rcap, cur, top;
    u32 want;                   /* event to be highlighted when all are
                                 * there, 0: none */
    u8 want_cal;
    u32 looked;                 /* when it last asked what day it is */
    u32 click_at;
};
extern ClWin *cl_wins;

/* ---- clmain.c ---- */
int cl_open(const char *path);
/* Opens a window on the user's own calendars, or activates the one there is.
 * NULL after a message. */
ClWin *cl_own(void);
/* Opens the calendars of the directory for personal data, cal.grf first and the
 * others by name. */
int cl_own_cals(ClCal **cal, int *n, int ui);
/* Which of them are hidden is kept in the setting cal.hide. */
u8 cl_hidden_get(ClCal *const *cal, int n);
void cl_hidden_put(const ClWin *w);
/* Shows one more file in a window. */
int cl_add_cal(ClWin *w, const char *path);
/* 1 if a file is in the directory for personal data. */
int cl_is_own(const char *path);
/* A window for these calendars, whose uses it takes over. */
ClWin *cl_window(ClCal *const *cal, int n, int own);

/* ---- clwin.c ---- */
extern const TuiWinClass cl_class;
/* Goes to a day; gathers its events if they are not there. */
void cl_go(ClWin *w, i32 day);
void cl_view(ClWin *w, int view);
/* Gathers again, and keeps the highlight on its event. */
void cl_reload(ClWin *w);
/* The same if one of the calendars has changed. */
void cl_sync(ClWin *w);
/* Goes to the next or the previous month, week ... */
void cl_turn(ClWin *w, int by);
/* The highlighted event, NULL if none. If it could be several (a day of the
 * month) the user is asked. */
const ClItem *cl_chosen(ClWin *w);
/* The highlighted one, without asking. */
const ClItem *cl_marked(const ClWin *w);
/* Highlights an event on a day. */
void cl_goto_event(ClWin *w, int cal, u32 id, i32 day);
void cl_status(ClWin *w);
/* Finishes the gathering now. */
void cl_finish(ClWin *w);
/* Number of calendars shown. */
int cl_shown(const ClWin *w);

/* ---- clpaint.c ---- */
#define CL_HEAD 1               /* rows above the days */
void cl_paint(TuiWin *win);
/* Where the details are in the day view: their column, 0: nowhere. */
int cl_right(const ClWin *w);
/* The cell of a day in the month or week: client coordinates. */
void cl_cell(const ClWin *w, int off, int *x, int *y, int *cw, int *ch);
/* Day and number of the event at a place, -1: none there. */
int cl_hit(const ClWin *w, int x, int y, int *pick);
int cl_weeks(const ClWin *w);

/* ---- clcmd.c ---- */
int cl_command(ClWin *w, u16 cmd, const TuiArg *arg);
u8 cl_state(const ClWin *w, u16 cmd);
/* A new event on w->day; hour -1: at a usual time. */
void cl_new(ClWin *w, int hour);
void cl_ask_import(ClWin *w, const char *path);
/* Leaves out one date of a repeating event. */
int cl_skip_add(ClCal *c, u32 id, i32 day, int flags);
/* Deletes an event with those that replace dates of it. */
int cl_delete_all(ClCal *c, u32 id);

/* ================= words (cltext.c) ================= */

/* "9:05"; buf 6 bytes. */
void cl_time(int min, char *buf);
/* "9:00-10:00", "all day", or what of it falls on this day; buf 12. */
void cl_span(const ClItem *t, char *buf, u16 size);
/* "2026-12-29 9:00-10:00" and the like for a date of an event. */
void cl_when(const ClEvent *e, i32 day, char *buf, u16 size);
/* "every 2 weeks on Mon, Wed until 2027-03-31". start: the first date. */
void cl_rule_words(const GusRep *r, i32 start, char *buf, u16 size);
/* "15 minutes before". allday: relative to what day it is. */
void cl_remind_words(i32 remind, int allday, char *buf, u16 size);
/* "Tuesday, 2026-12-29". */
void cl_long_date(i32 day, char *buf, u16 size);
/* What there is to say about an event, line by line: title, time, place ...
 * 0 after the last. The notes are the last one, with their '\n'. day: the date
 * of it. */
int cl_line(const ClCal *c, RecNo no, i32 day, int marks, int i, char *buf,
            u16 size);

/* ================= dialogs (cldlg.c) ================= */

typedef struct ClEdit {
    ClCal *const *cal;          /* to choose from */
    u8 ncal;
    u8 to;                      /* the one chosen */
    u8 may_move;                /* another one can be chosen */
    u8 once;                    /* a single date: it cannot repeat */
    u8 fresh;                   /* a new event */
    RecDraft *draft;            /* of the first calendar it was in */
    const ClMap *map;
} ClEdit;
/* IDOK: the draft has the new values. */
int cl_edit_run(ClEdit *e);
/* Asks how an event that begins on `start` repeats. IDOK if *r was
 * changed. */
int cl_repeat_run(GusRep *r, i32 start);
/* Reads what a user typed: 0 if it is none. */
int cl_typed(int type, const char *text, i32 *v);
/* Which calendars are shown, their names, a new one. */
void cl_cals_run(ClWin *w);

/* ================= finding (clfind.c) ================= */
/* Lets the user find an event of the calendars shown. 1: *cal, *id, *day. */
int cl_find_run(const char *title, const char *text, ClCal *const *cal,
                int ncal, int hidden, int *which, u32 *id, i32 *day);

/* ================= iCalendar (clical.c, cliout.c) ================= */

typedef struct ClImport {
    u16 added, changed;
    u16 odd;                    /* events with something that was not
                                 * understood, such as a rule */
} ClImport;
/* Adds the events of a file as one undo step. Those with the UID of one that
 * is there replace it. c must be indexed. */
int cl_ical_read(ClCal *c, IoRd *r, ClImport *res, RecStepFn step, void *ctx);
int cl_ical_write(ClCal *c, IoWr *w);
/* The UID of an event; that of one that replaces a date of a series is the
 * UID of the series. */
void cl_uid(const ClCal *c, RecNo no, char *buf, u16 size);
/* One for a new event, 80 bytes. */
void cl_new_uid(char *buf, u16 size);

/* ---- UTF-8 and Latin-1 ---- */
void cl_from_utf8(char *s);

/* ================= files and paper ================= */

#define CL_F_NONE 0
#define CL_F_ICS 1
#define CL_F_CSV 2
#define CL_F_PAGES 3            /* what rec_print_driver() knows */
int cl_format(const char *ext);

typedef struct ClPrint {
    ClCal *const *cal;
    u8 ncal, hidden;
    u8 view;
    i32 day;                    /* in the first period */
    u16 count;                  /* days, weeks, months; agenda: weeks */
} ClPrint;
int cl_print_run(const ClPrint *p, const PrDriver *drv, IoWr *w, int ui,
                 u16 *pages);
void cl_print_dialog(ClWin *w);
int cl_import_file(ClCal *c, OsFile f, int fmt, int ui, ClImport *res);
int cl_export_file(ClCal *c, OsFile f, int fmt);
int cl_batch(int argc, char **argv);

/* ================= reminders (clwatch.c) ================= */
/* The user's own calendars are open: works out what is to come. Returns 1 if
 * there is more to do. */
int cl_watch_slice(ClWin *w);
/* The window closes: finishes that now. */
void cl_watch_finish(ClWin *w);
/* They have changed. */
void cl_watch_again(void);
void cl_watch_reset(void);
void cl_watch_drop(void);

#endif
