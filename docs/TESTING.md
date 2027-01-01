# Testing GUS 0.2.0-alpha1

GUS is an office suite in text mode. This is an alpha: the programs work on
their own and are ready to be tried, not to be relied on.

- **In it:** Desk (home window, file manager), Write, Calc, Show, Cards, Cal, Plan, Notes
  and Term (a terminal); printing to PostScript, PCL, Epson and plain text, and PDF files.
- **Not in it:** anything over a network, Mail, Base and Talk. "Mail" in the
  home window stays empty.
- **The DOS edition has less** than the one for Unix. The release notes list what.
  What says "Unix" below is not in it.

## What it was tested on

- the CMMC-68 **emulator** with NetBSD, not a real CMMC-68, disk or FPU card
- **emu2**, an emulator for DOS programs, not a real DOS or a real PC
- Linux on a PC (the development machine)

If you have a real CMMC-68, a real disk, a real DOS machine or a real terminal,
that is what we ask you to use. All speeds given here come from the emulator.

## Keep copies

Keep a copy of every document that matters, outside of GUS. File formats may
still change before version 1.0.

- Everything you do is noted in a journal beside the document within seconds:
  `.NAME.gj`, on DOS a file such as `REPORT.GWJ`. After a crash open the document
  again: your work comes back. Do not delete the journal while you need it.
- A document that you never saved comes back, too: after a crash the home window says
  "1 unsaved document from last time". Enter on that line shows the list.
- When GUS says "Saved" your work is safe in the journal. The document file
  itself is written in the next seconds while you pause; the status line shows `+`
  until that is done, or `!` if it cannot be written. (`*` means changes that are not saved.)
  **If you copy a document with other tools, first close it or wait until the `+` is
  gone.** After a power cut in between start GUS once before you copy it: it completes the
  file within a minute or so.

## Start

DOS, from floppies (2 of 1.44 MB, or 3 of 720 KB): insert disk 1, type `A:` and `INSTALL`.
DOS, from the archive: unpack, go to `GUS`, type `GUS`. Unix: unpack, `./rungus`. The
README in each archive says how to install it.

| | PC, xterm | VT100 |
|---|---|---|
| Menu | F10 | PF1 |
| Help | F1 | PF2 |
| All commands: type a part of the name | Alt+F10 | PF4 |
| Home window, all windows | Alt+G, Alt+0 | Esc G, Esc 0 |
| Save, undo | Ctrl+S, Ctrl+Z | Esc -, Ctrl+Z |
| New contact, event, task, note | Ctrl+N or Ins | Ctrl+N |
| Close the window | Ctrl+W | the same |
| Leave | Ctrl+Q or Alt+X | Esc X |

Alt and the marked letter of a menu opens it: Alt+F is File, in Cards Alt+N is Contact, in Cal Alt+N is Event,
in Plan Alt+K is Task and Alt+T Chart. Without an Alt key press Esc, then the letter. Menus always show the keys of
your terminal.

**Terminal type.** GUS takes it from `TERM`: vt100, vt102, vt220, ansi, xterm,
screen, tmux, rxvt, linux. If the screen looks wrong, set it yourself:
`GUSTERM=vt100 gus`, or Terminal type in Settings (Desk, Alt+C), which counts from
the next start. Ctrl+L paints a garbled screen anew.

**Keys.** The default key map, `modern`, has the keys of other office programs. Those of the
versions before are the map `classic` (Settings, Key map). A VT100 or VT220 on a line keeps
Ctrl+S and Ctrl+Q for itself; help (Keys of a VT100 or VT220) tells more, and the setting
Flow control changes it.

**Screen reader or braille display:** `gus --linear` writes lines instead of windows. Ctrl+6
(Ctrl and `^`) says again where you are; the help has more ("Lines for Screen Readers").

## Fifteen minutes for each program

The sample documents are in `SAMPLES` (DOS) or `share/examples/gus` (Unix).
Work on copies.

