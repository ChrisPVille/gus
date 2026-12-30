# Decision records (D0.6)

Status: **closed** = decided with evidence in this repository; **default**
= the spec's default stands, evidence still to come from the named spike.

| # | Decision | Outcome | Status | Evidence |
|---|---|---|---|---|
| 1 | Print back end | Built-in formatter writing PostScript and PDF | default | spike 5: `tests/bench` print scenario |
| 2 | Calc number model | IEEE double, integer fast path | default | spike 6 (Phase 2) |
| 3 | Floating-point binding | One build that tests for the card at start-up | default | spike 6 (Phase 2) |
| 4 | Base engine | SQLite, if it fits | default | spike 7 (Phase 4) |
| 5 | DOS TCP/IP | mTCP | default | Phase 3 |
| 6 | Macro language | Scripts in both editions, Lua in Full | default | Phase 4 |
| 7 | Link security | Login always, cipher optional | default | Phase 3 |
| 8 | Session model | One session process; any module can also run alone | default | spike 3 |
| 9 | Shared cache process | None | default | spike 4 |

## Records added during design

### DR-10: chunked text store instead of a piece table (closed)

The layer table calls the text core a "piece-table" engine. The store is
instead a directory of gusmem blocks of at most 2 KB of text, each with a
run list of attributes (`src/text/gustext.h`).

- A piece table's piece list grows with every edit and needs its own
  balanced index to keep the keystroke path flat; a chunk directory for the
  budgeted 250 KB document has ~125-250 entries and is scanned linearly with
  a one-entry cache.
- No object exceeds 2 KB, which satisfies rule 4 with room to spare and lets
  a later EMS/XMS back end page text with at most two blocks locked.
- Undo does not need the piece table's immutable buffers: operations in the
  journal are self-inverting (they carry what they delete).
- Cost: an insert moves on average 1 KB within one chunk (~10-20 K cycles).

### DR-11: self-inverting operations in the journal (closed)

Journal entries store FULL operations (a delete carries the deleted text,
an attribute change the old values). Undo, history browsing backwards from
the current file and crash recovery all need only the journal. A bare form
of the same encoding is what editors build and what the sync protocol can
send; `tx_op_complete` converts.

### DR-12: paragraph properties and tables in the linear text (closed)

A paragraph's style and flags are the attribute word of its paragraph mark;
table rows are paragraphs whose cells are separated by tabs; footnotes and
fields are attributed runs. One operation type therefore covers every edit
in Write, Notes and Show, and one transform function will in Phase 3.

### DR-13: DOS data model (closed)

Large model, `-zc` (constants in code segments) and `-zt64` (data over 64
bytes in far segments), so that only small statics and the 16 KB stack share
DGROUP. User-visible strings live in compiled resources, not literals.

### DR-14: DOS test rig (closed)

Open Watcom v2 (current build) cross-compiles; unit tests and the program
run under `emu2`, an 8086-only CPU and DOS emulator that runs headless on
the build host. It enforces "no 286 instructions" (LT-1) by construction and
640 KB of conventional memory. It is not cycle-exact: PC speed is argued
from the reference profile, and a run on a cycle-exact emulator or real
hardware remains a G1 gate item.

### DR-15: working memory is reserved at start and made resident in idle time (accepted for now by the owner, 2026-12-29)

Design rule 5 asks a session to reserve and touch its working memory before
the first prompt. Measured in the CMMC-68 emulator, the first touch of a
4 KB page costs about 12 ms (95,000 cycles) in the kernel, so touching the
2.5 MB session heap takes 7.6 s and the 1.5 s start target cannot be met
that way. (`memset` over 2.5 MB of resident memory takes a further 2.2 s:
about 7 cycles a byte in the C library.)

Decision: `mem_init` reserves the whole budget but puts only the first
32 KB segment to use. Further segments are taken into use when an
allocation needs room, before anything is compacted. The session calls
`mem_warm()` from idle, one page a call, until every page is resident;
on an idle machine that completes within about 8 s of the first screen.
A document that does not fit is still refused with a message, because the
budget is fixed at start.

