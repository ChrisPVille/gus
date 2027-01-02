# Open engineering items

Tracked here until they are fixed or become a risk-register entry. Each item
stands once. Speeds are cycles of the emulated CMMC-68 (8 million are a second);
those marked "2026-12-29" were measured before the last work on Phase 2 and not repeated.
The figures of the two gates are of commits 922b10e and 8ff5b39 with the CMMC-68's kernel of
2026-12-30; a range has both. Gate G1 and the week and the users of G2 on the CMMC-68 were repeated on 2027-01-01 (b62506a);
where the result is different it is given.

## Over budget on the CMMC-68

- Open 100 KB in Write: 8.77 to 8.90 M (goal 8 M), measured once in each of two runs, without practice, memory
  resident, no journal yet (make gate-g1); 9.6 to 9.7 M if the memory is not resident (DR-19). On 2026-12-29 it was
  8.4 M: reading 0.9 M, creating the journal 0.75 M (0.5 M of it two synchronous writes of the file
  system; an open with a journal there is that much faster), parsing and building 3.9 M
  (scan and checksum 1.46 M, copy 1.2 M, half of it byte by byte because source and chunk differ in
  parity), first layout 0.45 M, painting 1.4 M. For 2 s after it idle slices of 50-290 ms follow.
  Tried and dropped, as they gain next to nothing: fast paths for rows that are all new in the
  screen engine and the terminal driver, cheaper entries in the chunk directory.
  On 2027-01-01 8.66 M, and 9.52 M in another run of the day.
- Start of the program (gate G2): 3.1 s (2027-01-01: to 3.5 s) just after the boot (target 1.5 s); 1.3 s when it is in memory,
  which is inside. tools/mk/cmmc.hot keeps what start-up runs side by side.
- Four users typing (gate G2, G2-5; budget 150 ms at the 95th percentile with all four at 5 characters a second: just met).
  One run says little: which events fall together within a few milliseconds makes the figures
  ([phase3/typing-position.md](phase3/typing-position.md)). Since 2027-01-02 the gate takes the mean of 16 runs, `make gate-users` of 32,
  each with the keys shifted and with typists who are not as regular as clocks, and fails when the mean is over the budget by more than
  twice its error. Two versions are compared with `tests/gate/g2cmp.py` (BUILD.md), 128 runs of each.
  The comparisons made before, with one build of each and the error taken over the offsets, are not reliable. That goes for "alpha2 is
  slower than alpha1" (191 and 153 ms) in the release notes of alpha2, too: open until both are run with `g2cmp.py`.
  State on 2027-01-02, 128 runs, 95th percentile at 5 characters a second: 148 ms (error 3.6), so the budget is met with nothing to spare.
  Irregular typists cost more than regular ones, with which 112 to 130 ms were measured and the budget was set. At full speed: median
  212, 95% 868 ms.
  With the old rig, 2027-01-02, before and after the page count goes on from the changed paragraph: 6 builds of each with code of 0 to 5 sizes put in
  front, 16 offsets each, mean of the builds in ms (standard error of the difference):

  | Write | median before | after | difference | 95% before | after | difference |
  |---|---:|---:|---:|---:|---:|---:|
  | all four at 5 characters a second | 26 | 25 | -1 (1) | 133 | 118 | -15 (11) |
  | with Plan and Notes at full speed | 57 | 53 | -5 (2) | 552 | 486 | -66 (23) |
  | all four at full speed | 189 | 209 | +19 (12) | 808 | 904 | +96 (32) |
  | the same, Calc without a pause | 974 | 698 | -276 (55) | 2,066 | 1,654 | -412 (89) |

  Write takes 39 s of processor time in the run, before 49.5 s. All four at full speed got worse at 95%, and why is not known: Write
  uses less there, too. To be found out before more background work is taken away for the sake of that figure.
  What is left, in the order of cost: reading input and sending the screen (system calls), the key itself, the journal.
  Sessions at rest take nothing. In Plan painting the list, in Notes nt_link_marks.
