# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusdoc: a recovery snapshot blocks for about 2 s for 100 KB (7.7 M cycles
  of formatting, 7-8 M of writing in NetBSD), and a key pressed meanwhile
  waits. Writing it in slices needs a DocType that can save in parts, and
  even then one `write` of 8 KB takes about 125 ms.
- gusdoc: taking the lock costs 0.94 M cycles at opening (create 0.77 M, of
  which 0.5 M is waiting for two synchronous writes of the file system; the
  line 0.17 M), forcing it to disk 0.64 M at the first pause, removing it
  0.75 M at closing. A symbolic link whose target is the line costs 0.74 M,
  is whole or absent, needs no sync and 0.41 M to remove. A lock held with
  flock on the journal, which stays beside the document anyway, costs 0.13 M
  and cannot go stale. Both change gj.md: to be decided.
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
- Opening 100 KB in Write takes 8.6-8.9 M cycles (goal 8 M), measured once,
  without practice, the lock written, memory resident, file in the cache
  (make gate-g1): reading 0.9 M, the lock 0.94 M, other system calls 0.3 M,
  the system's own clock and housekeeping 0.5 M, parsing and building 3.9 M
  (scan and checksum 1.46 M, copy 1.2 M: half of it byte by byte because
  source and chunk differ in parity), first layout 0.45 M, painting 1.4 M.
  With the file not in the cache 12.4 M; in a session that has just started
  10.5-13.6 M (55 page faults). Then the first key takes 0.9-1.3 M (journal,
  DR-16), and for 2 s idle slices of 50-250 ms follow (dictionary from the
  disk, list of recent documents 1.2 M, lock sync, journal).
  Measured ways left: static data made resident by mem_warm (3 faults,
  0.18 M); one stat where three are made, no fstat after open, no read past
  the known size (0.1 M); the lock as above.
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
