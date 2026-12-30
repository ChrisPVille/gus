# Testing GUS 0.2.0-alpha1

GUS is an office suite in text mode. This is an alpha: the programs work on
their own and are ready to be tried, not to be relied on.

- **In it:** Desk (home window, file manager), Write, Calc, Show, Cards, Cal, Plan and
  Notes; printing to PostScript, PCL and plain text, and PDF files.
- **Not in it:** anything over a network, Mail, Base and Talk. "Mail" in the
  home window stays empty.

## What it was tested on

- the CMMC-68 **simulator** with NetBSD, not a real CMMC-68, disk or FPU card
- **emu2**, an emulator for DOS programs, not a real DOS or a real PC
- Linux on a PC (the development machine)

If you have a real CMMC-68, a real disk, a real DOS machine or a real terminal,
that is what we ask you to use. All speeds given here come from the simulator.

## Keep copies

Keep a copy of every document that matters, outside of GUS. File formats may
still change before version 1.0.

- Everything you do is noted in a journal beside the document within seconds:
  `.NAME.gj`, on DOS a file such as `REPORT.GWJ`. After a crash open the document
  again: your work comes back. Do not delete the journal while you need it.
- When GUS says "Saved" your work is safe in the journal. The document file
  itself is written in the next seconds while you pause; the status line shows `+`
  until that is done. (`*` means changes that are not saved.) **If you copy a document with other tools, first
  close it or wait until the `+` is gone.** After a power cut in between open
  the document in GUS once before you copy it.
- Not every program saves in this way yet; where it does not, a save takes
  longer and the file is complete when it ends.

## Start

DOS: unpack, go to `GUS`, type `GUS`. Unix: unpack, `./rungus`. The README in
each archive says how to install it.

| | PC, xterm | VT100 |
|---|---|---|
| Menu | F10 | PF1 |
| Help | F1 | PF2 |
| All commands: type a part of the name | Alt+F10 | PF4 |
| Home window, all windows | Alt+G, Alt+0 | Esc G, Esc 0 |
| Save, undo | Ctrl+W, Ctrl+Z | the same |
| Leave | Alt+X | Esc X |

Without an Alt key press Esc, then the letter. Menus always show the keys of
your terminal.

**Terminal type.** GUS takes it from `TERM`: vt100, vt102, vt220, ansi, xterm,
screen, tmux, rxvt, linux. If the screen looks wrong, set it yourself:
`GUSTERM=vt100 gus`, or Terminal type in Settings (Desk, Alt+C), which counts from
the next start. Ctrl+L paints a garbled screen anew.

## Fifteen minutes for each program

The sample documents are in `SAMPLES` (DOS) or `share/examples/gus` (Unix).
Work on copies.

**Desk.** Open the file manager from the last line of the home window. Copy the
samples to a directory of your own (Space tags, F5 copies). Look at a file (F3), show the tree
(F9), delete a file and find it in `gus/trash`. Search all documents for "tank"
(Alt and `\`). Change the theme in Settings.

**Write.** Open `report.gw`. Type a paragraph, make a heading (Alt+1), something bold
(Ctrl+B). Check the spelling (F7). Go to the suggestions (Alt+]), accept one
(Alt+") and reject one (Ctrl+G). Look at the preview (Ctrl+F9), export a PDF.
Save, change something, then compare with the version before (File, Versions).

**Calc.** Open `budget.gc`. Change a number and watch the totals. Type
`=SUM(` and choose the cells with the arrow keys. Copy a formula down (Ctrl+D). Sort the
table (Data). Look at the chart (Data), make one of your own (F11).

**Show.** Open `deck.gs`. Add a slide (Alt+I) with a few bullets, look at it (F6),
change the order in the list (F9). Present (Alt+S; Space goes on, Esc
ends). Print handouts to a file.

**Cards.** Open `contacts.grf`. Type the first letters of a name, change a contact, add
one (F7), undo it. Find by a part of a number (Ctrl+F). Print labels to a file. Import your
own contacts (.vcf).

**Cal.** Open `calendar.grf` and go to October 2026 (g). Switch between day, week,
month and agenda (d w m a). Add an event that repeats every second week, then change
only one of its dates. Set a reminder two minutes ahead and go on working in Write.

**Plan.** Open `plan.grf`. Switch between list, outline, board and chart
(1 2 3 4). Add a task in one line: `Call Orsina /friday #phone !high`. Mark one as
done (Space). Say what must come first (Ctrl+D), then Schedule (Chart).

**Notes.** Write a few notes, with a link to another in double brackets. Take a
quick note from Write (Alt+!). Find by typing. The sample notes go into `gus/notes/general`
(DOS: `GUSDATA\NOTES\GENERAL`).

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

Speeds are of the simulated CMMC-68 at 8 MHz: 8 million cycles are a second.

- **Slow on the CMMC-68:** opening 100 KB in Write takes a little over 1 s;
  a workbook with 1,000 formulas 1.8 s, saving it 6 s; 2,000 contacts 1.2 s,
  2,000 events 3 s, 2,000 tasks 1.4 s (2.2 s the first time), 50 slides 1.3 s.
  Importing 2,000 events takes 44 s, 1,336 tasks 43 s.
- **Short stalls:** NetBSD stops everything for up to 0.3 s now and then, about
  once a minute while the disk is busy.
- **DOS, memory:** about 1,200 contacts, 1,200 tasks or 1,400 events open in one
  file (measured with 218 KB free for data). From 1,000 on, sorting anew may lack memory.
- **DOS, never seen working:** CGA, mouse, 43 and 50 lines, the printer
  port, and the save in two stages on a real disk.
- **DOS, shared drives:** each PC needs its own name (`SET GUSHOST=...`), or it takes
  the locks of the others for old ones. A lock can stay behind after a crash.
- **Memory full:** a message may fail to appear, which counts as Cancel.
- **Write:** no tables, outline, sections, mail merge, pictures, hyphenation or
  index. Two footnotes need a space between them. The spelling is US English.
- **Calc:** no split windows; names stand for ranges only.
- **Show:** no pictures and no tables from Calc; a chart is described by typing.
- **Cards:** no envelopes. **Cal:** no time zones, no "this and all later dates" for a series.
  **Plan:** the outline cannot be folded, Find looks at titles only.
- **Unix, links:** saving a document through a symbolic link replaces the link.
- Documents on NFS and printing through a real spooler are untested.

## What we want to know

First of all: anything that loses or damages work. Then crashes, garbled
screens, keys that do nothing, help that is wrong, what is too slow to use on
your machine, and what you looked for and did not find.

Fill in a copy of `FEEDBACK.md` (DOS: `FEEDBACK.TXT`), one entry for each finding,
and return it:

Send the filled-in file by e-mail to the person who gave you this release.
