# Journal (`.gj`) and lock files (version 1)

## Where they are

For a document `dir/name.ext` the OS layer gives the companion paths
(`os_path_sidecar`): on Unix `dir/.name.ext.gj` and `dir/.name.ext.lk`; on
DOS the extension's first two characters plus `J` or `L` (`REPORT.GW` ->
`REPORT.GWJ`, `REPORT.GWL`).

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

Entry flags: bit 0 JOIN (same undo step as the previous OP), bit 1 UNDO
(the OP is the inverse of an earlier one, applied by undo), bit 2 REDO,
bit 3 NOUNDO.

### Life cycle

- `doc_open` on a file with no journal creates one and writes AUTHOR and a
  SNAPSHOT for the file as found (rev 0, or the file's `rev` property).
- Every applied operation is appended as an OP entry: buffered in memory,
  written within a second (`doc_tick`) and then forced to disk.
- `doc_save` writes the document file (temporary file, sync, rename) and
  appends a SNAPSHOT entry.
- `doc_open` on a file that has a journal finds the LAST SNAPSHOT entry
  whose size and CRC match the file. OP entries after it are the unsaved
  work of a session that did not end cleanly: they are replayed
  (`recovered`). If no SNAPSHOT matches, the file was changed by another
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
