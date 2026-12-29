# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusdoc: Calc, the record store and Show still save, and write their recovery
  snapshots, in one go: their DocTypes need `steps` (gusdoc.h says how), and
  the modules have to call doc_save_begin and doc_idle. Notes has the steps
  and lacks the calls.
- gusdoc (Unix): the rename that ends a save takes 2.5 M cycles in one slice
  for 100 KB, because the system frees the old file's blocks in it. Emptying the old
  file in parts is no way out: another name (a hard link) or a program that
  is reading it would lose the contents. Work for the port.
- Write, 100 KB: a key typed while the file of a save is written waits 0.23 M
  cycles on average and 1.1 M at most (behind 8 KB going to the disk; budget
  0.2 M). Comparing a version takes 41 M, restoring one 51 M, with progress:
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
  of `A.XLW` can be files of the user (`A.XLT`, `A.XLO`, ...). Only the
  recovery snapshot checks for that.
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
- Start-up on the CMMC-68, from exec to the first screen: 1.1 s when the
  program is in memory (target 1.5 s), 2.8 s when it must come from the disk.
  Reading 8 KB of it takes 50 ms; mk/cmmc.hot keeps what start-up runs side
  by side. The C library and the constants are still strewn.
- NetBSD libc memset on the 68010: about 7 cycles a byte.
- Spelling: a 20 ms slice checks 4-5 new words (31-35 K cycles a word in
  running text): check the clock after each word. Suggestions take
  1.4-1.9 s: show a busy mark. US spelling only. smoke.py does not stage
  english.gsd. res/dict/COPYRIGHT must ship with english.gsd.
- G1 passed functionally (make gate-g1). Budget still missed on the CMMC-68:
  open 100 KB (above). Typing in the first of 4 full lines takes
  157-167 K of 200 K, averaged over 100 keys; single keys that meet NetBSD's
  housekeeping take more.
- Print copies the document first (4 s per 100 KB): block-level clone in
  the text core.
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
  machdep.fpu in the port would spare os_fpu_probe its SIGBUS handler. No
  driver for an 8087.
- Calc on the CMMC-68, over budget (tests/bench/b_calc.c, 20x100 cells with
  1,000 formulas): open 14.4 M cycles (budget 8 M: parsing 5.9 M, the kernel
  3.2 M, painting the first screen most of the rest), save 49 M (L3: 40 M,
  with progress and Esc), an entry with 10 dependents and a total 1.5 M until
  all are shown (0.8 M; the key itself 0.16 M), scroll a row 0.44 M (0.2 M),
  a page 3.8 M (2.4 M), a column 3.2 M. A cursor step sends 60 bytes: the
  highlight of two cells; 16 needs a cursor without one. Idle slices take up
  to 0.38 M.
- Calc: names stand for ranges only.
- Charts (b_chart, three series of twelve points): from a changed cell to the
  chart shown 2.2-2.9 M cycles where 2.4 are allowed, the calculation and
  Calc's own idle work included; a new one with its window 6-9 M. Slices over
  160 K now and then, to 0.46 M: probably the tick of the journal, and the
  axis. Neither stacked bars nor areas: CA-13 does not ask for them.
- NetBSD stalls for 1.4-3.1 M cycles inside a key now and then, when the
  kernel reseeds its entropy pool, and for 0.14-0.18 M once a second for its
  housekeeping: work for the port. Measure typing over 100 keys or more.
- When memory is full a message box cannot open and counts as Cancel, so the
  user learns nothing. Keep a small reserve for message boxes.
- GUS.EXE: a dialog opened over a document (find, print) still costs 5-10
  loads of overlays; see dosfit.md.
- Cards on the CMMC-68 with 2,000 contacts, 224 KB (tests/bench/b_rec.c), over
  budget: the first open in a session 9.4 M cycles (budget 8 M; again 7.8 M),
  End at once after it 3.1 M (2.4 M; 1 M of it entering all records), the first
  form 2.4-2.9 M (0.6 M are pages of the program from the disk), save 25-31 M:
  rec_type_save is not done in slices yet (DocSteps in gusdoc.h). 1 to 5% of the
  idle slices take over 160 K, when finding up to a third; 0.2 to 0.55 M at
  most, a first open 1.1 M. Finding a word of five letters looks through all in
  76 M (83 M before); the first match shows after 0.9-2.1 M.
- A record file that has no index yet (gri.md) opens more slowly than without
  indexes: Cal shows its events after 95 M cycles, Plan works 168 M in idle time.
  Importing could write the index at once.
