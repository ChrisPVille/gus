"""vpty.py -- a program on a pty whose clock the rig has in its hand.

Clock is the time of one machine, Line a program on it at a terminal. The library
of tests/gate/g2shim.c is loaded into the program (this host's gus, or emu2): while
it computes its time passes as usual, and when it waits for a key or for a timer of
its own, it stands still at the time up to which pump() lets it run. So

    line.pump(0.02)         lets 20 ms of the program's time pass and returns what it
                            wrote by then, all of it

takes as long as the program has work to do in these 20 ms, mostly nothing, and a
pause of two seconds, in which GUS saves, counts pages or takes a message off the
screen, is over at once. Silence for a while means that the program did nothing in
so much of its own time, however busy this host is.

Programs on one Clock run side by side, as do two sessions of a user. Line.pace is
for a program that talks to somebody in the time of this host (a modem that a thread
of the rig plays): it runs no faster than that.

With G2_STEADY in its environment (for emu2) the program's clock stands while it
computes, too, and begins at G2_TIME exactly: every run is then the same, event for
event. Otherwise a few ms of computing, and where in its second this host is, decide
whether idle work or a tick of the clock comes before a key or after it.

VT=0 in the environment: everything in real time, to compare.
"""
import ctypes, fcntl, mmap, os, pty, select, signal, struct, subprocess, termios, time

HERE = os.path.dirname(os.path.abspath(__file__))
SHIM = os.path.join(HERE, "..", "..", "tests", "gate", "g2shim.c")
NS = 1000000000
REAL = os.environ.get("VT") == "0"
MARK = b"\xfe"                  # in no text, whether UTF-8 or not
UNTIL, OFF, AT, HELD, PID = range(5)


def shim(build):
    """The library that keeps the time, built when it is needed."""
    lib = os.path.join(build, "g2shim.so")
    if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(SHIM):
        new = "%s.%d" % (lib, os.getpid())
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-o", new, SHIM, "-ldl"], check=True)
        os.replace(new, lib)
    return lib


def orphan():
    """Before exec: the program must not outlive the rig."""
    ctypes.CDLL(None).prctl(1, signal.SIGKILL)      # PR_SET_PDEATHSIG


def on_tty():
    orphan()
    fcntl.ioctl(0, termios.TIOCSCTTY, 0)


class Clock:
    """The time of a machine, in ns. work is a directory for its files."""

    def __init__(self, work):
        self.work, self.lines, self.n = work, [], 0
        self.at = time.monotonic_ns()
        self.hist = work + ".hist"
        if os.path.exists(self.hist):
            os.remove(self.hist)

    def env(self, keeps=True):
        """For a program on this machine: what it writes gets the time of its clock."""
        return {} if REAL else dict({"G2_HIST": self.hist}, **({"G2_KEEPS": "1"} if keeps else {}))

    def wall(self):
        """The wall clock of the machine: seconds, 0 if nothing ran yet."""
        if REAL or not os.path.exists(self.hist):
            return 0
        with open(self.hist, "rb") as f:
            n = struct.unpack("<q", f.read(8))[0]
            if n == 0:
                return 0
            f.seek(16 * n)
            return (time.time_ns() + struct.unpack("<qq", f.read(16))[1]) / NS

    def skip(self, secs):
        """So long nobody uses the machine."""
        if not self.wall():
            time.sleep(secs)
            return
        with open(self.hist, "r+b") as f:
            n = struct.unpack("<q", f.read(8))[0]
            f.seek(16 * n)
            add = struct.unpack("<qq", f.read(16))[1]
            f.write(struct.pack("<qq", time.time_ns(), add + int(secs * NS)))
            f.seek(0)
            f.write(struct.pack("<q", n + 1))

    def now(self):
        if REAL:
            return time.monotonic_ns()
        for l in self.lines:
            self.at = max(self.at, l.time())
        return self.at

    def run(self, ns, line):
        """Lets all programs run for so long. Returns what one of them wrote."""
        got = b""
        to = self.now() + ns
        for l in self.lines:
            l.go(to)
        while True:
            left = max([l.left(to) for l in self.lines if not l.stands(to)] or [0])
            if left <= 0:
                break
            fds = [l.held for l in self.lines] + [line.fd]
            for fd in select.select(fds, [], [], min(left / NS, 0.05))[0]:
                if fd == line.fd:
                    got += line.read()
                else:
                    os.read(fd, 4096)
            if line.p.poll() is not None:
                break
        self.at = max(self.at, to) if line.stands(to) else self.now()
        return got


