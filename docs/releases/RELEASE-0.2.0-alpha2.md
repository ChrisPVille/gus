# GUS 0.2.0-alpha2: release notes

The second alpha of GUS, an office suite in text mode for NetBSD on the CMMC-68,
for DOS PCs with an 8088 and for Unix. It has the same programs as the first. What changed is
how they are used: keys, menus, messages, dialogs and letters with accents. It is for testers:
start with `TESTING.md`, and tell us what you find with `FEEDBACK.md`.

**It has run in emulators and on Linux only.** No real CMMC-68, no real PC, no
real DOS, floppy drive, printer or modem has seen it yet.

## Before you upgrade from 0.2.0-alpha1

**Save and close all documents in 0.2.0-alpha1 before upgrading: recovering alpha1's unsaved
work on a document typed in UTF-8 can put changes at shifted places.**

- Keep copies. Documents of 0.2.0-alpha1 are read. Text documents (`.gw`, `.gs`) with accents are
  written in UTF-8 from now on. 0.2.0-alpha1 opens them without damage, but shows two signs for each accent.
- **Ctrl+W closes the window now. It no longer saves.** See the next table. The first time GUS says so
  and names the key of Save.
- If your `gus.ini` says `keymap=cua` or `keymap=vt100`, you keep the old keys. Take the line out, or
  choose Modern in Settings, to have the new ones.

## The keys have changed

The usual keys of other office programs are the default in every program, on every terminal.
The keys you are most likely to miss:

