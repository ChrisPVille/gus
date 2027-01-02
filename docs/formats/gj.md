# Journal (`.gj`), recovery snapshot (`.gs`) and locks (versions 3 and 4)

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
| journal set aside | `.name.ext.gjo` | `REPORT.GWO`, or `6` to `9` for the `O` |
| lock file | none | `REPORT.GWL` |
| file being written, journal being upgraded | `.name.ext.gjt` | `REPORT.GWT`, or `$`, `0` to `4` for the `T` |
| old file while it is replaced | none | `REPORT.GWB`, or `~`, `5` to `9` for the `B` |

On DOS these names keep two letters of the extension, so they can be names of
the user's files. For a temporary file and for the old file GUS therefore takes
the first letter that no file has, and notes both in the POINT entry; for a
journal set aside, the first name that is free or holds a journal. If none is
left for the old file, a file is replaced by deleting it first, as below.

On DOS another file of the user can have the snapshot's name, even the
document itself (`X.GWS`): then no recovery snapshot is written, and the file
is left alone.

### Documents that were never saved

A new document that was not saved yet has its journal in the settings
directory, as if it were the file `unsavNN.ext` there: NN is 01 to 16, `ext` the
extension of its type (`.unsav01.gw.gj`; `UNSAV01.GWJ` on DOS). That file never
exists. The lock, the recovery snapshot, the times at which entries reach the
disk and the recovery are those of any document. What differs:

- A session takes the first number that has no files and that it can lock. If all
  are taken, the one changed longest ago that no session holds is removed for
  it. If all are in use, or the directory cannot be written, the journal is a
  temporary file: there is undo, but nothing after a crash.
- The files are for the user alone (0600 on Unix).
- The first SNAPSHOT says size 0, as for a new document: the operations begin
  with an empty model. Size 0xFFFFFFFF says that they begin with another one,
  which the journal does not have (an imported file, a template). Then a recovery
  snapshot is written at the first pause after the first change, forced to disk and
  never written over, and the document can only be had again with it: without a
  valid one opening fails (`GE_FORMAT`).
- Opening the path (`doc_unsaved_path`) gives a document without a name that has
  unsaved changes, or `GE_LOCKED`; it is never opened read-only.
- Saving it under a name, discarding it and closing it without changes remove the
  files. Listing (`doc_unsaved_list`) removes those of which nothing can be had
  again. A journal of a later version is left alone.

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
header := "GUSJ" version(1 byte = 3 or 4) type-name-length(1 byte) type-name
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
| 2 | SNAPSHOT | file size (4 bytes), checksum (8 bytes): the document file as saved represents `rev`; or longer, see below |
| 3 | OP | one full operation of the document type |
| 4 | NAME | label length, label: the comment of the version that the next entry, a POINT or SNAPSHOT, makes |
| 5 | RECOVER | file size (4 bytes), checksum (8 bytes): the recovery snapshot holds `rev`; or longer, see below |
| 6 | WORD | number, name length, name: the OP entries that follow use this number for this name |
| 7 | POINT | the save point. The document as of here is saved, whatever the file holds. Unix: nothing. DOS: two letters, those of the temporary file and of the old file (0: none) while the file is replaced. Readers ignore a payload they do not know |
| 8 | SERVER | version 4 only: what the server of a shared document has said, see "Shared documents" |

**A state further back.** A file is written while the user works on, so
SNAPSHOT and RECOVER can come after operations that the file does not have.
The payload then goes on with two varints: the distance in bytes from the
beginning of this entry back to the place in the journal whose state the file
holds, and the number of OP entries between that place and this entry. `rev` is
still the revision at the entry. Without them the state is that at the entry
itself. Readers of earlier versions take the longer entry for one that
matches no file, and set the journal aside; they skip POINT.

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
bit 3 NOUNDO. In version 4 also bit 4 DERIVED (the editor or the transform has
worked the OP out as part of another change) and bit 5 REMOTE (somebody else made
the OP; `author` is he).

### Shared documents

