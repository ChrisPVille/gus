# Why unused code moved the four-user typing times

A record of measurements made on 2027-01-02. What stands, for who has to work with these figures:

- **The place of code costs nothing.** A change of a few milliseconds decides which events fall together, and that makes the figures. Code that is never run can move a figure as well as a real change can.
- **One run means nothing, and builds are compared with `tests/gate/g2cmp.py`**: 128 runs of each, errors taken between runs ([BUILD.md](../BUILD.md), "Four users typing"). The gate itself takes the mean of 16 runs, `make gate-users` of 32. The longest key of a run is no measure.
- **The budget is 165 ms** for 95% of the keys with all four at 5 characters a second (owner, 2027-01-02; [decisions.md](../phase0/decisions.md)). It is met: 145 ms, error 4.
- **What makes a key long**: the kernel's pass over the file system every 30 s, an `fsync` of a journal (51 to 139 ms, in one piece), and being interrupted halfway through a key. A sync is a count of disk commands of 25 to 32 ms each, so the lever is fewer commands: `fdatasync()` on a journal that is allocated ahead is still to be tried, in step L10 of [server.md](server.md).
- **Not taken**: the kernel with the scheduler SCHED_M2 (section 10). It gains little in the case that has the budget and makes waits of 5 to 16 s under full load.
- **Open**: why typing at full speed by all four became 50 ms slower (error 17) at the 95th percentile with the change of section 5. And four real serial lines in place of the two helpers, which take part of the processor and cause most interruptions: the end of section 10 says what it takes. All figures and the budget have to be looked at again then.

The budget named in sections 1 to 8 is the one of that morning, 150 ms.

## What was asked

Two agents found that code which never runs changed the times of gate G2's four-user run (`tests/gate/g2users.py`) on the simulated CMMC-68: 512 unused bytes moved the longest key with three users at rest from about 62 to about 104 ms, and 3 KB moved the 95th percentile at 5 characters a second by 45 ms. This document says why, what the figures are worth, and what to do. Measured on 2027-01-02 with the tree of 1c8b802, about 900 runs.

