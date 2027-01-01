"""g2rig.py -- for gate G2: a user's session with GUS on each target.

Host, Dos and Cmmc are machines: they have a home directory that stays from one
session to the next, start GUS on a terminal (login() gives a Session), can lose
their power, and give back the files of the home directory. A Session presses
keys by their names and waits for texts on the screen; it never sleeps for a
fixed time. All times are in seconds of the machine: on the CMMC-68 counted in
its cycles (see g2shim.c), so they do not depend on the build host.
"""
import collections, fcntl, mmap, os, pty, re, select, shutil, signal, struct
import subprocess, sys, tarfile, termios, time, tty

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(TOP, "tools", "rig"))
import simrun, smoke

MHZ = 8e6
TICK = int(0.02 * MHZ)          # the CMMC-68 runs in steps of this many cycles


class Bad(Exception):
    """A check that failed."""


class Stuck(Bad):
    """Something that never came to the screen."""


class Died(Bad):
    """The program ended by itself."""


def need(ok, what):
    if not ok:
        raise Bad(what)


# ---------------------------------------------------------------- keys

FKEY = {1: "11", 2: "12", 3: "13", 4: "14", 5: "15", 6: "17", 7: "18", 8: "19", 9: "20",
        10: "21", 11: "23", 12: "24"}
ARROW = {"Up": "A", "Down": "B", "Right": "C", "Left": "D", "Home": "H", "End": "F"}
PAGE = {"Ins": 2, "Del": 3, "PgUp": 5, "PgDn": 6}
# On a VT100, as the help says.
VT = {"Menu": "\033OP", "Help": "\033OQ", "Extend": "\033OR", "Palette": "\033OS",
      "Home": "\033(", "End": "\033)", "PgUp": "\033\033[A", "PgDn": "\033\033[B",
      "Ctrl+Home": "\033<", "Ctrl+End": "\033>", "Del": "\x04", "F6": "\033|",
      "Ctrl+F4": "\x17", "Save": "\033-", "Next": "\033\t"}
PC = {"Menu": "F10", "Help": "F1", "Extend": "F8", "Palette": "Alt+F10", "Next": "Ctrl+F6", "Save": "Ctrl+S"}
SHIFTED = set('!"#$%&()*+:<>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ^_{|}~')


class NoKey(Exception):
    """The terminal cannot send this key."""


def encode(key, term):
    """The bytes of a key by its name, such as Ctrl+B, Save, Alt+#, F7 or PgDn."""
    if key in ("Enter", "Tab", "Esc", "Bksp", "Space"):
        return {"Enter": b"\r", "Tab": b"\t", "Esc": b"\033", "Bksp": b"\x7f",
                "Space": b" "}[key]
    if term == "vt100":
        if key in VT:
            return VT[key].encode()
        m = re.match(r"F(\d)$", key)
        if m:
            return b"\033" + m.group(1).encode()
        if key == "Shift+Tab":
            raise NoKey(key)
    elif key in PC:
        return encode(PC[key], term)
    mod, k = 0, key
    while True:
        m = re.match(r"(Shift|Alt|Ctrl)\+(.+)$", k)
        if not m:
            break
        mod |= {"Shift": 1, "Alt": 2, "Ctrl": 4}[m.group(1)]
        k = m.group(2)
    if term == "dos" and key == "Home":
        raise NoKey(key)                # emu2 makes Shift+F4 of it
    if len(k) == 1:
        if mod == 4:
            return bytes([ord(k.upper()) & 31])
        if mod == 2:
            if term == "dos" and (k in SHIFTED or k.isdigit()):
                raise NoKey(key)
            return b"\033" + k.encode()
        if mod == 0:
            return k.encode()
        raise NoKey(key)
    if term == "vt100" and mod not in (0, 2):
        raise NoKey(key)
    if k in ARROW:
        if term == "vt100" and mod == 2:
            return b"\033\033[" + ARROW[k].encode()
        return ("\033[1;%d%s" % (mod + 1, ARROW[k]) if mod else "\033[" + ARROW[k]).encode()
    if k == "Tab" and mod == 1:
        return b"\033[Z"
    if k == "Enter" and mod == 2 and term != "dos":
        return b"\033\r"
    n = PAGE.get(k) or (k[0] == "F" and k[1:].isdigit() and FKEY[int(k[1:])])
    if n and term != "vt100":
        return ("\033[%s;%d~" % (n, mod + 1) if mod else "\033[%s~" % n).encode()
    raise NoKey(key)


