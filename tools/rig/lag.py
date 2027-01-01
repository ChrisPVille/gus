#!/usr/bin/env python3
"""lag.py -- how long after the last key Write's fields on the last line follow
(UX-043): they are to wait for a pause of 0.3 s on every system.

    lag.py host|dos BUILDDIR [--exe GUS.EXE] [--rounds N]

Types bursts of letters at 20 a second into a new document on a pty (dos: under
$EMU2) and times the screen until the line shows the column that the cursor has.
--exe takes another GUS.EXE than that of BUILDDIR, such as one of before a
change. Status 1 if the slowest is over LIMIT. The clock of a PC goes in steps
of 55 ms, and emu2 looks for a key about as often. Not part of `make check`:
it measures time, so run it on a machine that is not busy.
"""
import argparse, fcntl, os, pty, select, shutil, struct, subprocess, sys, termios, time

sys.dont_write_bytecode = True          # nothing beside the sources
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smoke

LIMIT = 0.5                             # seconds
BURST = 11                              # letters

class Session:
    def __init__(self, argv, cwd, env, rows):
        self.fd, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, 80, 0, 0))
        self.p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=slave, stdout=slave, stderr=slave,
                                  start_new_session=True,
                                  preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
        os.close(slave)
        self.screen, self.rows = smoke.Screen(80, rows), rows

    def until(self, seen, timeout):
        """Reads until seen(); returns the time it took, None if it never was."""
        t0 = time.time()
        while time.time() - t0 < timeout:
            if seen():
                return time.time() - t0
            if select.select([self.fd], [], [], 0.005)[0]:
                try:
                    self.screen.feed(os.read(self.fd, 65536))
                except OSError:
                    return None
        return None

    def keys(self, data):
        os.write(self.fd, data)

def column(line):
    """The number behind "Col" in the last line, None without one."""
    words = line.split()
    at = words.index("Col") + 1 if "Col" in words else len(words)
    return int(words[at]) if at < len(words) and words[at].isdigit() else None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("target", choices=("host", "dos"))
    ap.add_argument("build")
    ap.add_argument("--exe")
    ap.add_argument("--rounds", type=int, default=5)
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    d = os.path.join(build, "lag", a.target)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    env = {"HOME": d, "PATH": os.environ["PATH"], "TZ": "UTC"}
    if a.target == "host":
        env.update(TERM="vt100", GUSLIB=os.path.join(build, "gen"))
        argv, rows = [os.path.join(build, "host", "gus")], 24
    else:
        shutil.copy(a.exe or os.path.join(build, "dos", "gus.exe"), os.path.join(d, "GUS.EXE"))
        shutil.copy(os.path.join(build, "gendos", "gus.hlp"), os.path.join(d, "GUS.HLP"))
        env.update(TERM="xterm", EMU2_DRIVE_C=d, EMU2_DEFAULT_DRIVE="C", EMU2_CWD="C:\\")
        argv, rows = [os.path.abspath(os.environ.get("EMU2", "emu2")), "GUS.EXE"], 25
    s = Session(argv, d, env, rows)
    last = lambda: s.screen.row(rows - 1)
    lags = []
    try:
        for want, keys in (("Recent documents", b"\x0e"), ("New Document", b"\r"), ("INS", b"")):
            if s.until(lambda: s.screen.shows(want), 20) is None:
                print("lag: never saw %r\n%s" % (want, s.screen))
                return 1
            s.until(lambda: False, 0.5)
            s.keys(keys)
        typed = 0
        for i in range(a.rounds):
            # Not at the same place in the second of the tick each time.
            s.until(lambda: False, 1.2 + 0.17 * i)
            for _ in range(BURST):
                s.keys(b"x")
                typed += 1
                s.until(lambda: False, 0.05)
            # The time since the last key: the 0.05 s are over already.
            lag = s.until(lambda: column(last()) == typed + 1, 5)
            if lag is None:
                print("lag: the line never showed column %d\n%s" % (typed + 1, s.screen))
                return 1
            lags.append(lag + 0.05)
    finally:
        s.p.kill()
        s.p.wait()
        os.close(s.fd)
    print("%s: the fields follow after %s s" % (a.target, " ".join("%.2f" % t for t in lags)))
    return max(lags) > LIMIT

if __name__ == "__main__":
    sys.exit(main())
