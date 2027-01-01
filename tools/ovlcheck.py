#!/usr/bin/env python3
"""ovlcheck.py EXE MAP [LIBRARY...] -- is the code in GUS.EXE that of its objects?

Compares each byte of code, resident and overlaid, with the objects that the map
names, those of libraries too. Only what a fixup covers may differ; of a far call
or jump also the opcode, as the linker makes near ones of those within a segment:

    9A offset segment   ->  0E E8 near 90       push cs; call; nop
                        or  0E 3E E8 near       push cs; a prefix; call
    EA offset segment   ->  E9 near 89 C0       jmp; mov ax,ax

Before another such call the 90h may be 36h, a prefix. wlink could write this
prefix where no such call was before, into an instruction of another function
(tools/wlinkfix.py): that is the fault this looks for, but any other counts, too.
What is at the place of a fixup is not compared: `ovl.py check` looks at pointers.

The map names its objects and libraries as the linker got them, so run this where
it ran. A LIBRARY is for names that the map has without a path. Exit status 1: a
byte differs, or something cannot be compared. The files of a split GUS.EXE
(make dist) are found beside it.
"""
import os, re, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "mk"))
import ovl

FREE, FIXED, FIXUP, OPCODE = range(4)   # of a byte: in no record, as it is, changed by the linker, of a far call
LENGTH = {0: 1, 1: 2, 2: 2, 3: 4, 4: 1, 5: 2, 9: 4, 11: 6, 13: 4}   # of a fixup, by its kind

class Segment:
    def __init__(self, name, kind, align, size):
        self.name, self.kind, self.align = name, kind, align
        self.data, self.mark = bytearray(size), bytearray(size)

def segments(items):
    """The segments of an object, from its records, and where its symbols are."""
    names, segs, symbols, last = [""], [None], [], None
    for r in items:
        if r.kind in (0x96, 0xCA):                      # LNAMES, LLNAMES
            while r.more():
                names.append(r.name())
        elif r.kind == 0x98:                            # SEGDEF
            a = r.byte()
            r.skip(3 if a >> 5 == 0 else 0)
            size = r.number()
            if a & 2:
                size = 1 << 16
            segs.append(Segment(names[r.index()], names[r.index()], {1: 1, 2: 2, 3: 16, 4: 256, 5: 4}.get(a >> 5, 1), size))
        elif r.kind in (0x90, 0xB6):                    # PUBDEF, LPUBDEF
            r.index()
            seg = r.index()
            if seg == 0:
                r.skip(2)
            while r.more():
                symbols.append((r.name(), seg, r.number()))
                r.index()
        elif r.kind in (0xB0, 0xB8):                    # COMDEF, LCOMDEF: in no segment
            while r.more():
                symbols.append((r.name(), 0, 0))
                r.index()
                for _ in range(2 if r.byte() == 0x61 else 1):
                    r.skip({0x81: 2, 0x84: 3, 0x88: 4}.get(r.byte(), 0))
        elif r.kind == 0xA0:                            # LEDATA
            seg, at = r.index(), r.number()
            last = put(segs[seg], at, r.body[r.at:])
        elif r.kind == 0xA2:                            # LIDATA
            seg, at = r.index(), r.number()
            put(segs[seg], at, repeated(r))
            last = None
        elif r.kind == 0x9C and last:                   # FIXUPP
            fixups(r, *last)
        elif r.kind == 0xC2:                             # COMDAT
            raise ValueError("a COMDAT record")
    return segs[1:], symbols

def put(seg, at, data):
    seg.data[at:at + len(data)] = data
    seg.mark[at:at + len(data)] = bytes([FIXED]) * len(data)
    return seg, at

def repeated(r):
    def block():
        times, inner = r.number(), struct.unpack_from("<H", r.body, r.at)[0]
        r.skip(2)
        if inner:
            return times * b"".join(block() for _ in range(inner))
        n = r.byte()
        r.skip(n)
        return times * r.body[r.at - n:r.at]
    out = b""
    while r.more():
        out += block()
    return out