**Desk.** Open the file manager from the last line of the home window. Copy the
samples to a directory of your own (Space tags, F5 copies). Look at a file (F3), show the tree
(F9), delete a file and find it in `gus/trash`. Search all documents for "tank"
(Alt and `\`). Change the theme in Settings. After printing or exporting something look at
Notifications and Print Queue (View). Unix: pack the copies into an archive (File, Pack and
Exchange), compare two documents (Tools, Compare).

**Write.** Open `report.gw`. It has a table with a sum, a table linked to `budget.gc`, two
suggestions and a comment. Type a paragraph, make a heading (Alt+1), something bold
(Ctrl+B). Check the spelling (F7). Go to the suggestions (Alt+]), accept one
(Alt+") and reject one (Alt+:). Make a table (Format, Table, New; Tab goes to the next
cell), type `=SUM(ABOVE)` in a cell of the last row. Look at the outline (View, Outline, or
Shift+F2; Esc % on a VT100), move a section with it. Look at the preview (Ctrl+F2), export a PDF.
Save, change something, then compare with the version before (File, Document, Versions).
Unix: change a number in `budget.gc`, save it, then Tools, Document, Refresh Links.

**Calc.** Open `budget.gc`. Change a number and watch the totals. Type
`=SUM(` and choose the cells with the arrow keys. Copy a formula down (Ctrl+D). Sort the
table (Data). Look at the chart (Data), make one of your own (Alt+F1).

**Show.** Open `deck.gs`. It has a chart and, linked to `budget.gc`, a table (on DOS a frame with
its description). Add a slide (Ctrl+M, or Alt+I) with a few bullets, look at it (F6),
change the order in the list (F9). Present (F5; Space goes on, Esc
ends). Print handouts to a file.

**Cards.** Open `contacts.grf`. Type the first letters of a name, change a contact, add
one (Ctrl+N), undo it. Find by a part of a number (Ctrl+F). Look at the group "Garden board".
Print labels to a file. Import your own contacts (.vcf).

**Cal.** Open `calendar.grf` and go to October 2026 (g). Switch between day, week,
month and agenda (d w m a). "Garden work" is a series with one date left out and one at another
time. Add an event that repeats every second week, then change
only one of its dates. Set a reminder two minutes ahead and go on working in Write.

**Plan.** Open `plan.grf`. Switch between list, outline, board and chart
(1 2 3 4). Add a task in one line: `Call Orsina /friday #phone !high`. Mark one as
done (Space). Say what must come first (Ctrl+D), then Schedule (Chart).

**Notes.** Write a few notes, with a link to another in double brackets. Take a
quick note from Write (Alt+!). Find by typing. The sample notes go into `gus/notes/general`
(DOS: `GUSDATA\NOTES\GENERAL`); some of them link to each other.

**Term.** Open it from the last line of the home window and make a connection: a serial port, on
Unix also a command such as a shell. F10 opens the menu, all other keys go to the other side.

## Settings, and starting over

| | Unix | DOS |
|---|---|---|
| Settings (`gus.ini`), your keys (`keys.gk`), your words | `~/.gus` | `GUSCFG` |
| Contacts, calendar, tasks, notes, trash | `~/gus` | `GUSDATA` |

On DOS both are below the directory of GUS.EXE, or below the one that `GUSHOME` names. The
archive has a sample `gus.ini` with all that matters. To reset the settings leave
GUS and rename the settings directory; your data is in the other one.

On a CMMC-68 with an FPU card formulas use it. `fpu=off` in `gus.ini` calculates
without it. `fpu.functions=off` keeps only SIN, LN, powers and the like off the
card: slower, but the last digits are then the same on every machine. If results with
and without the card differ, that is a finding we want.

## Known problems and limits

Speeds are of the emulated CMMC-68 at 8 MHz.

- **Slow on the CMMC-68:** GUS starts in 1.3 s, in 3.1 s just after the machine did. Opening
  100 KB in Write takes a little over 1 s; a workbook with 1,000 formulas 1.2 s, saving it to
  a new file 6 s; 2,000 contacts 1.4 s, 2,000 events or tasks 2 s the first time, 50 slides 1.3 s.
  Importing 2,000 events takes 44 s, 1,336 tasks 44 s. A page of a PDF takes 3 s, in the background.
- **Several users:** with four people typing at full speed at the same time most letters take less than 0.2 s to
  appear, one in twenty 0.4 to 0.7 s and more, and a menu 0.3 to 0.8 s. This changes from one time to the next.
- **The system matters:** these times are with the NetBSD kernel for the CMMC-68 of 2026-12-30. An older one stops
  everything for up to 0.3 s about once a minute, now and then for 1 s, and is slower at the terminal.
- **Leaving after a save:** right after a very large workbook was saved, leaving GUS shows a blank screen for about
  13 s on the CMMC-68, while the file is completed. Wait for it.
- **DOS, memory:** about 4,000 contacts or events, or 3,000 tasks, open in one
  file (measured under emu2 with 218 KB free for data); a shared address book was tried with 5,000.
- **DOS, never seen working:** CGA, mouse, 43 and 50 lines, the printer and
  serial ports, an 8087, EMS and XMS memory, installing from real floppies, and the save in two stages on a real disk.
- **DOS, shared drives:** each PC needs its own name (`SET GUSHOST=...`), or it takes
  the locks of the others for old ones. A lock can stay behind after a crash.
- **Memory full:** a message may fail to appear, which counts as Cancel.
- **Accents:** letters with accents are typed as the keyboard sends them, if the terminal uses UTF-8 or
  Latin-1, or the PC code page 437, 850 or 858.
  On every terminal Ctrl+] and two signs type one: Ctrl+] e ' for e acute. (telnet takes Ctrl+] for itself: there
  use Ctrl+_ and then M.)
  GUS asks a terminal what it has; Settings, Character set, overrules it.
  Never tried on a real terminal of DEC: a VT220 should show accents as it stands, and its Compose key type
  them; a VT320 or VT420 those of Latin-1 (also x and division signs); with "DEC, 7 bits" both over a line of 7
  bits; and a VT100 the signs for degree, plus-minus and pound. After GUS has ended the terminal should be as before.
  Never tried on a real PC: national keyboards (MODE CON CP, KEYB) under each of the three code pages:
  each key should give its own letter, in the text and in a file name.