class Line:
    """A program on a pty of its own."""
    step, quiet = 0.02, 0.15

    def __init__(self, argv, cwd, env, rows, clock, build):
        self.fd, self.slave = pty.openpty()
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, 80, 0, 0))
        self.before = termios.tcgetattr(self.slave)
        # A descriptor of our own, for a mark after what the program wrote.
        self.mark = os.open(os.ttyname(self.slave), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        self.vt, self.pace, self.queue = clock, False, b""
        self.out = self.key = 0.0
        self.m = None
        env = dict(env, LD_PRELOAD=shim(build), **clock.env(not clock.lines))
        env["ASAN_OPTIONS"] = ":".join(filter(None, (env.get("ASAN_OPTIONS"), "verify_asan_link_order=0")))
        self.steady = "G2_STEADY" in env
        self.t0 = clock.now()
        if not REAL:
            clock.n += 1
            self.name = "%s.vt%d" % (clock.work, clock.n)
            with open(self.name, "wb") as f:
                f.write(struct.pack("<5q", self.t0, self.t0 - time.monotonic_ns(), self.t0, 0, 0))
            with open(self.name, "r+b") as f:
                self.m = mmap.mmap(f.fileno(), 0)
            self.held, self.gofd = (self.fifo(x) for x in ("held", "go"))
            env["G2_VT"] = self.name
        self.p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=self.slave, stdout=self.slave,
                                  stderr=self.slave, start_new_session=True, preexec_fn=on_tty)
        if not REAL:
            clock.lines.append(self)

    def fifo(self, ext):
        path = "%s.%s" % (self.name, ext)
        if os.path.exists(path):
            os.remove(path)
        os.mkfifo(path)
        return os.open(path, os.O_RDWR | os.O_NONBLOCK)

    # ---- the program's clock ----
    def get(self, n):
        return struct.unpack_from("<q", self.m, 8 * n)[0]

    def time(self):
        """What the clock of the program shows."""
        return self.get(AT) if self.steady or self.get(HELD) else time.monotonic_ns() + self.get(OFF)

    def stands(self, to):
        """It has come to that time and waits."""
        return self.p.returncode is not None or self.get(HELD) and self.get(AT) >= to

    def left(self, to):
        """So long this host may wait before it looks again, ns."""
        return NS if self.steady else to - self.time()

    def go(self, to):
        struct.pack_into("<q", self.m, 8 * UNTIL, to)
        try:
            os.write(self.gofd, b"g")
        except BlockingIOError:
            pass                        # it has enough of them

    def clock(self):
        """Seconds since the start."""
        return (self.vt.now() - self.t0) / NS

    # ---- the terminal ----
    def last_out(self):
        return self.out

    def key_time(self):
        return self.key

    def busy(self):
        return bool(self.queue)

    def read(self):
        got = os.read(self.fd, 65536)
        if got.strip(MARK):
            self.out = self.clock()
        return got

    def put(self, data):
        """Keys; they are there when the program goes on."""
        def there():
            return struct.unpack("i", fcntl.ioctl(self.slave, termios.FIONREAD, b"\0" * 4))[0]
        n = there()
        self.key = self.clock()
        os.write(self.fd, data)
        if not REAL and self.get(HELD):
            end = time.monotonic() + 0.05       # longer: a terminal that waits for whole lines
            while there() < n + len(data) and time.monotonic() < end:
                time.sleep(0.00002)

    def send(self, data):
        while self.queue:       # typed before, still to go
            self.put(self.queue[:16])
            self.queue = self.queue[16:]
        self.put(data)

    def typed(self, data):
        self.queue += data
        return self.clock()

    def echo(self, since):
        return []

    def rest(self):
        """What the program wrote and has not come through the pty yet."""
        try:
            os.write(self.mark, MARK)
        except OSError:
            return b""                  # the output is stopped
        got, end = b"", time.monotonic() + 1
        while MARK not in got and time.monotonic() < end:
            if select.select([self.fd], [], [], 0.1)[0]:
                got += self.read()
        return got

    def pump(self, secs):
        """Runs for so long. Returns the output, or None if the program has ended."""
        if self.queue:          # no more than fits a PC's keyboard buffer
            self.put(self.queue[:12])
            self.queue = self.queue[12:]
        if REAL:
            if select.select([self.fd], [], [], secs)[0]:
                return self.read()
            return None if self.p.poll() is not None else b""
        t = time.monotonic()
        got = self.vt.run(int(secs * NS), self)
        ended = self.p.poll() is not None
        got = (got + self.rest()).replace(MARK, b"")
        if self.pace and not ended:
            time.sleep(max(0, secs - (time.monotonic() - t)))
        return got if got or not ended else None

    def pause(self, secs):
        """The user does nothing for so long, whatever the program writes."""
        end = self.clock() + secs
        while self.clock() < end and self.pump(end - self.clock()) is not None:
            pass

    def kill(self):
        if self.p.poll() is None:
            os.killpg(self.p.pid, signal.SIGKILL)
        self.p.wait()

    def hang_up(self, secs):
        """The line is gone. Whether the program ends by itself."""
        if self.m:
            self.go(2 ** 62)            # nobody holds it any more
        for fd in self.fd, self.slave, self.mark:
            os.close(fd)
        self.fd = None
        try:
            self.p.wait(secs)
            ended = True
        except subprocess.TimeoutExpired:
            ended = False
        self.close()
        return ended

    def close(self):
        self.kill()
        if self in self.vt.lines:
            self.vt.now()
            self.vt.lines.remove(self)
        for fd in ((self.fd, self.slave, self.mark) if self.fd is not None else ()) + \
                ((self.held, self.gofd) if self.m else ()):
            os.close(fd)
        if self.m:
            self.m.close()
            self.m = None
            for ext in "", ".held", ".go":
                os.remove(self.name + ext)
