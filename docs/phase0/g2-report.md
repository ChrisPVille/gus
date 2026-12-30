# Gate G2: report

The gate asks that one user does a week of normal work on a CMMC-68 and another on a PC, and that four users share one CMMC-68 inside 64 MB. This is what `make gate-g2` found. The tables below the line "Results" are written by `tests/gate/g2.sh BUILDDIR --report`.

**The results are for commit 9ff65af, not for the present tree.** They were made on 29 December 2026 and are put together from several runs. In the one run of all legs together host, DOS and CMMC-68 had two failed steps each; all were faults of the script but one, the lost key of G2-1 on the CMMC-68. After corrections to the script the three weeks were run again, and Tuesday once more after a last correction. The legs "users" and "power" are from the run of all legs. The gate has not yet passed from start to end in one run with the final script.

**Verdict: G2 is not passed for 9ff65af.** The week can be worked through on all three targets, and four users fit in 64 MB. Open are lost keys (G2-1), the power cut on DOS (G2-2), stale text in the viewer (G2-3), and the response with four users typing (G2-5).

Run time: host 6 min, CMMC-68 3 min, DOS 11 min, users 2 min, power about 11 min; the legs run side by side, so the whole takes about 13 min.

## What the gate does

`tests/gate/g2.sh BUILDDIR` runs these legs side by side; `--target`, `--day` and `--step` choose a part. The state after each day is kept, so a day can be run alone.

| Leg | What |
| --- | --- |
| host, cmmc, dos | One user, five days, each a session of its own that goes on with yesterday's files. All is done by keystrokes, and checked on the screen and in the files. Wednesday is on an xterm on host and CMMC-68, the other days on a VT100. Power fails on Tuesday (while typing) and on Thursday (in the background rewrite after a save) |
| users | Four users on one CMMC-68 with 64 MB: Write and Calc on the two serial lines, Plan and Notes on ptys under a helper in the guest (`g2pty.c`), because the present kernel drives only one serial card. Then a second session on an open document, and a full disk |
| power | The machine stops between "Saved" and the finished file, at four places, and 0, 1 and 5 s after more was typed |

Time is that of the emulated machine: the emulator runs in step with the script, so results on the CMMC-68 do not depend on the load of the host. DOS runs under emu2 in real time.

The report the user writes has 6 pages in print, not the 10 of the plan.

## Defects

In order of weight. None is mended here.

| Id | Module, target | Steps | Expected | Seen |
| --- | --- | --- | --- | --- |
| G2-1 | tui, all with a slow machine | In Calc press Ctrl+W and type 4711 while "Saving" shows | 4711 in the cell | 711. `tui_progress_update` (src/tui/tui_std.c) reads and drops all keys but Esc once the progress box is up. It holds for every task with such a box: sort, import, print, replace |
| G2-2 | os, DOS | Power fails between the deletion of the old file and the rename, at the end of a two-stage save | The document is there under its name | Only CASE.GWT is there. Batch export says that the file was not found, Desk and the viewer show no such document. GUS does not mend it while it idles; opening by the typed name does. `os_rename` (src/os/os_dos.c) removes first and renames then |
| G2-3 | desk, CMMC-68 and DOS | Power fails between "Saved" and the finished file; look at the document in the viewer | The saved text, or a warning as Copy gives | The old text, without a word |
| G2-4 | doc | The disk has room for the journal and not for the new file; save | A message that the file cannot be written | "+" in the status line for as long as the gate waits (60 s), no message. The file on the disk stays the old one |
| G2-5 | write, four users | All four type | 100 ms at the 95th percentile | See the table: over at 5 and at 11 characters a second |
| G2-6 | app, CMMC-68 | Start from the shell | 1.5 s | See the table: over, with the program in memory too |
| G2-7 | doc | Open the document after a cut in that window | GUS says what it recovered | Nothing is said. The contents are right and the file is finished by itself |
| G2-8 | doc | After such a cut start GUS, do not open the document, wait a minute, leave | (a finding) | The file stays the old one: DR-18, item 2 of the list in docs/TODO.md |
| G2-9 | doc, CMMC-68 | The disk gets full while the user types | No typed key is lost | An error box opens in the middle of the typing and takes the keys that follow: 300 characters were typed, about 200 are there. The message is "reading or writing failed"; it does not say that the disk is full |
| G2-10 | write, export | Export, and power fails some seconds later | (a finding) | The exported file can hold blocks of other files, though GUS had said "Exported". Nothing flushes it to the disk |
| G2-11 | edit | Copy a text whose last paragraph is a list item, paste it into an empty paragraph | The last item is a list item | It is a plain paragraph |
| G2-12 | show | Type a title and Enter, choose the layout Chart, type the description | A chart | A bullet with the text of the description, on the screen and in print. The layout has to be chosen before Enter; the help does not say so |
| G2-13 | desk | In the file manager type a letter and at once the name of another file | The highlight goes to that file | A bell. A rejected letter starts the 1500 ms anew (`type_letter`, src/desk/dkfiles.c) |
| G2-14 | write | Press Ctrl+W in the window of an earlier version | A message with a name | "Cannot save : you do not have permission." |

