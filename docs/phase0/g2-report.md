# Gate G2: report

The gate asks that one user does a week of normal work on a CMMC-68 and another on a PC, and that four users share one CMMC-68 inside 64 MB. This is what `make gate-g2` found. The tables below the line "Results" are written by `tests/gate/g2.sh BUILDDIR --report`.

The results are for commit 3890fee with the uncommitted corrections listed under "What this run changed", made on 30 December 2026. All five legs passed in one run from start to end.

**Verdict: all legs of G2 pass. Not all response times are inside their budgets**, and the gate reports those without failing: typing with four users at full speed, the start of the program, and the size of a menu. Of the Phase 2 requirements that are built, 77 have no step in this gate; unit tests cover them, not the week.

| Leg | Verdict | Run time |
| --- | --- | --- |
| host | passed, no step failed | 325 s |
| cmmc | passed, no step failed | 143 s |
| dos | passed, no step failed; what is only in the full edition is skipped | 660 s |
| users | passed; typing at full speed over the budget | with the others |
| power | passed, no check failed | with the others, the last to end |

The legs run side by side; the whole took 21 min 28 s, with the test targets running beside it.

## What the gate does

`tests/gate/g2.sh BUILDDIR` runs these legs; `--target`, `--day` and `--step` choose a part. The state after each day is kept, so a day can be run alone. On the CMMC-68 the kept disk holds the program too: after a change of the program run the week from Monday.

| Leg | What |
| --- | --- |
| host, cmmc, dos | One user, five days, each a session of its own that goes on with yesterday's files. All is done by keystrokes, and checked on the screen and in the files. Wednesday is on an xterm on host and CMMC-68, the other days on a VT100. Power fails on Tuesday (while typing) and on Thursday (in the background rewrite after a save) |
| users | Four users on one CMMC-68 with 64 MB: Write and Calc on the two serial lines, Plan and Notes on ptys under a helper in the guest (`g2pty.c`). Then a second session on an open document, and a full disk |
| power | The machine stops between "Saved" and the finished file, at four places, and 0, 1 and 5 s after more was typed |

Time is that of the emulated machine. DOS runs under emu2 in real time. The report the user writes has 6 pages in print, not the 10 of the plan.

## Defects

### Of the first run (9ff65af)

| Id | What it was | Now | Seen by |
| --- | --- | --- | --- |
| G2-1 | Keys typed while "Saving" shows were dropped | fixed, verified | Thursday, "a number typed while the workbook is being saved", all targets |
| G2-2 | DOS: a cut before the rename left no document under its name | fixed, verified | power, dos |
| G2-3 | The viewer showed the old text without a word | fixed, verified | power, both |
| G2-4 | Room for the journal, not for the file: no message | fixed, verified | users: "The disk is full: big.gw not written" |
| G2-5 | Typing with four users over 100 ms | **open**; far better, see "Response" | users |
| G2-6 | Start over 1.5 s | **open**: 3.6 s after the boot (was 7.5 s), 1.7 s again (was 5.8 s) | the week, cmmc |
| G2-7 | Nothing said after a cut | fixed, verified | power, both |
| G2-8 | The file stayed old if the document was not opened | fixed, verified | power: "GUS idles a minute and is left": current |
| G2-9 | The box about a full disk took keys and did not name the cause | cause named: verified. That no key is lost: by unit test only (t_docmend) | users |
| G2-10 | An export was not flushed to the disk | fixed, verified for Write | Thursday: the file exported before the cut is whole. The web pages of Notes (ntpub.c) are still closed without a flush |
| G2-11 | A pasted last list item lost its bullet | fixed, verified | Tuesday, the step no longer has to mend it |
| G2-12 | Layout Chart chosen after Enter gave a bullet | fixed, verified by hand on the host | not a step of the gate |
| G2-13 | A rejected letter in the file manager started the wait anew | fixed, by reading the code | not a step of the gate |
| G2-14 | Ctrl+W in an earlier version: message without a name | fixed, verified by hand on the host: it names the version and offers to restore it or save it as a file | not a step of the gate |

### New in this run

All came with the feature wave (3890fee) and are fixed in this tree.