# ---------------------------------------------------------------- the screen

class Cell(str):
    """A character on the screen that knows how it was drawn."""
    attr = ""


class Screen(smoke.Screen):
    """The terminal of smoke.py, with what an xterm knows in addition."""
    attr = ""

    def drawn(self, c):
        c = Cell(c)
        c.attr = self.attr
        return c

    def look(self, x, y):
        """The attributes of a character, such as ;7 for a reverse one."""
        return getattr(self.cell[y][x], "attr", "")

    def escape(self, m):
        private, args, final = m.group(1), m.group(2), m.group(3)
        if final == "m":
            self.attr = "" if args in ("", "0") else args if args[0] in "0;" else self.attr + ";" + args
        n = max(int(args.split(";")[0] or 0), 1) if final and args is not None else 1
        if final and not private and final in "@PXLMGd":
            row = self.cell[self.y]
            if final == "P":
                self.cell[self.y] = (row[:self.x] + row[self.x + n:] + [" "] * n)[:self.cols]
            elif final == "@":
                self.cell[self.y] = (row[:self.x] + [" "] * n + row[self.x:])[:self.cols]
            elif final == "X":
                row[self.x:self.x + n] = [" "] * min(n, self.cols - self.x)
            elif final == "G":
                self.x = min(n, self.cols) - 1
            elif final == "d":
                self.y = min(n, self.rows) - 1
            elif self.top <= self.y <= self.bot:
                for _ in range(n):
                    if final == "L":
                        del self.cell[self.bot]
                        self.cell.insert(self.y, [" "] * self.cols)
                    else:
                        del self.cell[self.y]
                        self.cell.insert(self.bot, [" "] * self.cols)
            return
        smoke.Screen.escape(self, m)

    def text(self):
        return "\n".join(self.row(y) for y in range(self.rows))

    def shows(self, s):
        """Without regard to case: a heading is in capitals where there are no
        other letters for it, and so are the names of files on DOS. What needs
        the letters as they are looks at the rows itself."""
        return self.find(s) >= 0

    def find(self, s):
        """The row that shows s, or -1."""
        return next((y for y in range(self.rows) if s.lower() in self.row(y).lower()), -1)


# smoke.Screen keeps its decoder in self.text: a method cannot have that name.
def _text(scr):
    return "\n".join(scr.row(y) for y in range(scr.rows))


del Screen.text


class Gone(str):
    """In the place of a text: one that must not be on the screen (any more)."""


def boxed(scr):
    """A box with the button OK. In a dialog the button of Enter has two marks at
    each side; in a message box, where Enter presses the one with the cursor, each
    button has one."""
    return any(re.search(r"OK  [ >]>", scr.row(y)) for y in range(scr.rows))


def refused(scr):
    """The message for a key that would change a document open for reading only. It
    has the whole line; the state of such a document is at its end."""
    return scr.row(scr.rows - 1).strip() == "Read only"


def saved(scr):
    """For wait(): the message "Saved ..." or, when it has gone, the state at the
    end of the last line. "Not saved" is neither."""
    return re.search(r"^ ?Saved | Saved$", scr.row(scr.rows - 1)) is not None