## Against the budgets

CMMC-68, times of the emulated machine. The largest value of the week counts.

| What | Budget | Measured | |
| --- | --- | --- | --- |
| Start to the first screen, just after the boot | 1.5 s | 7.5 s | over |
| Start again, program in memory | 1.5 s | 5.8 s | over |
| Typing in Write, alone | 25 ms | median 21 to 28 ms; 95% 59 to 146 ms, 485 ms on Friday | over at the 95th percentile |
| Typing in Write, four users, 5 characters a second | 100 ms at 95% | 556 ms | over |
| Typing in Write, four users, 11 characters a second | 100 ms at 95% | 5,921 ms | over |
| A menu in Write while three others type | 150 ms alone | 1,723 ms | over; the budget is for one user |
| A menu, bytes | 600 | 636 | over |
| Private memory of a user | 3.5 MB | 2.62 MB | inside |
| Four users, with the kernel | 64 MB | 18.3 MB, no swap | inside |
| PDF of the report, 6 pages | 2 s a page | 16.2 s, 2.7 s a page | over |
| PostScript of the report | 2 s a page | 13.5 s, 2.3 s a page | over |
| Open report.gw, 20 KB | 1 s for 100 KB | 2.1 s | over |

DOS: 345,808 bytes of conventional memory are free with the program loaded, before the heap is taken. Overlay loads from Monday to Friday: 5,659, 2,187, 3,566, 3,090, 1,662. The times on DOS are those of emu2 on a fast machine and say nothing about a PC.

The echo in the week is measured at the terminal and so has the serial line and the script's step in it.

Speed of the line: 95% of the keys brought at most 3,373 bytes on the worst day, the largest single answer was 5,785 bytes. At 38,400 baud that is 0.9 s and 1.5 s, at 19,200 baud 1.8 s and 3.0 s. So 38,400 baud is the least at which the week feels responsive. This is calculated, not tried on a slower line.

## Calc with the two-stage save

At 9ff65af only Write, and Notes in part, save in two stages. Calc, Cards, Cal, Plan and Show save in one piece and have no window. Calc's new save was tried with a copy of the uncommitted tree of 29 December, 19:01:

- CMMC-68: the rewrite takes 19.9 s, and after a cut the file is current after 21.6 s of idling. DOS: the same checks pass and fail as for Write.
- The saved values were there after every cut, and nothing typed later got into the file.
- On the CMMC-68 two checks failed there ("neither old nor saved", typed on and cut after 1 s and 5 s). Only the block marks of the file differed, not its contents; the comparison now ignores them. The DOS leg passed with that comparison; the CMMC-68 leg was not run again.
- G2-2 (DOS), G2-3, G2-7 and G2-8 are there for Calc too.
- A later copy (19:14) was run for the week on host and CMMC-68. The CMMC-68 passed all five days, Word Count and Filter Through included; 4711 arrived whole, since the save has no progress box there. The code that drops keys (G2-1) was unchanged. The host failed one step on Tuesday through a fault in the script; Tuesday passed after the correction. DOS was not run for the week with either copy.

