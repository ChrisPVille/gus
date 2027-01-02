# Building, running and testing GUS

One Makefile builds GUS for three systems. Everything it makes lies below
`build/`, or where `B=` says; only the files of a release go to `dist/`. The commands for the host were tried with an empty
build directory on 2026-12-30, on the machine described under [Versions](#versions).

| Target | Command | Makes | Needs |
|---|---|---|---|
| this machine, for tests | `make host` | `build/host/gus` | gcc, make, Python 3 |
| this machine, for use | `make release-host` | `build/release/gus` | the same |
| NetBSD on the CMMC-68 | `make cmmc` | `build/cmmc/gus` | the NetBSD port, built |
| DOS | `make dos` | `build/dos/gus.exe` | Open Watcom in `.tools/ow` |

Add `-j8` or so. `host` takes 5 s with 16 jobs, about a minute with one.

## Where things go

Nothing is written beside the sources: a build, a test or a rig writes into its build
directory, and `make dist` into `dist/`. Git ignores both. There is one
directory for each build, `make B=build/<name> ...`; without `B=` it is `build/` itself.

| In the build directory | What |
|---|---|
| `gen/`, `gendos/`, `kit/` | compiled resources, help and dictionaries: all targets, DOS, tests of the kit |
| `host/`, `cmmc/`, `dos/` | objects, programs and tests of a target; `run/` or `stage/` in it is where its tests ran. The messages of Open Watcom (`.err`) lie beside the objects |
| `release/` | the program for use on this machine (`make release-host`) |
| `link/` | `make test-link`: the stores, and what every program wrote |
| `smoke/` | the sessions of `make smoke`, `smoke-dos` and `smoke-cmmc` |
| `gate/`, `gate2/` | gates G1 and G2 |
| `print-*/`, `dict-test/`, `grc-test/`, `shots/`, `samples/` | the other checks, and work on pictures and samples |
| `pkg/` | packaging: what `make dist` and `make install` put together, and `check/`, where `make dist-check` unpacks |
| `log/` | logs of the rigs; put the output of your own runs here, too |
| `tmp/` | temporary files (`TMPDIR` of all that make runs) |

`dist/<version>/` has the archives, the images of the floppies and `SHA256SUMS`. `make dist`
empties the directory of its version first, whatever is in it, and leaves those of other
versions alone: for a trial add `DIST=build/<name>/dist`.
`make clean` removes the build directory, never `dist/`.

Exceptions: `make samples` and `make shots` renew `samples/`, `docs/images/screens/` and
`docs/SCREENS.md`, which are in git; `make shots` uses `/tmp/tester` as the home directory while
it runs, because the pictures show that path; the first `make dos` makes `.tools/ow-gus/`.

## With only this repository

`make host`, `make release-host` and `make test` work with gcc, GNU make and Python (only its
standard library). `make cmmc` and `make dos`, and all that builds on them (`check`, `smoke-dos`,
`smoke-cmmc`, the gates, `dist`), stop at once with "No such file": what
they need is not in this repository and there is no script that fetches it.

## What the other targets need

**CMMC-68.** Two repositories beside this one:

    gus/              this one
    cmmc-68-netbsd/   the NetBSD port: compiler, libraries, image of the system
    cmmc-68/          the hardware, with the emulator

Build the port as its `BUILDING.md` says: the tools, the distribution, a kernel and the
MRAM image (`obj/image/cmmc68-mram.bin`). Then the emulator:

    cd ../cmmc-68/emu/cmmc-68 && make       # makes build/sim

**DOS.** Open Watcom 2.0 for Linux, unpacked in `.tools/ow` so that
`.tools/ow/binl64/wcc` exists. To run and test: `emu2`, an emulator for DOS programs, from
<https://github.com/dmsc/emu2>, built in `.tools/emu2` (`make` there). `.tools/` is not in
git. The copy of Open Watcom used here is an official release of the project,
<https://github.com/open-watcom/open-watcom-v2>, Releases (the build named under
[Versions](#versions)). It is a tool for building; no archive of GUS contains it, only the
parts of its runtime library that are linked into GUS.EXE (`docs/LICENSES.md`).

GUS.EXE is linked with a corrected copy of the linker. The official `wlink` refuses more
than about 2,300 functions with an overlay vector ("long vector ... is out of range",
E2025) for a limit that an 8086 does not have; GUS has more. `tools/wlinkfix.py` copies
`wlink` to `.tools/ow-gus/wlink` on the first `make dos`, compares it byte for byte (SHA-256)
with the release named below, and takes out the two bytes of that check. It also takes out four
bytes that, now and then, write a wrong byte into the code of an overlay (the head of
`tools/wlinkfix.py` says how). `tools/ovlcheck.py` compares the code in every GUS.EXE, and in
the files of `make dist`, with the objects; a byte that differs fails the build. The official files are only read. With another release it stops and says what to do; `WLINK` names a linker to
use instead.

**Other places.** Put them into a file `local.mk` (not in git), or into the environment:

    WATCOM = /opt/watcom
    EMU2 = /usr/local/bin/emu2
    NBTOOLS = /src/netbsd/tools/bin
    NBDEST = /src/netbsd/obj/destdir.cmmc68
    NBIMAGE = /src/netbsd/obj/image/cmmc68-mram.bin
    SIM = /src/cmmc-68/emu/cmmc-68/build/sim

**Also used:** Ghostscript, qpdf and poppler for `make test-print` and the gates;
`rsvg-convert` for `make shots`.

### Versions

What was in use here; others may do as well.

| | |
|---|---|
| System | Linux 7.3.4, x86_64, 32 threads |
| gcc, make, Python, git | 16.2.1, 4.4.1, 3.12.10 and 3.14.10, 2.56.1 |
| Cross compiler | GCC 14.4.0 (NetBSD nb4 20260926), binutils 2.46.0 |
| NetBSD | 11.99.11, `cmmc-68-netbsd` at df2ec81, `cmmc-68` at cc737bd |
| Open Watcom | 2.0 beta, Dec 28 2026 |
| emu2 | commit 9d8698d |
| Ghostscript, qpdf | 10.08.0, 12.4.2 |

## Running it

**On this machine.** `build/host/gus` is a wrapper: it keeps settings and documents in
`build/host/home`, away from your own. It has checks that make it slower.
`build/release/gus` is the plain program and uses `~/.gus` and `~/gus`. It looks
for help and dictionary in `/usr/share/gus`:

    GUSLIB=$PWD/build/gen build/release/gus samples/report.gw

**DOS.** `GUS.EXE`, `GUS.HLP` and `ENGLISH.GSD` go into one directory of a hard disk;
the program makes `GUSCFG` and `GUSDATA` there. The DOS edition has a help file of its own,
`build/gendos/gus.hlp`, without what is not in it (`tools/mk/full.mk`, `src/res/full.lst`); the
dictionary is `build/gen/english.gsd`. Under emu2, with that directory as drive C:

    mkdir -p build/try && cp build/dos/gus.exe build/gendos/gus.hlp build/gen/english.gsd build/try
    cd build/try && EMU2_DRIVE_C=$PWD EMU2_DEFAULT_DRIVE=C ../../.tools/emu2/emu2 gus.exe

In DOSBox, `mount c` that directory and run `gus` in it. Neither DOSBox nor a
real DOS has been tried.

**Installing.** `make install` puts the program for this machine with its links, help,
dictionary and samples below `/usr/local`; `PREFIX=` and `DESTDIR=` change that, and
`make uninstall` with the same values removes it. For the root of a CMMC-68 disk:

    make install TARGET=cmmc DESTDIR=/path/of/the/root

`make dist` also makes the floppies for DOS, `dist/V/gus-V-dos-144-diskN.img` for
1.44 MB (two disks) and `...-720-diskN.img` for 720 KB (three). Both sets hold the same packed files
on as many disks as these need; `INSTALL.LST` on the first disk is the list that INSTALL.EXE goes
by. `make dist` prints the number of disks and what is free on each. `python3
tools/release/distcheck.py --version V --dist dist/V --only floppy build` installs from both under emu2. On a PC
insert disk 1 and type `A:` and `INSTALL`. `INSTALL /F` makes the floppies that Write runs from, in one drive one after
the other, or with `/F:A:,B:` in two: disk 1 has GUS.EXE, MORE.OVL and WRITE.BAT, disk 2 GUS.HLP and ENGLISH.GSD. If all of it
fits on one disk again it makes one. On a disk of 720 KB GUS.EXE does not fit, and INSTALL says so before it writes anything.
In an emulator whose drives are directories `/S:1440` or `/S:720` says how large the new floppies are.

**CMMC-68.** Without that, copy `build/cmmc/gus` to `/usr/bin/gus` of the machine, and
`gus.hlp` and `english.gsd` from `build/gen` to `/usr/share/gus`. For the emulator, make a disk image of a directory
and attach it as a SCSI disk:

    mkdir -p build/disk && cp build/cmmc/gus build/gen/gus.hlp build/gen/english.gsd build/disk
    ../cmmc-68-netbsd/tools/bin/nbmakefs -t ffs -B be -s 16m build/disk.img build/disk
    ../cmmc-68/emu/cmmc-68/build/sim -log none -scsi0 build/disk.img -fpu 68881 \
        ../cmmc-68-netbsd/obj/image/cmmc68-mram.bin

The emulator prints the name of a pty, `DUART Channel A PTY`. Open it with a terminal
program (`screen /dev/pts/N`), log in as root with the password root, then:

    mount /dev/sd0c /mnt
    GUSLIB=/mnt /mnt/gus

`-fpu none` leaves the FPU card out, `-realtime` slows the emulator to 8 MHz.
Without it the machine is faster than the real one.

## Testing

| Command | What | Time |
|---|---|---:|
| `make test` | unit tests on this machine, and `test-link` | 100 s with 32 processors, 14 min one after the other |
| `make test-link` | the workgroup server `gusd` and its clients, `tests/link`: 125 legs, each with a store and a clock of its own, among them stops, crashes, power cuts and a full disk; `ARGS="fuzz links"` only those whose names begin so, `-v` what gusd logs, `VT=0` in real time | 80 s |
| `make test-link-cmmc` | `gusd` and two clients in NetBSD, one session of each type and one with a crash, what a batch costs the server, and how long it loads a document after 100 and 1,000 batches | 4 min |
| `make smoke-link` | two sessions of GUS at terminals and `gusd`: they write in one text, see each other's cursors, lose the link and get it back, `gusd` is stopped, killed or set back, a session is killed with work that was not sent; `GOLD=1` writes the golden screens anew | 15 s |
| `make smoke-link-cmmc` | `gusd` and two sessions in NetBSD in the emulator, and how long a key takes | 6 s |
| `make test-dos` | the same under emu2 | 50 s |
| `make test-cmmc` | the same in NetBSD in the emulator | 90 s |
| `make test-cmmc-nofpu` | what calculates, without the FPU card | 23 s |
| `make check` | all four | the sum |
| `make fuzz` | random sessions of several people on one document, on the host: 200,000 of each type, or `FUZZ=30m` for half an hour; `SEED=`, `TYPES="write records calc"`, `LONG=1` without the sanitizers | as you ask |
| `make xf-hand` | writes the recorded sessions that are written by hand anew (`tests/data/xf`, from `tests/unit/xfhand.h`); `NAMES="cell-cell saved"` only these | 3 s |
| `make xf-record RUN="write 8812 3 60" NAME=fuzz-x FOR="what it shows"` | writes down one random session of `t_xffuzz`; `t_xfconf` plays all of them on each target | 1 s |
| `make smoke` | the real program at a terminal, with scripted keys | 15 s |
| `make smoke-dos` | the same with GUS.EXE, and `room-dos` | 3 s |
| `make room-dos` | the memory budget of GUS-Lite: at least 264 KB free in emu2 with an empty document in Write. Then Write, Calc, Cards, Notes and a search, all open, with 130 KB taken by others | 1 s |
| `make smoke-cmmc` | the same in NetBSD | 30 s |
| `make test-print` | PostScript and PDF, checked by other programs | 6 s |
| `make gate-g1` | a 20-page report on all three, and the budgets for speed | 3 s |
| `make gate-g2` | a week of work and 15 vignettes on all three, four users on one CMMC-68 (16 runs), power cuts; `G2_JOBS` legs at a time | 120 s with 16 |
| `make gate-users` | only the four users, 32 runs | 80 s with 16 |

Measured on 32 processors, with everything built.

On this machine and for DOS the smoke tests and gate G2 have the program's clock in their hand
(`tools/rig/vpty.py`, `tests/gate/g2shim.c`): while it waits for a key or a timer its time jumps, so
a pause costs nothing. `VT=0` in the environment runs them in real time, for when a failure may come
from that.

In `make smoke-dos` and `make room-dos` that clock stands while GUS.EXE computes, too, and each
session begins at a fixed time of 15 June 2026. So the loads of overlays are the same in
every run. `STEADY=0` in the environment gives the program the time of this host: then a few ms decide
whether the work of a tick comes before a key or after it, and a session differs by some 5 loads, rarely 15.

The unit tests run several at a time, each in a directory of its own. Environment variables, or
`make HOST_JOBS=4 test`, set how many:

| Variable | For | Without it |
|---|---|---|
| `HOST_JOBS` | `make test` | the number of processors; 1 runs one after the other |
| `DOS_JOBS` | `make test-dos` | three quarters of the processors |
| `CMMC_JOBS` | `make test-cmmc` | half the processors; never more than 8 emulators |

What the tests say comes in the same order with any number. Two runs of `make test` in one build
directory wait for each other, test by test. One test alone:

    make build/host/tests/t_wr && tools/rig/hostrun.sh build/host t_wr

`make smoke-dos` counts the loads of overlays: 148 to write, find, print and leave, of at most 150.
The resident size that `make dos` prints is for information, with a warning when it has grown much; what
must hold is the budget that `make room-dos` checks ([decisions](phase0/decisions.md), "The memory budget on DOS").

Tests and the wrapper never touch `~/.gus` or `~/gus`. `docs/RELEASE.md` tells how
the archives of a release are made (`make dist`, `make dist-check`), and the samples and pictures.

### Four users typing

`make gate-g2` and `make gate-users` run four users on one simulated CMMC-68 many times, each run on a
machine of its own. The budget is 165 ms at the 95th percentile with all four typing 5 characters a second in
Write. What counts is the mean of the runs and its standard error, taken between the runs:

| Mean | The gate |
|---|---|
| over the budget by more than twice the error | fails |
| within twice the error of the budget, over or under | passes with a note |
| under it by more | passes |

The figures at full speed have no budget; they are printed the same way. 16 runs have an error of about 9 ms
and 32 of about 7; 32 in the whole gate would take it to 2.6 minutes. `ARGS="--runs 64"` takes another number, `ARGS="--seed 2"`
other typists. The same seed gives the same figures, to the digit, however busy the host is.

Whether a change makes typing slower is not for the gate to say. Keep a build of before and compare:

    make B=build/before host cmmc           # before the change
    make cmp-users BEFORE=build/before      # after it

That is `tests/gate/g2cmp.py`. It makes 128 runs of each (`ARGS="--runs 64"` for another number), 16 at a time, in about 10 minutes, and prints for each phase the
difference of the median and the 95th percentile with its standard error. Below two errors it says nothing; between two and
three repeat it with `ARGS="--seed 2"`, for one of 20 figures is that far off by chance. `ARGS=--show` prints the last table again.

## When it fails

- **`m68010--netbsdelf-gcc: No such file`**, **`wcc: No such file`:** the tools for that
  target are missing or elsewhere, see above.
- **Warnings of the cross linker about `putenv`:** expected.
- **A golden screen differs (`tests/screens`):** the output shows what was wanted and what came.
- **A test with a time limit fails once and passes alone:** the machine was too busy. `t_tui_loop`
  on DOS is known for it (`docs/TODO.md`); `t_notes` has failed once here with its dates in another order.
- **The emulator does not reach `login:`:** the image is missing or was built halfway.
  Build it again in `cmmc-68-netbsd`.
- **No help, no spelling marks:** `gus.hlp` and `english.gsd` are not found; set `GUSLIB`
  (on DOS they lie beside GUS.EXE).
- **Strange errors after switching branches:** `make clean`, or another directory with `B=`.
