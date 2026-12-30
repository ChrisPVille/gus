# Notes: directories and conventions

A note is a document of Write ([gw.md](gw.md)); a notebook is a directory below
`notes` in the user's data. The title is the first paragraph. What follows is text
in such documents, so that Write and other programs can work with it.

| Directory | |
|---|---|
| `template` | templates. Made when one is first used, with `meeting.gw`, `journal.gw` and `project.gw` |
| `meetings` | notes of meetings, made from events |
| `days2026` | the journal of a year, a page a day: `20261229.gw` |

## Checklists

A paragraph that begins with `[ ] ` or `[x] ` has a box. If it has a link
([links.md](links.md)) to a task of the user's own plan, both are in step:

    [ ] Call the printer [[gus:plan.grf#17|task]]

Ticking the box marks the task. If they differ, the task counts: when the note is
shown the box is made to agree, and a published page shows the state of the task. Up
to 60 such boxes of a note are looked at.

## Templates

`{title}`, `{date}`, `{time}`, `{place}`, `{people}`, `{agenda}`, `{link}` and
`{user}` are replaced; styles and marks around them stay. A paragraph with
`{people}` or `{agenda}` is repeated for each line of it, and one in which nothing
was filled in is left out. So is a comma and blank in front of a name that stands
for nothing, as in `{date}, {time}, {place}`. If the first paragraph has no such name, it is the name
of the template, and the note gets the title that was typed. Other words in braces
stay as they are.

## Published notebooks

`gus notes --publish DIR` writes HTML 4.01 in ASCII: `index.html`, a page for each
note, named like its file, and in `files` copies of the documents that notes link
to; the second one of the same name is `report-2.gw`. Files that cannot be copied
(too many, or a path with more than 199 characters) have only the text of the link
on the pages, and GUS says how many there are. Calendars, address books and plans are never copied. (`.htm` on DOS.)
