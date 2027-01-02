# GUS.EXE in 640 KB

How the DOS program is made to fit (LT-1, DR-13, DR-14), measured on
2026-12-29 with the sources of a540653 and the performance work in progress
on top of it.

## Result

| | Before | Now | Target |
|---|---:|---:|---:|
| Resident code and data, without the stack | 416,124 | 197,922 | 225,280 |
| Overlay area | - | 65,536 | 65,536 |
| Largest section | - | 16,656 | 65,536 |
| Stack | 16,384 | 16,384 | 16,384 |
| DGROUP, with the stack | 18,705 | 24,640 | 65,536 |
| `os_mem_budget()` at start, emu2 | about 212,000 (computed) | 328,096 | 307,200 |
| GUS.EXE on disk | 422,320 | 445,728 | - |

emu2 has nearly nothing below the program: DOS and its drivers take 2 KB. On
a PC where they take the 70 KB of the specification's budget, about 260 KB
are left for documents and heap; the budget asks for 218 KB.

## Second pass: Calc, Cards, Notes and search

The table above and the sections "Where the bytes were" to "Loads" are the
first pass, with Write and Desk. With Calc, Cards, Notes, history, comments and the resources of
all of them the program had grown to 296,530 bytes. The aim is 190 KB
(194,560), so that the modules to come have room.

| Step | Resident |
|---|---:|
| Before | 296,530 |
| Resources in overlays, with a small copy in memory (`docs/formats/grc.md`) | 252,354 |
| Buffers of gusdoc from gusmem while a document is open | 227,186 |
| Hot functions of Calc and Cards in sections of their own | 185,922 |
| Widths of the printer fonts in their section, three fonts copied | 183,986 |
| Resources split into texts and menus | 184,306 |
| Command functions of the windows resident | 185,170 |
| Hot sections regrouped after traces of Enter and of switching | 187,170 |
| Definitions in both halves of a module removed | 183,394 |
| All else in this pass | 183,442 |

The stack, not included, went from 16,384 to 10,240 bytes. The most a session of
all modules used is 2,596 bytes. All unit tests pass on DOS with 6 KB of stack and
stack checks. Recursion: the expression matcher and the formula evaluator have stacks of
their own; only the pattern compiler, the commands of a dialog and nested macros
(at most `DEPTH_MAX`) call themselves.

### Halves

`tools/mk/ovl.hot` can name the functions of a module twice. Those after `caop:`
are resident. Those after `caop_h:` go into a second object, `caop_h.obj`,
which `tools/mk/ovl.mk` treats as a module of its own. `tools/mk/ovl.py` makes both from
the one source: static functions and data that both need get global names,
and the link fails if both define the same thing.

So all that a key, an Enter or a repaint needs of Calc lies in four sections
of 57,888 bytes, and that of Cards in one of 9,376. They stay in the area
while the user works in the module. Resident, they would take 67 KB.

### Loads

`make smoke-dos` opens every module, then goes round Write, Calc and Cards
three times and works in each. It fails when a step loads more than given
here:

| Step | Before this pass | Now | Limit |
|---|---:|---:|---:|
| Session in Write: type, find, print, file manager, leave | 87 | 97 | 100 |
| Going to Write again | 26-28 | 2 | 20 |
| Going to Calc again, two entries | 18-23 | 6 | 20 |
| Going to Cards again | 22-24 | 13-16 | 20 |
| More typing in Write, entries in Calc, cursor in Cards | not measured | 0 | 0 |

Up to 8 of the loads on the way to Cards are Write's, which counts its pages
in idle time after the edit. The session in Write loads more often than before because
resources are overlays now; most of these sections are small.

## Third pass: Cal, Plan, Show, charts, suggestions

Three states: a3a94a6 before this pass; the same modules after it; and the
tree with the work of others that came in meanwhile (charts, suggestions, the
index of record files, saving in slices). The aim is 194,560 bytes resident.

| | Before | After | With the new work |
|---|---:|---:|---:|
| Resident code and data, without the stack | 202,514 | 190,146 | 196,978 |
| DGROUP without the stack (part of the line above) | 19,504 | 19,872 | 20,960 |
| Overlay area | 65,536 | 65,536 | 65,536 |
| Stack | 10,240 | 10,240 | 10,240 |
| Largest free block at start, emu2 | 338,848 | 351,584 | 345,840 |
| Largest section | 31,760 | 20,944 | 20,992 |

The aim is met for the modules of a3a94a6 and missed by 2,418 bytes with the
new work. The free block is what gusmem takes, less 4 KB; emu2 has only 2 KB
of DOS below the program, a PC up to 70 KB.

What helped:

