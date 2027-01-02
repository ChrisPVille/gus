#!/usr/bin/env python3
"""link.py -- the workgroup server and its clients (docs/phase3/server.md, 8.2).

    link.py host BUILDDIR [-v] [LEG...]     all legs, or those whose names begin so
    link.py cmmc BUILDDIR                   one session of each type in the guest

Every leg has a store, a clock and a directory of its own below BUILDDIR/link, so they
run side by side. gusd and the linkbots are the real programs with the sanitizers; they
talk over the Unix socket of the store, and their time passes only when none of them has
anything to do (tools/rig/vpty.py, Service). VT=0: in real time.
"""
import multiprocessing, os, random, re, resource, shutil, signal, socket, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(TOP, "tools", "rig"), os.path.join(TOP, "tools")]
import vpty, xfsess

NAMES = ["ann", "bob", "cy", "dee", "eve"]
EXT = {"write": "gw", "calc": "gc", "records": "grf"}
START = 1798884000              # 2027-01-02 10:00 UTC


class Bad(Exception):
    pass


def need(cond, what):
    if not cond:
        raise Bad(what)


class Leg:
    """A store below its directory, a clock, and gusd when it is started."""

    def __init__(self, build, name):
        self.name, self.build = name, os.path.abspath(build)
        self.dir = os.path.join(self.build, "link", name)
        shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(os.path.join(self.dir, "tmp"))
        self.store = os.path.join(self.dir, "s")
        self.env = {"PATH": "/usr/bin:/bin", "HOME": self.dir, "TMPDIR": os.path.join(self.dir, "tmp"),
                    "GUSLIB": os.path.join(self.build, "gen"), "TZ": "UTC", "LANG": "C.UTF-8",
                    "LOGNAME": os.environ.get("LOGNAME", ""), "USER": os.environ.get("USER", "")}
        self.clock = vpty.Clock(os.path.join(self.dir, "clock"))
        self.server, self.n, self.bots = None, 0, []
        r = self.tool("gusd", "init", "-d", self.store, given="boss\nboss\n")
        need(r.returncode == 0, "init: " + r.stdout)
        r = self.tool("linkbot", "users", self.store, *(["%s:pw-%s" % (n, n) for n in NAMES] + ["@"]))
        need(r.returncode == 0, "users: " + r.stdout)

    def tool(self, program, *args, given=None, cwd=None):
        """A program that ends by itself, in real time."""
        return subprocess.run([os.path.join(self.build, "host", program)] + list(args), env=self.env,
                              cwd=cwd or self.dir, input=given, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors="replace", timeout=300)

    def doc(self, name):
        return os.path.join(self.store, "lib", name)

    def base(self, kind, seed, name=None):
        """A document that the sessions of this seed begin with."""
        name = name or "%s%d.%s" % (kind, seed, EXT[kind])
        r = self.tool("linkbot", "base", kind, str(seed), self.doc(name))
        need(r.returncode == 0, "base: " + r.stdout)
        os.chmod(self.doc(name), 0o600)
        return name

    def start(self):
        out = os.path.join(self.dir, "gusd.out")
        old = os.path.getsize(out) if os.path.exists(out) else 0
        self.server = vpty.Service([os.path.join(self.build, "host", "gusd"), "run", "-f", "-d", self.store],
                                   self.dir, dict(self.env, G2_TIME=str(START)), self.clock, self.build, out)
        self.server.pump(20, lambda: " serves " in self.server.text()[old:])
        need(self.server.p.poll() is None, "gusd does not run: " + self.server.text()[-800:])

    def bot(self, *args):
        self.n += 1
        cwd = os.path.join(self.dir, "bot%d" % self.n)
        os.makedirs(cwd)
        b = vpty.Service([os.path.join(self.build, "host", "linkbot")] + [str(a) for a in args], cwd,
                         self.env, self.clock, self.build, cwd + ".out")
        self.bots.append(b)
        return b

    def run(self, *args, secs=7200):
        """A linkbot from its beginning to its end; what it printed."""
        b = self.bot(*args)
        self.ended([b], secs)
        return b.text()

    def ended(self, bots, secs=7200, good=True):
        for b in bots:
            rc = b.wait(secs)
            need(rc is not None, "a linkbot does not end: %s\n%s" % (b.p.args, b.text()[-1500:]))
            need(not good or rc == 0, "linkbot %s: status %s\n%s" % (b.p.args[1:], rc, b.text()[-3000:]))

    def stop(self, sig=signal.SIGTERM):
        """gusd ends well: its status, nothing of the sanitizers, no lock left."""
        s, self.server = self.server, None
        if s.p.poll() is None:
            s.signal(sig)
        rc = s.wait(60)
        need(rc == (0 if sig != signal.SIGKILL else -9), "gusd ended with %s:\n%s" % (rc, s.text()[-3000:]))
        s.close()
        need("ERROR: " not in s.text() and "runtime error" not in s.text(), s.text()[-5000:])

    def same_file(self, kind, name, sums):
        """The saved file is what the clients ended with, and the program itself opens it."""
        r = self.tool("linkbot", "sum", kind, self.doc(name))
        m = re.search(r"END file checksum (\w+) whole (\w+)", r.stdout)
        need(m and {m.group(1)} == sums, "the saved %s is another document: %s, not %s" % (name, r.stdout, sums))
        self.opens(kind, name)

    def opens(self, kind, name):
        """The standalone program reads it. Returns its text."""
        out = os.path.join(self.dir, name + ".out")
        module, to = {"write": ("write", "txt"), "calc": ("calc", "csv"), "records": ("cards", "csv")}[kind]
        r = self.tool("gus", module, "--export", to, "-o", out, self.doc(name))
        need(r.returncode == 0, "gus %s %s: %s" % (module, name, r.stdout))
        r = self.tool("gus", "journal", self.doc(name))
        need(r.returncode == 0, "gus journal %s: %s" % (name, r.stdout))
        with open(out, encoding="utf-8", errors="replace") as f:
            return f.read()

    def close(self):
        for b in self.bots + ([self.server] if self.server else []):
            b.close()


