# The files of GUS

One document for each format. The sources name these documents, and a change of a format changes its document
in the same commit. What holds for all: text where it can be text, lines that can be sorted and compared, names
that fit into 8.3, numbers in binary files big-endian. [versions.md](versions.md) has the rules for versions, titles and
character sets, and what `gus migrate` and `gus dump` do.

## Documents of the user

| File | What | Described in |
| --- | --- | --- |
| `.gw` | a text of Write, a note, a template | [gw.md](gw.md) |
| `.gs` | a deck of Show | [gs.md](gs.md) |
| `.gc` | a workbook of Calc | [gc.md](gc.md), its formulas and number formats in [formula.md](formula.md) |
| `.grf` | records: contacts, calendars, plans | [grf.md](grf.md); the fields of a calendar in [cal.md](cal.md), of a plan in [plan.md](plan.md) |
| `.gss` | a style sheet | [gss.md](gss.md) |
| a notebook | a directory of notes, and what has a meaning in them | [notes.md](notes.md) |
| `[[gus:...]]` | a link, in any of them | [links.md](links.md) |

## Beside a document

| File | What | Described in |
| --- | --- | --- |
| `.gj`, `.lk` | journal and lock, recovery, documents that were never saved | [gj.md](gj.md) |
| `.gi` | index of a record file | [gri.md](gri.md) |
| `.gk`, `.gwt` | link file of a shared document, and a first copy that is not complete | [server.md](../phase3/server.md), 5.1 |

## To and from others

| File | What | Described in |
| --- | --- | --- |
| `.gsp`, `.gsx` | a packet of changes for another machine; what both have | [gsp.md](gsp.md) |
| `.gcb` | a clip | [gcb.md](gcb.md) |
| `.rtf` | RTF, read and written | [rtf.md](rtf.md) |
| `.tex`, troff | written only | [tex.md](tex.md) |
| text, Markdown, CSV | character sets | [versions.md](versions.md), at the end |
| vCard, iCalendar | the fields that are kept | [grf.md](grf.md), [cal.md](cal.md), [plan.md](plan.md) |
| WK1, SYLK, dBase, files of `sc` | no document; the code is `src/calc/caimpwk.c`, `caexpwk.c`, `caimpdb.c` and `caimpsc.c` | |
| the link to `gusd` | frames and messages | [server.md](../phase3/server.md), section 1 |

## Made when GUS is built, or of use to it only

| File | What | Described in |
| --- | --- | --- |
| `.grc` | sources of menus, dialogs, texts and keys; also `keys.gk`, the user's own keys | [grc.md](grc.md) |
| `gus.hlp` | the help | [hlp.md](hlp.md) |
| `.gsd` | spelling dictionary | [gsd.md](gsd.md) |
| `.gth`, `.phr` | thesaurus, phrases | [gth.md](gth.md) |
| `words.gfi` | search index | [gfi.md](gfi.md) |
| the store of `gusd` | settings, users, library | [server.md](../phase3/server.md), 2.5, 4.4 and 4.8 |

## Small files in the settings directory

`~/.gus`, on DOS `GUSCFG`. All are text, a line for each entry. They are read by GUS only, and have no number of a
version unless it is shown here.

| File | A line | Code |
| --- | --- | --- |
| `gus.ini` | `key=value`. Comments (`#`) and other lines are kept | `src/app/appset.c` |
| `recent` | a path, and after tabs its title and a module: [versions.md](versions.md) | `src/app/apprec.c` |
| `remind` | minute since 1970 in local time, module, text | `src/app/appremind.c` |
| `agenda` | day since 1970, module, number of the entry, text. Desk shows them | `src/app/appremind.c` |
| `term.ini` | the connections of Term: `[NAME]`, then `line=`, `speed=`, `form=`, `flow=` and others | `src/term/tmconn.c` |
| `servers` | the workgroup servers: name, address, user, number of the store, with tabs between | `src/doc/docrem.c` |
| `personal.dic`, `personal.phr` | the user's own words, and phrases for the style checker ([gth.md](gth.md)) | `src/spell/gusspell.c`, `src/write/wrstyle.c` |
| `macros/NAME.gm` | a command with its arguments; `type "text"` and `key NAME` | `src/tui/tui_macro.c` |
| `stats.txt` | usage statistics, `%gus stats 1` | `src/admin/adstat.c` |
| `presenting` | what the second terminal of a presenter shows, `%gus presenting 1`. Not on DOS | `src/show/shnotes.c` |

The list of a notebook, `.index` (DOS `INDEX.DAT`, `%gus notes-index 2`), is a cache: GUS makes it again. Its lines are
described in `src/notes/ntindex.c`.
