#!/usr/bin/env python3
"""pairs.py -- real sessions of GUS that edit one document through a real gusd
(docs/phase3/server.md, 5.1, 5.6; make smoke-link).

    pairs.py BUILDDIR [-v] [LEG...]         all legs, or those whose names begin so
    pairs.py BUILDDIR cmmc [-v]             gusd and two sessions on the CMMC-68
    GOLD=1                                  writes tests/link/golden anew

Each session has a terminal, a home and a shelf of its own; gusd and the sessions are on
one clock that the rig holds (tools/rig/vpty.py), so what is on the last line at a moment
is the same each time. The screens of tests/link/golden are compared letter for letter.
"""
import difflib, glob, multiprocessing, os, re, shutil, signal, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import link, smoke, vpty
from link import Bad, START, need

GOLDEN = os.path.join(HERE, "golden")
BOLD = re.compile(r"\x1b\[[0-9;]*m")


class Session:
    """GUS at a terminal."""

    def __init__(self, leg, who, *args):
        self.leg, self.who = leg, who
        self.home = os.path.join(leg.dir, who)
        os.makedirs(self.home, exist_ok=True)
        env = dict(leg.env, HOME=self.home, TERM="vt100", USER=who, LOGNAME=who, G2_NET="1")
        if not vpty.REAL:
            now = leg.clock.now()
            env.update(G2_STEADY="1", G2_TIME=str((leg.clock.base + now) // vpty.NS))
        self.screen = smoke.Screen(80, 24)
        self.raw = b""
        self.line = vpty.Line([os.path.join(leg.build, "host", "gus")] + list(args), self.home, env, 24,
                              leg.clock, leg.build)
        leg.sessions.append(self)

    def go(self, secs=0.02):
        """Lets so much time pass. Whether the program still runs."""
        data = self.line.pump(secs)
        if data is None:
            return False
        self.raw += data
        self.screen.feed(data)
        if self.screen.reply:
            self.line.put(self.screen.reply)
            self.screen.reply = b""
        return True

    def until(self, what, secs=20, gone=False):
        """Until a text is (or is not) on the screen, or what() is so."""
        seen = what if callable(what) else lambda: self.screen.shows(what) != gone
        end = self.line.clock() + secs
        while not seen():
            need(self.go(), "%s: the program ended\n%s\n%s" % (self.who, self.screen, self.raw[-2000:]))
            need(self.line.clock() < end, "%s: %s%r does not come\n%s" %
                 (self.who, "the end of " if gone else "", what, self.screen))

    def keys(self, text, secs=0.3):
        """Typed, twenty keys a second."""
        for c in text if isinstance(text, (list, tuple)) else list(text):
            self.line.put(c.encode("utf-8"))
            self.go(0.05)
        self.go(secs)

    def state(self, word, secs=20):
        """The state on the last line; a key takes off a message that is there."""
        end = self.line.clock() + secs
        while not self.screen.shows(smoke.State(word)):
            need(self.line.clock() < end, "%s: the state is not %s\n%s" % (self.who, word, self.screen))
            self.keys(["\x1b[D"], 1)

    def last(self):
        return self.screen.row(23)

    def golden(self, name, rows=range(24), count=False):
        """What is on the screen is what it was; count: but for numbers, which depend on
        when within its slices a program looked."""
        text = "\n".join(self.screen.row(y) for y in rows) + "\n"
        if count:
            text = re.sub(r"\d+", "N", text)
        path = os.path.join(GOLDEN, name + ".txt")
        if os.environ.get("GOLD") == "1":
            os.makedirs(GOLDEN, exist_ok=True)
            with open(path, "w") as f:
                f.write(text)
            return
        with open(path) as f:
            was = f.read()
        need(text == was, "the screen %s has changed:\n%s" % (name, "".join(
            difflib.unified_diff(was.splitlines(True), text.splitlines(True), "golden", "now"))))

    def quit(self):
        self.keys(["\x11"], 0)
        end = self.line.clock() + 20
        while self.go():
            need(self.line.clock() < end, "%s: the program does not end\n%s" % (self.who, self.screen))
        rc = self.line.p.wait()
        need(rc == 0, "%s ended with %s\n%s" % (self.who, rc, self.raw[-3000:].decode("utf-8", "replace")))

    def shelf(self, pattern="*"):
        d = os.path.join(self.home, "**", "shared", "mill")
        return sorted(glob.glob(os.path.join(d, pattern), recursive=True) +
                      glob.glob(os.path.join(d, ".*" + pattern), recursive=True))


class Leg(link.Leg):
    def __init__(self, build, name):
        super().__init__(build, name)
        self.sessions, self.relay = [], None
        self.ctl = os.path.join(self.dir, "line")
        with open(os.path.join(self.store, "gusd.conf"), "w") as f:
            f.write("name mill\n")

    def addr(self, no=1, ext="gw"):
        with open(os.path.join(self.store, "index")) as f:
            nos = [l.split()[0] for l in f if not l.startswith("%")]
        at = "relay" if self.relay else os.path.join("s", "sock")
        return "unix:%s#%s.%s" % (os.path.join(self.dir, at), nos[no - 1], ext)

    def line(self, how):
        """A line that is "open", "cut", or so many bytes a second fast."""
        with open(self.ctl + "_", "w") as f:
            f.write(str(how))
        os.replace(self.ctl + "_", self.ctl)
        if self.relay is None:
            self.relay = vpty.Service([sys.executable, "-I", os.path.join(HERE, "relay.py"),
                                       os.path.join(self.dir, "relay"), os.path.join(self.store, "sock"),
                                       self.ctl], self.dir, self.env, self.clock, self.build,
                                      os.path.join(self.dir, "relay.out"))
            self.bots.append(self.relay)
            self.relay.pump(1)

    def close(self):
        for s in self.sessions:
            s.line.close()
        super().close()


def text(leg, name):
    """A text that says little, so that a screen can be read."""
    src = os.path.join(leg.dir, "src.txt")
    with open(src, "w") as f:
        f.write(text.lines)
    r = leg.tool("gus", "write", "--export", "gw", "-o", leg.doc(name), src)
    need(r.returncode == 0 and os.path.exists(leg.doc(name)), "a text for the store: " + r.stdout)
    os.chmod(leg.doc(name), 0o600)


text.lines = "Minutes of the meeting\n\nPresent:\nDecided:\n"

DOWN, END, CTRL_END = "\x1b[B", "\x1b[F", "\x1b[1;5F"


# ---- the legs ----

def pair(leg):
    """Two sessions type into one text and each sees the other's."""
    text(leg, "minutes.gw")
    leg.start()
    ann = Session(leg, "ann", leg.addr())
    ann.until(smoke.State("Shared"))
    bob = Session(leg, "bob", leg.addr())
    bob.until(smoke.State("Shared"))
    ann.golden("open")
    bob.keys([DOWN, DOWN, DOWN, END] + list(" to go on"))
    ann.keys([DOWN, DOWN, END] + list(" Ann"))
    ann.until("Decided: to go on")
    bob.until("Present: Ann")
    # Both at once, key by key.
    for a, b in zip(", Bob, Cy, Dee", " with it today"):
        ann.line.put(a.encode())
        bob.line.put(b.encode())
        ann.go(0.07)
    for s in ann, bob:
        s.until("Present: Ann, Bob, Cy, Dee")
        s.until("Decided: to go on with it today")
        s.until(smoke.State("Shared"))
    ann.golden("pair-ann")
    bob.golden("pair-bob")
    ann.quit()
    bob.quit()
    leg.stop()
    out = leg.opens("write", "minutes.gw")
    need("Present: Ann, Bob, Cy, Dee" in out and "Decided: to go on with it today" in out, out)
    need(len(ann.shelf("*.gw")) == 1 and len(ann.shelf("*.gk")) == 1, str(ann.shelf()))


def two(leg, **how):
    """Ann at the server, Bob behind a line that the test has in its hand."""
    text(leg, "minutes.gw")
    leg.start()
    ann = Session(leg, "ann", leg.addr())
    ann.until(smoke.State("Shared"))
    leg.line("open")
    bob = Session(leg, "bob", leg.addr())
    bob.until(smoke.State("Shared"))
    return ann, bob


def lost(leg):
    """A line breaks while gusd goes on: both write, and it comes together again."""
    ann, bob = two(leg)
    bob.keys([DOWN, DOWN, DOWN, END])
    leg.line("cut")
    bob.until("DOES NOT ANSWER")
    bob.golden("lost", [23])
    bob.keys(" alone")
    bob.until("OFFLINE")
    bob.golden("offline", [23])
    ann.keys([DOWN, DOWN, END] + list(" Ann"))
    bob.go(20)
    need("Ann" not in str(bob.screen) and "alone" not in str(ann.screen), "something came through")
    leg.line("open")
    bob.until("is back", 60)
    bob.golden("back", [23])
    for s in ann, bob:
        s.until("Present: Ann")
        s.until("Decided: alone")
        s.until(smoke.State("Shared"))
    # A short break, and nobody did anything.
    leg.line("cut")
    bob.until("DOES NOT ANSWER")
    leg.line("open")
    bob.until("is back", 60)
    need("changes" not in bob.last(), bob.last())
    ann.quit()
    bob.quit()
    leg.stop()
    out = leg.opens("write", "minutes.gw")
    need("Present: Ann" in out and "Decided: alone" in out, out)


def written(s):
    """The text on the screen, its lines one after the other."""
    return "".join(s.screen.row(y)[:79].rstrip() for y in range(2, 22))


def away(leg):
    """So long away that the others' changes are not taken one by one: they are merged, and
    he hears what became of his."""
    ann, bob = two(leg)
    leg.line("cut")
    bob.until("DOES NOT ANSWER")
    bob.keys([DOWN, DOWN, DOWN, END] + list(" alone"))
    bob.until("OFFLINE")
    ann.keys([DOWN, DOWN, END])
    for i in range(300):
        ann.line.put(b"abcdefghi "[i % 10:i % 10 + 1])
        ann.go(0.5)
    ann.state("Shared")
    leg.line("open")
    bob.until("of yours", 60)
    bob.golden("merged", [23], True)
    for s in ann, bob:
        s.until("Decided: alone", 60)
        s.until(smoke.State("Shared"))
    # Now she takes away what he works in, and much of his waits.
    leg.line("cut")
    bob.until("DOES NOT ANSWER")
    bob.state("OFFLINE")
    for i in range(8):
        bob.keys([END] + list("more%d" % i) + ["\x1b[H"] + list("less%d" % i), 1)
    ann.keys([DOWN, END] + ["\x7f"] * 15, 1)
    for i in range(280):
        ann.line.put(b"z")
        ann.go(0.5)
    ann.state("Shared")
    leg.line("open")
    for s in bob, ann:
        s.until(lambda: all(w in written(s) for w in ("more7", "less7", "zzz")), 60)
        s.until(smoke.State("Shared"))
    need(written(ann) == written(bob), "%s\n%s" % (ann.screen, bob.screen))
    ann.quit()
    bob.quit()
    leg.stop()


def sending(leg):
    """What is typed does not get through for a while; then a lot comes at once."""
    ann, bob = two(leg)
    bob.keys([DOWN, DOWN, DOWN, END])
    leg.line("hold")
    bob.keys(" later", 0)
    need("Sending" not in bob.last(), "too early: " + bob.last())
    bob.until("Sending")
    bob.golden("sending", [23])
    leg.line("open")
    bob.until(smoke.State("Shared"))
    ann.until("Decided: later")
    # Joining: the line is back but slow, and there is much to come.
    leg.line("cut")
    bob.until("DOES NOT ANSWER")
    bob.state("OFFLINE")
    ann.keys([DOWN, DOWN, END])
    for i in range(40):
        ann.keys(" word%d" % i, 0.6)
    leg.line(400)
    bob.until("Joining:", 90)
    bob.golden("joining", [23], True)
    bob.keys([END, "x"], 0)                    # a key is served all the same
    bob.until("laterx", 1)
    leg.line("open")
    bob.until("is back", 60)
    bob.until("word39")
    ann.until("laterx")
    ann.quit()
    bob.quit()
    leg.stop()


def slow(leg):
    """The first copy takes long: a box, Esc, and the rest the next time."""
    lines = text.lines
    text.lines = "Minutes of the meeting\n\n" + "".join(
        "%d. A line of some length that says nothing at all about what was decided.\n" % i for i in range(1500))
    text(leg, "minutes.gw")
    text.lines = lines
    size = os.path.getsize(leg.doc("minutes.gw"))
    need(size > 100000, "only %d bytes" % size)
    leg.start()
    leg.line(5000)
    bob = Session(leg, "bob", leg.addr())
    bob.until(lambda: re.search(r" from mill: (\d+) of ", str(bob.screen)) and
              int(re.search(r" from mill: (\d+) of ", str(bob.screen)).group(1)) >= 40, 60)
    bob.golden("fetching")
    bob.keys(["\x1b"], 2)
    bob.until("is kept")
    bob.golden("stopped", [23])
    need(not bob.shelf("*.gw") and len(bob.shelf("*.gwt")) == 1, str(bob.shelf()))
    had = os.path.getsize(bob.shelf("*.gwt")[0])
    need(had >= 40 * 1024, "only %d bytes are kept" % had)
    bob.quit()
    bob = Session(leg, "bob", leg.addr())
    bob.until(" from mill: ", 30)
    first = int(re.search(r" from mill: (\d+) of ", str(bob.screen)).group(1))
    need(first >= had // 1024, "it began again at %d KB" % first)
    leg.line("open")
    bob.until(smoke.State("Shared"))
    need(len(bob.shelf("*.gw")) == 1 and not bob.shelf("*.gwt"), str(bob.shelf()))
    bob.quit()
    leg.stop()


def asides(s):
    """The copies that were put aside."""
    return sorted(glob.glob(os.path.join(s.home, "**", "0*-*.gw"), recursive=True))


def restart(leg, dies=False):
    """gusd is stopped and started. It knows who had what: nobody gets another copy, and what
    was written without it goes there."""
    ann, bob = two(leg)
    bob.keys([DOWN, DOWN, DOWN, END] + list(" before"))
    ann.until("Decided: before")
    leg.stop(signal.SIGKILL if dies else signal.SIGTERM)
    for s in ann, bob:
        s.until("DOES NOT ANSWER")
    bob.keys(" alone")
    bob.until("OFFLINE")
    leg.start()
    bob.until("is back", 60)
    if not dies:
        bob.golden("back-restart", [23])
    for s in ann, bob:
        s.until("Decided: before alone", 60)
        s.until(smoke.State("Shared"))
    ann.keys([DOWN, DOWN, END] + list(" Ann"))
    bob.until("Present: Ann")
    for s in ann, bob:
        with open(s.shelf("*.gw.gk")[0]) as f:
            need("\nepoch %d\n" % (2 if dies else 1) in f.read(), "the link file of " + s.who)
        need(b"YOUR COPY" not in s.raw and b"has come anew" not in s.raw, s.who + " got another copy")
    # His session goes with its terminal while there is work that gusd does not have, and gusd
    # dies, too.
    leg.stop(signal.SIGKILL if dies else signal.SIGTERM)
    bob.until("DOES NOT ANSWER")
    bob.keys([END] + list(" too"), 8)           # so that his journal is on the disk
    bob.line.close()
    leg.sessions.remove(bob)
    leg.start()
    ann.until("is back", 60)
    need("too" not in str(ann.screen), "where does that come from?")
    bob = Session(leg, "bob", *bob.shelf("0*.gw"))
    bob.until("GUS ended without saving")
    bob.keys(["\r"])
    bob.until("Decided: before alone")
    ann.until(" too", 60)
    bob.state("Shared")
    text = [l for l in str(ann.screen).split("\n") if " too" in l]
    need(len(text) == 1 and text[0].count("too") == 1, str(ann.screen))
    ann.quit()
    bob.quit()
    leg.stop()
    need(not asides(ann) and not asides(bob), "a copy was put aside")
    out = leg.opens("write", "minutes.gw")
    need("before alone" in out and out.count(" too") == 1, out)


def killed(leg):
    """The same when it dies: a new epoch, and nothing is lost of what it had taken."""
    restart(leg, True)


def set_back(leg):
    """gusd dies, and its disk has what was there a while ago, as after a power failure."""
    ann, bob = two(leg)
    bob.keys([DOWN, DOWN, DOWN, END] + list(" first"))
    ann.until("Decided: first")
    bob.go(8)                                   # its journal is on the disk
    was = leg.store + ".was"
    shutil.copytree(leg.store, was, ignore=lambda d, names: [n for n in names if n in ("sock", "gusd.pid")])
    bob.keys(" and then")
    ann.until("first and then")
    bob.state("Shared")
    leg.stop(signal.SIGKILL)
    for s in ann, bob:
        s.until("DOES NOT ANSWER")
    bob.keys(" alone")
    bob.until("OFFLINE")
    shutil.rmtree(leg.store)
    os.rename(was, leg.store)
    return ann, bob


def behind(leg):
    """gusd lost its last seconds: what each of them has is kept beside the document, which
    comes anew."""
    ann, bob = set_back(leg)
    leg.start()
    bob.until("LOST ITS LAST SECONDS", 60)
    bob.golden("aside")
    bob.state("COPY")
    bob.keys(["\x1bw", "n"])            # the other window
    bob.until(" 00000004.gw ")
    bob.until("Decided: first ")
    bob.state("Shared")
    need("and then" not in str(bob.screen), str(bob.screen))
    # She has words of his that gusd does not have.
    ann.until(lambda: b"LOST ITS LAST SECONDS" in ann.raw, 60)
    ann.keys(["\x1bw", "n"])
    ann.state("Shared")
    ann.keys([DOWN, DOWN, END] + list(" Ann"))
    bob.until("Present: Ann")
    ann.quit()
    bob.quit()
    leg.stop()
    out = leg.opens("write", "minutes.gw")
    need("and then" not in out and "first" in out, out)
    for s, want in (ann, "first and then"), (bob, "first and then alone"):
        mine = asides(s)
        need(len(mine) == 1, "%s has %s" % (s.who, mine))
        r = leg.tool("gus", "write", "--export", "txt", "-o", os.path.join(leg.dir, s.who + ".txt"), mine[0])
        with open(os.path.join(leg.dir, s.who + ".txt")) as f:
            got = f.read()
        need(r.returncode == 0 and "Decided: " + want + "\n" in got, got)


def breaks(leg):
    """The same, and the line breaks while the new copy comes: the old one stays, he works on
    in it, and hears how far the new one is."""
    lines = text.lines
    text.lines = lines + "".join("%d. A line that says nothing at all about what was decided.\n" % i
                                 for i in range(1500))
    try:
        ann, bob = set_back(leg)
    finally:
        text.lines = lines
    ann.quit()
    leg.line(5000)
    leg.start()
    bob.until(lambda: re.search(r"00000004.gw from mill: (\d+) of ", bob.last()) and
              int(re.search(r"from mill: (\d+) of ", bob.last()).group(1)) >= 20, 90)
    bob.golden("anew", [23], True)
    bob.keys(" still")
    bob.until("and then alone still")
    need(len(bob.shelf("*.gwt")) == 1, str(bob.shelf()))
    leg.line("cut")
    bob.go(8)
    bob.keys("!")
    bob.until("alone still!")
    need(not bob.shelf("*.gwt") and not asides(bob), str(bob.shelf()))
    leg.line("open")
    bob.until("LOST ITS LAST SECONDS", 90)
    bob.until("alone still!")
    need(len(asides(bob)) == 1 and not bob.shelf("*.gwt"), str(bob.shelf()))
    bob.quit()
    leg.stop()


def loading(leg):
    """gusd reads a long document from a slow disk: who opens it sees a box, and who has it
    open works on and hears how far that is."""
    lines = text.lines
    text.lines = "".join("%d. A line that says nothing at all about what was decided.\n" % i for i in range(1500))
    text(leg, "minutes.gw")
    text.lines = lines
    slow = dict(G2_DISK=leg.store + ":" + os.path.join(leg.dir, "disk"), G2_SLOW="200")
    leg.start(**slow)
    bob = Session(leg, "bob", leg.addr())
    bob.until(lambda: re.search(r"mill prepares 00000004.gw: [1-9]\d?%", str(bob.screen)), 60)
    bob.golden("prepares", count=True)
    bob.until(smoke.State("Shared"), 120)
    leg.stop()
    bob.until("DOES NOT ANSWER")
    bob.keys("x")
    leg.start(**slow)
    bob.until("mill prepares 00000004.gw", 60)
    bob.keys("y", 0)
    bob.until("xy", 1)
    bob.until("is back", 120)
    bob.quit()
    leg.stop()
    need(leg.opens("write", "minutes.gw").startswith("xy"), "his work is not there")


def again(leg):
    """Closed and opened again: the shelf has it, without the server as well."""
    ann, bob = two(leg)
    bob.keys([DOWN, DOWN, DOWN, END] + list(" first"))
    bob.quit()
    ann.keys([DOWN, DOWN, END] + list(" Ann"))
    ann.until("Decided: first")
    leg.line("cut")
    bob = Session(leg, "bob", *bob.shelf("0*.gw"))
    bob.state("OFFLINE")
    bob.until("Decided: first")
    need("Ann" not in str(bob.screen), "where does that come from?")
    bob.keys([DOWN, DOWN, DOWN, END] + list(" then"))
    leg.line("open")
    bob.until("Present: Ann", 60)
    ann.until("Decided: first then", 60)
    # Work Offline, in the File menu.
    bob.keys(["\x1bf"])
    bob.until("Work Offline")
    bob.keys("w")
    bob.until("OFFLINE")
    bob.keys("!")
    bob.go(40)
    need("then!" not in str(ann.screen), "he is not offline")
    bob.keys(["\x1bf", "w"])
    ann.until("then!", 10)
    ann.quit()
    bob.quit()
    leg.stop()


def people(leg):
    """Each sees where the other one is, and how he comes, goes and is found."""
    text(leg, "minutes.gw")
    leg.start()
    ann = Session(leg, "ann", leg.addr())
    ann.until(smoke.State("Shared"))
    ann.go(2)
    need(" D " not in ann.last(), "somebody is there: " + ann.last())
    bob = Session(leg, "bob", leg.addr())
    bob.until(smoke.State("Shared"))
    # In a window with a left border the marks stand there (pair has one without).
    for s in ann, bob:
        s.keys(["\x1b", "w", "z"])
    # Both have one account, so the second one gets the next letter.
    ann.until(lambda: " D " in ann.last())
    bob.until(lambda: " C " in bob.last())
    bob.keys([DOWN, DOWN, END])
    ann.until(lambda: ann.screen.row(5)[2] == "D")
    ann.golden("people-ann")
    # The mark goes with the text that stands at it.
    ann.keys(["\r"])
    ann.until(lambda: ann.screen.row(6)[2] == "D", 5)
    need(ann.screen.row(5)[2] != "D", str(ann.screen))
    # People, and to where he is.
    ann.keys(["\x1b", "v"], 1)
    ann.keys("e", 1)
    ann.until("In This Document")
    ann.golden("people-list")
    ann.keys(["\r"], 1)
    ann.until("Par   4", 5)
    bob.until(lambda: bob.screen.row(6)[2] == "C")
    # His link breaks off: he is gone for her within a moment.
    bob.quit()
    ann.until(lambda: " D " not in ann.last() and ann.screen.row(6)[2] != "D", 5)
    ann.quit()
    leg.stop()


LEGS = [("people", people), ("pair", pair), ("lost", lost), ("sending", sending), ("slow", slow), ("away", away), ("restart", restart),
        ("killed", killed), ("behind", behind), ("breaks", breaks), ("loading", loading), ("again", again)]


def one(job):
    build, loud, name, fn = job
    t, leg, log = time.monotonic(), None, ""
    try:
        leg = Leg(build, name)
        fn(leg)
        bad = None
    except (Bad, RuntimeError) as e:
        bad = str(e)
    if leg and (bad or loud):
        log = ("\n".join(str(s.screen) for s in leg.sessions) + "\n" if loud else "") + \
            (leg.server.text()[-1500:] if leg.server else "")
    if leg:
        leg.close()
    return name, bad, log, time.monotonic() - t


def main():
    build = os.path.abspath(sys.argv[1])
    args = [a for a in sys.argv[2:] if a != "-v"]
    if args[:1] == ["cmmc"]:
        import guestpair
        return guestpair.main(build, "-v" in sys.argv)
    jobs = [(build, "-v" in sys.argv, n, f) for n, f in LEGS if not args or any(n.startswith(a) for a in args)]
    vpty.shim(build)
    failed, t = 0, time.monotonic()
    with multiprocessing.Pool(min(len(jobs), max(2, os.cpu_count() // 2))) as pool:
        for name, bad, log, secs in pool.imap_unordered(one, jobs, 1):
            print("%s %s (%.1f s)" % ("FAIL" if bad else "PASS", name, secs), flush=True)
            if bad or log:
                failed += bad is not None
                print("    " + ((bad or "") + "\n" + log).strip().replace("\n", "\n    "), flush=True)
    print("smoke-link: %d of %d legs %s (%.0f s)" % (failed or len(jobs), len(jobs),
                                                     "failed" if failed else "passed", time.monotonic() - t))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
