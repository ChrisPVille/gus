# Gate G2: report

The gate asks that one user does a week of normal work on a CMMC-68 and another on a PC, and that four users share one CMMC-68 inside 64 MB. This is what `make gate-g2` found. The tables below the line "Results" are written by `tests/gate/g2.sh BUILDDIR --report`.

The results are for commit 922b10e (0.2.0-alpha1), made on 30 December 2026 with the CMMC-68's kernel of that day (see "Response"). All 53 legs passed in one run, 681 s at 16 legs at a time. The runs before it were on 9ff65af, 3890fee, f4cb241 and 8ff5b39; what they found is under "Defects". Nothing here comes from hardware: the CMMC-68 is the emulator, DOS is emu2.

**Verdict: all legs of G2 pass. Not all response times are inside their budgets**, and the gate reports those without failing: typing while three others type (over at full speed, and by a little at 5 characters a second), the start of the program just after the boot, a menu while others type, opening the week's report, and printing a page of it. Every Phase 2 requirement that is built has a step in this gate; none is "not exercised".

| Leg | Verdict | Run time |
| --- | --- | --- |
| week, host | passed, no step failed | 322 s |
| week, cmmc | passed, no step failed | 118 s |
| week, dos | passed, no step failed; what is only in the full edition is skipped | 681 s |
| users | passed; typing over the budget | 72 s |
| power, cmmc and dos | passed, no check failed; 2 legs each | the longest 217 s and 409 s |
| vignettes, host, cmmc and dos | passed; 15 legs each | the longest 213 s, 40 s and 181 s |

The legs run side by side, so the whole gate takes as long as the DOS week.

## What the gate does

`tests/gate/g2.sh BUILDDIR` runs these legs; `--target`, `--day` and `--step` choose a part. The state after each day is kept, so a day can be run alone. On the CMMC-68 the kept disk holds the program too: after a change of the program run the week from Monday.

| Leg | What |
| --- | --- |
| host, cmmc, dos | One user, five days, each a session of its own that goes on with yesterday's files. All is done by keystrokes, and checked on the screen and in the files. Wednesday is on an xterm on host and CMMC-68, the other days on a VT100. Power fails on Tuesday (while typing) and on Thursday (in the background rewrite after a save) |
| users | Four users on one CMMC-68 with 64 MB: Write and Calc on the two serial lines, Plan and Notes on ptys under a helper in the guest (`g2pty.c`). Then a second session on an open document, and a full disk |
| vignettes | 15 short pieces of work with the features the week does not need, each from an empty home with its own files, on host, CMMC-68 and DOS (`g2vig.py`, `g2viga.py` to `g2vigf.py`). See "Vignettes" |
| power | The machine stops between "Saved" and the finished file, at four places, and 0, 1 and 5 s after more was typed |

Time is that of the emulated machine. DOS runs under emu2 in real time. The report the user writes has 6 pages in print, not the 10 of the plan.

## Vignettes

A vignette is what a user does in a quarter of an hour: the club secretary puts the address book in order, a book about pumps is written and printed. The way is through menus, dialogs and files, as the help describes it, and the results are checked on the screen, in the files and in the printed pages. `make gate-g2 ARGS="--vignette 4 --target host"` runs one, `--vignette 0` all.

Vignettes 14 and 15 check every function of Calc: a sheet of 1,419 formulas over all 191 functions is opened, calculated, saved, and compared with results that were not computed by GUS; once with the FPU card and once with `fpu=off`. On DOS it is 1,021 formulas over the 127 functions of that edition.

Each has its own home and its own machine, so they run side by side; `G2_JOBS` is how many legs of the gate run at a time (default: half of the processors). The week of each target, the four users and the power cuts of each program and target are such legs, too. The five days of a week stay one after the other, because each goes on with the files of the day before.

| Vignettes 1 to 13 on f4cb241 with the changes of 8ff5b39, wall time | One at a time | Side by side (16) |
| --- | --- | --- |
| host | 1060 s | 216 s |
| cmmc | 274 s | 42 s |
| dos | 1160 s | 180 s |

Both ways every step has the same verdict on each target. In the last run the 15 vignettes were 1,083 s of work on the host, 309 s on the CMMC-68 and 1,188 s on DOS.

## Defects

### Of the first run (9ff65af)

| Id | What it was | Now | Seen by |
| --- | --- | --- | --- |
| G2-1 | Keys typed while "Saving" shows were dropped | fixed, verified | Thursday, "a number typed while the workbook is being saved", all targets |
| G2-2 | DOS: a cut before the rename left no document under its name | fixed, verified | power, dos |
| G2-3 | The viewer showed the old text without a word | fixed, verified | power, both |
| G2-4 | Room for the journal, not for the file: no message | fixed, verified | users: "The disk is full: big.gw not written" |
| G2-5 | Typing with four users over 100 ms | **open**; better again with the kernel of 30 December, see "Response" | users |
| G2-6 | Start over 1.5 s | **open** after the boot: 3.1 s (was 7.5 s). Again: 1.3 s (was 5.8 s), inside | the week, cmmc |
| G2-7 | Nothing said after a cut | fixed, verified | power, both |
| G2-8 | The file stayed old if the document was not opened | fixed, verified | power: "GUS idles a minute and is left": current |
| G2-9 | The box about a full disk took keys and did not name the cause | cause named: verified. That no key is lost: by unit test only (t_docmend) | users |
| G2-10 | An export was not flushed to the disk | fixed, verified for Write | Thursday: the file exported before the cut is whole. The web pages of Notes (ntpub.c) are still closed without a flush |
| G2-11 | A pasted last list item lost its bullet | fixed, verified | Tuesday, the step no longer has to mend it |
| G2-12 | Layout Chart chosen after Enter gave a bullet | fixed, verified by hand on the host | not a step of the gate |
| G2-13 | A rejected letter in the file manager started the wait anew | fixed, by reading the code | not a step of the gate |
| G2-14 | Ctrl+W in an earlier version: message without a name | fixed, verified by hand on the host: it names the version and offers to restore it or save it as a file | not a step of the gate |

### Of this run

None: no step failed. The run before it, on 8ff5b39, failed in vignette 10 on the host: a web page of the notebook had a link to a file that was not there. That is the row of the next table about linked files that were not copied.

### Of the last round

Found by the vignettes, by the run on 8ff5b39 and by reading; all are fixed in 922b10e, most with a unit test.

