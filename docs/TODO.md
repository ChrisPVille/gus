# Open engineering items

Tracked here until they are fixed or become a risk-register entry.

- gusio: optional running CRC-32 in `IoWr`/`IoRd` so `doc_save` and
  `doc_open` need not re-read the file (doc agent report).
- gusdoc: `doc_tick` write + fsync measured at ~110 ms on the emulated
  68010, once a second while typing: over the L1 budget for that keystroke.
  Options: fsync only after 500 ms without input, or at most every 5 s.
- gusos: no truncate call; journal cuts copy and rename. Add `os_truncate`.
- gusos (DOS): `os_host_name` is always "dos": two PCs on a shared drive
  would treat each other's locks as stale. Needs a setting (`GUSHOST`).
- gusdoc: saving replaces the file: permissions and symlinks are lost on
  Unix. Preserve mode; write through symlinks.
- gusdoc: crash recovery of 3,200 operations takes 8.3 s (L3 limit 5 s):
  show progress; snapshot every 1,000 batches as the spec says.
- os_dos.c: CGA snow path, mouse, MDA detection, critical-error handler
  are untested by automation.