- **Write:** tables have no joined or nested cells. Tables, links and pictures cannot be made or
  changed while suggesting changes. A picture is a frame with its name but for PostScript.
  Two footnotes need a space between them. The spelling is US English, the thesaurus small.
  Letters of a mail merge make no contents or index. Undo keeps the last 4,000 to 8,000 steps
  since the document was opened.
- **Calc:** pasted and filled cells are not checked against Validation, only marked; names stand for ranges only.
- **Cards, Cal:** nothing is sent by mail: invitations are files. An old invitation imported after its
  cancellation brings the event back. Holidays that move with Easter are entered by hand.
- **Plan:** the outline cannot be folded, Find looks at titles only.
- **Exports:** RTF, TeX and troff do not find a style sheet that lies beside the document.
- **Cal on the CMMC-68:** its system has no time zone database, so only offsets from UTC can be chosen.
- **Sizes** can be given as "1 bytes".
- **Linear mode:** a page preview is read row by row, as painted.
- **Unix, links:** saving a document through a symbolic link replaces the link.
- Documents on NFS and printing through a real spooler are untested.

## Please try, where nothing is lost by it

What an emulator cannot show, on a copy of a document:

- Switch the power off just after "Saved", and once more while the `+` is there.
  Is the document in Desk again, with what you saved? On DOS, are files such as
  `REPORT.GWB` or `REPORT.GWT` left beside it?
- The same just after "Exported": can the file be read?
- Unix: print a sheet of labels and an envelope with Mail Merge (Tools menu, Document): do the texts sit where
  they should on your printer's paper?
- Unix: print a document with a picture (Format, Insert, Picture: an EPS file) on a PostScript
  printer, and one with two columns and a table over two pages on any printer. Is all of it
  where Preview shows it?
- Print to a dot matrix printer with "Epson FX" or "Epson LQ" in the Print dialog.
- Print a page with accents (from the table of characters, or an imported file) on a LaserJet, an Epson
  or a line printer. Are they right? If not, does another `print.charset` in `gus.ini` help
  (Settings in the help of Desk)?
- Fill the disk (a floppy will do) and go on typing, then save. Do you learn what is
  wrong, do no keys get lost, and does it recover when there is room again?

On a real PC with DOS:

- Install from the floppies, 1.44 MB or 720 KB, once all of it and once with Calc alone. Do the
  disks read, and does everything start that you chose?
- `INSTALL /F` makes a floppy of 1.44 MB that Write runs from (720 KB is too small for it).
  Write a page with it. We estimate 11 s of loading to open a document and as much to
  save it. How long does it take?
