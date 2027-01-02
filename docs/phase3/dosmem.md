# Where the memory of GUS-Lite goes on DOS

Step 0 of the [Phase 3 plan](../phase3.md). Measured on 2027-01-01 with the tree of c4559da. Nothing was cut and no product source was changed.

Each number has one of three marks:

- **Measured**: from the linker map, the object files, a trial link, or a run in emu2. Tables without a mark are of this kind. `tools/dosmem.py build/w/dos/gus.exe build/w/dos/gus.map` prints them again.
- **Private copy**: measured with a changed copy of GUS or emu2 outside the tree. The script does not repeat it. [How it was measured](#how-it-was-measured) says what was changed.
- **Estimate** or **from memory**: not measured. It may be wrong.

KB is 1,024 bytes.

## The answer in short

1. **The budget counts about half of what GUS takes.** It counts 206,162 bytes, or 201 KB. With an empty Write document open, GUS holds about 390 KB.
2. **27 KB are taken by accident.** The C runtime enlarges its near heap to the limit when the program starts, to keep the arguments and the environment there. One call gives 27,216 bytes back (private copy).
3. **Dropping cross-program features saves little.** Charts, search, packets, clipboard and macros together free 5,152 resident bytes of 206,162. Their code is in overlays already.
4. **Links between documents, mail merge and usage statistics cost nothing.** They are not in the Lite edition.
5. **Windows are expensive.** The first document takes 36 KB before a letter is typed, and 25,132 bytes of that are four buffers. With 80 KB taken by DOS and utilities, GUS cannot open the last window of the smoke test.

The cheapest savings are in buffers and in the runtime, not in features. They are in [section 6](#6-candidates).

## 1. The whole 640 K

### GUS itself

| Part | Bytes | Source |
|---|---:|---|
| Resident code and data (the budget counts only this) | 206,162 | map |
| Overlay area | 81,920 | map |
| Stack | 10,240 | map |
| Near heap of the C runtime: the data segment grows to 64 KB | 27,280 | log of emu2: the program grows from 48EEh to 4F97h paragraphs |
| Left free for DOS on purpose (`MEM_RESERVE`) | 4,096 | `src/os/os_dos.c` |
| **Fixed, before the heap** | **329,698** | sum |

The rest of the 640 K, less DOS, is the heap. GUS takes all of it at the start, and uses part of it itself:

| In the heap | Bytes | When | Source |
|---|---:|---|---|
| Tables of 2,048 handles | 10,240 | always | `src/mem/gusmem.c` |
| Two copies of the screen, 3 bytes a cell | 12,272 | always | private copy |
| Table of the swap file, for 2 MB | 4,100 | always | private copy |
| Key map | 3,572 | always | private copy |
| Buffers of the document service (`DocBufs`) | 25,132 | while any document is open | private copy |
| Work buffers of Calc (`CaRoom`) | 12,908 | while a workbook is open | private copy |

315 KB are taken for the heap when the program starts.

| With | Free, KB | In use, KB |
|---|---:|---:|
| Desk only | 279 | 36 |
| Write, an empty document | 243 | 72 |
| Calc, an empty workbook | 229 | 86 |
| Write, a text of 56390 bytes | 186 | 129 |
| Windows left open: Write | 243 | 72 |
| Windows left open: and Calc | 205 | 110 |
| Windows left open: and Cards | 193 | 122 |
| Windows left open: and Notes | 169 | 146 |
| Windows left open: and search and viewer | 130 | 185 |

About GUS gives these numbers in KB; its own dialog is open then and is counted (about 2 KB). A text of 56,390 bytes takes 57 KB more than an empty document, so a byte of plain text costs about a byte.

### DOS and utilities

All sizes in this table are **from memory**. No DOS and no driver is in this tree, and none could be measured here. They differ by version and by settings. Measure them with `MEM /C` on the owner's PC before the budget is fixed.

| Conventional memory, KB | 8088 or 286 without XMS | 286 or better with XMS, `DOS=HIGH` |
|---|---:|---:|
| MS-DOS 5 or 6, with `FILES=30` and buffers | 62 | 20 (HIMEM.SYS included) |
| COMMAND.COM, resident part | 4 | 4 |
| Mouse driver (Microsoft 8; CuteMouse is about 4) | 15 | 15 |
| KEYB and country | 6 | 6 |
| Disk cache | 14 (a small one in EMS or conventional memory) | 28 (SMARTDRV 4, its buffer in XMS) |
| Packet driver | 5 | 5 |
| **Together** | **106** | **78** |
| Only DOS, COMMAND.COM and mouse | 81 | 39 |
| A network redirector in place of the packet driver (NetWare shell with IPX) | about 60 more | about 60 more, less with a shell in XMS |

- An 8088 has no XMS, and a 286 has it only with memory above 1 MB and HIMEM.SYS. So `DOS=HIGH` is not possible in the first column. SMARTDRV 4 does not run there either.
- On a 386 with EMM386, drivers can go into upper memory. That is not counted here.
- mTCP is a library linked into the program, not a resident driver. Its cost is in GUS, not in this table. Only the packet driver is resident.

### What is left

The heap is 317 KB less what DOS and utilities take: emu2 takes 2 KB, and GUS finds 315. A copy of emu2 with less memory confirmed the line: with 60 KB less GUS finds 255 KB, with 190 KB less 125 (private copy).

| KB | 8088, only mouse (81) | 8088, all (106) | 286 or better, all (78) |
|---|---:|---:|---:|
| Heap when GUS starts | 236 | 211 | 239 |
| Left for documents in Write, now | 164 | 139 | 167 |
| Left for documents in Calc, now | 150 | 125 | 153 |
| Left in Write, with the near heap given back (candidate 1) | 190 | 165 | 193 |

"Left" is calculated from the table of emu2 above. The DOS part is from memory.

GUS does not start with a heap of less than 96 KB (`MEM_LEAST`). So DOS and utilities may take about 221 KB.

One session opens Write, Calc, Cards, Notes, search and the viewer, and leaves all open (the smoke test). It was run with less memory (private copy of emu2):

| DOS and utilities take, KB | GUS now | With the near heap given back |
|---|---|---|
| 70, 75 | passes | 70 passes |
| 80, 85, 90 | the viewer: "Cannot open NOTES.TXT: there is not enough memory" (seen at 90; 80 and 85 stop at the same step) | 80, 90 pass |
| 100 | not run | passes |
| 110 | the search does not finish | stops at the viewer |
| 130 | "Cannot search: there is not enough memory" | not run |

The numbers on the left do not include the 2 KB of emu2 itself. So with the full set of an 8088 (106 KB) four small windows open today (Write, Calc, Cards, Notes), but a search after them fails.

## 2. Resident GUS

| Part | Bytes |
|---|---:|
| Code of modules that are resident as a whole | 75,739 |
| Functions of overlaid modules that are kept resident | 36,665 |
| C runtime, code | 9,430 |
| Overlay manager, code | 5,492 |
| Overlay manager, table of sections | 4,202 |
| Overlay manager, vectors (1294 of 10 bytes) | 12,940 |
| Data: constants, tables, texts | 32,172 |
| Data that is zero at the start: buffers, variables | 28,718 |
| Gaps between objects and segments | 804 |
| **Resident, as `ovl.py budget` counts it** | 206,162 |
| Overlay area | 81,920 |
| Stack | 10,240 |
| **The program in memory when it starts** | 298,322 |

| Of the data | Constants | Texts among them | Zero at the start |
|---|---:|---:|---:|
| of modules that are resident as a whole | 1,743 | 262 | 10,695 |
| of modules in overlays, and resources | 30,429 | 16,426 | 18,023 |

- Of 127,326 bytes of resident code, 66,930 (53 percent) are whole modules of the editor, the text store, the screen kit and the memory layer: what a key or a repaint uses.
- The overlay manager, its table and its vectors take 22,634 bytes.
- 48,452 bytes of data belong to modules that are in overlays. Ordinary constants cannot go into an overlay section (rule 3 in [dosfit.md](../phase0/dosfit.md)), so they are always there.

### By directory

"Functions kept" are functions of overlaid modules that `tools/mk/ovl.hot` keeps resident. "Gates" are the joints between sections.

| Directory | Resident | Code | Functions kept | Data | Vectors | of data: texts | of data: zero | In overlays |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| src/tui | 41,308 | 25,131 | 5,794 | 9,263 | 1,120 | 944 | 6,843 | 92,787 |
| src/edit | 30,649 | 24,030 | 685 | 5,214 | 720 | 375 | 4,188 | 47,595 |
| src/text | 22,228 | 13,436 | 2,925 | 5,347 | 520 | 344 | 4,594 | 84,528 |
| src/write | 13,287 | 0 | 8,249 | 3,788 | 1,250 | 1,266 | 1,924 | 97,290 |
| C runtime | 9,926 | 9,430 | 0 | 496 | 0 | 0 | 303 | 0 |
| src/calc | 7,952 | 0 | 2,043 | 4,779 | 1,130 | 2,362 | 1,367 | 184,273 |
| src/core | 6,547 | 5,586 | 0 | 931 | 30 | 234 | 0 | 7,424 |
| overlay manager | 5,492 | 5,492 | 0 | 0 | 0 | 0 | 0 | 0 |
| src/os | 5,482 | 866 | 2,963 | 1,213 | 440 | 129 | 819 | 16,705 |
| src/form | 5,433 | 0 | 282 | 4,961 | 190 | 1,414 | 1,095 | 102,424 |
| src/doc | 5,411 | 0 | 4,225 | 996 | 190 | 263 | 675 | 44,697 |
| src/desk | 4,940 | 0 | 1,412 | 2,828 | 700 | 819 | 1,472 | 52,487 |
| src/app | 4,660 | 0 | 1,853 | 1,947 | 860 | 1,091 | 501 | 53,041 |
| src/mem | 4,546 | 4,333 | 0 | 183 | 30 | 94 | 84 | 3,758 |
| src/rec | 4,142 | 0 | 2,436 | 1,296 | 410 | 358 | 675 | 90,107 |
| src/print | 3,852 | 0 | 35 | 3,257 | 560 | 1,423 | 813 | 99,759 |
| src/notes | 3,177 | 0 | 1,966 | 841 | 370 | 449 | 185 | 44,367 |
| src/show | 3,131 | 0 | 378 | 2,253 | 500 | 653 | 876 | 51,872 |
| resources | 3,030 | 0 | 0 | 2,460 | 570 | 55 | 0 | 182,239 |
| src/cal | 2,969 | 0 | 207 | 2,412 | 350 | 1,313 | 693 | 94,354 |
| src/plan | 2,726 | 0 | 967 | 1,399 | 360 | 490 | 537 | 50,905 |
| src/cards | 2,199 | 0 | 245 | 1,634 | 320 | 838 | 407 | 32,891 |
| src/io | 2,014 | 1,940 | 0 | 54 | 20 | 36 | 2 | 2,526 |
| gates | 1,700 | 0 | 0 | 0 | 1,700 | 0 | 0 | 63,338 |
| src/term | 1,562 | 0 | 0 | 1,262 | 300 | 569 | 412 | 29,314 |
| src/sync | 866 | 0 | 0 | 786 | 80 | 619 | 46 | 21,089 |
| src/main | 555 | 417 | 0 | 138 | 0 | 0 | 42 | 0 |
| src/maint | 426 | 0 | 0 | 356 | 70 | 211 | 0 | 6,273 |
| src/chart | 403 | 0 | 0 | 373 | 30 | 141 | 0 | 19,822 |
| src/spell | 349 | 0 | 0 | 279 | 70 | 117 | 128 | 8,110 |
| src/find | 179 | 0 | 0 | 139 | 40 | 76 | 37 | 10,895 |
| src/admin | 15 | 0 | 0 | 5 | 10 | 5 | 0 | 341 |
| **Together** | 201,156 | 90,661 | 36,665 | 60,890 | 12,940 | 16,688 | 28,718 | 1,595,211 |

### By object file

The 40 largest. `tools/dosmem.py EXE MAP modules --all` prints all.

| Module | Of | Resident | Code | Data | Vectors | In overlays |
|---|---:|---:|---:|---:|---:|---:|
| edrows | src/edit | 11,639 | 11,569 | 0 | 70 | 2,212 |
| txstore | src/text | 9,362 | 7,290 | 2,052 | 20 | 2,567 |
| edtext | src/edit | 7,432 | 3,264 | 4,098 | 70 | 5,522 |
| scr_core | src/tui | 7,147 | 6,520 | 597 | 30 | 1,362 |
| tui_paint | src/tui | 6,388 | 6,197 | 191 | 0 | 0 |
| txop | src/text | 5,487 | 5,367 | 0 | 120 | 3,853 |
| tui_res | src/tui | 5,010 | 2,697 | 2,313 | 0 | 0 |
| gusmem | src/mem | 4,385 | 4,333 | 52 | 0 | 1,496 |
| tui_loop | src/tui | 4,284 | 4,061 | 223 | 0 | 555 |
| edview | src/edit | 3,874 | 3,814 | 0 | 60 | 1,900 |
| gusdoc | src/doc | 3,831 | 3,275 | 466 | 90 | 11,049 |
| os_dos | src/os | 3,813 | 2,963 | 750 | 100 | 5,982 |
| wrspell | src/write | 3,716 | 3,053 | 583 | 80 | 4,328 |
| wrwin | src/write | 2,935 | 2,609 | 206 | 120 | 2,465 |
| tui_stat | src/tui | 2,740 | 2,258 | 472 | 10 | 165 |
| guscore | src/core | 2,649 | 2,614 | 35 | 0 | 0 |
| edpaint | src/edit | 2,647 | 2,603 | 14 | 30 | 531 |
| tui_win | src/tui | 2,625 | 2,518 | 27 | 80 | 5,159 |
| gusres | resources | 2,460 | 0 | 2,460 | 0 | 0 |
| novlldr | overlay manager | 2,456 | 2,456 | 0 | 0 | 0 |
| fmfunc | src/form | 2,364 | 0 | 2,324 | 40 | 2,257 |
| txcmt | src/text | 2,245 | 1,965 | 170 | 110 | 10,084 |
| gusdate | src/core | 2,211 | 2,174 | 37 | 0 | 0 |
| scr_pc | src/tui | 2,180 | 1,669 | 491 | 20 | 238 |
| tui_keys | src/tui | 2,074 | 1,722 | 302 | 50 | 3,053 |
| gusio | src/io | 1,940 | 1,940 | 0 | 0 | 0 |
| recbook | src/rec | 1,662 | 1,613 | 19 | 30 | 2,808 |
| txgw | src/text | 1,509 | 0 | 1,479 | 30 | 11,640 |
| scr_tty | src/tui | 1,481 | 0 | 1,371 | 110 | 7,706 |
| tui_cmd | src/tui | 1,461 | 1,196 | 255 | 10 | 437 |
| ntwin | src/notes | 1,268 | 922 | 216 | 130 | 6,431 |
| edcmd | src/edit | 1,265 | 1,210 | 5 | 50 | 1,766 |
| edmove | src/edit | 1,248 | 1,152 | 56 | 40 | 589 |
| tui_menu | src/tui | 1,212 | 190 | 942 | 80 | 6,622 |
| guscrc | src/core | 1,155 | 515 | 640 | 0 | 0 |
| pr_metrics | src/print | 1,126 | 0 | 1,126 | 0 | 3,236 |
| dkmain | src/desk | 1,115 | 798 | 227 | 90 | 1,722 |
| ovldbg | overlay manager | 1,101 | 1,101 | 0 | 0 | 0 |
| cdmain | src/cards | 1,043 | 245 | 628 | 170 | 8,879 |
| cawin | src/calc | 941 | 663 | 138 | 140 | 16,715 |

### Largest symbols

The 40 largest. A span runs from one symbol to the next, so static data without a name counts with the symbol before it. `inttable` is in the C runtime.

| Symbol | Module | Kind | Bytes |
|---|---:|---:|---:|
| ed_op | edtext | data | 4,096 |
| new_run | txstore | data | 2,048 |
| ring | tui_res | data | 2,048 |
| builtin | fmfunc | data | 1,512 |
| send_spans | scr_core | code | 1,003 |
| follow | edview | code | 899 |
| gr_cmd_sum | gusres | data | 898 |
| gus_vfmt | guscore | code | 857 |
| pr_fonts | pr_metrics | data | 812 |
| gr_cmd_sorted | gusres | data | 808 |
| keys | tui_menu | data | 800 |
| delete_char | edtext | code | 790 |
| inttable | dointr | code | 788 |
| scratch | castore | data | 768 |
| more_above | edrows | code | 743 |
| (constants without a name) | fmfunc | data | 740 |
| paint_frame | tui_paint | code | 736 |
| ed_rows_change | edrows | code | 723 |
| new_line | wrspell | code | 666 |
| ed_type | edtext | code | 659 |
| step | tui_loop | code | 641 |
| wr_win_command | wrwin | code | 633 |
| next_slowly | txop | code | 627 |
| idle | recbook | code | 593 |
| gr_files | gusres | data | 580 |
| ed_rows_insert | edrows | code | 576 |
| file_command | wrwin | code | 576 |
| ed_command | edcmd | code | 570 |
| mem_resize | gusmem | code | 561 |
| form | dksearch | data | 560 |
| rewrap | edrows | code | 554 |
| scroll_band | scr_core | code | 551 |
| join_next | txstore | code | 545 |
| P | fmcomp | data | 542 |
| c | wrspell | data | 536 |
| tx_op_complete | txop | code | 531 |
| visit | tui_paint | code | 527 |
| idle | cawin | code | 524 |
| examine | txop | code | 523 |
| outb | scr_tty | data | 512 |

### Runtime, tables, texts

| | Bytes | |
|---|---:|---|
| C runtime, code and data | 9,926 | of it about 4,961 for the environment, the arguments, `malloc` and multibyte characters, and 1,326 for `int86` and its like |
| Overlay manager, code, table and vectors | 22,634 | |
| Tables of the resources (`gusres`) | 2,460 | the resources themselves are in overlays, 182,239 bytes |
| Character tables (`scr_chars`, `tui_chars`, `pr_chars`) | 307 | data only; the large tables are in overlays |
| Key maps and names of keys (`tui_keys`) | 302 | data only; the maps are in an overlay, and 3,572 bytes of the heap hold the one in use |
| Texts in the data | 16,688 | printable runs of 3 characters or more with an end; names of functions and formats, not the texts of the screen |

16688 bytes of text in the resident data; the most in:

| Module | Of | Text |
|---|---:|---:|
| fmfunc | src/form | 715 |
| pr_pdf | src/print | 489 |
| clical | src/cal | 362 |
| cadlg | src/calc | 340 |
| symain | src/sync | 324 |
| cdvcard | src/cards | 314 |
| dkset | src/desk | 303 |
| catest | src/calc | 299 |
| fmtext | src/form | 283 |
| clzone | src/cal | 278 |
| appmain | src/app | 270 |
| tmconn | src/term | 253 |

## 3. By feature

**From symbols** adds up what the object files of a feature hold. **Measured by link** links GUS.EXE again without these files, with a stub in their place, and compares. The trial programs are never run. Calls and menu words in other files stay in both, so a real removal frees a little more. The numbers of the two differ by rounding, by the table of sections and by the vectors of other files.

| Group | Resident | Code | Data | Vectors | In overlays | Files |
|---|---:|---:|---:|---:|---:|---:|
| Links between documents | 0 | 0 | 0 | 0 | 0 | 0 |
| Mail merge | 0 | 0 | 0 | 0 | 0 | 0 |
| Usage statistics | 0 | 0 | 0 | 0 | 0 | 0 |
| Charts, all of them | 1,372 | 156 | 926 | 290 | 41,588 | 12 |
|   of these, in Write | 31 | 0 | 31 | 0 | 1,436 | 1 |
| Search across modules | 1,125 | 124 | 851 | 150 | 19,243 | 6 |
| Change packets | 921 | 0 | 791 | 130 | 24,185 | 10 |
| Clipboard with formats | 446 | 76 | 250 | 120 | 19,383 | 6 |
|   of these, files and history | 59 | 0 | 39 | 20 | 5,232 | 2 |
| Help and manual | 609 | 28 | 391 | 190 | 42,400 | 9 |
| Print: PostScript | 352 | 0 | 262 | 90 | 7,009 | 1 |
| Print: PDF | 792 | 0 | 692 | 100 | 9,503 | 3 |
| Print: PCL | 376 | 0 | 306 | 70 | 3,472 | 1 |
| Print: dot matrix and plain | 405 | 0 | 235 | 170 | 5,033 | 3 |
| Print: all four | 1,925 | 0 | 1,495 | 430 | 25,017 | 8 |
| Print: preview | 335 | 90 | 95 | 150 | 9,645 | 2 |
| Print: in the background, queue | 862 | 375 | 287 | 200 | 5,928 | 2 |
| Spelling | 4,065 | 3,053 | 862 | 150 | 12,438 | 5 |
| Progress boxes | 39 | 0 | 9 | 30 | 323 | 1 |
| Journal and recovery | 1,641 | 1,109 | 382 | 150 | 24,821 | 7 |
|   of these, versions | 123 | 102 | 11 | 10 | 9,369 | 1 |
| Comments and suggestions | 2,581 | 1,965 | 386 | 230 | 30,786 | 6 |
| Macros | 854 | 752 | 32 | 70 | 1,994 | 1 |
| Linear mode | 425 | 40 | 175 | 210 | 15,618 | 11 |
| VT100 driver for DOS | 1,597 | 0 | 1,477 | 120 | 13,521 | 3 |
| Swapping, EMS and XMS | 219 | 0 | 189 | 30 | 3,531 | 2 |
| 8087 driver | 572 | 0 | 292 | 280 | 2,992 | 1 |
| Charts, search, packets, clipboard, macros | 4,718 | 1,108 | 2,850 | 760 | 106,393 | 35 |
| Module: Term | 2,241 | 597 | 1,324 | 320 | 36,758 | 12 |
| Module: Show | 3,151 | 378 | 2,253 | 520 | 62,840 | 17 |
| Module: Plan | 2,746 | 967 | 1,399 | 380 | 59,447 | 16 |
| Module: Cal | 3,208 | 207 | 2,631 | 370 | 110,318 | 21 |
| Module: Notes | 3,197 | 1,966 | 841 | 390 | 51,229 | 15 |
| Module: Cards | 2,219 | 245 | 1,634 | 340 | 40,123 | 10 |
| All six modules above | 16,762 | 4,360 | 10,082 | 2,320 | 360,715 | 91 |

| Left out | Resident bytes freed | Overlay bytes freed | Names that others still use |
|---|---:|---:|---:|
| Charts, all of them | 1,552 | 43,632 | 16 |
|   of these, in Write | 16 | 1,488 | 2 |
| Search across modules | 1,152 | 19,792 | 9 |
| Change packets | 1,072 | 25,200 | 7 |
| Clipboard with formats | 480 | 20,656 | 27 |
|   of these, files and history | 48 | 5,472 | 14 |
| Help and manual | 640 | 42,832 | 15 |
| Print: PostScript | 368 | 7,120 | 1 |
| Print: PDF | 848 | 9,776 | 1 |
| Print: PCL | 400 | 3,536 | 1 |
| Print: dot matrix and plain | 400 | 5,136 | 3 |
| Print: all four | 2,016 | 25,584 | 6 |
| Print: preview | 352 | 9,856 | 2 |
| Print: in the background, queue | 864 | 6,352 | 7 |
| Spelling | 4,160 | 12,816 | 10 |
| Progress boxes | 64 | 736 | 8 |
| Journal and recovery | 1,792 | 26,448 | 65 |
|   of these, versions | 160 | 9,568 | 17 |
| Comments and suggestions | 2,688 | 32,224 | 50 |
| Macros | 896 | 2,128 | 8 |
| Linear mode | 528 | 16,992 | 26 |
| VT100 driver for DOS | 1,632 | 13,872 | 10 |
| Swapping, EMS and XMS | 304 | 3,648 | 6 |
| 8087 driver | 592 | 3,008 | 1 |
| Charts, search, packets, clipboard, macros | 5,152 | 111,296 | 66 |
| Module: Term | 2,448 | 38,432 | 5 |
| Module: Show | 3,504 | 66,240 | 6 |
| Module: Plan | 3,040 | 63,408 | 4 |
| Module: Cal | 3,680 | 115,536 | 4 |
| Module: Notes | 3,328 | 53,632 | 3 |
| Module: Cards | 2,448 | 43,648 | 6 |
| All six modules above | 18,496 | 381,040 | 26 |

The files of each group are in `GROUPS` of `tools/dosmem.py`.

| Feature asked about | Result |
|---|---|
| Links between documents | Not in the Lite edition (`tools/mk/full.mk`). Nothing to free. Links between notes, `[[title]]`, are part of Notes. |
| Mail merge | Not in the Lite edition. Nothing to free. |
| Usage statistics | Not in the Lite edition. Nothing to free. |
| Charts in Write and Show | Write has one file, 31 bytes resident. Show draws with the code that Calc uses. Only dropping all charts frees something: 1,552. |
| Search across modules | 1,152 |
| Packet exchange | 1,072 |
| Clipboard with formats | 480 for all of it, which would also take away cut and paste. Files and history alone: 48. |
| Help | 640 |
| Printing | 2,016 for all four kinds of printer output |
| Spelling | 4,160, the most of any feature: the marks under words as you type must be resident |
| Progress | 64 |
| Journal and recovery | 1,792. Part of `gusdoc`, which stays, serves it as well; that part was not separated. |

## 4. Overlays

261 sections, 1,597,776 bytes.

| Size | Sections | Bytes |
|---|---:|---:|
| over 16 KB | 9 | 188,832 |
| 8 to 16 KB | 51 | 582,624 |
| 4 to 8 KB | 97 | 601,472 |
| up to 4 KB | 104 | 224,848 |

| Section | Bytes |
|---|---:|
| cawin_h + caline_h + cabook_h + castore_h + caedit_h + carule_h + cahide_h + camore_h + caarr_h + castat_h | 28,272 |
| tui_dlg + tui_ctl + tui_std + tui_ahead + gr_dialogs + gr_dialogs_m | 25,296 |
| ntmain + ntwin + ntindex + ntscan + ntnote + ntkeep | 23,504 |
| appmain + appset + appfile + apprec + appremind + appmod + appaccmd + dkmain + scr_core_h + scr_pc_h + tui_loop_h + tui_cmd_h + gusmem_h | 19,744 |
| gr_func | 19,344 |
| pr_hytab | 19,280 |
| gusdoc + docjrnl + doclock + doclock_dos | 18,384 |
| fnfind + fnwalk + fnscan + dksearch | 18,160 |
| dkfiles + dkpane | 16,848 |
| pr_para | 15,936 |
| clwin + clpaint | 15,312 |
| shpage + shprint + shpic | 14,976 |

| Together in the area | Bytes | Parts |
|---|---:|---:|
| Calc: a key or an Enter | 67,616 | cawin_h 28,272, cacalc_h 14,912, fmdec_h 10,976, fmcomp_h 5,920, caop_h 4,192, cakind_h 3,344 |
| Calc: and functions, decimals, formats | 88,592 | cawin_h 28,272, cacalc_h 14,912, fmdec_h 10,976, fmcomp_h 5,920, caop_h 4,192, cakind_h 3,344, fmeval_w 6,384, fmdec_w 5,920, cabook_w 8,672 |
| Cards: a key | 26,208 | rechead_h 7,152, recval_h 3,120, recview_h 11,808, cdmain_h 4,128 |
| Plan: a key | 10,000 | plmain_h 10,000 |
| Show: a key | 7,376 | shwin_h 3,728, shdeck_h 3,648 |

**Why the area is 81,920 bytes.** Typing in Calc needs six sections at once, 67,616 bytes, and the status line and menus need some beside them. With 65,536 bytes each Enter in Calc loaded 8 to 15 sections (dosfit.md, fourth pass). The entries that also use functions, decimals and formats need 88,592, which is more than the area; they load a little when they take turns. A key in Write loads nothing at all, and Cards needs 26,208. So Calc alone decides the size.

Largest sections after that of Calc: dialogs (25,296), Notes (23,504) and the start and end of a session (19,744).

## 5. Programs of the period

All **from memory**, rounded, with no source in this tree. They say what was printed on the box or commonly seen, not what was measured.

| Program | Memory it asked for | How it was built |
|---|---|---|
| WordPerfect 5.1 | about 384 KB free | overlays; one program |
| Word 5.5 | 384 KB or more | overlays; one program |
| Works 2 | 512 KB | four programs in one; overlays |
| Lotus 1-2-3 2.x | 256 to 320 KB | spreadsheet kept whole in memory |

GUS holds about 318 KB before its heap and about 390 KB with an empty document. That is at the upper end of this group. In return its nine programs can have windows open side by side, and 80 KB of it are the overlay area. So the feeling that GUS keeps a lot is right. The reasons are buffers, the near heap and code for keys, much less the features.

## 6. Candidates

Sorted by bytes within each group. "Frees" is conventional memory. Where it is not resident memory in the sense of the budget, the line says so. Savings of two candidates can overlap; the text says where.

### No loss to the user

**1. Give the near heap back at the start.** Frees 27,216 (private copy; not in the budget's count). Effort: small, one call of `_nheapshrink()` in `main.c` and a test. The whole `make smoke-dos` passed with it.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**2. The code of the editor as a section that stays in the area.** Frees 20,000 to 30,000 (estimate: `src/edit` has 24,030 bytes of resident code, `src/write` 8,249). Typing in Write leaves the 80 KB area unused today. Effort: large; `ovl.hot` must be tuned again with traces. Price: one or two loads when the user changes windows.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**3. Smaller buffers of the document service on DOS.** Frees 10,000 to 16,000 while a document is open (estimate; heap, not in the budget's count). Three of the four buffers hold 8 KB for the longest possible operation or piece of a file. Effort: medium. Price: saving may take longer.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**4. Constants and texts of overlaid modules into their sections.** Frees 8,000 to 15,000 (estimate; 30,429 bytes are there). The PostScript and PDF drivers do it already (`GUS_CODE`). Effort: medium to large. Risk: a pointer to such a constant goes bad without a warning.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**5. Static buffers of overlaid modules from the heap, only while used.** Frees 8,000 to 12,000 (estimate; 18,023 bytes are there). Effort: medium, many small changes. Price: none, but each needs an answer for "no memory".
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**6. Shared work buffers in Calc.** Frees about 6,000 while a workbook is open (estimate of 12,908; heap). Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**7. Share the buffer of the editor (`ed_op`, 4,096) with that of the document service.** Frees about 4,000 (estimate). Effort: medium; both are in use during one change, so it needs care.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**8. Stack of 6 KB in place of 10.** Frees 4,096 (measured by size; not in the budget's count). The deepest stack seen is 3,756 bytes, and the unit tests pass with 6 KB (dosfit.md). Effort: small. Price: less reserve for interrupts of drivers.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**9. Screen copies of 2 bytes a cell on DOS.** Frees about 4,000 (estimate; heap). Effort: medium; the monochrome look of a cell would be worked out when it is painted.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**10. Own start-up code in place of the runtime's environment, `malloc` and multibyte parts.** Frees 3,000 to 4,000 (estimate of 4,961). Effort: medium. It also does what candidate 1 does.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

### Something is lost

**11. An overlay area of 64 KB.** Frees 16,384 (measured by size). Lost: speed in Calc. Each Enter loaded 8 to 15 sections when it was tried. Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**12. Leave out Term, Show, Plan, Cal, Notes and Cards.** Frees 18,496 for all six, 2,448 to 3,680 for each (measured by link). `INSTALL` can leave their files off the disk already, but their resident part stays. Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**13. Fewer handles and a smaller swap file.** Frees up to 8,000 (estimate; heap): 5,120 with 1,024 handles, 3,072 with a swap file of 512 KB. Lost: the largest documents. How many handles a large document needs was not measured. Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**14. No charts, search, packets, clipboard formats and macros.** Frees 5,152 together (measured by link). Lost: all five, and cut and paste with them, as the clipboard was taken out whole. Effort: medium. Not advised: much is lost for little.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**15. No spelling.** Frees 4,160 (measured by link). Lost: F7 and the marks under words. Only the marks: about 3,000 (estimate). Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**16. No comments and suggestions.** Frees 2,688 (measured by link). Lost: reviewing in Write; co-editing may want it. Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**17. No VT100 driver in GUS.EXE.** Frees 1,632 (measured by link). Lost: GUS on a PC whose screen the PC driver refuses. Term has its own emulation and keeps it. Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

### Proposed order and budget

Candidate 1 first, then 3, 5 and 8. Together they free 49,000 to 59,000 bytes with a document open, if the estimates hold, and no user loses a feature. Candidate 2 comes next if the network client needs more.

Proposed sentence:

> GUS-Lite fits on 640 K with MS-DOS 5 or 6 loaded low, COMMAND.COM, a mouse driver, KEYB, a small disk cache and a packet driver loaded (106 KB together), leaving 160 KB for documents in Write with one document open.

Today it leaves 139 KB; with candidate 1 alone, 165. The sentence does not include the network client. If the client is linked in, its size comes off the 160, or off what candidates 2 to 5 free.

The budget should then be checked as free heap in emu2 with an empty document open, not as resident bytes. The present number misses the near heap, the stack and every buffer in the heap. For this sentence GUS must show at least 264 KB free in emu2 (it shows 243 today).

- [ ] Accept  - [ ] Reject  - [ ] Change the set of utilities  - [ ] Change the number
**Owner's note:**

## 7. The network client

Nothing is measured yet. mTCP is not in this tree and not in `.tools`, so its size is **unknown**. What is known:

| | Size | Source |
|---|---:|---|
| Packet driver and network buffers together | 52 KB | a budget in `docs/spec.md`, not a measurement |
| mTCP programs, whole | 128 to 384 KB of memory in the PC | the mTCP manual, as quoted in `docs/spec.md` |
| GUS's serial line: interrupt part, resident | 636 | `os_irq_dos`, measured |
| GUS's serial line: the rest, in an overlay | 2,544 | `os_ser_dos`, measured |

How to size it later:

1. Compile the mTCP files for ARP, IP, TCP and DNS with GUS's compiler options, without the others. Add up the segments with `tools/dosmem.py`.
2. Divide them. What the packet driver calls (the receiver) and its buffers must be resident, as an interrupt can come at any time. The rest can go into a section.
3. Count the buffers by setting: receive buffers of a full Ethernet frame (1,514 bytes) times their number, plus the window of one TCP connection.
4. Link it into GUS.EXE with a stub for the protocol, as the trial links here do, and read the resident difference and the free heap in emu2.
5. Measure the same as a helper program of its own, and compare what is left for documents.
6. mTCP is written in C++. Check that its objects work with the overlay manager before anything else.

## How it was measured

- `tools/dosmem.py` reads the map, and the objects and libraries that the map names. It adds to 201,156 bytes; the table of sections and gaps make the rest of 206,162.
- emu2 ran GUS.EXE as in `make smoke-dos`. emu2 is not a PC: it has no real DOS and no drivers, and its video memory and BIOS take nothing.
- **Private copy, heap.** `gusmem.c` reported the size of each block that it gave out or took back through a DOS call that emu2 logs.
- **Private copy, near heap.** `main()` called `_nheapshrink()` first. emu2's log shows the program shrinking from 4FA0h to 48FBh paragraphs, 27,216 bytes. About GUS showed 341 KB in place of 315, and with an empty document 270 free in place of 243.
- **Private copy, less memory.** emu2 was built with the top of its memory lowered by a given number of KB.
- These copies are not in the repository.