| What the user saw | Where |
| --- | --- |
| The menus Contact and Chart had the letter C, but Alt+C is Settings; Event had the same letter as View. Contact is now Alt+N, Chart Alt+T, Task Alt+K (T went to Chart) and Event Alt+N; the resource compiler refuses such a clash from now on | src/res/*.grc, tools/grc.py |
| Calc: dates from a CSV or dBase file, typed or pasted did not fit in the column | src/calc/cacsv.c, caedit.c, caimpdb.c |
| "1 files", "1 events" in about 60 messages: they have a singular now | src/core/guscore.c, src/res/*.grc |
| Saving a document that is open in another session did not say who has it; now with name, machine and time (Write, Calc, Cards, Cal, Plan) | src/app/appdoc.c |
| Mail Merge: the number of records did not follow the choice of source and filter | src/write/wrmui.c, wrmdata.c |
| Calc: the history of a cell had the login name, not the name in the settings | src/doc/gusdoc.c, src/os/os_unix.c |
| New from Template did nothing at the Desk before Write had been used | src/desk/dkmain.c |
| The agenda in the home window went by the zone of the machine, not by that of Cal | src/desk/dkhome.c, src/cal/clzone.c |
| Headers and footers were not in the font of the text | src/edit/gsssheet.c |
| Meeting notes: a stray comma where the place or the time was empty | src/notes/nttmpl.c |
| Spelling marks in `@object` lines | src/write/wrspell.c |
| Preview: the bar of a changed line stood on the blank row below it, too | src/print/pr_cells.c |
| Messages with a long path lost the name of the file | src/app/appdoc.c |
| Notes as web pages: linked files were not copied from a deep directory, since a checksum made for titles read only the first 64 characters of the path | src/notes/ntpub.c |
| The same: of two linked files with one name the second overwrote the first; it is `report-2.gw` now | src/notes/ntpub.c |
| The same: a file that could not be copied had a dead link, and nobody was told | src/notes/ntpub.c |
| Desk, a packet for another machine: too many documents, or paths too long, were left out silently. It refuses now | src/desk/dkpack.c |

### Of the vignettes before that

All are fixed, with a unit test where the fix is in the program.

| What the user saw | Where |
| --- | --- |
| Calc: Export could not write 1-2-3, SYLK or dBase files; with one of them chosen it wrote CSV | src/res/calc.grc |
| Calc: notes on cells were signed with the login name, not the name in the settings | src/calc/carule.c |
| Write: a new document from a template kept "[Your name]" | src/write/wrtmpl.c, src/res/tmpl |
| Help of Cards: Show Category was said to show groups, too | src/res/help/cards.txt |
| Show: Markdown lists indented by four came one level too deep; the second column of a slide began a line lower | src/text/txmd.c, src/show/shcell.c |
| Cal: with a time zone chosen, today, free time and reminders still went by the zone of the machine; "new york" was not found; the answer to an invitation was looked for in the first calendar only | src/cal |
| Cards: History found no documents unless home.dir was set | src/cards/cdhist.c |
| Notes: Enter right after typed letters opened the wrong note; empty bullets and the title of the template stayed in notes from templates; a new note did not show what was typed while the outline was on | src/notes |
| Desk: Address Book was not available before Cards had been used; messages of tar and gzip went over the screen; Compare showed an unchanged line as changed; the text of History Settings was cut | src/desk, src/res/deskx.grc |
| Sync: a packet back under another name made copies of all documents; names from DOS came in capitals; a machine without a host name sent packets that could not be answered | src/sync, src/os/os_unix.c |
| DOS: versions and locks were by "user" | src/os/os_dos.c |
| Write and Calc: Versions showed 64 KB whatever History Settings said | src/write/wrhist.c, src/calc/cadoc.c |
| gus admin stats counted itself as a session; a long path was cut in the message that a file cannot be opened | src/admin/adstat.c, src/tui/tui_file.c |

### Of the second run (3890fee)

All came with the feature wave (3890fee) and were fixed in f7f9c5d.

| Id | What the user saw | Cause |
| --- | --- | --- |
| G2-15 | With a new, unnamed document open in which something was typed, every saved document kept its "+" for 30 s on DOS and over a minute on the CMMC-68. The save was safe in the journal, but the file on the disk was the old one for that time | Saving waits for a pause in all documents; one without a name never reported a pause (`doc_tick`). The gate had passed this. It now fails if a file takes 25 s |
| G2-16 | Export of a 20 KB document with a table as text: 17 to 22 s on the CMMC-68, was 2 s. Now 3 to 4 s | The search for fields asked for each character (`resolve_all`) |
| G2-17 | The first PDF after opening: 34 s, was 14 s. Then 25 s right after opening, 18 s in the week | The print job shared idle time with work nobody waits for. Warming the program and counting pages now wait for it |
| G2-18 | DOS: the help told of Tasks and Birthdays in Cal, which the DOS edition does not have | Help topics not marked `@full` |

## What the second run changed in the gate

The coordinator's run on 3890fee had 32 failed steps: host 5, CMMC-68 5, DOS 22. All were expectations of the gate that the wave had made stale; none was a fault of the program. The defects above were found in the measured times, not by failed steps.

| Expectation of the gate | Now | Why |
| --- | --- | --- |
| A table is typed as one style with Tab as separator | Insert Table, then Tab from cell to cell | WR-15: Tab goes to the next cell. The old way gave a wrong table. On DOS, where the gate sets styles by the command palette, setting style p inside a table row then opened the box "Cannot para.style p: that is not possible here" (styles_fit in src/edit/edtext.c; the same refusal is a status line message from a key, on every target); the gate never closed it, so nothing of the report was saved and nearly all other failures followed |
| DOS prints Cal and Plan | only Cards | CL-7 and PL-12 are "Full" in the catalogue |
| DOS exports Plan as iCalendar and prints it from the shell | skipped with the reason | PL-8 and PL-12 are "Full" |
| DOS shows a birthday from Cards in Cal | a note in its place | CD-9 is "Full" |
| (none) | a file must be complete 25 s after its save | G2-15 |
| The kept DOS day brings its old program | the program of the build is put in | a day run alone tested the wrong program |
| The audit counted DOS for requirements DOS does not have | not any more | |

No limit was raised. Files of the release before the wave were opened and exported with this one: all table rows are there, and the .gw output is the same byte for byte.

## Response

CMMC-68, times of the emulated machine. The kernel of the CMMC-68 was improved by its own project on 30 December (commits 0f037d49f5b4, e5cb7698e396 and 1a64690ab17c of its sources):

- a byte to a terminal costs 493 cycles in place of 5,269 (output processing off, as GUS has it)
- the page daemon stops the machine for 60 to 140 ms at most, not 1.1 s
- disks, tapes and terminals no longer feed the entropy pool: the stirs of 36 ms every dozen transfers and the stall of 320 ms once a minute are gone

### Four users

Two runs on the final kernel, on the same program but for the last round of small faults: 922b10e (build/v2) and 8ff5b39 (build/m). The column "Before" has the run on f4cb241 with the old kernel; rows with * were not kept from that run and are from the one before it (3890fee with corrections). The budget is 100 ms for 95% of the keys.

| Typing, ms | Before: median, 95% | 922b10e: median, 95%, longest | 8ff5b39: median, 95%, longest | At 95% |
| --- | --- | --- | --- | --- |
| Write, all four at full speed (11 characters a second) | 397, 1,125 | 170, 664, 1,148 | 79, 443, 853 | **over**: 443 to 664 |
| Write, all four at 5 characters a second | 25, 126 | 21, 121, 389 | 28, 130, 439 | **over** by a little: 121 to 130 |
| Write, with Plan and Notes typing | 56, 602 * | 55, 404, 623 | 50, 539, 853 | **over**: 404 to 539 |
| Write, all four typing, Calc without a pause | 1,700, - | 576, 1,215, 1,831 | 784, 2,485, 2,839 | **over**: 1,215 to 2,485 |
| Calc, without a pause | 1,800, 5,500; 5,158, 6,444 * | 516, 1,833, 2,445 | 289, 1,192, 1,685 | **over**: 1,192 to 1,833 |
| Plan, all four typing | 11, 110 * | 13, 105, 171 | 11, 114, 235 | **over** by a little: 105 to 114 |
| Notes, all four typing | 8, 63 * | 10, 74, 141 | 8, 49, 143 | inside |
| Calc, a cell every 4 s | 23, 66 | 20, 73, 90 | 24, 84, 155 | inside |
| Write, three sessions idle for minutes | 19, 36 * | 19, 33, 68 | 19, 30, 54 | inside |
| Write, the others at rest | 19, 38 | 19, 35, 61 | 19, 35, 68 | inside; over the 25 ms for one user |
| A menu in Write while the others type: median, longest | 958, 1,869 | 430, 785 | 322, 344 | **over** 150 ms, which is the budget for one user |

**These times vary from run to run**, by half and more: when the processor is full, a small shift changes much. With the new kernel typing in Write with all four at full speed is two to five times faster at the median, and about twice as fast at 95%; the menu is two to three times faster. At 5 characters a second, and with only Plan and Notes typing, the change is not larger than that variation: three runs on 3890fee had 131 to 317 ms at 95% at 5 characters a second.

**Why four users at full speed stay over.** The processor is full. In 922b10e, while they typed, Write took 49 s of processor time, Plan 34, Notes 29, Calc 11, the threads of the system 20 and the two helpers of the gate 27, of 171 s in all. DR-19 is in force: background work waits for a pause, and keys typed ahead are shown together.

What is left in the system is the journal: an `fsync` of a small journal costs about 1.04 M cycles, 0.13 s, and that is inherent in the file system (two writes of 8 KB to the disk). Writing the journal in place, into a file that has its full length already and is opened `O_DSYNC`, would halve it (0.50 to 0.53 M). Not done; a candidate for after the alpha that the owner has not decided on (docs/TODO.md).

### The other times

The largest value of the week counts; "Now" is the run on 922b10e.

| What | Budget | 9ff65af | f4cb241 | Now | |
| --- | --- | --- | --- | --- | --- |
| Start to the first screen, just after the boot | 1.5 s | 7.5 s | 3.5 s | 3.1 s | **over** |
| Start again, program in memory | 1.5 s | 5.8 s | 1.7 s | 1.3 s | inside |
| A menu, bytes (File menu of gate G1) | 600 | 636 | 588 | 588 | inside |
| A menu, bytes (as the users leg counts) | 600 | - | 629 | 629 | **over** |
| Private memory of a user | 3.5 MB | 2.62 MB | 0.40 MB | 0.40 MB | inside |
| Four users, with the kernel | 64 MB | 18.3 MB | 10.1 MB, no swap | 10.2 MB, no swap | inside |
| PDF of the report, 6 pages | 2 s a page | 2.7 s | 3.1 s | 2.9 s | **over** |
| PostScript of the report | 2 s a page | 2.3 s | 2.3 s | 2.1 s | **over** |
| Open report.gw, 20 KB | 1 s for 100 KB | 2.1 s | 2.2 s | 2.1 s | **over** |

**Menu**: about 37 bytes an item. The File menu of Write is shorter since some items moved to File, Document.

### Gate G1 rows

Two runs on the final kernel; f4cb241 had the old one.

| Row, cycles | Budget | f4cb241 | 922b10e | 8ff5b39 | |
| --- | --- | --- | --- | --- | --- |
| The report as PostScript, a page | 16 M | 9.6 M | 9.2 M | 9.6 M | inside |
| The report as PDF, a page | 16 M | 11.6 M | 11.6 M | 11.2 M | inside |
| The report as PCL, a page | 16 M | 9.6 M | 9.6 M | 9.2 M | inside |
| A character at the end of a line | 0.2 M | 0.116 M | 0.114 M; mean 0.122 M, worst batch 0.170 M | 0.113 M; mean 0.123 M, worst 0.169 M | inside |
| A character in the first of 4 lines | 0.2 M | 0.168 M; mean 0.178 M, 2 of 10 batches over | 0.166 M; mean 0.179 M, 2 of 10 over, worst 0.230 M | 0.171 M; mean 0.180 M, 3 of 10 over, worst 0.215 M | inside on average; the gate marks the second run **over** for its 3 batches |
| The File menu | 1.2 M | 0.82 M; mean 0.96 M | 0.90 M; mean 0.89 M, worst 0.95 M | 0.85 M; mean 0.87 M, worst 0.97 M | inside |
| The File menu, bytes | 600 | 588 | 588 | 588 | inside |
| Open 100 KB | 8 M | 8.79 M | 8.90 M | 8.77 M | **over** |
| The same, memory not resident | none | 10.0 M | 9.60 M | 9.71 M | |
| Find at the end of 250 KB | 12 M | 10.4 M | 10.4 M | 10.5 M | inside |

The File menu no longer has a slow batch: on f4cb241 one of seven took 1.79 M. Opening is no faster with the new kernel.

DOS: GUS.EXE keeps 204,450 bytes resident of 208,896. In the week at least 329,712 bytes of conventional memory are free under emu2 with the program loaded (345,808 at 9ff65af). Exports in the queue take 8.5 s under emu2 because emu2 sleeps 10 ms at each look at the keyboard; the program works for 0.2 to 0.4 s of it. The times on DOS say nothing about a PC.

## Not exercised

- On DOS what is only in the full edition; the list is under "Vignettes: steps".
- Real DOS and real hardware. emu2 ignores "commit file", so the DOS power cuts are kinder than a real disk; no write cache of a disk is part of any cut.
- DOS keys that emu2 cannot send: Alt with a digit or a shifted sign, and Home (the command palette did them).
- On DOS: the presenter view on a second terminal, and Run Command.
- Opening read-only in the power window on the CMMC-68: the only user there is root.
- A stale lock on Unix: there the lock ends with its session. On DOS it is taken over (vignette 5).
- A real print spooler: two scripts stand for `lpq` and `lprm`; the CMMC-68 system has none.
- A real Epson printer: the data for FX and LQ are read back by `tests/print/escp.py`.
- In the power leg only Write and Calc. Cards, Cal, Plan, Show and Notes have no cuts of their own.
- Four serial lines: two users are on ptys.
- A clip copied in another session (DK-8), and the two cases in which Desk refuses to make a packet (no unit test either).
- Time zones by name on the CMMC-68: its image has no time zone database, so Cal offers only offsets from UTC there. For vignette 8 the gate brings the files of four zones along (`TZDIR`).

## Results

### The week: steps passed / failed / not exercised

| Target | Monday | Tuesday | Wednesday | Thursday | Friday | Run time |
| --- | --- | --- | --- | --- | --- | --- |
| host | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 16 / 0 / 0 | 29 / 0 / 1 | 5 min |
| cmmc | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 16 / 0 / 0 | 28 / 0 / 2 | 2 min |
| dos | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 15 / 0 / 1 | 22 / 0 / 5 | 11 min |

Not exercised:

- host, the disk is full when saving: emu2 and the host have no small disk; done on the CMMC-68, users leg
- cmmc, a second session opens a document that is open: on the CMMC-68 by the users leg; DOS runs one program
- cmmc, the disk is full when saving: in the users leg, on a file system of 100 KB
- dos, Write: a list sorted by a command: DOS has no Filter Through
- dos, Show: a chart taken from the sheet: Show on DOS has no links to a workbook; the static chart is on the slide The Budget
- dos, a second session opens a document that is open: on the CMMC-68 by the users leg; DOS runs one program
- dos, the disk is full when saving: emu2 and the host have no small disk; done on the CMMC-68, users leg
- dos, shell: the tasks of the board: the DOS edition does not print Cal and Plan (CL-7, PL-12 are Full)
- dos, shell: tasks as iCalendar: the DOS edition has no iCalendar in Plan (PL-8 is Full)

### Vignettes: steps passed / failed / not exercised, and seconds

| No | Vignette | host | cmmc | dos | Rows |
| --- | --- | --- | --- | --- | --- |
| 1 | The club secretary puts the address book in order | 14 / 0 / 0, 43 s | 14 / 0 / 0, 14 s | 7 / 0 / 4, 51 s | CD-1 CD-2 CD-4 CD-5 CD-6 CD-7 CD-8 CD-12 LT-11 PR-12 |
| 2 | A letter to all members, from a template | 12 / 0 / 0, 70 s | 12 / 0 / 0, 17 s | 2 / 0 / 6, 26 s | PR-12 WR-19 WR-26 WR-27 WR-28 WR-32 |
| 3 | The bookkeeper's workbook | 15 / 0 / 0, 72 s | 15 / 0 / 0, 17 s | 14 / 0 / 1, 159 s | CA-2 CA-5 CA-6 CA-7 CA-8 CA-10 CA-12 CA-14 CA-15 CA-16 CA-17 CA-18 PR-14 |
| 4 | A forecast for next year | 18 / 0 / 0, 58 s | 18 / 0 / 0, 15 s | 6 / 0 / 6, 33 s | CA-3 CA-10 CA-19 CA-20 CA-21 CA-23 CA-24 CA-25 CA-26 CA-27 TK-12 |
| 5 | Two at the same workbook | 6 / 0 / 1, 23 s | 6 / 0 / 1, 13 s | 4 / 0 / 2, 28 s | CA-11 DK-9 DK-12 |
| 6 | A book about pumps | 12 / 0 / 0, 58 s | 12 / 0 / 0, 19 s | 7 / 0 / 3, 71 s | PR-11 PR-13 PR-15 PR-16 PR-17 PR-18 PR-19 PR-20 WR-16 WR-17 WR-18 WR-23 WR-29 WR-30 WR-31 WR-33 |
| 7 | A talk | 13 / 0 / 0, 62 s | 13 / 0 / 0, 13 s | 10 / 0 / 2, 83 s | SH-5 SH-6 SH-7 SH-8 SH-9 |
| 8 | The office calendar | 18 / 0 / 0, 213 s | 18 / 0 / 0, 37 s | 8 / 0 / 6, 181 s | CD-11 CL-3 CL-5 CL-7 CL-10 CL-11 CL-14 CL-15 |
| 9 | A fence is built: a project in Plan | 18 / 0 / 0, 120 s | 18 / 0 / 0, 26 s | 12 / 0 / 3, 180 s | DK-10 NT-12 PL-1 PL-2 PL-4 PL-5 PL-6 PL-7 PL-9 PL-11 PL-12 PL-13 |
| 10 | The notebook of the station | 16 / 0 / 0, 124 s | 16 / 0 / 0, 40 s | 8 / 0 / 4, 93 s | DK-8 NT-3 NT-4 NT-6 NT-7 NT-8 NT-10 NT-13 |
| 11 | Two machines: the office and the laptop at home | 12 / 0 / 1, 93 s | 12 / 0 / 1, 38 s | 10 / 0 / 2, 89 s | DK-16 LT-9 LT-10 LT-11 SY-8 |
| 12 | The club rules and their history | 8 / 0 / 0, 80 s | 8 / 0 / 0, 19 s | 6 / 0 / 2, 134 s | DK-11 DK-15 SY-6 SY-19 WR-12 |
| 13 | The administrator of the club's computer | 11 / 0 / 0, 47 s | 11 / 0 / 0, 22 s | 4 / 0 / 5, 27 s | AD-3 AD-7 AD-8 DK-17 LT-15 TK-15 |
| 14 | The bookkeeper checks the function sheet | 2 / 0 / 0, 10 s | 2 / 0 / 0, 9 s | 2 / 0 / 0, 15 s | CA-3 |
| 15 | The function sheet without the arithmetic card | 2 / 0 / 0, 10 s | 2 / 0 / 0, 9 s | 2 / 0 / 0, 15 s | CA-3 |

Not exercised:

- 1, somebody is there twice (dos): finding duplicates (Full: not in the DOS edition)
- 1, a group: the committee (dos): groups (Full: not in the DOS edition)
- 1, the suppliers are looked up, too, as a shared book (dos): attendees, where contacts are asked for, take groups (Full: not in the DOS edition)
- 1, a member is called with the modem (dos): dialling (Full: not in the DOS edition)
- 2, the letterhead becomes a template of their own (dos): templates of one's own (Full: not in the DOS edition)
- 2, the merge fields (dos): mail merge (Full: not in the DOS edition)
- 2, a table that follows the accounts (dos): linked tables and charts (Full: not in the DOS edition)
- 2, a better word, and shorter phrases (dos): thesaurus and style checker (Full: not in the DOS edition)
- 2, the letters for Ashford, and envelopes for all (dos): mail merge (Full: not in the DOS edition)
- 2, for others: RTF, LaTeX and troff, and RTF back (dos): RTF, LaTeX and troff (Full: not in the DOS edition)
- 3, who changed that number? (dos): the history of a cell (Full: not in the DOS edition)
- 4, formulas with the further functions (dos): the further functions (Full: not in the DOS edition)
- 4, sales by region and goods (dos): crosstabs (Full: not in the DOS edition)
- 4, prices from another workbook (dos): links to other workbooks (Full: not in the DOS edition)
- 4, how large a loan can it be? (dos): goal seek and what-if tables (Full: not in the DOS edition)
- 4, one formula for many cells, and small charts (dos): array formulas and small charts (Full: not in the DOS edition)
- 4, files of other programs (dos): files of 1-2-3, Multiplan, dBase and sc (Full: not in the DOS edition)
- 5, the lock of another machine (host, cmmc): a lock that must be taken over: on Unix it ends with its session, whichever way that ends
- 5, the second one can read, and has a copy (dos): a second session: a DOS machine has one (Full: not in the DOS edition)
- 5, what waits for the printer (dos): the jobs of the system: DOS has no print spooler, and the dialog says so
- 6, the chapter on mills in two columns (dos): section breaks cannot be edited (Full: not in the DOS edition)
- 6, a picture of the pump (dos): pictures cannot be put in (Full: not in the DOS edition)
- 6, the book is put together (dos): books of several files (Full: not in the DOS edition)
- 7, the offers, from the workbook (dos): charts and tables from a workbook (Full: not in the DOS edition)
- 7, rehearsal: notes and time on a second terminal (dos): the presenter view: DOS has one screen (Full: not in the DOS edition)
- 8, the page for the notes of the meeting (dos): meeting notes (Full: not in the DOS edition)
- 8, what was there with Clara (dos): the history of a contact (Full: not in the DOS edition)
- 8, hours, holidays and the next free time (dos): free time and holidays (Full: not in the DOS edition)
- 8, the month, a day and the agenda for the board on the wall (dos): printing (Full: not in the DOS edition)
- 8, Ann is in Berlin, Kenji in Tokyo (dos): time zones (Full: not in the DOS edition)
- 8, the reminder comes when it is time in Berlin (dos): time zones (Full: not in the DOS edition)
- 9, the chart on paper (dos): printing from Plan (Full: not in the DOS edition)
- 9, a note for the shop: its lines become tasks (dos): tasks from notes, links to anything (Full: not in the DOS edition)
- 9, a tick in the note, a tick in Plan (dos): checklists (Full: not in the DOS edition)
- 10, templates: a project, one of their own, a meeting (dos): templates for notes (Full: not in the DOS edition)
- 10, a note with links to a contact, a document, a slide, a cell, a task, an event (dos): links to anything (Full: not in the DOS edition)
- 10, the journal: today, tomorrow, and from the calendar (dos): the journal (Full: not in the DOS edition)
- 10, the notebook as web pages (dos): publishing (Full: not in the DOS edition)
- 11, a text of 1 MB, larger than the memory (host, cmmc): only DOS swaps documents to a file; Unix does that for all programs
- 11, the packet by telephone, with YMODEM (dos): emu2 knows no serial port
- 11, the old packets go into an archive (dos): archives (Full: not in the DOS edition)
- 12, the versions side by side in Desk, and two files (dos): comparing in Desk (Full: not in the DOS edition)
- 12, who did what in these days (dos): the activity view (Full: not in the DOS edition)
- 13, an index for Find in Files (dos): the search index (Full: not in the DOS edition)
- 13, changed letters are found, and the index is renewed in the night (dos): the search index (Full: not in the DOS edition)
- 13, what is used most is counted, if the user wants it (dos): usage statistics (Full: not in the DOS edition)
- 13, a look at the health of the files, in the night (dos): gus admin check and gus journal (Full: not in the DOS edition)
- 13, a backup, a disaster, and all is back with its history (dos): archives (Full: not in the DOS edition)

### Measurements of the week

| Largest of the week | CMMC-68 | DOS (emu2) |
| --- | --- | --- |
| start to the first screen, just after the machine | 3.1 s | 55 ms |
| save report.gw: Saved shows | 2.8 s | 439 ms |
| save report.gw: the file is complete | 5.3 s | 2.6 s |
| save budget.gc: Saved shows | 1.3 s | 67 ms |
| save budget.gc: the file is complete | 2.5 s | 2.4 s |
| save cards.grf (200) | 127 ms | 69 ms |
| start to the first screen, once more | 1.3 s | 57 ms |
| largest document | 20,478 bytes | 20,561 bytes |
| largest workbook | 4,833 bytes | 4,942 bytes |
| largest address book | 21,918 bytes | 22,144 bytes |
| largest plan | 4,087 bytes | 4,172 bytes |
| largest calendar | 2,010 bytes | 2,020 bytes |
| open report.gw | 2.1 s | 47 ms |
| open budget.gc | 1.2 s | 47 ms |
| save talk.gs: Saved shows | 1.4 s | 47 ms |
| save talk.gs: the file is complete | 3.1 s | 47 ms |
| largest deck | 1,116 bytes | 1,084 bytes |
| export report.gw as pdf | 17.4 s | 8.5 s |
| export report.gw as ps | 12.5 s | 8.5 s |
| export report.gw as pcl | 12.0 s | 8.5 s |
| export report.gw as txt | 3.3 s | 48 ms |
| report.gw | 6 pages | 6 pages |
| open talk.gs | 2.2 s | 47 ms |
| overlay loads in a day |  | 3,283  |
| free conventional memory with the program loaded |  | 329,712 bytes |

### Waits and traffic

| Target | Day | Terminal | Bytes sent | Bytes a second | Bytes for one key: 95%, most | Longest wait | Echo of a character: median, 95% |
| --- | --- | --- | --- | --- | --- | --- | --- |
| cmmc | Monday | vt100 | 176,414 | 373 | 1,420, 3,263 | 8.1 s after Enter (Cards: 200 contacts imported) | 19 ms, 88 ms |
| cmmc | Tuesday | vt100 | 124,742 | 691 | 2,572, 3,425 | 13.0 s after open after a failure | 19 ms, 58 ms |
| cmmc | Wednesday | xterm | 67,662 | 360 | 2,262, 2,796 | 3.1 s after Alt+g (Desk: a file comes back from the trash) | 21 ms, 225 ms |
| cmmc | Thursday | vt100 | 146,459 | 526 | 2,450, 5,677 | 27.6 s after restore a version (Write: an earlier version) | 19 ms, 290 ms |
| cmmc | Friday | vt100 | 73,361 | 499 | 2,618, 3,268 | 5.2 s after Enter (Show: a chart taken from the sheet) | 34 ms, 328 ms |
| dos | Monday | dos | 388,561 | 2025 | 3,293, 19,746 | 816 ms after Enter (Cards: 200 contacts imported) |  |
| dos | Tuesday | dos | 372,715 | 1774 | 4,021, 15,137 | 453 ms after plan.schedule (Plan: a task waits for another, the dates follow) |  |
| dos | Wednesday | dos | 163,067 | 1610 | 3,866, 3,966 | 4.7 s after Enter (Cal: a birthday, a series with an exception) |  |
| dos | Thursday | dos | 266,759 | 1717 | 3,858, 7,720 | 8.5 s after Enter (Write: PDF, PostScript, PCL and text) |  |
| dos | Friday | dos | 92,795 | 1903 | 3,936, 3,958 | 1.0 s after Enter (Show: handouts) |  |

- host: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- host: day 2: of 45 characters typed at the moment of the failure 0 were there again
- cmmc: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- cmmc: day 2: of 45 characters typed at the moment of the failure 0 were there again
- cmmc: day 4: GUS ended before the file of report.gw was complete. It was restored to the last save. Nothing was changed after it.
- dos: emu2 sends a wrong code for Home; the command palette did it (edit.home)
- dos: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- dos: day 2: of 45 characters typed at the moment of the failure 0 were there again
- dos: DOS: Cal does not show the birthdays of Cards (CD-9 is Full)
- dos: emu2 sends a wrong code for Home; the command palette did it (edit.home)
- dos: DOS: the DOS edition does not print Cal and Plan (CL-7, PL-12 are Full); Cards was printed

### Power cut between Saved and the finished file

| cmmc, write: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 50165 bytes, 3.5 s after Saved |
| just after Saved (0.00 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (0.00 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (0.00 s after Saved) | 1 the file gets current by itself | ok | current, after 9.2 s of idling; status 'p       INS' |
| just after Saved (0.00 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after Saved (0.00 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (0.00 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (0.00 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| just after Saved (0.00 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (1.76 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (1.76 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (1.76 s after Saved) | 1 the file gets current by itself | ok | current, after 9.1 s of idling; status 'p       INS' |
| in the middle of the rewrite (1.76 s after Saved) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (1.76 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (1.76 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (1.76 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (1.76 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (1.76 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| in the middle of the rewrite (1.76 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (3.52 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (3.52 s after Saved) | 1 the file gets current by itself | ok | current, after 0.0 s of idling; status 'p       INS' |
| just after the rename (3.52 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after the rename (3.52 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename | cut | note | not exercised: none of the cuts at 0.00, 1.76, 2.82, 3.17, 3.35, 3.39, 3.41, 3.42, 3.44, 3.52 s hit it |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended before the file of case.gw was complete. It was restored to the last save, and 10 changes made after it were recovered. These are not saved in the file yet. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gw. 10 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |

| cmmc, calc: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 48647 bytes, 11.8 s after Saved |
| just after Saved (0.00 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (0.00 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (0.00 s after Saved) | 1 the file gets current by itself | ok | current, after 14.2 s of idling; status 'READY' |
| just after Saved (0.00 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after Saved (0.00 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (0.00 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (0.00 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| just after Saved (0.00 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (5.88 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (5.88 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (5.88 s after Saved) | 1 the file gets current by itself | ok | current, after 14.2 s of idling; status 'READY' |
| in the middle of the rewrite (5.88 s after Saved) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (5.88 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (5.88 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (5.88 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (5.88 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (5.88 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| in the middle of the rewrite (5.88 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (11.75 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (11.75 s after Saved) | 1 the file gets current by itself | ok | current, after 0.0 s of idling; status 'READY' |
| just after the rename (11.75 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after the rename (11.75 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.16 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (11.16 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| between the end of the temporary file and the rename (11.16 s after Saved) | 1 the file gets current by itself | ok | current, after 14.3 s of idling; status 'READY' |
| between the end of the temporary file and the rename (11.16 s after Saved) | 1 nothing is left over | ok | files left: none |
| between the end of the temporary file and the rename (11.16 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.16 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.16 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| between the end of the temporary file and the rename (11.16 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| between the end of the temporary file and the rename (11.16 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| between the end of the temporary file and the rename (11.16 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save, and 1 change made after it was recovered. It is not saved in the file yet. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current (only the marks of its blocks differ) |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save, and 1 change made after it was recovered. It is not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current (only the marks of its blocks differ) |

| dos, write: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 50287 bytes, 1.8 s after Saved |
| just after Saved (at once) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (at once) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (at once) | 1 the file gets current by itself | ok | current, after 2.0 s of idling; status 'p       INS' |
| just after Saved (at once) | 1 nothing is left over | ok | files left: none |
| just after Saved (at once) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (at once) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (at once) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| just after Saved (at once) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (exact) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (exact) | 1 the file gets current by itself | ok | current, after 2.0 s of idling; status 'p       INS' |
| in the middle of the rewrite (exact) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (exact) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (exact) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| in the middle of the rewrite (exact) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| between the end of the temporary file and the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (exact) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| between the end of the temporary file and the rename (exact) | 1 the file gets current by itself | ok | current, after 2.0 s of idling; status 'p       INS' |
| between the end of the temporary file and the rename (exact) | 1 nothing is left over | ok | files left: none |
| between the end of the temporary file and the rename (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (exact) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (exact) | 2 copied with Desk before reopening | ok | the copy: current |
| between the end of the temporary file and the rename (exact) | 2 looked at in the viewer before reopening | ok | the saved contents |
| between the end of the temporary file and the rename (exact) | 2 opened read-only before reopening | note | not possible: there is no file |
| between the end of the temporary file and the rename (exact) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (exact) | 1 the file gets current by itself | ok | current, after 1.0 s of idling; status 'p       INS' |
| just after the rename (exact) | 1 nothing is left over | ok | files left: none |
| just after the rename (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gw. 10 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gw. 10 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |

| dos, calc: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 52170 bytes, 3.8 s after Saved |
| just after Saved (at once) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (at once) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (at once) | 1 the file gets current by itself | ok | current, after 4.8 s of idling; status 'READY+' |
| just after Saved (at once) | 1 nothing is left over | ok | files left: none |
| just after Saved (at once) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (at once) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (at once) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| just after Saved (at once) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (exact) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (exact) | 1 the file gets current by itself | ok | current, after 4.8 s of idling; status 'READY+' |
| in the middle of the rewrite (exact) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (exact) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (exact) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| in the middle of the rewrite (exact) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| between the end of the temporary file and the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (exact) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| between the end of the temporary file and the rename (exact) | 1 the file gets current by itself | ok | current, after 2.0 s of idling; status 'READY' |
| between the end of the temporary file and the rename (exact) | 1 nothing is left over | ok | files left: none |
| between the end of the temporary file and the rename (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (exact) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (exact) | 2 copied with Desk before reopening | ok | the copy: current |
| between the end of the temporary file and the rename (exact) | 2 looked at in the viewer before reopening | ok | the saved contents |
| between the end of the temporary file and the rename (exact) | 2 opened read-only before reopening | note | not possible: there is no file |
| between the end of the temporary file and the rename (exact) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (exact) | 1 the file gets current by itself | ok | current, after 1.0 s of idling; status 'READY' |
| just after the rename (exact) | 1 nothing is left over | ok | files left: none |
| just after the rename (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gc. 1 change was restored. It is not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |

### Four users on one CMMC-68 of 64 MB

| Check | Result | Seen |
| --- | --- | --- |
| a second session opens a document that is open | ok | it is told so and may read: report.gw is being changed by ann on localhost, since 2027-01-04 09:00 |
| disk with room for the journal and not for the file | ok | the status line: The disk is full: big.gw not written; i Pg  1 Par   1 Ln 1 Col 22 p       INS+; the word is not in the file; there are .big.gw.gj big.gw fill |
| disk is full when saving: the user is told | ok | the status line: The disk is full: big.gw is not safe. M Pg  1 Par   1 Ln 1 Col 22 p       INS!; a message: Cannot save big.gw: the disk is full. |
| disk is full when saving: the file is still whole | ok | 119 paragraphs are in it |
| room again: Save writes all that was typed | ok | no message, status line: INS; there are .big.gw.gj big.gw |
| 4 users at rest: inside 64 MB | ok | 9.9 MB in use with the kernel, 54.1 MB free, no swap |
| 4 users typing: inside 64 MB | ok | 10.2 MB in use with the kernel, 53.8 MB free, no swap |
| processor time while they typed | note | Plan 34 s, Notes 29 s, Calc 11 s, Write 49 s; the system's threads 20 s, the two helpers of the gate 27 s (16%), all together 171 s |
| the program is in memory once | ok | the first user took 3.11 MB, each further one 0.59 MB; file pages grew by 0.32 MB with three more users, the program text has 2.04 MB |
| private memory of a user | ok | 0.40 MB each on average (budget 3.5 MB) |
| typing in Write with four users typing (budget 100 ms at the 95th percentile) | note | OVER: median 170 ms, 95% 664 ms, longest 1148 ms of 224 keys |
| typing in Write, the others at rest | note | median 19 ms, 95% 35 ms, longest 61 ms of 159 keys |
| typing in Write, all four at 5 characters a second | note | median 21 ms, 95% 121 ms, longest 389 ms of 100 keys |
| typing in Write, with Plan and Notes typing | note | median 55 ms, 95% 404 ms, longest 623 ms of 223 keys |
| typing in Calc, a cell every 4 s | note | median 20 ms, 95% 73 ms, longest 90 ms of 56 keys |
| typing in Write, all four typing, Calc without a pause | note | median 576 ms, 95% 1215 ms, longest 1831 ms of 264 keys |
| typing in Calc, without a pause | note | median 516 ms, 95% 1833 ms, longest 2445 ms of 320 keys |
| typing in Write, three sessions idle for minutes | note | median 19 ms, 95% 33 ms, longest 68 ms of 223 keys |
| typing in Plan, all four typing | note | median 13 ms, 95% 105 ms, longest 171 ms of 188 keys |
| typing in Notes, all four typing | note | median 10 ms, 95% 74 ms, longest 141 ms of 216 keys |
| a menu in Write while the others type (budget 150 ms alone) | note | median 430 ms, longest 785 ms of 5, 629 bytes |

| Memory, MB | Free | Anonymous | File pages | Swap | Resident, virtual per process |
| --- | --- | --- | --- | --- | --- |
| no user | 58.97 | 71.84 | 0.03 | 0.00 |  |
| 1 user at rest | 55.86 | 72.19 | 0.57 | 0.00 | 2.45, 6.66 |
| 2 users at rest | 54.96 | 72.57 | 0.83 | 0.00 | 2.36, 6.66; 2.45, 6.66 |
| 3 users at rest | 54.57 | 72.93 | 0.84 | 0.00 | 2.36, 6.66; 2.33, 6.66; 2.45, 6.66 |
| 4 users at rest | 54.09 | 73.31 | 0.89 | 0.00 | 2.36, 6.66; 2.33, 6.66; 2.42, 6.66; 2.45, 6.66 |
| 4 users typing | 53.80 | 73.42 | 1.05 | 0.00 | 2.36, 6.66; 2.39, 6.66; 2.42, 6.66; 2.48, 6.66 |

### Audit of the Phase 2 requirements

| Verdict | Rows |
| --- | --- |
| not built | 3 |
| verified by gate | 126 |
| verified in part | 11 |

| Row | Verdict | By what, and what is missing |
| --- | --- | --- |
| DK-7 | verified by gate | Desk: Find in Files across all kinds |
| DK-8 | verified by gate | cells and words go from one to the other, an older clip again |
| DK-9 | verified by gate | what waits for the printer (cmmc, host only) |
| DK-10 | verified by gate | a reminder comes up while GUS runs; two reminders: one while GUS is closed, one while writing |
| DK-11 | verified by gate | the versions side by side in Desk, and two files (cmmc, host only) |
| DK-12 | verified by gate | a second session opens a document that is open; the machine went off, and the lock stayed; the second one can read, and has a copy (cmmc, host only) |
| DK-15 | verified by gate | who did what in these days (cmmc, host only) |
| DK-16 | verified in part | the old packets go into an archive; the packet by telephone, with YMODEM; the packet on a floppy. Limits: catalogue: Unix: tar and mtools of the system, rz and sz if installed; DOS: XMODEM and YMODEM only; untested with real floppies; DOS: no archives (cmmc, host only) |
| DK-17 | verified by gate | an index for Find in Files; changed letters are found, and the index is renewed in the night (cmmc, host only) |
| WR-12 | verified by gate | Write: an earlier version; the draft is looked at, restored, and that undone; what has changed since the draft, and who did it; written and saved four times; the draft gets a name |
| WR-13 | verified by gate | Write: a comment |
| WR-14 | verified by gate | Write: suggestions, one accepted and one rejected |
| WR-15 | verified by gate | Write: a table |
| WR-16 | verified by gate | footnotes, references and words for the index; the chapter on two dot matrix printers |
| WR-17 | verified by gate | the chapter on pumps gets another order |
| WR-18 | verified by gate | footnotes, references and words for the index; the book is put together; the chapter on two dot matrix printers |
| WR-19 | verified by gate | New from Template: a letter; the letterhead becomes a template of their own |
| WR-20 | verified by gate | Write: words counted |
| WR-21 | verified by gate | Write: a list sorted by a command (cmmc, host only) |
| WR-22 | verified by gate | Write: PDF, PostScript, PCL and text |
| WR-23 | verified by gate | the chapter on mills in two columns (cmmc, host only) |
| WR-26 | verified in part | the letters for Ashford, and envelopes for all; the merge fields. Limits: catalogue: from Cards, record files and CSV to print; Base (Phase 4) and Post (Phase 3) are seams; not in the DOS edition (cmmc, host only) |
| WR-27 | verified in part | a table that follows the accounts. Limits: catalogue: tables and charts from Calc; queries need Base (Phase 4); DOS shows the title of a chart (cmmc, host only) |
| WR-28 | verified in part | a better word, and shorter phrases. Limits: catalogue: the thesaurus is a hand-made list of 1,467 words; English only; not in the DOS edition (cmmc, host only) |
| WR-29 | verified by gate | the pages: headers, hyphens and kerning (cmmc, host only) |
| WR-30 | verified by gate | a picture of the pump (cmmc, host only) |
| WR-31 | verified by gate | the book is put together (cmmc, host only) |
| WR-32 | verified by gate | for others: RTF, LaTeX and troff, and RTF back (cmmc, host only) |
| WR-33 | verified by gate | footnotes, references and words for the index; the book is put together (cmmc, host only) |
| CA-1 | verified by gate | Calc: a number typed while the workbook is being saved; Calc: rows inserted, sorted, IF and ROUND; Calc: the budget is entered |
| CA-2 | verified by gate | Calc: proof of the arithmetic; Calc: the budget is entered; the bills, with a sheet and names for the rates |
| CA-3 | verified by gate | Calc: proof of the arithmetic; Calc: rows inserted, sorted, IF and ROUND; Calc: the budget is entered; every function, in whole numbers only; every function, with the card if there is one; some formulas of every kind |
| CA-4 | verified by gate | Calc: proof of the arithmetic; Calc: rows inserted, sorted, IF and ROUND |
| CA-5 | verified by gate | Calc: the budget is entered; money, percent, dates and times |
| CA-6 | verified by gate | the bills, with a sheet and names for the rates |
| CA-7 | verified by gate | Calc: rows inserted, sorted, IF and ROUND; hall is called rent now |
| CA-8 | verified by gate | titles that stay, and two parts of the window |
| CA-9 | verified by gate | Calc: chart, CSV out and in, print |
| CA-10 | verified by gate | Calc: chart, CSV out and in, print; a table with tabs; files of other programs; the bills, with a sheet and names for the rates |
| CA-11 | verified by gate | the machine went off, and the lock stayed; the second one can read, and has a copy |
| CA-12 | verified by gate | a filter, and subtotals |
| CA-13 | verified by gate | Calc: chart, CSV out and in, print |
| CA-14 | verified by gate | a note says why; printed while the work goes on |
| CA-15 | verified by gate | who changed that number? (cmmc, host only) |
| CA-16 | verified by gate | the sheet is locked, but for the amounts |
| CA-17 | verified by gate | only what belongs there can be entered (cmmc, host only) |
| CA-18 | verified by gate | large bills stand out (cmmc, host only) |
| CA-19 | verified by gate | files of other programs (cmmc, host only) |
| CA-20 | verified by gate | with the keys of 1-2-3 |
| CA-21 | verified by gate | formulas with the further functions (cmmc, host only) |
| CA-23 | verified by gate | sales by region and goods (cmmc, host only) |
| CA-24 | verified by gate | how large a loan can it be? (cmmc, host only) |
| CA-25 | verified in part | prices from another workbook. Limits: catalogue: links to workbooks are built; results of Base queries: the place for them is there (ca_query_add), Base comes in phase 4; not in the DOS edition (cmmc, host only) |
| CA-26 | verified by gate | one formula for many cells, and small charts (cmmc, host only) |
| CA-27 | verified by gate | one formula for many cells, and small charts (cmmc, host only) |
| SH-1 | verified by gate | Show: a deck of 12 slides |
| SH-2 | verified by gate | Show: a deck of 12 slides |
| SH-3 | verified by gate | Show: presenting all slides |
| SH-4 | verified by gate | Show: a chart taken from the sheet; Show: handouts; shell: speaker notes on paper |
| SH-5 | verified by gate | the outline from Write becomes slides; the slides for the projector, and a handout; the slides of a colleague, in Markdown |
| SH-6 | verified by gate | rehearsal: notes and time on a second terminal (cmmc, host only) |
| SH-7 | verified by gate | Show: a deck of 12 slides; for and against, in two columns; the slides for the projector, and a handout; the slides of a colleague, in Markdown |
| SH-8 | verified by gate | another look: themes on the screen and on paper |
| SH-9 | verified by gate | Show: a chart taken from the sheet; the offers, from the workbook (cmmc, host only) |
| SH-13 | verified by gate | shell: the outline of the slides (cmmc, host only) |
| CL-1 | verified by gate | Cal: the views |
| CL-2 | verified by gate | Cal: appointments |
| CL-3 | verified by gate | Cal: a birthday, a series with an exception; Cal: appointments; what comes again: tapes, the rota, the board, the rent |
| CL-4 | verified by gate | a reminder comes up while GUS runs |
| CL-5 | verified by gate | a calendar for the office, one for home |
| CL-6 | verified by gate | Cal: import and export; Cal: the exported calendar is imported again |
| CL-7 | verified by gate | Cal, Cards, Plan: printed to files; the month, a day and the agenda for the board on the wall (cmmc, host only) |
| CL-8 | verified by gate | shell: the agenda of the day (cmmc, host only) |
| CL-9 | verified by gate | Cal: a birthday, a series with an exception (cmmc, host only) |
| CL-10 | verified by gate | Ann is in Berlin, Kenji in Tokyo; the reminder comes when it is time in Berlin (cmmc, host only) |
| CL-11 | verified in part | invited by the council, who then change the hour; who comes to the meeting: an invitation and its answers. Limits: catalogue: invitations are written to a file and answers read from one; sending, and answering those of others, wait for Post (cmmc, host only) |
| CL-14 | verified by gate | hours, holidays and the next free time (cmmc, host only) |
| CL-15 | verified by gate | the page for the notes of the meeting (cmmc, host only) |
| CD-1 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export; the members are imported |
| CD-2 | verified by gate | the suppliers are looked up, too, as a shared book; the suppliers get a book of their own |
| CD-3 | verified by gate | Cards: edit, search, sort, export |
| CD-4 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export; the members are imported |
| CD-5 | verified by gate | a group: the committee (cmmc, host only) |
| CD-6 | verified by gate | somebody is there twice (cmmc, host only) |
| CD-7 | verified by gate | Cal, Cards, Plan: printed to files; envelopes for them, with the sender; shell: address labels (cmmc, host only) |
| CD-8 | verified by gate | a field of their own: member since (cmmc, host only) |
| CD-9 | verified by gate | Cal: a birthday, a series with an exception (cmmc, host only) |
| CD-11 | verified in part | what was there with Clara. Limits: catalogue: events, notes and documents; mail waits for Post; not in the DOS edition (cmmc, host only) |
| CD-12 | verified by gate | a member is called with the modem (cmmc, host only) |
| PL-1 | verified by gate | Plan: a project of 60 tasks; Plan: export; what is to be done, each in one line |
| PL-2 | verified by gate | Plan: a project of 60 tasks; what is to be done, each in one line |
| PL-3 | verified by gate | Plan: done, board, chart |
| PL-4 | verified by gate | two reminders: one while GUS is closed, one while writing |
| PL-5 | verified by gate | Plan: done, board, chart; shell: the tasks of the board; the board, and only what has a tag (cmmc, host only) |
| PL-6 | verified by gate | a task that comes again, until it is over (cmmc, host only) |
| PL-7 | verified by gate | Plan: done, board, chart; shell: the tasks of the board; the board, and only what has a tag (cmmc, host only) |
| PL-8 | verified by gate | shell: tasks as iCalendar (cmmc, host only) |
| PL-9 | verified in part | a note for the shop: its lines become tasks; the offer for the wood belongs to the task. Limits: catalogue: from other modules, with the source; mail waits for Post (cmmc, host only) |
| PL-11 | verified by gate | Plan: a task waits for another, the dates follow; Plan: done, board, chart; the holes take longer: chart and schedule (cmmc, host only) |
| PL-12 | verified by gate | Cal, Cards, Plan: printed to files; the chart on paper (cmmc, host only) |
| PL-13 | verified by gate | the time spent, by the clock and by hand, goes to Calc (cmmc, host only) |
| NT-1 | verified by gate | Notes: the daily note |
| NT-2 | verified by gate | Notes: the daily note |
| NT-3 | verified by gate | the outline of a note: hide, show, move, lower |
| NT-4 | verified by gate | tags, and only the notes that have one |
| NT-5 | verified by gate | Notes: a quick note while writing |
| NT-6 | verified by gate | the journal: today, tomorrow, and from the calendar (cmmc, host only) |
| NT-7 | verified by gate | templates: a project, one of their own, a meeting (cmmc, host only) |
| NT-8 | verified in part | a note with links to a contact, a document, a slide, a cell, a task, an event. Limits: catalogue: positions in notes, contacts, events, tasks, documents of Write (heading, bookmark, paragraph), workbooks (cells) and decks (slide); messages wait for Post; not in the DOS edition (cmmc, host only) |
| NT-9 | verified by gate | Notes: search and links (cmmc, host only) |
| NT-10 | verified by gate | a page of the notebook for others: Write and Markdown; shell: the notebook in one file (cmmc, host only) |
| NT-12 | verified by gate | a tick in the note, a tick in Plan (cmmc, host only) |
| NT-13 | verified by gate | the notebook as web pages (cmmc, host only) |
| SY-5 | verified by gate | Plan: a project of 60 tasks; Write: suggestions, one accepted and one rejected |
| SY-6 | verified by gate | Write: an earlier version; the draft is looked at, restored, and that undone; what has changed since the draft, and who did it |
| SY-7 | verified by gate | Write: a comment |
| SY-8 | verified in part | at home it is merged, changed, and packed again; the last packet makes both the same; the office packs what the laptop needs; the packet from home is merged at the office. Limits: catalogue: by packet file: records are merged, other documents exchanged whole; operations need SY-9 (Phase 3) |
| SY-19 | verified by gate | old versions are thinned out |
| PR-9 | verified by gate | Write: PDF, PostScript, PCL and text |
| PR-10 | verified by gate | Calc: chart, CSV out and in, print; Show: a chart taken from the sheet |
| PR-11 | verified by gate | the book is put together; the pages: headers, hyphens and kerning |
| PR-12 | verified by gate | Show: handouts; envelopes for them, with the sender; shell: address labels; the letters for Ashford, and envelopes for all |
| PR-13 | verified by gate | the book is put together; the chapter on mills in two columns (cmmc, host only) |
| PR-14 | verified by gate | printed while the work goes on |
| PR-15 | verified by gate | the pages: headers, hyphens and kerning |
| PR-16 | verified by gate | the pages: headers, hyphens and kerning |
| PR-17 | verified by gate | the book is put together (cmmc, host only) |
| PR-18 | verified by gate | the book is put together (cmmc, host only) |
| PR-19 | verified by gate | the book is put together (cmmc, host only) |
| PR-20 | verified by gate | the chapter on two dot matrix printers |
| LT-8 | verified by gate | Write: PDF, PostScript, PCL and text |
| LT-9 | verified by gate | a text of 1 MB, larger than the memory (dos only) |
| LT-10 | verified in part | at home it is merged, changed, and packed again; the last packet makes both the same; the office packs what the laptop needs; the packet from home is merged at the office; the packet on a floppy. Limits: catalogue: packets merge records and whole documents; no merge of operations, which needs SY-9 (Phase 3) |
| LT-11 | verified by gate | a member is called with the modem; the packet by telephone, with YMODEM (cmmc, host only) |
| LT-15 | verified by gate | Write: PDF, PostScript, PCL and text; the sums and a note as PDF |
| AD-7 | verified by gate | a look at the health of the files, in the night (cmmc, host only) |
| AD-8 | verified by gate | what is used most is counted, if the user wants it (cmmc, host only) |

Not built: SY-18, SY-20, LT-16.