class Session:
    """A user at a terminal. line has send(bytes), pump(seconds) -> bytes or
    None when the program has ended, clock(), and what is said at Line."""

    def __init__(self, line, term, rows, log):
        self.line, self.term, self.log = line, term, log
        self.screen = Screen(80, rows)
        self.dead = False
        self.nin = self.nout = 0
        self.last_out = line.clock()
        self.last_key = None
        self.waits = []         # (seconds, what the user did)
        self.echo = []          # seconds from a typed character to its echo
        self.doing = ""
        self.bursts, self.sent_at = [], 0       # bytes to the terminal, key by key
        self.keep = b""

    # ---- output ----
    def pump(self, secs):
        """Lets the machine run and shows what it wrote. True if it did."""
        if self.dead:
            raise Died("the program has ended:\n%s" % self.screen)
        data = self.line.pump(secs)
        if data is None:
            self.dead = True
            raise Died("the program ended by itself:\n%s" % self.screen)
        if data:
            self.nout += len(data)
            self.last_out = self.line.last_out()
            self.screen.feed(data)
            if self.screen.reply:
                self.line.send(self.screen.reply)
                self.screen.reply = b""
            self.keep = (self.keep + data)[-4000:]
            if self.log:
                self.log.write(data)
                self.log.flush()
        return bool(data)

    def text(self):
        return _text(self.screen)

    def sees(self, *want):
        """Texts, Gone(texts), and functions that look at the screen."""
        return all(t(self.screen) if callable(t) else self.screen.shows(t) != isinstance(t, Gone)
                   for t in want)

    limit = 1e9                 # no wait takes longer (for debugging)

    def wait(self, *want, secs=60, what=None, error=False):
        """Waits until all texts are on the screen, and those in Gone() are not.
        error: a box with an error may be there."""
        t0 = self.line.clock()
        secs = min(secs, self.limit)
        while not self.sees(*want):
            if self.line.clock() - t0 > secs:
                raise Stuck("%swaited %d s for %s" % (
                    self.doing and self.doing + ": ", secs, " and ".join(
                        "a condition" if callable(t) else
                        ("the end of %r" if isinstance(t, Gone) else "%r") % str(t) for t in want
                        if not self.sees(t))))
            self.pump(self.line.step)
            if not error and self.screen.shows(" Error ") and not any("Error" in str(t) for t in want):
                self.settle()
                raise Stuck("%san error box:\n%s" % (self.doing and self.doing + ": ", self.text()))
        if self.last_key is not None and what is not False:
            t = max(self.last_out, self.line.key_time()) - self.line.key_time()
            self.waits.append((t, "%s%s" % (what or self.last_key, self.doing and " (%s)" % self.doing)))
        self.last_key = None

    def settle(self, quiet=None, secs=60):
        """Waits until the program has been silent for a moment."""
        quiet = quiet or self.line.quiet
        t0 = self.line.clock()
        since = t0
        while self.line.busy() or self.line.clock() - since < quiet:
            if self.pump(self.line.step):
                since = self.line.clock()
            if self.line.clock() - t0 > secs:
                raise Stuck("the screen did not come to rest in %d s" % secs)
        return self

    # ---- input ----
    def send(self, data, name):
        self.bursts.append(self.nout - self.sent_at)    # what the last key brought
        self.sent_at = self.nout
        self.nin += len(data)
        self.last_key = name
        self.line.send(data)

    def key(self, *names):
        """Presses keys, one after the other, each when the last one is done."""
        for i, k in enumerate(names):
            if i:
                self.settle()
            data = encode(k, self.term)
            if self.term == "dos" and data[:1] == b"\033":
                # emu2 takes ESC and what follows apart if more keys are waiting.
                self.settle()
                self.send(data, k)
                try:
                    self.settle()
                except Died:            # it was the key to leave: the next look tells
                    pass
            else:
                self.send(data, k)
        return self

    def can(self, key):
        try:
            encode(key, self.term)
            return True
        except NoKey:
            return False

    def type(self, text):
        """Types text at the speed of the line's typist."""
        for part in re.findall(r"(?s).{1,60}", text):
            t = self.line.typed(part.encode())
            self.nin += len(part)
            self.last_key = "typing"
            while self.line.busy():
                self.pump(self.line.step)
            self.echo += self.line.echo(t)
        return self

    def palette(self, command, *want, secs=60):
        """Runs a command by its name from the command palette."""
        self.key("Palette")
        self.wait("Command Palette", what=False)
        self.type(command)
        self.wait(command[-30:], what=False)
        self.settle()
        self.send(b"\r", command)
        self.wait(Gone("Command:"), what=False)
        if want:
            self.last_key = command
            self.wait(*want, secs=secs)
        else:
            self.settle()
        return self

    def radio(self, text):
        """Moves to the radio button with this text, wherever it is."""
        def on():
            y = self.screen.find(text)
            need(y >= 0, "there is no choice %r:\n%s" % (text, self.screen))
            return "(*) " + text in self.screen.row(y)
        for _ in range(12):
            if on():
                return self
            self.key("Down")
            self.settle()
        raise Bad("the choice %r cannot be reached:\n%s" % (text, self.screen))

    def menu(self, title, *path):
        """Chooses from the menu bar: the letter of the menu, then those of the
        lines."""
        self.key("Alt+" + title)
        for p in path:
            self.settle()
            self.send(p.encode(), "menu " + title + " " + " ".join(path))
        return self