| Id | What the user saw | Cause |
| --- | --- | --- |
| G2-15 | With a new, unnamed document open in which something was typed, every saved document kept its "+" for 30 s on DOS and over a minute on the CMMC-68. The save was safe in the journal, but the file on the disk was the old one for that time | Saving waits for a pause in all documents; one without a name never reported a pause (`doc_tick`). The gate had passed this. It now fails if a file takes 25 s |
| G2-16 | Export of a 20 KB document with a table as text: 17 to 22 s on the CMMC-68, was 2 s. Now 3 to 4 s | The search for fields asked for each character (`resolve_all`) |
| G2-17 | The first PDF after opening: 34 s, was 14 s. Now 25 s right after opening, 18 s in the week | The print job shared idle time with work nobody waits for. Warming the program and counting pages now wait for it |
| G2-18 | DOS: the help told of Tasks and Birthdays in Cal, which the DOS edition does not have | Help topics not marked `@full` |

## What this run changed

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

CMMC-68, times of the emulated machine; the largest value of the week counts.

| What | Budget | 9ff65af | Now | |
| --- | --- | --- | --- | --- |
| Start to the first screen, just after the boot | 1.5 s | 7.5 s | 3.6 s | over |
| Start again, program in memory | 1.5 s | 5.8 s | 1.7 s | over |
| Typing in Write, alone (users leg) | 25 ms | 24 ms, 95% 71 ms | 19 ms, 95% 39 ms | over at the 95th percentile |
| Four users, 5 characters a second | 100 ms at 95% | 556 ms | 131 to 317 ms | over |
| Four users, 11 characters a second | 100 ms at 95% | 5,921 ms | 692 to 1,336 ms | over |
| A menu in Write while three others type | 150 ms alone | 1,723 ms | 1,063 to 1,591 ms | over; the budget is for one user |
| A menu, bytes | 600 | 636 | 703 | over |
| Private memory of a user | 3.5 MB | 2.62 MB | 0.40 MB | inside |
| Four users, with the kernel | 64 MB | 18.3 MB | 10.1 MB, no swap | inside |
| PDF of the report, 6 pages | 2 s a page | 2.7 s | 3.0 s | over |
| PostScript of the report | 2 s a page | 2.3 s | 2.2 s | over |
| Open report.gw, 20 KB | 1 s for 100 KB | 2.1 s | 2.2 s | over |

Ranges are over three runs of the users leg with nearly the same program: when the processor is full, a small shift changes much.

**Why four users at full speed stay over.** The processor is full. At 11 characters a second each, a profile of 30 s has Write at 56 million cycles, Plan 49, Notes 44, Calc 26, the two helpers of the gate 39, of the 8 million a second there are. DR-19 is in force: background work waits for a pause, and keys typed ahead are shown together. The only waste found was the time zone, looked up each second (3% of a session), now kept for a quarter of an hour. At 5 characters a second the machine is about 62% busy. Before the wave the same leg gave 5,862 ms and 710 ms, so the wave made it better, not worse. The 24 and 138 ms named earlier for 5 characters a second were not reached at the 95th percentile in every run: the median is 26 to 29 ms, the 95th percentile 131 to 317 ms.

**Calc without a pause**: median 1.3 to 5.4 s, 95% 4.8 to 6.4 s (before the wave 8.8 and 22.4 s). A cell every 4 s: 95% 68 to 85 ms.

**Menu**: about 37 bytes an item. The two items Document Title and Save as Template took it from 676 to 703 bytes. Shorter means fewer items.

### Gate G1 rows

| Row, cycles | Budget | Before the wave | 3890fee | Now |
| --- | --- | --- | --- | --- |
| The File menu | 1.2 M | 0.78 M | 1.22 M | 1.04 to 1.23 M in seven of eight measurements; one, in the final run, 1.79 M |
| The File menu, bytes | 600 | 620 | 662 | 662, over |
| Open 100 KB | 8 M | 8.4 M | 9.27 M | 8.71 M, over |
| A character in the first of 4 lines, batches over 200 K | none | not counted | 3 of 10, worst 240 K | 2 of 10, worst 213 K; mean 176 K |

What is left of opening is 0.3 M over the tree before the wave, page faults because less memory is kept resident (DR-19, accepted). The File menu lost the search for the paragraph at each item; one measurement can be hit by a stall of the system, as in the final run.

