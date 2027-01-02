/* cal_int.h -- private to Cal and its tests.
 *
 *   clmain.c    the module; which calendars there are; opening
 *   clindex.c   an open calendar and what is where in it
 *   cldates.c   the dates of an event, from the index
 *   clgather.c  the events of some days, day by day
 *   clwin.c     the window: keys, moving, idle work
 *   clpaint.c   the views
 *   clcmd.c     commands that change something, files, calendars
 *   cldlg.c     the dialogs for an event and for how it repeats
 *   clzone.c    time zones
 *   clpeople.c  who takes part, invitations and replies
 *   clfree.c    working hours, holidays, the next free slot
 *   clwith.c    the events with a person
 *   clzdlg.c    the dialog for zones
 *   cltext.c    times, rules and events in words
 *   clfind.c    finding and choosing an event
 *   clical.c    iCalendar: reading      cliout.c  writing
 *   clprint.c   pages
 *   clbatch.c   the command line
 *   clwatch.c   reminders, and the next events for Desk's home window
 *   cllink.c    tasks and birthdays from Plan and Cards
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
    CF_INSTEAD, CF_TITLE, CF_PLACE, CF_UID, CF_NOTE, CF_ZONE, CF_PEOPLE,
    CF_ORGANIZER, CF_SEQ, CF_STAMP, CF_COUNT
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

/* ================= the index (clindex.c, cldates.c) =================
 * Each record has a key (RecKeys): the first and the last day on which there
 * can be something of the event, as days since 1900 in 16 bits (what is beyond
 * them has the nearest value), and its rule, if that is of a simple kind. So
 * the events of a month are found without reading the others. The keys lie in
 * the index beside the file (docs/formats/gri.md) and follow every change. */

#define CLX_RULE 0x01
#define CLX_ZONE 0x02           /* it has a zone of its own: first and last are
                                 * wide enough for any other */
#define CLX_REMIND 0x04
#define CLX_PART 0x08           /* has a series */
#define CLX_SKIP 0x10           /* dates are left out */
#define CLX_FAR 0x20            /* a reminder after the start, or more than a
                                 * week before it */

#define CL_NEVER 0xFFFFU        /* ClKey.first: it is on no day */
#define CL_SHORT_MAX 65534U     /* ClKey.last: no end */
typedef struct ClKey {          /* another meaning needs another name in
                                 * clindex.c: old ones lie in files */
    u16 first, last;
    u8 flag;
    u8 rule;                    /* kind and argument, 0: none that is simple */
    u8 every;
    u8 more;
} ClKey;

/* Some days, up to 64, for which cl_dates() is asked many times. */
#define CL_FRAME_MONTHS 4
typedef struct ClFrame {
    i32 first;
    u16 lo, hi;                 /* first and last as cl_short() */
    u8 n, wday, months;
    struct {
        i8 off;                 /* its first day from the first one */
        u8 len, wday;
        u16 no;                 /* months since the year 0 */
    } month[CL_FRAME_MONTHS];
} ClFrame;
void cl_frame(ClFrame *f, i32 first, int n);
/* Bit i of mask for a date on f->first + i, those left out too. 0: the key does
 * not say it, the rule has to be walked. */
int cl_dates(const ClKey *k, const ClFrame *f, u8 *mask);
/* Fills in a key, all 0, for an event and the text of its rule. */
void cl_key_event(ClKey *k, const ClEvent *e, const char *rule);
u16 cl_short(i32 day);
i32 cl_long(u16 day);           /* the inverse */

/* ================= calendars (clindex.c) ================= */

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
    RecKeys *keys;              /* ClKey of each record */
    RecView *view;              /* in the order of the file: with it saving
                                 * does not have to sort */
    u8 ready;
    u8 again;                   /* begin again: fields have changed */
    u8 drop;                    /* batch mode: throw the changes away */
    u8 holidays;                /* its days are free, and Cal does not change
                                 * it: property "holidays" */
    u8 link;                    /* 1 + CL_TASKS ...: made of what another
                                 * module has (cllink.c); no book, no path */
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
/* One that lies in memory only: what type->create() makes. */
int cl_cal_new(ClCal **out, const DocType *type);
void cl_cal_release(ClCal *c);
/* Makes sure that all records of the file are known. */
int cl_all(ClCal *c);
/* Works on the index for about ms milliseconds. 1: there is more to do. */
int cl_index_slice(ClCal *c, u16 ms);
/* Reads an event. 0: it has no valid start and is shown nowhere. */
int cl_event(const ClCal *c, RecNo no, ClEvent *e);
/* Only its days and minutes. */
int cl_times(const ClCal *c, RecNo no, ClEvent *e);
/* Only the minutes, of one that begins and ends on the same day. */
int cl_minutes(const ClCal *c, RecNo no, i16 *from, i16 *to);
/* The rule of an event. 0: none, or one that Cal does not know. */
int cl_rule(const ClCal *c, RecNo no, GusRep *r);
/* The key of a record number; that of none (CL_NEVER) beyond the last. */
void cl_key(const ClCal *c, RecNo no, ClKey *k);
/* The next record after `no` that can take the place of a date of a series
 * (CLX_PART); all of them as long as there is no index. */
