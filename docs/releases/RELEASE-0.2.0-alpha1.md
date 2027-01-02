# GUS 0.2.0-alpha1: release notes

The first alpha of GUS, an office suite in text mode for NetBSD on the CMMC-68,
for DOS PCs with an 8088 and for Unix. It is for testers: start with
`TESTING.md`, and tell us what you find with `FEEDBACK.md`.

**It has run in emulators and on Linux only.** No real CMMC-68, no real PC, no
real DOS, floppy drive, printer or modem has seen it yet.

## In it

- **Desk:** home window with recent documents, events and tasks; file manager with
  trash, viewer; search in all documents, with an index if you want one; compare two documents;
  who changed what; notifications; the print queue; archives, DOS floppies (with mtools)
  and packets of changes for another machine; settings
- **Write:** styles, tables with sums, outline, contents, index and footnotes, sections and
  columns, pictures (EPS), templates, find and replace, spelling (US English), thesaurus,
  style checker, comments, suggested changes, versions and who wrote what, mail merge,
  tables and charts linked to a workbook, books of several files, preview, printing with
  hyphenation and kerning. Reads and writes Markdown and RTF; writes TeX and troff
- **Calc:** 191 functions, formats, sorting, filters, names, charts, protection, validation,
  conditional formats, crosstabs, goal seek, links to other workbooks, array formulas, history of a cell.
  Reads and writes CSV, WK1, SYLK and dBase; reads `sc`. Uses an FPU card
- **Show:** decks written as an outline, themes, charts, tables and charts linked to a
  workbook, handouts, presenting with notes on a second terminal
- **Cards:** contacts and groups, shared books, labels and envelopes, duplicates, history, vCard, CSV
- **Cal:** repeating events with exceptions, reminders, time zones, free time, holidays,
  invitations as files, birthdays and tasks, printed pages, iCalendar
- **Plan:** list, outline, board and chart, tasks that wait for others, repeating tasks, time log
- **Notes:** short notes with tags, links, an outline, templates, a journal; web pages
- **Term:** a terminal for a serial port or a program, with XMODEM and YMODEM
- Printing as PostScript, PCL, Epson FX and LQ and plain text, in the background; PDF
  export; most of it from the command line, too
- Menus open with Alt and the marked letter: Contact is Alt+N, Chart Alt+T, Task Alt+K and Event Alt+N;
  Alt+C is Settings
- `gus --linear` writes lines instead of windows, for screen readers and braille displays
- Every change goes to a journal within seconds and comes back after a crash

`SCREENS.md` in the sources has pictures.

## Not in it

These come in later phases, and nothing in this release talks to a network:

- **Post** (mail). "Mail" in the home window stays empty, invitations are files, mail merge
  prints only
- **Base** (database), and queries of it in Write and Calc
- **The server**, several people editing one document at the same time, following another's
  cursor, and Talk. A document that is open is read-only for all others
- Typing accented letters. Names with accents from imported files are kept and printed (Latin-1)

## The DOS edition has less

The DOS edition leaves out what is too large for a PC of 640 KB. The commands are not in its
menus, or grey. Only for Unix (this includes the CMMC-68):

| Program | Not on DOS |
|---|---|
| Desk | compare, activity, search index, archives and floppies, running commands of the system; the print queue shows only the jobs of the session |
| Write | mail merge, inserting links to workbooks, books, thesaurus, style checker, Filter Through, RTF, TeX and troff; sections and pictures of a document are kept and printed, but cannot be made; a linked chart shows its title |
| Calc | history of a cell, crosstabs, goal seek and what-if tables, links to other workbooks, 64 of the functions, sparklines, WK1, SYLK, dBase and `sc`; array formulas are calculated, but cannot be entered |
| Show | tables and charts linked to a workbook (charts typed into a slide work); notes on a second terminal |
| Cards | merging duplicates, history with a contact, birthdays in Cal |
| Cal | printing, time zones, tasks of Plan, meeting notes, dialogs for free time, working hours and holidays |
| Plan | printing, iCalendar |
| Notes | journal, templates, checklists, web pages, links to other than notes |
| Commands | `gus admin`, `gus journal`, `gus migrate`, usage statistics |

## Known problems and limits

`TESTING.md` tells more, `docs/TODO.md` in the sources has all.

**Never tried on the real thing:** a CMMC-68 board and its disk and FPU card (the emulator has
all three), a PC, any real DOS, installing from real floppies, printers of any kind, a real
print spooler, modems and serial ports, mouse, CGA, EMS and XMS drivers, an 8087, network
drives, a screen reader.

**Work and files**

- After "Saved" your work is safe in the journal; the file itself is written in the next
  seconds. Until then other programs see the old one.
- Undo goes back to the opening of the document, but at most 8,000 steps (at least 4,000 if memory
  allows). A run of typing is one step.
- File formats may still change before 1.0.
- An invitation that is imported again after its cancellation brings the event back.

**Write, Show and Calc**

- Tables, links and pictures cannot be made or changed while suggesting changes.
- No joined or nested cells in tables. Letters of a mail merge make no contents or index.
- A picture is a frame with its name on the screen and in PDF and PCL; only PostScript has it.
- The thesaurus is small: 1,467 words. Spelling is US English only.
- Leaving GUS right after saving a very large workbook on the CMMC-68 shows a blank screen for
  about 13 s while the file is completed. Wait: what was saved is safe in the journal.
- Calc does not check pasted and filled cells against Validation; it marks them on request.
- WK1, SYLK, dBase and `sc` were tried with files made for the test, none of the original programs.

