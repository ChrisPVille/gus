# Journal (`.gj`), recovery snapshot (`.gs`) and lock files (version 1)

## Where they are

For a document `dir/name.ext` the OS layer gives the companion paths
(`os_path_sidecar`): on Unix `dir/.name.ext.gj` and `dir/.name.ext.lk`; on
DOS the extension's first two characters plus `J` or `L` (`REPORT.GW` ->
`REPORT.GWJ`, `REPORT.GWL`).

Helper files are named after the journal:

| File | Unix | DOS |
|---|---|---|
| journal | `.name.ext.gj` | `REPORT.GWJ` |
| recovery snapshot | `.name.ext.gs` | `REPORT.GWS` |
| journal set aside | `.name.ext.gjo` | `REPORT.GWO` |
| file being written | `.name.ext.gjt` | `REPORT.GWT` (`REPORT.GW$` if that is the document's own name) |

On DOS another file of the user can have the snapshot's name, even the
document itself (`X.GWS`): then no recovery snapshot is written, and the file
is left alone.

## Lock file

One line of ASCII, written with exclusive create:

```
gus-lock 1 <user> <host> <pid> <time>\n
```

`time` is seconds since 1970. A lock is stale when `host` is this machine
and no process `pid` exists; `doc_open` then replaces it. Any other lock
makes later openers read-only; Desk shows holder and age and can break it
(DK-12).

## Journal

Binary; all integers are varints unless stated (guscore.h); fixed-width
values are big-endian.

```
file   := header entry*
header := "GUSJ" version(1 byte = 1) type-name-length(1 byte) type-name
          crc16(2 bytes, over all header bytes before it)
entry  := length(2 bytes: bytes that follow, kind through payload)
          kind(1 byte) flags(1 byte) rev time author payload
          crc16(2 bytes, over kind .. payload)
```

`rev` is the document revision after the entry, `time` seconds since 1970,
`author` an index into the author table. A reader stops at the first entry
whose length runs past the end of the file or whose CRC fails: everything
before it is good (a torn last write is normal after a power loss).

| Kind | Name | Payload |
|---|---|---|
| 1 | AUTHOR | index, name length, name: defines an author index. `rev` unchanged |
| 2 | SNAPSHOT | file size (4 bytes), file CRC-32 (4 bytes): the document file as saved now represents `rev` |
| 3 | OP | one full operation of the document type |
| 4 | NAME | label length, label: names the current revision (history, Phase 2) |
| 5 | RECOVER | file size (4 bytes), file CRC-32 (4 bytes): the recovery snapshot holds `rev` |

Entry flags: bit 0 JOIN (same undo step as the previous OP), bit 1 UNDO
(the OP is the inverse of an earlier one, applied by undo), bit 2 REDO,
bit 3 NOUNDO.

### Life cycle

- `doc_open` on a file with no journal creates one and writes AUTHOR and a
  SNAPSHOT for the file as found (rev 0, or the file's `rev` property).
- Every applied operation is appended as an OP entry, buffered in memory.
  `doc_tick` writes the buffer to the file when its oldest entry is 1 s old,
  and forces the file to disk at the first pause (500 ms without a new
  entry) or when the oldest entry not yet on disk is 5 s old. Forcing takes
  about 100 ms on the 68010, too long for a keystroke. So a power loss costs
  at most the work since the last pause, or 5 s; a crash of the program
  alone about 1 s. Ages count from the first `doc_tick` that finds the
  entry: all these times grow by up to one tick interval. `doc_flush` writes
  and forces at once. (The specification says "forced to disk every second";
  this is a deliberate deviation.)
- When more than 1,000 operations are unsaved, `doc_tick` writes a recovery
  snapshot at the next pause, and again after every further 1,000: the model
  as the document type saves it, in the `.gs` file, never in the user's file.
  A RECOVER entry follows once the snapshot is on disk. Saving, discarding
  and closing an unmodified document remove the file.
- `doc_save` writes the document file (temporary file, sync, rename) and
  appends a SNAPSHOT entry.
- `doc_open` on a file that has a journal finds the LAST SNAPSHOT entry
  whose size and CRC match the file. OP entries after it are the unsaved
  work of a session that did not end cleanly: they are replayed
  (`recovered`). If there is a RECOVER entry among them and the snapshot
  has the size and CRC of the last one, the model is loaded from there and
  only the entries after it are replayed; `recovered_ops` counts only those.
  A missing or damaged snapshot means a full replay. If no SNAPSHOT matches, the file was changed by another
  program: the journal is renamed aside (`.gj` -> a `.gjo` sidecar,
  replacing an older one) and a new one is started (`journal_dropped`).
- A clean `doc_close` of an unmodified document leaves the journal in
  place: it is the document's history. `doc_discard` appends nothing and
  truncates the journal back to the last SNAPSHOT.

### Undo

Undo and redo read operations back from the journal. The service keeps an
in-memory index of the file offsets of this session's undo steps (4 bytes
per step in a memory block: 8,000 steps; when full the oldest half is
forgotten). Undo of a step applies the inverses of its operations in
reverse order and appends them as OP entries flagged UNDO; redo re-applies
the originals flagged REDO. A new local operation clears the redo list.