- Cold halves of resident modules. `MODULE_h:` in `tools/mk/ovl.hot` also works for a
  module that is resident: list what no key, repaint or idle slice needs, and
  name `MODULE_h` in `tools/mk/ovl.mk`. The editor, the text store and the start and
  end of a session gave 15 KB.
- `tools/mk/ovl.py` made only the first of several definitions of a hot function
  resident (`#if` variants), at times the one that is not compiled.
- Big sections split where a trace showed that half of one is dead weight in
  a loop: clwin and gusrep, the record store and the lists of Cards.
- Small functions that idle time calls in passing are resident now.

What a module costs that nobody opens (resident bytes: constants, static
variables, hot functions): Calc 6,383 and the formula core 4,851, Show 5,636,
Notes 3,847, Plan 3,801, Cal 2,491, Cards 1,517, charts 357. Its resources, code
and heap cost nothing. The rest is mostly string constants, which cannot be in
a section (rule 3), and static buffers.

Unit tests that are linked without overlays hold the resources of all modules,
82 KB, of which Write needs 30. That is why t_wr_note, t_wr_find and t_spellwr
(image 530 to 540 KB) ran out of memory when Cal, Plan and Show came. GUS.EXE
has these resources in overlays. The three are linked like GUS.EXE now, as
all tests of whole windows should be (`OVLTESTS`).

Loads in `make smoke-dos`, with the new work:

| Session | Before | Now | Limit |
|---|---:|---:|---:|
| Write: type, find, print, file manager, leave | 110 | 81 | 100 |
| Going to Write, Calc, Cards again | not recorded | 4, 8, 14 | 20 |
| More work in one of them | not recorded | 0 | 0 |
| Plan: three tasks, four views, print, save | not counted | 292 | 370 |
| Show: three slides, presentation, export, save | not counted | 221 | 290 |
| Charts in Calc and Show, export | not counted | 338 | 430 |
| Suggestions, export | not counted | 186 | 300 |
| Cal: two events, views, print, save | not counted | 331 | 450 |

Traced on a3a94a6, Cal's session went from 477 loads to 226. Show
exported a deck of 11 slides with 41 loads in all (49 with the new work); before,
each slide took about 40.

Every module has to be in `OVL` or in `RESIDENT` (`tools/mk/ovl.mk`). One that is
in neither stopped the build then (now a warning, and `make dist` fails): a snapshot with six new files had grown to
239,442 bytes without a word.

The overlay table and the vectors (10 bytes each, 1,900 of them) share 64 KB
with the last packed segment of code, which is 32 KB at most now
(`tools/mk/dos.lnk`); with 48 KB five tests did not link.

## Fourth pass: Phase 2 whole, gates, the edition for DOS (DR-20)

Measured on 2026-12-30 with the tree in which all of Phase 2 was built. "Before"
is that tree with the build tools as they were; wlink refused to link it.

| | Before | Merged, gates | Without the Full rows | Now |
|---|---:|---:|---:|---:|
| Resident code and data, without the stack | 233,154 | 215,474 | 205,442 | 207,362 |
| Overlay area | 65,536 | 65,536 | 65,536 | 81,920 |
| Both | 298,690 | 281,010 | 270,978 | 289,282 |
| Sections | 310 | 286 | 244 | 245 |
| Vectors | 3,129 | 1,363 | 1,173 | 1,190 |
| Bytes in overlays | - | 1,702,992 | 1,464,944 | 1,467,328 |

"Now" has more resident functions and a larger area than the third column: see
Loads. The limit for both is what it was, 225,280 + 65,536 = 290,816 bytes
(`ovl.py budget`); 1,534 of them are free. With an area of 64 KB 17,918 were.
Without gates the resident part would be 222,882.

### The linker

wlink 2.0 gives up with E2025 at 2,400 vectors, a leftover of a smaller table;
the overlay manager itself goes on to 64 KB, 6,500 vectors. `tools/wlinkfix.py`
makes a copy with the limit raised in `.tools/ow-gus` (`docs/BUILD.md`). It
knows the official file by its sum. It also takes out a fault: shortening far
calls, wlink compared offsets of two different sections and could write 36h over
a byte of code. `tests/overlay`
links and runs a program with more vectors than that. E2083 is another
limit, a true one: the vectors, the table and the last packed segment have to
lie in 64 KB.

### Merging

`ovl.py link` joins cold sections of one directory that call each other, as long as a
section stays under `OVL_CAP` kilobytes. Hot ones (those with a `MODULE_h`)
stay as they are listed. What came out is in `gus.lay` beside GUS.EXE: a bar stands
between what was listed apart. The result depends on nothing but the objects.

The cap is 8 KB, not the 24 of the decision. Loads and kilobytes read in the
sessions of `make smoke-dos`, with the gates:

