#!/usr/bin/env python3
"""smoke.py -- runs the real gus program on a target and uses it.

    smoke.py host|cmmc|dos BUILDDIR

BUILDDIR is build/host, build/cmmc or build/dos. The program runs on a
terminal (host: a pty; cmmc: the console of NetBSD in the emulator; dos: a
pty under emu2). Keys are sent when a text has appeared, and what the program
sends is shown on a small terminal model. It must open the file manager, view
a file and leave with status 0 and the terminal as it was. On DOS another
session goes through Write, Find, Print and the file manager, for the overlays.
--show prints every screen.
"""
import argparse, codecs, fcntl, os, pty, re, select, shutil, struct, subprocess
import sys, termios, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import simrun

class Screen:
    """As much of a VT100 and of a colour terminal as GUS and emu2 use."""

    def __init__(self, cols, rows):
        self.cols, self.rows = cols, rows
        self.cell = [[" "] * cols for _ in range(rows)]
        self.x = self.y = 0
        self.top, self.bot = 0, rows - 1
        self.sgr = ""               # attributes in effect
        self.wrap = True
        self.graphics = False       # SO is in effect
        self.unknown = set()
        self.text = codecs.getincrementaldecoder("utf-8")("replace")
        self.rest = ""

    def row(self, y):
        return "".join(self.cell[y]).rstrip()

    def shows(self, s):
        return any(s.lower() in self.row(y).lower() for y in range(self.rows))

    def __str__(self):
        return "\n".join("|%-*s|" % (self.cols, self.row(y)) for y in range(self.rows))

    def scroll(self, n):
        for _ in range(abs(n)):
            if n > 0:
                del self.cell[self.top]
                self.cell.insert(self.bot, [" "] * self.cols)
            else:
                del self.cell[self.bot]
                self.cell.insert(self.top, [" "] * self.cols)

    def feed(self, data):
        s = self.rest + self.text.decode(data)
        i = 0
        while i < len(s):
            c = s[i]
            if c == "\033":
                m = re.compile(r"\033(?:\[([?>]?)([\d;]*)([@-~])|([()])(.)|([0-9A-Z=>]))").match(s, i)
                if not m:
                    if len(s) - i < 24:
                        break       # the end is still to come
                    self.unknown.add(s[i:i + 6])
                    i += 1
                    continue
                self.escape(m)
                i = m.end()
                continue
            i += 1
            if c == "\r":
                self.x = 0
            elif c == "\n":
                self.down()
            elif c == "\b":
                self.x = max(self.x - 1, 0)
            elif c == "\016":
                self.graphics = True
            elif c == "\017":
                self.graphics = False
            elif c >= " ":
                if self.x == self.cols and self.wrap:
                    self.x = 0
                    self.down()
                self.x = min(self.x, self.cols - 1)
                self.cell[self.y][self.x] = "#" if self.graphics and c >= "_" else c
                self.x += 1
        self.rest = s[i:]

    def down(self):
        if self.y == self.bot:
            self.scroll(1)
        elif self.y < self.rows - 1:
            self.y += 1

    def escape(self, m):
        private, args, final, _, _, short = m.groups()
        if short:
            if short == "M":
                if self.y == self.top:
                    self.scroll(-1)
                else:
                    self.y = max(self.y - 1, 0)
            elif short in "DE":
                self.down()
            return
        if final is None:
            return
        n = [int(a) if a else 0 for a in args.split(";")]
        one = max(n[0], 1)
        self.x = min(self.x, self.cols - 1)
        if private:
            if n[0] == 7:
                self.wrap = final == "h"
        elif final in "Hf":
            self.y = min(one, self.rows) - 1
            self.x = min(max(n[1] if len(n) > 1 else 1, 1), self.cols) - 1
        elif final in "ABCD":
            dx, dy = {"A": (0, -1), "B": (0, 1), "C": (1, 0), "D": (-1, 0)}[final]
            self.x = min(max(self.x + dx * one, 0), self.cols - 1)
            self.y = min(max(self.y + dy * one, 0), self.rows - 1)
        elif final == "K" and n[0] == 0:
            self.cell[self.y][self.x:] = [" "] * (self.cols - self.x)
        elif final == "J" and n[0] in (0, 2):
            first = self.y + 1 if n[0] == 0 else 0
            if n[0] == 0:
                self.cell[self.y][self.x:] = [" "] * (self.cols - self.x)
            for y in range(first, self.rows):
                self.cell[y] = [" "] * self.cols
        elif final == "m":
            self.sgr = "" if args in ("", "0") else self.sgr + args
        elif final == "r":
            self.top = one - 1
            self.bot = (n[1] if len(n) > 1 and n[1] else self.rows) - 1
            self.x = self.y = 0
        elif final not in "hl":
            self.unknown.add(m.group(0)[1:])

