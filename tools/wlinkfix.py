#!/usr/bin/env python3
"""wlinkfix.py OFFICIAL OUT -- the linker of GUS.EXE (DR-20, docs/BUILD.md).

Writes a corrected copy of Open Watcom's wlink to OUT. OFFICIAL is only read.

The linker gives an overlaid function that is called from outside of its
section a vector: ten resident bytes with a near call to the overlay manager.
wlink refuses a vector that is more than 32,767 bytes away from the manager
(E2025). That is not needed on an 8086: the address of a near call wraps within
its segment of 64 KB, so that each place in it reaches each other one. The copy
is without this check. If the vectors do not fit into the 64 KB, wlink still says
so (E2083).

It also makes a near call of a far call within a section, which leaves a byte
free. If the last one that it changed was five bytes before, it makes a prefix
(36h) of the NOP between them; but it only compares offsets, and the last one may
have been in the section before. Then the byte is not a NOP but code, and GUS.EXE
has a wrong instruction there. The copy leaves the NOP as it is.
"""
import hashlib, os, sys

# The linker this is known to work for: "Open Watcom Linker Version 2.0 beta
# Dec 28 2026 07:25:17 (64-bit)", binl64/wlink.
SIZE = 1679679
SHA256 = "8b186d978b8a1833651cd5658994f3d6a5e3edcad63e9ede843fec6ed8700d38"
PATCHES = (                     # place, old bytes, new bytes
    # In OvlEmitVectors; ebp is the distance + 32,768.
    (0x320AD, "81fdffff0000 779e",      # cmp ebp, 0FFFFh; ja (message E2025)
              "81fdffff0000 9090"),     # cmp ebp, 0FFFFh; nop; nop
    # Where far calls are changed; rax is the place after the opcode.
    (0x285E5, "c640fe36 ebc5",         # mov byte [rax-2], 36h; jmp
              "90909090 ebc5"))         # four nops; jmp

UNKNOWN = """\
wlinkfix: %s is not the linker this correction was made for:
  %s
Do one of these:
- Use the tested release of Open Watcom (docs/BUILD.md, Versions) and set WATCOM
  to it, in the environment or in local.mk.
- Build wlink from the source of your release without the check that prints
  "vector ... is out of range" (E2025): in the function LongVectors, in
  bld/wl/c/ovlsupp.c, line 571. Set WLINK to it.
- A linker that has no such check, or a GUS.EXE with fewer than about 2,300
  vectors, needs no correction for E2025. It still can spoil a byte of code (see
  the head of tools/wlinkfix.py), unless "option nofarcalls" is in
  tools/mk/dos.lnk."""

def main(a):
    if len(a) != 2:
        sys.exit(__doc__)
    source, out = a
    try:
        with open(source, "rb") as f:
            data = f.read()
    except OSError as e:
        sys.exit("wlinkfix: %s: %s (is Open Watcom there? docs/BUILD.md)" % (source, e.strerror))
    found = hashlib.sha256(data).hexdigest()
    if len(data) != SIZE or found != SHA256:
        sys.exit(UNKNOWN % (source, "%d bytes, SHA-256 %s" % (len(data), found)))
    for place, old, new in PATCHES:
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        if data[place:place + len(old)] != old:
            sys.exit(UNKNOWN % (source, "other code at %#x" % place))
        data = data[:place] + new + data[place + len(old):]
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    # Several builds may do this at the same time.
    new = "%s.%d" % (out, os.getpid())
    with open(new, "wb") as f:
        f.write(data)
    os.chmod(new, 0o755)
    os.replace(new, out)
    print("wlinkfix: %s: corrected copy of %s" % (out, source))

if __name__ == "__main__":
    main(sys.argv[1:])