| Cap | Resident | Write, find, print | Charts | Show | Cal |
|---:|---:|---:|---:|---:|---:|
| none | 216,050 | 195 / 1,631 | 490 | 351 | 377 |
| 8 | 215,474 | 174 / 1,524 | 468 | 358 | 385 |
| 12 | 214,562 | 165 / 1,640 | 517 | 373 | 431 |
| 24 | 213,250 | 207 / 3,057 | 687 | 560 | 590 |

### Gates

Without them each function that another section calls has a vector of 10
resident bytes. With them a section has one vector for all of these:

- the caller's section gets a stub of 12 bytes for each function it calls, which
  puts the number of the function into ES and jumps to the gate of the section;
- the gate, 19 bytes and 5 for each function, is in the section that is called and
  jumps on.

Arguments, the return address and all other registers stay as they are, so a
function behind a gate returns straight to the manager as before. ES is free: none of the
calling conventions passes anything in it or keeps it over a call, and a scan of
all objects found no function that reads it before setting it. Functions
whose address is taken, and those that resident code calls, keep their
vectors. `tools/mk/ovl.py` does this to copies of the objects (`dos/gus.gat`), so the
C sources know nothing of it. `OVL_GATE := 0` in `tools/mk/ovl.mk` turns it off;
`tests/overlay` tests it.

### The rows marked Full

`tools/mk/full.mk` lists the files that are not compiled for DOS (`FULLONLY`), 59 of
them, and their tests. In files that both editions share, code within
`#ifdef GUS_FULL` is absent on DOS. `src/res/full.lst` lists the commands, menu items,
controls and help topics that `tools/grc.py --leave-out` drops; the numbers
in gusres.h stay the same. A command that is dropped has no name: menus, palette, keys, the
slash menu and macros cannot reach it. If a DOS file uses something of a file that is
left out, the link stops and names both.

| Left out | Files | Code in overlays | Resident | Vectors |
|---|---:|---:|---:|---:|
| Desk: index, comparison | 5 | 30,631 | 621 | 28 |
| Migration, statistics, `gus admin` | 3 | 8,477 | 682 | 19 |
| Write: merge | 4 | 13,543 | 359 | 38 |
| Write: links | 4 | 12,323 | 381 | 8 |
| Write: thesaurus, style check | 4 | 14,824 | 369 | 19 |
| Write: books | 1 | 4,235 | 49 | 3 |
| Calc: history | 2 | 9,439 | 94 | 16 |
| Calc: cross tables, goals, links | 5 | 23,408 | 226 | 41 |
| Calc: more functions | 6 | 21,086 | 51 | 7 |
| Show: links, notes on a second line | 2 | 2,861 | 296 | 12 |
| Cal: printing, zones, meetings, tasks | 4 | 10,826 | 423 | 30 |
| Cards: duplicates, history | 2 | 8,190 | 207 | 19 |
| Plan: iCalendar, printing | 3 | 16,537 | 1,260 | 20 |
| Notes: templates, checks, publishing | 3 | 13,216 | 974 | 6 |

The other files of the list (RTF, TeX, troff, WK1, SYLK, dBase, sc) were not in
GUS.EXE before. The rest of the saving is code in shared files, vectors and
stubs. A workbook with functions that DOS lacks shows #LITE! there and keeps its
formulas when it is saved.

### Loads

Moving, typing and calculating in Calc needs five hot sections, 78 KB, since its
hot functions grew in Phase 2. With an area of 64 KB each Enter made 8 to 15
loads; hence the 80 KB. The palette looked for the exact name with a
binary search over texts in the overlays of all modules; a table of sums
(1.1 KB) saved up to 300 loads in a session. Functions that are asked about every
command (`dk_more_command`, `ca_note_command` and others) are hot now.

| Session | Merged, gates | Now | Limit |
|---|---:|---:|---:|
| Write: type, find, print, file manager, leave | 174 | 134 | 150 (was 100) |
| Going to Calc again | 28 to 51 | 10, 11 | 20 |
| Going to Cards again | - | 18 | 20 |
| More work in Write, Calc, Cards | 0, 28, 0 | 0, 0, 0 | 0 |
| Plan (without printing now) | 351 | 234 | 300 (was 370) |
| Show | 358 | 270 | 290 |
| Charts | 468 | 355 | 430 |
| Suggestions | - | 272 | 300 |
| Cal (without printing now) | 385 | 224 | 300 (was 450) |
| Change packets | 216 | 115 | 150 (new) |

Keys in Plan, Cal and Show load 2 to 5 sections the first time, then none or one.

### A new file