What is given up: until warming has finished, an allocation may wait
12 ms a page for the system, and a machine that is out of memory and swap
would fail then and not at start. Alternatives: a smaller default heap
(`GUSMEM=256` starts in 1.4 s the old way), or a cheaper page fault in the
NetBSD port.

Confirmed by the NetBSD port's own measurement: 73,700 CPU cycles for a
zero-fill fault (95,000 in wall time with the clock interrupt), of which
39% is zeroing the page and the rest kernel software, not the MMU. The
warm-in-idle scheme stays whatever the port gains.

### DR-16: durability traded for speed at open and save (accepted by the owner, 2026-12-29)

To bring opening a 100 KB document from 32.8 M to 13 M cycles and a save
from 37.9 M to 23.4 M on the CMMC-68:

- The journal is created, and the lock file forced to disk, at the first
  pause after opening (or with the first operation, if that comes sooner).
  A power failure before that pause can leave an empty lock file, which
  counts as held by an unknown user until it is broken.
- The recovery snapshot is overwritten in place without a sync. An
  incomplete snapshot fails its checksum and the whole journal is replayed:
  slower, nothing lost.
- The recent-documents list is written in idle time; a crash before then
  loses its newest entry.
- Journal format version 2 uses a 64-bit sum (8 cycles a byte) where
  version 1 used CRC-32 (130). Version 1 journals are still read.

### Note on DR-13 (DOS data model), 2026-12-29

GUS.EXE is linked with dynamic overlays (docs/phase0/dosfit.md) and is
therefore built without `-zc`: a pointer to a constant in a code segment
goes bad when its overlay section moves. Unit tests keep `-zc`. Stack
checks are off in GUS.EXE; the most stack seen in two sessions was 1.9 KB
of 16 KB.

### DR-17: the open budget is measured honestly and recorded as over (owner, 2026-12-29)

"Open" runs from the command until the document is on screen and safely
editable, with a lock that names its holder. Work moved past the stopwatch
does not count: the practice open before timing is gone from the benchmark
and the lock's contents are again written at creation (leaving them for the
first tick saved 0.24 M cycles at open and cost 0.36 M afterwards).

Measured so, opening 100 KB on the CMMC-68 takes 8.6-8.9 M cycles with the
file cached and memory resident (12.4 M from a cold disk; 10.5-13.6 M just
after session start). The budget stays at 8 M and the gate shows the line
as OVER. A cycle-exact profile found no double work; 2.7 M is kernel time
(a file create costs 768 K, a stat 45 K: the specification assumed 2.8 K a
call).

The document lock moves to flock() on the journal file: 0.13 M where the
lock file costs about 1 M, no stale locks, and the first key after an open
returns to the keystroke budget.

### DR-18: a save is durable at once and rewrites the file in idle time (2026-12-29)

Saving 100 KB blocked for 2.5 s on the CMMC-68, of which 1.3 s is the kernel
rewriting the file. The journal already holds everything that is needed to
make the file, so the user need not wait for it.

**Stage 1**, on the Save key: a save point (journal entry POINT) is appended
and the journal is forced to disk. From then on the old file and the journal
give the saved document after any crash, and the document counts as saved.
**Stage 2**, in idle slices: the file is written to a temporary file in pieces
of 8 KB, forced to disk, described by a SNAPSHOT entry that is forced to
disk, and renamed over the old one.

- *Edits during stage 2.* Of the three ways considered (a position that
  survives edits, starting again after the edit, a frozen copy) starting again
  has a flaw: the model then holds changes the user has not saved. Written to
  his file they would be there after "Don't save", and other programs would
  read them. A copy costs 4 s and memory that DOS does not have. So the
  position survives, and the service sees to it, not the document type: it
  keeps the operations made since the save point in memory (4 KB, typed text
  joined to one operation), undoes them before each slice and applies them
  again after it, without telling the listeners. The type always sees the
  document as it was saved. It keeps only positions between slices.
