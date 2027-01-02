# Phase 3 plan: the workgroup server and co-editing

Phase 3 follows Phase 2A (released as 0.2.0-alpha2). The owner approved this plan on 2027-01-01; the decisions in it are recorded in [phase0/decisions.md](phase0/decisions.md). Designs are in [phase3/](phase3/).

## Goal
- Gate G3: four CMMC-68 users and one PC user edit one document for an hour without divergence; stopping the server leaves every client working on its local copy.
- Rows in scope: SY-9 to SY-17, LT-12 to LT-14, AD-4 to AD-6, Talk. SY-18 to SY-23 stay out.

## Rules carried over
- Host first; three targets at each integration; full verification (about 7 minutes) before every push.
- Opus agents code; a Fable agent designs the transform and investigates when Opus fails.
- Honest misses are recorded as over, never hidden (DR-17).

## Step 0: DOS memory inventory (runs beside step 1)
- A table of every byte of a 640 K machine with GUS-Lite running: DOS, typical drivers and utilities (mouse, packet driver, SMARTDRV-class cache, a keyboard or network TSR), GUS resident code, resident data, overlay area, stack, document heap.
- GUS resident part broken down by library and by feature, with the largest 30 symbols, and a comparison with what period programs kept resident.
- For each cross-program feature in the Lite edition (links between documents, charts in Write, mail merge, search across modules, packets), what it costs resident and what dropping it would free.
- Outcome: a new DOS budget stated as "fits on 640 K with this named set of utilities loaded", replacing the 208,896-byte resident limit, and a list of proposed cuts for the owner to mark.
- No cut is made before the owner marks it.
- Done: [dosmem.md](phase3/dosmem.md), with the new budget and candidates 1, 5 and 8 carried out.

## Step 1: transform (SY-9), host only
- Design first: one transform for text, grid and record sets, on the operations the editors already emit; written as `docs/phase3/transform.md`.
- Then code: transform, compose where needed, a randomised convergence fuzzer, and a conformance suite of recorded sessions that all three targets replay.
- Packets merge operations with it (closes the gap in SY-8).

## Step 2: journal written in place
- **Not taken (owner, 2027-01-01):** built and measured; the gain was small and some worst cases were worse. See the record "The journal stays as it is" in phase0/decisions.md. What follows was the plan.
- Before the server, because the server keeps journals too. Old journals are still read once.
- Proved by the power-cut leg of Gate G2 on three targets.

## Step 3: `gusd` and the remote back end over a Unix socket (SY-10, SY-11, SY-15)
- One process, one event loop, ordering of operations, snapshots, the cap on documents in memory.
- The client keeps one batch in flight; checksums detect divergence.
- First G3 rehearsal: host only, then four sessions and the server on one simulated CMMC-68.

## Step 4: logins, roles, presence (SY-13, SY-14), offline merge (SY-16)
- Challenge and response; roles checked on every operation; collaborators' cursors.
- Stopping and restarting the server, and a client that was away, are vignettes of the gate.

## Step 5: TCP and serial transports (SY-12), server administration (AD-4 to AD-6)
- The optional link cipher is built and its cost measured on the CMMC-68 and on DOS (cycles per byte, bytes resident); it ships switched off (None).

## Step 6: the DOS client (LT-12 to LT-14)
- Sized from the inventory of step 0: in overlays, or as a helper program, whichever leaves more for documents.
- Serial line with GUS framing first, mTCP second.
- The second DOS emulator is added to the rigs at the start of this step, with a regression comparison against emu2 on the existing smokes first. It also lets the "Two machines" vignette and YMODEM run on DOS (open decision 7 from alpha1).

## Step 7: messages, shared stores, Talk (SY-17)

## Step 8: Gate G3 on three targets, release 0.3.0-alpha1

## Known risks
- DOS memory: 2.7 K left under the present limit; step 0 decides how it is spent.
- Four users on one CMMC-68 already miss the typing budget; the server beside them will cost more. Measured at step 3, not assumed.
- Transform is the hardest piece of the specification; the fuzzer must run for hours on the host before anything else depends on it.

## Decisions of the owner (2027-01-01)
- The DOS resident limit may grow, as long as GUS-Lite fits a reasonable 640 K machine with a reasonable set of utilities.
- The Lite edition may lose cross-program features if that saves much memory.
- Link cipher: implemented and benchmarked on all three targets (step 5), but the setting defaults to None. Login by challenge and response stays always on.
- A second DOS emulator with a serial port and a network card joins the rigs (DOSBox-X likely), so the DOS client is tested over real serial and packet-driver links. emu2 stays for the unit tests and smokes.

## Still open for the owner
- Four-user typing budget: reword it to what the hardware does, or spend Phase 3 time on it.
- mTCP for DOS TCP/IP (default: yes): confirm or change.
- Version name for work on master from now: proposed `0.3.0-dev`.