**Version 4** is the journal of a document that is attached to a server, or that a
server serves (`docs/phase3/transform.md`). The entries are those of version 3 and
SERVER, and the flags DERIVED and REMOTE mean something. A journal becomes version 4
when its document is attached for the first time: the version in the header and the
header's CRC are written anew in place, in one write of at most 24 bytes, and
forced to disk. It stays version 4. A document that was never attached keeps
version 3, which GUS 0.2.0 reads; GUS 0.2.0 does not
know version 4: it puts such a journal aside, whole, and opens the file as it was
saved. A journal of version 1 or 2 (on DOS) cannot be attached: save the document under
another name first.

The payload of SERVER is a number that says what, and then other numbers, all
varints:

| What | Name | Numbers | Meaning |
|---|---|---|---|
| 1 | rev | revision | The OP entries that follow, up to the next SERVER entry or to an OP without REMOTE, are this revision of the server as it was applied here |
| 2 | ack | batch, revision | The server has taken the batch of this client as this revision |
| 3 | sent | batch, back | All own OP entries so far, if not sent before, go to the server as this batch. With `back` only those that lie more than `back` bytes before this entry: there was more than goes into memory |
| 4 | clean | revision, batch | The document as of here is exactly this revision of the server: nothing of its own is unacknowledged. `batch`: the last one of this client that the server has taken; it can be left out if it is not higher than that of the last 3 |
| 5 | detached | how | The line to the server was lost. `how` is left out, or 1: what follows is after a new start of the program; 2: the document is not to go on with the server |
| 6 | back | revision | The OP entries that follow, up to the next SERVER entry, take back what came after the last clean point, because the server has refused a batch. In the journal of a server: take back a batch that could not be applied whole |
| 7 | batch | client, batch, revision | In the journal of a server only, behind the OP entries of a revision: it is complete, and was this batch of this client |

| 8 | merge | | What follows, up to a 9, puts own work together with that of others: a 6 and what it takes back, a 4, the revisions of the others, each behind a 1, a 4, and the own operations as they are now. Forced to disk before it goes on |
| 9 | done | | That is complete. Forced to disk |

**The end that is cut off.** `doc_open` treats these like an entry that a power failure
has torn, and cuts the journal before them:

- a 1 at the end, with its operations: nobody knows whether all of them are there;
- a 6 without another SERVER entry behind its operations;
- an 8 without a 9, with everything behind it, however much that is;
- WORD entries behind which no operation comes.

So a document that is opened again has a revision of the server whole or not at all, and a
merge, too. A client asks for the revisions after the last one that is there. An own
operation behind a 1 shows that the revision was complete.

Readers skip a SERVER entry whose first number they do not know. Recovery, undo and
history read the OP entries as always and take no notice of SERVER, so a document
comes back after a power failure as it was last seen, with the work of everybody.
Making a journal smaller does not join an own OP with one of somebody else. The
journal of a document that is being served is not made smaller.

**What others did while a client was away** lies in a file of its own until it is merged:
`sync/XXXXXXXX.gso` in the settings directory, where the eight hexadecimal digits are the
CRC-32 of the absolute path of the journal. All numbers are big-endian.

| Bytes | Content |
|---|---|
| 8 | `GUSO`, version 1, three zeros |

and then for each batch, in the order of the revisions, without gaps:

| Bytes | Content |
|---|---|
| 4 | Revision |
| 4 | Batch number, if it is one of this client, else 0 |
| 3 times 2 + 2 | Length in bytes and number of records: of the operations, of the names they use, of the notes |
| 1 | Length of the author's name, at most 31 |
| | The name; the three lists, each record as length (2), flags (1) and bytes |

The file holds no work of this user: that is in the journal. It is at most 1 MB long on
DOS and 16 MB elsewhere, is never forced to disk and never read after a new start: one
that a crash has left is removed when the document goes on with its server, and the server
is asked again. It is removed after the merge, and when the merge is put off.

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
- When more than 1,000 operations are unsaved, a recovery snapshot is written
  from the next pause on, and again after every further 1,000: the model as
  the document type saves it, in the `.gs` file, never in the user's file. If
  the type can save in steps this is done in idle slices. A RECOVER entry
  follows. The snapshot is written over the last one and not forced to disk:
  if a crash leaves it incomplete, its checksum does not match and all
  operations are replayed. Saving, discarding and closing an unmodified
  document remove the file.