RecNo cl_next_part(const ClCal *c, RecNo no);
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

/* ================= time zones (clzone.c) =================
 * An event has its times in its own zone, field `zone`: "Europe/Berlin
 * CET-1CEST,M3.5.0,M10.5.0/3", a name and the rule as POSIX has it; without one
 * its times are those of the wall wherever one is. Times that count from 1970
 * are minutes. */
#define CL_ZONE_MAX 110
typedef struct ClZone ClZone;
/* NULL: not understood. Valid until three others were asked for. */
const ClZone *cl_zone(const char *text);
/* The user's, from the setting cal.zone; NULL: that of the system. */
const ClZone *cl_zone_here(void);
/* 0: DOS knows no zone, and the user has not said which one: then all times are
 * shown as they are in the event. */
int cl_here_known(void);
/* From UTC to the clock on the wall and back; NULL: the system's zone. */
i32 cl_zone_wall(const ClZone *z, i32 utc);
i32 cl_zone_utc(const ClZone *z, i32 wall);
/* The clock of the machine, in minutes since 1970, as that of the user, who may
 * have said that he is in another zone, and back. What Cal calls today goes by
 * his. The clock of a PC is the user's. */
#ifdef GUS_DOS
#define cl_from_system(at) (at)
#define cl_to_system(at) (at)
#define cl_today() tui_today()
#else
i32 cl_from_system(i32 at);
i32 cl_to_system(i32 at);
i32 cl_today(void);
#endif
/* A day and minute of one zone in another. */
void cl_shift(i32 *day, i16 *min, const ClZone *from, const ClZone *to);
/* The field; 0: it has none. */
int cl_event_zone(const ClCal *c, RecNo no, char *text, u16 size);
/* Makes of the first date of an event, as cl_event() gives it, the one on `day`,
 * and gives its days and minutes as the user's clock has them. 1: that is
 * another clock than the event's. */
int cl_here(const ClCal *c, RecNo no, ClEvent *e, i32 day);
/* What a user typed or a file names, "Europe/Berlin", "+5:30" or a rule, as it
 * is kept. GE_NOTFOUND. */
int cl_zone_make(const char *typed, char *text, u16 size);
void cl_zone_name(const char *text, char *buf, u16 size);
/* The names of the zone database with `want` in them, a line each. */
int cl_zone_list(char *buf, u16 size, const char *want);
void cl_zone_forget(void);
/* The parts of a VTIMEZONE: 0 the normal time, 1 the summer time if there is
 * one. */
typedef struct ClZonePart {
    u8 summer;
    int from, to;               /* offsets before and after, minutes east */
    i32 day;                    /* a first date, and the minute it changes */
    int min;
    char rule[60];              /* behind FREQ=YEARLY; "": no change */
} ClZonePart;
int cl_zone_part(const char *text, int i, ClZonePart *p);
/* The inverse: a text from two offsets and the rules for summer time (on, NULL:
 * none) and normal time. 0: they cannot be said as one. */
int cl_zone_compose(const char *name, int std, int dst, const GusRep *on,
                    int on_min, const GusRep *off, int off_min, char *text,
                    u16 size);

/* ================= the events of some days (clgather.c) ================= */

#define CL_DAYS 42
#define CL_NONE 0xFFFFU
#define CLI_ALL 0x01            /* all day */
#define CLI_BEFORE 0x02         /* began before this day */
#define CLI_AFTER 0x04          /* goes on after it */
#define CLI_REP 0x08

