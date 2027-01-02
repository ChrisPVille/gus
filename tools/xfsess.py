#!/usr/bin/env python3
"""xfsess.py -- recorded sessions of several people in one document, the files
tests/data/xf/NAME.gxs (docs/phase3/transform.md, 7.1).

    xfsess.py check FILE...             reads them and says what is wrong
    xfsess.py show FILE...              prints them with the operations in words
    xfsess.py table -o OUT.h FILE...    the C tables that tests/unit/t_xfconf.c plays
    xfsess.py fill -x XFREC FILE...     plays them and writes in what came of each
                                        event and the sums that are `?`
    xfsess.py play -x XFREC FILE        plays one and prints the documents
    xfsess.py record -x XFREC TYPE SEED CLIENTS STEPS FILE [COMMENT]
                                        writes down the session that t_xffuzz makes of
                                        these numbers (TYPE: write, calc, records)
    xfsess.py hand -x XFREC DIR [NAME...]
                                        makes those of tests/unit/xfhand.h anew

XFREC is the program of tests/unit/xfrec.c; `make xf-hand` and `make xf-record` know where
it is. A session is text, one event a line; C is a client, 1 to 5:

    %gus session 1          the first line
    # ...                   a comment; the first one says what the session is for
    type write              write, calc, records (the record file of t_rec.h)
    clients 3
    b FLAGS HEX             everybody's document begins with this operation
    w C NUMBER NAME         the style NAME has this number at C (0: at everybody)
    grant C WHAT A B        C may use the numbers A to B for new things
    number C WHAT N         C's editor takes the next of these: N, or 0 for none
    left C WHAT N           so many are not used
    limit N BYTES           the server remembers N batches, BYTES of them in memory
    o C FLAGS HEX           C changes this (bare; flags: 1 joined, 4 a fix-up)
    + HEX                   the operation goes on
    c C                     C's editor takes back the step that it has begun
    s C                     C sends what he has
    d [C] [again|role]      the server takes the next message (of C); the last one
                            once more; refuses it for C's role
    r C [again]             C receives his next message; the last one once more
    u C, y C                undo, redo
    v C, m C                the line of C breaks with all that is on it; is mended
    a C                     C gets a copy of the server's document
    f C [as]                C saves, under another name
    q                       everything is delivered until nothing is left
    = SUM                   the checksum of every replica
    n C N, x C N            C has had N notes, was told N times that something of his
                            was taken back
    z                       everybody begins anew
    > RESULT, ...           what came of the event before: RESULTS below, with the
                            client and a value
"""
import argparse, os, re, subprocess, sys, tempfile

VERSION = 1
TYPES = ["write", "calc", "records"]
RESULTS = {1: "taken", 2: "refused", 3: "stale", 4: "had", 5: "joined", 6: "nothing",
           17: "note", 18: "back", 19: "gone", 20: "kept", 21: "broken", 22: "diverged",
           23: "away", 24: "merged",
           25: "later"}
WHY = {0: "transform", 1: "nomem", 3: "notfound", 4: "exists", 6: "format", 8: "range",
       9: "toobig", 10: "role", 11: "unsupported", 18: "noids"}
NUMBER = {v: k for k, v in RESULTS.items()}
REASON = {v: k for k, v in WHY.items()}
LINE = 64                       # bytes of an operation on a line
MOST = 32000                    # bytes of a session in a table


class Bad(Exception):
    pass


def u16(v):
    return int(v).to_bytes(2, "big")


def u32(v):
    return int(v).to_bytes(4, "big")


def result_bytes(text):
    out = b""
    for part in text.split(","):
        w = part.split()
        if len(w) < 2 or w[0] not in NUMBER:
            raise Bad("no result: " + part.strip())
        value = 0
        if w[0] == "refused":
            value = REASON[w[2]]
        elif w[0] == "back":
            value = int(w[2]) + 256 * REASON[w[3]]
        elif w[0] == "note":
            value = int(w[2], 16)
        elif len(w) > 2:
            value = int(w[2])
        out += bytes([NUMBER[w[0]], int(w[1])]) + u16(value)
    return out


