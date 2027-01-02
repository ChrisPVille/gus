#!/usr/bin/env python3
"""link.py -- the workgroup server and its clients (docs/phase3/server.md, 8.2).

    link.py host BUILDDIR [-v] [LEG...]     all legs, or those whose names begin so
    link.py cmmc BUILDDIR                   one session of each type in the guest

Every leg has a store, a clock and a directory of its own below BUILDDIR/link, so they
run side by side. gusd and the linkbots are the real programs with the sanitizers; they
talk over the Unix socket of the store, and their time passes only when none of them has
anything to do (tools/rig/vpty.py, Service). VT=0: in real time.
"""
import multiprocessing, os, random, re, resource, shutil, signal, socket, subprocess, sys, time, traceback

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [HERE, os.path.join(TOP, "tools", "rig"), os.path.join(TOP, "tools")]
import vpty, xfsess, disk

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

    def __init__(self, build, name, like=None):
        """like: a leg whose store this one begins with."""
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
        if like:
            shutil.copytree(like.store, self.store)
            return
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
        if kind == "records":
            os.remove(self.doc("." + name + ".gj"))     # the fuzzer's type has another name
        return name

    def start(self, dies=False, **env):
        """dies: it may end before it serves, and says whether it has not."""
        out = os.path.join(self.dir, "gusd.out")
        old = os.path.getsize(out) if os.path.exists(out) else 0
        self.server = vpty.Service([os.path.join(self.build, "host", "gusd"), "run", "-f", "-d", self.store],
                                   self.dir, dict(self.env, G2_TIME=str(START), **env), self.clock, self.build, out)
        self.server.pump(20, lambda: " serves " in self.server.text()[old:])
        alive = self.server.p.poll() is None
        need(alive or dies, "gusd does not run: " + self.server.text()[-800:])
        return alive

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

    def server_text(self):
        with open(os.path.join(self.dir, "gusd.out")) as f:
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


# ---- what gusd keeps (4.4, 4.5) ----

def ends(text):
    return re.findall(r"^END \w+ revision (\d+) checksum (\w+) whole (\w+)", text, re.M)


def agree(leg, kind, name, text, n):
    """All n ended with the same; and so does who comes after another start, and the
    file."""
    need(len(ends(text)) == n and len(set(ends(text))) == 1, text[-3000:])
    leg.start()
    last = leg.run("keep", leg.store, name, kind, 1, 4, 4, 0, 0)
    leg.stop()
    need(ends(last) == ends(text)[:1], "after another start it is another: %s, not %s" % (last, ends(text)[0]))
    leg.same_file(kind, name, sums(text))


def keep(leg, kind, groups, changes, stops):
    """gusd is stopped or dies again and again while they work: nothing that anybody was
    told of is lost, nobody needs a new copy, and all end with the same."""
    name = leg.base(kind, 11)
    leg.start()
    bots = [leg.bot("keep", leg.store, name, kind, 11, a, b, changes, 1) for a, b in groups]
    epoch, log, seen = 1, 0, 0
    for after, how in stops:
        leg.server.pump(after)
        need(any(b.p.poll() is None for b in bots), "they have ended before gusd")
        leg.stop(signal.SIGKILL if how == "kill" else signal.SIGTERM)
        leg.bots[0].pump(0.05)          # they notice
        downs = [int(r) for b in bots for r in re.findall(r"^DOWN \w+ revision (\d+)", b.text(), re.M)]
        leg.start()
        leg.server.pump(3)
        now = leg.server.text()
        new, log = now[log:], len(now)
        fork = re.findall(r"epoch (\d+) begins at revision (\d+)", new)
        epoch += how == "kill"
        need([int(e) for e, _ in fork] == [epoch] * (how == "kill"), new)
        need(how != "kill" or int(fork[0][1]) >= max(downs[seen:]), "%s, but they had %s" % (fork, downs[seen:]))
        seen = len(downs)
    leg.ended(bots)
    leg.stop()
    text = "".join(b.text() for b in bots)
    n = sum(b - a + 1 for a, b in groups)
    need("ASIDE" not in text and len(re.findall(r"^BACK \w+ new", text, re.M)) == n and
         len(re.findall(r"^BACK \w+ known", text, re.M)) >= n * len(stops), text[-3000:])
    agree(leg, kind, name, text, n)


