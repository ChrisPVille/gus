# Gate G2: what it is, and what it found

The gate asks that one user does a week of normal work on a CMMC-68 and another on a PC, and that four users share one CMMC-68 inside 64 MB. This is a record of the gate as it was for 0.2.0-alpha1, shortened: what it found and is fixed is listed in one line each. Git has the full report with all tables up to commit b8447c4. To have the tables of a run of your own: `tests/gate/g2.sh BUILDDIR --report`.

- How to run it: [BUILD.md](../BUILD.md).
- The figures of 0.2.0-alpha2, with the budgets: [its release notes](../releases/RELEASE-0.2.0-alpha2.md), "Speed on the CMMC-68".
- What is over its budget now: [TODO.md](../TODO.md). Typing by four users has its own study, [typing-position.md](../phase3/typing-position.md). It says why one run of these figures means little.

**Verdict, 30 December 2026 (commit 922b10e, 0.2.0-alpha1): all 53 legs passed, in 681 s at 16 legs at a time. Not all response times were inside their budgets**; the gate reported those without failing. Every Phase 2 requirement that is built has a step in it. Nothing here comes from hardware: the CMMC-68 is the emulator, DOS is emu2.

## What the gate does

`tests/gate/g2.sh BUILDDIR` runs these legs; `--target`, `--day` and `--step` choose a part. The state after each day is kept, so a day can be run alone. On the CMMC-68 the kept disk holds the program too: after a change of the program run the week from Monday.

| Leg | What |
| --- | --- |
| host, cmmc, dos | One user, five days, each a session of its own that goes on with yesterday's files. All is done by keystrokes, and checked on the screen and in the files. Wednesday is on an xterm on host and CMMC-68, the other days on a VT100. Power fails on Tuesday (while typing) and on Thursday (in the background rewrite after a save) |
| users | Four users on one CMMC-68 with 64 MB: Write and Calc on the two serial lines, Plan and Notes on ptys under a helper in the guest (`g2pty.c`). Then a second session on an open document, and a full disk |
| vignettes | 15 short pieces of work with the features the week does not need, each from an empty home with its own files, on host, CMMC-68 and DOS (`g2vig.py`, `g2viga.py` to `g2vigf.py`) |
| power | The machine stops between "Saved" and the finished file, at four places, and 0, 1 and 5 s after more was typed |

Time is that of the emulated machine. DOS runs under emu2 in real time. The report the user writes has 6 pages in print, not the 10 of the plan. A file must be complete 25 s after its save, or the step fails.

Every leg has its own home and its own machine, so they run side by side; `G2_JOBS` is how many at a time (default: half of the processors). Only the five days of a week stay one after the other.

### The vignettes

A vignette is what a user does in a quarter of an hour. The way is through menus, dialogs and files, as the help describes it, and the results are checked on the screen, in the files and in the printed pages. `make gate-g2 ARGS="--vignette 4 --target host"` runs one, `--vignette 0` all.

| No | Vignette | Rows of the catalogue |
| --- | --- | --- |
| 1 | The club secretary puts the address book in order | CD-1 CD-2 CD-4 CD-5 CD-6 CD-7 CD-8 CD-12 LT-11 PR-12 |
| 2 | A letter to all members, from a template | PR-12 WR-19 WR-26 WR-27 WR-28 WR-32 |
| 3 | The bookkeeper's workbook | CA-2 CA-5 CA-6 CA-7 CA-8 CA-10 CA-12 CA-14 CA-15 CA-16 CA-17 CA-18 PR-14 |
| 4 | A forecast for next year | CA-3 CA-10 CA-19 CA-20 CA-21 CA-23 CA-24 CA-25 CA-26 CA-27 TK-12 |
| 5 | Two at the same workbook | CA-11 DK-9 DK-12 |
| 6 | A book about pumps | PR-11 PR-13 PR-15 PR-16 PR-17 PR-18 PR-19 PR-20 WR-16 WR-17 WR-18 WR-23 WR-29 WR-30 WR-31 WR-33 |
| 7 | A talk | SH-5 SH-6 SH-7 SH-8 SH-9 |
| 8 | The office calendar | CD-11 CL-3 CL-5 CL-7 CL-10 CL-11 CL-14 CL-15 |
| 9 | A fence is built: a project in Plan | DK-10 NT-12 PL-1 PL-2 PL-4 PL-5 PL-6 PL-7 PL-9 PL-11 PL-12 PL-13 |
| 10 | The notebook of the station | DK-8 NT-3 NT-4 NT-6 NT-7 NT-8 NT-10 NT-13 |
| 11 | Two machines: the office and the laptop at home | DK-16 LT-9 LT-10 LT-11 SY-8 |
| 12 | The club rules and their history | DK-11 DK-15 SY-6 SY-19 WR-12 |
| 13 | The administrator of the club's computer | AD-3 AD-7 AD-8 DK-17 LT-15 TK-15 |
| 14 | The bookkeeper checks the function sheet | CA-3 |
| 15 | The function sheet without the arithmetic card | CA-3 |

Vignettes 14 and 15 check every function of Calc: a sheet of 1,419 formulas over all 191 functions is opened, calculated, saved, and compared with results that were not computed by GUS; once with the FPU card and once with `fpu=off`. On DOS it is 1,021 formulas over the 127 functions of that edition.