def sums(text, what="checksum"):
    return set(re.findall(r"END.* %s (\w+)" % what, text))


# ---- the legs ----

def fuzz(leg, kind, first, count):
    """Sessions of the fuzzer, with gusd as the server."""
    plan = [(first + i, 2 + (first + i) % 4, 90 + 37 * i % 120) for i in range(count)]
    names = [leg.base(kind, seed) for seed, _, _ in plan]
    leg.start()
    ends = []
    for (seed, clients, steps), name in zip(plan, names):
        out = leg.run("fuzz", leg.store, name, kind, seed, clients, steps)
        ends.append(sums(out))
        need(ends[-1] and ends[-1] != {"00000000"}, out)
    leg.stop()
    for name, s in zip(names, ends):
        leg.same_file(kind, name, s)


def free(leg, kind, groups, changes):
    """Everybody at once, in several programs; some break and come back."""
    name = leg.base(kind, 7)
    leg.start()
    bots = [leg.bot("free", leg.store, name, kind, 7, a, b, changes) for a, b in groups]
    leg.ended(bots)
    text = "".join(b.text() for b in bots)
    need(len(re.findall(r"^END ", text, re.M)) == sum(b - a + 1 for a, b in groups), text)
    need(len(set(re.findall(r"revision (\d+)", text))) == 1 and len(sums(text)) == 1 and
         len(sums(text, "whole")) == 1, text)
    leg.stop()
    leg.same_file(kind, name, sums(text))


def playable(s):
    """Whether a real server can do what a recorded session has it do: it refuses nobody
    for his role, keeps 256 batches, and knows no record set of the tests. In fuzz-claim
    one who comes back gets a batch of another one before his CATCHUP has arrived: that is
    so only where OPEN and CATCHUP are one call; a channel of gusd is silent until then."""
    data = s.pack()
    return s.type in (0, 1) and s.name != "fuzz-claim" and not any(
        e[2][:1] in (b"l",) or e[2][:1] == b"d" and e[2][2] == 2 for e in s.events) and len(data) < 30000


def play(leg, part, of):
    """The recorded sessions of tests/data/xf, over the line."""
    where = os.path.join(TOP, "tests", "data", "xf")
    todo = []
    for f in sorted(os.listdir(where)):
        s = xfsess.Session(os.path.join(where, f))
        if playable(s):
            todo.append(s)
    need(len(todo) > 50, "only %d sessions can be played" % len(todo))
    todo = todo[part::of]
    for s in todo:
        packed = os.path.join(leg.dir, s.name + ".ses")
        with open(packed, "wb") as f:
            f.write(s.pack())
        name = s.name + (".gw" if s.type == 0 else ".gc")
        parts = 1 + sum(e[2][:1] == b"z" for e in s.events)
        for i in range(parts):
            r = leg.tool("linkbot", "sbase", packed, leg.doc("%d-%s" % (i + 1, name) if i else name))
            need(r.returncode == 0, r.stdout)
    leg.start()
    for s in todo:
        name = s.name + (".gw" if s.type == 0 else ".gc")
        leg.run("play", leg.store, name, os.path.join(leg.dir, s.name + ".ses"))
    leg.stop()
    for s in todo:
        leg.opens("write" if s.type == 0 else "calc", s.name + (".gw" if s.type == 0 else ".gc"))


