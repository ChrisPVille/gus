# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusdoc: a recovery snapshot blocks for about 2 s for 100 KB (7.7 M cycles
  of formatting, 7-8 M of writing in NetBSD), and a key pressed meanwhile
  waits. Writing it in slices needs a DocType that can save in parts, and
  even then one `write` of 8 KB takes about 125 ms.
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
- gusdoc: `doc_tick` should be called about four times a second: ages count
  in ticks, and a tick with nothing to do costs 0.1 ms. The comments in
  gusdoc.h ("forced to disk every second", "about once a second") and the
  sentence in spec.md about power loss predate the flush policy in gj.md.
- gusdoc: saving over a symbolic link replaces the link. Write through it.
- gusdoc: the temporary journal of an untitled document is created with
  default permissions (the companion files of a named one get the document's).
- gusdoc: a journal of up to 1,000 operations, or one whose recovery snapshot
  is missing, is still replayed without showing progress (3,200 operations:
  8.3 s; L3 limit 5 s).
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
  the rest to mk/ovl.mk. Recalculating 1,000 IF+ROUND formulas takes 5.3 s
  (budget 3 s). Compiling a formula costs 61-140 K cycles: Calc must not
  re-parse on load (store byte code or compile in idle). Cache fm_format
  results.
- FPU card: measured and tested in the emulator only. On the hardware run
  t_fpu and b_form (its table of card functions against integer code: the
  emulator takes them from the PC's C library). The budget of 1 s for 1,000
  cells with the card is missed (2.0 s for =A1*B1): arithmetic is 6% of what
  is left, the evaluator and the dependency walk the rest. A sysctl such as
  machdep.fpu in the port would spare os_fpu_probe its SIGBUS handler. No
  driver for an 8087.
- Calc on the CMMC-68, over budget (tests/bench/b_calc.c, 20x100 cells with
  1,000 formulas): open 16.8 M cycles (budget 8 M; reading the file 8.6 M,
  painting the first screen about 5 M), save 48 M (L3: 40 M), calculate all
  47 M (24 M), an entry with 10 dependents and a total 1.8 M until all are
  shown (0.8 M; the key itself 0.17 M), scroll a row 0.48 M (0.2 M), a page
  5.0 M (2.4 M), sort 500 rows of 6 cells 71 M (40 M). Painting costs about
  40 K cycles a cell; idle slices take up to 0.6 M.
- Calc has no charts (CA-13), and names stand for ranges only.
- gusdoc: pruning the history when a document is closed takes 51 M cycles
  (6.4 s) for a document of 100 KB, once in a while: when the journal has
  passed the size that the property `history` allows, and then it shrinks to three quarters. Plan: write the smaller journal
  in idle slices after a save, copy what was appended meanwhile, and rename
  it over the old one only when all of it is on the disk; until then the old
  one stays valid. Closing then only gives the new file up. This needs its
  own tests with power loss at each step.
- NetBSD stalls for 1.4-3.1 M cycles inside a key now and then, when the
  kernel reseeds its entropy pool, and for 0.14-0.18 M once a second for its
  housekeeping: work for the port. Measure typing over 100 keys or more.
- When memory is full a message box cannot open and counts as Cancel, so the
  user learns nothing. Keep a small reserve for message boxes.
- GUS.EXE: a dialog opened over a document (find, print) still costs 5-10
  loads of overlays; see dosfit.md.
- The File menu takes about 12% more on the CMMC-68 since resources can be
  overlays (0.92-1.09 M cycles against 0.83-1.00 M, budget 1.2 M). Not
  profiled yet; the menu and its argument are now copied, which only DOS needs.
