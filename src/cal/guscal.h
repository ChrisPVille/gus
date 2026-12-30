/* guscal.h -- Cal, the calendar (CL-1 to CL-8), for the rest of the session.
 *
 * A calendar is a record file (gusrec.h) with the schema "cal"; its fields and
 * how repeating events are written are in docs/formats/cal.md. The user's own
 * calendars are all files of this kind in ~/gus; cal.grf is made when Cal is
 * first used. They are shown together, each with its mark.
 *
 * Dates here are days since 1970 (gusdate.h), in local time. To let the user
 * choose a date use tui_date_pick() (gustui.h).
 */
#ifndef GUSCAL_H
#define GUSCAL_H

#include "gusapp.h"

/* For the module table. open(NULL) shows the user's own calendars, open() of
 * a .grf file that one alone; an .ics file is imported after a question. */
extern const GusModule cal_module;

/* An event the user has chosen. */
typedef struct CalChoice {
    char ref[100];              /* "17 Dentist": id and title, as reference
                                 * fields of record files hold it */
    char file[16];              /* calendar in ~/gus, "cal.grf" */
    u32 id;
    i32 day;                    /* a repeating one: the first date from today
                                 * on, or else its last */
    i32 last;                   /* last day of it, day if it is not longer */
    i16 from, to;               /* minutes since midnight of these days;
                                 * from -1: all day */
} CalChoice;
/* Lets the user find an event in his own calendars by a part of its title,
 * place or notes. title may be NULL. Returns 1 if one was chosen; 0:
 * cancelled, or a message was shown. */
int cal_pick(const char *title, CalChoice *out);

/* The events that a person takes part in, or that name him, in the user's own
 * calendars: for the history of a contact (CD-11). Each call of
 * cal_with_next() looks at some: GE_OK: *hit; GE_BUSY: call again; GE_EOF: that
 * was all. The first may be NULL without memory. */
typedef struct CalWith CalWith;
typedef struct CalHit {
    char path[GUS_PATH_MAX];    /* for app_open_at() */
    char pos[24];
    i32 day;                    /* the next date, or the last one */
    char title[60];
} CalHit;
CalWith *cal_with(const char *name, const char *mail);
int cal_with_next(CalWith *w, CalHit *hit);
void cal_with_end(CalWith *w);          /* NULL is ignored */

/* The day it is for the user at a time in UTC: by the setting cal.zone, else by
 * the clock of the system. */
#ifdef GUS_DOS                  /* the clock of a PC is the user's */
#define cal_day_at(utc) ((i32)(((utc) + (u32)os_tz_offset(utc)) / 86400UL))
#else
i32 cal_day_at(u32 utc);
#endif

/* Shows the user's own calendars on a day, in the view used last. */
int cal_show(i32 day);

#endif
