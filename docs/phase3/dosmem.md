# Where the memory of GUS-Lite goes on DOS

Step 0 of the [Phase 3 plan](../phase3.md). Measured on 2027-01-01 with the tree of c4559da, and again on the same day after candidates 1, 3, 5 and 8 were carried out. The tables show the state after them; where the text says "before", it means c4559da.

Each number has one of three marks:

- **Measured**: from the linker map, the object files, a trial link, or a run in emu2. Tables without a mark are of this kind. `tools/dosmem.py build/w/dos/gus.exe build/w/dos/gus.map` prints them again.
- **Private copy**: measured with a changed copy of GUS or emu2 outside the tree. The script does not repeat it. [How it was measured](#how-it-was-measured) says what was changed.
- **Estimate** or **from memory**: not measured. It may be wrong.

KB is 1,024 bytes.

## The answer in short

1. **The old budget counted about half of what GUS takes.** It counted the 206,162 resident bytes, or 201 KB. With an empty Write document open, GUS held about 390 KB; now it is 341 KB. The [new budget](#the-budget) counts all of it.
2. **27 KB were taken by accident.** The C runtime enlarges its near heap to the limit when the program starts, to keep the arguments and the environment there. One call gives 27,216 bytes back (done).
3. **Dropping cross-program features saves little.** Charts, search, packets, clipboard and macros together free 4,624 resident bytes of 198,738. Their code is in overlays already.
4. **Links between documents, mail merge and usage statistics cost nothing.** They are not in the Lite edition.
5. **Windows are expensive.** The first document takes 24 KB before a letter is typed, and 12,852 bytes of that are the buffers of the document service (36 KB and 25,132 bytes before candidate 3). Before the changes GUS could not open the last window of the smoke test with 80 KB taken by DOS and utilities; now it can with 106 KB.

The cheapest savings were in buffers and in the runtime, not in features. They are in [section 6](#6-candidates).

## 1. The whole 640 K

### GUS itself

| Part | Bytes | Source |
|---|---:|---|
| Resident code and data | 198,738 | map |
| Overlay area | 82,944 | map |
| Stack | 6,144 | map |
| Near heap of the C runtime (27,280 before candidate 1) | about 64 | private copy |
| Left free for DOS on purpose (`MEM_RESERVE`) | 4,096 | `src/os/os_dos.c` |
| **Fixed, before the heap** | **291,986** | sum; 329,698 before |

The rest of the 640 K, less DOS, is the heap. GUS takes all of it at the start, and uses part of it itself:

| In the heap | Bytes | When | Source |
|---|---:|---|---|
| Tables of 2,048 handles | 10,240 | always | `src/mem/gusmem.c` |
| Two copies of the screen, 3 bytes a cell | 12,272 | always | private copy |
| Table of the swap file, for 2 MB | 4,100 | always | private copy |
| Key map | 3,572 | always | private copy |
| Buffers of the document service (`DocBufs`; 25,132 before candidate 3) | 12,852 | while any document is open | difference in free heap |
| Work buffers of Calc (`CaRoom`) | 12,908 | while a workbook is open | private copy |

352 KB are taken for the heap when the program starts (315 before).

| With | Free, KB | In use, KB |
|---|---:|---:|
| Desk only | 316 | 36 |
| Write, an empty document | 292 | 60 |
| Calc, an empty workbook | 278 | 74 |
| Write, a text of 56390 bytes | 235 | 117 |
| Windows left open: Write | 292 | 60 |
| Windows left open: and Calc | 253 | 99 |
| Windows left open: and Cards | 241 | 111 |
| Windows left open: and Notes | 218 | 134 |
| Windows left open: and search and viewer | 178 | 174 |

About GUS gives these numbers in KB; its own dialog is open then and is counted (about 2 KB). A text of 56,390 bytes takes 57 KB more than an empty document, so a byte of plain text costs about a byte.

### DOS and utilities

All sizes in this table are **from memory**. No DOS and no driver is in this tree, and none could be measured here. They differ by version and by settings. They are to be measured with `MEM /C` on a real PC; if they differ, the numbers in the [budget](#the-budget) change with them.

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

The heap is 354 KB less what DOS and utilities take: emu2 takes 2 KB, and GUS finds 352 (before: 317 and 315). A copy of emu2 with less memory confirms the line: with 104 KB less GUS finds 248 KB, and 177 were free with an empty document in Write before candidate 3 (private copy).

| KB | 8088, only mouse (81) | 8088, all (106) | 286 or better, all (78) |
|---|---:|---:|---:|
| Heap when GUS starts | 273 | 248 | 276 |
| Left for documents in Write | 213 | 188 | 216 |
| Left for documents in Calc | 199 | 174 | 202 |
| Before the changes, in Write | 164 | 139 | 167 |

"Left" is calculated from the table of emu2 above. The DOS part is from memory.

GUS does not start with a heap of less than 96 KB (`MEM_LEAST`). So DOS and utilities may take about 258 KB.

One session opens Write, Calc, Cards, Notes, search and the viewer, and leaves all open (the smoke test). It was run with less memory (private copy of emu2):

| DOS and utilities take, KB | Before the changes | With candidate 1 alone |
|---|---|---|
| 70, 75 | passes | 70 passes |
| 80, 85, 90 | the viewer: "Cannot open NOTES.TXT: there is not enough memory" (seen at 90; 80 and 85 stop at the same step) | 80, 90 pass |
| 100 | not run | passes |
| 110 | the search does not finish | stops at the viewer |
| 130 | "Cannot search: there is not enough memory" | not run |

The numbers on the left do not include the 2 KB of emu2 itself. So with the full set of an 8088 (106 KB) four small windows opened before (Write, Calc, Cards, Notes), but a search after them failed.

**After candidates 1, 5 and 8** the whole session passes with 106 KB taken, the viewer included (private copy). With 130 KB taken all but the viewer opens; it says that there is not enough memory. `make room-dos` repeats the run with 130 KB (without the viewer), as emu2 has a setting for that size (`EMU2_LOWMEM`).

## 2. Resident GUS

| Part | Bytes |
|---|---:|
| Code of modules that are resident as a whole | 75,739 |
| Functions of overlaid modules that are kept resident | 36,874 |
| C runtime, code | 9,729 |
| Overlay manager, code | 5,492 |
| Overlay manager, table of sections | 4,218 |
| Overlay manager, vectors (1300 of 10 bytes) | 13,000 |
| Data: constants, tables, texts | 32,262 |
| Data that is zero at the start: buffers, variables | 20,660 |
| Gaps between objects and segments | 764 |
| **Resident, as `make dos` prints it** | 198,738 |
| Overlay area | 82,944 |
| Stack | 6,144 |
| **The program in memory when it starts** | 287,826 |

| Of the data | Constants | Texts among them | Zero at the start |
|---|---:|---:|---:|
| of modules that are resident as a whole | 1,757 | 262 | 10,695 |
| of modules in overlays, and resources | 30,505 | 16,414 | 9,965 |

- Of 127,625 bytes of resident code, 66,930 (53 percent) are whole modules of the editor, the text store, the screen kit and the memory layer: what a key or a repaint uses.
- The overlay manager, its table and its vectors take 22,634 bytes.
- 40,340 bytes of data belong to modules that are in overlays. Ordinary constants cannot go into an overlay section (rule 3 in [dosfit.md](../phase0/dosfit.md)), so they are always there.

### By directory

"Functions kept" are functions of overlaid modules that `tools/mk/ovl.hot` keeps resident. "Gates" are the joints between sections.

| Directory | Resident | Code | Functions kept | Data | Vectors | of data: texts | of data: zero | In overlays |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| src/tui | 39,548 | 25,131 | 5,794 | 7,503 | 1,120 | 944 | 5,079 | 93,226 |
| src/edit | 30,663 | 24,030 | 685 | 5,228 | 720 | 375 | 4,188 | 47,595 |
| src/text | 20,530 | 13,436 | 2,925 | 3,649 | 520 | 344 | 2,896 | 85,311 |
| src/write | 12,166 | 0 | 8,249 | 2,667 | 1,250 | 1,266 | 803 | 97,872 |
| C runtime | 10,225 | 9,729 | 0 | 496 | 0 | 0 | 303 | 0 |
| src/calc | 7,737 | 0 | 2,043 | 4,564 | 1,130 | 2,362 | 1,138 | 184,478 |
| src/core | 6,547 | 5,586 | 0 | 931 | 30 | 234 | 0 | 7,424 |
| src/doc | 5,680 | 0 | 4,434 | 996 | 250 | 263 | 675 | 47,567 |
| overlay manager | 5,492 | 5,492 | 0 | 0 | 0 | 0 | 0 | 0 |
| src/os | 5,482 | 866 | 2,963 | 1,213 | 440 | 129 | 819 | 16,710 |
| src/form | 5,433 | 0 | 282 | 4,961 | 190 | 1,414 | 1,095 | 102,424 |
| src/app | 4,703 | 0 | 1,853 | 1,990 | 860 | 1,082 | 553 | 53,221 |
| src/mem | 4,546 | 4,333 | 0 | 183 | 30 | 94 | 84 | 3,758 |
| src/rec | 4,142 | 0 | 2,436 | 1,296 | 410 | 358 | 675 | 90,108 |
| src/print | 3,852 | 0 | 35 | 3,257 | 560 | 1,423 | 813 | 99,750 |
| src/desk | 3,849 | 0 | 1,412 | 1,737 | 700 | 816 | 384 | 52,857 |
| src/notes | 3,093 | 0 | 1,966 | 757 | 370 | 449 | 101 | 44,354 |
| resources | 3,030 | 0 | 0 | 2,460 | 570 | 55 | 0 | 182,239 |
| src/show | 2,819 | 0 | 378 | 1,941 | 500 | 653 | 550 | 51,883 |
| src/cal | 2,383 | 0 | 207 | 1,826 | 350 | 1,313 | 93 | 94,477 |
| src/plan | 2,340 | 0 | 967 | 1,013 | 360 | 490 | 137 | 50,980 |
| src/io | 2,014 | 1,940 | 0 | 54 | 20 | 36 | 2 | 2,526 |
| src/cards | 1,813 | 0 | 245 | 1,248 | 320 | 838 | 7 | 32,969 |
| gates | 1,700 | 0 | 0 | 0 | 1,700 | 0 | 0 | 63,427 |
| src/term | 1,162 | 0 | 0 | 862 | 300 | 569 | 12 | 29,387 |
| src/sync | 880 | 0 | 0 | 800 | 80 | 619 | 46 | 21,090 |
| src/main | 555 | 417 | 0 | 138 | 0 | 0 | 42 | 0 |
| src/maint | 426 | 0 | 0 | 356 | 70 | 211 | 0 | 6,273 |
| src/chart | 403 | 0 | 0 | 373 | 30 | 141 | 0 | 19,822 |
| src/spell | 349 | 0 | 0 | 279 | 70 | 117 | 128 | 8,110 |
| src/find | 179 | 0 | 0 | 139 | 40 | 76 | 37 | 10,895 |
| src/admin | 15 | 0 | 0 | 5 | 10 | 5 | 0 | 341 |
| **Together** | 193,756 | 90,960 | 36,874 | 52,922 | 13,000 | 16,676 | 20,660 | 1,601,074 |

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
| gusdoc | src/doc | 4,070 | 3,484 | 466 | 120 | 11,421 |
| edview | src/edit | 3,874 | 3,814 | 0 | 60 | 1,900 |
| os_dos | src/os | 3,813 | 2,963 | 750 | 100 | 5,987 |
| wrspell | src/write | 3,716 | 3,053 | 583 | 80 | 4,328 |
| wrwin | src/write | 2,949 | 2,609 | 220 | 120 | 2,465 |
| tui_stat | src/tui | 2,740 | 2,258 | 472 | 10 | 165 |
| guscore | src/core | 2,649 | 2,614 | 35 | 0 | 0 |
| edpaint | src/edit | 2,647 | 2,603 | 14 | 30 | 531 |
| tui_win | src/tui | 2,629 | 2,518 | 31 | 80 | 5,159 |
| gusres | resources | 2,460 | 0 | 2,460 | 0 | 0 |
| novlldr | overlay manager | 2,456 | 2,456 | 0 | 0 | 0 |
| fmfunc | src/form | 2,364 | 0 | 2,324 | 40 | 2,257 |
| txcmt | src/text | 2,245 | 1,965 | 170 | 110 | 10,084 |
| gusdate | src/core | 2,211 | 2,174 | 37 | 0 | 0 |
| scr_pc | src/tui | 2,180 | 1,669 | 491 | 20 | 238 |
| tui_keys | src/tui | 2,074 | 1,722 | 302 | 50 | 3,053 |
| gusio | src/io | 1,940 | 1,940 | 0 | 0 | 0 |
| recbook | src/rec | 1,662 | 1,613 | 19 | 30 | 2,808 |
| tui_cmd | src/tui | 1,461 | 1,196 | 255 | 10 | 437 |
| ntwin | src/notes | 1,268 | 922 | 216 | 130 | 6,431 |
| edcmd | src/edit | 1,265 | 1,210 | 5 | 50 | 1,766 |
| edmove | src/edit | 1,248 | 1,152 | 56 | 40 | 589 |
| guscrc | src/core | 1,155 | 515 | 640 | 0 | 0 |
| pr_metrics | src/print | 1,126 | 0 | 1,126 | 0 | 3,236 |
| ovldbg | overlay manager | 1,101 | 1,101 | 0 | 0 | 0 |
| dkmain | src/desk | 987 | 798 | 99 | 90 | 1,753 |
| cawin | src/calc | 941 | 663 | 138 | 140 | 16,715 |
| ovlboth | overlay manager | 917 | 917 | 0 | 0 | 0 |
| dointr | C runtime | 885 | 885 | 0 | 0 | 0 |
| plmain | src/plan | 878 | 583 | 125 | 170 | 8,196 |
| tui_macro | src/tui | 854 | 752 | 32 | 70 | 1,994 |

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
| rewrap | edrows | code | 554 |
| scroll_band | scr_core | code | 551 |
| join_next | txstore | code | 545 |
| P | fmcomp | data | 542 |
| c | wrspell | data | 536 |
| tx_op_complete | txop | code | 531 |
| visit | tui_paint | code | 527 |
| idle | cawin | code | 524 |
| examine | txop | code | 523 |
| tab16 | guscrc | data | 512 |
| doc_tick | gusdoc | code | 510 |
| (constants without a name) | pr_pdf | data | 502 |

### Runtime, tables, texts

| | Bytes | |
|---|---:|---|
| C runtime, code and data | 10,225 | of it about 4,961 for the environment, the arguments, `malloc` and multibyte characters, and 1,326 for `int86` and its like |
| Overlay manager, code, table and vectors | 22,634 | |
| Tables of the resources (`gusres`) | 2,460 | the resources themselves are in overlays, 182,239 bytes |
| Character tables (`scr_chars`, `tui_chars`, `pr_chars`) | 307 | data only; the large tables are in overlays |
| Key maps and names of keys (`tui_keys`) | 302 | data only; the maps are in an overlay, and 3,572 bytes of the heap hold the one in use |
| Texts in the data | 16,676 | printable runs of 3 characters or more with an end; names of functions and formats, not the texts of the screen |

16676 bytes of text in the resident data; the most in:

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
| appmain | src/app | 267 |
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
| Search across modules | 569 | 124 | 295 | 150 | 19,480 | 6 |
| Change packets | 935 | 0 | 805 | 130 | 24,186 | 10 |
| Clipboard with formats | 446 | 76 | 250 | 120 | 19,383 | 6 |
|   of these, files and history | 59 | 0 | 39 | 20 | 5,232 | 2 |
| Help and manual | 606 | 28 | 388 | 190 | 42,400 | 9 |
| Print: PostScript | 352 | 0 | 262 | 90 | 7,006 | 1 |
| Print: PDF | 792 | 0 | 692 | 100 | 9,497 | 3 |
| Print: PCL | 376 | 0 | 306 | 70 | 3,472 | 1 |
| Print: dot matrix and plain | 405 | 0 | 235 | 170 | 5,033 | 3 |
| Print: all four | 1,925 | 0 | 1,495 | 430 | 25,008 | 8 |
| Print: preview | 335 | 90 | 95 | 150 | 9,645 | 2 |
| Print: in the background, queue | 862 | 375 | 287 | 200 | 5,928 | 2 |
| Spelling | 4,065 | 3,053 | 862 | 150 | 12,438 | 5 |
| Progress boxes | 39 | 0 | 9 | 30 | 323 | 1 |
| Journal and recovery | 1,641 | 1,109 | 382 | 150 | 25,105 | 7 |
|   of these, versions | 123 | 102 | 11 | 10 | 9,306 | 1 |
| Comments and suggestions | 2,581 | 1,965 | 386 | 230 | 30,786 | 6 |
| Macros | 854 | 752 | 32 | 70 | 1,994 | 1 |
| Linear mode | 425 | 40 | 175 | 210 | 15,618 | 11 |
| VT100 driver for DOS | 897 | 0 | 777 | 120 | 13,730 | 3 |
| Swapping, EMS and XMS | 219 | 0 | 189 | 30 | 3,531 | 2 |
| 8087 driver | 572 | 0 | 292 | 280 | 2,992 | 1 |
| Charts, search, packets, clipboard, macros | 4,176 | 1,108 | 2,308 | 760 | 106,631 | 35 |
| Module: Term | 1,841 | 597 | 924 | 320 | 36,831 | 12 |
| Module: Show | 2,839 | 378 | 1,941 | 520 | 62,851 | 17 |
| Module: Plan | 2,360 | 967 | 1,013 | 380 | 59,522 | 16 |
| Module: Cal | 2,622 | 207 | 2,045 | 370 | 110,441 | 21 |
| Module: Notes | 3,113 | 1,966 | 757 | 390 | 51,216 | 15 |
| Module: Cards | 1,833 | 245 | 1,248 | 340 | 40,201 | 10 |
| All six modules above | 14,608 | 4,360 | 7,928 | 2,320 | 361,062 | 91 |

| Left out | Resident bytes freed | Overlay bytes freed | Names that others still use |
|---|---:|---:|---:|
| Charts, all of them | 1,536 | 43,616 | 16 |
|   of these, in Write | 16 | 1,488 | 2 |
| Search across modules | 592 | 20,064 | 9 |
| Change packets | 1,088 | 25,200 | 7 |
| Clipboard with formats | 480 | 20,688 | 27 |
|   of these, files and history | 48 | 5,472 | 14 |
| Help and manual | 640 | 42,832 | 15 |
| Print: PostScript | 368 | 7,104 | 1 |
| Print: PDF | 832 | 9,776 | 1 |
| Print: PCL | 384 | 3,536 | 1 |
| Print: dot matrix and plain | 400 | 5,136 | 3 |
| Print: all four | 2,032 | 25,568 | 6 |
| Print: preview | 352 | 9,856 | 2 |
| Print: in the background, queue | 864 | 6,352 | 7 |
| Spelling | 4,160 | 12,832 | 10 |
| Progress boxes | 64 | 736 | 8 |
| Journal and recovery | 1,776 | 26,768 | 66 |
|   of these, versions | 160 | 9,520 | 17 |
| Comments and suggestions | 2,688 | 32,256 | 50 |
| Macros | 880 | 2,128 | 8 |
| Linear mode | 544 | 16,976 | 26 |
| VT100 driver for DOS | 928 | 14,064 | 10 |
| Swapping, EMS and XMS | 320 | 3,664 | 6 |
| 8087 driver | 576 | 3,008 | 1 |
| Charts, search, packets, clipboard, macros | 4,624 | 111,568 | 66 |
| Module: Term | 2,032 | 38,512 | 5 |
| Module: Show | 3,200 | 66,256 | 6 |
| Module: Plan | 2,656 | 63,488 | 4 |
| Module: Cal | 3,056 | 115,712 | 4 |
| Module: Notes | 3,248 | 53,632 | 3 |
| Module: Cards | 2,064 | 43,744 | 6 |
| All six modules above | 16,336 | 381,488 | 26 |

The files of each group are in `GROUPS` of `tools/dosmem.py`.

| Feature asked about | Result |
|---|---|
| Links between documents | Not in the Lite edition (`tools/mk/full.mk`). Nothing to free. Links between notes, `[[title]]`, are part of Notes. |
| Mail merge | Not in the Lite edition. Nothing to free. |
| Usage statistics | Not in the Lite edition. Nothing to free. |
| Charts in Write and Show | Write has one file, 31 bytes resident. Show draws with the code that Calc uses. Only dropping all charts frees something: 1,552. |
| Search across modules | 592 |
| Packet exchange | 1,072 |
| Clipboard with formats | 480 for all of it, which would also take away cut and paste. Files and history alone: 48. |
| Help | 640 |
| Printing | 2,016 for all four kinds of printer output |
| Spelling | 4,160, the most of any feature: the marks under words as you type must be resident |
| Progress | 64 |
| Journal and recovery | 1,792. Part of `gusdoc`, which stays, serves it as well; that part was not separated. |

## 4. Overlays

Measured again on 2027-01-02, after the ninth pass of [dosfit.md](../phase0/dosfit.md).

275 sections, 1,732,960 bytes.

| Size | Sections | Bytes |
|---|---:|---:|
| over 16 KB | 9 | 192,896 |
| 8 to 16 KB | 58 | 670,496 |
| 4 to 8 KB | 100 | 624,528 |
| up to 4 KB | 108 | 245,040 |

| Section | Bytes |
|---|---:|
| cawin_h + caline_h + cabook_h + castore_h + caedit_h + carule_h + cahide_h + camore_h + caarr_h + castat_h | 28,528 |
| tui_dlg + tui_ctl + tui_std + tui_ahead + gr_dialogs + gr_dialogs_m | 25,376 |
| ntmain + ntwin + ntindex + ntscan + ntnote + ntkeep | 23,488 |
| gusdoc + docjrnl + doclock + doclock_dos | 21,024 |
| appmain + appset + appfile + apprec + appremind + appmod + appaccmd + dkmain + scr_core_h + scr_pc_h + tui_loop_h + tui_cmd_h + gusmem_h + pr_chars_h + tui_file_h + dkkeep_h + appclip_h + appdoc_h + appremote_w + docrem_w + gusdoc_w + dochist_h + wrfind_h | 20,416 |
| gr_func | 19,376 |
| pr_hytab | 19,280 |
| fnfind + fnwalk + fnscan + dksearch | 18,400 |
| dkfiles + dkpane | 17,008 |
| clwin + clpaint | 16,112 |
| docmerge | 16,048 |
| cacalc_h + fmcalc_h + fmcode_h + fmdep_h + fmeval_h | 16,032 |

| Together in the area | Bytes | Parts |
|---|---:|---:|
| Calc: a key or an Enter | 67,040 | cawin_h 28,528, cacalc_h 16,032, fmdec_h 10,976, fmcomp_h 3,808, caop_h 4,352, cakind_h 3,344 |
| Calc: and functions, decimals, formats | 89,888 | cawin_h 28,528, cacalc_h 16,032, fmdec_h 10,976, fmcomp_h 3,808, caop_h 4,352, cakind_h 3,344, fmeval_w 8,480, fmdec_w 5,920, cabook_w 8,448 |
| Cards: a key | 26,288 | rechead_h 7,184, recval_h 3,120, recview_h 11,856, cdmain_h 4,128 |
| Plan: a key | 11,808 | plmain_h 11,808 |
| Show: a key | 7,376 | shwin_h 3,728, shdeck_h 3,648 |

**Why the area is 82,944 bytes.** Typing in Calc needs six sections at once, 67,040 bytes, and the status line and menus need some beside them. A formula without functions needs 73,472 with its helper, and 79,056 in a document that others have open: all of that is in the area at once and a key loads nothing (`t_linkovl`). With 65,536 bytes each Enter in Calc loaded 8 to 15 sections (dosfit.md, fourth pass). The entries that also use functions, decimals and formats need 89,888, and the helper shows 19,376 bytes of texts for functions; that is more than the area, so they load when they take turns: 8 sections for `=MAX(B2,B3)`. A key in Write loads nothing at all, and Cards needs 26,208. So Calc alone decides the size. The last KB was added with candidate 5: the sections had grown a little, and the session of Plan in the smoke test went over its limit of 300 loads. With 80 KB it loads 300 to 303 sections, with 81 KB 277. Since the eighth pass of dosfit.md that no longer holds: Plan loads about 250 with 80, 81 or 82 KB.

Largest sections after that of Calc: dialogs (25,376), Notes (23,488) and the service for documents (21,024).

## 5. Programs of the period

All **from memory**, rounded, with no source in this tree. They say what was printed on the box or commonly seen, not what was measured.

| Program | Memory it asked for | How it was built |
|---|---|---|
| WordPerfect 5.1 | about 384 KB free | overlays; one program |
| Word 5.5 | 384 KB or more | overlays; one program |
| Works 2 | 512 KB | four programs in one; overlays |
| Lotus 1-2-3 2.x | 256 to 320 KB | spreadsheet kept whole in memory |

GUS holds about 281 KB before its heap and about 341 KB with an empty document (before: 318 and 390). That is at the upper end of this group. In return its nine programs can have windows open side by side, and 81 KB of it are the overlay area. So the feeling that GUS keeps a lot is right. The reasons are buffers and code for keys, much less the features.

## 6. Candidates

Sorted by bytes within each group. "Frees" is conventional memory. "The budget's count" in the lines below is the old one, of resident bytes. Savings of two candidates can overlap; the text says where.

### No loss to the user

**1. Give the near heap back at the start.** Frees 27,216 (private copy; not in the budget's count). Effort: small, one call of `_nheapshrink()` in `main.c` and a test. The whole `make smoke-dos` passed with it.

**Done:** 27,216 bytes. The call is in `os_init()`. Nothing needs the near heap later: `putenv` does nothing on DOS, files go through GUS's own calls, and GUS starts no other program there. `t_os` takes all memory after the start and then still reads arguments, the environment and a file; a session of `make smoke-dos` starts GUS with arguments and `GUSHOME`.

- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**2. The code of the editor as a section that stays in the area.** Frees 20,000 to 30,000 (estimate: `src/edit` has 24,030 bytes of resident code, `src/write` 8,249). Typing in Write leaves the 80 KB area unused today. Effort: large; `ovl.hot` must be tuned again with traces. Price: one or two loads when the user changes windows.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**3. Smaller buffers of the document service on DOS.** Frees 10,000 to 16,000 while a document is open (estimate; heap, not in the budget's count). Three of the four buffers hold 8 KB for the longest possible operation or piece of a file. Effort: medium. Price: saving may take longer.

**Done:** 12,280 bytes of the heap while a document is open (25,132 before, 12,852 now); 240 more bytes are resident. The same code runs on all targets, so that the tests of the host check it.

- The buffer for files and the one for the full operation are one: no operation is performed while a file is read or written. A build that stopped at any overlap ran the host's tests and smoke test without one.
- The buffer for a journal entry or an inverse has 4,128 bytes in place of 8,224. A longer one gets 8 KB from the heap and gives them back at the end of the call.
- The buffer for saving keeps its 8 KB and is always there. So a save needs no memory of the document service, and `t_docmem` saves with the heap full.
- When memory is full, a change of more than about 4,100 bytes in full, such as a large range in Calc, is refused before anything changes; so are its undo, and opening a journal that has to replay one. Typing and deleting in Write stay below that.

| Instructions in emu2 | Before | After |
|---|---:|---:|
| Save a text of 56,904 bytes | 3,112,000 | 3,097,000 |
| Save a workbook of 4,800 cells (125,886 bytes) | 9,969,000 | 9,985,000 |
| The same, in slices | 10,250,000 | 10,096,000 |
| Insert one character | 5,350 | 5,352 |
| Undo one character | 8,928 | 9,000 |

Instructions are not time: they leave out the disk, and a PC takes longer for some than for others.

- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**4. Constants and texts of overlaid modules into their sections.** Frees 8,000 to 15,000 (estimate; 30,505 bytes are there). The PostScript and PDF drivers do it already (`GUS_CODE`). Effort: medium to large. Risk: a pointer to such a constant goes bad without a warning.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**5. Static buffers of overlaid modules from the heap, only while used.** Frees 8,000 to 12,000 (estimate; 18,023 bytes are there). Effort: medium, many small changes. Price: none, but each needs an answer for "no memory".

**Done:** 8,100 bytes of 18,023, always; a buffer takes its part of the heap only while it is used, or from its first use to the end of the session if a dialog has to remember it. Moved: what the dialogs of find, search, run, import and export were left with (`app_kept()`), the buffers that read and write Markdown and plain text and read `.gw`, those of the VT100 driver, the keys of an open menu, and those of directory lists, footnotes and printed slides. Without memory each says "there is not enough memory", and a menu works without its buffer. Left: what a key, a repaint or the idle time uses (cells, formulas, spelling marks, records), and the buffer that saves a `.gw` file, as a document must be savable when memory is full. `src/doc` was not touched.

- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**6. Shared work buffers in Calc.** Frees about 6,000 while a workbook is open (estimate of 12,908; heap). Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**7. Share the buffer of the editor (`ed_op`, 4,096) with that of the document service.** Frees about 4,000 (estimate). Effort: medium; both are in use during one change, so it needs care.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**8. Stack of 6 KB in place of 10.** Frees 4,096 (measured by size; not in the budget's count). The deepest stack seen is 3,756 bytes, and the unit tests pass with 6 KB (dosfit.md). Effort: small. Price: less reserve for interrupts of drivers.

**Done:** 4,096 bytes. Measured again after all three changes, over the whole smoke test and all 160 unit tests: 3,792 bytes at most in GUS.EXE and 3,518 in a unit test (`t_tui_help`). The unit tests have the same 6 KB and keep the compiler's check.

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

**12. Leave out Term, Show, Plan, Cal, Notes and Cards.** Frees 16,336 for all six, 2,032 to 3,248 for each (measured by link). `INSTALL` can leave their files off the disk already, but their resident part stays. Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**13. Fewer handles and a smaller swap file.** Frees up to 8,000 (estimate; heap): 5,120 with 1,024 handles, 3,072 with a swap file of 512 KB. Lost: the largest documents. How many handles a large document needs was not measured. Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**14. No charts, search, packets, clipboard formats and macros.** Frees 4,624 together (measured by link). Lost: all five, and cut and paste with them, as the clipboard was taken out whole. Effort: medium. Not advised: much is lost for little.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**15. No spelling.** Frees 4,160 (measured by link). Lost: F7 and the marks under words. Only the marks: about 3,000 (estimate). Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**16. No comments and suggestions.** Frees 2,688 (measured by link). Lost: reviewing in Write; co-editing may want it. Effort: medium.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

**17. No VT100 driver in GUS.EXE.** Frees 928 (measured by link). Lost: GUS on a PC whose screen the PC driver refuses. Term has its own emulation and keeps it. Effort: small.
- [ ] Accept  - [ ] Reject  - [ ] Do now  - [ ] Later
**Owner's note:**

### The budget

The owner accepted this sentence on 2027-01-01 ([decisions.md](../phase0/decisions.md)):

> GUS-Lite fits on 640 K with MS-DOS 5 or 6 loaded low, COMMAND.COM, a mouse driver, KEYB, a small disk cache and a packet driver loaded (106 KB together), leaving 160 KB for documents in Write with one document open.

`make room-dos`, a part of `make smoke-dos`, checks it: 160 KB, and the 106 less the 2 that emu2 takes itself, make 264 KB that must be free in emu2 with an empty document in Write.

| | Free in emu2, KB | Left for documents with 106 KB taken, KB |
|---|---:|---:|
| Before | 243 | 139 |
| Now | 292 | 188 |
| Needed | 264 | 160 |

The margin is 28 KB. Candidates 1, 5 and 8 freed 39 KB, and 1 KB of it went into the overlay area; candidate 3 freed 12 KB. Candidate 2 follows if the network client needs more. The sentence does not include the network client: if it is linked in, its size comes off the margin, or off what candidate 2 frees.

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

- `tools/dosmem.py` reads the map, and the objects and libraries that the map names. It adds to 193,756 bytes; the table of sections and gaps make the rest of 198,738.
- emu2 ran GUS.EXE as in `make smoke-dos`. emu2 is not a PC: it has no real DOS and no drivers, and its video memory and BIOS take nothing.
- **Private copy, heap.** `gusmem.c` reported the size of each block that it gave out or took back through a DOS call that emu2 logs.
- **Private copy, near heap** (before candidate 1 was carried out). `main()` called `_nheapshrink()` first. emu2's log shows the program shrinking from 4FA0h to 48FBh paragraphs, 27,216 bytes. About GUS showed 341 KB in place of 315, and with an empty document 270 free in place of 243.
- **Private copy, less memory.** emu2 was built with the top of its memory lowered by a given number of KB.
- These copies are not in the repository.
