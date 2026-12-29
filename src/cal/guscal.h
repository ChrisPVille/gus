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

/* Shows the user's own calendars on a day, in the view used last. */
int cal_show(i32 day);

#endif
