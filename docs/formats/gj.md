# Journal (`.gj`), recovery snapshot (`.gs`) and locks (version 3)

## Where they are

For a document `dir/name.ext` the OS layer gives the companion path of the
journal (`os_path_sidecar`): on Unix `dir/.name.ext.gj`; on DOS the
extension's first two characters plus `J` (`REPORT.GW` -> `REPORT.GWJ`). DOS
also has a lock file, with `L` (`REPORT.GWL`).

Helper files are named after the journal:

| File | Unix | DOS |
|---|---|---|
| journal | `.name.ext.gj` | `REPORT.GWJ` |
| recovery snapshot | `.name.ext.gs` | `REPORT.GWS` |
| journal set aside | `.name.ext.gjo` | `REPORT.GWO` |
| lock file | none | `REPORT.GWL` |
| file being written, journal being upgraded | `.name.ext.gjt` | `REPORT.GWT` (`REPORT.GW$` if that is the document's own name) |

On DOS another file of the user can have the snapshot's name, even the
document itself (`X.GWS`): then no recovery snapshot is written, and the file
is left alone.

## Locks

Whoever has a document open for changing holds its lock; every other opening,
by another process or a second one in the same process, is read-only
(`locked_by_other`, with the holder in `lock`; `lock.mine` says that it is this
process). The holder is described by one line of ASCII:

```
gus-lock 1 <user> <host> <pid> <time>\n
```

`time` is seconds since 1970. A read-only opening, because it was asked for,
because the file is not writable or because the lock is taken, takes no lock
and creates no file.

### Unix

The lock is an exclusive `flock` on the open journal. `doc_open` opens the
journal, creating it if there is none, locks it without waiting, writes the
line into its header, and only then reads the document. The file stays open,
and locked, until the document is closed.

- The system drops the lock when the process ends, however it ends. So there
  are no stale locks, nothing to take over and nothing to break: a journal
  that is not locked is free, whatever name it holds, and
  `doc_lock_break` refuses (`GE_LOCKED`) while there is a holder.
- The line can be read without the lock. It counts only while the file is
  locked. If it names a process of this machine that no longer exists, the
  new holder has not written his yet: he is shown as unknown.
- `doc_lock_query` tries a shared lock and gives it back at once. An opening
  that meets it, or a document just being closed, tries again: 6 times in
  0.1 s.
- The name can go while someone waits for the lock (the holder closed the
  document and removed the journal). So whoever got the lock checks that the
  file still has a name, else he starts again; the journal is only ever
  removed by its holder, while he holds the lock. A journal in use is never
  replaced by another file: starting anew means a new header in the same file
  and cutting off the rest.
- `doc_save` checks that the journal at the path is still the one it holds.
  If someone removed or moved it, it takes the lock again and copies the
  session's entries to the new journal; if someone else has the lock by now,
  it fails with `GE_LOCKED`.
- A new journal gets the permission bits (without execute) and the group of
  the document, never more than those. If the group cannot be given, the
  group gets only what others have. An existing journal is adapted when it is
  locked, if the user owns it. The other files made here follow the same rule.
- If the journal cannot be created or opened for writing (the directory or
  the journal belongs to someone else), or the file system has no locks, the
  document opens read-only with `no_journal` set: changes could not be kept,
  nor others kept out. Two users who are to take turns need a group that may
  write to the document and the directory.
- The lock is only as good as the file system's: on a network one it must
  reach the server.
- Lock files (`.name.ext.lk`) that earlier versions left are ignored and can
  be deleted.

### DOS

The line is the contents of the lock file, written with exclusive create
before the document is read. A lock is stale when `host` is this machine and
no process `pid` exists; `doc_open` then replaces it. Any other lock makes
later openers read-only; Desk shows holder and age and can break it (DK-12).
The file is forced to disk at the first pause (DR-16). A power failure before
then, or a crash between creating and writing, can leave a lock without
contents, which counts as held by someone unknown until the user breaks it.

## Journal

Binary; all integers are varints unless stated (guscore.h); fixed-width
values are big-endian.

```
file   := header entry*
header := "GUSJ" version(1 byte = 3) type-name-length(1 byte) type-name
          crc16(2 bytes, over all header bytes before it)
          holder(104 bytes)
entry  := length(2 bytes: bytes that follow, kind through payload)
          kind(1 byte) flags(1 byte) rev time author payload
          crc16(2 bytes, over kind .. payload)
```

`rev` is the document revision after the entry, `time` seconds since 1970,
`author` an index into the author table. A reader stops at the first entry
whose length runs past the end of the file or whose CRC fails: everything
before it is good (a torn last write is normal after a power loss).

`holder` is the line described above, filled up with zeros: on Unix the
session that has the journal open or had it last, on DOS the one that created
it. It is rewritten in place at each opening, so no checksum covers it, and
nothing but the text shown to other users depends on it. The entries start
at a fixed offset behind it.

| Kind | Name | Payload |
|---|---|---|
| 1 | AUTHOR | index, name length, name: defines an author index. `rev` unchanged |
| 2 | SNAPSHOT | file size (4 bytes), checksum (8 bytes): the document file as saved now represents `rev` |
| 3 | OP | one full operation of the document type |
| 4 | NAME | label length, label: the comment of the version that the next entry, a SNAPSHOT, makes |
| 5 | RECOVER | file size (4 bytes), checksum (8 bytes): the recovery snapshot holds `rev` |
| 6 | WORD | number, name length, name: the OP entries that follow use this number for this name |

**Checksum.** The file is read as big-endian 32-bit words, the last one filled
up with zeros. `a` (4 bytes) is the sum of the words, `b` (4 bytes) the sum of
all values `a` has had, both modulo 2^32. It takes the 68010 about 8 cycles a
byte, where the CRC-32 of version 1 took 134.

**Words.** Operations on text hold style numbers, and the numbers of styles
that are not built in depend on the order in which a session met them. A file
read again can number them differently, or lack a name used since. So the first
OP after the start of a session, a SNAPSHOT or a RECOVER entry is preceded by
WORD entries for all such names (number 0 is the first that is not built in),
and an OP that may use a new name by one for that name. Recovery gives the
names in the model these numbers before it applies the operations.

**Version 2** had no holder in its header; everything else is the same.
On Unix `doc_open` gives such a journal, and one of version 1, a header of
version 3: it copies the entries to a new file (`.gjt`), locks it, forces it to
disk and renames it over the old one. On DOS they are continued as they are.

**Version 1** also had a CRC-32 (4 bytes) as the checksum of SNAPSHOT and
RECOVER, and no WORD. New entries in such a journal have the new form, so the
length of the payload (8 or 12) tells them apart. A RECOVER entry with a
CRC-32 is ignored: everything is replayed.

Entry flags: bit 0 JOIN (same undo step as the previous OP), bit 1 UNDO
(the OP is the inverse of an earlier one, applied by undo), bit 2 REDO,
bit 3 NOUNDO.

### Life cycle

- `doc_open` on a file with no journal remembers its size and checksum. On
  Unix the journal exists from then on, for the lock, but has only its header.
  At the first operation AUTHOR and a SNAPSHOT for the file as found (rev 0,
  or the file's `rev` property) are put before it, in memory like any entry.
  On DOS the file is created at the first pause, or before the first
  operation if that comes sooner.
- A journal without entries is not a history: it is not forced to disk, and
  closing the document removes it. One that a crash left (only a header, or
  empty) is used as if it were new.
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
  A RECOVER entry follows. The snapshot is written over the last one and not
  forced to disk: if a crash leaves it incomplete, its checksum does not match
  and all operations are replayed. Saving, discarding
  and closing an unmodified document remove the file.
- `doc_save` writes the document file (temporary file, sync, rename) and
  appends a SNAPSHOT entry.
- `doc_open` on a file that has a journal finds the LAST SNAPSHOT entry whose
  size and checksum match the file. OP entries after it are the unsaved work
  of a session that did not end cleanly: they are replayed (`recovered`). If
  there is a RECOVER entry among them and the snapshot has the size and
  checksum of the last one, the model is loaded from there and only the
  entries after it are replayed; `recovered_ops` counts only those. A missing
  or damaged snapshot means a full replay. If no SNAPSHOT matches, the file
  was changed by another program: the journal is copied to the `.gjo` file,
  replacing an older one, and started anew (`journal_dropped`).
- A clean `doc_close` of an unmodified document leaves a journal with entries
  in place: it is the document's history (below). `doc_discard` appends nothing and
  truncates the journal back to the last SNAPSHOT.

### Versions

Every SNAPSHOT is a version of the document. `doc_hist_open` lists them: the
revision, time and author of the entry, the OP entries since the version
before, and the label of a NAME entry directly in front. A SNAPSHOT with no OP
since the last one is the same version, unless both have labels.
`doc_save_version` saves if there is something to save and then appends NAME
and one more SNAPSHOT, so that the journal ends with a SNAPSHOT of the file as
it does after any save.

`doc_hist_load` goes back from the present: it loads the document's file,
which must be the one the last SNAPSHOT describes, and applies the inverses of
the operations between it and the version, last first. Names (WORD) hold from a
WORD for number 0 to the next one: before the operations of such an epoch are
undone, all of its names are given their numbers.

Listing does not check the CRC of OP entries. If any other entry is damaged,
or a length, reading goes on at the next SNAPSHOT that is found by its form
and CRC: the versions before are lost, those after it are not. A damaged OP
shows when a version is read that needs it. Damage never touches the document.

**Limit.** When an unmodified document is closed and its journal has more than
the limit (64 KB, or what `doc_history_limit` says), it is
written anew as `.gjt`, forced to disk and renamed over the old one:

1. Operations that follow each other and were made by one author are joined
   where the document type can do that (`doc_type_join`): text typed or deleted
   character by character, and characters typed and deleted again. RECOVER
   entries are left out, and all before a damaged place.
2. If it still has more than three quarters of the limit, the oldest versions
   go, with or without a label, up to the first SNAPSHOT (and its NAME) from
   which on it has less; at least the last one stays. AUTHOR entries are kept.

A limit of 0 removes the journal. There is no thinning by age.

If the file was changed by another program, its journal is set aside
(above) and the history starts anew.

### Undo

Undo and redo read operations back from the journal. The service keeps an
in-memory index of the file offsets of this session's undo steps (4 bytes
per step in a memory block: 8,000 steps; when full the oldest half is
forgotten). Undo of a step applies the inverses of its operations in
reverse order and appends them as OP entries flagged UNDO; redo re-applies
the originals flagged REDO. A new local operation clears the redo list.