## Not exercised

- Word Count (WR-20) and Filter Through (WR-21): 9ff65af does not have them, though the present catalogue says built. The gate has steps for both.
- Real DOS and real hardware. emu2 ignores "commit file", so the DOS power cuts are kinder than a real disk; no write cache of a disk is part of any cut.
- DOS keys that emu2 cannot send: Alt with a digit or a shifted sign (so Alt+1 for a heading; the command palette did it), and Home, for which emu2 sends the code of Shift+F4 (the palette did it).
- Presenter view on a second terminal, DOS: Run Command, links from a sheet to a slide, Filter Through.
- Opening read-only in the power window on the CMMC-68: the only user there is root, who may write to every file. DOS does it.
- A stale lock taken over: there is no command for it.
- In the power leg only Write and Calc. Cards, Cal, Plan, Show and Notes have no cuts of their own.
- Four serial lines. The kernel of the port of 29 December finds no driver for the second card.
- The entropy stall of the port (0.3 s about once a minute) is in all CMMC-68 times. The owner is addressing it apart; measure again after that.

## Results

### The week: steps passed / failed / not exercised

| Target | Monday | Tuesday | Wednesday | Thursday | Friday | Run time |
| --- | --- | --- | --- | --- | --- | --- |
| host | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 14 / 0 / 2 | 29 / 0 / 1 | 6 min |
| cmmc | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 13 / 1 / 2 | 28 / 0 / 2 | 3 min |
| dos | 25 / 0 / 0 | 21 / 0 / 0 | 13 / 0 / 0 | 14 / 0 / 2 | 26 / 0 / 3 | 11 min |

Failed:

- cmmc, Thursday, Calc: a number typed while the workbook is being saved: 4711 was typed, the cell has: 711

Not exercised:

- host, Write: words counted: this program has no Word Count
- host, Write: a list sorted by a command: this program has no Filter Through
- host, the disk is full when saving: emu2 and the host have no small disk; done on the CMMC-68, users leg
- cmmc, Write: words counted: this program has no Word Count
- cmmc, Write: a list sorted by a command: this program has no Filter Through
- cmmc, a second session opens a document that is open: on the CMMC-68 by the users leg; DOS runs one program
- cmmc, the disk is full when saving: in the users leg, on a file system of 100 KB
- dos, Write: words counted: this program has no Word Count
- dos, Write: a list sorted by a command: this program has no Filter Through
- dos, Show: a chart taken from the sheet: Show on DOS has no links to a workbook; the static chart is on the slide The Budget
- dos, a second session opens a document that is open: on the CMMC-68 by the users leg; DOS runs one program
- dos, the disk is full when saving: emu2 and the host have no small disk; done on the CMMC-68, users leg

### Measurements of the week

| Largest of the week | CMMC-68 | DOS (emu2) |
| --- | --- | --- |
| start to the first screen, just after the machine | 7.5 s | 56 ms |
| save report.gw: Saved shows | 5.0 s | 824 ms |
| save report.gw: the file is complete | 6.6 s | 3.2 s |
| save budget.gc: Saved shows | 2.4 s | 68 ms |
| save budget.gc: the file is complete | 2.8 s | 68 ms |
| save cards.grf (200) | 945 ms | 68 ms |
| start to the first screen, once more | 5.8 s | 56 ms |
| largest document | 20,478 bytes | 20,561 bytes |
| largest workbook | 5,453 bytes | 5,565 bytes |
| largest address book | 21,822 bytes | 22,045 bytes |
| largest plan | 4,087 bytes | 4,172 bytes |
| largest calendar | 1,831 bytes | 1,881 bytes |
| open report.gw | 2.1 s | 47 ms |
| open budget.gc | 1.8 s | 47 ms |
| save talk.gs: Saved shows | 2.7 s | 47 ms |
| save talk.gs: the file is complete | 2.8 s | 47 ms |
| largest deck | 1,116 bytes | 1,084 bytes |
| export report.gw as pdf | 16.2 s | 816 ms |
| export report.gw as ps | 13.5 s | 816 ms |
| export report.gw as pcl | 12.3 s | 816 ms |
| export report.gw as txt | 2.1 s | 47 ms |
| report.gw | 6 pages | 6 pages |
| open talk.gs | 2.2 s | 46 ms |
| overlay loads in a day |  | 5,659  |
| free conventional memory with the program loaded |  | 345,808 bytes |