- Record files on DOS with a heap of 218 KB, measured under emu2 with files of
  tests/bench: 1,200 contacts, 1,200 tasks and 1,400 events open, can be edited
  and saved, but contacts and events find no memory for a new sort (1,000 do).
  1,400 contacts, 1,400 tasks and 1,600 events do not open. 1,400 tasks did
  before Plan had keys and an index: find out what still takes the memory.
  Of some 130 bytes a contact 112 are its text. For 2,000 and more leave the
  text in the file: chunks as they were read (REC_IS_READ) never change, so they
  can be dropped and read again by rec_lock(), which knows the place in the
  file. Then 20 to 24 bytes a record stay (slot 10, two orders 4, keys 6 or 8)
  and a cache of four pieces of 8 KB: some 125 KB for 2,000 records with the
  46 KB a module needs anyway, 5,000 in 218 KB. It needs the file open and
  locked, a new file read back after each save, and finding text goes through
  the disk. EMS or XMS for the same pieces would save the reading, no more.
- Plan with 2,000 tasks on the CMMC-68 (tests/bench/b_plan.c), over budget: the
  tasks show after 10.9 M cycles, 17.7 M the first time (budget 8 M): reading and
  summing the file 3.3 M, the window and its first page the rest. To the board
  2.7 M (2.4 M). Import of 1,336 tasks 347 M (43 s; aim 10 s), of which the file,
  the journal and its checksums are some 100 M; export 159 M. Scheduling 110 M.
- Plan: the outline cannot be folded: a RecView has no way to hide rows below
  another. Find looks at titles only.
- Cal with 2,000 events on the CMMC-68 (tests/bench/b_cal.c dense: one in ten
  repeats, a month has 437 events), over budget: the empty month stands after
  6.5 M cycles, all its events after 24 M (8 M); a third of that is the event
  loop reading the clock between slices. Enter right after opening is answered
  after 7.1 M (2.4 M). Another month, week or day is answered in 0.4 M, all its
  events show after 7 to 15 M. Idle slices up to 0.5 M, one of 1 M. Save 24 M.
  Import of 2,001 events 351 M (44 s; aim 10 s), export 192 M.
- Cal, not done: time zones other than leaving them out (CL-10: a file with
  zones is read with their offsets, written in local time), sending by Post
  (CL-11), anniversaries (Cards has no field for them). "This and all later dates" of a series is not offered.
  A rule that Cal does not know is kept, and shown on its first date only.
- GUS.EXE is 2.4 KB over its aim of 190 KB resident; dosfit.md lists what is
  left to take out. Modules that nobody opens still cost 1.5 to 6.4 KB each,
  mostly string constants.
- Show on the CMMC-68, over budget (tests/bench/b_show.c, 50 slides, 23.5 KB,
  400 paragraphs): open 10.7 M cycles (budget 8 M; tx_gw_load 5 M, some 12 K a
  paragraph, the journal and lock 1.1 M, the theme's style sheet and the first
  screen the rest). Slide Up and its undo 3.3-3.5 M (2.4 M): the slide is copied
  and deleted, and all is journaled. The first screen of a presentation 3.4 M,
  the first slide after a title slide 2.6 M (1 KB for the terminal), leaving a
  presentation 4.9 M (the outline is laid out at another slide). In the outline
  Enter 0.42-0.62 M, Tab 0.35 M and scrolling a line 0.36 M (0.2 M).
  In the list a key that scrolls 1.4 M (0.2 M): two seeks for each title.
  Idle slices over 160 K: the slide next to the list 1.4 M (draw it in pieces),
  the notes for the second terminal 1.2 M (once for creating the file), a
  paragraph being printed 0.25-0.9 M, as it is set whole.
- Show: pictures, and tables linked from Calc (SH-9), wait for a module that
  registers an ShObjType (gusshow.h); until then the slide has a frame with
  the text of the object. The description of a chart is typed, there is no
  dialog for it. No TeX or troff export of decks. Text that does
  not fit on paper at a quarter of its size is left out without a message. The
  outline shows the start of the second column as a page break.
- Cal: Enter on a birthday opens Cards, but not at the contact: Cards has no
  command for that. The tasks and birthdays need 80 KB free, else Cal leaves
  them out without a word.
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
- Two-stage save (DR-18), the window between "Saved" and the finished file,
  owner's concern: a crash or power loss in it. To verify or build:
  (1) the next opening of the document, by any module, in any mode, yields
  the saved state and then finishes the rewrite by itself in idle time,
  without the user saving again; (2) the next start of GUS finishes
  rewrites left pending by a crash for the documents it knows of (recent
  list) in idle time, so that a file copied later with other tools is
  current even if the user never reopens it; (3) Desk and batch commands
  never hand out the stale file (Desk refuses today; it should finish the
  rewrite instead); (4) two real processes during stage 2, and a power cut
  with a real disk's write cache, are untested; (5) real DOS is untested:
  emu2 ignores "commit file".