class Smoke:
    """Sends the keys of a step when its text is on the screen. A step is
    (text, keys); text may be a tuple of texts that must all be there."""

    def __init__(self, screen, steps, write, show):
        self.screen, self.steps, self.write = screen, list(steps), write
        self.show, self.raw, self.quiet = show, b"", 0

    def output(self, data):
        self.raw += data
        self.screen.feed(data)
        if data:
            self.quiet = 0
            return
        # Silent for a moment: the program waits for a key.
        self.quiet += 1
        if not self.steps or self.quiet < 2:
            return
        want, keys = self.steps[0]
        if all(self.screen.shows(t) for t in ((want,) if isinstance(want, str) else want)):
            if self.show:
                print(self.screen, "\n%r" % (keys,), flush=True)
            self.steps.pop(0)
            self.quiet = 0
            self.write(keys)

    def failed(self, status):
        """Reports what went wrong. Returns 1 if anything did."""
        bad = []
        if self.steps:
            bad.append("never saw %r" % (self.steps[0][0],))
        if status != 0:
            bad.append("exit status %d" % status)
        if self.screen.sgr or not self.screen.wrap or self.screen.graphics or \
           (self.screen.top, self.screen.bot) != (0, self.screen.rows - 1):
            bad.append("the terminal was not put back in order")
        if self.screen.unknown:
            bad.append("unknown sequences %s" % sorted(self.screen.unknown))
        for b in bad:
            print("smoke: " + b)
        if bad:
            print(self.screen)
        return 1 if bad else 0

NOTES = "Notes for the smoke test\nsecond line of the notes\n"

def scenario(k):
    """Home, file manager, viewer, File menu, Exit."""
    return [
        (("GUS Desk", "Recent documents", "(none)"), k["files"]),
        (("File Manager", "notes.txt", "letters"), b"not"),
        ("entries", k["view"]),
        (("View NOTES.TXT", "second line of the notes", "bytes"), b"h"),
        (("4E 6F 74 65 73", "00000010"), b"q"),
        ("letters", k["menu"]),
        ("File", k["down"]),
        (("Open Entry", "Exit"), b"x"),
    ]

# Only on Unix: a command of the system on the whole screen, and back.
RUN = [
    (("GUS Desk", "Recent documents"), b"\033r"),
    ("Run Command", b"echo smoke-$((40+2))\r"),
    (("smoke-42", "Press any key"), b" "),
]

VT = {"files": b"\033a", "view": b"\0333", "menu": b"\033OP", "down": b"\033[B"}
PC = {"files": b"\033a", "view": b"\033OR", "menu": b"\033[21~", "down": b"\033[B"}

# Only on DOS: a session that needs most overlays of GUS.EXE in turn.
OVERLAYS = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", b"Some words to print, some to find."),
    ("some to find.", b"\x06"),
    (("Find what", "Match case"), b"words\r"),
    ("end of the document is reached", b"y"),
    ("Col 11", b"\x10"),
    (("Print as", "From page"), b"OUT.PS\r"),
    ("Printed", PC["files"]),
    (("File Manager", "OUT.PS"), b"\033x"),
    ("Save the changes", b"n"),
]
MOST_LOADS = 100                # it took 62: more means that they thrash

def overlays(build, d, argv, env, show):
    """Runs OVERLAYS, looks at what it printed and counts the loads."""
    log = os.path.join(d, "log")
    env = dict(env, EMU2_DEBUG="dos", EMU2_DEBUG_NAME=log)
    if on_pty(argv, d, env, 25, OVERLAYS, show, 60):
        return 1
    with open(os.path.join(d, "out.ps"), "rb") as f:
        out = f.read()
    if not out.startswith(b"%!PS") or b"%%EOF" not in out[-16:]:
        print("smoke: OUT.PS is not a complete PostScript file")
        return 1
    ovl = os.path.join(HERE, "..", "..", "mk", "ovl.py")
    r = subprocess.run([sys.executable, ovl, "loads", argv[1], os.path.join(build, "gus.map"),
                        log + "-dos.0.log"], cwd=d, stdout=subprocess.PIPE, text=True)
    m = re.match(r"(\d+) loads of \d+ sections", r.stdout)
    print("overlays: " + (m.group(0) if m else "not counted"))
    if not m or not 0 < int(m.group(1)) <= MOST_LOADS:
        print("smoke: 1 to %d loads expected: %s" % (MOST_LOADS, r.stdout))
        return 1
    return 0

