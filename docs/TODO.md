# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusdoc: a recovery snapshot blocks for about 2 s for 100 KB (7.7 M cycles
  of formatting, 7-8 M of writing in NetBSD), and a key pressed meanwhile
  waits. Writing it in slices needs a DocType that can save in parts, and
  even then one `write` of 8 KB takes about 125 ms.
- gusdoc: the lock file is created at opening but stays empty for the first
  quarter of a second (gj.md), which goes beyond DR-16: to be decided. It
  saves about 0.4 M cycles.
- gusdoc: `doc_tick` should be called about four times a second: ages count
  in ticks, and a tick with nothing to do costs 0.1 ms. The comments in
  gusdoc.h ("forced to disk every second", "about once a second") and the
  sentence in spec.md about power loss predate the flush policy in gj.md.
- gusdoc: saving over a symbolic link replaces the link. Write through it.
- gusdoc: the journal and the lock are created with default permissions,
  also beside a private document (the saved file and the recovery snapshot
  do get the document's).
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
- Opening 100 KB in Write takes 8.3-8.5 M cycles (goal 8 M): loading 3.6 M,
  painting 2 M, the system 2.6 M, of which creating the lock file 0.7 M and
  reading 0.9 M. Ways left: create the lock after the first screen but before
  the first key (then check that the file has not changed), or parse only
  the first screenful before showing it.
- `rename` over a 100 KB file costs 3.4 M cycles in NetBSD (freeing the
  blocks of the old file: ffs_indirtrunc 0.9 M, the disk the rest) and an 8 KB `write`
  to a new file 0.6 M (0.45 M to an existing one): work for the port.
- gusdoc: `doc_type_names` would better be two more members of DocType, once
  src/edit/eddoc.c can be changed with it. Only Write calls it.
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
  open 100 KB (above). Typing in the first of 4 full lines is at the budget
  of 200 K.
- GUS.EXE with Write: 422 KB, needs 416 KB to load (budget 220 KB
  resident + 64 KB overlays): overlays needed.
- Print copies the document first (4 s per 100 KB): block-level clone in
  the text core.
- wrwin.c includes gss_int.h: add a style enumeration to gusstyle.h.
- About 7% of page-break slices exceed 20 ms (worst 2.2 M cycles).