def asides(leg, text):
    """What was put aside is what they had."""
    for who, total, file in re.findall(r"^ASIDE (\w+) lost .* checksum (\w+) file (\S+)", text, re.M):
        kind = {"gw": "write", "gc": "calc", "grf": "records"}[file.split(".")[1]]
        path = [os.path.join(b, file) for b in (os.path.join(leg.dir, "bot%d" % (i + 1)) for i in range(leg.n))]
        path = [p for p in path if os.path.exists(p)]
        need(len(path) == 1, "no file %s of %s" % (file, who))
        need(sums(leg.tool("linkbot", "sum", kind, path[0]).stdout) == {total}, "%s is another document" % file)


def session(leg, name, kind, n):
    """Three people at two machines; their work has a pause in which gusd saves."""
    return [leg.bot("keep", leg.store, name, kind, n, 0, 1, 14, 37000),
            leg.bot("keep", leg.store, name, kind, n, 2, 2, 30, 37000)]


def power(leg, kind, at, seed, strict, again, make=session, slow=0):
    """The power fails before the at-th thing that gusd does to its disk. False: it does
    not do so many. slow: each of them takes so many ms, as long as there is a cut to come."""
    name = os.listdir(os.path.join(leg.store, "lib"))
    name = [n for n in name if not n.startswith(".")][0]
    bots, rounds = [], 0
    while True:
        rounds += 1
        d, notes = disk.Disk(leg.store), os.path.join(leg.dir, "disk%d" % rounds)
        cut = {"G2_DISK": leg.store + ":" + notes, "G2_CUT": str(at)} if rounds == 1 or rounds == 2 and again else {}
        if rounds == 2 and again:
            cut["G2_CUT"] = str(again)
        if cut and slow:
            cut["G2_SLOW"] = str(slow)
        up = leg.start(dies=bool(cut), **cut)
        if up and not bots:
            bots = make(leg, name, kind, at)
        if up:
            leg.server.pump(7200, lambda: all(b.p.poll() is not None for b in bots))
        if leg.server.p.poll() is None:
            leg.server.signal(signal.SIGTERM)
        rc = leg.server.wait(60)
        log = leg.server.text()
        need("ERROR: " not in log and "runtime error" not in log, log[-5000:])
        leg.server.close()
        leg.server = None
        if rc == 0:
            break
        need(rc == -9 and cut, "gusd ended with %s:\n%s" % (rc, log[-3000:]))
        if os.path.exists(notes):
            d.read(notes, strict)
        disk.put(leg.store, d.fail(seed))
    if rounds == 1:
        return False
    leg.ended(bots)
    lost = 0
    forks = [(int(e), int(r)) for e, r in re.findall(r"epoch (\d+) begins at revision (\d+)", log)]
    for b in bots:
        text = b.text()
        for who in set(re.findall(r"^DOWN (\w+) ", text, re.M)):
            had = None
            for m in re.finditer(r"^(?:DOWN %s revision (\d+) before (\d+) .*|BACK %s (\w+) epoch (\d+) .*)$" % (who, who),
                                 text, re.M):
                if m.group(1):
                    # Several times in a row, if gusd was not there long.
                    had = int(m.group(1)), int(m.group(2)), had[2] if had else epoch
                elif had:
                    since = [r for e, r in forks if had[2] < e <= int(m.group(4))]
                    need(m.group(3) in ("known", "lost"), "%s is %s\n%s" % (who, m.group(3), text))
                    need((m.group(3) == "known") == all(had[0] <= r for r in since),
                         "%s had %s, is %s, and the epochs are %s" % (who, had, m.group(3), forks))
                    need(all(had[1] <= r for r in since), "more than 5 s are lost: %s %s %s" % (who, had, forks))
                    lost += m.group(3) == "lost"
                    had = None
                if m.group(4):
                    epoch = int(m.group(4))
    text = "".join(b.text() for b in bots)
    need(text.count("ASIDE") == lost, text)
    asides(leg, text)
    agree(leg, kind, name, text, 3)
    return True