- Candidate after the alpha, not decided by the owner: write the journal in place. An `fsync` of a small journal
  costs 1.04 M and is inherent in the file system. Records written into a file that has its full length already,
  opened O_DSYNC, cost 0.50 to 0.53 M (measured by the port's project).
- A page in print (gate G2, 6 pages with a table): PDF 2.9 s, PostScript 2.1 s (budget 2 s). The plain
  20 pages of gate G1 are inside.
- Typing in the first of 4 full lines takes 166 to 171 K of 200 K; 2 or 3 of 10 batches are over, worst 230 K. In
  suggest mode 0.22 M, 0.25 M if the key wraps the line (2026-12-29).
- Typing at the start of a paragraph with 20 stand-ins on a VT100 (accented letters it has not, underlined) takes 0.19 to 0.20 M
  if they are in its 4 lines and 0.21 M if all are in the first, of 0.2 M; about half of the batches are over (gate G1,
  2027-01-01). Recorded as a miss in phase0/decisions.md.
- Leaving GUS right after saving a very large workbook shows a blank screen for about 13 s, while the file is
  completed. It should say so.
- Write, 100 KB: a key typed while the file of a save is written waits 0.25 M on
  average and 1.1 M at most (behind 8 KB going to the disk). Comparing a version takes 41 M,
  restoring one 51 M, with progress. A text with many typed-in changes could be compared from
  the journal instead (2026-12-29).
- Suggestions, 500 in 100 KB: Accept All and its undo take 93 M and 113 M, in slices up to 3.7 M, with
  progress and Esc. Opening takes 21-22 M (2026-12-29).
- Calc (tests/bench/b_calc.c, 20x100 cells with 1,000 formulas, 2026-12-29): open 9.9 M (8 M), a save in
  one go (Save As, export) 47 M with progress and Esc, an entry with 10 dependents and a
  total 1.4 M until all are shown (0.8 M), scroll a row 0.26 M (0.2 M), a page 2.5 M (2.4 M). Some
  idle slices up to 2 M (fsync, rename). Compiling a formula costs 61-140 K.
- Charts (b_chart, 2026-12-29): a new one with its window 2.7-5.0 M (2.4 M): half and more is
  painting a full screen once.
- Record files, 2,000 records (b_rec, b_cal dense, b_plan, 2026-12-29). An open reads and sums the whole
  file, about 4 M. First screen of Cards 11.3 M the first time, 9.0 M again (8 M), Plan 16.6 M and
  10.8 M, Cal 15.3 M and 7.8 M, with all events of the month after 113 M and 30 M. End at once in Cards
  3.0 M, Enter at once in Cal 9.3 M, to the board in Plan 2.5-3.1 M, its page down 2.6 M (2.4 M). Scheduling
  151 M: it writes every task that moves. Plan works 197 M in idle time on a file that has no
  index yet.
- Import of 2,001 events 354 M (44 s; aim 15 s), of 1,336 tasks 350 M, export 203 M. The journal and
  the disk are 60 to 68 M of the import; most of the rest is reading the text (2026-12-29).
- Show (b_show.c, 50 slides, 2026-12-29): open 10.5 M (8 M). Slide Up 2.7 M, its undo 3.9 M, leaving a
  presentation 4.5 M, a theme on a dense slide 3.7 M (2.4 M). In the outline Enter 0.34 M, Tab
  0.34 M, scrolling a line 0.30 M (0.2 M).
- Notes, 500 notes: going to a note not read before takes 2.9 M without a pause (2.4 M), 0.9 M
  of it `stat` in a large directory (2026-12-29).
- FPU card: 1.7 s for 1,000 cells of =A1*B1, 2.6 s for IF+ROUND (budget 1 s): the walk over the cells
  and the evaluator are most of it (2026-12-29).
- Slices longer than 20 ms: opening a file or waiting for the disk in a search, about 64 times in 1 MB;
  7% of the page-break slices (worst 2.2 M); 3% of those of a print job (up to 0.3 M); completing
  a file at the start begins with an opening that cannot be split (1.9 s for 50 KB).
- Regex search of 250 KB takes 25-47 M: always run it in slices with progress.
- Spelling: a 20 ms slice checks 4-5 new words. Suggestions take 1.4-1.9 s: show a busy mark.
- Opening the version ten saves back takes 7 s for 2,000 typed characters: a key frame in the
  journal now and then would bound it, at 100 KB each.

## For the port (NetBSD on the CMMC-68)

- `rename` over a 100 KB file costs 2.5-3.4 M (the system frees the blocks of the old file in it), an 8 KB
  `write` to a new file 0.6 M. Emptying the old file in parts is no way out: another name (a hard
  link) or a program that is reading it would lose the contents.
- The page daemon still stops the machine for 60 to 140 ms when it frees memory (1.1 s before the kernel of
  2026-12-30). The stalls of 1.4-3.1 M inside a key that were reported before have not been measured again.
- Its image has five time zones only, in the MRAM root: UTC, Europe/Berlin, America/New_York, Asia/Tokyo and
  Australia/Sydney.
- Terminal input takes about 1.5 ms for each byte that comes in at the serial port, so 9,600 bits/s need
  flow control there; Term itself shows 3,300 bytes a second.
- memset of the C library: about 7 cycles a byte. A sysctl such as machdep.fpu would spare
  os_fpu_probe its SIGBUS handler.

## DOS

- Never seen on hardware (docs/TESTING.md asks testers for each): the 8087 driver, EMS and XMS, printing to LPT
  and COM, the UART driver of Term (tested against a model of it; no FOSSIL driver, no INT 14h), the
  floppies, mouse, CGA snow path, MDA detection, critical-error handler, "commit file" and the order of
  directory writes in the save in two stages. emu2 ignores "commit file"; to_disk() in t_doctoy.h gets
  around that.
- smoke-dos: "write, find, print and leave" may load 150 sections and loads 137. It was 160 when Write counted
  its pages while the file manager was open already; the count now waits until a window of the document, or its
  preview, is in front (wr_idle, wrmain.c). It also waits behind dialogs: the status line may have no page
  number for as long as one is open.
- Write runs from two floppies of 1.44 MB in two drives (2027-01-01): GUS.EXE and MORE.OVL, and GUS.HLP and ENGLISH.GSD.
  INSTALL /F makes them in one drive or in two; dist-check does both. On one disk they are 58,880 bytes too large. On 720 KB
  GUS.EXE alone is 240,640 bytes too large. It cannot be parted, for the overlay manager keeps it open and looks for the
  .OVL files beside it. Write from 720 KB would need rarer sections moved out of GUS.EXE into an .OVL file, and a manager that
  finds that on the second disk; the owner calls it nice to have (phase0/decisions.md). LT-7 says two disks for the set of
  720 KB, it has three.
- Memory on DOS: 292 KB are free in emu2 with an empty document in Write, 264 are needed (`make room-dos`). A module that nobody
  opens still costs up to 6.4 KB, mostly string constants. A dialog opened over a document
  costs 5-10 loads of overlays.
- Locks are files and can go stale. PCs that share a drive need different `GUSHOST` settings, or each treats
  the others' locks as stale; the default is "dos" everywhere. A sharing mode (SHARE: keep the journal
  open with deny-write) would end with its holder as on Unix.