### Waits and traffic

| Target | Day | Terminal | Bytes sent | Bytes a second | Bytes for one key: 95%, most | Longest wait | Echo of a character: median, 95% |
| --- | --- | --- | --- | --- | --- | --- | --- |
| cmmc | Monday | vt100 | 175,654 | 278 | 1,371, 3,859 | 10.7 s after Enter (Cards: 200 contacts imported) | 23 ms, 70 ms |
| cmmc | Tuesday | vt100 | 122,772 | 456 | 2,325, 3,768 | 11.0 s after open after a failure | 24 ms, 61 ms |
| cmmc | Wednesday | xterm | 104,568 | 393 | 3,373, 4,129 | 7.3 s after Alt+g (Desk: a file comes back from the trash) | 26 ms, 146 ms |
| cmmc | Thursday | vt100 | 135,739 | 377 | 2,405, 5,785 | 31.2 s after restore a version (Write: an earlier version) | 21 ms, 84 ms |
| cmmc | Friday | vt100 | 75,087 | 429 | 2,406, 3,381 | 8.2 s after Enter (Show: a chart taken from the sheet) | 28 ms, 485 ms |
| dos | Monday | dos | 373,403 | 1958 | 3,278, 13,144 | 659 ms after Enter (Cards: 200 contacts imported) |  |
| dos | Tuesday | dos | 368,271 | 1657 | 3,896, 15,137 | 824 ms after save (Write: headings and text go on) |  |
| dos | Wednesday | dos | 164,946 | 1527 | 3,859, 3,939 | 4.9 s after Enter (Cal: a birthday, a series with an exception) |  |
| dos | Thursday | dos | 249,777 | 2332 | 3,869, 8,095 | 1.2 s after find in files (Desk: Find in Files across all kinds) |  |
| dos | Friday | dos | 125,420 | 2973 | 3,997, 5,525 | 431 ms after Enter (Show: handouts) |  |

- host: day 2: the last list item of a pasted text lost its bullet; put back with Alt+L
- host: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- host: day 2: of 45 characters typed at the moment of the failure 0 were there again
- cmmc: day 2: the last list item of a pasted text lost its bullet; put back with Alt+L
- cmmc: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- cmmc: day 2: of 45 characters typed at the moment of the failure 0 were there again
- dos: day 2: the last list item of a pasted text lost its bullet; put back with Alt+L
- dos: emu2 sends a wrong code for Home; the command palette did it (edit.home)
- dos: day 2: GUS ended without saving report.gw. 427 changes were restored. They are not saved in the file yet.
- dos: day 2: of 45 characters typed at the moment of the failure 0 were there again
- dos: emu2 sends a wrong code for Home; the command palette did it (edit.home)

### Power cut between Saved and the finished file