Put its name into `OVL` in `tools/mk/ovl.mk`: alone, or with `+` beside the modules it
always works with. If a key, an idle slice or the tick needs some of its
functions, name these in `tools/mk/ovl.hot`; if all of it, put it into
`RESIDENT`. A file of a Full row goes into `tools/mk/full.mk` instead, its commands into
`src/res/full.lst`. A file with no place gets a section and a warning; `make dist` fails.
Then `make smoke-dos` counts the loads.

## Fifth pass: room for Phase 2A

Measured on 2027-01-01 with 2a82f9a. No function moved, so the loads stayed the same.

| Step | Resident |
|---|---:|
| Before | 206,450 |
| Texts of the PostScript, PDF and PCL drivers in the code of their files (`IO_PUT_CODE`) | 205,650 |
| The same for iCalendar and vCard | 204,706 |
| Buffers that a function fills anew in each call: on the stack, not static | 199,250 |
| CRC-32 with two tables of 16 entries in place of one of 256 | 198,402 |

The deepest stack in `make smoke-dos` is 3,756 of 10,240 bytes, before and after (measured with
a private copy of emu2 that notes the lowest SP). None of the buffers is on that path, Changes
for Another Machine in Desk. The deepest path through one of them is 3,198 bytes, when Desk moves a file to
the trash. Added up instead along all direct calls, with long file names (emu2 has none) and memory that is
swapped out, the frames give at most 5.2 KB for any of them; calls by pointer are not in that sum.

## Sixth pass: typing loads nothing

Measured on 2027-01-01, after the last of Phase 2A was merged: the sessions of `make smoke-dos`
made more loads than allowed, and with a slower machine or a pause typing in Calc loaded, too. Three causes:

- Background work (the index of a record file, saving a book, counting pages) ran between keys, also
  of modules that were not active. Each slice drove out code of the window in front.
- Calc's sections for a key had 81,424 of the 81,920 bytes of the area.
- Small functions that every dialog and every pause calls lay in large sections.

What was done:

- Work that nobody waits for asks `tui_resting()` (`src/tui/gustui.h`) before each slice: on DOS it
  begins when no key has come for 2 s, and stops at the next one. What the user asked for (saving,
  printing, calculating) and the journal do not wait.
- When that work is done, the sections that were in the area before it are loaded again, one at a time with a
  look at the keyboard between two (`ovl_rest()` in `src/main/main.c`). So the next key finds its code.
  Whoever types just then, or within the work itself, still meets loads.
- A module may have a third part, `MODULE_w` in `tools/mk/ovl.hot`: what only some entries need.
- Short functions are resident that brought in 2 to 25 KB each time: opening and closing a window,
  messages, the word for the state of a document. The small command resources are one section.

| Calc, a key or an Enter | Before | Now |
|---|---:|---:|
| Window, entry line, cells (`cawin_h` ...) | 28,272 | 28,272 |
| Formulas (`cacalc_h` ...) | 22,496 | 14,912 |
| Numbers (`fmdec_h` ...) | 17,856 | 10,976 |
| Compiling a formula (`fmcomp_h`) | 5,264 | 5,920 |
| Operations (`caop_h` ...) | 4,192 | 4,192 |
| Kind of a result (`cakind_h` ...) | 3,344 | 3,344 |
| **Together** | **81,424** | **67,616** |
| Only some: functions of formulas (`fmeval_w` ...) | in the above | 6,384 |
| Only some: decimals, text of a formula (`fmdec_w` ...) | in the above | 5,920 |
| Only some: formats, scrolling aside, Del, Esc (`cabook_w` ...) | in cold ones | 8,672 |

| Loads, `make smoke-dos` | Before | Now | Limit |
|---|---:|---:|---:|
| Write: type, find, print, leave | 164 | 136-137 | 150 |
| Plan | 274 | 274-281 | 300 |
| Show | 320 | 252-255 | 290 |
| Charts | 416-422 | 338-346 | 430 |
| Suggestions | 355-357 | 296 | 300 |
| Cal | 276-279 | 247-265 | 300 |
| Exchange | 138 | 104-108 | 150 |
| More typing in Write, Calc, Cards | 0, traced: 2-3 in Calc | 0 | 0 |
| The same after a rest of some seconds | not measured | 0 | 0 |

The keys of `make smoke-dos` come faster than every 2 s, so its counts for a session no longer have the background
work in them; before, they had some. That work is counted apart: a rest in Write with a record file open makes 41
to 84 loads, half of them to put the area back.

Longer sessions, each thing done twice before it was counted: letters, Enter, deleting, moving and paging in
Write, Show and Notes, and moving and paging in Cards load nothing. Calc, which there
mixes dates, percentages, texts, sums and IF, needs 92 KB for all of it and makes 0 to 10
loads for a group of entries of one kind (before: up to 20). Only a larger area would take that to 0. Marking a task
done or another view in Plan loads 10 to 20 sections.