DOS: about 326,000 bytes of conventional memory are free with the program loaded (345,808 at 9ff65af). GUS.EXE keeps 207,570 bytes resident of 208,896. Exports in the queue take 8.5 s under emu2 because emu2 sleeps 10 ms at each look at the keyboard; the program works for 0.2 to 0.4 s of it. The times on DOS say nothing about a PC.

## Not exercised

- 77 built rows of Phase 2, see the audit at the end.
- Real DOS and real hardware. emu2 ignores "commit file", so the DOS power cuts are kinder than a real disk; no write cache of a disk is part of any cut.
- DOS keys that emu2 cannot send: Alt with a digit or a shifted sign, and Home (the command palette did them).
- Presenter view on a second terminal, Run Command on DOS.
- Opening read-only in the power window on the CMMC-68: the only user there is root.
- A stale lock taken over.
- In the power leg only Write and Calc. Cards, Cal, Plan, Show and Notes have no cuts of their own.
- Four serial lines: two users are on ptys.
- The entropy stall of the port (0.3 s about once a minute) is in all CMMC-68 times.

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

### Measurements of the week

| Largest of the week | CMMC-68 | DOS (emu2) |
| --- | --- | --- |
| start to the first screen, just after the machine | 3.6 s | 56 ms |
| save report.gw: Saved shows | 4.8 s | 439 ms |
| save report.gw: the file is complete | 7.1 s | 2.6 s |
| save budget.gc: Saved shows | 2.4 s | 67 ms |
| save budget.gc: the file is complete | 2.7 s | 2.4 s |
| save cards.grf (200) | 141 ms | 68 ms |
| start to the first screen, once more | 1.7 s | 56 ms |
| largest document | 20,478 bytes | 20,561 bytes |
| largest workbook | 4,833 bytes | 4,942 bytes |
| largest address book | 21,918 bytes | 22,144 bytes |
| largest plan | 4,087 bytes | 4,172 bytes |
| largest calendar | 1,965 bytes | 2,020 bytes |
| open report.gw | 2.2 s | 47 ms |
| open budget.gc | 1.8 s | 47 ms |
| save talk.gs: Saved shows | 1.9 s | 47 ms |
| save talk.gs: the file is complete | 3.3 s | 47 ms |
| largest deck | 1,116 bytes | 1,084 bytes |
| export report.gw as pdf | 18.1 s | 8.5 s |
| export report.gw as ps | 13.4 s | 8.5 s |
| export report.gw as pcl | 12.7 s | 8.5 s |
| export report.gw as txt | 3.9 s | 47 ms |
| report.gw | 6 pages | 6 pages |
| open talk.gs | 2.3 s | 48 ms |
| overlay loads in a day |  | 4,407  |
| free conventional memory with the program loaded |  | 326,368 bytes |

### Waits and traffic

