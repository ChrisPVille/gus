# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusdoc: Show still saves, and writes its recovery
  snapshots, in one go: its DocType needs `steps` (gusdoc.h says how), and
  the modules have to call doc_save_begin and doc_idle.
- gusdoc (Unix): the rename that ends a save takes 2.5 M cycles in one slice
  for 100 KB, because the system frees the old file's blocks in it. Emptying the old
  file in parts is no way out: another name (a hard link) or a program that
  is reading it would lose the contents. Work for the port.
- Write, 100 KB: a key typed while the file of a save is written waits 0.25 M
  cycles on average and 1.1 M at most (behind 8 KB going to the disk; budget
  0.2 M). 0.22 M of the average is the key's own work: one key in five wraps
  and paints the rows below it again (0.4 M), the others take 0.15 M. Comparing a version takes 41 M, restoring one 51 M, with progress:
  a fifth is hashing the paragraphs, a quarter the search. A text with many
  typed-in changes could be compared from the journal instead.
- gusdoc (DOS): the emulator the tests run in keeps written bytes to itself
  and ignores "commit file" (function 68h); to_disk() in t_doctoy.h gets
  around that. The save in two stages has not been tried on a real DOS.
- gusdoc (Unix): opening a document that has no journal yet costs 0.75 M cycles
  for creating it (of which 0.5 M is waiting for two synchronous writes of
  the file system), and closing it unchanged about as much for removing it:
  work for the port. With a journal there opening 100 KB takes 0.5 M less.
- gusdoc (Unix): the lock is `flock`. Over NFS it needs a server with lockd;
  without one documents open read-only. Untested. Two users share a
  document only if both may write to its directory and have its group.
- gusdoc (DOS): machines share files only through a network redirector. There
  the lock would best be a sharing mode (SHARE: open the journal with
  deny-write and keep it open), which ends with its holder as on Unix. Until
  then DOS has lock files, which can go stale.
- Desk looks whether a document is in use and then moves it: a session that
  opens it in between finds its journal gone and takes a new one at the
  next save.