# ---------------------------------------------------------------- machines

def rmtree(d):
    shutil.rmtree(d, ignore_errors=True)


def orphan():
    """Before exec: the program must not outlive the gate."""
    import ctypes
    ctypes.CDLL(None).prctl(1, signal.SIGKILL)      # PR_SET_PDEATHSIG


def on_tty():
    orphan()
    fcntl.ioctl(0, termios.TIOCSCTTY, 0)


class PtyLine:
    """A program of this host on a pty of its own."""
    step, quiet = 0.02, 0.15

    def __init__(self, argv, cwd, env, rows):
        self.fd, self.slave = pty.openpty()
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, 80, 0, 0))
        self.before = termios.tcgetattr(self.slave)
        self.p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=self.slave, stdout=self.slave,
                                  stderr=self.slave, start_new_session=True,
                                  preexec_fn=on_tty)
        self.t0 = time.time()
        self.out = self.key = 0.0
        self.queue = b""

    def clock(self):
        return time.time() - self.t0

    def last_out(self):
        return self.out

    def key_time(self):
        return self.key

    def busy(self):
        return bool(self.queue)

    def send(self, data):
        while self.queue:       # typed before, still to go
            os.write(self.fd, self.queue[:16])
            self.queue = self.queue[16:]
        self.key = self.clock()
        os.write(self.fd, data)

    def typed(self, data):
        self.queue += data
        return self.clock()

    def echo(self, since):
        return []

    def pump(self, secs):
        if self.queue:          # no more than fits a PC's keyboard buffer
            self.key = self.clock()
            os.write(self.fd, self.queue[:12])
            self.queue = self.queue[12:]
        got = b""
        if select.select([self.fd], [], [], secs)[0]:
            got = os.read(self.fd, 65536)
            self.out = self.clock()
        elif self.p.poll() is not None:
            return None
        return got

    def kill(self):
        if self.p.poll() is None:
            os.killpg(self.p.pid, signal.SIGKILL)
        self.p.wait()

    def close(self):
        self.kill()
        for f in (self.fd, self.slave):
            os.close(f)


def shim(build):
    """The library that keeps the time, built when it is needed."""
    src, lib = os.path.join(HERE, "g2shim.c"), os.path.join(build, "g2shim.so")
    if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(src):
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-o", lib + ".new", src, "-ldl"], check=True)
        os.replace(lib + ".new", lib)
    return lib