def make_files(d):
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "letters"))
    with open(os.path.join(d, "notes.txt"), "w") as f:
        f.write(NOTES)

def on_pty(argv, cwd, env, rows, steps, show, timeout):
    """Runs a program on a pty of its own. Returns 1 if the test failed."""
    # The slave stays open here, so that its modes can be read in the end.
    fd, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, 80, 0, 0))
    before = termios.tcgetattr(slave)
    p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=slave, stdout=slave, stderr=slave,
                         start_new_session=True,
                         preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
    t = Smoke(Screen(80, rows), steps, lambda b: os.write(fd, b), show)
    t0, status = time.time(), None
    while status is None and time.time() - t0 < timeout:
        ready = select.select([fd], [], [], 0.1)[0]
        t.output(os.read(fd, 65536) if ready else b"")
        if not ready:
            status = p.poll()
    if status is None:
        print("smoke: the program did not end")
        p.kill()
        status = p.wait()
    bad = t.failed(status)
    if termios.tcgetattr(slave) != before:
        print("smoke: the modes of the terminal changed")
        bad = 1
    os.close(slave)
    os.close(fd)
    return bad

def host(build, show):
    d = os.path.join(build, "smoke")
    make_files(d)
    env = {"HOME": d, "TERM": "vt100", "PATH": os.environ["PATH"], "TZ": "UTC",
           "GUSLIB": os.path.join(build, "..", "gen")}
    return on_pty([os.path.join(build, "gus")], d, env, 24, RUN + scenario(VT), show, 30)

def dos(build, show):
    d = os.path.join(build, "smoke")
    make_files(d)
    shutil.copy(os.path.join(build, "gus.exe"), os.path.join(d, "GUS.EXE"))
    shutil.copy(os.path.join(build, "..", "gen", "gus.hlp"), os.path.join(d, "GUS.HLP"))
    emu = os.path.abspath(os.environ.get("EMU2", "emu2"))
    env = {"EMU2_DRIVE_C": d, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\",
           "TERM": "xterm", "PATH": os.environ["PATH"], "HOME": d}
    if on_pty([emu, "GUS.EXE"], d, env, 25, scenario(PC), show, 60):
        return 1
    # Alt+X leaves from anywhere.
    if on_pty([emu, "GUS.EXE"], d, env, 25,
              [("GUS Desk", PC["files"]), ("File Manager", b"\033x")], show, 60):
        return 1
    return overlays(build, d, [emu, "GUS.EXE"], env, show)

def cmmc(build, show):
    stage = os.path.join(build, "smoke")
    shutil.rmtree(stage, ignore_errors=True)
    for d in ("bin", "lib"):
        os.makedirs(os.path.join(stage, d))
    make_files(os.path.join(stage, "home"))
    shutil.copy(os.path.join(build, "gus"), os.path.join(stage, "bin"))
    shutil.copy(os.path.join(build, "..", "gen", "gus.hlp"), os.path.join(stage, "lib"))
    if not simrun.pack(stage, stage + ".fs"):
        return 1
    guest = simrun.start(stage + ".fs")
    if guest is None:
        return 1
    try:
        t = Smoke(Screen(80, 24), RUN + scenario(VT), lambda b: os.write(guest[1], b), show)
        status = simrun.run(guest, "cd /mnt/home; a=`stty -g`; "
                            "TERM=vt100 GUSLIB=/mnt/lib HOME=/mnt/home /mnt/bin/gus; rc=$?; "
                            "[ \"$a\" = \"`stty -g`\" ] || exit 9; exit $rc",
                            240, t.output)
    finally:
        simrun.stop(guest)
    return t.failed(status)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("target", choices=("host", "cmmc", "dos"))
    ap.add_argument("build")
    ap.add_argument("--show", action="store_true")
    a = ap.parse_args()
    bad = {"host": host, "cmmc": cmmc, "dos": dos}[a.target](os.path.abspath(a.build), a.show)
    print("%s smoke (%s)" % ("FAILED:" if bad else "PASS", a.target))
    return bad

if __name__ == "__main__":
    sys.exit(main())