- Companion names keep two letters of the extension, so those of `A.XLW` can be files of the
  user. Checked for the recovery snapshot, the temporary, old and set-aside files, but not for the
  journal (`J`) and the lock (`L`).
- Two sessions in one directory without SHARE could remove each other's swap file.
- Record files under emu2 with a heap cut to size: 2,000 contacts or events open, sort, edit, save and open again in
  140 KB, 2,000 tasks in 166 KB (aim 158 KB). In 218 KB 4,000 contacts or events, 3,000 tasks.
- emu2 cannot send Alt with a shifted digit or sign, so those keys (Alt+?, Alt+#, ...) are tested in
  t_scr_core only. t_tui_loop (test_meta) is flaky under host load (Esc timeout): make it
  independent of the clock.

## Documents

- The lock on Unix is `flock`. Over NFS it needs a server with lockd; without one documents open read-only.
  Untested. Two users share a document only if both may write to its directory and have its group.
- Saving over a symbolic link replaces the link. Write through it.
- The temporary journal of an untitled document is created with default permissions (the
  companion files of a named one get the document's).
- Desk looks whether a document is in use and then moves it: a session that opens it in between finds its journal
  gone and takes a new one at the next save.
- A temporary file can stay behind after a cut during Save As or while the history is made shorter; the list of
  notes shows the old title of a note until its file was completed. A power cut with the write cache of a
  real disk cannot be tested here.
- The first format to get a second major version needs its steps run in memory when a file is opened
  (docs/formats/versions.md); src/doc has no call for that. gus migrate --write ends the history in the journal.
- Packets (gsp.md): operations are not merged; that needs SY-9 (Phase 3).
- gus admin check stops at a directory that it may not read, and does not look into the documents themselves,
  only at what is beside them. mt_journal() calls a journal with unsaved work good (MT_J_GOOD) unless a save was
  cut off as well; ad_unsaved() finds the rest.
- docs/spec.md: the sentence about power loss predates the flush policy in gj.md.
- When memory is full a message box cannot open and counts as Cancel, so the user learns nothing. Keep a small
  reserve for message boxes.
- Buffers for `os_read`, `os_write` and big `memcpy` calls should start at an even address: a static `u8` array may
  not. gusdoc's is aligned; check the others.

## Programs

- VT100: the bars of Plan's chart and the thumbs of scroll bars are `#`; charts, block letters and all colour
  terminals have blanks in reverse (put_cell, scr_tty.c).
- Write: tables have no joined or nested cells, and a column "auto" is a share of the width, not the width of its
  text. Tables and objects cannot be edited in suggest mode. Letters of a mail merge (wrmprint.c) do not
  make contents or an index and do not find pictures by the directory of the document. Adjacent footnotes or fields merge into one
  run; Markdown export drops several attributes.
- RTF, TeX and troff exports do not find a style sheet that lies beside the document.
- Show: no TeX or troff export of decks. The
  outline shows the start of the second column as a page break.
- Calc: names stand for ranges only (no names for values or formulas).
- Plan: the outline cannot be folded: a RecView has no way to hide rows below another. Find looks at titles only.
- Cal: sending invitations and answers waits for Post (CL-11). A rule that Cal does not know is kept, and shown
  on its first date only. An old invitation, imported again after its cancellation, brings the event back.
- Desk's home window knows the events and tasks of the next 31 days as of the last session that had Cal or Plan
  open, or an import (`agenda` in the configuration directory).
- Desk: no unit tests for the two cases in which a packet for another machine is refused (too many documents, a path
  that is too long; dkpack.c).
- A clip from another session (DK-8) is untested.
- Size descriptions can say "1 bytes".
- Notes: with the Classic key map Show All is Ctrl+A, where 0.2.0-alpha1 had Ctrl+U: the only key of Classic that differs from
  alpha1 there on purpose (src/res/notes.grc; the release notes say so).
- Notes: web pages (ntpub.c) are closed without a flush to the disk.
- Print: a job that is cancelled has given its first pages to the spooler, which prints them; os_spool would need a
  way to say that the rest will not come. The FX and LQ drivers have not been tried on a printer.
- Linear mode reads a page preview as it is painted.
- FPU card: tested in the emulator only, which takes the functions of the card from the PC's C library. On the
  hardware run t_fpu and b_form.
- `make release-host` warns about plprint.c:149 and recprint.c:310 and 320 (gcc -O2: index -1, w and h perhaps not
  set). Read and found harmless; not silenced.

## Gates

- G1 and G2 pass (docs/phase0/g2-report.md). Every built row of Phase 2 has a step in G2; 11 are verified in part,
  mostly for what waits for later phases. In the power leg only Write and Calc are cut off.

## Deferred by the owner (2026-12-29)

- A larger thesaurus (MyThes or WordNet data, licence to check). The alpha
  ships the small list written for GUS; `tools/mkthes.py` reads MyThes files.
- RTF, LaTeX and troff in the DOS edition, to look at again after the overlay gates of
  DR-20. These are in now; 3 KB of resident memory are free.
- Fonts for more characters on EGA and VGA, and dictionaries with accents: see "Characters" below.

## Noted while the tree was put in order (2026-12-31)

- The version stands in two places, `VERSION` and `GUS_VERSION_STR` in `src/include/gus.h`; `make dist` refuses when they differ. Generate the one from the other.
- A new version needs a file `docs/RELEASE-<version>.md` before `make dist` works.
- `t_notes_save` (host only), `test_error`: with more than a second between writing a note and its journal a recovery dialog appears; the product allows one second (`src/notes/ntnote.c`). The test takes milliseconds there, so it passes; it would not on a very slow host.
- `compile_flags.txt` reads generated headers from `build/gen`, which exists only after a plain `make`.

## Characters (docs/characters.md)

Steps 1 to 5 are in, and a character that GUS does not have is kept as `{u+0141}`. The plan, with its questions for the
owner, is docs/characters.md. In the order that it recommends:

- Step 8a: such a character takes one cell: itself where the screen has it, else its letter, marked.
- Step 7: sorting, capitals and searching with accents (É finds é; whether e finds é is question 7 of the old plan).
- Step 6: UTF-8 in record files (`.grf`) and workbooks (`.gc`), which are in code page 1252 until then; and the real
  character in the files in place of its number.
- Step 8b: Compose for letters beyond the 218, and names (`\alpha`).
- Step 9: code page 852 and ISO 8859-2. A terminal with the latter sends Ł, and GUS takes it for £.
- Steps 10 and 11: Greek on paper, a font for EGA and VGA. Later: downloaded printer fonts (PR-22), dictionaries for
  other languages.
- Find in Files finds a letter that GUS does not have only as its number, not in UTF-8 and not as `\c{u+0141}`.
- The dialog for the directory of packets (src/sync/symain.c) should use `tui_prompt_file`.
- Term does not translate for the other side (question 9): a typed é is sent as one byte of Latin-1.
- Emulators that ignore the graphics set while in UTF-8 show frames as letters: draw them in UTF-8 there.
- File names with accents are shown byte by byte; section 6 of the design has the rule.
- `--list` of Cards, Cal and Plan writes code page 1252 to the standard output, not the set of the terminal.
- Notes: a notebook exported as one `.gw` file is in UTF-8 without the line `%charset utf-8`. It is read right.
- Try the sequences for the VT220 and VT320 on real terminals: `ESC . A`, `ESC * <`, `ESC }`, `ESC N`, the answers 62, 63
  and 64 to the question what the terminal is, and that Compose sends one byte of the DEC set.

## After 0.2.0-alpha2

- Formatting that looks the same on every terminal (OWN-08 in UX-OBSERVATIONS.md, marked Later by the owner): bold exists nearly
  everywhere, the other styles do not. Until then the letters on the last line and Show Marks say what it is.
- A Desk the user can arrange: which sections it shows, and where (phase2a.md, decided as a later item).
- The name GUS-Lite for the DOS edition, in place of GUS-NU (phase0/decisions.md, "The DOS edition's name"; what has to be
  settled first stands there).
- Pictures of charts: the rasteriser (src/print/pr_bits.c) draws black and white in three sizes, as BMP and PBM, on Unix also PCX
  and XBM. Wanted: colours or shades of grey, other formats (GIF, PNG), and PCX on DOS if there is room.
- Calc on DOS: entries of many kinds in turn (dates, percentages, texts, sums, `IF`) may load overlays between keys. Accepted for
  0.2.0-alpha2 (phase0/decisions.md); a larger overlay area would take 8 KB more of resident memory.
- Usage statistics: the rename when the file is saved is one idle step of about 0.15 s on the CMMC-68, over the 20 ms of a slice.
- Progress and Esc for external programs: tar, gzip, mtools, Filter Through.
- Try long file names on a real DOS that has them.
- Try flow control on a real VT100, at 9600 and at 19200 baud: during a long recalculation in Calc, and during a long
  redraw (Page Down held in a full window, smooth scroll on). GUS obeys an XOFF when it next looks at the input; see
  whether characters are lost (the terminal shows a checkerboard character). Accepted until then.
- The longest key with four sessions open and three at rest (gate G2, users) moves from about 62 to about 104 ms when 512 unused bytes are added to one function of the old code (12 start times each, 2027-01-01). Understood (2027-01-02, [phase3/typing-position.md](phase3/typing-position.md)): the code costs the same wherever it lies; the longest key is the one that meets the kernel's sync of the file system, which comes every 30 s and takes 39 to 124 ms, and a shift of a few milliseconds decides whether a key meets its beginning or its end. The gate no longer shows the figure; it counts the keys that waited more than 100 ms. Open: what that document asks of the port.
- **Cal, month view on a small screen (owner, 2027-01-01; chosen and built 2027-01-02).** On a screen smaller than 120 x 40
  (`BIG_COLS`, `BIG_ROWS` in src/cal/clpaint.c) a day of the month view says how much there is in it. Tests: t_cal_tty
  (test_strip, test_small, test_large; the screens cal_busy and cal_busy_vt100).
  - *A strip of the day on the date line:* `29* #..#:.`, which fills the ten characters a day has at 80 columns. Six signs for
    two hours each from 8 to 20: `.` nothing, `:` up to 89 minutes taken, `#` 90 or more; `.`, the medium shade and the solid
    block on terminals with colours and on a PC. Serial terminals have no half block, and their light shade is the medium one.
  - What is before 8 counts into the first sign and what is after 20 into the last: there is no room for a mark of its own. An
    event without a length shows as `:`. A day without timed events has no strip, so that the full days stand out.
  - *The lines under it summarise only what does not fit.* With both kinds: the title of the one all-day event or `2 all day`,
    then the timed one or `5 timed`. With one kind only: the first event and `+4 timed` or `+2 all day`. With more than two
    lines (100 x 30) the timed ones use them all. A day in the middle of a longer event counts as all day, as elsewhere in
    Cal, but fills the strip.
  - The strip has the attribute of the date line, so there is no new theme entry, and a key only changes attributes.
  - Not chosen: the span and count, counts by part of the day, the chosen day in full below the month.
- Write: an unfinished page count of a document that is no longer in front keeps about 12 KB until the document is changed, closed
  or brought back (found 2027-01-01 with the fault in `edit_at`). Matters on DOS with several windows. Also: that fault has no
  regression test of its own (the clock of `make()` ahead of `tui_clock()`).
- t_tui_loop line 283 (`app_work == 0`) fails if "crowded" is forced on for good; not seen in a real run.
- Host tests in memory (2027-01-02). `make fuzz` keeps its files in memory now (`tools/rig/scratch.sh`; `GUS_SCRATCH=disk` for the old place), because hours of fuzzing wrote and synced journals to the disk without end. The unit tests still use the build directory: with their files in `/dev/shm`, `t_notes_tty` fails every time (its golden screens expect the order in which the disk's file system lists a directory: the test's stand-in for file times goes by that order). Repair that test, then move `tools/rig/hostrun.sh` to `scratch.sh` too, and look at the gates' and the link tests' files in the same way.