class Machine:
    """What Host and Dos have in common: a home that is a directory here."""

    def __init__(self, build, work):
        self.build, self.work = build, work
        os.makedirs(os.path.dirname(work), exist_ok=True)
        self.lock = open(work + ".lock", "w")   # two runs in one place spoil each other
        try:
            fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            sys.exit("%s is in use by another run of the gate" % work)
        self.home = os.path.join(work, "home")
        self.line = None
        self.die = None         # where the power fails: G2_DIE of g2shim.c
        self.envs = {}          # more of the environment (Unix)

    def make(self, files):
        """An empty machine, with files (name -> bytes) for the user."""
        rmtree(self.work)
        os.makedirs(self.home)
        self.put(files)

    def put(self, files):
        for name, data in files.items():
            path = os.path.join(self.home, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
            if name.startswith("bin/"):
                os.chmod(path, 0o755)

    def save(self, to):
        rmtree(to)
        shutil.copytree(self.home, to, symlinks=True)

    def load(self, frm):
        rmtree(self.work)
        os.makedirs(self.work)
        shutil.copytree(frm, self.home, symlinks=True)

    def cut_power(self):
        self.line.kill()
        self.line.close()
        self.line = None

    def leave(self):
        """After the program has ended: its exit status."""
        rc = self.line.p.wait()
        same = termios.tcgetattr(self.line.slave) == self.line.before
        self.line.close()
        self.line = None
        return rc if same else "the terminal was not put back in order"

    def shut(self):
        if self.line:
            self.cut_power()

    def files(self):
        """All files of the user: name -> bytes, names in small letters."""
        got = {}
        for root, _, names in os.walk(self.home):
            for n in names:
                p = os.path.join(root, n)
                if os.path.isfile(p):
                    with open(p, "rb") as f:
                        got[os.path.relpath(p, self.home).lower()] = f.read()
        return got


class Host(Machine):
    name, term, rows = "host", "vt100", 24
    docs = "gus/"

    def env(self, when):
        return dict({"HOME": self.home, "TERM": {"dos": "xterm"}.get(self.term, self.term), "TZ": "UTC",
                "GUSLIB": os.path.join(self.build, "gen"), "PATH": os.environ["PATH"],
                "TMPDIR": self.work, "G2_TIME": str(when), "LD_PRELOAD": shim(self.build),
                "GUSLPR": "cat > '%s/lp.out'" % self.home, "G2_DIE": self.die or "", "ASAN_OPTIONS": "verify_asan_link_order=0:detect_leaks=0", "LOGNAME": "chris"}, **self.envs)

    def login(self, when, args=(), log=None):
        self.line = PtyLine([os.path.join(self.build, "host", "bin", "gus")] + list(args),
                            self.home, self.env(when), self.rows)
        return Session(self.line, self.term, self.rows, log)

    def batch(self, when, args, stdin=b""):
        r = subprocess.run([os.path.join(self.build, "host", "bin", "gus")] + args, cwd=self.home,
                           env=self.env(when), input=stdin, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=120)
        return r.returncode, r.stdout.decode(errors="replace")


class Dos(Machine):
    name, term, rows = "dos", "dos", 25
    docs = "gusdata/"

    def __init__(self, build, work):
        Machine.__init__(self, build, work)
        self.emu = os.environ.get("EMU2") or os.path.join(TOP, ".tools", "emu2", "emu2")

    def install(self):
        for f, to in (("dos/gus.exe", "GUS.EXE"), ("gendos/gus.hlp", "GUS.HLP"),
                      ("gen/english.gsd", "ENGLISH.GSD")):
            shutil.copy(os.path.join(self.build, f), os.path.join(self.home, to))
        os.makedirs(os.path.join(self.home, "TMPL"), exist_ok=True)
        for f in os.listdir(os.path.join(self.build, "gen", "tmpl")):
            shutil.copy(os.path.join(self.build, "gen", "tmpl", f), os.path.join(self.home, "TMPL", f.upper()))

    def load(self, frm):
        """What a day left, with the program of this build."""
        Machine.load(self, frm)
        self.install()

    def put(self, files):
        self.install()
        Machine.put(self, {n.upper(): d for n, d in files.items()})

    def env(self, when):
        # The debugger's log goes beside the drive, not on it.
        return {"EMU2_DRIVE_C": self.home, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\",
                "TERM": "xterm", "PATH": os.environ["PATH"], "HOME": self.home, "TZ": "UTC",
                "G2_TIME": str(when), "LD_PRELOAD": shim(self.build), "G2_DIE": self.die or ""}

    def login(self, when, args=(), log=None):
        env = self.env(when)
        self.trace = os.path.join(self.work, "trace")
        for n in os.listdir(self.work):
            if n.startswith("trace"):
                os.remove(os.path.join(self.work, n))
        env.update(EMU2_DEBUG="dos", EMU2_DEBUG_NAME=self.trace)
        self.line = PtyLine([self.emu, "GUS.EXE"] + list(args), self.home, env, self.rows)
        self.line.quiet = 0.25
        return Session(self.line, self.term, self.rows, log)

    def loads(self):
        """Overlay sections loaded in the session."""
        sys.path.insert(0, os.path.join(TOP, "tools", "mk"))
        import ovl
        image = ovl.Image(os.path.join(self.home, "GUS.EXE"), os.path.join(self.build, "dos", "gus.map"))
        try:
            with open(self.trace + "-dos.0.log", "rb") as f:
                return len(image.loads_in(f.read().decode("latin-1")))
        except OSError:
            return 0

    def free(self):
        """What DOS has left when the program is loaded: heap, overlay area and
        buffers come out of it."""
        with open(self.trace + "-dos.0.log", "rb") as f:
            m = re.search(rb"BX=FFFF.*\n\tnot enough memory, max=\$([0-9a-fA-F]+) paragraphs", f.read())
        return int(m.group(1), 16) * 16 if m else 0

    def batch(self, when, args, stdin=b""):
        r = subprocess.run([self.emu, "GUS.EXE"] + args, cwd=self.home, env=self.env(when),
                           input=stdin, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        return r.returncode, r.stdout.decode(errors="replace").replace("\r\n", "\n")


# ---- the CMMC-68 ----

RING, LINES = 65536, 5
LINE = 8 * (5 + 2 * RING)


class Sim:
    """The emulator with its four serial lines, run step by step."""

    def __init__(self, build, work, args):
        sim = os.environ.get("SIM") or os.path.expanduser("~/git/cmmc-68/emu/cmmc-68/build/sim")
        boot = os.environ.get("NBIMAGE") or os.path.expanduser(
            "~/git/cmmc-68-netbsd/obj/image/cmmc68-mram.bin")
        path = os.path.join(work, "time.shm")
        with open(path, "wb") as f:
            f.truncate(24 + LINES * LINE)
        self.f = open(path, "r+b")
        self.m = mmap.mmap(self.f.fileno(), 0)
        self.put(8, TICK)
        out = subprocess.run(["nm", sim], stdout=subprocess.PIPE, text=True, check=True).stdout
        at = re.search(r"^([0-9a-f]+) \w g_cycles_done$", out, re.M)
        need(at, "%s has no counter g_cycles_done" % sim)
        env = dict(os.environ, LD_PRELOAD=shim(build), G2_SHM=path, G2_CYCLES=at.group(1))
        self.p = subprocess.Popen([sim, "-log", "none"] + simrun.lane_args(sim) + list(args) + [boot], env=env,
                                  stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, preexec_fn=orphan)
        buf = b""
        n = 4 if "-duart2" in args else 2
        t0 = time.time()
        while len(re.findall(rb"DUART2? Channel [AB] PTY: /dev/pts/\d+\s", buf)) < n:
            need(time.time() - t0 < 10 and self.p.poll() is None, "the emulator did not start: %r" % buf)
            if select.select([self.p.stdout], [], [], 0.2)[0]:
                buf += os.read(self.p.stdout.fileno(), 4096)
        self.fds = []
        for name in re.findall(rb"DUART2? Channel [AB] PTY: (/dev/pts/\d+)", buf):
            fd = os.open(name, os.O_RDWR | os.O_NOCTTY)
            tty.setraw(fd)
            self.fds.append(fd)
        self.got = [b""] * n    # output that its line has not asked for yet
        self.taken = [0] * n
        self.all = [bytearray() for _ in range(n)]
        self.sent = [0] * n
        self.mark = [0] * n

    def get(self, at):
        return struct.unpack_from("<Q", self.m, at)[0]

    def put(self, at, v):
        struct.pack_into("<Q", self.m, at, v)

    def field(self, line, n):
        return 24 + line * LINE + 8 * n

    def now(self):
        return self.get(0)

    def run(self, cycles):
        """Lets the machine run for so many cycles, or up to its next step."""
        to = self.now() + cycles
        self.put(8, to)
        while self.get(0) < to:
            self.drain(0.0003)
            if self.p.poll() is not None:
                raise Died("the emulator ended, status %d" % self.p.returncode)
        self.drain(0)

    def drain(self, secs):
        for fd in select.select(self.fds, [], [], secs)[0]:
            i = self.fds.index(fd)
            d = os.read(fd, 65536)
            self.got[i] += d
            self.all[i] += d
            self.taken[i] += len(d)

    def kill(self):
        if self.p.poll() is None:
            self.p.kill()
        self.p.wait()
        self.p.stdout.close()
        for fd in self.fds:
            os.close(fd)
        self.m.close()
        self.f.close()


class SimLine:
    """One of the serial lines."""
    step, quiet = 0.02, 0.3
    typist = 0.09               # seconds between two characters: 11 a second

    def __init__(self, sim, n):
        self.sim, self.n = sim, n
        self.ended = None       # a text that means that the program has ended
        self.tail = b""

    def clock(self):
        return self.sim.now() / MHZ

    def _time(self, ring, count):
        if count <= 0:
            return 0
        return self.sim.get(self.sim.field(self.n, 5 + ring * RING + (count - 1) % RING)) / MHZ

    def last_out(self):
        return self._time(1, self.sim.taken[self.n])

    def key_time(self):
        return self._time(0, self.sim.get(self.sim.field(self.n, 3)))

    def busy(self):
        return self.sim.get(self.sim.field(self.n, 3)) < self.sim.sent[self.n]

    def send(self, data, gap=0.001):
        while self.busy():
            self.sim.run(TICK)
        self.sim.put(self.sim.field(self.n, 1), int(gap * MHZ))
        self.sim.put(self.sim.field(self.n, 2), 0)
        os.write(self.sim.fds[self.n], data)
        self.sim.sent[self.n] += len(data)

    def typed(self, data):
        at = self.sim.sent[self.n]
        while self.busy():
            self.sim.run(TICK)
        before = self.sim.taken[self.n]
        self.send(data, self.typist)
        self.last = data
        return at, before

    def echo(self, since):
        """For each character typed, how long until it was sent to the terminal.
        One that is not found, as it waits for the end of a word or stood there
        already, is left out."""
        at, out = since
        got = []
        for i, c in enumerate(self.last):
            t = self._time(0, at + i + 1)
            while out < self.sim.taken[self.n] and self._time(1, out + 1) < t:
                out += 1
            j = self.sim.all[self.n].find(c, out)
            if c > 32 and j >= 0:
                got.append(self._time(1, j + 1) - t)
                out = j + 1
        return got

    def pump(self, secs):
        self.sim.run(int(secs * MHZ))
        d, self.sim.got[self.n] = self.sim.got[self.n], b""
        if self.ended:          # it may come in two pieces
            self.tail = (self.tail + d)[-200:]
            if re.search(re.escape(self.ended) + rb"\d+\r", self.tail):
                return None
        return d


class Cmmc(Machine):
    """NetBSD on the CMMC-68, its disk an image file. The user's home is /mnt/home."""
    name, term, rows = "cmmc", "vt100", 24
    docs = "gus/"

    def __init__(self, build, work):
        Machine.__init__(self, build, work)
        self.image = os.path.join(work, "disk.img")
        self.sim = None
        self.extra = ()         # more arguments for the emulator
        self.size = "48m"

    def make(self, files):
        rmtree(self.work)
        stage = os.path.join(self.work, "stage")
        for d in ("bin", "lib", "home"):
            os.makedirs(os.path.join(stage, d))
        shutil.copy(os.path.join(self.build, "cmmc", "gus"), os.path.join(stage, "bin"))
        for f in ("gus.hlp", "english.gsd", "english.gth", "english.phr"):
            shutil.copy(os.path.join(self.build, "gen", f), os.path.join(stage, "lib"))
        shutil.copytree(os.path.join(self.build, "gen", "tmpl"), os.path.join(stage, "lib", "tmpl"))
        self.home = os.path.join(stage, "home")
        Machine.put(self, files)
        need(simrun.pack(stage, self.image, self.size), "cannot make the disk image")

    def put(self, files):
        """More files for the user: by the tape of the second disk, at the next start."""
        self.new = files

    def save(self, to):
        shutil.copy(self.image, to)

    def load(self, frm):
        rmtree(self.work)
        os.makedirs(self.work)
        shutil.copy(frm, self.image)

    # ---- the console ----
    def boot(self, when):
        """Starts the machine and logs in on the console."""
        back = os.path.join(self.work, "back.img")
        with open(back, "wb") as f:
            f.truncate(24 << 20)
        new = getattr(self, "new", None)
        if new:
            import io
            with tarfile.open(back, "w:", format=tarfile.USTAR_FORMAT) as t:
                for name, data in new.items():
                    i = tarfile.TarInfo(name)
                    i.size, i.mtime = len(data), when
                    t.addfile(i, io.BytesIO(data))
            with open(back, "r+b") as f:
                f.truncate(24 << 20)
        self.sim = Sim(self.build, self.work, ["-sdram", "-duart2", "-scsi0", self.image,
                                               "-scsi1", back] + list(self.extra))
        self.con = SimLine(self.sim, 0)
        self.expect(b"login: ", 120)
        self.con.send(b"root\r")
        self.expect(b"assword:", 60)
        self.con.send(b"root\r")
        self.expect(b"# ", 60)
        self.sh("stty -echo; PS1=; date -u %s > /dev/null 2>&1; :" % time.strftime(
            "%Y%m%d%H%M.%S", time.gmtime(when)))
        out = self.sh("fsck_ffs -p /dev/rsd0c; echo; mount /dev/sd0c /mnt || echo NOT MOUNTED", 600)
        need("NOT MOUNTED" not in out, "the disk cannot be mounted:\n" + out)
        self.fsck = out.strip()
        if new:
            self.sh("cd /mnt/home && tar xpf /dev/rsd1c; rm -f /tmp/x", 300)
            self.new = None

    def expect(self, pat, secs):
        buf = b""
        t0 = self.con.clock()
        while pat not in buf:
            need(self.con.clock() - t0 < secs, "the console did not say %r in %d s: %r" % (
                pat, secs, buf[-400:]))
            buf += self.con.pump(0.05)
        return buf

    def sh(self, cmd, secs=120):
        """Runs a command on the console and returns what it writes."""
        self.con.send(b"echo G2-$((40+1)); %s; echo G2-$((41+1))-$?\r" % cmd.encode())
        buf = self.expect(b"G2-42-", secs)
        buf += self.expect(b"\n", 5) if not re.search(rb"G2-42-\d+\r", buf) else b""
        return buf.split(b"G2-42-")[0].split(b"G2-41")[-1].strip().decode(errors="replace").replace("\r", "")

    # ---- sessions ----
    def login(self, when, args=(), log=None):
        if self.sim is None:
            self.boot(when)
        self.con.pump(0.02)
        # The shell takes 2.4 s to read and echo a line as long as this one: it
        # is a function before the clock starts, and the user types its name.
        self.sh("a=`stty -g`; cd /mnt/home; g() { TERM=%s GUSLIB=/mnt/lib HOME=/mnt/home LOGNAME=chris "
                "TZ=UTC GUSLPR='cat > lp.out' %s /mnt/bin/gus %s; r=$?; [ \"$a\" = \"`stty -g`\" ] || r=99; "
                "echo G2-$((41+2))-$r; }" % (self.term, " ".join("%s=%s" % x for x in self.envs.items()), " ".join(args)))
        line = SimLine(self.sim, 0)
        line.send(b"g")
        line.pump(0.2)
        self.t_start = line.clock()
        line.send(b"\r")
        line.ended = b"G2-43-"
        self.line = line
        return Session(line, self.term, self.rows, log)

    def batch(self, when, args, stdin=b""):
        """gus without a screen, from the shell. The machine may be off."""
        if self.sim is None:
            self.boot(when)
        out = self.sh("cd /mnt/home; GUSLIB=/mnt/lib HOME=/mnt/home LOGNAME=chris TZ=UTC /mnt/bin/gus %s; "
                      "echo G2-RC-$?; cd /" % " ".join(args), 300)
        text, rc = out.rsplit("G2-RC-", 1)
        return int(rc), text

    def leave(self):
        """The exit status; 99 if the terminal was not put back in order."""
        rc = int(re.search(rb"G2-43-(\d+)", self.line.tail).group(1))
        self.line = None
        return rc if rc != 99 else "the terminal was not put back in order"

    def cut_power(self):
        self.sim.kill()
        self.sim = self.line = None

    def shut(self):
        if self.sim:
            self.sim.kill()
            self.sim = self.line = None

    def halt(self):
        """The end of the day: the files come back by the second disk, and the
        file system is put away in good order."""
        out = self.sh("cd /mnt/home && tar cf - . | dd of=/dev/rsd1c obs=10240 2> /dev/null; cd /; "
                      "umount /mnt || echo NOT UNMOUNTED", 900)
        need("NOT UNMOUNTED" not in out, "the disk cannot be unmounted:\n" + out)
        self.sim.kill()
        self.sim = self.line = None
        got = {}
        with tarfile.open(os.path.join(self.work, "back.img"), "r:") as t:
            for i in t:
                if i.isfile():
                    got[os.path.normpath(i.name).lower()] = t.extractfile(i).read()
        self.got = got

    def files(self):
        return self.got
