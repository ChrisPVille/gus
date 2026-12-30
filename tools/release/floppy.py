#!/usr/bin/env python3
"""floppy.py -- packs files for INSTALL.EXE and writes images of floppies.

pack() makes what tools/release/install/unlz.h describes. A Disk is a size of
floppy as DOS formats it, and writes and reads images with FAT12. install_set()
spreads packed files over as many disks as they need. Used by dist.py and
distcheck.py; `floppy.py FILE...` tells how far files can be packed.
"""
import collections, struct, sys, time, zlib

WINDOW, LONGEST = 8192, 30000
SECTOR = 512


def pack(data):
    n, chains = len(data), {}
    out, group, flags, count = bytearray(), bytearray(), 0, 0

    def longest(at):
        best, dist = 0, 0
        tries = 0
        for p in reversed(chains.get(data[at:at + 3], ())):
            if at - p > WINDOW or tries == 400:
                break
            tries += 1
            if best and data[p + best:p + best + 1] != data[at + best:at + best + 1]:
                continue
            k = 3
            top = min(LONGEST, n - at)
            while k < top and data[p + k] == data[at + k]:
                k += 1
            if k > best:
                best, dist = k, at - p
                if k > 400:
                    break
        return best, dist

    def enter(at):
        if at + 3 <= n:
            c = chains.setdefault(data[at:at + 3], [])
            c.append(at)
            if len(c) > 1600:
                del c[:800]

    at = 0
    now = longest(0) if n else (0, 0)
    while at < n:
        length, dist = now
        enter(at)
        after = longest(at + 1) if at + 1 < n else (0, 0)
        if length >= 3 and after[0] <= length:
            k = length - 3
            group += bytes(((dist - 1) & 255, (dist - 1) >> 8 | min(k, 7) << 5))
            if k >= 7:
                k -= 7
                while k >= 255:
                    group.append(255)
                    k -= 255
                group.append(k)
            for i in range(at + 1, at + length):
                enter(i)
            at += length
            now = longest(at) if at < n else (0, 0)
        else:
            flags |= 1 << count
            group.append(data[at])
            at += 1
            now = after
        count += 1
        if count == 8:
            out.append(flags)
            out += group
            group, flags, count = bytearray(), 0, 0
    if count:
        out.append(flags)
        out += group
    return b"GUSPACK1" + struct.pack("<LL", n, zlib.crc32(data)) + bytes(out)


def unpack(packed):
    """What INSTALL.EXE does, to check pack() with."""
    n, crc = struct.unpack_from("<LL", packed, 8)
    out, at, flags = bytearray(), 16, 1
    while len(out) < n:
        if flags == 1:
            flags = packed[at] | 256
            at += 1
        if flags & 1:
            out.append(packed[at])
            at += 1
        else:
            dist = 1 + packed[at] + ((packed[at + 1] & 31) << 8)
            k = 3 + (packed[at + 1] >> 5)
            at += 2
            if k == 10:
                while True:
                    k += packed[at]
                    at += 1
                    if packed[at - 1] != 255:
                        break
            for _ in range(k):
                out.append(out[-dist])
        flags >>= 1
    assert zlib.crc32(bytes(out)) == crc
    return bytes(out)