- `doc_save` writes the document file at once: temporary file, forced to disk;
  POINT and SNAPSHOT, forced to disk; rename.
- `doc_save_begin` is a save in two stages (DR-18). The states, and what a
  crash in each leaves:

  | State | File | Journal ends with | Opening gives |
  |---|---|---|---|
  | not saved | old | OP | the old file and the operations, as recovered work |
  | save point forced to disk | old | POINT | the saved document; the file is completed in idle time |
  | temporary file begun or complete | old | POINT | the same; the temporary file is written anew |
  | described, not renamed | old | POINT, SNAPSHOT of the new file | the same: the SNAPSHOT before matches |
  | renamed | new | POINT, SNAPSHOT | the saved document |

  OP entries behind the POINT are unsaved work in every state.
- `doc_open` on a file that has a journal finds the LAST SNAPSHOT entry whose
  size and checksum match the file, and the last POINT after its state. The OP
  entries up to the POINT are replayed as part of the saved document, those
  behind it are the unsaved work of a session that did not end cleanly
  (`recovered`). If there is a RECOVER entry whose state is later and the
  recovery snapshot has the size and checksum of the last one, the model is
  loaded from there and only what follows that state is replayed;
  `recovered_ops` counts only those. A missing or damaged recovery snapshot
  means a full replay, with progress if it is long. If no SNAPSHOT matches,
  the file was changed by another program: the journal is copied to the `.gjo`
  file, replacing an older one, and started anew (`journal_dropped`).
- Damage before the last SNAPSHOT that matches only costs versions. Damage
  behind it ends what is replayed.
- DOS cannot rename over a file. The old file gets the name with the second
  letter of the POINT, the temporary file gets the document's name, then the old
  file is deleted. What a power failure leaves, all behind POINT and SNAPSHOT:

  | Files | What is done |
  |---|---|
  | document (old), temporary | nothing: the file is written anew, as above |
  | old file, temporary; no document | the temporary file gets the name, the old one is deleted |
  | the same, but the temporary file is damaged or missing | the old file gets its name back; the journal has the rest |
  | document (new), old file | the old file is deleted at the next opening for changing |

  A file counts as the temporary or the old one only if its size and checksum are
  those of the last SNAPSHOT or the one before. Opening and reading a document do
  this, and `doc_settle`; Desk does it for a file it finds in a directory
  (`doc_mend_beside`). These last two act only if the old file is there under the
  noted letter: a document that the user has renamed or deleted stays so. An
  opening by name also completes what earlier versions left, a temporary file
  alone, by trying all letters. Nothing is done while another session has the lock.
- "Save As" over a file on DOS goes the same way, but the journal of the file that
  is replaced does not name the letters. After a power failure an opening by name
  puts the old document back if it had a journal; if it had none, its contents
  are in the file with the `B`.
- An opening that is read-only, in batch or because someone else has the lock,
  replays the journal up to the last POINT, in memory, and not further.
- `doc_close` completes the file if it is not. A clean one of an unmodified
  document leaves a journal with entries in place: it is the document's
  history (below). `doc_discard` truncates the journal back to the last
  saved state. If a SNAPSHOT lies behind operations that go, a new one for the
  same file is written over the first of them and forced to disk before that.

**Writing the file waits for a pause.** Forcing the file to disk and renaming
cannot be split and take up to 0.25 s on the 68010. All steps but the writing of
the temporary file therefore wait until no open document has changed for 500 ms,
or until the save is 30 s old.

**What the user is told.** An opening that finds a save point without its file
sets `completed`: the message says that the document was restored to the last
save, and how many changes made after it were recovered.

**A disk that is full or fails.** Work that the service does by itself never opens
a box, which would swallow what is typed. It calls the function given to
`doc_trouble_set`, and the session shows a line with the file's name and the cause,
rings the bell and keeps the line among the messages of the home window.

