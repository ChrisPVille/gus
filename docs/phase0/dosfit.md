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

`mk/ovl.hot` can name the functions of a module twice. Those after `caop:`
are resident. Those after `caop_h:` go into a second object, `caop_h.obj`,
which `mk/ovl.mk` treats as a module of its own. `mk/ovl.py` makes both from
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

- Cold halves of resident modules. `MODULE_h:` in `mk/ovl.hot` also works for a
  module that is resident: list what no key, repaint or idle slice needs, and
  name `MODULE_h` in `mk/ovl.mk`. The editor, the text store and the start and
  end of a session gave 15 KB.
- `mk/ovl.py` made only the first of several definitions of a hot function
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

Every module has to be in `OVL` or in `RESIDENT` (`mk/ovl.mk`). One that is
in neither stops the build: a snapshot with six new files had grown to
239,442 bytes without a word.

The overlay table and the vectors (10 bytes each, 1,900 of them) share 64 KB
with the last packed segment of code, which is 32 KB at most now
(`mk/dos.lnk`); with 48 KB five tests did not link.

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

- `mk/ovl.mk` lists the sections and the modules that are resident.
- `mk/ovl.hot` lists functions of overlaid modules that stay resident.
- `mk/dos.lnk` holds the fixed options of the linker.
- `mk/ovl.py` compiles (`build`), writes the sections for the linker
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

## Rules for authors

1. Function pointers may go anywhere, also to static functions. The linker
   leads each through a resident vector. `tests/overlay` proves it.
2. The compiler loads the segment only once when two functions of one file are
   used together; the linker then misses the second. `mk/ovl.py` finds these
   functions and compiles the file again with a table that names them. Nothing
   to do, but compile files of GUS.EXE only through `mk/ovl.py`.
3. No constants in code (`-zc`) in GUS.EXE: a pointer to one goes bad when its
   section moves. This departs from DR-13; unit tests still use `-zc`.
4. Declare an extern constant in a header that its own file includes, so that
   all files agree on where it lies. The check reports a file that does not.
5. (Calc and Cards: `MODULE_h` in `mk/ovl.hot`, see Halves.) A function that runs for a key, in an idle slice of normal typing or on the
   tick belongs in a resident module or in `mk/ovl.hot`, with the functions it
   calls. Its file keeps its name in `mk/ovl.mk`.
6. What an interrupt or DOS calls (`crit_error`) must be resident.
7. A new module needs a place in `mk/ovl.mk`, or the build stops. Give it a
   section unless rule 5 or 6 applies. Join modules that always work together.
8. Static data is always resident, also that of overlaid modules. Take large
   buffers from gusmem while they are needed.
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

## If the budget breaks

28 KB of the budget are free, of the aim nothing. In this order:

| Measure | Saves (estimates) |
|---|---:|
| Static buffers of txregex (2.5 KB), txfind, ntindex, shedit, gssload and wrsetup (1 KB each) from gusmem while they are used | up to 8 KB |
| Overlay area of 48 KB: Calc's four sections no longer fit | 16 KB, not advised |
| Large static buffers of the kit and the text core (6 and 9 KB) | up to 8 KB |

A separate GUSPRINT.EXE would save little: the print code is overlaid. Dropping PDF (LT-15) saves
2.6 KB on disk and nothing resident.
