# GUS coding rules

Every source file in `src/` (except `src/os/os_*.c`) compiles unchanged for
three targets: the build host (Linux, 64-bit, tests and sanitizers), the
CMMC-68 (NetBSD, 68010, 32-bit int, big-endian) and DOS (Open Watcom 16-bit,
8086 real mode, large model, 16-bit int, little-endian). These rules are what
keeps that true. `make check` builds and tests all three; run it before
calling anything done.

## Language

- ISO C89. No `//` comments, no declarations after statements, no VLAs, no
  `long long`, no `inline`, no designated initialisers, no compound literals.
- Include `gus.h` first. Use its types: `u8 i8 u16 i16 u32 i32`. Plain `int`
  is **16 bits on DOS**: never store a document position, file size, byte
  count above 32767, or a time in an `int`. Positions and sizes are `u32`;
  counts known to be < 32768 may be `u16`/`int`.
- `size_t` is 16 bits on DOS. No single object, array or allocation is larger
  than 32 KB (design rule 4). Bigger data lives in `gusmem` blocks.
- Integer constants above 32767 need an `L`/`UL` suffix. Shifts: cast to
  `u32` before shifting by 16 or more, or shifting a value that may exceed
  16 bits (`(u32)x << 16`).
- `char` signedness differs: use `u8` for bytes of text, and cast before
  indexing tables or comparing with values >= 128.
- No floating point outside `src/form/` (design rule 13). Layout uses
  integers in thousandths of a point.
- No byte-order or alignment assumptions; never overlay a struct on a buffer
  (rule 7). Serialise with `gus_put16/32`, `gus_vput` etc. from `guscore.h`.
- No recursion without a stated bound. GUS.EXE has 6,144 bytes of stack and no check
  (deepest measured: 3,792; the unit tests have as much, and a check): automatic arrays of at
  most 300 bytes, 1,000 in a function;
  a mem block instead in a recursive function or on a chain deeper than 4 KB.
- No static constructors, no work before `main`; a module allocates on first
  use (rule 14). Large constant tables are `static const` (they go to the
  code segment on DOS).
- Global mutable static data should be small: on DOS it is always in memory, also that of an
  overlaid module. A buffer that only a dialog or a file needs comes from gusmem while it is used
  (`app_kept()` for what a dialog remembers), with the usual message if there is none. What a key, a
  repaint or the idle time needs stays static, and so does what saving needs.
  All statics smaller than 64 bytes plus the stack share one 64 KB segment there.
- String literals: keep diagnostics short. User-visible text of the TUI
  lives in resource files, not in literals.

## Libraries

- Only `gusos` may include operating-system headers or use `#ifdef` on the
  platform (`GUS_UNIX`, `GUS_DOS`). Everything else calls `gusos`.
- From libc, shared code may use only: `string.h` (`memcpy memmove memset
  memcmp strlen strcmp strncmp strchr strrchr`), `stddef.h`, `limits.h`,
  `stdarg.h`. No `stdio.h`, no `malloc`, no `printf` family, no `time.h`,
  no `ctype.h` (locale tables) in shared code: use `guscore.h`
  (`gus_fmt`, `gus_isalpha` ...) and `gusmem.h`. Tests may use `stdio.h`.
- Functions return `int` status: `GE_OK` (0) or a negative `GE_*` code, unless
  documented otherwise. Check every status.
- Names: public functions `lib_verb_noun` in lower case with the library
  prefix (`os_`, `mem_`, `tx_`, `doc_`, `tui_`, `scr_`, `pr_`, `fm_`), types
  in `CamelCase`, macros and enum constants in `UPPER_CASE` with the prefix.
  File-local functions and data are `static`.

## Performance rules that are easy to break

- Nothing on the keystroke path may scale with document size, allocate from
  the OS, or copy the document (rule 6). The L1 budget is 200,000 cycles on a
  68010: roughly 10,000 simple C statements. A `memmove` costs 8-22 cycles
  per byte; a 32-bit multiply or divide is a library call on both targets
  (avoid them in inner loops; prefer shifts and 16-bit maths).
- Long work runs in slices of at most 20 ms that return to the event loop
  (rule 8).

## Tests

- Every library has unit tests in `tests/unit/t_<lib>*.c` using
  `tests/unit/gtest.h`. They must pass on all three targets (they run under
  the DOS emulator and inside NetBSD on the CMMC-68 emulator), so a test must
  not need more than ~200 KB of heap or more than a few seconds of 8 MHz CPU
  unless guarded with `#ifdef GT_HOST_ONLY_BIG`.
- Screen behaviour is tested with golden screens on the virtual terminal
  (`tests/screens/`).
- Tests, rigs and tools write nothing outside `build/` and `dist/`: a test into its current
  directory, which the rig makes; a rig or a make target into the build directory it is given
  (`docs/BUILD.md`, "Where things go"). Tests are run through the rigs
  (`tools/rig/`, or `make test` and the like) from the root of the repository, never directly.
- A bug fix comes with a test that fails without it.

## Layout

```
src/include/gus.h     types, error codes
src/core/             guscore: varints, CRC, formatting, dates, strings
src/os/               gusos: os_unix.c, os_dos.c
src/mem/              gusmem
src/io/ text/ doc/ tui/ edit/ print/ form/ rec/ ...     libraries (docs/architecture.md has all)
src/link/             the wire protocol of the workgroup server
src/gusd/             the workgroup server, a program of its own
src/desk/ write/ ...  modules
src/main/             gus main program, module table
src/res/              resources, help, templates, dictionaries (docs/formats/grc.md)
tests/unit/           unit tests (all targets)
tests/screens/        golden screens
tests/link/           gusd with scripted clients, and two sessions on one document
tests/gate/           the gates
tests/bench/          cycle-count scenarios for the CMMC-68 emulator
tools/                host tools: rig runners, resource compiler, generators
tools/mk/             parts of the Makefile, what is overlaid on DOS, link files
samples/              sample documents (make samples)
docs/                 README.md says what is where
```
