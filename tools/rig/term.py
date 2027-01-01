#!/usr/bin/env python3
"""term.py -- Term (LT-11, CD-12, DK-16) with something at the other end of the
line: a modem with the commands of Hayes, and behind it a machine that floods
the line and sends and takes files by YMODEM. Its YMODEM is written from the
protocol's description, not from src/term/tmxfer.c.

    term.py host|cmmc BUILDDIR [--show]

host: the line is a pty. cmmc: it is the second serial line of the emulated
CMMC-68, so the whole way through the driver of NetBSD is tried and timed. DOS
has no line here: emu2 knows no serial port.
"""
import argparse, os, pty, re, select, shutil, struct, sys, threading, time, tty

sys.dont_write_bytecode = True          # nothing beside the sources
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import smoke

SOH, STX, EOT, ACK, NAK, CAN = 1, 2, 4, 6, 21, 24
FAR = bytes((i * 7 + (i >> 8) * 3) & 255 for i in range(5000))
NEAR = bytes((i * 5 + (i >> 7)) & 255 for i in range(3333))
FLOOD = 300                             # lines

def crc16(data):
    r = 0
    for b in data:
        r ^= b << 8
        for _ in range(8):
            r = (r << 1 ^ 0x1021 if r & 0x8000 else r << 1) & 0xFFFF
    return r

class PtyLine:
    """The far end's side of the line: a pty here."""

    def __init__(self, fd):
        self.fd = fd

    clock = staticmethod(time.time)

    def read(self, wait):
        return os.read(self.fd, 4096) if select.select([self.fd], [], [], wait)[0] else b""

    def write(self, data):
        os.write(self.fd, data)

class SimLine2(PtyLine):
    """The second line of the emulated machine: 9,600 bits/s in its own time."""

    def __init__(self, sim, line):
        self.sim, self.line, self.got = sim, line, b""

    def clock(self):
        return self.line.clock()

    def read(self, wait):
        time.sleep(0.0002)
        got, self.got = self.got, b""
        return got

    def write(self, data):
        # Not far ahead of the machine: what is on its way cannot be held back.
        n, gap = self.line.n, int(8e6 / 960)
        while self.sim.get(self.sim.field(n, 3)) + 32 < self.sim.sent[n]:
            time.sleep(0.0002)
        if self.sim.get(self.sim.field(n, 1)) != gap:
            self.sim.put(self.sim.field(n, 1), gap)
        os.write(self.sim.fds[self.line.n], data)
        self.sim.sent[self.line.n] += len(data)