def steps(leg, name):
    """A file of steps, tests/link/NAME.steps."""
    leg.base("write", 3, "one.gw")
    leg.base("write", 4, "two.gw")
    leg.base("calc", 3, "book.gc")
    with open(leg.doc("note.xyz"), "w") as f:
        f.write("no document\n")
    leg.start()
    print(leg.run("steps", leg.store, os.path.join(HERE, name + ".steps")).strip())
    log = leg.server.text()
    leg.stop()
    return log


def logins(leg):
    with open(os.path.join(leg.store, "users")) as f:
        before = f.read()
    log = steps(leg, "logins")
    with open(os.path.join(leg.store, "users")) as f:
        need(f.read() == before, "the users have changed")
    need(log.count("login refused: ann") == 1 and log.count("login refused: nobody") == 1, log)
    need("a password is not changed over a link" in log, log)


def links(leg):
    steps(leg, "links")
    text = leg.opens("write", "one.gw")
    need("whole" in text and "half" not in text, text[:300])


def told(leg):
    """ADMIN: stop, over the Unix socket, by the account that gusd runs under."""
    leg.base("write", 3, "one.gw")
    leg.start()
    leg.run("steps", leg.store, os.path.join(HERE, "stop.steps"))
    need(leg.server.wait(20) == 0, leg.server.text())
    leg.stop()
    need("last" in leg.opens("write", "one.gw"), "the last change is not in the file")


def kept(text):
    return [w + " " for w in re.findall(r"^KEPT (\S+)", text, re.M)]


def end(leg, how, after):
    """gusd ends in the middle of the work: what it has acknowledged is there."""
    name = leg.base("write", 9)
    leg.start()
    bots = [leg.bot("mark", leg.store, name, i, 100000, 20 + 7 * i) for i in range(3)]
    leg.server.pump(after)
    count = lambda: sum(len(kept(b.text())) for b in bots)
    had = count()
    need(had > 20, "only %d words in %s s" % (had, after))
    if how == "term":
        # In the middle of a moment, when messages are on their way.
        leg.server.pump(5, lambda: count() > had + 3)
        leg.stop()
    elif how == "kill":
        leg.server.pump(5, lambda: count() > had + 3)
        leg.stop(signal.SIGKILL)
    leg.ended(bots, 60)
    text = "".join(b.text() for b in bots)
    need(text.count("link %d," % (-12 if how == "term" else -14)) == 3, text[-600:])
    # Another start: after a stop the file is there, after a crash the journal as well.
    leg.start()
    leg.run("steps", leg.store, os.path.join(HERE, "look.steps"))
    log = leg.server.text()
    need(("recovered" in log) == (how == "kill"), log)
    leg.stop()
    words = leg.opens("write", name).replace("\n", " ")
    lost = [w for w in kept(text) if w not in words]
    need(not lost, "%d of %d words that were acknowledged are lost: %s" % (len(lost), len(kept(text)), lost[:5]))


def full(leg):
    """No file can grow any more: the document is given up, the others and gusd go on, and
    nobody was told of anything that is not on the disk."""
    name = leg.base("write", 9)
    limit = os.path.getsize(leg.doc("." + name + ".gj")) + 30000
    leg.base("write", 4, "two.gw")
    leg.start()
    resource.prlimit(leg.server.p.pid, resource.RLIMIT_FSIZE, (limit, limit))
    bots = [leg.bot("mark", leg.store, name, i, 100000, 20) for i in range(2)]
    leg.ended(bots, 3600)
    text = "".join(b.text() for b in bots)
    need(len(re.findall(r"END .* link 0, channel (2|16)\b", text)) == 2, text[-600:])
    # The link lives, and so does the other document, until its journal is as long.
    leg.run("steps", leg.store, os.path.join(HERE, "two.steps"))
    leg.stop()
    need("not served any more" in open(os.path.join(leg.dir, "gusd.out")).read(), "no line in the log")
    leg.start()
    leg.run("steps", leg.store, os.path.join(HERE, "look.steps"))
    leg.stop()
    words = leg.opens("write", name).replace("\n", " ")
    lost = [w for w in kept(text) if w not in words]
    need(len(kept(text)) > 50 and not lost, "%d of %d are lost: %s" % (len(lost), len(kept(text)), lost[:5]))