**The rest**

- Size descriptions can say "1 bytes".
- The CMMC-68's system has no time zone database: Cal offers only offsets from UTC there.
- RTF, TeX and troff exports do not find a style sheet that lies beside the document.
- Holidays that move with Easter are entered by hand.
- Linear mode reads a page preview as it is painted, row by row.
- A packet for another machine merges records (contacts, events, tasks); other documents are
  exchanged whole.
- DOS: a shared address book was tried with 5,000 records under emu2; expect that to be about
  the limit.
- DOS: Write can run from one floppy of 1.44 MB. It no longer fits on floppies of 720 KB;
  those install to a hard disk.

## Speed on the CMMC-68

All figures are from the emulator at 8 MHz (8 million cycles are a second), none
from the machine. They need the NetBSD kernel for the CMMC-68 of 2026-12-30 (1a64690ab17c) or later:
terminal output costs a tenth of what it did, and two long stalls are gone. Where two figures
stand, two runs differed. How fast a PC is, is not known: the DOS emulator says nothing about it.

<!-- table gate-g1: from the output of make gate-g1 -->

| Write (gate G1, 2026-12-30) | Cycles | Budget | |
|---|---:|---:|---|
| 20-page report as PostScript, a page | 9,200,000 to 9,600,000 | 16,000,000 | met |
| The same as PDF, a page | 11,200,000 to 11,600,000 | 16,000,000 | met |
| The same as PCL, a page | 9,200,000 to 9,600,000 | 16,000,000 | met |
| A character at the end of a line | 112,800 to 114,400 | 200,000 | met |
| A character in the first of 4 lines | 165,600 to 170,800 | 200,000 | met, but 2 or 3 of 10 batches are over |
| The File menu | 848,000 to 896,000 | 1,200,000 | met |
| Open 100 KB | 8,768,000 to 8,896,000 | 8,000,000 | **over** |
| Find at the end of 250 KB | 10,352,000 to 10,528,000 | 12,000,000 | met |

<!-- end gate-g1 -->

Single characters take longer now and then, when the system does its own work.

| A week of work, and four users (gate G2, 2026-12-30) | Measured | Budget | |
|---|---:|---:|---|
| Start, just after the machine was started | 3.1 s | 1.5 s | **over** |
| Start again | 1.3 s | 1.5 s | met |
| Typing, one user: median, 95% of the keys | 19 ms, 35 ms | 25 ms | **over** at 95% |
| Four users typing 5 characters a second: 95% | 121 to 130 ms (126) | 100 ms | **over** |
| Four users typing at full speed (11 a second): median | 79 to 170 ms (397) | | |
| The same: 95% | 443 to 664 ms (1,125) | 100 ms | **over** |
| A menu while three others type: median | 0.32 to 0.43 s (0.96) | 0.15 s for one user | **over** |
| The same: longest | 0.34 to 0.79 s (1.87) | 0.15 s for one user | **over** |
| Calc without a pause while three others type: median | 0.29 to 0.52 s (1.8 to 5.2) | | |
| The same: 95% | 1.2 to 1.8 s (5.5 to 6.4) | 100 ms | **over** |
| PDF of a 6-page report with a table, a page | 2.9 s | 2 s | **over** |
| The same as PostScript, a page | 2.1 s | 2 s | **over** |
| Memory of four users with the system | 10.2 MB | 64 MB | met |

In brackets: before the kernel was improved. The times of four users vary from run to run.

<!-- table bench: from docs/TODO.md -->

| Others over budget, measured on 2026-12-29, not repeated | Cycles | Budget |
|---|---:|---:|
| Calc: open 1,000 formulas | 9,900,000 | 8,000,000 |
| Calc: scroll a page | 2,500,000 | 2,400,000 |
| Cards: open 2,000 contacts, the first time | 11,300,000 | 8,000,000 |
| Cal: open a month with 2,000 events in the file, the first time | 15,300,000 | 8,000,000 |
| Plan: open 2,000 tasks, the first time | 16,600,000 | 8,000,000 |
| Show: open 50 slides | 10,500,000 | 8,000,000 |

<!-- end bench -->

## Upgrading

There is nothing to upgrade from. A later version may not read what this one
wrote: keep copies, and export what must last (PDF, Markdown, CSV, vCard, iCalendar).

## Files

| File | For |
|---|---|
| `gus-0.2.0-alpha1-dos.zip` | DOS, a hard disk with 2.5 MB free; the archive fits on one 1.44 MB floppy |
| `gus-0.2.0-alpha1-dos-144-diskN.img` | DOS, 2 floppies of 1.44 MB to install from; they also make a floppy that Write runs from |
| `gus-0.2.0-alpha1-dos-720-diskN.img` | the same on 3 floppies of 720 KB, to install only |
| `gus-0.2.0-alpha1-cmmc68-netbsd.tar.gz` | NetBSD on the CMMC-68 |
| `gus-0.2.0-alpha1-host-linux-x86_64.tar.gz` | Linux on a 64-bit PC |
| `gus-0.2.0-alpha1-src.tar.gz` | the sources |

The checksums (SHA-256) are in `SHA256SUMS`, which `make dist` writes. They
cannot stand here, since this file is in the archives.

## How to report

Fill in `FEEDBACK.md` (DOS: `FEEDBACK.TXT`), one entry for each finding, and return it
as `TESTING.md` says at its end. Lost or damaged work comes first.

GUS is free software under the GNU General Public License, version 3, and
comes with no warranty. `LICENSES.md` lists the parts by others.