def result_text(data):
    out = []
    for i in range(0, len(data), 4):
        kind, c, value = data[i], data[i + 1], data[i + 2] * 256 + data[i + 3]
        name = RESULTS[kind]
        if name == "refused":
            out.append("%s %d %s" % (name, c, WHY[value]))
        elif name == "back":
            out.append("%s %d %d %s" % (name, c, value % 256, WHY[value // 256]))
        elif name == "note":
            out.append("%s %d %04x" % (name, c, value))
        elif name in ("taken", "stale", "had", "joined"):
            out.append("%s %d %d" % (name, c, value))
        else:
            out.append("%s %d" % (name, c))
    return ", ".join(out)


class Session:
    """A file: its lines, and its events as (line, last line, bytes, results)."""

    def __init__(self, path):
        self.path = path
        self.name = os.path.splitext(os.path.basename(path))[0]
        with open(path, encoding="ascii") as f:
            self.lines = f.read().split("\n")
        if self.lines and self.lines[-1] == "":
            self.lines.pop()
        self.what, self.type, self.clients = "", None, 0
        self.events = []
        for i, line in enumerate(self.lines):
            try:
                self.line(i, line)
            except (Bad, ValueError, IndexError, KeyError) as e:
                raise Bad("%s:%d: %s (%s)" % (path, i + 1, e or type(e).__name__, line))
        try:
            self.end()
        except Bad as e:
            raise Bad("%s: %s" % (path, e))

    def client(self, text, least=1):
        c = int(text)
        if not least <= c <= self.clients:
            raise Bad("no client %d" % c)
        return c

    def line(self, i, line):
        if i == 0:
            if line != "%%gus session %d" % VERSION:
                raise Bad("not a session of version %d" % VERSION)
            return
        if line.startswith("#"):
            if not self.events and (not self.what or not self.type):
                self.what = (self.what + " " + line[1:].strip()).strip()
            return
        w = line.split()
        if not w:
            return
        k = w[0]
        if k == "type":
            self.type = TYPES.index(w[1])
            return
        if k == "clients":
            self.clients = int(w[1])
            if not 1 <= self.clients <= 5:
                raise Bad("1 to 5 clients")
            return
        if self.type is None or not self.clients:
            raise Bad("type and clients come first")
        if k == "+":
            at, _, data, said = self.events[-1]
            if chr(data[0]) not in "bo" or said is not None:
                raise Bad("no operation to go on with")
            head = 4 if data[0] == ord("b") else 5
            op = data[head:] + bytes.fromhex(w[1])
            self.events[-1] = (at, i, data[:head - 2] + u16(len(op)) + op, None)
            return
        if k == ">":
            at, last, data, said = self.events[-1]
            self.events[-1] = (at, i, data, (said or b"") + result_bytes(line[1:]))
            return
        self.events.append((i, i, self.event(k, w), None))

    def event(self, k, w):
        code = k.encode()
        if k == "b":
            op = bytes.fromhex(w[2])
            return code + bytes([int(w[1])]) + u16(len(op)) + op
        if k == "w":
            name = w[3].encode("ascii")
            return code + bytes([self.client(w[1], 0), int(w[2]), len(name)]) + name
        if k in ("grant", "left", "number"):
            head = bytes([self.client(w[1]), len(w[2])]) + w[2].encode("ascii")
            return b"g" + head + u32(w[3]) + u32(w[4]) if k == "grant" else \
                (b"i" if k == "left" else b"k") + head + u32(w[3])
        if k == "limit":
            return b"l" + u16(w[1]) + u16(w[2])
        if k == "o":
            op = bytes.fromhex(w[3])
            return code + bytes([self.client(w[1]), int(w[2])]) + u16(len(op)) + op
        if k == "d":
            c = self.client(w.pop(1)) if len(w) > 1 and w[1].isdigit() else 0
            return code + bytes([c, ["", "again", "role"].index(w[1] if len(w) > 1 else "")])
        if k == "r":
            return code + bytes([self.client(w[1]), ["", "again"].index(w[2] if len(w) > 2 else "")])
        if k == "f":
            return code + bytes([self.client(w[1]), ["", "as"].index(w[2] if len(w) > 2 else "")])
        if k in ("c", "s", "u", "y", "v", "m", "a"):
            return code + bytes([self.client(w[1])])
        if k in ("q", "z"):
            return code
        if k == "=":
            if w[1] != "?" and int(w[1], 16) == 0:
                raise Bad("a checksum of 0 stands for none")
            return code + u32(0 if w[1] == "?" else int(w[1], 16))
        if k in ("n", "x"):
            return code + bytes([self.client(w[1])]) + u16(0xFFFF if w[2] == "?" else w[2])
        raise Bad("no such event")

    def end(self):
        if not self.what:
            raise Bad("no comment that says what it is for")
        if not self.events or chr(self.events[-1][2][0]) not in "=nx":
            raise Bad("it has to end with a checksum")
        began = False
        for at, _, data, _ in self.events:
            k = chr(data[0])
            base = k == "b" or k == "w" and data[1] == 0
            if base and began:
                raise Bad("line %d: too late for what everybody begins with" % (at + 1))
            began |= not base
        if len(self.pack()) > MOST:
            raise Bad("more than %d bytes" % MOST)

    def filled(self):
        return not any(re.match(r"[=nx] .*\?", s) for s in self.lines)

    def pack(self):
        out = bytes([VERSION, self.type, self.clients])
        for _, _, data, said in self.events:
            out += data
            if said:
                if len(said) > 252:
                    raise Bad("too many results")
                out += b">" + bytes([len(said)]) + said
        return out + b"\0"


# ---- operations in words ----

class Reader:
    def __init__(self, data):
        self.d, self.at = data, 0

    def more(self):
        return self.at < len(self.d)

    def byte(self):
        self.at += 1
        return self.d[self.at - 1]

    def num(self):
        v = shift = 0
        while True:
            b = self.byte()
            v |= (b & 127) << shift
            shift += 7
            if not b & 128:
                return v

    def text(self, n):
        self.at += n
        return ascii(self.d[self.at - n:self.at].decode("latin-1"))


def text_words(op):
    r, out = Reader(op), []
    while r.more():
        k = r.byte()
        if k == 1:
            out.append("skip %d" % r.num())
        elif k == 2:
            attr, n = r.num(), r.num()
            out.append("insert %s%s" % (r.text(n), " as %x" % attr if attr else ""))
        elif k == 3:
            out.append("delete %d" % r.num())
        elif k in (4, 5):
            out.append("%s %d mask %x to %x" % ("look" if k == 4 else "paragraph", r.num(),
                                                r.num(), r.num()))
        elif k == 6:
            key = r.text(r.num())
            out.append("property %s is %s" % (key, r.text(r.num())))
        elif k == 7:
            out.append("comment %d is %s" % (r.num(), r.text(r.num())))
        elif k == 8:
            out.append("comment %d at %d to %d" % (r.num(), r.num(), r.num()))
        else:
            out.append("? " + op[r.at - 1:].hex())
            break
    return "; ".join(out)


def calc_words(op):
    names = ["?", "cells", "rows or columns", "sheet", "name", "columns", "sort", "property"]
    text = "".join(chr(b) if 32 < b < 127 else "." for b in op[1:])
    return "%s: %s" % (names[op[0] & 7], text)


def record_words(op):
    r = Reader(op)
    k = chr(r.byte())
    what = {"A": "add", "D": "delete", "B": "add many from", "C": "delete many from",
            "s": "set", "p": "header line", "f": "field", "a": "add", "d": "delete"}.get(k, k)
    if k in "pP":
        return "%s %s" % (what, ascii(op[1:].decode("latin-1")))
    out = "%s %d" % (what, r.num())
    if k == "s":
        out += " field %d" % r.num()
    return out + (" " + r.text(len(op) - r.at) if r.more() else "")


def show(s):
    for i, e in enumerate(s.events):
        at, last, data, _ = e
        k = chr(data[0])
        if k not in "bo":
            print("%4d  %s" % (i + 1, "  ".join(s.lines[at:last + 1])))
            continue
        op = data[4:] if k == "b" else data[5:]
        words = [text_words, calc_words, record_words][s.type](op)
        flags = data[1] if k == "b" else data[2]
        head = "b" if k == "b" else "o %d" % data[1]
        print("%4d  %s %s%s%s" % (i + 1, head, "joined, " if flags & 1 else "",
                                  "fix-up, " if flags & 4 else "", words))


# ---- commands ----

def table(files, out):
    sessions = [Session(f) for f in files]
    text = ["/* xfsess.h -- made by tools/xfsess.py from the files of tests/data/xf */"]
    for i, s in enumerate(sessions):
        if not s.filled():
            raise Bad("%s: has a `?`: xfsess.py fill" % s.path)
        data = s.pack()
        text.append("static const u8 xs_%d[%d] = {" % (i, len(data)))
        for at in range(0, len(data), 20):
            text.append("    " + ",".join(str(b) for b in data[at:at + 20]) + ",")
        text[-1] = text[-1].rstrip(",")
        text.append("};")
    text.append("static const struct { const char *name, *what; const u8 *bytes; u16 len; }\n"
                "    xs_all[] = {")
    for i, s in enumerate(sessions):
        what = s.what if len(s.what) < 90 else s.what[:87] + "..."
        text.append('    { "%s", "%s", xs_%d, %d },' % (
            s.name, what.replace("\\", "\\\\").replace('"', '\\"'), i, len(s.pack())))
    text[-1] = text[-1].rstrip(",")
    text.append("};")
    with open(out, "w") as f:
        f.write("\n".join(text) + "\n")


def run(program, how, s):
    """What xfrec prints when it plays a session."""
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "session"), "wb") as f:
            f.write(s.pack())
        env = dict(os.environ, HOME=d, TMPDIR=d)
        r = subprocess.run([os.path.abspath(program), how, "session"], cwd=d, env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode, r.stdout.decode("latin-1")


def fill(program, path):
    """Plays a session and writes what came of it into its file."""
    s = Session(path)
    rc, out = run(program, "fill", s)
    if rc != 0:
        raise Bad("%s: it does not play:\n%s" % (path, out))
    came, value = {}, {}
    for m in re.finditer(r"^(\d+) (=|>) ?(.*)$", out, re.M):
        if m.group(2) == "=":
            value[int(m.group(1))] = m.group(3)
        else:
            came[int(m.group(1))] = bytes(int(v) for v in m.group(3).split())
    lines, at = [], 0
    for i, (first, last, data, _) in enumerate(s.events):
        lines += s.lines[at:first]
        mine = [t for t in s.lines[first:last + 1] if not t.startswith(">")]
        if i + 1 in value:
            k = chr(data[0])
            mine = ["= " + value[i + 1] if k == "=" else
                    "%s %d %s" % (k, data[1], value[i + 1])]
        lines += mine
        said = came.get(i + 1, b"")
        for j in range(0, len(said), 16):
            lines.append("> " + result_text(said[j:j + 16]))
        at = last + 1
    lines += s.lines[at:]
    with open(path, "w", encoding="ascii") as f:
        f.write("\n".join(lines) + "\n")
    Session(path)


def record(program, args):
    """Runs the recorder; it writes into the current directory of its own."""
    with tempfile.TemporaryDirectory() as d:
        env = dict(os.environ, HOME=d, TMPDIR=d)
        r = subprocess.run([os.path.abspath(program)] + args, cwd=d, env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = {f: open(os.path.join(d, f), encoding="ascii").read()
               for f in sorted(os.listdir(d)) if f.endswith(".gxs")}
    return r.returncode, r.stdout.decode("latin-1"), out


def put(path, text, comment=None):
    if comment:
        text = text.replace("\n", "\n# %s\n" % comment, 1)
    with open(path, "w", encoding="ascii") as f:
        f.write(text)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("what", choices=["check", "show", "table", "fill", "play", "record", "hand"])
    p.add_argument("-o"), p.add_argument("-x")
    p.add_argument("args", nargs="*")
    a = p.parse_args()
    if a.what == "check":
        for f in a.args:
            s = Session(f)
            print("%-12s %5d bytes %4d events%s  %s" % (
                s.name, len(s.pack()), len(s.events), "" if s.filled() else " NOT FILLED", s.what))
    elif a.what == "show":
        for f in a.args:
            s = Session(f)
            print("%s: %s, %d clients: %s" % (s.name, TYPES[s.type], s.clients, s.what))
            show(s)
    elif a.what == "table":
        table(a.args, a.o)
    elif a.what == "fill":
        for f in a.args:
            fill(a.x, f)
    elif a.what == "play":
        rc, out = run(a.x, "play", Session(a.args[0]))
        sys.stdout.write(out)
        return rc
    elif a.what == "record":
        rc, out, files = record(a.x, a.args[:4])
        # A session that fails is written, too, as far as it came.
        if not files:
            raise Bad("nothing was recorded:\n" + out)
        put(a.args[4], list(files.values())[0],
            a.args[5] if len(a.args) > 5 else "t_xffuzz " + " ".join(a.args[:4]))
        if rc != 0:
            print("the session fails; it is in %s:\n%s" % (a.args[4], out))
            return 1
        fill(a.x, a.args[4])
    else:
        rc, out, files = record(a.x, ["hand"] + a.args[1:])
        if rc != 0:
            raise Bad(out)
        for name, text in files.items():
            put(os.path.join(a.args[0], name), text)
            fill(a.x, os.path.join(a.args[0], name))
        print("%d sessions" % len(files))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Bad as e:
        sys.stderr.write("xfsess.py: %s\n" % e)
        sys.exit(1)