- The file of a save point cannot be written: the save point stays valid. It is
  tried again after 60 s, and with the next save at once. The status line shows `!`
  instead of `+`. Closing tries once more, then asks whether to leave (the
  journal has everything, the next opening or start of GUS completes the file) or
  to stay, to make room or to use Save As.
- The journal cannot be written: from then on changes are not safe. The user is
  told at the first attempt that fails, a second after the change at the latest,
  and again every 10 s. Changes are taken while the buffer in memory has room for
  them (1 KB); after that `doc_apply` refuses each one with the cause, always after
  the user was told. Every pause tries again; when it works the buffer is written,
  nothing that was taken is missing, and the user is told that, too.

**Other programs** that read the document's file between the two stages find
its old contents: some seconds after a save normally, longer while the user
does not pause, and after a crash until GUS has completed it. The journal has to
go where the file goes until then. GUS completes such files

- at its start, in idle time and without a window: those of the recent list, of the
  data directory and of the current notebook (one look at the end of each
  journal, the whole document only if that ends with a save point);
- when Desk shows them in a directory, one by one;
- before Desk copies, moves or renames them, and before it runs a command
  (`doc_settle`). Only if another live session has the document does it refuse.

The viewer, Find in Files and an export of notes read what was saved: the file,
completed if need be, or a temporary copy if it cannot be written or
belongs to another session (`doc_as_saved`).

### Versions

Every POINT is a version of the document, and every SNAPSHOT of the short
form. `doc_hist_open` lists them: the
revision, time and author of the entry, the OP entries since the version
before, and the label of a NAME entry directly in front. A SNAPSHOT or POINT
with no OP since the last one is the same version, unless both have labels.
`doc_save_version` saves if there is something to save and then appends NAME
and one more SNAPSHOT, so that the journal ends with a SNAPSHOT of the file as
it does after any save.

`doc_hist_load` starts from the state that the document's file holds, which
one of the last two SNAPSHOT entries must describe, and goes back by applying
the inverses of the operations between it and the version, last first, or
forward by applying the operations. Names (WORD) hold from a
WORD for number 0 to the next one: before the operations of such an epoch are
undone, all of its names are given their numbers.

Listing does not check the CRC of OP entries. If any other entry is damaged,
or a length, reading goes on at the next SNAPSHOT that is found by its form
and CRC: the versions before are lost, those after it are not. A damaged OP
shows when a version is read that needs it. Damage never touches the document.

**Limit.** When the journal of a document has more than the limit (64 KB, or
what `doc_history_limit` says) as it is opened, it is written anew as `.gjt`
in idle slices, while the document has no unsaved changes and its file is
complete. What this session appends meanwhile is copied behind it as it is.
The new journal is forced to disk piece by piece, locked and renamed over the
old one. A crash or a change of the document before that costs nothing: the
old journal is in place, and the work starts again. If a session has made the
journal longer than four times the limit, closing does this at once, with
progress.

1. Versions without a label go if there are too many for their age: Desk's
   History Settings say after how many days one an hour and one a day stay
   (`doc_history_policy`; 7 and 30). The first of each hour or day stays, and
   always the newest. Only the entry goes, not the operations before it.
2. Operations that follow each other and were made by one author are joined
   where the document type can do that (`DocType.join`): text typed or deleted
   character by character, and characters typed and deleted again. RECOVER
   entries are left out, and all before a damaged place.
3. If it still has more than three quarters of the limit, the oldest versions
   go, with or without a label, up to the first SNAPSHOT (and its NAME) from
   which on it has less; at least the last one stays. AUTHOR entries are kept.

A limit of 0 removes the journal. A journal below the limit is not thinned.

If the file was changed by another program, its journal is set aside
(above) and the history starts anew.

### Undo

Undo and redo read operations back from the journal. The service keeps an
in-memory index of the file offsets of this session's undo steps (4 bytes
per step in a memory block: 8,000 steps; when full the oldest half is
forgotten). Undo of a step applies the inverses of its operations in
reverse order and appends them as OP entries flagged UNDO; redo re-applies
the originals flagged REDO. A new local operation clears the redo list.