- *Bounds.* Slices run while the user pauses (500 ms); 30 s after the save
  point they run between keys, too. A change that does not fit into the 4 KB
  first completes the file in the foreground, with progress. A second save
  before the file is complete starts again from the new save point; the fourth
  in a row completes the file in the foreground.
- *Foreground.* Closing, leaving, Save As, copying the file in Desk and shell
  commands from Desk complete the file first, with a progress box. Esc leaves
  it to the next opening: the save point stays. The first save of a new
  document, a save without a journal and types that cannot save in steps
  work as before.
- *The order at the end.* The SNAPSHOT goes to the disk before the rename, not
  after it. So at every moment the file on disk is one that the journal
  describes; before, a power failure between the two set the journal aside.
  If there are operations after the save point the entry says how far back
  the state lies that it describes.
- *Other readers.* Until stage 2 ends the file has its old contents. Whoever
  opens it through the document service, read-only or in batch, gets it as
  saved: the journal is replayed up to the save point. (Read-only opening did
  not look at the journal before.) Unsaved work is still not shown to others.
  Programs that read the file themselves see the old contents.
- *If another program replaces the file* between the two stages, stage 2
  overwrites that as a save always did. If the machine also stops in between,
  the journal no longer fits and is set aside: the saved changes are then only
  in the `.gjo` file. Before, that was so for unsaved work only.
- *Errors.* If the file cannot be written in stage 2 (disk full) the user is
  told; the save point stays, and it is tried again each minute, at the next
  save and when the document is closed.

The same slices write the recovery snapshot, and the journal is made smaller
in idle time of the next session instead of at closing (gj.md). Nothing of
DR-16 changes, and every state has a test that cuts the power there
(`t_docpow.c`).

A slice that writes 8 KB cannot be shorter than the disk makes it. The
benchmark therefore reports "Saved" on the screen, the file complete, the
longest slice and the wait of a key pressed meanwhile side by side (DR-17).

### Note on the keystroke byte budget: Calc's cell cursor (owner, 2026-12-29)

The budget of 16 bytes on the wire for a keystroke is for echoing typed
text. Moving a highlighted cell redraws two cells; Calc may exceed 16 bytes
for that (60 measured) and keeps its highlight. The same holds for other
grid cursors (month view, board). The floor per terminal type is to be
measured and recorded, and the cycle budget of a key still applies.

### Note on DR-18 (owner, 2026-12-29)

Accepted: other programs may see the old file for a few seconds after Save,
"as long as everything settles quickly and reaches consensus eventually".
The owner's concern is a crash or power loss inside that window; the checks
this calls for are listed in docs/TODO.md and are part of gate G2.

### Scope of the alpha 0.2.0-alpha1 (owner, 2026-12-30)

Gate G2's audit found 63 Phase 2 requirements not built. The owner wants
"all or nearly all of the P1 and P2" of them in the alpha. So the alpha
waits for them; the exceptions are rows that cannot work without a later
phase's module (Post, Base, the server), which are listed in the release
notes with the reason. Budget: DOS resident code has about 22 KB left, so
each feature lives in overlays.

### Record store: capacity before opening speed (owner, 2026-12-30)

"Slower opening or lazy loading on DOS is fine if it means having more
records or a larger global address book." Text read from the file through
a cache stays; opening speed is improved within that design.

### Licence (owner, 2026-12-30)

GNU General Public License, version 3 only (GPL-3.0-only).

### Scope of the alpha, corrected (owner, 2026-12-30)

"P1 and P2" in the owner's answer meant Phase 1 and Phase 2, not the
priorities: the alpha is to hold all or nearly all requirements of both
phases, of every priority. That reopens Phase 1: at this date 9 of its 63
rows are not built and 11 are partly built or untested
(docs/phase0/catalogue.md). The exceptions stay as above: rows that cannot
work without a later phase's module, and what only real hardware can test
is built and marked untested.

