# Reference profiles (D0.1)

## CMMC-68 at 8 MHz

Adopted from the port's performance suite (`sys/arch/cmmc68/test/
PERFORMANCE.md`, baseline of 2026-12-17 and later history), measured in the
cycle-counting emulator with no memory wait states. Real hardware adds wait
states; the gate criterion allows 20%.

| Cost | Cycles | ms |
|---|---:|---:|
| Null system call (`getpid`) | 2,803 | 0.35 |
| Clock interrupt, 50 Hz (12% of the CPU at baseline, ~12K since) | 18,819 | 2.4 |
| Zero-fill page fault | 71,875 | 9.0 |
| Copy-on-write fault | ~87,000 | 10.9 |
| Pipe round trip (two context switches) | 99,421 | 12.4 |
| `pread` of 4 KB from the file cache | 85,660 | 10.7 |
| fork + exit + wait, 6 KB program | 604,745 | 76 |
| fork + exec + exit + wait, 6 KB program | 1,219,310 | 152 |
| exec of a crunched program from the shell | 4,624,000 | 578 |
| copyin/copyout per byte | 7.5 | |
| Memory copy per byte (user, by the port's estimate) | 7.5 - 22 | |
| Double add / multiply / divide, software | 1,486 / 5,621 / 4,539 | |
| Double multiply on the MC68882 (libfp882) | 476 | |
| libm `sin`, software / on the card | 94,782 / 270-500 | |

Derived limits used by the classes: L1 = 200,000 cycles (25 ms): at most
~70 system calls or 2 page faults; L2 = 2.4 million cycles.

Serial output: 38,400 baud = 3,840 bytes/s, so a byte costs 2,083 cycles of
wall time; 16 bytes take 4.2 ms and a full 80x24 repaint (1,920 bytes plus
positioning) 0.5 s. 19,200 baud doubles those.

How GUS measures: `tests/bench` programs run inside NetBSD in the emulator
(`tools/rig/simrun.py`) and time scenarios with `clock_gettime()` on the
PI/T timecounter (one count = 32 CPU cycles), with page faults and system
calls from `getrusage()`; they report cycles per interaction with the clock
interrupt's share included, as a user experiences it.

## Reference 8088 PC (4.77 MHz, 640 KB)

Working figures for an IBM PC/XT class machine, from published timings; the
DOS rig (the `emu2` 8086 emulator) checks function and memory fit, not
speed. A cycle-exact PC emulator run is an open item for the G1 gate.

| Cost | Figure |
|---|---|
| Instruction rate | ~0.3 MIPS; a register add is 3 cycles, a memory add ~20, a far call + return ~60 |
| 16-bit multiply / divide | 118-133 / 144-162 cycles |
| 32-bit multiply (library call) | ~400-600 cycles |
| Block move (`REP MOVSB`) | 17 cycles per byte: ~280 KB/s |
| Block move by words (`REP MOVSW`) | ~12.5 cycles per byte: ~380 KB/s |
| Video memory write | one `MOVSW` per cell: 80x25 in ~25 ms (CGA snow-free: retrace-bound, ~4x slower) |
| BIOS keyboard poll (INT 16h) | ~1,000 cycles |
| Floppy (360/720 KB) | 15-25 KB/s sequential, seek 100-200 ms |
| XT hard disk (MFM) | 80-150 KB/s, seek 65-85 ms |
| DOS file call overhead (INT 21h) | ~2,000-5,000 cycles |
| Timer tick | 18.2 Hz (55 ms) |
| 8087 double multiply / software emulation | ~140 cycles / ~2,000 cycles |

Consequences: an 8088 executes about one third of the instructions per
second of the 8 MHz 68010 and each does less; the L1 budget on the PC is
therefore stated as "no perceptible lag at 10 characters a second" (100 ms),
with the same structural rules (nothing on the keystroke path scales with
the document). Memory, not time, is the binding constraint: see the budget
book.
