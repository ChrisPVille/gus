"""disk.py -- a disk whose power fails (docs/phase3/server.md, 8.2).

tests/gate/g2shim.c writes down what gusd does to the files of its store (G2_DISK). From
that and what was there before, `Disk` makes what a real disk may have after a power
failure at that point:

  - what was forced (fsync) is there;
  - of what was only written everything, nothing or any blocks of 512 bytes are there;
  - names (create, rename, remove) get to the disk in the order in which they were made.
    Forcing a directory brings them all there, as does forcing any file ("journal", as
    ext4 and WAPBL do it) or only the name that this file was created with ("strict").
"""
import os, random

BLOCK = 512


class File:
    def __init__(self, data=b""):
        self.now, self.safe = bytearray(data), bytes(data)
        self.born = None                # the entry in Disk.names that made it


class Disk:
    def __init__(self, top):
        """What the directory top has is on the disk."""
        self.top, self.files, self.now = top, {}, {}
        for d, _, names in os.walk(top):
            for n in names:
                p = os.path.join(d, n)
                if os.path.isfile(p) and not n.startswith("gusd."):
                    with open(p, "rb") as f:
                        data = f.read()
                    self.files[os.stat(p).st_ino] = f = File(data)
                    self.now[p] = f
        self.safe = dict(self.now)      # names as they are on the disk
        self.names = []                 # what was done to them since
        self.ops = 0

    def read(self, log, strict):
        with open(log, "rb") as f:
            text = f.read()
        at = 0
        while at < len(text):
            end = text.index(b"\n", at)
            line, at = text[at:end].decode(), end + 1
            kind, rest = line[0], line[2:]
            self.ops += 1
            if kind == "O":
                made, cut, ino, path = rest.split(" ", 3)
                self.ops -= made == cut == "0"
                if made == "1":
                    f = self.files[int(ino)] = self.now[path] = File()
                    f.born = (path, f)
                    self.names.append(f.born)
                elif cut == "1":
                    self.files[int(ino)].now = bytearray()
            elif kind == "W":
                ino, off, n = map(int, rest.split())
                f = self.files[ino].now
                if off > len(f):
                    f.extend(bytes(off - len(f)))
                f[off:off + n] = text[at:at + n]
                at += n
            elif kind == "T":
                ino, n = map(int, rest.split())
                f = self.files[ino].now
                del f[n:]
                f.extend(bytes(n - len(f)))
            elif kind == "R":
                a, b = rest.split("\t")
                self.now[b] = self.now.pop(a)
                self.names.append((a, b, self.now[b]))
            elif kind == "U":
                self.now.pop(rest)
                self.names.append((rest, None))
            elif kind == "S":
                f = self.files.get(int(rest))
                if f is not None:
                    f.safe = bytes(f.now)
                if f is None or not strict:
                    self.commit(len(self.names))
                elif f.born in self.names:
                    self.names.remove(f.born)
                    self.do(self.safe, f.born)

    @staticmethod
    def do(names, op):
        if len(op) == 3:
            names.pop(op[0], None)
            names[op[1]] = op[2]
        elif op[1] is None:
            names.pop(op[0], None)
        else:
            names[op[0]] = op[1]

    def commit(self, n):
        for op in self.names[:n]:
            self.do(self.safe, op)
        del self.names[:n]

    def fail(self, seed):
        """The files after the failure. seed None: nothing but what is safe."""
        rnd = random.Random(seed)
        if seed is not None:
            self.commit(rnd.randrange(len(self.names) + 1))
        out = {}
        for path, f in self.safe.items():
            data = f.safe
            if seed is not None and data != f.now:
                data = self.mixed(f, rnd)
            out[path] = data
        return out

    @staticmethod
    def mixed(f, rnd):
        a, b = f.safe, bytes(f.now)
        if rnd.random() < 0.3:
            return b
        size = rnd.randint(min(len(a), len(b)), max(len(a), len(b)))
        out = bytearray()
        for at in range(0, size, BLOCK):
            part = (a if rnd.random() < 0.5 else b)[at:at + BLOCK]
            out += part + bytes(BLOCK - len(part))
        return bytes(out[:size])


def put(top, files):
    """Makes the directory have these files and no others."""
    for d, _, names in os.walk(top):
        for n in names:
            p = os.path.join(d, n)
            if os.path.isfile(p) and not n.startswith("gusd.") and p not in files:
                os.remove(p)
    for p, data in files.items():
        with open(p, "wb") as f:
            f.write(data)
        os.chmod(p, 0o600)
