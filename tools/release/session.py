"""session.py -- a session with GUS on a terminal of its own, for tools/release.

Session sends keys and waits for texts; what the program writes goes to a Term.
The program runs on a pty here (Pty). For the CMMC-68 distcheck.py has a line of
the same kind.
"""
import codecs, fcntl, os, pty, select, signal, struct, subprocess, sys, termios, time

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
from term import Term

# The keys that differ: a VT100 has no function keys but PF1 to PF4.
KEYS = {"vt100": {"Palette": "\033OS", "Menu": "\033OP", "Help": "\033OQ", "Save": "\033-"},
        "pc": {"Palette": "\033[21;3~", "Menu": "\033[21~", "Help": "\033OP", "Save": "\x13"}}
SAME = {"Enter": "\r", "Tab": "\t", "Esc": "\033", "Up": "\033[A", "Down": "\033[B",
        "Right": "\033[C", "Left": "\033[D"}


class Failed(Exception):
    pass


class Pty:
    """A program on a pty. The slave stays open here, for its modes."""

    def __init__(self, argv, cwd, env, cols=80, rows=24):
        self.fd, self.slave = pty.openpty()
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        self.before = termios.tcgetattr(self.slave)
        self.p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=self.slave, stdout=self.slave,
                                  stderr=self.slave, start_new_session=True,
                                  preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))

    def read(self, secs):
        """What the program wrote, b"" if nothing, None when it has ended."""
        if select.select([self.fd], [], [], secs)[0]:
            return os.read(self.fd, 65536)
        return b"" if self.p.poll() is None else None

    def write(self, data):
        os.write(self.fd, data)

    def status(self):
        same = termios.tcgetattr(self.slave) == self.before
        return self.p.wait() or (0 if same else "the modes of the terminal changed")

    def close(self):
        if self.p.poll() is None:
            os.killpg(self.p.pid, signal.SIGKILL)
            self.p.wait()
        os.close(self.fd)
        os.close(self.slave)


class Session:
    def __init__(self, line, term="vt100", cols=80, rows=24, quiet=0.4, patience=20):
        self.line, self.quiet, self.patience = line, quiet, patience
        self.keys = dict(SAME, **KEYS["pc" if term in ("xterm", "dos") else "vt100"])
        self.screen = Term(cols, rows)
        # emu2 writes UTF-8. Lines and shades come out as "?", which will do.
        self.utf8 = codecs.getincrementaldecoder("utf-8")("replace") if term == "dos" else None

    def fail(self, what):
        raise Failed("%s; the screen:\n%s" % (what, self.screen.text()))

    def pump(self, secs):
        data = self.line.read(secs)
        if data is None:
            self.fail("the program has ended")
        if self.utf8:
            data = self.utf8.decode(data).encode("latin-1", "replace")
        self.screen.feed(data)
        if self.screen.reply:
            self.line.write(self.screen.reply)
            self.screen.reply = b""
        return bool(data)

    def wait(self, *want, gone=()):
        """Until all these texts are on the screen, and those in gone are not."""
        end = time.time() + self.patience
        gone = (gone,) if isinstance(gone, str) else gone
        while not (all(map(self.screen.shows, want)) and not any(map(self.screen.shows, gone))):
            if time.time() > end:
                self.fail("never saw %s%s" % (want, " without %s" % (gone,) if gone else ""))
            self.pump(0.05)
        return self

    def settle(self, quiet=None):
        """Until the program has been silent for a moment."""
        end, since = time.time() + self.patience, time.time()
        while time.time() - since < (quiet or self.quiet):
            if self.pump(0.05):
                since = time.time()
            if time.time() > end:
                self.fail("the screen does not come to rest")
        return self

    def key(self, *names):
        """Keys by name (Enter, Up, Palette, Save, Alt+g) or a character."""
        for k in names:
            if k in self.keys:
                s = self.keys[k]
            elif k.startswith("Ctrl+"):
                s = chr(ord(k[5].upper()) & 31)
            elif k.startswith("Alt+"):
                s = "\033" + k[4:]
            else:
                s = k
            self.line.write(s.encode("latin-1"))
            self.settle()
        return self

    def type(self, text):
        """Text, in pieces that fit into any keyboard buffer."""
        for i in range(0, len(text), 12):
            self.line.write(text[i:i + 12].encode("latin-1"))
            self.pump(0.02)
        return self.settle()

    def run(self, command, arg=None):
        """A command by its name, from the command palette."""
        self.key("Palette").wait("Command Palette")
        self.type(command).key("Enter")
        if arg is not None:
            self.wait("Argument").type(arg).key("Enter")
        return self

    def leave(self):
        """Ends the program and looks at what it leaves behind."""
        self.line.write(b"\033x")
        return self.ended()

    def ended(self):
        end = time.time() + self.patience
        data = b""
        while data is not None:
            self.screen.feed(data)
            if time.time() > end:
                self.fail("the program does not end")
            data = self.line.read(0.05)
        status = self.line.status()
        if status:
            self.fail("exit status %s" % status)
        if self.screen.unknown:
            self.fail("sequences no terminal knows: %s" % sorted(map(repr, self.screen.unknown)))
        if not self.screen.in_order():
            self.fail("the terminal was not put back in order")