class Far(threading.Thread):
    """The other end of the line."""

    def __init__(self, line):
        super().__init__(daemon=True)
        self.line, self.buf, self.notes = line, b"", []
        self.stop = False
        self.held = self.holds = 0      # by XOFF
        self.binary = False
        self.login = False              # a getty has the line: send it to sleep

    def lull(self):
        for want, say in ((b"ogin: ", b"root\r"), (b"ssword:", b"root\r"), (b"# ", b"exec sleep 99999\r")):
            got = b""
            while want not in got:
                c = self.get(1)
                got += b"" if c is None else bytes([c])
            self.put(say)
        while self.get(2) is not None:
            pass

    def listen(self, wait):
        if self.stop:
            raise EOFError
        new = self.line.read(wait)
        if not self.binary:
            for c in new:
                if c == 0x13:
                    self.held, self.holds = 1, self.holds + 1
                elif c == 0x11:
                    self.held = 0
            new = new.replace(b"\x13", b"").replace(b"\x11", b"")
        self.buf += new

    def put(self, data):
        while data:
            self.listen(0.1 if self.held else 0)
            if not self.held:
                self.line.write(data[:16])
                data = data[16:]

    def get(self, secs):
        """One byte, None if none comes."""
        end = self.line.clock() + secs
        while not self.buf:
            if self.line.clock() > end:
                return None
            self.listen(0.1)
        c, self.buf = self.buf[0], self.buf[1:]
        return c

    def run(self):
        try:
            if self.login:
                self.lull()
            line, online = b"", False
            while True:
                c = self.get(1)
                if c is None:
                    continue
                self.put(bytes([c]))
                if c != 13:
                    line += bytes([c])
                    continue
                self.put(b"\n")
                word, line = line.decode("latin-1").strip(), b""
                online = self.online(word) if online else self.modem(word)
        except (EOFError, OSError):
            pass

    def modem(self, word):
        if word == "ATDT5551234":
            time.sleep(0.3)
            self.put(b"\r\nCONNECT 9600\r\n\r\nWelcome to the far side\r\n% ")
            return True
        if word.startswith("ATDT5550000"):
            self.put(b"\r\nBUSY\r\n")
        elif word.startswith("AT"):
            self.put(b"\r\nOK\r\n")
        self.notes.append(word)
        return False

    def online(self, word):
        if word == "flood":
            t = self.line.clock()
            for i in range(FLOOD):
                self.put(b"%05d The quick brown fox jumps over the lazy dog 0123456789\r\n" % i)
            t = self.line.clock() - t
            self.notes.append("flood: %d bytes/s, held %d times" % (FLOOD * 60 / max(t, 0.001), self.holds))
            self.put(b"flood over\r\n% ")
        elif word == "send":
            self.binary = True
            t = self.line.clock()
            self.notes.append("sent %s" % self.send("far.bin", FAR))
            self.notes.append("YMODEM: %.1f s for %d bytes" % (self.line.clock() - t, len(FAR)))
            self.binary = False
            self.put(b"\r\n% ")
        elif word == "recv":
            self.binary = True
            name, data = self.receive()
            self.binary = False
            self.notes.append("got %s %s" % (name, data == NEAR))
            self.put(b"\r\nGOT %s %d\r\n%% " % (name.encode(), len(data)))
        elif word == "bye":
            self.put(b"\r\nNO CARRIER\r\n")
            return False
        else:
            self.put(b"% ")
        return True

    def block(self, no, data):
        size = 128 if len(data) <= 128 else 1024
        data = data.ljust(size, b"\0" if no == 0 else b"\x1a")
        for _ in range(10):
            self.put(bytes([SOH if size == 128 else STX, no & 255, 255 - (no & 255)]) + data +
                     struct.pack(">H", crc16(data)))
            c = self.get(10)
            if c == ACK:
                return True
        return False

    def want(self, c, secs=30):
        end = self.line.clock() + secs
        while self.line.clock() < end:
            if self.get(1) == c:
                return True
        return False

    def send(self, name, data):
        if not self.want(ord("C")) or not self.block(0, b"%s\0%d 0" % (name.encode(), len(data))):
            return "no start"
        self.want(ord("C"))
        for i in range(0, len(data), 1024):
            if not self.block(i // 1024 + 1, data[i:i + 1024]):
                return "no block %d" % (i // 1024)
        for _ in range(5):
            self.put(bytes([EOT]))
            if self.get(10) == ACK:
                break
        return "all" if self.want(ord("C")) and self.block(0, b"") else "no end"

    def take(self, ask):
        """A block: its number and data, or None for the end of the file."""
        for _ in range(20):
            if ask:
                self.put(ask)
            c = self.get(5)
            if c == EOT:
                return None
            if c not in (SOH, STX):
                continue
            rest = bytes(self.get(3) or 0 for _ in range(2 + (128 if c == SOH else 1024) + 2))
            if rest[0] + rest[1] == 255 and crc16(rest[2:-2]) == struct.unpack(">H", rest[-2:])[0]:
                self.put(bytes([ACK]))
                return rest[0], rest[2:-2]
            self.put(bytes([NAK]))
        raise EOFError

    def receive(self):
        no, head = self.take(b"C")
        name, rest = head.split(b"\0", 1)
        size, data, ask = int(rest.split()[0]), b"", b"C"
        while True:
            got = self.take(ask)
            ask = b""
            if got is None:
                break
            data += got[1]
        self.put(bytes([ACK]))
        self.take(b"C")                 # the empty name: no more files
        return name.decode(), data[:size]

MENU = b"\033OP"               # drops the File menu

def steps(k):
    return [
        ("GUS Desk", k["palette"]),
        ("Command Palette", b"term.open\r"),
        (("Connections", "The line", "9600 8N1"), b"\r"),
        (("9600 8N1", smoke.Gone("Connections")), MENU),
        (("Connect", "Disconnect"), b"\033[C"),
        (("Hang Up", "Send Break"), b"d"),
        ("Welcome to the far side", MENU),
        (("Capture", "Disconnect"), b"u"),
        (("Capture", "With all"), b"\r"),
        (smoke.Gone("With all"), b"flood\r"),
        ("flood over", b"send\r"),
        ("% send", MENU),
        (("Receive File", "Disconnect"), b"r"),
        (("YMODEM", "Into:"), b"\r"),
        ("1 received", b"\r"),         # its path may be broken into two lines; judge() has the file
        (smoke.Gone("1 received"), b"recv\r"),
        ("% recv", MENU),
        (("Send File", "Disconnect"), b"s"),
        ("File name", b"near.bin\r"),
        (("YMODEM", "near.bin"), b"\r"),
        ("GOT near.bin 3333", b"bye\r"),
        ("NO CARRIER", MENU),
        (("Capture", "Disconnect"), b"d"),
        ("Not connected", MENU),
        (("Capture", "Disconnect"), b"l"),
        ("GUS Desk", k["palette"]),
        ("Command Palette", b"term.call \"555 0000\"\r"),
        (("The modem says", "BUSY"), b"\r"),
        (("GUS Desk", smoke.Gone("The modem says")), k["palette"]),
        ("Command Palette", b"term.call \"(555) 12-34 home\"\r"),
        ("Lift the receiver", b"\r"),
        (("GUS Desk", smoke.Gone("Lift")), b"\033x"),
    ]

INI = "home.dir=.\n"            # a file dialog begins here and not in ~/gus

def prepare(home, line):
    shutil.rmtree(home, ignore_errors=True)
    os.makedirs(os.path.join(home, ".gus"))
    with open(os.path.join(home, ".gus", "term.ini"), "w") as f:
        f.write("[The line]\nline=%s\nspeed=9600\nform=8N1\nflow=xon\nmodem=1\ninit=ATZ\nphone=555-1234\n" % line)
    with open(os.path.join(home, ".gus", "gus.ini"), "w") as f:
        f.write(INI)
    with open(os.path.join(home, "near.bin"), "wb") as f:
        f.write(NEAR)

def judge(far, files, log):
    """What the far side thinks, and what has come."""
    bad = []
    lines = [int(m) for m in re.findall(rb"^(\d{5}) The quick brown fox jumps over the lazy dog 0123456789$",
                                        log.replace(b"\r", b""), re.M)]
    if lines != list(range(FLOOD)):
        bad.append("%d of %d lines came whole" % (len(lines), FLOOD))
    if "sent all" not in far.notes:
        bad.append("the far side could not send")
    if "got near.bin True" not in far.notes:
        bad.append("what was sent did not arrive as it was")
    if files != FAR:
        bad.append("what was received is not what was sent")
    if not any(re.match(r"ATDT5551234;$", n) for n in far.notes):
        bad.append("the modem was not told to dial for the user")
    for b in bad:
        print("term: %s (%s)" % (b, far.notes))
    return bool(bad)

def read(path):
    if not os.path.exists(path):
        return b""
    with open(path, "rb") as f:
        return f.read()

def host(build, show):
    d = os.path.join(build, "smoke", "term-host")
    fd, slave = pty.openpty()
    tty.setraw(slave)
    prepare(d, os.ttyname(slave))
    far = Far(PtyLine(fd))
    far.start()
    env = {"HOME": d, "TERM": "vt100", "PATH": os.environ["PATH"], "TZ": "UTC",
           "GUSLIB": os.path.join(build, "gen"), "ASAN_OPTIONS": "detect_stack_use_after_return=1"}
    bad = smoke.on_pty([os.path.join(build, "host", "gus")], d, env, 24, steps(smoke.VT), show, 90, pace=True)
    far.stop = True
    far.join(5)
    bad = judge(far, read(os.path.join(d, "gus", "far.bin")), read(os.path.join(d, "gus", "term.txt"))) or bad
    os.close(slave)
    os.close(fd)
    return bad

def cmmc(build, show):
    sys.path.insert(0, os.path.join(HERE, "..", "..", "tests", "gate"))
    import g2rig
    work = os.path.join(build, "smoke", "term-cmmc")
    prepare(work + ".home", "/dev/ttyd1")
    files = {".gus/term.ini": read(os.path.join(work + ".home", ".gus", "term.ini")), "near.bin": NEAR,
             ".gus/gus.ini": INI.encode()}
    m = g2rig.Cmmc(build, os.path.join(work, "machine"))
    m.make(files)
    try:
        m.boot(int(time.time()))
        line = SimLine2(m.sim, g2rig.SimLine(m.sim, 1))
        far = Far(line)
        far.login = True
        far.start()

        def step(secs):
            """The machine runs, and what line 1 says reaches the far end."""
            s.pump(secs)
            line.got, m.sim.got[1] = line.got + m.sim.got[1], b""

        s = m.login(int(time.time()))
        for want, keys in steps(smoke.VT):
            t0 = s.line.clock()
            while not all(s.screen.shows(t) != isinstance(t, smoke.Gone)
                          for t in ((want,) if isinstance(want, str) else want)):
                if s.line.clock() - t0 > 120:
                    print(s.screen, "\nterm: never saw %r (%s)" % (want, far.notes))
                    return 1
                step(0.02)
            for _ in range(5):
                step(0.05)
            if show:
                print(s.screen, "\n%r" % (keys,), flush=True)
            s.line.send(keys)
            if keys.startswith(b"flood"):
                react(s, step)
        try:
            for _ in range(500):
                step(0.02)
        except g2rig.Died:
            pass
        status = m.leave()
        far.stop = True
        data = bytes.fromhex(re.sub(r"\s", "", m.sh("od -An -v -tx1 /mnt/home/gus/far.bin")))
        log = m.sh("cat /mnt/home/gus/term.txt", 300).encode()
    finally:
        m.shut()
    print("term: " + ", ".join(far.notes))
    if status:
        print("term: exit status %s" % status)
    return judge(far, data, log) or bool(status)

def react(s, step):
    """How long the menu takes to open while text pours in."""
    while not s.screen.shows("00080 The"):
        step(0.02)
    t = s.line.clock()
    s.line.send(MENU)
    while not s.screen.shows("Disconnect"):
        step(0.01)
    print("term: the menu opened after %.2f s in the middle of the flood" % (s.line.clock() - t))
    s.line.send(b"\033")
    while s.screen.shows("Disconnect"):
        step(0.02)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("target", choices=("host", "cmmc"))
    ap.add_argument("build")
    ap.add_argument("--show", action="store_true")
    a = ap.parse_args()
    bad = {"host": host, "cmmc": cmmc}[a.target](os.path.abspath(a.build), a.show)
    print("%s term (%s)" % ("FAILED:" if bad else "PASS", a.target))
    return bad

if __name__ == "__main__":
    sys.exit(main())