def fixups(r, seg, start):
    while r.more():
        c = r.byte()
        if not c & 0x80:                                # a thread
            if not c & 0x40 or (c >> 2 & 7) < 3:
                r.index()
            continue
        where, f = c << 8 | r.byte(), r.byte()
        if not f & 0x80 and (f >> 4 & 7) < 3:
            r.index()
        if not f & 8:
            r.index()
        if not f & 4:
            r.skip(r.wide)
        kind, at = where >> 10 & 15, start + (where & 0x3FF)
        for k in range(at, at + LENGTH[kind]):
            seg.mark[k] = FIXUP
        if kind == ovl.POINTER and at > 0 and seg.data[at - 1] in (0x9A, 0xEA) and seg.mark[at - 1] == FIXED:
            seg.mark[at - 1] = OPCODE

def members(path):
    """{name of a module: [its records, ...]} of a library."""
    data, out = open(path, "rb").read(), {}
    page = struct.unpack_from("<H", data, 1)[0] + 3
    at = page
    while data[at] & 0xFE == 0x80:                      # THEADR
        n, items = data[at + 3], []
        name = data[at + 4:at + 4 + n].decode("latin-1")
        while True:
            size = struct.unpack_from("<H", data, at + 1)[0]
            items.append(ovl.Record(data[at], data[at + 3:at + 2 + size]))
            at += 3 + size
            if items[-1].kind == 0x8A:                  # MODEND
                break
        out.setdefault(os.path.basename(name.replace("\\", "/")), []).append(items)
        at = (at + page - 1) // page * page
    return out

class Objects:
    def __init__(self, libraries):
        self.given = {os.path.basename(p): p for p in libraries}
        self.libraries = {}

    def read(self, where):
        """FILE(MODULE) of the map: the records of each module with that name."""
        path, name = re.match(r"(.*)\((.*)\)$", where).groups()
        if not path.lower().endswith(".lib"):
            return [ovl.records(path)]
        if path not in self.libraries:
            self.libraries[path] = members(path if os.path.exists(path) else self.given[os.path.basename(path)])
        return [[ovl.Record(r.kind | (r.wide == 4), r.body) for r in items]
                for items in self.libraries[path][os.path.basename(name.replace("\\", "/"))]]

def near_one(b, far):
    """Are the bytes b what the linker makes of a far call (0x9A) or jump?"""
    if far == 0x9A:
        return b[:3] == b"\x0E\x3E\xE8" or b[:2] == b"\x0E\xE8" and b[4] in (0x90, 0x36)
    return b[0] == 0xE9 and b[3:] == b"\x89\xC0"

def linear(seg, off):
    return int(seg, 16) * 16 + int(off, 16)

def segment_list(text, kind):
    """{name: [linear address, size, bytes found in objects]}"""
    return {n: [linear(s, o), int(size, 16), 0] for n, s, o, size in re.findall(
        r"^(\S+) +%s +\S+ +([0-9a-f]{4}):([0-9a-f]{4}) +([0-9a-f]{8})$" % kind, text, re.M)}

def function(symbols, k):
    at, name = max(((a, n) for n, a in symbols if a <= k), default=(0, "?"))
    return "%s+%x" % (name.rstrip("_"), k - at)

