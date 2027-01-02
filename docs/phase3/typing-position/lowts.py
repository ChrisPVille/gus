#!/usr/bin/env python3
"""lowts.py IMAGE OUT -- a private copy of the M2 kernel's MRAM image that takes short slices.

sysctl_sched_maxts() of sys/kern/sched_m2.c refuses `newsize < 10` ticks: 100 ms at 100 Hz. In
the copy the least is 2 ticks (one byte of the program). The sums of the boot image are made
again as the simulator's examples/common/blseal.py does, the kernel's as mkmram.py does.
For measuring only."""
import struct, sys

FROM = bytes.fromhex("7209b2806c76b5c06d72")      # moveq #9,d1; cmp.l d0,d1; bge; cmpa.l d0,a2; blt


def fletcher(data):
    a = b = 0
    for (w,) in struct.iter_unpack(">H", data):
        a = (a + w) % 65535
        b = (b + a) % 65535
    return b << 16 | a


d = bytearray(open(sys.argv[1], "rb").read())
at, size = struct.unpack_from(">II", d, 0x2C)
body, head = struct.unpack_from(">II", d, 0x1F8)
assert d[0x1F0:0x1F4] == b"CMMC" and body == fletcher(d[at:at + size]) and head == fletcher(d[:0x1FC])
assert d.count(FROM) == 1
p = d.find(FROM) + 1
assert d[p] == 9 and p % 4 == 3         # the last byte of a longword
d[p] = 1
# The boot loader's own check: the 32-bit sum of the kernel's longwords.
n = d.find(b"NBMR", 0, 0x200)
k = struct.unpack_from(">I", d, n + 24)[0]
struct.pack_into(">I", d, n + 24, k - 8)
struct.pack_into(">I", d, 0x1F8, fletcher(d[at:at + size]))
struct.pack_into(">I", d, 0x1FC, fletcher(d[:0x1FC]))
open(sys.argv[2], "wb").write(d)