def commands(leg):
    """init, passwd, the lock."""
    def gusd(*args, given=None):
        return leg.tool("gusd", *args, "-d", leg.store, given=given)
    users = os.path.join(leg.store, "users")

    def read():
        with open(users) as f:
            return f.read()
    need(gusd("init", given="x\nx\n").returncode == 1, "init over a store")
    before = read()
    need(re.search(r"^admin:Administrator:.*:a$", before, re.M), before)
    for given in "one\ntwo\n", "", "\n\n", "x" * 65 + "\n" + "x" * 65 + "\n":
        need(gusd("passwd", "ann", given=given).returncode == 1 and read() == before, "passwd took " + given)
    need(gusd("passwd", "nobody", given="x\nx\n").returncode == 1 and read() == before, "passwd for nobody")
    need(leg.tool("gusd", "passwd", "-d", leg.store).returncode == 2, "passwd without a name")
    need(leg.tool("gusd", "run", "-f", "-d", leg.dir).returncode == 1, "run without a store")
    mode = lambda p: os.stat(os.path.join(leg.store, p)).st_mode & 0o777
    need((mode("."), mode("lib"), mode("users")) == (0o711, 0o700, 0o600), "modes")
    leg.base("write", 3, "one.gw")
    leg.start()
    need(mode("sock") == 0o666, "mode of the socket")
    r = gusd("passwd", "ann", given="new\nnew\n")
    need(r.returncode == 1 and "stop it first" in r.stdout and read() == before, "passwd while a server runs")
    r = gusd("run", "-f")
    need(r.returncode == 1 and "already" in r.stdout, "a second server: " + r.stdout)
    leg.stop()
    need(gusd("passwd", "ann", given="new\nnew\n").returncode == 0 and read() != before, "passwd")
    changed = [l for l in zip(before.split("\n"), read().split("\n")) if l[0] != l[1]]
    need(len(changed) == 2 and changed[0][0].startswith("ann:"), "others have changed, too")
    leg.start()
    leg.run("steps", leg.store, os.path.join(HERE, "newpass.steps"))
    leg.stop()
    # Settings that are not right; then one that is.
    conf = os.path.join(leg.store, "gusd.conf")
    for line in "links 0", "listen tcp:127.0.0.1:4870", "nonsense 1":
        with open(conf, "w") as f:
            f.write("# mine\n" + line + "\n")
        r = gusd("run", "-f")
        need(r.returncode == 1 and "gusd.conf, line 2" in r.stdout, r.stdout)
    with open(conf, "w") as f:
        f.write("links 2\nname mill\n")
    leg.start()
    need('"mill" serves 1 documents' in leg.server.text(), leg.server.text())
    leg.run("steps", leg.store, os.path.join(HERE, "two-links.steps"))
    leg.stop()


def varint(n):
    out = b""
    while True:
        out = bytes([n & 0x7F | (0x80 if out else 0)]) + out
        n >>= 7
        if not n:
            return out


def frame(kind, channel, payload):
    return bytes([kind]) + varint(channel) + varint(len(payload)) + payload