class Program:
    def __init__(self, exe, mapfile, libraries):
        self.image, self.objects, self.seen = ovl.Image(exe, mapfile), Objects(libraries), 0
        self.files, self.folder = {}, os.path.dirname(exe)
        m = re.search(r"^([0-9a-f]+):([0-9a-f]+)[+* ]+__OVLTAB__$", self.image.text, re.M)
        self.table = self.image.image + linear(*m.groups())
        self.resident = [s for s in self.image.sections if s[0] & ovl.DATA]

    def content(self, section):
        """The file that a section is in; the 8000h in its name is a flag."""
        at = self.table + (section[5] & 0x7FFF)
        name = self.image.data[at:self.image.data.index(0, at)].decode("latin-1")
        if name.lower().endswith(".exe"):
            return self.image.data
        if name not in self.files:
            self.files[name] = open(os.path.join(self.folder, name), "rb").read()
        return self.files[name]

    def place(self, address, section):
        """(file, place in it) of a linear address, for the code of a section."""
        for s in self.resident:
            if address >= s[2] * 16:
                section = s
        if section is None:
            return self.image.data, self.image.image + address
        return self.content(section), section[6] + address - section[2] * 16

    def module(self, name, known, sizes, section):
        """Compares a module; known: {symbol: address} of it in the map."""
        short = re.sub(r"\.(c|asm|obj)$", "", re.split(r"[(/\\]", name[:-1])[-1])
        for records in self.objects.read(name):
            segs, symbols = segments(records)
            if set(known) <= {n for n, _, _ in symbols}:
                break
        else:
            yield "%s: the map has other symbols than the object" % short
            return
        for number, seg in enumerate(segs, 1):
            total = sizes.get((seg.name, seg.kind))
            if total is None or not len(seg.data):
                continue
            mine = [(n, a) for n, s, a in symbols if s == number]
            # Parts of one segment of the map follow each other, with gaps.
            starts = {known[n] - a for n, a in mine if n in known} or {total[0] + total[2]}
            start = min(starts)
            if len(starts) > 1 or not total[2] <= start - total[0] < total[2] + 16:
                yield "%s: %s is not where the object would have it" % (short, seg.name)
                continue
            total[2] = start + len(seg.data) - total[0]
            data, base = self.place(start, section)
            self.seen += len(seg.data)
            for k, mark in enumerate(seg.mark):
                if mark == FIXED and data[base + k] != seg.data[k]:
                    yield "%s, %s: %02x instead of %02x" % (short, function(mine, k), data[base + k], seg.data[k])
                elif mark == OPCODE and data[base + k] != seg.data[k] and \
                        not near_one(data[base + k:base + k + 5], seg.data[k]):
                    yield "%s, %s: a far call or jump has become %s" % (
                        short, function(mine, k), data[base + k:base + k + 5].hex())

    def faults(self):
        parts = self.image.text.split("\nOverlay section ")
        if len(parts) - 1 != len(self.image.sections):
            yield "the map has %d sections, the program %d" % (len(parts) - 1, len(self.image.sections))
            return
        fixed = {(n, k): v for k in ("HOTCODE", "_OVLCODE") for n, v in segment_list(self.image.text, k).items()}
        for n, (text, section) in enumerate(zip(parts, [None] + self.image.sections)):
            sizes = {(name, "CODE"): v for name, v in segment_list(text, "CODE").items()}
            modules = re.split(r"^Module: (.*)$", text.split("|   Overlay Vectors   |")[0], flags=re.M)[1:]
            for name, body in zip(modules[::2], modules[1::2]):
                known = {s: linear(seg, off) for seg, off, s in
                         re.findall(r"^([0-9a-f]{4}):([0-9a-f]{4})[+*]? +(\S+)$", body.split("\n\n")[0], re.M)}
                try:
                    for fault in self.module(name, known, {**sizes, **fixed}, section):
                        yield "section %d: %s" % (n, fault)
                except (KeyError, OSError, ValueError) as e:
                    yield "section %d: %s cannot be compared: %r" % (n, name, e)
            yield from self.missing(sizes)
        yield from self.missing(fixed)

    def missing(self, sizes):
        for (name, kind), (_, size, done) in sizes.items():
            if size != done:
                yield "%s %s: %d bytes in the map, %d in the objects" % (name, kind, size, done)

def check(exe, mapfile, libraries):
    p = Program(exe, mapfile, libraries)
    faults = list(p.faults())
    for f in faults[:50]:
        print("ovlcheck: %s: %s" % (exe, f))
    print("%s: %d bytes of code compared with the objects, %s" % (
        os.path.basename(exe).lower(), p.seen, "%d faults" % len(faults) if faults else "all right"))
    return 1 if faults else 0

if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sys.exit(check(sys.argv[1], sys.argv[2], sys.argv[3:]))