| Target | Day | Terminal | Bytes sent | Bytes a second | Bytes for one key: 95%, most | Longest wait | Echo of a character: median, 95% |
| --- | --- | --- | --- | --- | --- | --- | --- |
| cmmc | Monday | vt100 | 173,948 | 306 | 1,410, 3,263 | 10.1 s after Enter (Cards: 200 contacts imported) | 19 ms, 125 ms |
| cmmc | Tuesday | vt100 | 117,770 | 464 | 2,076, 3,424 | 14.3 s after open after a failure | 20 ms, 62 ms |
| cmmc | Wednesday | xterm | 61,669 | 276 | 2,038, 2,510 | 3.7 s after Alt+g (Desk: a file comes back from the trash) | 23 ms, 284 ms |
| cmmc | Thursday | vt100 | 145,899 | 403 | 2,500, 5,653 | 31.1 s after restore a version (Write: an earlier version) | 23 ms, 206 ms |
| cmmc | Friday | vt100 | 69,587 | 430 | 2,152, 2,710 | 6.1 s after Enter (Show: handouts) | 41 ms, 435 ms |
| dos | Monday | dos | 388,232 | 2025 | 3,275, 19,746 | 816 ms after Enter (Cards: 200 contacts imported) |  |
| dos | Tuesday | dos | 374,562 | 1794 | 4,222, 15,137 | 452 ms after plan.schedule (Plan: a task waits for another, the dates follow) |  |
| dos | Wednesday | dos | 163,154 | 1647 | 3,866, 3,988 | 4.8 s after Enter (Cal: a birthday, a series with an exception) |  |
| dos | Thursday | dos | 267,252 | 1748 | 3,948, 7,729 | 8.5 s after Enter (Write: PDF, PostScript, PCL and text) |  |
| dos | Friday | dos | 92,615 | 2995 | 3,936, 3,958 | 1.0 s after Enter (Show: handouts) |  |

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
| no failure | file rewritten in slices equals one saved in one piece | ok | 50165 bytes, 4.7 s after Saved |
| just after Saved (0.00 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (0.00 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (0.00 s after Saved) | 1 the file gets current by itself | ok | current, after 10.3 s of idling; status 'p       INS' |
| just after Saved (0.00 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after Saved (0.00 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (0.00 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (0.00 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| just after Saved (0.00 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (2.36 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (2.36 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (2.36 s after Saved) | 1 the file gets current by itself | ok | current, after 10.3 s of idling; status 'p       INS' |
| in the middle of the rewrite (2.36 s after Saved) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (2.36 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (2.36 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (2.36 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (2.36 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (2.36 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| in the middle of the rewrite (2.36 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (4.72 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (4.72 s after Saved) | 1 the file gets current by itself | ok | current, after 0.0 s of idling; status 'p       INS' |
| just after the rename (4.72 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after the rename (4.72 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gw was complete. It was restored to the last save. Nothing was changed after it. |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 the file gets current by itself | ok | current, after 10.3 s of idling; status 'p       INS' |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 nothing is left over | ok | files left: none |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| between the end of the temporary file and the rename (4.49 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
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
| no failure | file rewritten in slices equals one saved in one piece | ok | 48647 bytes, 12.0 s after Saved |
| just after Saved (0.00 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (0.00 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| just after Saved (0.00 s after Saved) | 1 the file gets current by itself | ok | current, after 17.8 s of idling; status 'READY' |
| just after Saved (0.00 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after Saved (0.00 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| just after Saved (0.00 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| just after Saved (0.00 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| just after Saved (0.00 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| in the middle of the rewrite (5.98 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (5.98 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| in the middle of the rewrite (5.98 s after Saved) | 1 the file gets current by itself | ok | current, after 17.3 s of idling; status 'READY' |
| in the middle of the rewrite (5.98 s after Saved) | 1 nothing is left over | ok | files left: none |
| in the middle of the rewrite (5.98 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (5.98 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (5.98 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| in the middle of the rewrite (5.98 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| in the middle of the rewrite (5.98 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| in the middle of the rewrite (5.98 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| just after the rename (11.96 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (11.96 s after Saved) | 1 the file gets current by itself | ok | current, after 0.0 s of idling; status 'READY' |
| just after the rename (11.96 s after Saved) | 1 nothing is left over | ok | files left: none |
| just after the rename (11.96 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.51 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (11.51 s after Saved) | 1 GUS says what it recovered | ok | it said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| between the end of the temporary file and the rename (11.51 s after Saved) | 1 the file gets current by itself | ok | current, after 17.8 s of idling; status 'READY' |
| between the end of the temporary file and the rename (11.51 s after Saved) | 1 nothing is left over | ok | files left: none |
| between the end of the temporary file and the rename (11.51 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.51 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (11.51 s after Saved) | 2 copied with Desk before reopening | ok | the copy: current |
| between the end of the temporary file and the rename (11.51 s after Saved) | 2 looked at in the viewer before reopening | ok | the saved contents |
| between the end of the temporary file and the rename (11.51 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| between the end of the temporary file and the rename (11.51 s after Saved) | 3 GUS idles a minute and is left, the document not opened | ok | the file is current |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save. Nothing was changed after it. |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save, and 1 changes made after it were recovered. These are not saved in the file yet. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current (only the marks of its blocks differ) |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended before the file of case.gc was complete. It was restored to the last save, and 1 changes made after it were recovered. These are not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current (only the marks of its blocks differ) |

| dos, write: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 50287 bytes, 0.9 s after Saved |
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
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: nothing |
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
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gc. 1 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |

### Four users on one CMMC-68 of 64 MB

| Check | Result | Seen |
| --- | --- | --- |
| a second session opens a document that is open | ok | it is told so and may read: report.gw is being changed by ann on -, since 2027-01-04 09:00 |
| disk with room for the journal and not for the file | ok | the status line: The disk is full: big.gw not written;   Pg  1 Par   1 Ln 1 Col 22 p       INS+; the word is not in the file; there are .big.gw.gj big.gw fill |
| disk is full when saving: the user is told | ok | no message, status line: INS*; a message: Cannot save big.gw: the disk is full. |
| disk is full when saving: the file is still whole | ok | 119 paragraphs are in it |
| room again: Save writes all that was typed | ok | no message, status line: INS; there are .big.gw.gj big.gw |
| 4 users at rest: inside 64 MB | ok | 9.9 MB in use with the kernel, 54.1 MB free, no swap |
| 4 users typing: inside 64 MB | ok | 10.1 MB in use with the kernel, 53.9 MB free, no swap |
| processor time while they typed | note | Plan 32 s, Notes 28 s, Calc 14 s, Write 49 s; the system's threads 21 s, the two helpers of the gate 26 s (15%), all together 172 s |
| the program is in memory once | ok | the first user took 3.47 MB, each further one 0.47 MB; file pages grew by 0.07 MB with three more users, the program text has 2.00 MB |
| private memory of a user | ok | 0.40 MB each on average (budget 3.5 MB) |
| typing in Write with four users typing (budget 100 ms at the 95th percentile) | note | OVER: median 365 ms, 95% 1336 ms, longest 1953 ms of 224 keys |
| typing in Write, the others at rest | note | median 19 ms, 95% 39 ms, longest 147 ms of 159 keys |
| typing in Write, all four at 5 characters a second | note | median 26 ms, 95% 205 ms, longest 485 ms of 100 keys |
| typing in Write, with Plan and Notes typing | note | median 56 ms, 95% 602 ms, longest 931 ms of 223 keys |
| typing in Calc, a cell every 4 s | note | median 26 ms, 95% 85 ms, longest 181 ms of 56 keys |
| typing in Write, all four typing, Calc without a pause | note | median 1035 ms, 95% 1831 ms, longest 2156 ms of 264 keys |
| typing in Calc, without a pause | note | median 5158 ms, 95% 6444 ms, longest 7084 ms of 320 keys |
| typing in Write, three sessions idle for minutes | note | median 19 ms, 95% 36 ms, longest 59 ms of 223 keys |
| typing in Plan, all four typing | note | median 11 ms, 95% 110 ms, longest 283 ms of 187 keys |
| typing in Notes, all four typing | note | median 8 ms, 95% 63 ms, longest 129 ms of 222 keys |
| a menu in Write while the others type (budget 150 ms alone) | note | median 1063 ms, longest 1593 ms of 5, 703 bytes |

| Memory, MB | Free | Anonymous | File pages | Swap | Resident, virtual per process |
| --- | --- | --- | --- | --- | --- |
| no user | 58.97 | 71.84 | 0.03 | 0.00 |  |
| 1 user at rest | 55.50 | 72.27 | 0.82 | 0.00 | 2.42, 6.66 |
| 2 users at rest | 54.98 | 72.58 | 0.83 | 0.00 | 2.33, 6.66; 2.42, 6.66 |
| 3 users at rest | 54.56 | 72.93 | 0.84 | 0.00 | 2.33, 6.66; 2.29, 6.66; 2.42, 6.66 |
| 4 users at rest | 54.09 | 73.32 | 0.89 | 0.00 | 2.33, 6.66; 2.29, 6.66; 2.39, 6.66; 2.42, 6.66 |
| 4 users typing | 53.86 | 73.43 | 1.00 | 0.00 | 2.33, 6.66; 2.36, 6.66; 2.39, 6.66; 2.45, 6.66 |

### Audit of the Phase 2 requirements

| Verdict | Rows |
| --- | --- |
| not built | 3 |
| not exercised | 77 |
| verified by gate | 41 |
| verified in part | 19 |

| Row | Verdict | By what, and what is missing |
| --- | --- | --- |
| DK-7 | verified by gate | Desk: Find in Files across all kinds |
| DK-8 | not exercised |  |
| DK-9 | not exercised |  |
| DK-10 | verified in part | a reminder comes up while GUS runs. Limits: catalogue: reminders, print jobs and documents completed at the start; imports do not report there; mail comes with Post |
| DK-11 | not exercised |  |
| DK-12 | verified in part | a second session opens a document that is open. Limits: no stale lock (cmmc, host only) |
| DK-15 | not exercised |  |
| DK-16 | not exercised |  |
| DK-17 | not exercised |  |
| WR-12 | verified in part | Write: an earlier version. Limits: no named version, no compare |
| WR-13 | verified by gate | Write: a comment |
| WR-14 | verified by gate | Write: suggestions, one accepted and one rejected |
| WR-15 | verified by gate | Write: a table |
| WR-16 | not exercised |  |
| WR-17 | not exercised |  |
| WR-18 | not exercised |  |
| WR-19 | not exercised |  |
| WR-20 | verified by gate | Write: words counted |
| WR-21 | verified by gate | Write: a list sorted by a command (cmmc, host only) |
| WR-22 | verified by gate | Write: PDF, PostScript, PCL and text |
| WR-23 | not exercised |  |
| WR-26 | not exercised |  |
| WR-27 | not exercised |  |
| WR-28 | not exercised |  |
| WR-29 | not exercised |  |
| WR-30 | not exercised |  |
| WR-31 | not exercised |  |
| WR-32 | not exercised |  |
| WR-33 | not exercised |  |
| CA-1 | verified by gate | Calc: a number typed while the workbook is being saved; Calc: rows inserted, sorted, IF and ROUND; Calc: the budget is entered |
| CA-2 | verified in part | Calc: proof of the arithmetic; Calc: the budget is entered. Limits: no names and no references across sheets |
| CA-3 | verified in part | Calc: proof of the arithmetic; Calc: rows inserted, sorted, IF and ROUND; Calc: the budget is entered. Limits: of about 100 functions only the ten of the budget and the proofs |
| CA-4 | verified by gate | Calc: proof of the arithmetic; Calc: rows inserted, sorted, IF and ROUND |
| CA-5 | verified in part | Calc: the budget is entered. Limits: currency, percent, date and time formats not used |
| CA-6 | not exercised |  |
| CA-7 | verified in part | Calc: rows inserted, sorted, IF and ROUND. Limits: sorting and go to; no find and replace |
| CA-8 | not exercised |  |
| CA-9 | verified by gate | Calc: chart, CSV out and in, print |
| CA-10 | verified in part | Calc: chart, CSV out and in, print. Limits: no TSV |
| CA-11 | not exercised |  |
| CA-12 | not exercised |  |
| CA-13 | verified by gate | Calc: chart, CSV out and in, print |
| CA-14 | not exercised |  |
| CA-15 | not exercised |  |
| CA-16 | not exercised |  |
| CA-17 | not exercised |  |
| CA-18 | not exercised |  |
| CA-19 | not exercised |  |
| CA-20 | not exercised |  |
| CA-21 | not exercised |  |
| CA-23 | not exercised |  |
| CA-24 | not exercised |  |
| CA-25 | not exercised |  |
| CA-26 | not exercised |  |
| CA-27 | not exercised |  |
| SH-1 | verified by gate | Show: a deck of 12 slides |
| SH-2 | verified by gate | Show: a deck of 12 slides |
| SH-3 | verified by gate | Show: presenting all slides |
| SH-4 | verified by gate | Show: a chart taken from the sheet; Show: handouts; shell: speaker notes on paper |
| SH-5 | not exercised |  |
| SH-6 | not exercised |  |
| SH-7 | verified in part | Show: a deck of 12 slides. Limits: title, bullets, chart |
| SH-8 | not exercised |  |
| SH-9 | verified in part | Show: a chart taken from the sheet. Limits: a chart from a range; by hand, not by the dialog; catalogue: charts, with a dialog; no linked tables; not in the DOS edition, but for charts typed into a slide (cmmc, host only) |
| SH-13 | verified by gate | shell: the outline of the slides (cmmc, host only) |
| CL-1 | verified by gate | Cal: the views |
| CL-2 | verified by gate | Cal: appointments |
| CL-3 | verified in part | Cal: a birthday, a series with an exception; Cal: appointments. Limits: weekly with an exception; no other rules |
| CL-4 | verified by gate | a reminder comes up while GUS runs |
| CL-5 | not exercised |  |
| CL-6 | verified by gate | Cal: import and export; Cal: the exported calendar is imported again |
| CL-7 | verified in part | Cal, Cards, Plan: printed to files. Limits: only the week page; no month, day or agenda page (cmmc, host only) |
| CL-8 | verified by gate | shell: the agenda of the day (cmmc, host only) |
| CL-9 | verified by gate | Cal: a birthday, a series with an exception (cmmc, host only) |
| CL-10 | not exercised |  |
| CL-11 | not exercised |  |
| CL-14 | not exercised |  |
| CL-15 | not exercised |  |
| CD-1 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export |
| CD-2 | not exercised |  |
| CD-3 | verified by gate | Cards: edit, search, sort, export |
| CD-4 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export |
| CD-5 | not exercised |  |
| CD-6 | not exercised |  |
| CD-7 | verified in part | Cal, Cards, Plan: printed to files; shell: address labels. Limits: a list and labels (cmmc, host only) |
| CD-8 | not exercised |  |
| CD-9 | verified by gate | Cal: a birthday, a series with an exception (cmmc, host only) |
| CD-11 | not exercised |  |
| CD-12 | not exercised |  |
| PL-1 | verified by gate | Plan: a project of 60 tasks; Plan: export |
| PL-2 | verified by gate | Plan: a project of 60 tasks |
| PL-3 | verified by gate | Plan: done, board, chart |
| PL-4 | not exercised |  |
| PL-5 | verified by gate | Plan: done, board, chart; shell: the tasks of the board (cmmc, host only) |
| PL-6 | not exercised |  |
| PL-7 | verified in part | Plan: done, board, chart; shell: the tasks of the board. Limits: filters by text and by the box; no tag (cmmc, host only) |
| PL-8 | verified by gate | shell: tasks as iCalendar (cmmc, host only) |
| PL-9 | not exercised |  |
| PL-11 | verified by gate | Plan: a task waits for another, the dates follow; Plan: done, board, chart (cmmc, host only) |
| PL-12 | verified in part | Cal, Cards, Plan: printed to files. Limits: list and board; no chart (cmmc, host only) |
| PL-13 | not exercised |  |
| NT-1 | verified by gate | Notes: the daily note |
| NT-2 | verified by gate | Notes: the daily note |
| NT-3 | not exercised |  |
| NT-4 | not exercised |  |
| NT-5 | verified by gate | Notes: a quick note while writing |
| NT-6 | not exercised |  |
| NT-7 | not exercised |  |
| NT-8 | not exercised |  |
| NT-9 | verified by gate | Notes: search and links (cmmc, host only) |
| NT-10 | verified in part | shell: the notebook in one file. Limits: the notebook as Markdown, from the shell (cmmc, host only) |
| NT-12 | not exercised |  |
| NT-13 | not exercised |  |
| SY-5 | verified by gate | Plan: a project of 60 tasks; Write: suggestions, one accepted and one rejected |
| SY-6 | verified in part | Write: an earlier version. Limits: see WR-12; catalogue: no authorship of single passages |
| SY-7 | verified by gate | Write: a comment |
| SY-8 | not exercised |  |
| SY-19 | not exercised |  |
| PR-9 | verified by gate | Write: PDF, PostScript, PCL and text |
| PR-10 | verified by gate | Calc: chart, CSV out and in, print; Show: a chart taken from the sheet |
| PR-11 | not exercised |  |
| PR-12 | verified in part | Show: handouts; shell: address labels. Limits: 4 slides to a page and labels |
| PR-13 | not exercised |  |
| PR-14 | not exercised |  |
| PR-15 | not exercised |  |
| PR-16 | not exercised |  |
| PR-17 | not exercised |  |
| PR-18 | not exercised |  |
| PR-19 | not exercised |  |
| PR-20 | not exercised |  |
| LT-8 | verified by gate | Write: PDF, PostScript, PCL and text |
| LT-9 | not exercised |  |
| LT-10 | not exercised |  |
| LT-11 | not exercised |  |
| LT-15 | verified in part | Write: PDF, PostScript, PCL and text. Limits: Write, Show, Cal, Cards, Plan |
| AD-7 | not exercised |  |
| AD-8 | not exercised |  |

Not built: SY-18, SY-20, LT-16.
