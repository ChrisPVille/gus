# Calendars -- .grf files with the schema `cal`

A calendar of Cal is a record file ([grf.md](grf.md)); this page says what its
fields mean. The user's own calendars are all files of this kind in the
directory for personal data (`~/gus`); `cal.grf` is made when Cal is first
used.

    %gus rec 1
    %schema cal
    %sort start
    %field start stamp:16 Starts
    %field end stamp:16 Ends
    %field repeat text Repeats
    %field skip text Except
    %field remind int Reminder
    %field private bool Private
    %field series int Series
    %field instead date Instead of
    %field title text:30 Title
    %field place text:20 Place
    %field uid text UID
    %field note memo Notes
    %title Family
    %mark F

`%title` and `%mark` are the name and the one letter that the user gave the
calendar; without them they are made from the name of the file.

| Field | Meaning |
|---|---|
| `start` | `2026-12-29 09:30`, local time; only the date: all day |
| `end` | The same. Empty: no length, or the one day. For an all-day event it is its **last** day (iCalendar has the day after). An end before the start counts as empty |
| `repeat` | How it repeats, see below; empty: it does not |
| `skip` | Dates of the rule that are left out: `2026-12-22,2027-01-05`, in any order |
| `remind` | Minutes before the start; empty: no reminder. For an all-day event before midnight of its first day, so -480 is 8:00 on that day |
| `private` | `1`: others are not to read it (CLASS:PRIVATE) |
| `series` | Id of the repeating event of which this one replaces a date |
| `instead` | That date |
| `title`, `place`, `note` | Text |
| `uid` | The UID of iCalendar. Without one the event is exported as `ID-FILE@gus` |

Times are those on the clock at the place of the user, without a zone. An
appointment at 9:00 stays at 9:00 when daylight saving time begins, and no
arithmetic with zones is needed to show a calendar.

## Repeating events

`repeat` is an RRULE of iCalendar (RFC 5545, 3.3.10) without its name:

    FREQ=WEEKLY;INTERVAL=2;BYDAY=TU,TH;UNTIL=20270331

`src/core/gusrep.c` reads it, for all modules. It understands DAILY, WEEKLY,
MONTHLY and YEARLY with INTERVAL, COUNT, UNTIL (a time in it is ignored), WKST,
BYMONTH, BYMONTHDAY (also negative), BYDAY (in months and years also `2TU`,
`-1FR`) and, in months, one BYSETPOS. Any other rule is kept as it is, and the
event is shown on its first date only.

- `start` is always the first date, whether it fits the rule or not, and COUNT
  counts it.
- A date that a month does not have (the 31st, 02-29) is left out, not moved.
- COUNT also counts the dates in `skip`.

## Exceptions

A date left out is in `skip`. A date that was changed is a record of its own:
`series` and `instead` say what it replaces, `repeat` is empty, and the
repeating event has the date in `skip`. So a program that knows nothing of
`series` shows the right events all the same. Cal deletes such records with
their series, and moves `skip` and `instead` along when the series begins on
another day.

Changing "this one and all later dates" makes two series, with nothing that
ties them: the old one gets UNTIL, the day before, in place of COUNT if it had
one, and the new one, with a UID of its own, the dates that are left of COUNT.
`skip` is divided, and what replaces a later date gets the new `series`.

## iCalendar

Export writes times without a zone ("floating"), a date in `skip` that has no
record as EXDATE and the others as VEVENT with RECURRENCE-ID. Import puts
times in UTC, and those of a zone the file describes in VTIMEZONE, into local
time; those of a zone it does not describe are taken as they are. RDATE is not
kept. Attendees and the organizer are added to the notes. An event replaces the
one with the same UID (and RECURRENCE-ID).

## Reminders

`remind` in the directory of the settings has the reminders to come, one a
line, for the session, which shows them whether Cal is used or not
(`app_remind_set()` in gusapp.h):

    29710155 cal 2026-12-29 9:30-10:00  Dentist

the minute since 1970 in local time, the module, the text. Cal writes those of
the next 31 days, at most 60, when its events have changed and once a day.
