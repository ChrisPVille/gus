# Calendars: `.grf` files with the schema `cal`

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
    %field zone text Time zone
    %field people memo Attendees
    %field organizer text Organizer
    %field seq int Version
    %field stamp text Sent
    %title Family
    %mark F

`%title` and `%mark` are the name and the one letter that the user gave the
calendar; without them they are made from the name of the file. `%holidays 1`
marks a calendar of holidays: its all-day events are days without work, and Cal
does not change them while the mark is there. `zone` and the fields after it came
later than the others; older files lack them.

| Field | Meaning |
|---|---|
| `start` | `2026-12-29 09:30`, local time or that of `zone`; only the date: all day |
| `end` | The same. Empty: no length, or the one day. For an all-day event it is its **last** day (iCalendar has the day after). An end before the start counts as empty |
| `repeat` | How it repeats, see below; empty: it does not |
| `skip` | Dates of the rule that are left out: `2026-12-22,2027-01-05`, in any order |
| `remind` | Minutes before the start; empty: no reminder. For an all-day event before midnight of its first day, so -480 is 8:00 on that day |
| `private` | `1`: others are not to read it (CLASS:PRIVATE) |
| `series` | Id of the repeating event of which this one replaces a date |
| `instead` | That date |
| `title`, `place`, `note` | Text |
| `uid` | The UID of iCalendar. Without one the event is exported as `ID-FILE@gus`; that is written down when an invitation is made |
| `zone` | The zone of `start` and `end`: its name, a blank and its rule, `Europe/Berlin CET-1CEST,M3.5.0,M10.5.0/3`. Empty: the clock of the user, wherever he is |
| `people` | Who takes part, a line for each: `?`, `+`, `-` or `~` (not answered, yes, no, maybe), a blank, and `Ada Lovelace <ada@example.org>`, or only an address or a name |
| `organizer` | Who invites, without the sign |
| `seq` | SEQUENCE of iCalendar; empty for 0 |
| `stamp` | Of an event that came with attendees or an organizer: its DTSTAMP, `20261229T100000Z` |

Without `zone`, times are those on the clock at the place of the user. An
appointment at 9:00 stays at 9:00 when daylight saving time begins, and no
arithmetic with zones is needed to show it.

## Zones

The rule in `zone` is that of the variable TZ in POSIX. It says what holds from
now on, and lets a calendar be read where there is no database of zones, as on
DOS. Where there is one (`TZDIR`, or `/usr/share/zoneinfo` on Unix; TZif, RFC
8536) the file of the name is read too, and counts more: it knows the changes of
the past. `src/cal/clzone.c` has its own reader. The database is not part of GUS.

The zone of the user is the setting `cal.zone`, written in the same way. Without
it, it is that of the system; on DOS there is none then, and times of all zones
are shown as they are written. A time that is left out in spring is counted from
the offset before the change; of a time that comes twice in autumn the first one
is meant (RFC 5545).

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

Export writes the times of an event without `zone` as "floating", the others with
TZID and a VTIMEZONE made from the rule. A date in `skip` that has no record is
EXDATE, the others are VEVENT with RECURRENCE-ID. Import keeps the zone of an
event if the database or the VTIMEZONE of the file says what it is; times in UTC
become local time, and those of a zone that nothing describes are taken as they
are. RDATE is not kept. An event replaces the one with the same UID (and
RECURRENCE-ID), or cancels it, unless it is older: its SEQUENCE is lower, or the
same with an earlier DTSTAMP. Then it is left out, and the user is told. Nothing
is kept of an event that was cancelled, so its old invitation, imported again,
brings it back. Changes of the user's own raise `seq` only if he is the organizer.

`people` and `organizer` are ATTENDEE (PARTSTAT, CN) and ORGANIZER. An invitation
is a file with METHOD:REQUEST (RFC 5546) and one event. A file with METHOD:REPLY
changes only the answers in `people` of the event with its UID. Cal does not
write replies and sends nothing: that will be Post's work.

## Reminders

`remind` in the directory of the settings has the reminders to come, one a
line, for the session, which shows them whether Cal is used or not
(`app_remind_set()` in gusapp.h):

    29710155 cal 2026-12-29 9:30-10:00  Dentist

the minute since 1970 by the clock of the system, whatever `cal.zone` says, the
module, the text. Cal writes those of the next 31 days, at most 60, when its
events have changed and once a day.