typedef struct ClItem {         /* an event on one of its days */
    i32 day;                    /* on which this date of it begins, in the zone
                                 * of the event: it names the date */
    RecNo no;
    u16 next;                   /* on the same day, CL_NONE: the last */
    u16 from, to;               /* minutes of this day */
    u8 off;                     /* the day, from the first one gathered */
    u8 cal;
    u8 flags;
} ClItem;

typedef struct ClRule {          /* one whose dates are walked */
    RecNo no;
    u16 span;                   /* days it goes on after the first */
    i32 start;
    i16 from, to;               /* as in ClEvent */
    u8 skips, zoned;
    GusRep rep;
} ClRule;

#define CL_HITS 48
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
    ClFrame frame;
    /* where it is */
    u8 c;
    RecNo at;                   /* in the keys, REC_NONE: at their end */
    u8 nhit, hits;              /* those looked at, all */
    RecNo hit[CL_HITS];         /* records that may be on these days */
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
/* How much of a day is taken by events with a time: a level from 0 (nothing)
 * to 2 (an hour and a half or more) for each two hours from 8:00 to 20:00. What
 * is earlier counts into the first one, what is later into the last. Returns
 * 0 if there is none. */
#define CL_STRIP 6
int cl_strip(const ClGather *g, int off, u8 *level);

/* ================= the window ================= */

enum { CL_DAY, CL_WEEK, CL_MONTH, CL_AGENDA, CL_VIEWS };
#define CL_CALS 8
enum { CL_TASKS, CL_BIRTHDAYS, CL_LINKS };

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
    u8 relink;                  /* look for tasks and birthdays */
    u8 opened;                  /* the calendar opened by name last */
    u8 view;
    u8 stale;                   /* gather again */
    u8 land;                    /* choose a row when all are there */
    u8 due;                     /* the details are of something else */
    char sign;                  /* on the status line: see cl_sign() */
    u8 fill;                    /* the rows from this one on do not show their
                                 * events yet: idle time brings them */
    u8 wipe;                    /* those from this one on still show what was
                                 * there before: this goes first */
    i32 day, today;
    i32 gone;                   /* date of the event deleted last, or 0 */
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
    i32 told;                   /* linear mode: the day (* 4 + view) told */
    u32 link_stamp[CL_LINKS];   /* what the last ones were made of */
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

/* ---- clpeer.c: colleagues ---- */
int cl_lead(const ClWin *w);            /* columns for their marks: 0 or 1 */
u8 cl_row_mark(const ClWin *w, int row);
int cl_peers(ClWin *w, int what);       /* TUI_EV_PEERS */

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
/* The same for a date as its zone names it (ClItem.day). */
void cl_goto_date(ClWin *w, int cal, u32 id, i32 day);
void cl_status(ClWin *w);
/* Finishes the gathering now. */
void cl_finish(ClWin *w);
/* Number of calendars shown. */
int cl_shown(const ClWin *w);
/* Number of those that are files: they come before the others. */
int cl_files(const ClWin *w);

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
/* 1 if a day of the month, a cell of ch lines, has the strip and says how much
 * there is in it: the screen is small. */
int cl_brief(int ch);

/* ---- clcmd.c ---- */
int cl_command(ClWin *w, u16 cmd, const TuiArg *arg);
u8 cl_state(const ClWin *w, u16 cmd);
/* A new event on w->day; hour -1: at a usual time. */
void cl_new(ClWin *w, int hour);
/* The same from a minute on for len minutes. */
void cl_new_at(ClWin *w, int from, int len);
void cl_ask_import(ClWin *w, const char *path);
/* Leaves out one date of a repeating event. */
int cl_skip_add(ClCal *c, u32 id, i32 day, int flags);
/* Deletes an event with those that replace dates of it. */
int cl_delete_all(ClCal *c, u32 id);
/* The same for the dates of a series from `day` on; it ends before that. */
int cl_delete_later(ClCal *c, u32 id, i32 day);

/* ================= words (cltext.c) ================= */

/* Linear mode (clsay.c): TUI_LN_*. */
void cl_ln(ClWin *w, u16 what);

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

/* ================= people (clpeople.c) =================
 * Who takes part is the field `people`: a line for each, a character for what
 * he has answered, a blank, and "Ada Lovelace <ada@example.org>". */
#define CLP_ASKED '?'
#define CLP_YES '+'
#define CLP_NO '-'
#define CLP_MAYBE '~'
/* Adds one, or changes the answer of the one with the same address. 0: no
 * room. */