- spec.md: the sentence about power loss predates the flush policy in gj.md.
- gusdoc: saving over a symbolic link replaces the link. Write through it.
- gusdoc: the temporary journal of an untitled document is created with
  default permissions (the companion files of a named one get the document's).
- gusdoc: opening the version ten saves back takes 7 s for 2,000 typed
  characters (3 s if the journal was made smaller since): each operation is
  read, checked and joined to the one after it. A key frame in the journal now
  and then would bound it, at 100 KB each.
- gusdoc (DOS): companion names keep two letters of the extension, so those
  of `A.XLW` can be files of the user. Checked for the recovery snapshot, the
  temporary, old and set-aside files, but not for the journal (`J`) and the lock
  (`L`).
- gusos (DOS): PCs that share a drive need different `GUSHOST` settings, or
  each treats the others' locks as stale. Say so in the manual; the default
  is "dos" everywhere.
- Buffers for `os_read`, `os_write` and big `memcpy` calls should start at an
  even address: a static `u8` array may not, which made reading 100 KB
  0.7 s slower. gusdoc's is aligned now; check the others.
- os_dos.c: CGA snow path, mouse, MDA detection, critical-error handler
  are untested by automation.
- Opening 100 KB in Write takes 8.3-8.4 M cycles (goal 8 M), measured once,
  without practice, the lock written, memory resident, file in the cache, no
  journal yet (make gate-g1); 7.9 M if the document has a journal. In a
  session that has just started 8.6 M. Reading 0.9 M, creating the journal
  0.75 M, parsing and building 3.9 M (scan and checksum 1.46 M, copy 1.2 M:
  half of it byte by byte because source and chunk differ in parity), first
  layout 0.45 M, painting 1.4 M. For 2 s after it idle slices of 50-290 ms
  follow (dictionary from the disk, list of recent documents 1.2 M).
  Tried and dropped, as they gain next to nothing: fast paths for rows that
  are all new in the screen engine and the terminal driver (0.03 M), cheaper
  entries in the chunk directory (0.006 M). The loader's chunks have their
  final size already; all its bookkeeping together is about 0.3 M, evenly
  spread.
- `rename` over a 100 KB file costs 3.4 M cycles in NetBSD (freeing the
  blocks of the old file: ffs_indirtrunc 0.9 M, the disk the rest) and an 8 KB `write`
  to a new file 0.6 M (0.45 M to an existing one): work for the port.
- Regex search of 250 KB takes 25-47 M cycles: always run it in slices with
  progress.
- t_tui_loop (test_meta) is flaky on DOS under host load (Esc timeout
  timing): make the test clock-independent.
- Text model: adjacent footnotes or fields merge into one run (no
  separator in the model); Markdown export drops several attributes.
- Start-up on the CMMC-68, from the command to the first screen, as gate G2
  measures it: 1.3 s when the program is in memory (target 1.5 s), 2.5 s when it
  must come from the disk. Three quarters of the former is the kernel: starting
  the process and sending the screen. mk/cmmc.hot keeps what start-up runs side
  by side.
- NetBSD libc memset on the 68010: about 7 cycles a byte.
- Spelling: a 20 ms slice checks 4-5 new words (31-35 K cycles a word in
  running text): check the clock after each word. Suggestions take
  1.4-1.9 s: show a busy mark. US spelling only. smoke.py does not stage
  english.gsd. res/dict/COPYRIGHT must ship with english.gsd.
- G1 passed functionally (make gate-g1). Budget still missed on the CMMC-68:
  open 100 KB (above). Typing in the first of 4 full lines takes
  157-167 K of 200 K, averaged over 100 keys; single keys that meet NetBSD's
  housekeeping take more.
- Write, Phase 2: what is left of 26 to 28 and 32: see the catalogue. Tables have no joined or nested cells, and a column "auto" is a share
  of the width, not the width of its text. Letters of a mail merge (wrmprint.c) do
  not make contents and do not find pictures by the directory of the document.
- Suggestions, 500 in 100 KB: Accept All and its undo take 93 M and 113 M
  cycles, in slices up to 3.7 M, with progress and Esc; some 0.15 M for each,
  spread over applying, the table and the journal. Opening takes 21-22 M: the
  file is 28 KB longer and has 500 more lines to read. In suggest mode a key in
  the first of 4 lines takes 0.22 M, 0.25 M if it wraps (budget 0.2 M).
- Notes, 500 notes: going to a note not read before takes 2.9 M cycles without
  a pause (budget 2.4 M), 0.9 M of it `stat` in a large directory; after a
  pause 1.9 M, with 1.2 M of idle work before it. Reading a notebook has
  slices up to 1.2 s, completing a file one of 0.65 s.
- Search: opening a file or waiting for the disk makes a slice longer than
  20 ms, about 64 times in 1 MB.
- About 7% of page-break slices exceed 20 ms (worst 2.2 M cycles).
- Formula core: 80 KB of code; when Calc links it into GUS.EXE only
  fmeval, fmnum, fmcalc (17 KB) and small hot parts may be resident: add
  the rest to mk/ovl.mk. Compiling a formula costs 61-140 K cycles: Calc must not
  re-parse on load (store byte code or compile in idle). Cache fm_format
  results.
- FPU card: measured and tested in the emulator only. On the hardware run
  t_fpu and b_form (its table of card functions against integer code: the
  emulator takes them from the PC's C library). The budget of 1 s for 1,000
  cells with the card is missed (1.7 s for =A1*B1, 2.6 s for IF+ROUND): the
  walk over the cells and the evaluator are most of it. A sysctl such as
  machdep.fpu in the port would spare os_fpu_probe its SIGBUS handler.
- Never seen on hardware: the 8087 driver, EMS and XMS, printing to LPT and COM on
  DOS, the floppies. docs/TESTING.md asks testers for each.
- Formats (docs/formats/versions.md): the first format to get a second major
  version needs its steps run in memory when a file is opened; src/doc has no call
  for that. gus migrate --write ends the history in the journal.
- Write from two floppies of 720 KB: 23 KB are free on the program disk. When GUS.EXE
  grows past that, dist says "too much" and only the 1.44 MB disk remains; INSTALL
  then says that there is not enough room.
- Calc on the CMMC-68, over budget (tests/bench/b_calc.c, 20x100 cells with
  1,000 formulas): open 9.9 M cycles (budget 8 M: the kernel 2.2 M, reading the
  lines of values 2.8 M, the checksum 0.9 M; less only if the end of the file
  is read in idle time), a save in one go (Save As, export) 47 M with progress
  and Esc (Save says so after 0.9 M, the file takes 53 M of idle time), an
  entry with 10 dependents and a total 1.4 M until all are shown (0.8 M; the
  key itself 0.16 M), scroll a row 0.26 M (0.2 M), a page 2.5 M (2.4 M). A
  cursor step sends 60 bytes: 38 are the highlight of two cells, the rest the
  address and the contents in the entry line. Idle slices aim at 18 ms; the
  ticks of the kernel and the journal make some longer, the ones that begin
  and end a file up to 2 M (fsync, rename).
- Calc: names stand for ranges only.
- Charts (b_chart, three series of twelve points): a new one with its window
  2.7-5.0 M cycles where 2.4 are allowed: half and more is painting a window
  of the full screen once. From a changed cell to the chart shown 1.9-2.5 M.
  Slices of 0.17-0.31 M now and then. Neither stacked bars nor areas: CA-13
  does not ask for them.
- NetBSD stalls for 1.4-3.1 M cycles inside a key now and then, when the
  kernel reseeds its entropy pool, and for 0.14-0.18 M once a second for its
  housekeeping: work for the port. Measure typing over 100 keys or more.
- When memory is full a message box cannot open and counts as Cancel, so the
  user learns nothing. Keep a small reserve for message boxes.
- GUS.EXE: a dialog opened over a document (find, print) still costs 5-10
  loads of overlays; see dosfit.md.
- Record files on the CMMC-68, 2,000 records (tests/bench/b_rec, b_cal dense,
  b_plan), over budget since their text stays in the file. An open reads and
  sums the whole file, about 4 M cycles, as the journal is bound to its
  checksum. First screen of Cards 11.3 M the first time, 9.0 M again (budget
  8 M), Plan 16.6 M and 10.8 M, Cal 15.3 M and 7.8 M, with all events of the
  month after 113 M and 30 M. End at once in Cards 3.0 M, Enter at once in Cal
  9.3 M, to the board in Plan 2.5-3.1 M, its page down 2.6 M (2.4 M). Finding
  a letter looks through all in 43 M, the first match shows after 0.8-3.5 M.
  Idle slices up to 0.7 M, Plan's first open one of 3.8 M. Scheduling 151 M:
  it writes every task that moves.
- A record file that has no index yet (gri.md) is indexed in idle time ("being
  indexed"): Plan works 197 M. Import from the command line writes the index.
- Record files on DOS, measured under emu2 with a heap cut to size: 2,000
  contacts or events open, sort, edit, save and open again in 140 KB, 2,000
  tasks in 166 KB (aim 158 KB: Plan's board keeps five lists of all records).
  In 218 KB 4,000 contacts or events, 3,000 tasks.
- Import of 2,001 events 354 M cycles (44 s; aim 15 s), of 1,336 tasks 350 M,
  export 203 M. The journal with its checksums and the disk is 60 to 68 M of
  the import, so one bulk operation could not reach the aim; most of the rest
  is reading the text of the iCalendar file.
- DOS smoke: the sessions of Plan, Show, Calc, Cal and suggesting are 13 to 26 per cent
  below their limits of overlay loads, but "write, find, print and leave"
  loads 100 of 100, and going to a module again up to 20 of 20.
- Plan: the outline cannot be folded: a RecView has no way to hide rows below
  another. Find looks at titles only.
- Cal, not done: sending invitations and answers by Post (CL-11).
  A rule that Cal does not know is kept, and shown on its first date only.
- GUS.EXE runs out of overlay vectors: each calls the loader, and the linker allows
  32 KB between them (E2025 "long vector out of range", whatever packcode is).
  That is about 2,350 vectors; there were 2,334 before the work on Phase 2.
  Linking wovl.lib(novlldr) before the rest gives about 250 more, joining
  sections saves some.
- GUS.EXE is 2.4 KB over its aim of 190 KB resident; dosfit.md lists what is
  left to take out. Modules that nobody opens still cost 1.5 to 6.4 KB each,
  mostly string constants.
- Show on the CMMC-68, over budget (tests/bench/b_show.c, 50 slides, 23.5 KB,
  400 paragraphs): open 10.5 M cycles (8 M). Slide Up 2.7 M, its undo 3.9 M,
  leaving a presentation 4.5 M (the outline is painted whole), a theme on a
  dense slide 3.7 M (2.4 M). In the outline Enter 0.34 M, Tab 0.34 M (a third
  of it makes all runs of a chunk again for one mark: tx_set_pattr), scrolling
  a line 0.30 M (0.2 M). Idle slices over 160 K: the slide next to the list up
  to 0.26 M, the notes for the second terminal 0.8 M once for creating the
  file, the sheet after a change of theme 4.6 M, a line being printed up to
  1 M and once 4.3 M in PDF.
- Show: pictures, and tables linked from Calc (SH-9), wait for a module that
  registers an ShObjType (gusshow.h); until then the slide has a frame with
  the text of the object. No TeX or troff export of decks. The
  outline shows the start of the second column as a page break.
- Desk's home window knows the events and tasks of the next 31 days as of the
  last session that had Cal or Plan open, or an import (`agenda` in the
  configuration directory).
- emu2 cannot send Alt with a shifted digit or sign, so those keys (Alt+?,
  Alt+#, ...) are tested on DOS in t_scr_core only.
- NetBSD entropy reseeding stalls 2.6 M cycles (0.3 s) about once a minute
  during disk activity, wherever it lands, plus 0.29 M about every twelve
  disk transfers (NetBSD session, kernel b3238ea223e6). The owner is
  addressing it in a separate task: nothing to do here. When that lands,
  measure again everything that reported stalls of 1.4-3.1 M inside a key
  and the idle slices listed as "partly the system".
- Two-stage save (DR-18), crashes between "Saved" and the finished file: built and
  tested with cuts at every step (t_docmend, t_docpow, t_appdoc, t_docpair with two
  processes; docs/formats/gj.md). Cannot be tested here: a power cut with the write
  cache of a real disk; "commit file" and the order of directory writes on a real
  DOS (emu2 ignores the call; INT 21h has none to force a directory). Known rest:
  a temporary file can stay behind after a cut during Save As or while the
  history is made shorter; the list of notes shows the old title of a note until
  its file was completed. Completing a file at the start
  begins with an opening that cannot be split: 1.9 s for 50 KB on the 68010;
  keys typed meanwhile wait.
- Gate G2 (`make gate-g2`, docs/phase0/g2-report.md): all legs pass.
  Open: G2-5 (typing with four users at full speed), G2-6 (start over 1.5 s), and
  77 built rows of Phase 2 without a step in the gate. Web pages of Notes
  (ntpub.c) are closed without a flush to the disk.
- Print: a job that is cancelled has given its first pages to the spooler, which
  prints them; os_spool would need a way to say that the rest will not come.
- Print: with small steps 97 per cent of the slices of a print job stay below
  160,000 cycles; the end of a compressed PDF piece and the head of a page
  take up to 0.3 M.
- Print: Write has a queue of its own (wrprint.c) beside that of the session
  (src/app/appprint.h) and should take the latter; Calc, Show, Plan, Cal and the
  record modules print in the foreground and could, too.
- Print: the FX and LQ drivers (pr_driver("fx"), "lq") are in no dialog, and have
  not been tried on a printer.
- Term (DOS): the driver for the UART was tested against a model of it only, as emu2
  has none. No FOSSIL driver, no INT 14h.
- Term (Unix, CMMC-68): NetBSD's terminal input takes about 1.5 ms for each byte
  that comes in at the serial port, so 9,600 bits/s need flow control there; Term
  itself shows 3,300 bytes a second. Work for the port.
- Swap file (DOS): two sessions in one directory without SHARE could remove each
  other's.
- Packets (gsp.md): operations are not merged; that needs SY-9.
- gus admin check stops at a directory that it may not read, and does not look
  into the documents themselves, only at what is beside them.
- mt_journal() calls a journal with unsaved work good (MT_J_GOOD) unless a save
  was cut off as well; ad_unsaved() finds the rest.

## Deferred by the owner (2026-12-29)

- A larger thesaurus (MyThes or WordNet data, licence to check). The alpha
  ships the small list written for GUS; `tools/mkthes.py` reads MyThes files.
- RTF, LaTeX and troff in the DOS edition. To look at again when the gate of
  DR-20 has freed resident memory.

## DOS smoke: overlay load count varies (2026-12-30)

`make smoke-dos` counts overlay loads for "write, find, print and leave" against a limit of 150. Three runs alone gave 137 each; one run at the end of a full verification gave 160 and failed. The count depends on wall-clock time under emu2 (idle work runs or does not). Find which idle work loads the extra sections and make the count independent of timing, or measure it another way.