The resident part grew from 200,594 to 205,794 bytes.

## Where the bytes were

The flat program, bytes of code and of far data (DGROUP not included):

| | Code | Far data |
|---|---:|---:|
| src/tui | 72,814 | 2,150 |
| src/text | 49,029 | 9,207 |
| src/write | 39,010 | 6,060 |
| src/edit | 35,386 | 5,832 |
| src/print | 34,019 | 0 |
| src/desk | 29,023 | 2,644 |
| resources (gusres) | 25,834 | 0 |
| src/doc | 17,310 | 18,290 |
| C runtime | 11,727 | - |
| src/spell | 8,777 | 0 |
| src/app | 8,211 | 1,070 |
| src/os | 7,002 | 470 |
| src/core | 5,798 | 0 |
| src/mem | 5,430 | 0 |
| src/io | 1,950 | 256 |
| src/main | 99 | 0 |

The 30 largest modules: gusres 25,834, C runtime 11,727, gusdoc 11,518,
pr_para 11,073, edrows 10,094, txstore 9,832, txmd 8,506, tui_ctl 7,326,
dkfiles 7,054, tui_dlg 7,044, txop 6,725, os_dos 6,711, tui_win 6,429, pr_job
6,388, wrspell 6,084, txgw 5,910, tui_paint 5,877, scr_core 5,782, tui_help
5,775, dkpane 5,680, gusmem 5,430, wrfind 5,269, tui_menu 5,192, edtext 5,107,
wrprev 5,031, dkview 4,926, scr_tty 4,759, dkops 4,565, wrwin 4,424, gssload
4,156.

## Steps

Options, each tried alone against 351,414 bytes of code in the flat program:

| Option | Code | |
|---|---:|---|
| `-s` (no stack checks) | 332,663 | taken; unit tests keep the checks |
| `-s -zm` (a segment for each function) | 335,436 | no |
| `-s -osh`, `-s -ohkrs` | 336,130, 337,009 | no |
| `-s -zp1`, `-s -oa` | 336,088, 336,039 | no |
| `-s -fpc`, `-s -ei` | no gain | no |
| `-s -of` (stack frames) | 336,057 | the overlay manager needs it |
| wlink `eliminate`, `packcode=0` | no gain | `eliminate` also breaks overlays |

The compiler passes arguments in registers already. Neither stdio nor printf
is in the program.

Resident bytes (stack and area not included):

| Step | Resident |
|---|---:|
| Flat | 416,124 |
| `-s -of`, overlays | 225,570 |
| Constants in data segments (no `-zc`), see rule 3 | 235,810 |
| Single functions of overlaid modules made resident, the rest overlaid | 201,682 |
| DOS memory calls in place of the C heap, no `putenv` | 198,802 |
| 57 sections joined to 37 | 197,714 |
| Functions of the one-second tick made resident | 197,922 |

The third line includes about 7 KB by which the static data of gusdoc grew
in the meantime, in other work.

## Layout

| Part | Bytes |
|---|---:|
| Resident code of whole modules, C runtime, overlay manager (5.5 KB) and its tables | 86,409 |
| Resident functions of overlaid modules | about 17,200 |
| Far data | 86,050 |
| DGROUP without the stack | 8,255 |
| Stack | 16,384 |
| Overlay area, 37 sections of 210,096 bytes in all | 65,536 |

- `tools/mk/ovl.mk` lists the sections and the modules that are resident.
- `tools/mk/ovl.hot` lists functions of overlaid modules that stay resident.
- `tools/mk/dos.lnk` holds the fixed options of the linker.
- `tools/mk/ovl.py` compiles (`build`), writes the sections for the linker
  (`link`), checks the result (`check`, on each link), compares it with the
  budget (`budget`, in `make smoke-dos`) and counts loads (`loads`).
- `tests/overlay/` tests function pointers (`make test-dos`).

The manager is the dynamic one of Open Watcom. Several sections are in the
area at once, at any place; to make room it throws out sections that were not
called lately. A section that is in the chain of callers may go too; it is
read again on return. The manager reads sections from GUS.EXE, which stays
open.

## Loads

A session in emu2 that opens Write, types, finds, prints to a file, opens the
file manager and leaves (`make smoke-dos`) made 61 to 64 loads of 25 of the
sections, 446 KB in all. The test fails above 100.

| Action | Loads |
|---|---:|
| Start, to the first screen | 5 |
| New document | 10 |
| Find, with its dialogs | 5 |
| Print dialog | 5 |
| Print one page | 18 |
| File manager | 6 |
| Exit | 15 |

