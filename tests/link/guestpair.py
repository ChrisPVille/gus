"""guestpair.py -- gusd and two sessions of GUS inside NetBSD on the CMMC-68 emulator, for
pairs.py: one at the console, one at the second serial line. They edit one text; how long it
takes until a key is echoed, and until the other one sees it, in the time of the machine."""
import os, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "gate")]
import g2rig
from g2rig import Bad, Session, SimLine, need
from g2users import SLOW, percentile

H = "/mnt/home"
DOWN, END = b"\x1b[B", b"\x1b[F"
TEXT = "%gus write 1\n@p Minutes of the meeting\n@p\n@p Present:\n@p Decided:\n" + \
    "".join("@p %d. A line that says nothing about what was decided.\n" % i for i in range(400))
KEYS = 24


def read(path):
    with open(path, "rb") as f:
        return f.read()


def sit(m, line, who):
    """A session of `who` at a line whose shell waits."""
    cmd = "env HOME=%s/%s TERM=vt100 GUSLIB=/mnt/lib TZ=UTC /mnt/bin/gus 'unix:%s/s/sock#%s.gw'" % (H, who, H, m.number)
    line.send((("exec %s" if line.n else "%s; echo G2-$((41+2))-$?") % cmd + "\r").encode())
    line.ended = b"G2-43-"
    t = line.clock()
    s = Session(line, "vt100", 24, None)
    s.wait("Decided:", secs=180)
    return s, line.clock() - t


def seen(s, other, key, text):
    """A key at s: seconds until its echo, as the emulator saw it on the line, and until the
    other one shows it (to 20 ms)."""
    since = s.line.typed(key)
    t = s.line.clock()
    there = None
    while there is None or text not in str(s.screen):
        for w in s, other:
            w.pump(0.01)
        if there is None and text in str(other.screen):
            there = s.line.clock() - t
        need(s.line.clock() - t < 60, "%r does not come\n%s\n%s" % (text, s.screen, other.screen))
    return s.line.echo(since), there


def main(build, loud):
    build = os.path.abspath(build)
    t0 = time.monotonic()
    m = g2rig.Cmmc(build, os.path.join(build, "link", "guestpair"))
    m.make({"gusd": read(os.path.join(build, "cmmc", "gusd")), "linkbot": read(os.path.join(build, "cmmc", "linkbot")),
            "m.gw": TEXT.encode(), "ann/x": b"", "bob/x": b""})
    try:
        m.boot(int(time.time()))
        out = m.sh("cd %s; chmod 755 gusd linkbot; printf 'pw\\npw\\n' | ./gusd init -d %s/s && ./linkbot users %s/s @ "
                   "&& cp m.gw s/lib && chmod 600 s/lib/m.gw && echo name mill > s/gusd.conf; "
                   "./gusd run -f -d %s/s > gusd.log 2>&1 & echo $! > gusd.pid; sleep 20; cat gusd.log s/index" % (H, H, H, H), 300)
        need("serves 1" in out, out)
        m.number = [l for l in out.split("\n") if l.endswith(" m.gw")][0].split()[0]
        a = SimLine(m.sim, 1)

        def answer(data, want):
            a.send(data)
            t, buf = a.clock(), b""
            while want not in buf:
                need(a.clock() - t < 60, "line 1 says %r" % buf)
                buf += a.pump(0.05) or b""
        for data, want in (b"", b"login: "), (b"root\r", b"assword:"), (b"root\r", b"# "):
            answer(data, want)
        ann, first = sit(m, a, "ann")
        ann.wait(" Shared", secs=60)
        m.con.pump(0.02)
        bob, second = sit(m, SimLine(m.sim, 0), "bob")
        bob.wait(" Shared", secs=60)
        print("opened from the server and attached: %.1f s with a first start of GUS, %.1f s for the second user" %
              (first, second))
        for s, n in (ann, 2), (bob, 3):
            for _ in range(n):
                s.line.send(DOWN)
                s.pump(0.3)
            s.line.send(END)
            s.pump(1)
        here, there = [], []
        for i in range(KEYS):
            for s, o, w in (ann, bob, "Present:"), (bob, ann, "Decided:"):
                text = w + "abcdefghijklmnopqrstuvwxyz"[:i + 1]
                x, y = seen(s, o, text[-1:].encode(), text)
                here += x
                there.append(y)
        need(len(here) > KEYS, "only %d keys were echoed" % len(here))
        ms = lambda v, p: percentile(v, p) * 1000
        print("a key is echoed after %.0f ms (median; 95th percentile %.0f, at most %.0f), "
              "the other one sees it after %.0f ms (at most %.0f)" %
              (ms(here, 0.5), ms(here, 0.95), ms(here, 1), ms(there, 0.5), ms(there, 1)))
        # The long ones, where a batch of the other one or gusd has the processor, are only told.
        need(percentile(here, 0.5) < SLOW, "a key takes too long")
        # Both at once.
        for i in range(20):
            ann.line.send(b"x")
            bob.line.send(b"y")
            ann.pump(0.1)
            bob.pump(0.1)
        for s in ann, bob:
            s.wait("x" * 20, "y" * 20, " Shared", secs=60)
        bob.line.send(b"\x1bx")
        try:
            for _ in range(3000):
                bob.pump(0.02)
            raise Bad("bob's program does not end\n%s" % bob.screen)
        except g2rig.Died:
            pass
        out = m.sh("ps -ax -o rss,vsz,time,comm | grep -e gus -e RSS; kill -TERM `cat %s/gusd.pid`; "
                   "sleep 5; tail -3 %s/gusd.log" % (H, H), 120)
        print(out)
        ann.wait("DOES NOT ANSWER", secs=60)
        ann.line.send(b"z")
        ann.wait("OFFLINE", secs=20)
        out = m.sh("grep -c xxxxxxxxxxxxxxxxxxxx %s/s/lib/m.gw; grep -c yyyyyyyyyyyyyyyyyyyy %s/s/lib/m.gw" % (H, H))
        need(out.split() == ["1", "1"], "the file of the server: " + out)
        if loud:
            print(ann.screen)
    except Bad as e:
        print("FAIL two sessions on the CMMC-68: %s" % e)
        return 1
    finally:
        m.shut()
    print("PASS two sessions on the CMMC-68 (%.0f s)" % (time.monotonic() - t0))
    return 0