Marks: **measured** means from runs of the gate's rig or from the simulator's own counts (a private copy of the simulator that writes a trace; see [section 8](#8-how-it-was-measured)). **Inferred** means reasoned from those, not measured directly. **Not found** means just that.

## The answer in short

1. **Where the code lies does not change what it costs.** Between the first key and the last echo of the phase with the others at rest, Write ran 20,859,034 user cycles with no unused code in front, 20,859,034 with 3,072 bytes and 20,859,382 with 1,024 bytes, and made the same 501 system calls each time (measured). There is no paging while the users type: 8 MMU faults of Write in 455 s, 54 MB free of 64. The simulator charges nothing by address.
2. **What the position changes is when things happen, by a few milliseconds.** Other pages hold the code, so the sessions fault in a different number of pages while they start (867 against 895 faults in the context Write runs in, 998 against 1,012 disk interrupts before the first key, with 3,072 and with 1,024 unused bytes). From then on the rig's keys, which are timed in processor cycles, meet the machine's own events a few milliseconds earlier or later.
3. **The figures are made by which events fall together, and a few milliseconds decide that.** The same program, with the rig's keys shifted by 2.5 ms steps and nothing else changed, gives the same spread as the builds with unused code: 49 to 123 ms for the longest key with the others at rest, 109 to 223 ms for the 95th percentile at 5 characters a second (means of 8 runs). So the "effect of position" is the effect of any small disturbance.
4. **The events are real, and few.** Alone, a key takes 19 ms. What makes a key long is: the kernel's sync of the file system every 30 s (39 to 124 ms in one piece); a session's sync of its journal every 5 s of typing (51 to 139 ms); and, with four users, being interrupted halfway through a key and put behind the other sessions. The kernel cannot be interrupted by a user's key, so every key that comes during one of these waits for its end. A phase has 100 to 275 keys and a handful of such events: the 95th percentile and the longest key are decided by five to fifteen keys.
5. **One run says very little, and sixteen say less than it seemed.** The standard deviation of one run is 40 ms for the 95th percentile at 5 characters a second (mean about 125) and 190 ms at full speed (mean about 850). For the phase with the others at rest, the 16 offsets of one build are nearly the same run 16 times, so their standard error (2 to 9 ms) is not the error of the figure.
6. **The typing agent's +96 ms at full speed is not explained by this, and it is partly real.** With 256 runs of each version it is +50 ms (standard error 17) at the 95th percentile and +25 ms (6) at the median. Why is not found; what is ruled out is below.
7. **Nothing in GUS or in the link layout would remove the spread.** What helps is measuring with enough runs and shifting the rig's keys as well as the users. Three requests to the NetBSD port would make the figures fairer and the waits shorter.

## 1. The code costs the same wherever it lies

Six builds of the same objects with 0, 512, 1,024, 2,048, 3,072 and 4,096 bytes of unused code linked in front of all other code (`mkvar.sh`). Measured in the simulator's trace, for two phases:

| Unused bytes in front | Offset | User cycles of Write, others at rest | System calls | User cycles, all four at 5 characters a second |
|---:|---:|---:|---:|---:|
| 0 | 0 | 20,859,034 | 501 | 13,173,122 |
| 1,024 | 0 | 20,859,234 | 501 | 13,020,682 |
| 1,024 | 2 | 20,859,382 | 501 | 13,002,786 |
| 3,072 | 2 | 20,859,034 | 501 | 13,000,328 |

With the others at rest the difference is at most 348 cycles in 20.9 million. With four users it is 1.3 %, because the keys are painted together or apart depending on when Write gets the processor.

Ruled out, each by measurement:

- **Paging and memory pressure.** 54.0 MB are free with four users at rest and 53.7 MB while they type. Write's context has 8 MMU faults between 25 s before and 430 s after the start of the typing. The page daemon has nothing to do.
- **The simulator charging by address.** The cycle counts above are the simulator's own. The MMU card has a full table for each context and no table walk.
- **A beat between the keys and the kernel's clock.** The kernel ticks every 20 ms (`HZ=50`). Where in a tick a key comes does matter with four users: in two traced runs the keys that came 8 to 12 ms after a tick were interrupted most often (6 of 12 and 7 of 20; mean 83 and 41 ms) and those that came 16 to 20 ms after it least (2 of 17 and 0 of 12; mean 37 and 22 ms). But a key of the rig comes 200.03 to 200.17 ms after the one before it, so its place moves through a whole tick in a phase of 100 keys: every run has all places, and no build is favoured.
- **The order of functions within pages.** Follows from the equal cycle counts.

## 2. The same spread without changing the program

The private copy of the rig can let the machine run some cycles more just after it has read the guest's clock (`G2_SHIFT`). That moves all later keys of Write and Calc against the guest's clock, and changes nothing else. Means of 8 offsets, in ms:

| | Shift 0 | 2.5 ms | 5 | 7.5 | 10 | 12.5 | 15 | 17.5 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Longest key, others at rest** | | | | | | | | |
| no unused code | 91 | 69 | 64 | 83 | 49 | 78 | 92 | 85 |
| 1,024 bytes | 100 | 92 | 57 | 72 | 57 | 89 | 111 | 87 |
| 3,072 bytes | 54 | 97 | 70 | 123 | 80 | 70 | 76 | 101 |
| **95th percentile, all four at 5 characters a second** | | | | | | | | |
| no unused code | 109 | 122 | 131 | 148 | 115 | 133 | 122 | 138 |
| 1,024 bytes | 137 | 115 | 124 | 145 | 133 | 137 | 176 | 140 |
| 3,072 bytes | 134 | 118 | 156 | 223 | 130 | 148 | 122 | 142 |
| **95th percentile, all four at full speed** | | | | | | | | |
| no unused code | 867 | 929 | 903 | 847 | 730 | 779 | 890 | 845 |
| 1,024 bytes | 854 | 884 | 876 | 933 | 831 | 821 | 843 | 782 |
| 3,072 bytes | 846 | 777 | 794 | 849 | 866 | 817 | 793 | 851 |

The six builds at shift 0, 16 offsets each, gave 51 to 100 ms for the first figure, 112 to 135 for the second and 849 to 923 for the third. A shift of 2.5 ms does as much as 512 bytes of code.

Over all 8 shifts (64 runs of each), the three positions agree: 193, 196 and 186 ms (standard error 7) for the median at full speed, 849, 853 and 824 (22) for its 95th percentile, 65, 65 and 64 (1) for the longest key with three sessions idle for minutes. At 5 characters a second the 95th percentile is 127, 138 and 147 (4 to 7): a difference of 20 ms is still there with 64 runs, which is the size of the part that belongs to a build (next section).

## 3. How much of the spread belongs to the run, the offset and the build

Two-way analysis of 24 cells (3 positions by 8 shifts) of 8 offsets, in ms:

| Figure | Mean | Spread between cells | Between offsets | Rest (one run) |
|---|---:|---:|---:|---:|
| Longest key, others at rest | 81 | 18 | 0 | 16 |
| Median, all four at 5 characters a second | 26 | 1 | 7 | 3 |
| 95th percentile, same | 137 | 18 | 10 | 41 |
| 95th percentile, with Plan and Notes at full speed | 542 | 0 | 0 | 186 |
| Median, all four at full speed | 192 | 0 | 0 | 59 |
| 95th percentile, same | 842 | 0 | 0 | 176 |
| 95th percentile, same, Calc without a pause | 2,037 | 0 | 0 | 554 |
| Longest key, three sessions idle for minutes | 65 | 0 | 1 | 9 |

Three different cases:

- **Others at rest.** The offsets do not matter, because nothing that depends on the offset has happened yet: ten of sixteen offsets of one build gave exactly 81 ms, eight of another exactly 132. Each build or shift has its own value. The standard error over offsets is meaningless here.
- **5 characters a second.** The median depends on the offset (offsets 0, 3, 8 and 13 give 36 to 44 ms in every build, the others about 20), because all four users type with almost the same period and stay in step for the whole phase. The 95th percentile has a part of about 18 ms that belongs to the build or shift, and 41 ms that belong to the single run.
- **Full speed.** Every run is a new draw from a wide distribution; neither build nor offset has a share. The processor is full (0.1 s idle in 24.7 s), so the figure is how far Write falls behind, and small differences add up.

## 4. What the long keys are made of

### One user typing

From the trace of four runs: the median key is 19 ms, of which 11.3 ms are Write's own code. The slowest keys:

| Build, offset | Key | Of which the kernel, not in a call of Write | Write's own code | What the kernel did |
|---|---:|---:|---:|---|
| no unused code, 0 | 137 ms | 124 | 11 | sync of the file system by the kernel's syncer |
| 1,024 bytes, 2 | 132 ms | 110 | 11 | the same: `ffs_sync` over the vnodes, inode times, disk |
| 1,024 bytes, 2 | 82 ms | 60 | 11 | disk work by the kernel one second later, 51 ms in one piece |
| 3,072 bytes, 2 | 52 ms | 18 | 12 | Write's own `fsync` of the journal (15 ms of it) |
| 3,072 bytes, 2 | 51 ms | 35 | 11 | a walk over the vnodes with disk work (67 ms), met near its end |

The syncer looks at the mounted file system every 30 s (with all at rest it takes 16 ms, at go+350.14 s and go+380.14 s in one run). When a journal has been written since, it takes 39 to 124 ms and does not let go of the processor. It falls into the phase with the others at rest every time (9.5 s before the four begin in two of the traced builds), and the second after it often has more disk work. Whether a key meets its beginning (and waits for all of it) or its end is what the position of the code, or a shift of 2.5 ms, decides. That is finding 1 of the journal agent.

Write's own sync of the journal, every 5 s while the user types, takes 51 to 94 ms alone. Write starts it after a key, so usually only its end meets the next key.

With all at rest the kernel works 1.7 ms of every 20 ms tick (8.5 % of the processor), and no session makes a system call.

### Four users at 5 characters a second

In two traced runs (100 keys each; 95th percentile 213 and 93 ms):

| What happened to the key | Keys | Mean | Longest |
|---|---:|---:|---:|
| Write handled it with nobody else running | 61 and 58 | 22 and 19 ms | 53 and 23 |
| It waited for others before Write began | 15 and 25 | 36 and 31 ms | 108 and 80 |
| Write began, was interrupted, and others ran before the echo | 24 and 17 | 128 and 77 ms | 288 and 169 |

All of the six slowest keys of both runs are of the third kind. Handling a key takes Write about 20 ms. If a process with a better priority wakes in that time, Write loses the processor and is put behind the other sessions that wait, and each of them may compute for 100 ms or more before the next is taken (in the slowest key Write was interrupted after 11 ms and got the processor back 246 ms later, after 125 ms of one session and 50 ms of another). In 25 of the 41 cases the process that interrupted was one of the gate's two helpers, which type for Plan and Notes (section 6).

There are also 16 syncs of journals in the 25 s, of 51 to 139 ms each: 4 to 5 % of the time, which is where the 95th percentile sits.

## 5. The typing agent's change at full speed

Its change (branch `worktree-agent-a6c108e3a8d2b4344`, a0d6dd3, against ecdf3a20) was measured again with 256 runs of each version: 32 offsets by 8 shifts, the same for both. Mean in ms, and the standard error of the difference taken between runs:

| Write | Median before | after | Difference | 95 % before | after | Difference |
|---|---:|---:|---:|---:|---:|---:|
| all four at 5 characters a second | 25 | 25 | +1 (1) | 123 | 122 | -1 (3) |
| with Plan and Notes at full speed | 57 | 52 | -5 (1) | 546 | 509 | -37 (15) |
| all four at full speed | 183 | 207 | **+25 (6)** | 836 | 886 | **+50 (17)** |
| the same, Calc without a pause | 1,025 | 726 | -299 (33) | 2,162 | 1,733 | -429 (46) |

Write takes 39.1 s of processor time in the run instead of 49.3 s. So:

- The agent's +96 (32) was too high by about one and a half of its standard errors, and half of it is real. Its +19 (12) at the median was right.
- Its -15 (11) at 5 characters a second is nothing: -1 (3).
- It is not an effect of position. Position only adds the spread of section 3, and 256 runs average it.

**Why all four at full speed got slower is not found.** What is known:

- The processor is full in that phase (0.1 s idle of 24.7 s). Write gets 5.1 s of it before and 5.0 s after, and 3.1 s of user time in both. So Write does the same work and waits longer for its turn.
- The loss is not spread evenly. Every 4 s Calc's user enters a cell, and Write's keys wait longest then (mean 350 to 550 ms at 1, 5, 9, 13, 17 and 21 s into the phase, 150 to 250 ms between). The change costs 40 to 110 ms in the two highest of these peaks (4.5 to 7.5 s and 12 to 14.5 s) and mostly 5 to 25 ms elsewhere.
- Ruled out: that Write more often had the processor when a key came before the change (17 % of the keys before, 16 % after, and those keys are no faster). Ruled out: that the kernel's clock charges Write more than the others (it finds Write running 1.30 to 1.39 times as often as its processor time would give, Plan and Notes 1.32 to 1.60 times).
- Not looked at: the priority the kernel gives each session over time. That needs the kernel's variables read out of the simulator. Inferred, not measured: before the change Write had work left between keys and stayed in the round of the sessions; now it sleeps, and a sleeper that wakes is put at the end.

The advice of the agent stands: find this out before more background work is taken away for the sake of that figure. But the figure for which the budget is set (5 characters a second) did not move.

## 6. Are the figures a fair measure of what a user feels?

What is real: a key does wait for a sync and for the other sessions, and on this machine with this kernel the waits are as long as measured. A user at a full machine would see them.

What is the rig's, not the user's:

- **The helpers.** Two of the four users have no serial line, because the port has no driver for the second serial card; a program in the guest types for them (`g2pty.c`). The two helpers take 26.7 s of 171 s of processor time (16 %). They wake on the kernel's tick with the best priority and interrupted Write in the middle of a key in 25 of the 41 cases above. Four real lines would have neither.
- **Typists like clocks.** All keys of a user come at the same distance, and all four users have nearly the same period, so who meets whom is decided once for a phase. With irregular typists (each gap between half and one and a half times the mean; 64 runs each way) the median at 5 characters a second no longer depends on the offset (standard deviation of a run 2 ms in place of 9). The other figures keep their spread: 36 against 44 ms for the 95th percentile at 5 characters a second, 193 against 176 ms at full speed. So irregular typing is fairer, but does not make one run enough.
- **The disk.** The simulated disk answers almost at once, so a sync is processor time in the kernel from beginning to end. With a disk that takes time the kernel would sleep and let another session run. The 51 to 139 ms of a sync block everybody here; on the real machine they may block only the one who syncs. Inferred.
- **Plan and Notes are timed differently.** Their figure is the time to the first output after every eighth key, which may be the echo of an earlier key. It cannot be compared with Write's (median 9 and 12 ms while Write has 183).
- **Times are on a grid of 1.25 ms.** The simulator hands over and takes serial bytes every 10,000 cycles.

The longest key of a phase is not a measure of anything but of whether a sync met a key at its beginning. It should not be used to compare builds.

## 7. What to do

Under "Measuring" everything is applied since (2027-01-02: `tests/gate/g2users.py`, `g2cmp.py`; BUILD.md, "Four users typing"), the rest is not. While it was built a fault of the rig came to light: on a busy host bytes came through the ptys of the simulator late or, at the start, not at all, so that 10 of 32 runs differed when they were repeated. That explains the runs in which the guest's clock was read 0.2 to 0.7 s later (end of this document) only if they, too, were made on a busy host; not checked. The rig now waits for each byte, and 32 of 32 runs are the same.

### Measuring

1. **Compare versions with many runs, and take the error between runs.** For a difference with standard error *e*, each version needs 2 (*s* / *e*)² runs, where *s* is the standard deviation of one run:

   | Figure | *s* | Runs of each version for *e* = | |
   |---|---:|---|---:|
   | 95th percentile, 5 characters a second | 40 ms | 5 ms | 128 |
   | median, all four at full speed | 57 ms | 7 ms | 128 |
   | 95th percentile, all four at full speed | 190 ms | 17 ms | 256 |
   | 95th percentile, Calc without a pause | 560 ms | 50 ms | 256 |

   256 runs took 7.5 minutes here with 22 at a time (a run is about 40 s of one processor with the simulator of 2027-01-01, if the two checks after the typing are left out).
2. **Shift the rig's keys as well as the users.** Builds with unused code in front are not needed: a shift of the rig's keys does the same and needs no build. Proposed: `--offset N` also lets the machine run `N * 20,000 mod 160,000` cycles more after the guest's clock is read (the `G2_SHIFT` of `rig.diff`). Then each offset is a new draw for every phase, also for the one with the others at rest.
3. **The gate should not judge the budget by one run.** On the tree of today one run gives 65 to 160 ms for the 95th percentile at 5 characters a second over 16 offsets (budget 150), mean 112. Proposed: 32 offsets (one minute), and the mean with its standard error against the budget.
4. **Drop the longest key from the tables**, or show it only as a note.
5. Worth doing, smaller gain: irregular typists in `g2shim.c` and `g2pty.c` (in `rig.diff`, switched by `G2_JITTER`). It changes the means a little (95th percentile at 5 characters a second 149 against 125 ms), so the budget would have to be looked at again.

### GUS

No change to GUS and no link layout removes the spread, since it does not come from the code. Two things GUS already does right showed in the traces: sessions at rest make no system call at all, and Write starts the sync of its journal after a key and not before one.

### Requests to the NetBSD port

1. **A driver for the second serial card**, so that all four users sit at lines. It removes the helpers: 16 % of the processor, and most of the interruptions in the middle of a key.
2. **The syncs.** The syncer's look at a file system with one small journal written takes 39 to 124 ms, and an `fsync` of that journal 51 to 139 ms, in one piece each, and no key of any user is served meanwhile. The samples of the program counter in these stretches are in the SCSI path (`esp_dma_go`, `esp_read_reg`, `ncr53c9x_intr`, `scsipi_run_queue`), in `ffs_sync` and its walk over the vnodes, and in 64-bit arithmetic (`__muldi3`, `__udivsi3`, `binuptime`). Mounting without access times made no clear difference (65 against 74 ms for the longest key with the others at rest, 32 runs each).
3. **The round of equal sessions.** A session that is interrupted in the middle of a key waits behind the others, each of which may keep the processor for 100 to 200 ms (`sched_rrticks` is `hz / 10`, and a session is asked to yield only at its second such tick). A shorter round would cut the long keys at 5 characters a second, where the processor is not full: they are the interrupted ones (mean 77 to 128 ms against 19 to 22). What it costs at full speed is not measured.

Also seen, not asked for: the kernel takes 1.7 ms of every 20 ms tick with everything at rest.

### The simulator

Nothing is wrong with it: its counts do not depend on where code lies. The trace used here is 190 lines (`sim-trace.diff`) and costs nothing when it is off; its session may want it.

## 8. How it was measured

Everything is in `docs/phase3/typing-position/`; the runs were made under `build/w`, which is not kept.

- **Builds with unused code**: `mkvar.sh NAME BYTES` links the objects of `build/w` again with a section of that many bytes first in the code. With 2,048 and 3,072 bytes the data of the program also moves by 632 and 1,656 bytes within its page; that made no difference that could be seen.
- **The rig**: a copy of `tests/gate` with `rig.diff` applied. It keeps the time and the wait of every key in `result.json`, takes `G2_SHIFT` (cycles to run after the clock is read), `G2_JITTER` (irregular typists), `G2_MOUNT`, and `G2_SHORT` (leaves out the second session and the full disk, which come after the typing). Without these it gives the same times as the gate's rig, to the digit. `runs.py` runs many at a time; `gstat.py`, `anova.py` and `cmp.py` make the tables.
- **The simulator**: a copy of `/home/chris/git/cmmc-68/emu/cmmc-68` (a426b16) outside that tree, with `sim-trace.diff`. With `G2_TRACE=file` it writes a record of 16 bytes for every exception, interrupt, return from exception, STOP, write to the MMU's context register, MMU fault, serial byte in and out, and the program counter every 10,000 cycles. It gives the same times as the stock simulator, to the digit. `tr2.py` makes a timeline of it (which context ran, in user code or in which system call; kernel; idle); `slow.py`, `preempt.py` and `kstretch.py` are the tables of section 4. Kernel addresses are named from `obj/sys/arch/cmmc68/compile/CMMC68/netbsd`.
- **Repeats**: the same build and offset run 12 times gave the same figures 12 times, for two offsets.

Not looked into: in about one run of twelve the guest's clock is read 0.2 to 0.7 s later than in the other runs of the same build, before anything that depends on the offset is typed. Such a run is a fair draw like any other, but the cause is not known.

## 9. What the NetBSD session found (2027-01-02)

Asked for the three things of section 7; measured on kernel #51 in the simulator. Nothing was changed in the port.

- **Second serial card.** It works since 2027-01-01: `/dev/ttyd2` and `/dev/ttyd3`, no login on them, simulator option `-duart2`. The simulator fits two cards (four lines: the console and three more). Four terminals and a link for a PC make five lines: that needs a third card in the simulator and two more device nodes.
- **The syncs.** One small command to the disk costs about 25 to 32 ms of processor at 8 MHz, spread over the whole block path of NetBSD with no hot spot (the port's own driver is under 10 %); about half is in interrupt handlers. It cannot be made interruptible in the port. A sync is a count of such commands: nothing written 1 to 2; 1 KB overwritten in place about 5; 1 KB appended 8 to 9. So the lever is fewer commands:
  - `fdatasync()` in place of `fsync()`, on a journal that is allocated ahead and overwritten in place: about 2 commands instead of 8 to 9 (their estimate). The parked branch `parked/journal-in-place` measured less gain than that with `fsync()`; `fdatasync()` was not tried there. To be tried when the server's journal is measured (step L10).
  - Fewer, larger syncs: one command carries 16 KB for 52 ms.
  - In the port, pending the owner: the mount option `nodevmtime` for the root, so that writing to a terminal does not give the 30-second pass something to write.
- **The round.** The slice of 100 ms is fixed in code shared by all ports, whatever the clock rate. Without changing shared code: NetBSD's other scheduler (`SCHED_M2`), whose slices are settings; its cost here is not measured. They advise measuring again with four real serial lines first, since the two helper processes of the rig caused 25 of the 41 interruptions of section 4.
- Their profiler: a script that samples the simulator's program counter; the interval must stay at 3 ms or more.

## 10. The port's other scheduler, SCHED_M2, measured (2027-01-02)

**In short.** In the case that has the budget, M2 as it comes makes no difference larger than the error (-8 ms, error 4.5). With shorter slices it gains about 13 ms of 146 (three errors). It costs more elsewhere: Calc's user waits twice as long in the same kind of load, and when the processor is full for long, keys wait 4 to 5 s where they waited 1.6 s, and up to 16 s where they waited under 4. Not worth asking for as the port's kernel.

### What was run

GUS of 3888fed, one build. All runs of the main tables: seed 1, offsets 0 to 127, the same for every configuration, `tests/gate/g2users.py` unchanged. 640 runs, none failed.

| Name | Kernel (the line at boot) | Clock | Settings |
|---|---|---:|---|
| 4BSD | `NetBSD 11.99.11 (CMMC68) #51: Fri Jan 1 19:26:31 UTC 2027` | 50 Hz | the standard image |
| M2 | `NetBSD 11.99.11 (CMMC68) #1: Sat Jan 2 08:56:25 UTC 2027` (CMMC68_M2) | 100 Hz | `mints` 20, `maxts` 150, as it comes |
| M2/100 | the same | 100 Hz | `sysctl -w kern.sched.maxts=100` |
| M2/50 | the same, **patched** | 100 Hz | `sysctl -w kern.sched.maxts=50` |
| M2/30 | the same, **patched** | 100 Hz | `sysctl -w kern.sched.mints=10`, then `kern.sched.maxts=30` |

- **Images.** Both were built on 2027-01-02 at 04:11:19 (EST) with the same root: `cmmc68-mram.bin` (sha256 6392c379...) and `m2/cmmc68-mram.bin` (c3cb7401...). The kernel in the standard image is still #51 of 1 January; only its root was made again. Runs used copies.
- **The settings** were made by root at the console right after the login, before any user's session, and read back.
- **`maxts=50` cannot be set on this kernel.** `sysctl` says "Invalid argument": `sysctl_sched_maxts()` refuses less than 10 ticks, which at 100 Hz is 100 ms. So M2/100 is the shortest slice the trial kernel takes. For M2/50 and M2/30 one constant was changed in a private copy of the image (`lowts.py`; 10 ticks became 2). With the settings as they come, the one run compared (offset 1) was the same as with the unpatched image, to the digit.
- **A second set** of 79 runs of each was made before, with the images of 03:56 (the same two kernels, another root). The same offset gives other figures there, so it is a second draw. "Both sets" below means the 207 pairs of the two together.
- M2 differs from the standard kernel in two things at once, the scheduler and the clock rate. These runs cannot tell which of them does what.

### Typing

Mean of 128 runs in ms with its standard error; in brackets the difference to 4BSD and its error, taken run by run.

| 95th percentile | 4BSD | M2 | M2/100 | M2/50 | M2/30 |
|---|---:|---:|---:|---:|---:|
| **Write, all four at 5 characters a second (budget 165)** | 145 ± 4 | 138 ± 4 (-8 ± 6) | 133 ± 5 (-12 ± 6) | 134 ± 6 (-12 ± 7) | 150 ± 7 (+5 ± 7) |
| the same, both sets | 146 ± 3 | 137 ± 4 (-8 ± 4.5) | 132 ± 3 (**-14 ± 4**) | 133 ± 4 (-13 ± 4.6) | 147 ± 5 (+2 ± 5) |
| Write, the others at rest | 36 | 39 (+3 ± 0.3) | 39 (+2 ± 0.3) | 39 (+2 ± 0.3) | 40 (+4 ± 0.3) |
| Write, with Plan and Notes at full speed | 423 ± 12 | 383 ± 44 (-40 ± 46) | 423 ± 49 (0 ± 49) | 421 ± 53 (-3 ± 55) | 362 ± 49 (-62 ± 52) |
| Write, all four at full speed | 858 ± 16 | 574 ± 64 (**-284 ± 66**) | 454 ± 35 (**-404 ± 36**) | 530 ± 57 (**-328 ± 59**) | 781 ± 101 (-77 ± 101) |
| Calc, a cell every 4 s, in the same phase | 69 ± 1 | 157 ± 6 (**+88 ± 6**) | 161 ± 11 (**+92 ± 11**) | 168 ± 9 (**+99 ± 9**) | 145 ± 6 (**+76 ± 6**) |
| Write, all four, Calc without a pause | 1,632 ± 36 | 4,182 ± 257 (**+2,550 ± 265**) | 4,870 ± 288 (**+3,237 ± 287**) | 4,325 ± 255 (**+2,692 ± 263**) | 4,495 ± 305 (**+2,862 ± 310**) |
| Calc, without a pause | 1,840 ± 60 | 6,476 ± 364 (**+4,636 ± 370**) | 6,158 ± 395 (**+4,318 ± 404**) | 6,097 ± 390 (**+4,257 ± 395**) | 5,713 ± 392 (**+3,873 ± 403**) |
| Write, three sessions idle for minutes | 32 | 36 (+4 ± 0.5) | 35 (+3 ± 0.5) | 36 (+4 ± 0.5) | 36 (+4 ± 0.4) |

Bold: larger than three errors. The median of Write at 5 characters a second is 22 to 23 ms everywhere. For Write alone it is 19 ms on 4BSD and 20 on M2 (+1.2, in every run).

The longest key of a run, mean (section 7: no measure for comparing builds):

| | 4BSD | M2 | M2/100 | M2/50 | M2/30 |
|---|---:|---:|---:|---:|---:|
| all four at 5 characters a second | 297 ± 12 | 294 ± 14 | 279 ± 16 | 270 ± 14 | 308 ± 17 |
| all four at full speed | 1,269 ± 22 | 964 ± 77 | 825 ± 48 | 861 ± 67 | 1,176 ± 109 |
| all four, Calc without a pause | 2,089 ± 41 | 4,866 ± 258 | 5,523 ± 288 | 4,978 ± 258 | 4,969 ± 309 |
| Write, the others at rest | 73 ± 2 | 83 ± 2 | 79 ± 2 | 73 ± 2 | 94 ± 3 |

The tail, all keys of Write in the 128 runs:

| Keys over | 4BSD | M2 | M2/100 | M2/50 | M2/30 |
|---|---:|---:|---:|---:|---:|
| **5 characters a second**, of 12,800: 100 ms | 1,125 (8.8 %) | 982 (7.7 %) | 934 (7.3 %) | 945 (7.4 %) | 1,173 (9.2 %) |
| 150 ms | 509 (4.0 %) | 413 (3.2 %) | 402 (3.1 %) | 380 (3.0 %) | 477 (3.7 %) |
| 200 ms | 255 (2.0 %) | 208 (1.6 %) | 189 (1.5 %) | 159 (1.2 %) | 224 (1.8 %) |
| 500 ms | 16 | 22 | 19 | 16 | 30 |
| the longest of all | 946 ms | 1,036 | 1,464 | 1,112 | 1,191 |
| **full speed**, of 28,672: 100 ms | 64 % | 29 % | 27 % | 28 % | 39 % |
| 99th percentile | 1.2 s | 2.3 s | 1.3 s | 1.9 s | 4.1 s |
| the longest of all | 1.9 s | 5.5 s | 2.5 s | 5.2 s | 9.3 s |
| **Calc without a pause**: 99th percentile | 2.3 s | 11.0 s | 12.6 s | 10.8 s | 13.2 s |
| the longest of all | 3.7 s | 15.6 s | 15.9 s | 13.8 s | 16.0 s |

At 5 characters a second M2 has 1.1 ± 0.4 fewer keys over 100 ms in a run (of 8.8), M2/100 1.5 ± 0.4 and M2/50 1.4 ± 0.3. So there is a gain in the middle of the tail, and none at its end.

### The processor, and the rest

From 16 traced runs of each (offsets 0 to 15), which gave the same times as the untraced ones, to the digit. "Kernel" is interrupts and the kernel's own threads, not the calls of the programs.

| | 4BSD | M2 | M2/100 | M2/50 | M2/30 |
|---|---:|---:|---:|---:|---:|
| Everybody at rest: kernel | 8.4 % | 11.1 % | 11.4 % | 11.0 % | 11.1 % |
| 5 characters a second: kernel | 15.5 % | 18.5 % | 18.5 % | 18.3 % | 18.5 % |
| 5 characters a second: idle | 27.2 % | 24.3 % | 24.2 % | 24.5 % | 23.7 % |
| from power on to `login:` | 31.6 s | 32.3 s | | | |

M2 at 100 Hz takes 2.7 % of the processor at rest and 3 % in the budgeted case, as the port's session measured for other work (2 to 4.5 %). Free memory is the same (53.7 MB).

**`make smoke-cmmc`.** `smoke.py` passed on M2 each time. The term smoke (`tools/rig/term.py`) did not: with M2 it failed in 11 of 15 runs, with 4BSD in none of 15, the two taking turns on the same host ("The modem does not answer"). It is not the rounding of sleeps to 10 ms. The smoke first logs in on the second line to put its getty to sleep, while GUS starts at the console. From `login:` to the shell's prompt that takes 7 s on 4BSD (one run looked at) and 14 to 16 s on M2 (three), so the shell of the second line is still there when GUS opens it, and both read the modem's answers. So the smoke takes an order of events for granted that 4BSD keeps. But what breaks it is the same as below: one process computes, and the other hardly gets a turn.

### What explains it

What happened to the keys of Write at 5 characters a second (section 4's method, 1,600 keys of each):

| | 4BSD | M2 | M2/100 | M2/50 | M2/30 |
|---|---:|---:|---:|---:|---:|
| Nobody else ran | 50 %, mean 20 ms | 43 %, 21 | 45 %, 21 | 46 %, 21 | 43 %, 21 |
| Waited before Write began | 25 %, 37 ms | 26 %, 31 | 27 %, 29 | 26 %, 32 | 28 %, 27 |
| Interrupted after it began | 25 %, 93 ms | 31 %, 94 | 29 %, 85 | 28 %, 95 | 30 %, 95 |
| of these, a helper was the first to run | 55 % | 60 % | 60 % | 57 % | 55 % |
| others then ran for, mean | 46 ms | 41 | 37 | 41 | 41 |

**M2 does not take away the interruptions in the middle of a key**, which make the long keys; there are a few more, and each costs about the same. A key that waits before Write begins waits 5 to 10 ms less. That is all of the gain that the traces show, and with 16 runs the 13 ms themselves cannot be traced to one cause.

With a full processor the schedulers differ in kind. Keys during which Write was away from the processor for more than a second at a stretch, in the phase with Calc typing without a pause: **0 of 4,224 on 4BSD, 1,279 on M2**, 1,234 on M2/100, 1,071 on M2/50, 538 on M2/30. From the source (`sched_m2.c`; inferred, the priorities were not read out): a session that uses up its slice goes down one priority, one that sleeps goes up one, and a lower priority gets nothing as long as a higher one wants to run, until it has waited a second. Whoever falls behind and has work left stays behind; 4BSD lets the priority of a waiting session recover with time. That is also why a run is a matter of luck on M2 (the standard deviation of one run at full speed is 840 ms, on 4BSD 200), and why **shorter slices do not help**: the wait is not for the end of a slice but for a turn.

### Recommendation

**M2 is not worth asking the owner for.** The gain in the budgeted case is not proven as it comes, and is 13 ms of 146 with `maxts` at 100 or less. 4BSD meets the budget of 165 ms there already (145 ± 4). Against it stand the cells of Calc at twice the time, waits of 5 to 16 s under full load, 3 % of the processor, and a second login that takes twice as long. Of the settings `maxts=100` is the best and needs no change of the kernel; 50 is no better and 30 is worse.

What is open: whether the gain is M2's or the clock's (a 4BSD kernel at 100 Hz would tell), and the same measurement with four real lines, which the port's session advised to make first.

### Four real lines instead of the helpers: what it would take

Not built. Less than it seems: the rig fits `-duart2` already and opens its two lines, the guest has `/dev/ttyd2` and `/dev/ttyd3` without a getty, `g2shim.c` has room for them (`LINES` is the monitor's and four), and `g2as.c` can start a session on another terminal (its `TTY` argument). So no third card is needed for four users, only for a fifth line; then `LINES` in `g2shim.c` and `g2rig.py` and the count of lines in `Sim` must grow, and `Sim` must look for `DUART3`. What remains is in `g2users.py`: (1) `at_line()` for Plan and Notes starts `g2as ... /dev/ttyd2` from the console's shell, before the fourth user takes the console, in place of `at_pty()`; (2) what Plan's and Notes' users type, now a script that `g2pty.c` plays by the guest's clock, is sent by the rig as Write's is, with `typist` and the offset's shifts, in all phases from `go` to `go + 115` s and beyond, so `phase()` has to keep four lines going and not two; (3) their times are taken from the screen with `shown_after()`, which makes them comparable with Write's for the first time, and `verdict()`, `results()` and the processor table lose what they read from the helpers' logs; (4) `g2pty.c` goes. Most of the work is in (2). All figures change with it, as the helpers' tenth of the processor goes and the interrupts of two more lines come: the budget has to be looked at again, and the tables here cannot be compared with the new ones.

### How it was measured

In `docs/phase3/typing-position/`: `kern.py` runs the configurations (image and settings of each) with the gate's own rig, `kcmp.py` makes the tables, `lowts.py` the patched image, `ktrace.py` the shares of the processor and the fate of the keys from the traces of `sim-trace.diff` (applied to the simulator at 61afc25). Simulator for the other runs: a copy of the build of 2027-01-02 03:58. The runs and images were under `build/w`, which is not kept.

    K=docs/phase3/typing-position
    python3 $K/lowts.py m2.bin m2p.bin
    python3 $K/kern.py build/w std=std.bin,m2=m2.bin,m100=m2.bin:kern.sched.maxts=100,p50=m2p.bin:kern.sched.maxts=50,p30=m2p.bin:kern.sched.mints=10:kern.sched.maxts=30 --runs 128
    python3 $K/kcmp.py build/w std,m2,m100,p50,p30