class Disk:
    def __init__(self, tracks, sectors, cluster, entries, fat, media):
        """`cluster` and `fat` in sectors; two sides, two FATs."""
        self.sectors, self.cluster, self.entries = sectors, cluster * SECTOR, entries
        self.fat, self.media = fat, media
        self.total = tracks * 2 * sectors
        self.clusters = (self.total - 1 - 2 * fat - entries * 32 // SECTOR) // cluster
        self.room = self.clusters * self.cluster

    def used(self, size):
        return (size + self.cluster - 1) // self.cluster * self.cluster

    def image(self, files, label, when):
        """files: {"NAME.EXT": bytes}, all in the root directory."""
        if sum(self.used(len(d)) for d in files.values()) > self.room or len(files) > self.entries - 1:
            raise ValueError("%s: too much for this size of floppy" % label)
        t = time.gmtime(when)
        stamp = struct.pack("<HH", t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec // 2,
                            (t.tm_year - 1980) << 9 | t.tm_mon << 5 | t.tm_mday)
        boot = bytearray(SECTOR)
        boot[0:3] = b"\xeb\x3c\x90"
        boot[3:11] = b"GUS     "
        struct.pack_into("<HBHBHHBHHHLL", boot, 11, SECTOR, self.cluster // SECTOR, 1, 2, self.entries,
                         self.total, self.media, self.fat, self.sectors, 2, 0, 0)
        boot[38] = 0x29
        struct.pack_into("<L", boot, 39, (zlib.crc32(label.encode()) ^ when) & 0xFFFFFFFF)
        boot[43:62] = label.encode().ljust(11) + b"FAT12   "
        # Says that it is no system disk, waits for a key and starts again.
        text = b"\r\nThis disk does not start a PC. Remove it and press a key.\r\n\0"
        code = bytes.fromhex("31c08ed8be5b7cac08c07409b40ebb0700cd10ebf230e4cd16cd19")
        code = code[:5] + struct.pack("<H", 0x7C3E + len(code)) + code[7:]
        boot[62:62 + len(code) + len(text)] = code + text
        boot[510:] = b"\x55\xaa"
        fat = [0xF00 | self.media, 0xFFF] + [0] * self.clusters
        root = label.encode().ljust(11) + b"\x08" + bytes(10) + stamp + bytes(6)
        data, first = [], 2
        for name in files:
            base, _, ext = name.partition(".")
            k = self.used(len(files[name])) // self.cluster
            for i in range(first, first + k):
                fat[i] = i + 1 if i < first + k - 1 else 0xFFF
            root += base.encode().ljust(8) + ext.encode().ljust(3) + b"\x20" + bytes(10) + stamp + \
                struct.pack("<HL", first if k else 0, len(files[name]))
            data.append(files[name].ljust(k * self.cluster, b"\0"))
            first += k
        if len(fat) % 2:
            fat.append(0)
        table = b"".join(struct.pack("<L", a | b << 12)[:3] for a, b in zip(fat[::2], fat[1::2]))
        table = table[:self.fat * SECTOR].ljust(self.fat * SECTOR, b"\0")
        disk = bytes(boot) + table * 2 + root.ljust(self.entries * 32, b"\0") + b"".join(data)
        return disk.ljust(self.total * SECTOR, b"\xf6")


# As DOS 3.2 and 3.3 format them. The last is for no release: files that go over
# several disks are tried with it (distcheck.py).
DISKS = {"144": Disk(80, 18, 1, 224, 9, 0xF0), "720": Disk(80, 9, 2, 112, 3, 0xF9),
         "360": Disk(40, 9, 2, 112, 2, 0xFD)}

# A file for the user: its name in the end, its contents (or Packed), the part it
# belongs to, and what for: letters of "HPDW", see install.c.
Item = collections.namedtuple("Item", "to data part uses")
Packed = collections.namedtuple("Packed", "bytes size")


def install_set(items, parts, plain, size):
    """The disks for INSTALL.EXE, as a list of {name: bytes}. `plain` are the files
    of the first disk that are not packed; `parts` the questions. The largest first,
    each file goes to the first disk with room for it; one that is larger than a
    disk goes over as many as it needs."""
    d = DISKS[size]
    names, files = set(plain) | {"INSTALL.LST"}, []

    def name_for(stem, ext):
        n, name = 1, "%s.%s" % (stem, ext)
        while name in names:
            n += 1
            name = "%s%d.%s" % (stem[:8 - len(str(n))], n, ext)
        names.add(name)
        return name

    for i in items:
        stem, _, ext = i.to.split("\\")[-1].partition(".")
        files.append((i, name_for(stem, ext[:2] + "_"),
                      i.data if isinstance(i.data, Packed) else Packed(pack(i.data), len(i.data))))
    files.sort(key=lambda f: (-len(f[2].bytes), f[1]))
    # At least what the list will take: a line for each file and piece.
    pieces = sum(len(f[2].bytes) // d.room + 3 for f in files)
    least = pieces * 100 + sum(len(a) + len(b) + 4 for a, b in parts) + 40
    disks, room = [], []

    def put(k, name, data):
        while len(disks) <= k:
            disks.append({})
            room.append(d.room)
        disks[k][name] = data
        room[k] -= d.used(len(data))

    for name, data in dict(plain, **{"INSTALL.LST": bytes(least)}).items():
        put(0, name, data)
    if room[0] < 0:
        raise ValueError("INSTALL.EXE does not fit on the first disk")
    lines, at = [], 0
    for i, name, p in files:
        rest, large = p.bytes, d.used(len(p.bytes)) > d.room
        first, text = None, []
        while rest or first is None:
            if large:                       # on from where the last large one ended
                while at < len(room) and room[at] < d.cluster:
                    at += 1
                k = at
                n = room[k] if k < len(room) else d.room
            else:
                k = next((k for k, r in enumerate(room) if r >= d.used(len(rest)) and
                          len(disks[k]) < d.entries - 1), len(disks))
                n = len(rest)
            if first is not None:
                name = name_for(name.split(".")[0], "%03d" % (len(text) + 1))
            put(k, name, rest[:n])
            text.append("%s%d %s %s %d %s %s" % ("" if first is None else "+", k + 1, name, i.to,
                                                 p.size if first is None else 0, i.part, i.uses))
            first, rest = k if first is None else first, rest[n:]
        # Installed in this order, with a large file as the last one of its disk.
        lines.append(((first, large), text))
    lines = [l for _, text in sorted(lines) for l in text] + ["*%s %s" % q for q in parts]
    text = "\r\n".join(["GUSDISKS %d" % len(disks)] + lines + [""]).encode()
    if len(text) > least:
        raise ValueError("INSTALL.LST is longer than was thought")
    disks[0]["INSTALL.LST"] = text
    return disks


def read_image(disk):
    """The files of an image, read by the numbers in it: for dist-check."""
    sector, per, reserved, fats, entries, total, _, size = struct.unpack_from("<HBHBHHBH", disk, 11)
    assert len(disk) == total * sector and disk[510:512] == b"\x55\xaa"
    fat = disk[reserved * sector:][:size * sector]
    assert fat == disk[(reserved + size) * sector:][:size * sector]
    root = (reserved + fats * size) * sector
    start, files = root + entries * 32, {}
    for i in range(entries):
        e = disk[root + 32 * i:][:32]
        if e[0] == 0:
            break
        if e[11] & 8:
            continue
        at, length = struct.unpack_from("<HL", e, 26)
        data = b""
        while 2 <= at < 0xFF0:
            data += disk[start + (at - 2) * per * sector:][:per * sector]
            pair = struct.unpack_from("<H", fat, at * 3 // 2)[0]
            at = pair >> 4 if at & 1 else pair & 0xFFF
        assert 0 <= len(data) - length < per * sector
        name = e[:8].decode().rstrip() + "." + e[8:11].decode().rstrip()
        files[name] = data[:length]
    return files


if __name__ == "__main__":
    for path in sys.argv[1:]:
        whole = open(path, "rb").read()
        small = pack(whole)
        assert unpack(small) == whole
        print("%-40s %8d %8d  %d%%" % (path, len(whole), len(small), 100 * len(small) // max(1, len(whole))))
