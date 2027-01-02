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
phase's module (Mail, Base, the server), which are listed in the release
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


### DR-19: a session is a good neighbour (accepted by the owner, 2026-12-29)

Problem. With four users typing in four programs on one CMMC-68 a key took
0.12 s (median) and 0.56 s (95%) to show at 5 characters a second, and seconds
at 11. The account of the processor showed why: a session used 460 K cycles for
a key that needs 170 K. The rest was the loop asking each of up to 12 sources
of idle work after each key, with a `poll()` (24 K) and a look at the clock
(9 K) before each. Sessions at rest did the same three to six times a second:
12 to 24 M cycles a minute each. NetBSD gives whoever computes 100 ms before
the next one gets a turn, and once a typist uses a fifth of the processor he
has no better priority than background work.

Decision.
- *At rest a session sleeps.* One system call waits until the next thing is
  due; after 6 seconds without events that is a tick a minute. Who needs an
  earlier time asks for it.
- *Background work waits for a pause* of 0.3 s in the typing. When it is under
  way it goes on between keys, but if others need the processor only with 8
  slices a second, and with a real sleep of 20 ms after every second slice.
  Sleeping is the only means: `sched_yield()` does not give way to a process of
  lower priority, and `nice` cannot be taken back.
- *What is typed ahead is handled together*: up to 8 waiting keys, then one
  screen update and one write. No key is dropped; under load the screen moves
  in steps of some characters.

Consequences.
- A Save is complete as before while the user pauses. While he goes on typing
  and the machine is busy, the bound is 8 slices a second.
- Work with a time of its own may be late by up to a minute at rest: trying
  again to write a file after an error (after 60 s: up to 120 s), noticing
  midnight. Reminders ask for their time.
- Times in the journal come from the last tick: the first entries after a rest
  can carry a time up to a minute too early.
- DOS keeps polling: it has one user.