- Print to `LPT1` and `COM1`, plain text and PostScript. Then with the printer switched
  off or without paper: are you told, can you cancel, does it go on after that?
- An envelope from Cards (Print, Envelopes), on a printer of any kind and system: does the
  address stand where it should, and does the printer ask for the right paper?
- Change and save a workbook, and at once open the same file in a second window, which can only
  read: does it show what was saved? (The emulator cannot show this.)
- With an 8087: does Settings show it? Are the results of a workbook the same with
  `fpu=off`? How much faster is it?
- With EMS or XMS memory: open more and larger documents than fit without it
  (`SET GUSXMEM=off`). Does anything get lost or mixed up? Which driver is it?

- Term with a serial port, to another machine or a modem, at 9,600 bits/s and
  faster: does anything get lost (the status line counts it), with `xon` and with
  `rts`? Does a break arrive? Is the port free again after you leave GUS?
- Send and fetch a file there with XMODEM and YMODEM.
- On a CGA: is there snow while a page scrolls? With an EGA or VGA in 43 or 50 lines
  (`MODE CON LINES=50` before GUS): is all of the screen used, and is it put back?
- Calc: conditional formats with colours on a CGA, EGA or VGA and on a monochrome card:
  can you tell them apart? On a Unix terminal, `=SPARK(A1:A12)`: can you tell the bars
  apart, and do Shift+F2, Alt+Down and F6 arrive (else Esc M, Esc J, Esc 6)?
- Calc: does Alt+Enter arrive on a Unix terminal (else use Array Formula in the Data menu)? With
  `keymap=lotus`, does `/` open the menu, and do your fingers find /WIR, /C and /FS?
- With a mouse driver: menus, dialogs, scroll bars, dragging a window by its title and
  its corner. Does the pointer leave traces?
- Do the keys Ctrl+- (accessories), Ctrl+6 (in linear mode) and Alt+F6 to Alt+F9
  arrive, and with `keymap=wordstar` Ctrl+S, Ctrl+Q and Ctrl+K S?
- In Write: do Ctrl+I (italic), Ctrl+H (Replace) and Ctrl+Space (plain characters) arrive, and
  are Tab, Backspace and Enter still themselves? The same in xterm, Konsole and others.
- On a real VT100 or VT220: press Ctrl+S, type, press Ctrl+Q. Is what you typed there, and
  does the last line name the key of Save? Over ssh with `TERM=vt220`: does Ctrl+S save?
- `gus --linear` with a screen reader for DOS that reads what the BIOS or DOS prints.
- A text of 1 MB in Write: GUS then swaps to a file, `SET GUSSWAP=off` prevents
  that. How long do opening and saving take? Is the file gone after you leave?

With a screen reader or a braille display on a terminal, `gus --linear`: is every line
spoken once, and is the cursor where you are? Which windows tell too little? In Calc,
Cal, Plan and while presenting in Show: is it too much at a time?

On a Unix system with the hardware: call a number from Cards with a modem, and copy
files to and from a DOS floppy (needs mtools) in the File Manager (File, Pack and Exchange). In Term, send
a file with `rz` and `sz`.

With two machines: exchange an address book by packets for some days (File Manager,
File menu, Pack and Exchange, Changes for Another Machine). Work on both between them. Is anything missing or
there twice?

On a printer of a Unix system: does `lpr` get the pages, also with a queue of
another name?

With files of your own from 1-2-3 (WK1), Multiplan or another program (SYLK), dBase III or
`sc`: open them in Calc on a Unix system. Are values, formulas, widths and dates right?
Does the other program read what Export writes? We had no files of the original programs.

On a Unix system with a spooler: does View, Print Queue show the jobs that `lpq`
shows, and does Cancel Job remove one of yours? Which spooler is it?

On two DOS machines with a shared disk, or one that was switched off with a document
open: does Take Over Lock in the File Manager name the right session, and can you
change the document afterwards?

With many documents: run `gus index` every night for a week. Does Find in Files find
the same as before you had an index?

## What we want to know

First of all: anything that loses or damages work. Then crashes, garbled
screens, keys that do nothing, help that is wrong, what is too slow to use on
your machine, and what you looked for and did not find.

Fill in a copy of `FEEDBACK.md` (DOS: `FEEDBACK.TXT`), one entry for each finding,
and return it:

Send the filled-in file by e-mail to the person who gave you this release.
