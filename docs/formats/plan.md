# Plans: `.grf` files with the schema `plan`

A plan is a [record file](grf.md) with `%schema plan`. One file has all tasks
of a person; the lists (Home, Office) are names in it. The user's own plan is
`plan.grf` in the directory for personal data. `src/plan` reads and writes it.

    %gus rec 1
    %schema plan
    %sort pos
    %field pos text:10 Position
    ...
    %next 4
    %rev 7
    @1	0000065536		Paint the fence	doing	high	2026-12-28	2027-01-08	Home
    @2	0000131072	1	Buy paint	done	normal		2026-12-28	Home

## Fields

New fields are only ever added at the end. A file may have others too, and
another order: they are found by name. A field that is missing counts as empty.

| Field | Type | Meaning |
|---|---|---|
| `pos` | text | Place in the outline: a number, 1 to 2,000,000,000, always with ten digits. The file is sorted by it as text, so that it opens without sorting. New files leave gaps of 65,536, imported tasks 4,096; when a gap is used up the neighbours get new numbers |
| `level` | int | Depth in the outline, empty for 0. A task belongs to the nearest task before it with a smaller level |
| `title` | text | |
| `status` | choice | `todo`, `doing`, `waiting`, `done`. Empty counts as `todo` |
| `prio` | choice | `high`, `normal`, `low`. Empty counts as `normal` |
| `start`, `due` | date | First and last day |
| `list` | text | Name of the list. No comma |
| `tags` | tags | |
| `repeat` | choice | `daily`, `weekdays` (Monday to Friday), `weekly`, `monthly`, `yearly`. Empty: once |
| `every` | int | Every how many days, weeks, months or years; empty for 1. Not used with `weekdays` |
| `until` | date | Last day of a repeating task |
| `remind` | stamp | When the user is reminded, local time |
| `after` | tags | Ids of the tasks that must be done before this one |
| `done` | date | Day on which it was done, for a repeating task the last time |
| `anchor` | date | Day the repeating series began with |
| `since` | stamp | The clock of the time log runs since then |
| `log` | memo | Time spent: lines `2026-12-29 45 What was done`, the minutes in the middle, the text may be missing. Other lines are ignored and kept |
| `source` | text | What the task is about: a path, a [link](links.md), or any text |
| `note` | memo | |

### Repeating tasks

A repeating task is one record. When it is done, `due` becomes the next day of
the series that is later than the old `due` and not before today, `start` and
`remind` move by as many days, its subtasks are to be done again too, and the
status is `todo` again. If that day is
after `until`, the task is done for good.

The days of the series are counted from `anchor`, not from the last `due`: a
monthly series that begins on the 31st gives the last day of shorter months and
the 31st again after them. A yearly one of 29 February gives the 28th in other
years.

## iCalendar

Tasks are VTODO components (RFC 5545), in UTF-8. A character that GUS has not
becomes a tag like `{u+0159}`.

| Plan | Written as | Also read |
|---|---|---|
| id | `UID:ID-HASH@plan.gus` | Any UID; the task gets an id of its own |
| `title` | `SUMMARY` | |
| `status` | `STATUS`: NEEDS-ACTION, IN-PROCESS, COMPLETED; `waiting` is IN-PROCESS with `X-GUS-STATUS:WAITING` | CANCELLED is `done` |
| `prio` | `PRIORITY` 1 for high, 9 for low | 1 to 4 high, 6 to 9 low |
| `start`, `due` | `DTSTART`, `DUE` as dates | With a time: the day. UTC is turned into local time; a TZID is ignored, the time counts as local |
| `list` | `X-GUS-LIST` | `X-WR-CALNAME` for tasks without one |
| `tags` | `CATEGORIES` | |
| `repeat`, `every`, `until` | `RRULE` | COUNT becomes a date. A rule that Plan does not know goes to the notes |
| `remind` | `VALARM` with a time | The first alarm, also one relative to the due date |
| `done` | `COMPLETED`, at noon UTC | |
| `level` | `RELATED-TO`, the UID of the parent | Parents may come after their subtasks |
| `after` | `RELATED-TO;RELTYPE=DEPENDS-ON` | `FINISHTOSTART` |
| `source` | `X-GUS-SOURCE` | `URL` |
| `note` | `DESCRIPTION` | |

A series on the 29th to 31st is written as
`BYMONTHDAY=28,29,30,31;BYSETPOS=-1`, which means the same to other programs.
The time log is not written. A line longer than about 3,900 bytes ends the
import (GE_TOOBIG); one Undo takes back what came before it.

## CSV

The table of [record files](grf.md): the first line has the labels of the
fields, and names or labels are read. All fields are written. Tasks that are
read get new ids and places behind the others, in the order of the table; `pos`
and `after`, which mean nothing in another plan, are not taken over. iCalendar
keeps the dependencies. The time log is a table
of its own: Date, List, Task, Minutes, What.