int cl_person_add(char *text, u16 size, int state, const char *who);
/* Line i: 0: there is none. *state may be NULL. */
int cl_person(const char *text, int i, int *state, char *who, u16 size);
/* It is the address of the user himself, as Cards knows it. */
int cl_is_me(const char *organizer);
/* Name and address of a person; name may be "". */
void cl_person_split(const char *who, char *name, u16 nsize, char *mail,
                     u16 msize);
/* Takes over what the people in `reply` have answered. Returns how many of them
 * are known. */
int cl_people_answer(char *text, u16 size, const char *reply);
/* "Ada (yes), Ben, Carl (no)". */
void cl_people_words(const char *text, char *buf, u16 size);
/* Lets the user change the two fields; text has REC_TEXT_MAX + 1 bytes. */
int cl_people_run(char *text, char *organizer, u16 size);
/* The command: writes an invitation to the chosen event. */
void cl_invite(ClWin *w, const ClItem *t);

/* ================= zones and places in the dialogs (clzdlg.c) ========= */
/* Lets the user choose a zone, "" for none. IDOK. */
int cl_zone_run(char *text, u16 size);
/* The user's zone and working hours. */
void cl_options_run(void);

/* ================= working hours and holidays (clfree.c) ================= */

/* The settings cal.hours, "9:00-17:00", and cal.workdays, "12345" from Monday to
 * Friday. */
void cl_work_hours(i16 *from, i16 *to);
int cl_work_day(i32 day);
/* A holiday among the events gathered. */
int cl_holiday(const ClWin *w, int off);
/* The next time of `len` minutes in which there is nothing, on or after a time.
 * GE_NOTFOUND: not in the next year. Can be cancelled. */
int cl_free_find(ClCal *const *cal, int ncal, int hidden, int len, i32 *day,
                 int *from);
void cl_free_run(ClWin *w);
/* Makes a calendar of holidays from one of the lists of rules. */
void cl_holidays_run(ClWin *w);
int cl_holidays_make(ClCal *c, const char *rules);

/* ================= finding (clfind.c) ================= */
/* Lets the user find an event of the calendars shown. 1: *cal, *id, *day. */
int cl_find_run(const char *title, const char *text, ClCal *const *cal,
                int ncal, int hidden, int *which, u32 *id, i32 *day);

/* ================= iCalendar (clical.c, cliout.c) ================= */

typedef struct ClImport {
    u16 added, changed;
    u16 answers;                /* events whose attendees have replied */
    u16 odd;                    /* events with something that was not
                                 * understood, such as a rule */
    u16 older;                  /* left out: what is there is newer */
} ClImport;
/* Adds the events of a file as one undo step. Those with the UID of one that
 * is there replace it, unless they are older. c must be indexed. */
int cl_ical_read(ClCal *c, IoRd *r, ClImport *res, RecStepFn step, void *ctx);
/* Which of n calendars has the first event of a file; 0 also if none has. */
int cl_ical_home(ClCal *const *cal, int n, IoRd *r);
int cl_ical_write(ClCal *c, IoWr *w);
/* One event with what replaces dates of it, as an invitation (RFC 5546,
 * METHOD:REQUEST). Post is to send it; until then it is a file. */
int cl_invite_write(ClCal *c, RecNo no, IoWr *w);
/* The UID of an event; that of one that replaces a date of a series is the
 * UID of the series. */
void cl_uid(const ClCal *c, RecNo no, char *buf, u16 size);
/* One for a new event, 80 bytes. */
void cl_new_uid(char *buf, u16 size);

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
/* The view of the window as a file of pages: ps, pdf, pcl, prn. */
void cl_export_pages(ClWin *w, const char *ext, const char *path);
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
/* Batch mode has changed one of the user's own calendars: the same at once. */
void cl_watch_tell(void);

/* ================= tasks and birthdays (cllink.c) ================= */
/* Brings the window up to date if w->relink is set. 1: it did something. */
#ifdef GUS_FULL
int cl_link_slice(ClWin *w);
/* Takes them out until the next look. */
void cl_link_drop(ClWin *w);
/* Shows one where it is from. */
void cl_link_open(ClWin *w, const ClItem *t);
#else
#define cl_link_slice(w) 0
#define cl_link_drop(w) ((void)0)
#define cl_link_open(w, t) ((void)0)
#endif

#endif