def every(leg, kind, first, step, one, variants):
    """one() for each place first, first + step ... of a session, each in a store of its
    own, until there is none."""
    leg.base(kind, 13)
    at, n, lost = first, 0, 0
    while True:
        for v in variants:
            sub = Leg(leg.build, "%s/%d%s" % (leg.name, at, v[0][0]), leg)
            try:
                more = one(sub, kind, at, *v[1:])
                lost += sum(b.text().count("ASIDE") for b in sub.bots)
            except (Bad, RuntimeError, subprocess.TimeoutExpired) as e:
                raise Bad("%s, place %d, %s: %s" % (kind, at, v[0], e))
            finally:
                sub.close()
            if not more:
                need(n > 0, "a session has no places")
                return "%d times, up to %d, %d copies put aside" % (n, at, lost)
            shutil.rmtree(sub.dir)
            n += 1
        at += step


def no_room(leg, kind, at, count):
    """The disk is full from the at-th thing on that gusd does to it, for count of them."""
    name = [n for n in os.listdir(os.path.join(leg.store, "lib")) if not n.startswith(".")][0]
    d, notes = disk.Disk(leg.store), os.path.join(leg.dir, "disk")
    env = {"G2_DISK": leg.store + ":" + notes, "G2_FULL": "%d:%d" % (at, count)}
    if not leg.start(dies=True, **env):
        need("disk is full" in leg.server.text(), leg.server.text())
        leg.server.close()
        leg.server = None
        leg.start()
    bots = session(leg, name, kind, at)
    leg.ended(bots)
    leg.stop()
    text = "".join(b.text() for b in bots)
    need("ASIDE" not in text, text)
    agree(leg, kind, name, text, 3)
    d.read(notes, False)
    return d.ops >= at