def hostile(leg, seed):
    """Nonsense from many links, before the login and after it, while others work."""
    name = leg.base("write", 5)
    leg.start()
    work = leg.bot("free", leg.store, name, "write", 5, 0, 2, 150)
    rnd = random.Random(seed)
    hello = b"GUS" + bytes([1, 0, 1]) + varint(4096) + varint(28672) + varint(1) + b"\x01\x00" + \
        b"\x01\x00" * 2 + b"\x01\x02" + b"\x01x" * 2
    valid = [frame(32, 1, varint(4) + b"\0" * 4 + b"\0\0\0\x01" + varint(900)),
             frame(49, 1, b"\0\0\0"), frame(48, 1, b"\0\x01\x0b\x01\0\x07\x01\0\x02\0\x01a\0"),
             frame(34, 1, b""), frame(9, 1, varint(5000)), frame(4, 0, b"x"), frame(27, 0, b"\x01\x01\0"),
             frame(26, 0, b"\x07" + b"\0" * 8 + b"\x10" + b"\0" * 48), frame(16, 0, b"\x01\x01\0"),
             frame(0x80 | 48, 1, b"\0" * 200), frame(56, 1, b"\x03cmt\x20"), frame(58, 1, b"\0\0")]
    ended = 0
    links = []

    def burst():
        nonlocal ended
        for _ in range(4):
            try:
                s = socket.socket(socket.AF_UNIX)
                s.settimeout(0.02)
                s.connect(os.path.join(leg.store, "sock"))
            except OSError:
                s.close()
                continue
            data = b""
            if rnd.random() < 0.8:
                data = frame(1, 0, hello) + frame(2, 0, b"\x05")
                for _ in range(rnd.randrange(1, 12)):
                    f = bytearray(rnd.choice(valid))
                    for _ in range(rnd.choice((0, 0, 1, 1, 2, 5))):
                        f[rnd.randrange(len(f))] = rnd.randrange(256)
                    if rnd.random() < 0.1:
                        f = f[:rnd.randrange(len(f))]
                    data += bytes(f)
            else:
                data = bytes(rnd.randrange(256) for _ in range(rnd.randrange(1, 3000)))
            try:
                s.sendall(data)
            except OSError:
                pass
            links.append(s)
        while len(links) > 8:
            s = links.pop(0)
            try:
                while s.recv(65536):
                    pass
                ended += 1
            except OSError:
                pass
            s.close()
    for _ in range(150):
        leg.server.pump(0.3)
        need(leg.server.p.poll() is None, leg.server.text()[-4000:])
        burst()
    for s in links:
        s.close()
    leg.ended([work])
    need(ended > 100, "only %d links were ended" % ended)
    need(len(sums(work.text())) == 1, work.text())
    leg.stop()
    leg.opens("write", name)


def tree():
    """Every leg: its name, its function and what that gets."""
    legs = []
    for kind, groups, changes in (("write", 3, 8), ("calc", 3, 5), ("records", 3, 6)):
        legs += [("fuzz-%s%d" % (kind, i), fuzz, (kind, 100 * i + 1, changes)) for i in range(groups)]
    legs += [("free-write", free, ("write", [(0, 1), (2, 2), (3, 4)], 200)),
             ("free-records", free, ("records", [(0, 0), (1, 2)], 200)),
             ("free-calc", free, ("calc", [(0, 3)], 150))]
    legs += [("play%d" % i, play, (i, 4)) for i in range(4)]
    legs += [("end-term%d" % i, end, ("term", 2 + 1.37 * i)) for i in range(4)]
    legs += [("end-kill%d" % i, end, ("kill", 2 + 1.37 * i)) for i in range(2)]
    legs += [("logins", logins, ()), ("links", links, ()), ("told", told, ()), ("full", full, ()),
             ("commands", commands, ())]
    legs += [("hostile%d" % i, hostile, (i,)) for i in range(3)]
    return legs


def one(job):
    build, loud, name, fn, args = job
    t, leg = time.monotonic(), None
    try:
        leg = Leg(build, name)
        fn(leg, *args)
        bad = None
    except (Bad, RuntimeError, subprocess.TimeoutExpired) as e:
        bad = str(e)
    log = leg.server.text()[-3000:] if leg and leg.server and (bad or loud) else ""
    if leg:
        leg.close()
    return name, bad, log, time.monotonic() - t


def main():
    target, build = sys.argv[1:3]
    args = [a for a in sys.argv[3:] if a != "-v"]
    loud = "-v" in sys.argv[3:]
    if target == "cmmc":
        import guest
        return guest.main(build, args)
    jobs = [(build, loud, n, f, a) for n, f, a in tree() if not args or any(n.startswith(x) for x in args)]
    vpty.shim(os.path.abspath(build))
    failed, t = 0, time.monotonic()
    with multiprocessing.Pool(min(len(jobs), max(2, os.cpu_count() // 2))) as pool:
        for name, bad, log, secs in pool.imap_unordered(one, jobs, 1):
            print("%s %s (%.1f s)" % ("FAIL" if bad else "PASS", name, secs), flush=True)
            if bad or log:
                failed += bad is not None
                print("    " + ((bad or "") + "\n" + log).strip().replace("\n", "\n    "), flush=True)
    print("link: %d of %d legs %s (%.0f s)" % (failed or len(jobs), len(jobs), "failed" if failed else "passed",
                                               time.monotonic() - t))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