Amendment to DR-15 (accepted by the owner with DR-19: "interactivity is
absolutely critical"):
`mem_warm()` makes the segments in use and the next four (128 KB) resident, no
longer the whole budget. That was 58 to 71 M cycles for each session after its
start, and memory that most sessions never used; it is 30 to 41 M now. What is
given up: a document that needs more than 128 KB at once waits 12 ms a page for
the rest, about 0.3 s for 100 KB of text. `WARM_AHEAD` in gusmem.c set to a
large number restores the old behaviour.

### DOS install disks (owner, 2026-12-29)

The prime target for the DOS install set is the 1.44 MB disk: most machines of
the era have been fitted with such a drive. Disks of 720 KB must stay possible,
in whatever number the suite needs; "two disks" (LT-7) is no longer a limit.
The release makes both sets from the same packed files. Choosing modules at
installation, and running with only some of them present, is a stretch goal
(the first installer already offers it: keep it working, do not let it hold up
a release).

### Font metrics, kerning pairs and hyphenation patterns (owner, 2026-12-29)

Accepted: the widths and kerning pairs taken from the metric files of the core
fonts, and the hyphenation patterns and exception list from GNU roff, are in
GUS under the permissions quoted in docs/LICENSES.md, with their notices.

### DR-20: the DOS overlay link (owner, 2026-12-29)

Problem. wlink refuses an overlay vector whose near call to the loader spans
more than 32 KB (E2025); the check is needless, since a near call wraps within
its segment. The stock linker takes 2,306 vectors, the tree needs over 3,000,
and each vector is 10 resident bytes.

Decision, in this order:
1. The DOS edition is linked with a corrected wlink: a build step copies the
   official linker, checks it byte for byte and changes the two bytes of the
   check. The official file is not altered. BUILD.md says so.
2. Cold overlay sections of one directory are merged up to about 24 KB by the
   build tooling; hot sections stay as they are.
3. Before the alpha: a generated gate per section (one vector for a section's
   functions called from other sections), in tools/mk/ovl.py, without changes to the
   C sources.
Fallback if Phases 3 and 4 still break the resident budget: three or four
grouped executables (Desk+Write, Calc+Show, Cards+Cal+Plan+Notes, Term+tools).
Until step 3 the resident set may be over its budget and is recorded as over.

### The DOS edition carries the spec's subset (owner, 2026-12-29)

Requirements that the catalogue marks "Full" (63 of the 203 of Phases 1 and 2)
are built for Unix only. The DOS edition carries the rows marked "both" and
"GUS-NU"; a Full row may be offered on DOS later if it fits. Their commands and
menu items do not appear on DOS.

### Text outside ASCII (owner, 2026-12-29)

The suite stays English and 7-bit ASCII as the specification says. Printing
of Latin-1 (and the printable characters of code page 1252) was built ahead of
its phase and is kept: imported names print correctly. Screen and keyboard do
not convert, and typing accented letters is not supported until Phase 5
(PR-22, FF-1); the release notes say so.

## Undo depth (owner, 2026-12-30)

WR-1 asks for unlimited undo. Accepted as built: undo goes back to the opening of the document, at least 4,000 steps if memory allows and 8,000 at most, a run of typing being one step. "Unlimited" cannot be had on these machines.

## Release questions (owner, 2026-12-30)

- **720 KB floppies (LT-7).** A set of three disks that installs to a hard disk is accepted. Running Write directly from 720 KB floppies is a nice-to-have, not a requirement; it is not possible at the present size of the program.
- **Page counting in Write.** It waits while the window of the document is not in front.
- **Charts on colour terminals.** They get solid blocks, as on the VT100.
- **fp882.** The FPU library is the owner's work; he will add its licence notice himself.
- **Static linking of NetBSD's start-up code.** Accepted by the owner: static linking is common practice there and he sees no licence problem in it.

## Open decisions for the next phase (recorded 2026-12-30, at 0.2.0-alpha1)

None of these is decided. Each needs the owner's word before work on it begins.

1. **Journal written in place.** Create the journal at its full size, open it with synchronous data writes and write records in place: about 0.5 M cycles a sync on the CMMC-68 instead of 1.04 M (measured by the NetBSD port). It changes the journal's form on disk and the code that guards against power loss; old journals must still be read once. The architect recommends it as the first change after feedback on the alpha, proved by the power-loss leg of gate G2.
2. **Leaving right after a large save.** On the CMMC-68, leaving GUS at once after saving a very large workbook shows a blank screen for about 13 s while the file is completed. Proposal: a line "Finishing the save of <name>" with the progress, instead of a blank screen.
3. **Response with four users.** Still over the budget of 100 ms at the 95th percentile (121 to 130 ms at 5 characters a second, 443 to 664 ms at full speed, after the kernel work). Choices: accept and change the budget's wording to what one 8 MHz processor can do; spend Phase 3 time on the cost of screen output per session and on the journal (item 1); or both.
4. **Opening 100 KB.** 8.8 to 8.9 M cycles against 8 M. Recorded as over (DR-17). Decide whether to spend more on it or to set the budget where the format's guarantees put it.
5. **Start time and pages a second.** Start after boot 3.1 s against 1.5 s; a page as PDF 2.9 s and as PostScript 2.1 s against 2 s. As item 4.
6. **Time zone database on the CMMC-68.** The system image has no /usr/share/zoneinfo, so Cal offers only UTC offsets there. Ship zone files in the image (NetBSD side), ship a small set with GUS, or leave it.
7. **Gate coverage of the DOS edition on a second machine.** In the vignette "Two machines" the other machine is always the build host, and YMODEM is not exercised on DOS because the emulator has no serial port. Decide whether a DOS emulator with a serial port is worth adding to the rigs.
8. **Real hardware.** Nothing has run on a real CMMC-68, PC, floppy, printer, modem or mouse. Who tries what, and which results block a beta.
9. **A graphical front end.** Asked about on 2026-12-30: menus, dialogs and commands are data and could be shown natively; each module's main view paints character cells and would need a new view layer. If it may come, keep cell assumptions inside the view files from now on, and have the line measured module by module. No decision.
10. **Deferred by the owner earlier and still open:** a larger thesaurus; RTF, LaTeX and troff export in the DOS edition; choosing modules at installation as more than a stretch goal; reporting the wlink range-check fault to Open Watcom; the licence notice on the fp882 headers (the owner adds it).
11. **Phase 3 itself.** The server (gusd), Mail, co-editing and change operations are next in the specification; rows of Phases 1 and 2 that wait for them are listed in the catalogue. Decide the order inside Phase 3 after the alpha's feedback.

## The DOS edition's name (owner, 2026-12-31)

The owner wants the DOS edition renamed from GUS-NU ("Groupware for Unix Systems, Not Unix") to **GUS-Lite**. Recorded only; not carried out yet. The old name stands in the specification, the catalogue (the edition column and the LT rows), the documents, the release notes of 0.2.0-alpha1 and the source. To settle when it is done: whether the specification's own text changes, whether the row prefix LT and file names stay, and that the notes of the released alpha keep the name they were published with.

## Phase 2A (owner, 2027-01-01)

The owner marked the UX observations and asked for them to go into a Phase 2A, between Phase 2 and Phase 3. The plan is [phase2a.md](../history/phase2a.md). Rules set by the owner's notes there: the default keys become the modern ones (Office and LibreOffice) and the present keys stay as a key map to choose; one set of keys and one wording of the last line in every program; Left closes one level of a menu and Esc the whole menu; formatting must be readable without colour; characters outside ASCII need an accepted proposal before any code; the VT220 and its function keys are supported.

## Phase 2A designs accepted (owner, 2027-01-01)

The owner accepted the three designs in docs/phase2a with the answers recorded at the end of each: [keys](../phase2a/keys.md), [the last line](../phase2a/lastline.md), [characters](../phase2a/characters.md). Two rules of the specification change with them:

- **Rule 10 (no command on Ctrl+S or Ctrl+Q)** becomes: no feature needs a key that a VT100 cannot send. A modern key that it cannot send has a second key, or the menu. Flow control is on only where the terminal needs it.
- **FF-1 and "no UTF-8 decoding"**: documents are stored as UTF-8 and labelled; in memory a character is one byte of the code page 1252 set. Part of Phase 5 is thereby done in Phase 2A.

The specification's own text is the owner's and is not edited here.

## Waiting on DOS: no halt instruction (owner, 2027-01-01)

The owner allowed a halt instruction in the DOS wait if that is the normal thing to do, and not otherwise. It is not: the convention for a DOS program is to call the idle interrupt (INT 28h) and to release the time slice (INT 2Fh, AX=1680h), which GUS does. Halting the processor is the business of the power manager (POWER.EXE, FDAPM) and of the multitasker that receives those calls; they halt on the program's behalf. A program that halts by itself runs a privileged instruction under EMM386, Windows and DESQview, where it is trapped and may be slow or refused. So GUS keeps the two calls and adds no halt.

The cursor scrolled off the screen showing line 1, column 1 on the last line is to be put right with the new last line (package C of Phase 2A).

## Overlays while typing in Calc on DOS (owner, 2027-01-01)

Typing in Calc loads no overlay section as long as the entries are of a few kinds. When dates, percentages, texts, sums and `IF` are typed in turn, sections may still be loaded between keys. Accepted for 0.2.0-alpha2 and recorded as a miss: a larger overlay area would take 8 KB more of resident memory.

## Usage statistics (recorded 2027-01-01)

- Counting is on by default. Settings switches it off, and then nothing is written.
- "Longest waits" covers the opening of documents and tasks with a progress box, not single keys.
- The file is saved in idle time, after 3 s without a key. Its longest step, the rename, takes about 0.15 s on the CMMC-68. That is a recorded miss against the rule that idle work runs in slices of 20 ms.

## The stack on DOS (recorded 2027-01-01)

The rule for automatic variables is relaxed to 300 bytes for an array and 1,000 for a function (docs/CODING.md). The deepest stack measured is 3,756 of the 10,240 bytes that GUS.EXE has.

## Flow control (owner, 2027-01-01)

- No kernel interface tells GUS that its output was stopped. None is needed.
- On a terminal that needs flow control GUS clears `IXON`, reads Ctrl+S and Ctrl+Q itself and stops and starts the output with `tcflow()`. So it knows the state. Elsewhere the two are ordinary keys. DOS has none of this.
- While the output is stopped, GUS waits with the next thing it has to write; up to 256 bytes typed meanwhile are kept. When it goes on after a second or more, the last line says once what happened and names the key of Save.
- When GUS ends or is ended by a signal, the output is started again and the modes of the line are put back.
- The price: an XOFF is obeyed when GUS next looks at its input, not at once by the driver. It looks before each wait and at least every 512 bytes of output, but not in the middle of a calculation. To be tried on a real VT100 at full speed.

## Typing before stand-ins on a VT100 (recorded 2027-01-01)

A letter typed at the start of a paragraph with 20 marked stand-ins, budget 200,000 cycles (gate G1):

| The 20 stand-ins are | Before | After | Bytes | |
| --- | --- | --- | --- | --- |
| in the 4 lines of the paragraph | 218,000 | 193,600 and 202,000 (two runs) | 131 (was 132) | recorded miss: on the limit, 4 and 6 of 10 batches over, worst 217,000 |
| all in the line that is typed in | 292,400 | 212,400 and 210,800 | 219 (was 218) | recorded miss: 6% over, 6 of 10 batches, worst 276,000 |

- The bytes stay. Each stand-in between ordinary letters needs `ESC [ 4 m` and `ESC [ m`, 7 bytes, which are the shortest sequences there are; neighbours share one pair already, and nothing is sent twice. A VT100 cannot shift the rest of a line, so what stands right of the new letter is sent again.
- The time went into working out the same two sequences for each stand-in. The driver now looks them up once for a stretch of text and copies them.
- With the marks switched off the second case took 212,800 cycles and the first 186,800 in a trial halfway through this work: most of what is left is not the marks.

## Phase 3 begins (owner, 2027-01-01)

The plan is [phase3.md](../phase3.md). The owner approved it and decided:

- **DOS memory.** The resident limit of 208,896 bytes may grow. The rule that replaces it: GUS-Lite fits a reasonable 640 K machine with a reasonable set of system utilities loaded. Memory use stays a concern. The Lite edition may lose cross-program features where that saves much memory. First an inventory of where the memory goes (step 0 of the plan); no cut before the owner has marked it.
- **Link cipher.** Built and benchmarked on all three targets, but the setting is None by default: a cipher is thought too much for machines of this era. The login by challenge and response stays always on. This changes row 7 of the table at the top of this file.
- **A second DOS emulator** with a serial port and a network card joins the rigs, so that the DOS client is tested over serial and packet-driver links (open decision 7 of 2026-12-30). emu2 stays for unit tests and smokes.
- **Journal written in place** goes in before the server (open decision 1 of 2026-12-30), proved by the power-cut leg of gate G2.
- **Order inside Phase 3** (open decision 11): as the plan's steps.

Later the same day the owner settled the rest:

- **Version.** Work after 0.2.0-alpha2 is 0.3.0-dev.
- **mTCP** is the TCP/IP of the DOS edition (row 5 of the table at the top of this file).
- **Four users typing.** The budget is relaxed slightly, and effort is still to be spent on the response. The owner agreed to the architect's figure: 150 ms at the 95th percentile with all four typing 5 characters a second in Write (measured 117 to 130 ms); the figures at full speed (852 ms at the 95th percentile in 0.2.0-alpha2) stay reported in the gate without a budget, and each step of Phase 3 that touches the journal, the screen output or the background work reports them before and after.

## No general compose (recorded 2027-01-01)

The specification says that a client with a batch in flight "composes further edits meanwhile" (SY-9). GUS builds no function that composes two operations of any kind into one. This departs from the wording of the specification; the effect on the wire is the same. The owner's agreement is recorded in section 10 of [transform.md](../phase3/transform.md), "Owner's answers".

- While a batch is in flight the further edits are kept as a list of operations. While typing goes on, the last one grows through the `join` that exists already. The transform goes through the list.
- Detached work on a text becomes one operation that is made from a map of what changed and the document itself.
- Detached work on a grid or a record set is taken back, the work of the others is applied, and the own operations are applied again.

The reasons are in [transform.md](../phase3/transform.md), section 3.1.

## The memory budget on DOS (owner, 2027-01-01)

This replaces the limit of 208,896 resident bytes:

> GUS-Lite fits on 640 K with MS-DOS 5 or 6 loaded low, COMMAND.COM, a mouse driver, KEYB, a small disk cache and a packet driver loaded (106 KB together), leaving 160 KB for documents in Write with one document open.

- **The check.** `make room-dos`, a part of `make smoke-dos`, opens an empty document in Write under emu2 and reads the free memory in About GUS. emu2 takes 2 KB for its DOS, so 104 KB more would be taken on the PC of the sentence: 160 + 104 = 264 KB must be free. The resident size is still printed by `make dos`, for information.
- **The sizes of the utilities are from memory.** They are to be measured with `MEM /C` on a real PC. If the 106 KB change, the number in `tools/rig/smoke.py` changes with them.
- **What was done** ([dosmem.md](../phase3/dosmem.md), candidates 1, 3, 5 and 8, accepted by the owner): the near heap of the C runtime is given back at the start (27,216 bytes), static buffers of overlaid modules come from the heap while they are used (8,100), and the stack has 6 KB in place of 10 (4,096; the deepest measured is 3,792). The document service has smaller buffers (12,280 while a document is open). The overlay area grew by 1 KB, so that the sessions stay within their limits of overlay loads.
- **Result.** 292 KB are free where 243 were, 28 more than needed. On the PC of the sentence 188 KB are left for documents.
- The network client is not in these numbers.

## The journal stays as it is (owner, 2027-01-01)

The journal written in place was built and passed every test and gate, and is not merged. Measured on the CMMC-68: a sync of one change 0.45 M cycles against 0.57 M; the longest sync 1.3 to 1.6 M against 1.0 M; the first sync of a new journal 1.0 M against 0.5 M; discarding 1.9 M against 1.1 to 1.2 M; four users typing unchanged within the error (95th percentile 844 against 853 ms at full speed, 126 against 122 ms at 5 characters a second). The longest key with the other three at rest was first reported as 98 ms against 53; that was mostly chance: with 12 start times each the old code gave 62 ms (41 to 94), the new 90 (54 to 141), and the old code with 512 unused bytes added in one function 104 (48 to 160), so the position of the code moves this figure as much as the change did. Why is not known (docs/TODO.md). The plan had assumed 1.04 M cycles for a sync of the journal; the port's kernel work had brought that to about 0.53 M already.

- The owner agreed: the form of the journal does not change now. Two fixes found on the way go in: discarded work that could come back after a full disk, and a gate script that misread the screen.
- The work is kept on the branch `parked/journal-in-place` (local, not on origin) (commits f8d4668, ed315a4), to be taken up if the server proves to be limited by syncs of its journals.
- The effort for four users typing goes to the background work of Write, where the measurements point.

## Securing the link: what is planned (owner, 2027-01-01)

- The CMMC-68 is planned to take a secure element (an integrated circuit that keeps keys and can do a key exchange very quickly). Without one the exchange falls back to software.
- The owner's view: the only workable scheme is one key exchange when a machine begins to talk to the server, and after that the most efficient algorithm there is between the machines. A secure element is too slow to pass traffic through, and even AES-CMAC may be too heavy in software on these machines.
- So Phase 3 plans experiments on how to secure the traffic without ruining the response, for when securing it makes sense, and so that alternatives can be looked into if the first choice fails. The experiments are step 5a of [phase3.md](../phase3.md).
- Until they are done and the owner has decided, what stands is: login by challenge and response always; cipher None.
- This changes what the specification excludes ("public-key handshakes are expected to be too slow on a 68010 and are excluded unless Phase 0 measures otherwise"): with a secure element the handshake is not done by the 68010.

## Progress for anything that can take long (owner, 2027-01-02)

A general rule, for what exists and for all that Phase 3 adds:

- Any operation that can take significant time shows its progress: joining a shared document, catching up with a long list of colleagues' changes, a resync after a refusal, a merge after being away, a packet, the first copy of a document from the server, and opening files.
- The price is not paid always: the box comes only once the operation has run long. The owner's measure is about 3 seconds. (The box built in Phase 2A, `tui_progress_begin()`, comes after 0.3 s if the rest will take more than a second, and is painted at most four times a second. The owner is content with 0.3 s for now.)
- The aim behind the rule, in the owner's words: no surprises and no mysteries as to what the program is doing.
- The progress need not be linear, and it may go back: a rough estimate that keeps the user informed is enough. Where the amount of work is not known (a catch-up whose length the server has not said yet), a count of what is done or a moving mark serves.
- Esc stops what can be stopped, as now. What cannot be stopped safely (applying a batch halfway) says so by not offering it.
- Each Phase 3 step that adds such an operation adds its progress with it, and a test that the box comes when the operation is made slow.


## Answers on co-editing and the server (owner, 2027-01-02)

- **A power cut at the server** may lose its last 5 seconds of changes for everybody, as [phase3/server.md](../phase3/server.md) 4.5 lays out; a client that saw them keeps its copy aside. A stop or crash of the server loses nothing acknowledged. This replaces the specification's "clients send acknowledged batches again".
- **Formula functions in Lite.** Lite keeps every function's number and name, so that a workbook is the same in both editions. A function that Lite knows but does not have gives an error value of its own, compact, that says the name is legal and missing from this edition (built as `#LITE!`; the formula helper and the last line say which function). A crash journal of Calc written by Lite 0.2.0 is not replayed.
- **Four users typing: the budget is 165 ms** at the 95th percentile (was 150), with the measure of 2027-01-02 (irregular typists, shifted keys, the mean with its error). Effort on the figure goes on.
- **The send interval is set by the server,** and changed while it runs when it fails to keep up for too long. The owner wants no elaborate algorithm: for example a backlog above x for y seconds sets 500 ms, and a backlog below z for a minute sets 100 ms again. The numbers come from the measurements of step L10.
- **The NetBSD session** is asked for the driver of the second serial card and to look into the two waits (the sync that cannot be interrupted, the round among equal sessions). It is to measure, debug and change the port's own code, and to change code shared with other ports only where nothing else will do.
- **The DOS network client** is tested in QEMU with FreeDOS; mTCP's source and an NE2000 packet driver are fetched into `.tools` (not committed).
- **About 1 KB more resident memory on DOS** for the co-editing client is accepted.
- **Messages to a user whose work lost.** "B7 WAS OVERWRITTEN by bob (yours was: 1,250)" stands. "Taken back" is not used: it reads oddly. The architect's new wording, open to the owner's correction: "YOUR LAST 3 CHANGES WERE UNDONE: bob changed the same part. Please repeat".
- **No bug-fix release of 0.2.0** for the three faults found in it: an alpha has no users to care for. They ship with 0.3.0-alpha1.
- **No password on the server's own machine.** A user who runs GUS under his own account on the machine of `gusd` is who the system says he is: the server takes the account from the Unix socket. On NetBSD the users are regular accounts working interactively. The login by challenge and response is for links by TCP and serial line.
- **Sharing a document moves the file** into the shelf of the server.
- **The memory budget on DOS with TCP** is not decided: more testing first (after step L18).

## No account changes over a link (owner, 2027-01-02)

- Everything that changes an account is kept off the links for now: this is where problems tend to appear. Logging in with a password over a link is fine.
- Deferred to a later phase: changing a password from a client (the PASSWORD message of [phase3/server.md](../phase3/server.md) 2.3), and any change of users, groups or administrators asked for over TCP or a serial line.
- Until then a password is set and changed at the server's machine, with the `gusd` commands, by an administrator (or by other means outside GUS).
- What is built of the PASSWORD message (its coding and the functions of the login layer, with their tests) stays in the tree and is not used: `gusd` answers it with an error on every link, and the client has no dialog for it. ADMIN is accepted on the Unix socket of the server's machine only.

## A merge says what it was based on (owner, 2027-01-02)

- Found by transform step 10: after being away, a client's merged batch is based on the newest revision, so the server sees no conflict when it writes over a cell that a colleague had changed meanwhile and the server had acknowledged. The copies agree, but the colleague is not told ([phase3/transform.md](../phase3/transform.md) 8.4; `t_docsync marks 2 1 700137`).
- Decided: a batch says from which revision the work in it really is, and the server sends the notes to those whose work it replaces ("B7 WAS OVERWRITTEN by bob"). A small addition to OP in the wire protocol. Nobody loses work without being told.
- Also agreed the same day: the three measures that contain the server's load time after a crash (read the journal from the last saved point; save after 200 batches, not 1,000; replay in steps with a progress note).

## The function helper opens later; the wording of dropped changes (owner, 2027-01-02)

- **Calc's function helper opens later,** not at the first letter of a function: after a pause in typing, or on its key. Someone who types a formula he knows never loads its texts (19 KB on DOS, which drove out what Enter needs: 8 overlay loads for `=MAX(B2,B3)`). The texts stay whole.
- **The message for changes the server did not keep** is "YOUR LAST 3 CHANGES WERE DROPPED: bob also edited content" (the owner's words; neither "taken back" nor "undone"). "B7 WAS OVERWRITTEN by bob (yours was: 1,250)" stands.
- **The second UX review** ([UX-OBSERVATIONS-2.md](../UX-OBSERVATIONS-2.md)) gets the architect's recommendation on every entry for the owner to mark. UX2-159 (characters outside Windows-1252 vanish when typed) is hard within the platforms' limits and gets its options laid out.

## The second UX review: a fix pass; typed characters are kept (owner, 2027-01-02)

- The 31 entries of [UX-OBSERVATIONS-2.md](../UX-OBSERVATIONS-2.md) recommended "Do now" are repaired in one pass, but UX2-025 (marked letters on the Desk), which waits for the owner's word because it replaces behaviour he accepted in the first review.
- **A typed character that GUS cannot store is kept as `{u+0141}`,** as a pasted one already is; the user is still told on the last line. This replaces "nothing is inserted until step 8" of the character plan.
- The character plan for later must take these up: what was kept as `{u+....}` becomes the character itself when the program learns it, in every file, with nothing lost on the way. The owner: this is one of the most important and tricky parts to get right for productivity software across old platforms, given that none has Unicode of its own and they cannot even agree on what they can show.

## Enter takes a formula as written (owner, 2027-01-02)

- With Calc's function helper open, Enter enters the formula as it was typed. No entry of the list is chosen until the user moves into the list with an arrow; only then does Enter take the entry under the highlight.
- Why: the helper now opens at a moment that depends on time, and a list that takes Enter when it happens to be there is a trap. A time during which Enter still means "as written" only moves the trap. The owner: no surprises.
- Tab stays the key that completes the name from the list (the first entry, or the highlighted one): it is asked for, not met by chance.

## Answers of 2027-01-02, evening (owner)

- **Documents.** The cleanup of the documents is accepted: the first UX review and the Phase 2A plan live on as `docs/history/phase2a.md`. The one-off scripts beside `docs/phase3/typing-position.md` stay until the measurement on four real lines is done. The README gets no link to `docs/README.md`.
- **Overwritten work among three.** When a third person's work overwrites what one had sent to another, the owner of the overwritten work is told, exactly as between two. This holds for the server and for packets (step 10a: a batch and a packet item say from which revision they are).
- **Packets: one version wins.** When both changed the same cell, one version wins and the other user is told with his old value; both files are not kept. The owner: "One can win ... we don't need to save lost data that was only generated by the user a fraction of a second or a second or two ago."
- **UX2-025** is accepted: one marked letter for each program on the Desk.
- **The helper's Tab** stays as built: Tab is an explicit acceptance of the suggestion and needs no arrow first.

## A packet asks about each conflict (owner, 2027-01-02; replaces "Packets: one version wins" above)

- Copies that exchange packets can have been apart for days, so what loses is not work of the last second. When a packet is merged and it conflicts with the user's own work, the program asks, before the document is changed: it says how many changes come in cleanly and how many conflict, and then for each conflict shows the place, the user's version and the other's, with the answers Yes (take theirs), No (keep mine), Yes to all, No to all, and "Save my document as a copy" (the user's document as it is goes to a new file, then the merge continues); Cancel leaves the document untouched and the packet unread.
- Live co-editing does not ask: there one wins within a second or two and the other is told.
- "Keep mine" is made as a new change of the user's on top of the merged order, so the order of the machine that keeps it is not disturbed and the other side learns of it with the answer packet.

## Characters: the long-term plan (owner, 2027-01-02)

The owner accepts the eight recommendations of `docs/characters.md` and states the aim: files hold the real character in UTF-8; each platform shows what its own character set can render; where it cannot, a well controlled substitute is shown, for display only; where there is no good substitute, the form in curly braces is shown.

- The tag `{u+....}` stays in memory, journals, packets and on the server, so that programs of different versions and editions agree about places. Showing, exporting and (with the formats' UTF-8 step) writing files turn it into the real character.
- Order of display for one such character: the real glyph if the local set has it; else a substitute from one fixed table, marked so that it is not taken for the plain letter (a marked L for L stroke); else the tag as it is. (The architect's reading of the owner's words: no bare "?" for Cyrillic or CJK, since a question mark says nothing about what is there; the tag does.) A substitute never reaches a file, a packet or an export.
- Next step is showing (8a), then sorting, case and find (7), then UTF-8 in the files (6), then entering by Compose and by name (8b). The keyboard half of ISO 8859-2 and code page 852 comes first of all, because today such a terminal's L stroke is read as the pound sign: a silent change.
- Imports do not protect a literal `{u+0141}`; `{u+007b}` writes a brace. PostScript does not print these letters by default. The message's wording stays until 8a.

## Post is called Mail, Talk is called Chat (owner, 2027-01-02)

The two planned modules are renamed everywhere, the specification included (by the owner's order). The requirement numbers keep their letters (PO-n, TA-n), so that the catalogue and the tests' references stay valid. The shell command is `gus chat send`; the server's entry type and directory are `chat`.

## Reload after a server crash (owner, 2027-01-02)

After a crash, opening a busy document again may take 5 to 15 s on the CMMC-68 (1 to 3 s after an orderly stop), since the others are served meanwhile and the one who waits sees progress. The owner: acceptable. Profiling the replay (20 to 50 ms a batch where live handling takes 9 ms) is work of step L10, not a condition of the release.

## The Desk's letters move the bar (owner, 2027-01-02)

A program's marked letter on the Desk moves the bar to it; Enter starts it. The owner: keep as built.
