# Working notes for implementers (human or agent)

GUS is a TUI office and groupware suite in portable C89 for three targets:
the Linux build host (tests, sanitizers), NetBSD on the CMMC-68 (a 68010 at
8 MHz; big-endian, 32-bit int) and 16-bit real-mode DOS (Open Watcom, large
model, 8086; 16-bit int). `docs/spec.md` is the product specification. The
architect owns the public headers ("contracts") in `src/*/gus*.h`; you
implement them.

## Before you write code

1. Read `docs/CODING.md` completely. Its rules are binding and most of them
   exist because of the DOS target (16-bit `int`, 16-bit `size_t`, 6 KB
   stack, 64 KB segments) or the 68010 (alignment, speed).
2. Read the contract header(s) named in your brief and the headers of the
   layers you call: `src/include/gus.h`, `src/core/guscore.h`,
   `src/os/gusos.h`, `src/mem/gusmem.h`, `src/io/gusio.h`.
3. Implement the contract exactly as documented. Do not change a public
   header's existing declarations. If something in it is impossible,
   contradictory or clearly a mistake, choose the most sensible reading,
   implement that, add a `/* CONTRACT NOTE: ... */` comment at the spot in
   your .c file, and list it in your final report. You may ADD private
   headers (`src/<lib>/<lib>_int.h`) and, when your brief says so, new
   public declarations.

## Building and testing

- `make test` host unit tests (gcc, ASan + UBSan, `-Werror`, strict C89).
- `make test-dos` the same tests built with Open Watcom, run under the emu2
  8086/DOS emulator. `make test-cmmc` the same tests inside NetBSD on the
  CMMC-68 emulator (takes seconds). `make check` = all three.
- **Host first.** Build and test on the host while you work; the other two
  targets run when a piece is complete.
- **Several implementers work at the same time, each in a git worktree of his
  own.** Commit there, on your own branch; the architect merges. Pass
  your own build directory all the same: `make B=build/<yourname> test` (and
  `test-dos`, `test-cmmc`, `check`). Edit only what your brief gives you.
  The stash of git is shared by all worktrees: make a commit instead.
- In a worktree deep in the tree four tests of Desk (`t_desk_files`, `t_desk_pane`,
  `t_desk_tty`, `t_lin_desk`) can fail, because its path is too long for their screens.
- **Write nothing outside `build/` and `dist/`**, and in `build/` only below your own
  directory (`docs/BUILD.md`, "Where things go"). `dist/` has the files of releases: for a
  trial of `make dist` add `DIST=build/<you>/dist`. Run tests through the rigs, from the root of
  the repository: a test writes into its current directory, and one that was started
  directly left 55 files in the root. `git status --short --ignored` shows what is left.
- One test: `make B=build/<you> build/<you>/host/tests/t_foo &&
  tools/rig/hostrun.sh build/<you>/host t_foo`. Tests run in a scratch
  current directory (`build/<you>/host/run/t_foo`) and may create files there.
- **Never run a test or a benchmark of the host build directly**: it would
  read and write the settings and documents of the user whose machine this is
  (`~/.gus`, `~/gus`). Run manual trials through the wrapper, which sets HOME,
  TMPDIR and GUSLIB to directories below the build directory:
  `tools/rig/hostrun.sh --try build/<you>/host gus plan --import ics < x.ics`.
  `build/<you>/host/gus` is a wrapper, too (`tools/rig/gus.sh`): unless HOME is
  below the build directory or /tmp it takes `build/<you>/host/home`. The
  program itself, `host/bin/gus`, goes by HOME as an installed one does; only a
  debugger needs it.
  All rigs (hostrun, smoke, gate-g1, test-print) do the same; a new one has to.
  Do not look into the real `~/.gus` and `~/gus`, either.
- Test programs use `tests/unit/gtest.h`; one program per `t_*.c` file,
  picked up automatically. A test must pass on all three targets: keep heap
  use under ~200 KB (DOS has ~500 KB free in total) and CPU time modest (the
  68010 emulation runs roughly at real speed: a test that needs a minute of
  8 MHz CPU is too slow; scale iteration counts down with
  `#ifdef GUS_HOST` giving the host the big numbers).
- Tests call `os_init(argc, argv)` first and `mem_init(...)` if they use
  gusmem (e.g. `mem_init(160000UL, 60000UL, 0)`).
- Host-only helpers may be Python 3 (stdlib only) under `tools/`.

## Things that bite on DOS (Open Watcom 16-bit)

- `int` and `unsigned` are 16 bits; `long` is 32. `sizeof` yields 16-bit.
  `a * b` of two `u16` values is computed in 16 bits: cast one side to
  `u32` first. `1 << 16` is 0. Array indexes and loop counters over more
  than 32767 items need `u16`/`u32`.
- Pointers are far (segment:offset). Never compare or subtract pointers
  into different blocks; pointer arithmetic wraps within 64 KB.
- Library code is compiled with warnings as errors (`-wx -we`). Typical
  complaints: unused variables, `if (x = y)`, unreferenced statics, missing
  prototypes, comparing signed with unsigned.
- Stack is 6 KB: no large automatic arrays (limits in `docs/CODING.md`), no deep
  recursion. Put scratch buffers in gusmem blocks.
- String literals and `static const` data go to code segments (`-zc`),
  other statics over 64 bytes to far data: total size is fine, but each
  single object must stay well under 32 KB.
- The emu2 emulator is headless: text output via DOS/BIOS works, there is
  no real video hardware timing.

## The DOS budget

With an empty document open in Write, 264 KB must be free in emu2. `make room-dos`, a part of
`make smoke-dos`, checks it. The sentence behind it is in `docs/phase0/decisions.md` ("The memory
budget on DOS"), where the memory goes in `docs/phase3/dosmem.md`, and how overlays work in
`docs/phase0/dosfit.md`. The resident size that `make dos` prints is for information.

- Static data, string literals of code and `static const` tables are resident
  even if the file is overlaid: texts go to `src/res/`, buffers to gusmem.
- A new file needs a place in `tools/mk/ovl.mk`; `make dos` warns, `make dist` fails.
  Functions that run for a key, in idle time or on the tick go into
  `tools/mk/ovl.hot`. A key must load no section: `make smoke-dos` counts.
- What the catalogue marks "Full" is not built for DOS: list the file in
  `tools/mk/full.mk`, its commands and help topics in `src/res/full.lst`, and put
  what uses it in shared files in `#ifdef GUS_FULL`. The link names each use that is left.

## Things that bite on the 68010

- Big-endian; words and longs must be at even addresses (never cast an odd
  `u8 *` to `u16 *`; use `gus_get16` etc.).
- 32-bit multiply and divide are library calls (slow): avoid them in inner
  loops; prefer shifts, 16-bit maths and running sums.
- No FPU by default: no floating point at all outside `src/form/`.

## Documents

`docs/README.md` lists them, one line for each. What you build is described where its
design is: replace what the design said, rather than adding a note below it. A new document
gets its line in the list. `python3 tools/doccheck.py` finds dead links; `make dist-check` shows them.

## Style

Short functions, `static` for everything private, a comment per function
saying what it does (not how), no dead code, no speculative generality.
Error paths must leave data structures valid. Every status is checked.

## Final report

End with a report of at most ~400 words: what exists now (files, test
counts per target), contract notes or deviations, anything left undone or
known to be weak, and facts the layers above will need (performance
characteristics measured, limits, gotchas). Do not paste code.

## Scratch files

Keep temporary files in a private subdirectory named after your build
directory (`build/<yourname>/tmp/`), never in a shared temp directory.