Typing: none of 921 keys (letters, Enter, deleting, arrows, paging, bold) called
an overlaid function. An undo loaded two sections. The speller, in idle time after them, is
overlaid (6.3 KB) and was loaded once. The most stack used in the two sessions
was 1,912 bytes.

Time on a PC is not measured. With the figures of profiles.md, all loads of
the session would take an estimated 9 s on an XT hard disk and 30 s on a floppy; printing
is the slowest step.

## A part of GUS (LT-7)

The release links the same objects a second time with the overlays of each module
in a file of its own (`ovl.py split`, wlink's `section into`): GUS.EXE with Desk and Write,
and CALC, NOTES, CARDS, CAL, PLAN, SHOW, TERM, MATH, RECORDS, TOOLS and MORE.OVL. INSTALL
copies what the user chose. The overlay manager ends the program when it needs a file
that is not there, so `src/app/appparts.c` looks for them at the start and hides their
modules and commands; `ovl.py split` fails if a call goes from one file into another
without being listed. One EXE for each selection was the other way: 2^7 of them,
or a few fixed sets. The files are packed and spread over disks of 1.44 MB or 720 KB, as many as
needed.

Write from floppies (two of 1.44 MB: GUS.EXE and MORE.OVL, which must be side by side, and help and
dictionary; one is 58,880 bytes too small, and one of 720 KB 240,640 bytes too small for GUS.EXE alone), estimated at 30 KB a second from loads counted in emu2:
opening a document 11 s after the program itself is loaded, a save 12 s, a menu 1 s,
undo from the command list 6 s, starting the speller 4 s. Typing loads a little in the
pauses.

## Rules for authors

1. Function pointers may go anywhere, also to static functions. The linker
   leads each through a resident vector. `tests/overlay` proves it.
2. The compiler loads the segment only once when two functions of one file are
   used together; the linker then misses the second. `tools/mk/ovl.py` finds these
   functions and compiles the file again with a table that names them. Nothing
   to do, but compile files of GUS.EXE only through `tools/mk/ovl.py`.
3. No constants in code (`-zc`) in GUS.EXE: a pointer to one goes bad when its
   section moves. This departs from DR-13; unit tests still use `-zc`.
   What only one file reads can be `GUS_CODE` (`src/include/gus.h`), but only as `table[i]`:
   wlink takes an address of it for a function's and puts a vector there. Nothing
   reports that; what is read is garbage.
4. Declare an extern constant in a header that its own file includes, so that
   all files agree on where it lies. The check reports a file that does not.
5. (Calc and Cards: `MODULE_h` in `tools/mk/ovl.hot`, see Halves.) A function that runs for a key, in an idle slice of normal typing or on the
   tick belongs in a resident module or in `tools/mk/ovl.hot`, with the functions it
   calls. Its file keeps its name in `tools/mk/ovl.mk`. Idle work that nobody waits for asks `tui_resting()`
   instead, and only once it knows that there is something to do.
6. What an interrupt or DOS calls (`crit_error`) must be resident.
7. A new module needs a place in `tools/mk/ovl.mk` (see "A new file"). Give it a
   section unless rule 5 or 6 applies. Join modules that always work together.
8. Static data is always resident, also that of overlaid modules. Take large
   buffers from gusmem while they are needed. One of up to 300 bytes that is not kept
   between calls goes on the stack (see `docs/CODING.md`).
9. GUS.EXE has no stack checks. The unit tests have them.

## Known weak points

- If GUS.EXE cannot be read (its floppy was taken out), the manager ends the
  program with a message. Changes since the last journal write are lost.
- The file manager's tick is overlaid. With its window open behind a document
  its section (13 KB) stays in the area.
- The list of resident functions comes from traces of two sessions. Commands
  not in them (bold with a selection, macros, tables) may load a section on
  first use.
- emu2 shows function and fit, not speed. Its log of DOS calls counts loads,
  but does not tie them to keys or show stack use; those figures came from a
  private copy with a trace added, which is not in the repository.

## Seventh pass: the near heap, buffers and the stack

Measured on 2027-01-01. The owner replaced the resident limit by a sentence about the whole PC
([decisions.md](decisions.md), "The memory budget on DOS"); the inventory is
[dosmem.md](../phase3/dosmem.md).

| Step | Resident | Free in emu2 with an empty document in Write, KB |
|---|---:|---:|
| Before | 206,146 | 243 |
| Near heap given back at the start, static buffers of overlaid modules from gusmem, 6 KB of stack, an area of 81 KB | 198,226 | 281 |

The area grew by 1 KB because the session of Plan loaded 300 to 303 sections, and 300 are allowed. With 81 KB it loads 277,
with 82 KB 284. A few sections grew by 100 to 600 bytes: what the area drives out depends
on such small differences.

## Eighth pass: a count that is the same in every run

Measured on 2027-01-02. `make smoke-dos` failed about one time in three: the session of Plan made 300 loads, which
are allowed, or 305.

**Why the count differed.** The rig held the clock of the program only while it waited. While emu2 computed, real
time went on, a few ms more or less each time. At the first tick in a pause of typing GUS forces the lock file of a
new document to disk (`lk_sync`), which needs the section `os_dos`. So that load came while the task list was drawn
or, one tick later, after the box for the next task was open. There it drove out a section that the next step needed, and five more loads
followed. GUS does the same for a user; it is no fault, but no measure either. Now the clock stands while emu2
computes, and a session begins at a fixed time (`G2_STEADY` in `tests/gate/g2shim.c`): 15 runs give the same
counts. `STEADY=0` brings the old behaviour back.

**Which loads went.** A private copy of emu2 noted each call through a vector, with the function and its
caller. Most loads of Plan brought a large section for a small function:

| Function | Was in | Now |
|---|---|---|
| Sum of the time worked (75 bytes), asked for each task drawn | `pldone`, 8 KB | `pldone_h`, beside `plmain_h` |
| The key of a task for the index | `plkeys`, 8 KB | `plkeys_h`, beside `plmain_h` |
| What an operation on a record calls in `recset`, `recidx` and `recview` | three sections, 30 KB | `recset_w`, `recidx_w`, `recview_w`, beside `recop` |
| Names of the fields for the journal; number of the revision | `recfile`, 5 KB | resident, 16 bytes more |
| The value of a cell when the cursor leaves it (Write, Show) | `edcell`, 9 KB | resident, 130 bytes |
| A file of the recent list | `appmain`, 20 KB | resident, 30 bytes |
| Marks of comments and suggestions | `wrnote`, 9 KB | `wrnote_h`, beside `edsug` |
| Commands of `sync`, 272 bytes, for the palette | a section | with the small ones |

| Loads | Before | Now | Limit |
|---|---:|---:|---:|
| Plan | 300, 305 | 248 | 300 |
| Show | 261 | 233 | 290 |
| Charts | 341 | 335 | 430 |
| Suggestions | 293 | 285 | 300 |
| Cal | 258 | 248 | 300 |
| Exchange | 97 | 102 | 150 |
| Write: type, find, print, leave | 141 | 139 | 150 |
| More typing in Write, Calc, Cards | 0 | 0 | 0 |

The resident part went from 200,466 to 200,642 bytes. Tried and left out: `doclock` in a section of its own (2 to
10 loads more in Plan, Show, Charts and Cal), and finding the page of the cursor resident (160 bytes, 7 more in
Suggestions).

## Ninth pass: a formula loads nothing

Measured on 2027-01-02 with 6e7d4a1. `t_linkovl` failed: formulas typed into an attached document loaded 69 sections
in 24 keys, and 66 were allowed, as many as in a document of one's own.

**The count depended on the host.** The DOS unit tests ran in real time, so a tick of the clock came between any two
keys, or not. `tools/rig/dosrun.sh` now runs `t_linkovl` with a clock that stands while the program computes and moves
only when it waits (`G2_STEADY` without a rig, `tests/gate/g2shim.c`). The test lets more than a second pass where it wants a tick: each spell
of keys is done twice, without a pause and with a tick between any two keys. So the worst case of a user is tested
in each run, not now and then. On a PC the tick comes about once a second, at any place between keys. In Calc it asks only what is
resident, and loads nothing now.

The test itself made some of the loads: it asked `doc_link()` after each key of a document that was not attached, which
brought the 5 KB of `doclink_h`.

**What loaded.** In the lines of `t_linkovl`, "at most 8" is the largest number that one key loaded, not an aim. For `=B2` and Enter these
took turns, 107,456 bytes with the sections that stayed (114,272 attached), in an area of 82,944:

| Key | Section, bytes | Called for | Now |
|---|---|---|---|
| `=`, B | `cafhelp` with `casay`, `caline`, 7,744 | the helper | `cafhelp` with the next two, 6,432 |
| B | `fmfunc` with `fmmore`, 4,368 | is the function in this edition? | `fmmore`, beside `cafhelp` |
| B | `tui_win`, 15,056 | `tui_win_hint`, 58 bytes | `tui_win_h`, beside `cafhelp` |
| Enter | `fmeval`, 6,080 | `deref`, 254 bytes: the value of B2 | `fmeval_h` |
| Enter | `fmeval_w`, 6,464 | `step`, 632 bytes | `fmeval_h`; `fmeval_w` is for functions only |
| Enter | `fmcomp_h`, 5,920 | compiling | 3,808; functions and texts in `fmcomp_w`, beside `fmeval_w` |
| Enter | `fmdec_h`, `cacalc_h`, `caop_h`, `cakind_h` | driven out by the above | they stay |
| Enter, attached | `cabare_h`, 2,080; `doclink_h`, 4,736 | the operation for the others | `doclink_h` 3,504; what Calc does not call in `doclink_w` |

Together it is 73,472 bytes now, and 79,056 attached: 3,888 are left.

**Functions still load.** `=MAX(B2,B3)` and Enter brings 8 sections, 10 attached. The texts of the helper (`gr_func`,
19,376) come with the first letter. With them one's own document needs 108,896 bytes, 114,480 attached. While the name is typed they drive out `fmdec_h`, `fmeval_w`, `cacalc_h`,
`caop_h` and `cakind_h` (43,184), which Enter brings back; the word "Ready" then needs `gr_calc` (7,568), as the texts of the
helper have pushed it out of the kit's store of texts. Without `gr_func` and `gr_calc` all would fit. To get there the texts would have to be smaller or the helper would have to open
later, which is no arrangement. `fm_sum_end` and `fm_next_number` are beside `ffstat_w` now: each sum had
brought 9 KB for the first, and MAX 6 KB for the second.

**Beginning and end.** More than a third of the loads of "Write: type, find, print, leave" came before the first key
and after the last: short functions that set or free one thing each, in large files. Those of the beginning lie beside `appmain`
now, those that free something in one section (`AT_START` and `AT_END` in `tools/mk/ovl.mk`). The name of a window, the bar of menus and
`app_notify` lie beside the status line.

| Loads | Before | Now | Limit |
|---|---:|---:|---:|
| 24 keys, formulas, one's own | 66 | 0 | 0 (was not limited) |
| The same, attached | 69 | 0 | 0 (was 66) |
| The same with a tick between any two keys, either | 60, 66 | 0 | 0 (new) |
| 24 keys, functions, one's own; attached | not measured | 16; 20 | 16; 20 (new) |
| Write: type, find, print, leave | 148 | 115 | 150 |
| Plan | 261 | 253 | 300 |
| Show | 242 | 221 | 290 |
| Charts | 347 | 316 | 430 |
| Suggestions | 299 | 275 | 300 |
| Cal | 260 | 256 | 300 |
| Exchange | 114 | 90 | 150 |
| Going to Write, Calc, Cards again | 4-7, 11-15, 12-14 | 5-7, 12-16, 12-14 | 20 |
| More typing in Write, Calc, Cards | 0 | 0 | 0 |

The line "with a tick" was measured before the sections moved but after the test had stopped asking `doc_link()`; without that, the first line
would be 60. The resident part went from 201,922 to 201,890 bytes; a text in `docrem` that lay in the constants gave 80 of that.

## Tenth pass: the helper opens later

Done on 2027-01-02, by the owner's decision (decisions.md). The helper of the entry line opens when no key has come
for half a second (`CA_FHELP_MS`), or with Alt+Down or Alt+J, and then follows the typing until the formula is entered or left. `cawin`
looks at the formula itself before it calls the helper: behind a whole formula there is nothing to show, and nothing is loaded.

| Loads in 24 keys, two entries of `=MAX(B2,B3)` | Before | Now, limit |
|---|---:|---:|
| Typed on; one's own, attached | 16, 20 | 0, 0 |
| A pause before Enter | 16, 20 | 0, 0 |
| A pause behind the name: the helper opens | 16, 20 | 16, 20 |
| A pause between any two keys | 16, 20 | 16, 20 |

The last two came to 18 and 27 at first: the same sections were used in another order, and the area drove out others.
The words of the last line (READY, "Not calculated") are kept in `castat` now, 110 bytes, so that Enter does not
read `gr_calc` (7,568) again. The resident part went from 202,274 to 202,338 bytes.

On the CMMC-68 (`b_calc`) a key of that formula takes 70,400 cycles, 68,400 before, which is within the error of
the clock; the work behind it takes 57,000 and took 375,000.

## If the budget breaks

17 KB of the budget are free (`make room-dos`). The candidates in [dosmem.md](../phase3/dosmem.md) that are not
done come first; the list below is older. In this order:

| Measure | Saves (estimates) |
|---|---:|
| Overlay area of 64 KB again: Calc loads on every Enter | 16 KB, not advised |
| Large static buffers of the kit and the text core (6 and 9 KB) | up to 8 KB |

A separate GUSPRINT.EXE would save little: the print code is overlaid. Dropping PDF (LT-15) saves
2.6 KB on disk and nothing resident.