On DOS the steps with features of the full edition are skipped, each with its reason in the output.

## Defects it found

Still open:

- **G2-5.** Typing with four users over the budget. It was 100 ms then. The owner has since set 165 ms for 95% of the keys with all four at 5 characters a second ([decisions.md](decisions.md)), and that is met.
- **G2-6.** The start just after the boot takes 3.1 s, the budget is 1.5 s. Started again it takes 1.3 s, which is inside.
- **G2-10, the rest of it.** An export is flushed to the disk, but the web pages of Notes (`src/notes/ntpub.c`) are closed without that.

Fixed, all before 0.2.0-alpha1. Comments in the tests name some by number.

| Id | What it was |
| --- | --- |
| G2-1 | Keys typed while "Saving" shows were dropped |
| G2-2 | DOS: a cut before the rename left no document under its name |
| G2-3 | The viewer showed the old text without a word |
| G2-4 | Room for the journal, not for the file: no message |
| G2-7 | Nothing said after a power cut |
| G2-8 | The file stayed old if the document was not opened again |
| G2-9 | The box about a full disk took keys and did not name the cause |
| G2-11 | A pasted last list item lost its bullet |
| G2-12 | Layout Chart chosen after Enter gave a bullet |
| G2-13 | A rejected letter in the file manager started the wait anew |
| G2-14 | Ctrl+W in an earlier version: message without a name |
| G2-15 | A new document without a name, in which something was typed, held up the saves of all others: 30 s on DOS, over a minute on the CMMC-68 |
| G2-16 | Export of a 20 KB document with a table as text took 17 to 22 s on the CMMC-68, since the search for fields asked for each character |
| G2-17 | The first PDF after opening took 34 s, since the print job shared idle time with work nobody waits for |
| G2-18 | DOS: the help told of things that edition does not have |

The vignettes and the runs found about 30 more without a number, in all programs. The full report has them.

## Response

The kernel of the CMMC-68 was improved by its own project on 30 December 2026 (commits 0f037d49f5b4, e5cb7698e396 and 1a64690ab17c of its sources). All figures since then need it:

- a byte to a terminal costs 493 cycles in place of 5,269 (output processing off, as GUS has it)
- the page daemon stops the machine for 60 to 140 ms at most, not 1.1 s
- disks, tapes and terminals no longer feed the entropy pool: the stirs of 36 ms every dozen transfers and the stall of 320 ms once a minute are gone

| What | Budget | Measured for alpha1 | |
| --- | --- | --- | --- |
| Start to the first screen, just after the boot | 1.5 s | 3.1 s | **over** |
| Start again, program in memory | 1.5 s | 1.3 s | inside |
| Typing in Write, all four at 5 characters a second, 95% | 100 ms | 121 to 130 ms | **over** |
| Typing in Write, all four at full speed (11 a second), 95% | 100 ms | 443 to 664 ms | **over** |
| Typing in Write, the others at rest, 95% | | 35 ms | |
| A menu in Write while the others type, median | 150 ms for one user | 322 to 430 ms | **over** |
| A menu, bytes | 600 | 588 (gate G1), 629 (users leg) | **over** by a little |
| Private memory of a user | 3.5 MB | 0.40 MB | inside |
| Four users, with the kernel | 64 MB | 10.2 MB, no swap | inside |
| The report of 6 pages, a page as PDF, as PostScript | 2 s | 2.9 s, 2.1 s | **over** |
| Open report.gw, 20 KB | 1 s for 100 KB | 2.1 s | **over** |

Four users at full speed stay over because the processor is full: of 171 s, Write took 49, Plan 34, Notes 29, Calc 11, the threads of the system 20 and the helpers of the gate 27. DR-19 is in force: background work waits for a pause, and keys typed ahead are shown together. What is left in the system is the journal: an `fsync` of a small one costs about 1.04 M cycles, 0.13 s (two writes of 8 KB to the disk). Writing the journal in place was built and measured later, and not taken ([decisions.md](decisions.md), "The journal stays as it is").

DOS: exports in the queue take 8.5 s under emu2 because emu2 sleeps 10 ms at each look at the keyboard; the program works for 0.2 to 0.4 s of it. The times on DOS say nothing about a PC.

## Not exercised

- On DOS what is only in the full edition.
- Real DOS and real hardware. emu2 ignores "commit file", so the DOS power cuts are kinder than a real disk; no write cache of a disk is part of any cut.
- DOS keys that emu2 cannot send: Alt with a digit or a shifted sign, and Home (the command palette did them).
- On DOS: the presenter view on a second terminal, and Run Command. emu2 knows no serial port, so no YMODEM there.
- Opening read-only in the power window on the CMMC-68: the only user there is root.
- A stale lock on Unix: there the lock ends with its session. On DOS it is taken over (vignette 5).
- A full disk on the host and on DOS; it is done on the CMMC-68, in the users leg, on a file system of 100 KB.
- A real print spooler: two scripts stand for `lpq` and `lprm`; the CMMC-68 system has none.
- A real Epson printer: the data for FX and LQ are read back by `tests/print/escp.py`.
- In the power leg only Write and Calc. Cards, Cal, Plan, Show and Notes have no cuts of their own.
- Four serial lines: two users are on ptys.
- A clip copied in another session (DK-8), and the two cases in which Desk refuses to make a packet (no unit test either).
