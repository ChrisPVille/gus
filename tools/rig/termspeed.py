#!/usr/bin/env python3
"""termspeed.py -- how fast Term is on the build host, with a shell of this
machine in it, beside the same shell on a bare pty (OWN-19).

    termspeed.py BUILDDIR [--term xterm] [--size 80x24] [--check]

Each line: the time from sending to what the user waits for on the screen
(median and worst), and the bytes that went to the outer terminal. --check
fails if Term misses its budget (docs/history/phase2a.md, "The budget of Term").
"""
import argparse, fcntl, os, pty, select, shutil, struct, subprocess, sys, termios, time

sys.dont_write_bytecode = True          # nothing beside the sources
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smoke

ECHO_MS, ENTER_MS, FLOOD_MS, MENU_MS, LINE_BYTES = 20, 30, 1000, 150, 60        # the budget

class Session:
    def __init__(self, argv, cwd, env, cols, rows):
        self.fd, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        self.p = subprocess.Popen(argv, cwd=cwd, env=env, stdin=slave, stdout=slave, stderr=slave,
                                  start_new_session=True,
                                  preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
        os.close(slave)
        self.screen, self.n = smoke.Screen(cols, rows), 0

    def pump(self, secs):
        if not select.select([self.fd], [], [], secs)[0]:
            return False
        data = os.read(self.fd, 65536)
        self.n += len(data)
        self.screen.feed(data)
        return True

    def rest(self, secs):
        """Takes what comes for so long."""
        end = time.time() + secs
        while time.time() < end:
            self.pump(max(end - time.time(), 0))

    def timed(self, keys, seen, limit=60):
        """Seconds from sending the keys until seen(), and the bytes for it."""
        n, t0 = self.n, time.time()
        os.write(self.fd, keys)
        while not seen():
            if time.time() - t0 > limit:
                sys.exit("termspeed: no answer to %r\n%s" % (keys, self.screen))
            self.pump(0.1)
        return time.time() - t0, self.n - n

    def wait(self, text):
        self.timed(b"", lambda: self.screen.shows(text), 20)

    def end(self):
        self.p.kill()
        self.p.wait()
        os.close(self.fd)

def report(name, got):
    """Returns the median in ms."""
    t = sorted(1000 * g[0] for g in got)
    print("  %-34s %8.1f ms  worst %8.1f  %8d bytes" %
          (name, t[len(t) // 2], t[-1], sorted(g[1] for g in got)[len(got) // 2]))
    return t[len(t) // 2]

def measure(s, menu=b""):
    """A shell with the prompt p<number of the command>> is on the screen."""
    num, res = [1], {}

    def typed(text, pause):
        """Each letter on its own, `pause` seconds after the one before."""
        got, line = [], "p%d> " % num[0]
        for c in text:
            s.rest(pause)
            line += c
            if c == " ":                # cannot be told from nothing
                os.write(s.fd, b" ")
                continue
            got.append(s.timed(c.encode(), lambda: s.screen.shows(line)))
        return got

    def enter(before=b""):
        """Runs what is typed; over when the next prompt is there."""
        num[0] += 1
        return s.timed(before + b"\r", lambda: s.screen.shows("p%d>" % num[0]))

    s.wait("p1>")
    res["echo"] = report("letter after a pause of 0.6 s", typed(": abcdef", 0.6))
    enter()
    res["echo4"] = report("letter after a pause of 4 s", typed(": a", 4))
    enter()
    res["typing"] = report("letter, 8 a second", typed(": quick brown fox jumps", 0.125))
    enter()
    got = []
    for _ in range(8):
        typed(": x", 0.1)
        s.rest(0.1)
        got.append(enter())
    res["enter"] = report("Enter to the next prompt", got)
    got = []
    for _ in range(8):
        s.rest(0.6)
        got.append(enter(b"echo hello"))
    res["line"] = report("a command typed in one go", got)
    s.rest(0.6)
    res["seq"] = report("seq 1 2000", [enter(b"seq %d001 %d000" % (i, i + 2)) for i in range(1, 4)])
    s.rest(0.6)
    t, n = enter(b"for i in 1 2 3 4 5 6 7 8 9 10; do echo line $i of a slow command; sleep 0.1; done")
    print("  %-34s %8.0f bytes" % ("each of 10 lines of a slow command", n / 10))
    res["lines"] = n / 10
    s.rest(0.6)
    res["ls"] = report("ls -lR /usr/include | head -2000",
                       [enter(b"ls -lR /usr/include | head -2000") for _ in range(3)])
    s.rest(0.6)
    # Nothing typed is lost, however fast it comes.
    text = ": " + "abcdefghijklmnopqrstuvwxyz0123456789" + "z" * 20
    report("58 letters at once", [s.timed(text.encode(), lambda: s.screen.shows(text))])
    enter()
    if menu:
        got = []
        os.write(s.fd, b"yes 'pouring in'\r")
        for _ in range(5):
            s.rest(0.5)
            got.append(s.timed(menu, lambda: s.screen.shows("Disconnect")))
            s.timed(b"\033", lambda: not s.screen.shows("Disconnect"))
        res["menu"] = report("menu key while text pours in", got)
    else:
        os.write(s.fd, b"yes 'pouring in'\r")
        s.rest(0.5)
    num[0] += 1
    report("Ctrl+C while text pours in", [s.timed(b"\003", lambda: s.screen.shows("p%d>" % num[0]))])
    return res

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--term", default="xterm")
    ap.add_argument("--size", default="80x24")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    cols, rows = map(int, a.size.split("x"))
    d = os.path.join(build, "smoke", "termspeed")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, ".gus"))
    with open(os.path.join(d, ".gus", "term.ini"), "w") as f:
        f.write("[This machine]\nline=!\n")
    with open(os.path.join(d, "rc"), "w") as f:
        f.write("PS1='p\\#> '\n")
    env = {"HOME": d, "TERM": a.term, "PATH": os.environ["PATH"], "TZ": "UTC", "LC_ALL": "C",
           "GUSLIB": os.path.join(build, "gen"), "SHELL": "/bin/bash", "ENV": os.path.join(d, "rc")}
    keys = smoke.VT if a.term.startswith("vt") else smoke.PC
    print("the shell on a bare pty:")
    s = Session(["/bin/bash", "--posix", "-i"], d, dict(env, TERM="vt102"), cols, rows)
    measure(s)
    s.end()
    print("the shell in Term (%s, %s):" % (a.term, a.size))
    s = Session([os.path.join(build, "host", "gus")], d, env, cols, rows)
    s.wait("GUS Desk")
    s.rest(0.5)
    os.write(s.fd, keys["palette"])
    s.wait("Command Palette")
    os.write(s.fd, b"term.open\r")
    s.wait("Connections")
    os.write(s.fd, b"\r")
    r = measure(s, keys["menu"])
    s.end()
    if not a.check:
        return 0
    bad = [k for k, most in (("echo", ECHO_MS), ("echo4", ECHO_MS), ("typing", ECHO_MS), ("enter", ENTER_MS),
                             ("line", ENTER_MS), ("seq", FLOOD_MS), ("ls", FLOOD_MS), ("menu", MENU_MS), ("lines", LINE_BYTES))
           if r[k] > most]
    print("FAILED: over the budget: " + ", ".join(bad) if bad else "PASS termspeed")
    return bool(bad)

if __name__ == "__main__":
    sys.exit(main())
