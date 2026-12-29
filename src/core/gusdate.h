/* gusdate.h -- civil dates and repeating dates, for Cal, Plan and whoever
 * else keeps dates. Adds to the calendar part of guscore.h. No OS calls, no
 * heap, no floating point; the same results on all targets.
 *
 * A date is a DAY: days since 1970-01-01 in an i32, as gus_days_from_civil()
 * makes it and as rec_get_num() gives it for a date field. Weekdays are
 * 0 = Sunday to 6 = Saturday, months 1 to 12. Years are 1 to 9999.
 *
 * A dialog that lets the user choose a date is tui_date_pick() (gustui.h).
 */
#ifndef GUSDATE_H
#define GUSDATE_H

#include "guscore.h"

#define GUS_DAY_NONE 0x7FFFFFFFL        /* no date; later than all others */

/* ================= dates (gusdate.c) ================= */

int gus_date_wday(i32 day);
/* First day of the week a day is in; weeks begin on weekday `first`. */
i32 gus_date_week(i32 day, int first);
/* Number of the week, 1 to 53, and its year: those of ISO 8601 (weeks begin
 * on Monday, week 1 has the first Thursday). year may be NULL. */
int gus_date_week_no(i32 day, int *year);
/* The first day of the month a day is in. */
i32 gus_date_month(i32 day);
/* The same day n months later (n < 0: earlier), or the last of that month if
 * it is shorter: 01-31 and one month is 02-28. */
i32 gus_date_add_months(i32 day, i32 n);
/* The n-th (1 to 5) or n-th last (-1 to -5) of a weekday in a month,
 * GUS_DAY_NONE if there are not so many. */
i32 gus_date_nth(int year, int month, int wday, int n);
/* "2026-12-29": 11 bytes with the NUL. */
void gus_date_text(char *buf, i32 day);
/* Reads 2026-12-29 or 20261229 at s. Returns the characters used, 0 if there
 * is no valid date. */
int gus_date_read(const char *s, i32 *day);

/* ================= repeating dates (gusrep.c) =================
 * A rule is kept as text, as the RRULE of iCalendar (RFC 5545) writes it:
 *
 *     FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,TH;UNTIL=20270331
 *
 * Understood are DAILY, WEEKLY, MONTHLY and YEARLY with INTERVAL, COUNT,
 * UNTIL (its time is ignored), WKST, BYMONTH, BYMONTHDAY, BYDAY (in months
 * also 2TU, -1FR) and in months one BYSETPOS. The first date always counts,
 * whether it fits the rule or not. */

enum {
    GUS_REP_NONE, GUS_REP_DAILY, GUS_REP_WEEKLY, GUS_REP_MONTHLY,
    GUS_REP_YEARLY
};

/* Bits of GusRep.days[weekday]: each one, the n-th, the n-th last. */
#define GUS_REP_EACH 0x0001U
#define GUS_REP_NTH(n) (0x0001U << (n))         /* n 1 to 5 */
#define GUS_REP_LAST(n) (0x0100U << (n))        /* n 1 to 5 */

typedef struct GusRep {
    u8 freq;                    /* GUS_REP_* */
    u8 week;                    /* weekday a week begins on: 1 if not said */
    i8 pos;                     /* of the days of a month only the n-th, or
                                 * n-th last; 0: all */
    u16 every;                  /* each n-th day, week, month, year: >= 1 */
    u16 count;                  /* dates in all, 0: no such limit */
    i32 until;                  /* last day possible, or GUS_DAY_NONE */
    u16 months;                 /* bit m: only in month m; 0: in all */
    u32 mdays, mdays_back;      /* bit n: the n-th, n-th last of the month */
    u16 days[7];                /* by weekday, see above; all 0: any */
} GusRep;

/* GE_FORMAT: not a rule. GE_UNSUPPORTED: one with other parts, or parts in a
 * combination not understood here. Then freq is GUS_REP_NONE. */
int gus_rep_parse(const char *text, GusRep *r);
/* The rule as text; 160 bytes are enough for what people make up. Returns
 * its length as gus_fmt() does. */
u16 gus_rep_text(const GusRep *r, char *buf, u16 size);

/* Dates of a rule, one after the other. Take the fields for private. */
typedef struct GusRepIt {
    GusRep rule;
    i32 start, from;
    i32 at;                     /* period: a day, first of a week, a month */
    i32 base;                   /* day that bit 0 of mask stands for */
    u32 mask;                   /* days of the period still to be given */
    u16 given;
    u8 begun;
} GusRepIt;

/* Begins at the first date of the rule on or after `from`; start is the first
 * date of all. With a count all dates since the start have to be counted;
 * otherwise a far `from` costs nothing. */
void gus_rep_begin(GusRepIt *it, const GusRep *r, i32 start, i32 from);
/* The next date. 1: *day is it. 0: there are no more. -1: none found yet, as
 * the rule skips a long time or `from` is far: call again. A call takes about
 * 40,000 cycles at most on the 68010, so an idle slice can stop between
 * two. */
int gus_rep_next(GusRepIt *it, i32 *day);

#endif