| What | 0.2.0-alpha1 | Now | On a VT100 |
|---|---|---|---|
| Save | Ctrl+W | **Ctrl+S** | Esc - |
| Close the window | Ctrl+F4 (VT100: Esc -) | **Ctrl+W**, Ctrl+F4 | Ctrl+W |
| Leave GUS | Alt+X | **Ctrl+Q**, Alt+X | Esc X |
| New contact, event, task, note | F7 or Ins; Ctrl+N in Notes | **Ctrl+N** or Ins in all four | Ctrl+N |
| Replace | Alt+/ | **Ctrl+H** | Ctrl+\ |
| Find next | F3, Alt++ | F3, **Alt+/** | Esc / |
| Go to | F5 | **Ctrl+G**; F5 but for Show | Ctrl+G |
| Undo | Ctrl+Z, Alt+Backspace | Ctrl+Z only | Ctrl+Z |
| Delete the word on the left | Ctrl+Backspace, Alt+B | Ctrl+Backspace, **Alt+Backspace** | Esc Backspace |
| Italic | Ctrl+T | **Ctrl+I**, Ctrl+T | Ctrl+T |
| Typewriter | Ctrl+K | **Alt+=** | Esc = |
| Bullets, numbers | Alt+L, Alt+N | **Alt+B, Alt+.** | Esc B, Esc . |
| Print preview | Ctrl+F9 | **Ctrl+F2** | Esc 9 |
| Reject a suggestion | Ctrl+G | **Alt+:** | Esc : |
| Present in Show | Alt+S | **F5** | Esc 5 |
| New slide in Show | Alt+I | **Ctrl+M**, Alt+I | Esc I |
| New chart in Calc | F11 | **Alt+F1**, Alt+B | Esc B |
| Sum in Calc | Alt+A | **Alt+=** | Esc = |
| Whole rows, whole columns in Calc | Alt+R, Alt+C | **Alt+O, Ctrl+Space** | Esc O, Esc U |
| Show all notes | Ctrl+U | **Ctrl+A** | Ctrl+A |

Menus show the key of each command that has one, as your terminal can send it.

**To have the old keys back:** Settings (Desk, Alt+C), Key map, Classic. Or the line
`keymap=classic` in `gus.ini`. One key stays new there: Ctrl+A for all notes. The maps for WordStar and 1-2-3 are still there.

- **Esc** closes a whole menu at once; Left closes one level. Where there is an Alt key, Esc alone also drops a
  selection, clears a search in a list, and closes help. On a VT100 Esc and then a key is still
  Alt and that key, now without hurry; Esc pressed twice is Esc itself.
- **Ctrl+S and Ctrl+Q on a VT100 or VT220** stop and start the screen, as they always did on a serial line. GUS
  now handles this itself. When the screen goes on, the last line says what had
  happened and which key saves. Settings, Flow control, changes it.

## What is new

**On every screen**

- The last line has one form in all programs: keys on the left, then the place, and at the end what has
  become of your work: Changed, Saving, Saved, Not saved, Read only. The signs `*`, `+` and `!` are gone.
  A message has the whole line.
- Write shows the style by name and the formatting at the cursor in letters: b i u t x su ss. A selection shows both ends,
  as in Col 12-25. Calc shows the range, its size and its sum.
- Marks in the View menu of Write, Show and Notes shows the formatting in the text itself, with the same letters, so it can be
  read without colour.
- All colours can be told apart on the usual palettes. The button that Enter presses is marked `<<  OK  >>`, not by colour
  alone.
- Every field and button of a dialog has a marked letter. Without an Alt key: PF1, then the letter.
- The mouse: one click selects, a double click opens. Where a list is there only to choose from, one click is enough. A second click
  on the name of a menu closes it.
- New View in the Window menu (New Window before) shows a document twice, and says that it is one document. Move
  and Size work for every window.
- A box shows how far long work is, such as opening, importing and exporting, and Esc stops it.
- Help: F1 on a line of a menu or in a dialog opens the page about it. Help, About GUS has the version.

**Your work**

- **A document that was never saved comes back after a crash**, a power cut or a lost connection.
  The home window says how many there are. Enter there opens or discards them.
- Cards, Cal and Plan save by themselves after each change, as Notes does.
- File dialogs begin in the directory where GUS was started; if that is your home directory, in GUS's own.
- The File Manager copies and moves whole directories.
- DOS: long file names are used where the system has them, as in Windows 95.

**Letters with accents**

- They can be typed: as the keyboard sends them, or on any terminal with Ctrl+] and two signs, such as `e` and `'`. The
  accessory Characters (Alt+F8) has all 218 characters of GUS with their names.
- A character that your screen does not have is shown by one that looks like it, underlined. The last line names it. In
  the file and on paper it is right.
- GUS asks the terminal what it can show. Settings, Character set, overrules it.
- Imports read UTF-8 and the sets of Windows and DOS. Exports of tables and plain text let you choose.

**Export**

- One export dialog in all programs, with a list of the types by name.
- A chart of Calc or Show can be written as a picture: PDF, EPS, BMP or PBM; on Unix also PCX and XBM.

**In the programs**

- **Calc:** a box helps while you type a formula: functions that begin so, then the arguments. A formula that gives a date or
  an amount shows it as one. F11 no longer makes a chart; on Unix it is the page of the journal, as everywhere.
- **Write:** Tab and Shift+Tab at the start of a list item change its level. The preview scrolls sideways. Generated text is
  not checked for spelling.
- **Notes:** Insert Link (Ctrl+K) lists the titles. Find looks into the texts, too.
- **Cards, Cal, Plan:** dates can be typed in many ways, such as `12 Mar` or `tomorrow`. Settings, Date order, says how 12/3 is meant.
- **Show:** a chart or a linked table is one readable line in the outline. Page Down shows the next slide complete.
- **Term:** the answer of the other side appears at once; before, it could take 0.3 s after each key.
- **Desk:** tasks that are due soon, with their dates. The Mail section is hidden until there is mail.

**Statistics, on by default (Unix).** GUS counts which commands you use, how long opening takes and how much memory is used. It
stays on your machine, in `~/.gus/stats.txt`, and is never sent. It has no names and no contents of documents. To stop it:
Desk, Tools, Usage Statistics, and take the mark off Store statistics.

`SCREENS.md` in the sources has pictures.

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
- `gus --linear` writes lines instead of windows, for screen readers and braille displays
- Every change goes to a journal within seconds and comes back after a crash

## Not in it

These come in later phases, and nothing in this release talks to a network:

- **Post** (mail). Invitations are files, mail merge prints only
- **Base** (database), and queries of it in Write and Calc
- **The server**, several people editing one document at the same time, following another's
  cursor, and Talk. A document that is open is read-only for all others

## The DOS edition has less

The DOS edition leaves out what is too large for a PC of 640 KB. The commands are not in its
menus, or grey. Only for Unix (this includes the CMMC-68):

| Program | Not on DOS |
|---|---|
| Desk | compare, activity, search index, archives and floppies, running commands of the system; the print queue shows only the jobs of the session |
| Write | mail merge, inserting links to workbooks, books, thesaurus, style checker, Filter Through, RTF, TeX and troff; sections and pictures of a document are kept and printed, but cannot be made; a linked chart shows its title |
| Calc | history of a cell, crosstabs, goal seek and what-if tables, links to other workbooks, 64 of the functions, sparklines, WK1, SYLK, dBase and `sc`; array formulas are calculated, but cannot be entered; charts as PCX and XBM |
| Show | tables and charts linked to a workbook (charts typed into a slide work); notes on a second terminal; charts as PCX and XBM |
| Cards | merging duplicates, history with a contact, birthdays in Cal |
| Cal | printing, time zones, tasks of Plan, meeting notes, dialogs for free time, working hours and holidays |
| Plan | printing, iCalendar |
| Notes | journal, templates, checklists, web pages, links to other than notes |
| Settings | Esc key and Flow control, which a PC does not need |
| Commands | `gus admin`, `gus journal`, `gus migrate`, usage statistics |

## Known problems and limits

`TESTING.md` tells more, `docs/TODO.md` in the sources has all.

**Never tried on the real thing:** a CMMC-68 board and its disk and FPU card (the emulator has
all three), a PC, any real DOS, installing from real floppies, printers of any kind, a real
print spooler, modems and serial ports, mouse, CGA, EMS and XMS drivers, an 8087, network
drives, a screen reader. New in this release, and also never tried there:

- accents on a real VT220, VT320 or VT420, and its Compose key: we sent what the manuals say
- stopping and starting the screen (Ctrl+S, Ctrl+Q) on a real VT100 at full speed
- long file names on a real DOS that has them: only a simulated one was at hand
- national keyboards on a real PC

**Found by a scripted review of this build, and not put right yet**

A second review without documentation went through every program on a colour xterm, a monochrome VT100 and
DOS, with the mouse. Its 164 observations are in `docs/UX-OBSERVATIONS-2.md`, with boxes to tick. What changed or
lost text without saying so has been put right in this release. Still as the review found it:

- Alt and a letter opens different menus in different programs (Format is Alt+T; Tools is Alt+L in some and Alt+T in others).
- On the home window a letter such as `c` goes round the programs that begin with it.
- The wheel of the mouse does nothing in Calc and moves the cursor in Write.
- Home and End change a closed list in a dialog.
- A burst of typed characters that GUS cannot hold is taken for pasted text and kept as tags such as `{u+0141}`.
- After a slide was moved and the move undone, the highlight in the list may be on the slide beside it.

**Accents are not finished**

- Sorting and searching do not know them yet: a name that begins with an accented letter comes after Z, and Find
  takes the small and the capital letter with an accent for two.
- Address books, calendars, plans and workbooks are still stored in the set of Windows (code page 1252), not in UTF-8.
- There are 218 characters, enough for the languages of Western Europe. Others, such as those of Greek, Polish or Czech, cannot be typed.
- Term does not translate: an accent goes to the other side as one byte of Latin-1.
- File names with accents are shown byte by byte.

**Work and files**

- After "Saved" your work is safe; after "Saving" it is safe, too, but the file itself is still being written, in the next
  seconds. Until then other programs see the old one.
- Undo goes back to the opening of the document, but at most 8,000 steps (at least 4,000 if memory
  allows). A run of typing is one step.
- At most 16 documents without a name are kept after a crash.
- File formats may still change before 1.0.
- An invitation that is imported again after its cancellation brings the event back.

**Write, Show and Calc**

- Tables, links and pictures cannot be made or changed while suggesting changes.
- No joined or nested cells in tables. Letters of a mail merge make no contents or index.
- A picture is a frame with its name on the screen and in PDF and PCL; only PostScript has it.
- Bold, italic and underlined text looks different from one terminal to the next. The letters on the last line
  and Marks say what it is.
- The thesaurus is small: 1,467 words. Spelling is US English only, and passes over words with accents.
- Leaving GUS right after saving a very large workbook on the CMMC-68 shows a blank screen for
  about 13 s while the file is completed. Wait: what was saved is safe in the journal.
- Calc does not check pasted and filled cells against Validation; it marks them on request.
- Calc on DOS can read from the disk between two keys when dates, percentages, texts, sums and `IF` are entered in turn. With
  entries of a few kinds it does not.
- WK1, SYLK, dBase and `sc` were tried with files made for the test, none of the original programs.

**The rest**

- Programs that GUS starts (tar, gzip, mtools, Filter Through) show no progress and cannot be stopped with Esc.
- Writing the usage statistics takes one step of about 0.15 s on the CMMC-68, after 3 s without a key. A key pressed just then waits for it.
- Size descriptions can say "1 bytes".
- The CMMC-68's system has five time zones: UTC, Berlin, New York, Tokyo and Sydney. Cal offers only
  these and offsets from UTC there.
- RTF, TeX and troff exports do not find a style sheet that lies beside the document.
- Holidays that move with Easter are entered by hand.
- Linear mode reads a page preview as it is painted, row by row.
- A packet for another machine merges records (contacts, events, tasks); other documents are
  exchanged whole.
- DOS: a shared address book was tried with 5,000 records under emu2; expect that to be about
  the limit.
- DOS: Write no longer fits on one floppy of 1.44 MB. It runs from two, on a PC with two such drives. To make them copy the GUS disks
  into a directory of a hard disk and start `INSTALL /F` there, which makes both in one drive, or `INSTALL /F:A:,B:`.
  Floppies of 720 KB only install to a hard disk.

## Speed on the CMMC-68

All figures are from the emulator at 8 MHz (8 million cycles are a second), none
from the machine. They need the NetBSD kernel for the CMMC-68 of 2026-12-30 (1a64690ab17c) or later.
How fast a PC is, is not known: the DOS emulator says nothing about it.

<!-- table gate-g1: from the output of make gate-g1 -->

| Write (gate G1, 2027-01-01) | Cycles | Budget | |
|---|---:|---:|---|
| 20-page report as PostScript, a page | 9,600,000 | 16,000,000 | met |
| The same as PDF, a page | 11,600,000 | 16,000,000 | met |
| The same as PCL, a page | 9,600,000 | 16,000,000 | met |
| A character at the end of a line | 120,800 | 200,000 | met |
| A character in the first of 4 lines | 160,400 | 200,000 | met, but 2 of 10 batches are over |
| A character before 20 stand-ins for accents, in 4 lines | 193,600 to 202,000 | 200,000 | **on the limit**: 4 to 6 of 10 batches are over |
| The same, all 20 in the line that is typed in | 206,400 to 212,400 | 200,000 | **over** |
| The File menu | 976,000 | 1,200,000 | met |
| Open 100 KB | 8,664,000 to 9,520,000 | 8,000,000 | **over** |
| Find at the end of 250 KB | 9,520,000 | 12,000,000 | met |

<!-- end gate-g1 -->

Single characters take longer now and then, when the system does its own work.

| A week of work, and four users (gate G2, 2027-01-01) | Measured | Budget | 0.2.0-alpha1 | |
|---|---:|---:|---:|---|
| Start, just after the machine was started | 3.1 to 3.5 s | 1.5 s | 3.1 s | **over** |
| Start again | 1.3 to 1.4 s | 1.5 s | 1.3 s | met |
| Typing, one user: median, 95% of the keys | 19 ms, 36 ms | 25 ms | 19 ms, 35 ms | **over** at 95% |
| Four users typing 5 characters a second: 95%, mean of 32 runs | 130 ms | 100 ms | 117 ms | **over** |
| Four users typing at full speed (11 a second): median, mean of 32 runs | 191 ms | | 153 ms | |
| The same: 95% | 852 ms | 100 ms | 747 ms | **over** |
| A menu while three others type: median, mean of 32 runs | 0.46 s | 0.15 s for one user | 0.39 s | **over** |
| The same: longest | 0.77 s | 0.15 s for one user | 0.73 s | **over** |
| Calc without a pause while three others type: median, mean of 32 runs | 0.57 s | | 0.33 s | |
| The same: 95% | 1.7 s | 100 ms | 1.3 s | **over** |
| PDF of a 6-page report with a table, a page | 3.1 s | 2 s | 2.9 s | **over** |
| The same as PostScript, a page | 2.2 s | 2 s | 2.1 s | **over** |
| Memory of four users with the system | 10.3 MB | 64 MB | 10.2 MB | met |

Four users typing are slower than in 0.2.0-alpha1, by about a quarter in the median and a seventh at the 95th percentile. One run
says little, for the times depend on which keys of the four fall together: at full speed the median was 103 to 269 ms in this version and
84 to 263 ms in 0.2.0-alpha1. So both were run 32 times with the users shifted against each other, on the same emulator. The processor is
full while four type, so a little more work makes the waits much longer: this version takes about 1% more processor time for the
same keys. No single new feature is the cause: without the usage statistics, flow control, locks or the journals of unsaved
documents the times were the same within the error. The other rows are from one run.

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

## Files

| File | For |
|---|---|
| `gus-0.2.0-alpha2-dos.zip` | DOS, a hard disk with 3 MB free; the archive fits on one 1.44 MB floppy |
| `gus-0.2.0-alpha2-dos-144-diskN.img` | DOS, 2 floppies of 1.44 MB to install from; they also make the two floppies that Write runs from |
| `gus-0.2.0-alpha2-dos-720-diskN.img` | the same on 3 floppies of 720 KB, to install only |
| `gus-0.2.0-alpha2-cmmc68-netbsd.tar.gz` | NetBSD on the CMMC-68 |
| `gus-0.2.0-alpha2-host-linux-x86_64.tar.gz` | Linux on a 64-bit PC |
| `gus-0.2.0-alpha2-src.tar.gz` | the sources |

The checksums (SHA-256) are in `SHA256SUMS`, which `make dist` writes. They
cannot stand here, since this file is in the archives.

## How to report

Fill in `FEEDBACK.md` (DOS: `FEEDBACK.TXT`), one entry for each finding, and return it
as `TESTING.md` says at its end. Lost or damaged work comes first.

GUS is free software under the GNU General Public License, version 3, and
comes with no warranty. `LICENSES.md` lists the parts by others.