| cmmc, write: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 50165 bytes, 5.0 s after Saved |
| just after Saved (0.00 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (0.00 s after Saved) | 1 GUS says what it recovered | FAILED | it said: nothing |
| just after Saved (0.00 s after Saved) | 1 the file gets current by itself | ok | current, after 5.6 s of idling; status 'p       INS' |
| just after Saved (0.00 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (0.00 s after Saved) | 2 copied with Desk before reopening | ok | the copy: no file; Desk said: Cannot copy case.gw: the machine stopped after it was saved and before its file was complete. Open and close it once first. |
| just after Saved (0.00 s after Saved) | 2 looked at in the viewer before reopening | FAILED | STALE contents without a warning; row 2: @p Point 1. Oil was found below the second pump, and the floor around it has   # |
| just after Saved (0.00 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| just after Saved (0.00 s after Saved) | 3 GUS idles a minute and is left, the document not opened | note | the file is STALE, the old file |
| in the middle of the rewrite (2.49 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (2.49 s after Saved) | 1 GUS says what it recovered | FAILED | it said: nothing |
| in the middle of the rewrite (2.49 s after Saved) | 1 the file gets current by itself | ok | current, after 5.5 s of idling; status 'p       INS' |
| in the middle of the rewrite (2.49 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (2.49 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (2.49 s after Saved) | 2 copied with Desk before reopening | ok | the copy: no file; Desk said: Cannot copy case.gw: the machine stopped after it was saved and before its file was complete. Open and close it once first. |
| in the middle of the rewrite (2.49 s after Saved) | 2 looked at in the viewer before reopening | FAILED | STALE contents without a warning; row 2: @p Point 1. Oil was found below the second pump, and the floor around it has   # |
| in the middle of the rewrite (2.49 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| in the middle of the rewrite (2.49 s after Saved) | 3 GUS idles a minute and is left, the document not opened | note | the file is STALE, the old file |
| just after the rename (4.99 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (4.99 s after Saved) | 1 the file gets current by itself | ok | current, after 0.0 s of idling; status 'p       INS' |
| just after the rename (4.99 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 GUS says what it recovered | FAILED | it said: nothing |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 the file gets current by itself | ok | current, after 5.6 s of idling; status 'p       INS' |
| between the end of the temporary file and the rename (4.49 s after Saved) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 copied with Desk before reopening | ok | the copy: no file; Desk said: Cannot copy case.gw: the machine stopped after it was saved and before its file was complete. Open and close it once first. |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 looked at in the viewer before reopening | FAILED | STALE contents without a warning; row 2: @p Point 1. Oil was found below the second pump, and the floor around it has   # |
| between the end of the temporary file and the rename (4.49 s after Saved) | 2 opened read-only before reopening | note | not exercised: the only user is root, who may write to every file |
| between the end of the temporary file and the rename (4.49 s after Saved) | 3 GUS idles a minute and is left, the document not opened | note | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 0 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: lost; GUS said: nothing |
| typed on after Saved, cut 0 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 1 s later | 4 nothing typed later is in the file | ok | the file is STALE, the old file |
| typed on after Saved, cut 1 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gw. 10 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 1 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 nothing typed later is in the file | ok | the file is current |
| typed on after Saved, cut 5 s later | 4 the saved words are there, at most the tail is lost | ok | the words typed later: restored; GUS said: GUS ended without saving case.gw. 10 changes were restored. They are not saved in the file yet. |
| typed on after Saved, cut 5 s later | 4 after 40 s of idling the file is as saved, without the tail | ok | the file is current |

| cmmc, calc: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 30550 bytes, 0.0 s after Saved |
| - | two-stage save | note | calc saves in one piece: the file is complete when Saved shows, there is no window |

| dos, write: when | Check | Result | Seen |
| --- | --- | --- | --- |
| no failure | file rewritten in slices equals one saved in one piece | ok | 50287 bytes, 0.8 s after Saved |
| just after Saved (at once) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after Saved (at once) | 1 GUS says what it recovered | FAILED | it said: nothing |
| just after Saved (at once) | 1 the file gets current by itself | ok | current, after 1.1 s of idling; status 'p       INS+' |
| just after Saved (at once) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| just after Saved (at once) | 2 copied with Desk before reopening | ok | the copy: no file; Desk said: Cannot copy CASE.GW: the machine stopped after it was saved and before its file was complete. Open and close it once first. |
| just after Saved (at once) | 2 looked at in the viewer before reopening | FAILED | STALE contents without a warning; row 2: @p Point 1. Oil was found below the second pump, and the floor around it has   ▒ |
| just after Saved (at once) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| just after Saved (at once) | 3 GUS idles a minute and is left, the document not opened | note | the file is STALE, the old file |
| in the middle of the rewrite (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| in the middle of the rewrite (exact) | 1 GUS says what it recovered | FAILED | it said: nothing |
| in the middle of the rewrite (exact) | 1 the file gets current by itself | ok | current, after 1.2 s of idling; status 'p       INS+' |
| in the middle of the rewrite (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 batch export before reopening | ok | status 0, the same text as from the file saved in one piece |
| in the middle of the rewrite (exact) | 2 copied with Desk before reopening | ok | the copy: no file; Desk said: Cannot copy CASE.GW: the machine stopped after it was saved and before its file was complete. Open and close it once first. |
| in the middle of the rewrite (exact) | 2 looked at in the viewer before reopening | FAILED | STALE contents without a warning; row 2: @p Point 1. Oil was found below the second pump, and the floor around it has   ▒ |
| in the middle of the rewrite (exact) | 2 opened read-only before reopening | ok | the saved contents, marked as read-only |
| in the middle of the rewrite (exact) | 3 GUS idles a minute and is left, the document not opened | note | the file is STALE, the old file |
| between the end of the temporary file and the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| between the end of the temporary file and the rename (exact) | 1 GUS says what it recovered | FAILED | it said: nothing |
| between the end of the temporary file and the rename (exact) | 1 the file gets current by itself | ok | current, after 1.0 s of idling; status 'p       INS' |
| between the end of the temporary file and the rename (exact) | 1 batch export in a new session | ok | status 0, the same text as from the file saved in one piece |
| between the end of the temporary file and the rename (exact) | 2 batch export before reopening | FAILED | status 1, refused: gus write: cannot read case.gw: it was not found  |
| between the end of the temporary file and the rename (exact) | 2 copied with Desk before reopening | FAILED | Desk shows no case.gw, only CASE.GWT: to the user the document is gone until he opens it by typing its name |
| between the end of the temporary file and the rename (exact) | 2 looked at in the viewer before reopening | FAILED | Desk shows no case.gw, only CASE.GWT: to the user the document is gone until he opens it by typing its name |
| between the end of the temporary file and the rename (exact) | 2 opened read-only before reopening | note | not possible: there is no file |
| between the end of the temporary file and the rename (exact) | 3 GUS idles a minute and is left, the document not opened | FAILED | there is still no file of this name |
| just after the rename (exact) | 1 the next opening shows what was saved | ok | the saved words are on the screen |
| just after the rename (exact) | 1 the file gets current by itself | ok | current, after 1.0 s of idling; status 'p       INS' |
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
| no failure | file rewritten in slices equals one saved in one piece | ok | 33755 bytes, 0.0 s after Saved |
| - | two-stage save | note | calc saves in one piece: the file is complete when Saved shows, there is no window |

### Four users on one CMMC-68 of 64 MB

| Check | Result | Seen |
| --- | --- | --- |
| a second session opens a document that is open | ok | it is told so and may read: report.gw is being changed by ann on -, since 2027-01-04 09:00 |
| disk with room for the journal and not for the file | note | no message, status line: INS+; the word is not in the file; there are .big.gw.gj big.gw fill |
| disk is full when saving: the user is told | ok | a message: Cannot save big.gw: reading or writing failed. |
| disk is full when saving: the file is still whole | ok | 119 paragraphs are in it |
| room again: Save writes all that was typed | ok | no message, status line: INS; there are .big.gw.gj big.gw |
| 4 users at rest: inside 64 MB | ok | 18.2 MB in use with the kernel, 45.8 MB free, no swap |
| 4 users typing: inside 64 MB | ok | 18.3 MB in use with the kernel, 45.7 MB free, no swap |
| processor time while they typed | note | Plan 40 s, Notes 38 s, Calc 22 s, Write 53 s; the system's threads 21 s, the two helpers of the gate 28 s (14%), all together 203 s |
| the program is in memory once | ok | the first user took 3.27 MB, each further one 3.32 MB; file pages grew by 0.30 MB with three more users, the program text has 1.18 MB |
| private memory of a user | ok | 2.62 MB each on average (budget 3.5 MB) |
| typing in Write with four users typing (budget 100 ms at the 95th percentile) | note | OVER: median 2995 ms, 95% 5921 ms, longest 6209 ms of 224 keys |
| typing in Write, the others at rest | note | median 24 ms, 95% 71 ms, longest 85 ms of 159 keys |
| typing in Write, all four at 5 characters a second | note | median 124 ms, 95% 556 ms, longest 773 ms of 100 keys |
| typing in Write, with Plan and Notes typing | note | median 1130 ms, 95% 1856 ms, longest 2025 ms of 223 keys |
| typing in Calc, a cell every 4 s | note | median 24 ms, 95% 103 ms, longest 404 ms of 56 keys |
| typing in Write, all four typing, Calc without a pause | note | median 6733 ms, 95% 14630 ms, longest 17109 ms of 264 keys |
| typing in Calc, without a pause | note | median 11298 ms, 95% 25096 ms, longest 26770 ms of 320 keys |
| typing in Plan, all four typing | note | median 11 ms, 95% 105 ms, longest 182 ms of 170 keys |
| typing in Notes, all four typing | note | median 8 ms, 95% 84 ms, longest 152 ms of 204 keys |
| a menu in Write while the others type (budget 150 ms alone) | note | median 1723 ms, longest 1757 ms of 5, 636 bytes |

| Memory, MB | Free | Anonymous | File pages | Swap | Resident, virtual per process |
| --- | --- | --- | --- | --- | --- |
| no user | 58.97 | 71.84 | 0.03 | 0.00 |  |
| 1 user at rest | 55.70 | 73.08 | 0.57 | 0.00 | 2.82, 3.96 |
| 2 users at rest | 51.92 | 76.61 | 0.59 | 0.00 | 3.66, 3.96; 3.79, 3.96 |
| 3 users at rest | 48.36 | 79.80 | 0.84 | 0.00 | 3.79, 3.96; 3.80, 5.66; 3.79, 3.96 |
| 4 users at rest | 45.75 | 82.32 | 0.88 | 0.00 | 3.79, 3.96; 3.80, 5.66; 3.79, 3.96; 3.79, 3.96 |
| 4 users typing | 45.68 | 82.34 | 0.93 | 0.00 | 3.79, 3.96; 3.80, 5.66; 3.79, 3.96; 3.79, 3.96 |

### Audit of the Phase 2 requirements

| Verdict | Rows |
| --- | --- |
| exercised and failed | 1 |
| not built | 63 |
| not exercised | 20 |
| verified by gate | 37 |
| verified in part | 19 |

| Row | Verdict | By what, and what is missing |
| --- | --- | --- |
| DK-7 | verified by gate | Desk: Find in Files across all kinds |
| DK-10 | verified in part | a reminder comes up while GUS runs. Limits: catalogue: reminders; no list of finished jobs or of mail |
| DK-12 | verified in part | a second session opens a document that is open. Limits: no stale lock; catalogue: the holder is shown; no command to take over a lock (cmmc, host only) |
| WR-12 | verified in part | Write: an earlier version. Limits: no named version, no compare |
| WR-13 | verified by gate | Write: a comment |
| WR-14 | verified by gate | Write: suggestions, one accepted and one rejected |
| WR-16 | not exercised |  |
| WR-18 | not exercised |  |
| WR-19 | not exercised |  |
| WR-20 | not exercised |  |
| WR-21 | not exercised |  |
| WR-22 | verified by gate | Write: PDF, PostScript, PCL and text |
| CA-1 | exercised and failed (cmmc) | Calc: a number typed while the workbook is being saved; Calc: rows inserted, sorted, IF and ROUND; Calc: the budget is entered |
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
| CA-13 | verified by gate | Calc: chart, CSV out and in, print |
| SH-1 | verified by gate | Show: a deck of 12 slides |
| SH-2 | verified by gate | Show: a deck of 12 slides |
| SH-3 | verified by gate | Show: presenting all slides |
| SH-4 | verified by gate | Show: a chart taken from the sheet; Show: handouts; shell: speaker notes on paper |
| SH-5 | not exercised |  |
| SH-6 | not exercised |  |
| SH-7 | verified in part | Show: a deck of 12 slides. Limits: title, bullets, chart |
| SH-8 | not exercised |  |
| SH-9 | verified in part | Show: a chart taken from the sheet. Limits: a chart from a range; by hand, not by the dialog; catalogue: charts, with a dialog; no linked tables (cmmc, host only) |
| SH-13 | verified by gate | shell: the outline of the slides |
| CL-1 | verified by gate | Cal: the views |
| CL-2 | verified by gate | Cal: appointments |
| CL-3 | verified in part | Cal: a birthday, a series with an exception; Cal: appointments. Limits: weekly with an exception; no other rules |
| CL-4 | verified by gate | a reminder comes up while GUS runs |
| CL-5 | not exercised |  |
| CL-6 | verified by gate | Cal: import and export; Cal: the exported calendar is imported again |
| CL-7 | verified in part | Cal, Cards, Plan: printed to files. Limits: only the week page; no month, day or agenda page |
| CL-8 | verified by gate | shell: the agenda of the day |
| CL-9 | verified by gate | Cal: a birthday, a series with an exception |
| CD-1 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export |
| CD-2 | not exercised |  |
| CD-3 | verified by gate | Cards: edit, search, sort, export |
| CD-4 | verified by gate | Cards: 200 contacts imported; Cards: edit, search, sort, export |
| CD-7 | verified in part | Cal, Cards, Plan: printed to files; shell: address labels. Limits: a list and labels; catalogue: labels and lists; no envelopes |
| CD-9 | verified by gate | Cal: a birthday, a series with an exception |
| PL-1 | verified by gate | Plan: a project of 60 tasks; Plan: export |
| PL-2 | verified by gate | Plan: a project of 60 tasks |
| PL-3 | verified by gate | Plan: done, board, chart |
| PL-4 | not exercised |  |
| PL-5 | verified by gate | Plan: done, board, chart; shell: the tasks of the board |
| PL-6 | not exercised |  |
| PL-7 | verified in part | Plan: done, board, chart; shell: the tasks of the board. Limits: filters by text and by the box; no tag |
| PL-8 | verified by gate | shell: tasks as iCalendar |
| PL-9 | not exercised |  |
| PL-11 | verified by gate | Plan: a task waits for another, the dates follow; Plan: done, board, chart |
| PL-12 | verified in part | Cal, Cards, Plan: printed to files. Limits: list and board; no chart |
| PL-13 | not exercised |  |
| NT-1 | verified by gate | Notes: the daily note |
| NT-2 | verified by gate | Notes: the daily note |
| NT-3 | not exercised |  |
| NT-4 | not exercised |  |
| NT-5 | verified by gate | Notes: a quick note while writing |
| NT-9 | verified by gate | Notes: search and links |
| NT-10 | verified in part | shell: the notebook in one file. Limits: the notebook as Markdown, from the shell |
| SY-5 | verified by gate | Plan: a project of 60 tasks; Write: suggestions, one accepted and one rejected |
| SY-6 | verified in part | Write: an earlier version. Limits: see WR-12; catalogue: no authorship of single passages |
| SY-7 | verified by gate | Write: a comment |
| PR-9 | verified by gate | Write: PDF, PostScript, PCL and text |
| PR-10 | verified by gate | Calc: chart, CSV out and in, print; Show: a chart taken from the sheet |
| PR-11 | not exercised |  |
| PR-12 | verified in part | Show: handouts; shell: address labels. Limits: 4 slides to a page and labels; catalogue: handouts and labels; no envelopes |
| LT-8 | verified by gate | Write: PDF, PostScript, PCL and text |
| LT-15 | verified in part | Write: PDF, PostScript, PCL and text. Limits: Write, Show, Cal, Cards, Plan |

Not built: DK-8, DK-9, DK-11, DK-15, DK-16, DK-17, WR-15, WR-17, WR-23, WR-26, WR-27, WR-28, WR-29, WR-30, WR-31, WR-32, WR-33, CA-12, CA-14, CA-15, CA-16, CA-17, CA-18, CA-19, CA-20, CA-21, CA-23, CA-24, CA-25, CA-26, CA-27, CL-10, CL-11, CL-14, CL-15, CD-5, CD-6, CD-8, CD-11, CD-12, NT-6, NT-7, NT-8, NT-12, NT-13, SY-8, SY-18, SY-19, SY-20, PR-13, PR-14, PR-15, PR-16, PR-17, PR-18, PR-19, PR-20, LT-9, LT-10, LT-11, LT-16, AD-7, AD-8.