def behind(leg):
    """Who comes when the file is old waits until it is written again, and hears how far
    that is; the others work on meanwhile."""
    leg.base("write", 3, "one.gw")
    many_lines(leg, "one.gw")
    leg.start(G2_DISK=leg.store + ":" + os.path.join(leg.dir, "disk"), G2_SLOW="30")
    bots = [leg.bot("mark", leg.store, "one.gw", i, 2300, 20) for i in range(2)]
    journal = leg.doc(".one.gw.gj")
    goes = leg.bot("keep", leg.store, "one.gw", "write", 1, 3, 3, 0, 0)
    # One after about 60 batches, one after more than 256: the save that began after 200 was
    # overtaken by these two and would be tried again later, but now somebody waits for it.
    for secs, size in (1, 4000), (3, 18500):
        leg.server.pump(20, lambda: os.path.exists(journal) and os.path.getsize(journal) > size)
        bots.append(leg.bot("keep", leg.store, "one.gw", "write", 1, secs + 1, secs + 1, 0, 0))
    # He does not hear that somebody goes of whom he has not been told yet.
    leg.server.pump(0.5)
    need("PROGRESS" not in bots[3].text() and "BACK" not in bots[3].text(), "he does not wait")
    goes.signal(signal.SIGKILL)
    leg.ended(bots)
    for secs in 1, 3:
        out = bots[2 + secs // 3].text()
        m = re.search(r"BACK \w+ new epoch 1 revision 0 of (\d+) copy (\d+) told (\d+)", out)
        need(m, out)
        rev, copy, told = map(int, m.groups())
        need(rev > 50 and (rev > 256) == (secs == 3) and rev - copy <= 256 and (told > 0) == (secs == 3), out)
    need(all(len(kept(b.text())) == 2300 for b in bots[:2]), "they were disturbed")
    leg.stop()
    # A journal is not made shorter as that of a document that one person works on, which
    # is done from 256 KB on.
    need(os.path.getsize(leg.doc(".one.gw.gj")) > 262144 + 4096, "the journal is short")
    had = len(leg.server_text())
    leg.start()
    leg.run("keep", leg.store, "one.gw", "write", 1, 3, 3, 0, 0)
    leg.stop()
    need("anew" not in leg.server_text()[had:], leg.server_text()[had:])


def loads(leg, kind):
    """gusd dies, and then dies or is stopped again and again while it reads the document
    back from a slow disk. The others are served meanwhile, who waits hears of it, and nothing is
    lost. Then .gm is wrong about the places in the journal: they are found without it."""
    slow = dict(G2_DISK=leg.store + ":" + os.path.join(leg.dir, "disk"), G2_SLOW="30")
    name = leg.base(kind, 17)
    leg.base("write", 3, "two.gw")
    leg.start()
    bots = [leg.bot("keep", leg.store, name, kind, 17, 0, 1, 260, 1),
            leg.bot("keep", leg.store, "two.gw", "write", 3, 4, 4, 300, 1)]
    gm = leg.doc("." + name + ".gm")
    leg.server.pump(120, lambda: os.path.exists(gm) and b"\nsaved 0 " not in open(gm, "rb").read())
    leg.server.pump(12)
    leg.stop(signal.SIGKILL)
    for i in range(20):
        leg.start(**slow)
        leg.server.pump(0.2 + 0.17 * i)
        leg.stop(signal.SIGTERM if i % 5 == 4 else signal.SIGKILL)
    leg.start(**slow)
    leg.ended(bots)
    leg.stop(signal.SIGKILL)
    text = [b.text() for b in bots]
    need("ASIDE" not in "".join(text) and "anew" not in leg.server_text(), "".join(text)[-3000:])
    with open(gm) as f:
        was = f.read()
    saved = re.search(r"^saved (\d+) (\d+)$", was, re.M)
    need(saved and int(saved.group(1)) > 0, was)
    size = os.path.getsize(leg.doc("." + name + ".gj"))
    for off in int(saved.group(2)), int(saved.group(2)) + 1, int(saved.group(2)) - 1, size, size + 99:
        for names in None, 0, 9, size - 3, size + 99:
            now = was.replace(saved.group(0), "saved %s %d" % (saved.group(1), off))
            if names is not None:
                now = re.sub(r"^names \d+\n", "names %d\n" % names if names else "", now, flags=re.M)
            with open(gm, "w") as f:
                f.write(now)
            had = len(leg.server_text())
            leg.start(**slow)
            out = leg.run("load", leg.store, name, 600)
            told = int(re.search(r"(\d+) PROGRESS", out).group(1))
            ms = int(re.search(r" in (\d+) ms", out).group(1))
            need(told >= ms // 1100, out)
            end = leg.run("keep", leg.store, name, kind, 1, 3, 3, 0, 0)
            leg.stop(signal.SIGKILL)
            need(ends(end) == ends(text[0])[:1], "saved at %d, names at %s: %s" % (off, names, end))
            need("anew" not in leg.server_text()[had:], leg.server_text()[had:])
    agree(leg, kind, name, text[0], 2)
    agree(leg, "write", "two.gw", text[1], 1)
    waits = [int(ms) for ms in re.findall(r"others waited (\d+) ms", leg.server_text())]
    # 420 ms on a quiet host. What a busy one takes from gusd counts, too; without the turns in
    # between it is the whole load, seconds.
    need(max(waits) <= 700, "others waited %d ms" % max(waits))
    return "others waited %d ms at most" % max(waits)


def point(leg):
    """gusd dies when a save is in the journal and the file does not have its name yet. The
    file is completed at the start: not later, when gusd takes it for an older one."""
    leg.base("write", 3, "one.gw")
    leg.start()
    leg.run("mark", leg.store, "one.gw", 0, 5, 20)
    leg.stop()
    leg.start(G2_DIE="rename:one.gw")
    bots = [leg.bot("mark", leg.store, "one.gw", i, 20, 20) for i in range(2)]
    leg.ended(bots)
    leg.server.pump(40, lambda: leg.server.p.poll() is not None)
    need(leg.server.wait(5) == -9, "gusd did not die")
    leg.server.close()
    leg.start()
    # So few that it is not saved again for the one who comes new, but for so long that
    # doc_tick() would go on with an unfinished save.
    bots = [leg.bot("mark", leg.store, "one.gw", 2, 60, 2500)]
    leg.server.pump(120)
    bots.append(leg.bot("keep", leg.store, "one.gw", "write", 1, 4, 4, 0, 0))
    leg.ended(bots)
    leg.stop()
    leg.same_file("write", "one.gw", sums(bots[-1].text()))


def foreign(leg):
    """A document that was changed without gusd begins anew, wherever the power fails as
    it does so: nobody may go on with a copy of before."""
    leg.base("write", 3, "one.gw")
    at = 0
    while True:
        at += 1
        sub = Leg(leg.build, "%s/%d" % (leg.name, at), leg)
        try:
            sub.start()
            away = sub.bot("steps", sub.store, os.path.join(HERE, "foreign.steps"))
            sub.server.pump(2)
            sub.stop()
            r = sub.tool("linkbot", "touch", sub.doc("one.gw"))
            need(r.returncode == 0, r.stdout)
            size = os.path.getsize(sub.doc(".one.gw.gj"))
            d, notes = disk.Disk(sub.store), os.path.join(sub.dir, "disk")
            up = sub.start(dies=True, G2_DISK=sub.store + ":" + notes, G2_CUT=str(at))
            other = sub.bot("keep", sub.store, "one.gw", "write", 1, 4, 4, 0, 0)
            lost = not up or not sub.server.pump(85)
            if not lost:
                # All places were tried. Where its numbers begin is known, too.
                with open(sub.doc(".one.gw.gx"), "rb") as f:
                    need(int.from_bytes(f.read(4), "big") >= size, "the .gx is that of before")
                break
            sub.server.close()
            d.read(notes, at % 2)
            disk.put(sub.store, d.fail(at if at % 3 else None))
            sub.start()
            sub.ended([other, away])
            sub.stop()
        except Bad as e:
            raise Bad("place %d: %s" % (at, e))
        finally:
            sub.close()
        shutil.rmtree(sub.dir)
    need(at > 20, "only %d places" % at)


def many_lines(leg, name):
    """So long a file that two people overtake a save in steps."""
    with open(leg.doc(name), "a") as f:
        for i in range(1500):
            f.write("@p The mill stands at the river, %d.\n" % i)


def burst(leg, first):
    """The power fails while a long text is saved after 200 batches, in the middle of a
    burst of more, on a slow disk; and again when it is read back."""
    name = leg.base("write", 13)
    many_lines(leg, name)
    make = lambda sub, name, kind, at: [sub.bot("keep", sub.store, name, kind, at, 0, 2, 260, 1)]
    n, at, lost = 0, 100 + first, 0
    while True:
        sub = Leg(leg.build, "%s/%d" % (leg.name, at), leg)
        try:
            more = power(sub, "write", at, at if at % 3 else None, at % 2, 5 + at % 40, make, 30)
            lost += sum(b.text().count("ASIDE") for b in sub.bots)
        except (Bad, RuntimeError, subprocess.TimeoutExpired) as e:
            raise Bad("place %d: %s" % (at, e))
        finally:
            sub.close()
        if not more:
            need(n > 5, "only %d places" % n)
            return "%d times, up to %d, %d copies put aside" % (n, at, lost)
        shutil.rmtree(sub.dir)
        n, at = n + 1, at + 36


def saves(leg):
    """People who never pause: the file is written all the same after 200 batches, so that little
    has to be read back after a crash."""
    leg.base("write", 3, "one.gw")
    leg.start()
    leg.ended([leg.bot("mark", leg.store, "one.gw", 0, 450, 20)])
    leg.stop(signal.SIGKILL)
    leg.start()
    leg.run("keep", leg.store, "one.gw", "write", 1, 3, 3, 0, 0)
    m = re.search(r"one.gw: (\d+) changes recovered", leg.server_text())
    need(m and 0 < int(m.group(1)) <= 260, leg.server_text())
    leg.stop()


def unload(leg):
    """A document that nobody has open goes after a minute; who comes back is known."""
    leg.base("write", 3, "one.gw")
    leg.start()
    leg.run("steps", leg.store, os.path.join(HERE, "away.steps"))
    log = leg.server.text()
    need(log.count("one.gw: unloaded") == 1 and "epoch" not in log, log)
    leg.stop()
    need("before" in leg.opens("write", "one.gw") and "after" in leg.opens("write", "one.gw"), "words are lost")


def cap(leg):
    """More documents than there is memory for: those go that nobody uses, the one that
    was used last at the end, and nothing is lost."""
    with open(os.path.join(leg.store, "gusd.conf"), "a") as f:
        f.write("memory 300\n")
    names = [leg.base("write", 20 + i, "d%d.gw" % i) for i in range(12)]
    leg.base("write", 3, "one.gw")
    leg.start()
    # This one is in use all the time.
    stays = leg.bot("keep", leg.store, "one.gw", "write", 5, 0, 1, 40, 60000)
    text = {n: "" for n in names}
    for turn in range(3):
        for n in names:
            text[n] += leg.run("mark", leg.store, n, turn, 5, 50)
    leg.ended([stays])
    log = leg.server.text()
    gone = re.findall(r"(d\d+)\.gw: unloaded", log)
    need(len(gone) >= 24 and "one.gw: unloaded" not in log, log)
    # The oldest first: they were used in the order of their names.
    need(gone == ["d%d" % (i % 12) for i in range(len(gone))], str(gone))
    need("cannot" not in log and "epoch" not in log, log)
    leg.stop()
    for n in names:
        words = leg.opens("write", n).replace("\n", " ")
        need(len(kept(text[n])) == 15 and all(w in words for w in kept(text[n])), "%s has lost words" % n)
    # Everything is in use: the next one is refused, and the others work on.
    with open(os.path.join(leg.store, "gusd.conf"), "a") as f:
        f.write("memory 300\n")
    leg.start()
    bots = [leg.bot("mark", leg.store, n, i % 3, 60, 100) for i, n in enumerate(names)]
    leg.ended(bots, good=False)
    log = leg.server.text()
    n = len(re.findall(r"cannot be opened: no memory|cannot be opened: .*memory", log, re.I))
    good = [b for b in bots if b.p.returncode == 0]
    need(0 < n == len(bots) - len(good) and len(good) > 2, "%d refused, %d good\n%s" % (n, len(good), log[-2000:]))
    need(all(len(kept(b.text())) == 60 for b in good), "they were disturbed")
    leg.stop()


def many(leg):
    """More copies than there are numbers: the one that was away the longest is forgotten."""
    leg.base("write", 3, "one.gw")
    leg.start()
    first = leg.bot("steps", leg.store, os.path.join(HERE, "forgotten.steps"))
    leg.server.pump(3)
    for i in range(33):
        leg.run("keep", leg.store, "one.gw", "write", i, 1 + i % 4, 1 + i % 4, 1, 1)
    leg.ended([first])
    log = leg.server.text()
    need(log.count("is forgotten") == 3 and "the copy of ann on here is forgotten" in log, log)
    leg.stop()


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
    for kind in "write", "calc", "records":
        legs += [("keep-%s%d" % (kind, i), keep, (kind, [(0, 0), (1, 2), (3, 3)][i % 2:], 60, stops)) for i, stops in
                 enumerate([[(2.13, "kill"), (1.3, "kill"), (1.77, "kill")], [(2.5, "term"), (3, "term")],
                            [(1.9, "term"), (1.21, "kill"), (2, "term"), (1.07, "kill")]])]
        for i in range(PARTS):
            legs += [("power-%s%d" % (kind, i), every, (kind, i + 1, PARTS, power, [
                         ("nothing", None, False, 0), ("some", i + 1, True, 0), ("twice", i + 7, False, 1 + 3 * i)])),
                     ("room-%s%d" % (kind, i), every, (kind, i + 1, PARTS, no_room, [("one", 1), ("ten", 10)]))]
    legs += [("burst%d" % i, burst, (9 * i,)) for i in range(4)]
    legs += [("loads-" + k, loads, (k,)) for k in ("write", "calc", "records")]
    legs += [("unload", unload, ()), ("behind", behind, ()), ("saves", saves, ()),
             ("foreign", foreign, ()), ("point", point, ()), ("cap", cap, ()), ("many", many, ())]
    legs += [("logins", logins, ()), ("links", links, ()), ("told", told, ()), ("full", full, ()),
             ("commands", commands, ())]
    legs += [("hostile%d" % i, hostile, (i,)) for i in range(3)]
    return legs


PARTS = 12                      # of the places of a session


def one(job):
    build, loud, name, fn, args = job
    t, leg, said = time.monotonic(), None, None
    try:
        leg = Leg(build, name)
        said = fn(leg, *args)
        bad = None
    except (Bad, RuntimeError, subprocess.TimeoutExpired) as e:
        bad = str(e)
    except Exception:
        bad = traceback.format_exc()
    log = leg.server.text()[-3000:] if leg and leg.server and (bad or loud) else ""
    if leg:
        leg.close()
    return name, bad, log, time.monotonic() - t, said if not bad else None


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
        for name, bad, log, secs, said in pool.imap_unordered(one, jobs, 1):
            print("%s %s (%.1f s)%s" % ("FAIL" if bad else "PASS", name, secs, ": " + said if said else ""), flush=True)
            if bad or log:
                failed += bad is not None
                print("    " + ((bad or "") + "\n" + log).strip().replace("\n", "\n    "), flush=True)
    print("link: %d of %d legs %s (%.0f s)" % (failed or len(jobs), len(jobs), "failed" if failed else "passed",
                                               time.monotonic() - t))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
