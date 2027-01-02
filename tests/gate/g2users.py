"""g2users.py -- target "users" of gate G2: four users on one CMMC-68, each in
another module on a file of reference size.

Two of them sit at the two serial lines that the port's kernel drives (it finds a
second serial card and has no driver for it). The other two are on ptys, where
a helper in the guest types for them at the same speed (g2pty.c); what it costs
itself counts as load of the machine. The console's shell measures while it is
free: memory with no user, with one, two and three. Then the fourth user takes
it, and a script started before takes two samples at given times: at rest, and
at the end of the time in which all four type. The board has 138 MB with its
SDRAM card; what is above 64 MB is taken away first, by a file in memory that
cannot be paged out (there is no swap).

One run says very little: what makes a key long is which events of the four users and
of the kernel fall together, and a few milliseconds decide that
(docs/phase3/typing-position.md). So the same is run many times, and a figure is the
mean over the runs with the standard error taken between them. Each run has a number,
its offset, which
  - shifts Plan, Notes and Calc against Write by parts of a second,
  - shifts all keys of Write and Calc against the kernel's clock, by 0 to 17.5 ms, and
  - gives the four typists, who are not as regular as clocks, other gaps between keys.
The same offset and seed give the same run to the cycle. judge() holds the mean against
the budget; g2cmp.py compares two builds.
"""
import copy, json, math, os, re, shutil, subprocess

import g2data as D
from g2power import base_calc
from g2rig import Bad, Cmmc, Died, Gone, Screen, Session, SimLine, Stuck, boxed, encode, need, refused
from g2week import when

LIMIT = 64 << 20
BUDGET = 165                    # ms: docs/phase0/decisions.md, "Answers on co-editing and the server"
BUDGETED = "Write, all four at 5 characters a second"
SLOW = 0.1                      # seconds: keys that waited longer are counted
GRID = 20000                    # cycles, 2.5 ms: the step of the shift against the kernel's clock
TICK = 160000                   # cycles between two ticks of the kernel
PAGE = 4096
#        name  uid   module  file         where
USERS = (("ann", 1001, "write", "report.gw", "line 1"), ("cat", 1003, "plan", "plan.grf", "pty"),
         ("dan", 1004, "notes", "", "pty"), ("bob", 1002, "calc", "sums.gc", "console"))


def helper(build, name):
    """A program for the guest, from tests/gate."""
    tools, dest = os.environ["NBTOOLS"], os.environ["NBDEST"]
    out = os.path.join(build, name)
    subprocess.run([os.path.join(tools, "m68010--netbsdelf-gcc"), "--sysroot=" + dest, "-m68010", "-Os",
                    "-fno-pic", "-static", "-Wl,--gc-sections", "-o", out,
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), name + ".c")], check=True)
    return out


SAMPLE = """#!/bin/sh
# As it comes: grep would take ten seconds of this machine.
vmstat -s
ps -axo uid,pid,rss,vsz,tsiz,cputime,ucomm
"""


def numbers(text):
    got = {}
    for n, what in re.findall(r"^\s*(\d+) (.+?)\s*$", text, re.M):
        got[what] = int(n)
    return got


def shown_after(s, before, at, text, entries=False):
    """For each character of text, typed at `at` in session s whose screen was
    `before`: seconds until it stands on the screen. Plays the output again,
    byte for byte with its times, so that a long delay is not mistaken for the
    next letter of the same kind. Gives pairs: when it was typed, and the seconds. entries: the text is one of cells, ended by
    Enter; then what counts is the entry typed so far."""
    first, out = at
    line, sim, scr = s.line, s.line.sim, before
    got, i = [], 0

    def there():
        if entries:
            part = text[:i + 1].rsplit("\r", 1)[-1]
        else:
            part = "".join(text[max(0, i - 24):i + 1].split())
        if entries:
            return part in "\n".join(scr.row(y) for y in range(2, scr.rows - 1))
        # Without the scroll bar and without blanks, as lines are broken anew.
        return part in "".join("".join(scr.cell[y][:79]) for y in range(2, scr.rows - 1)).replace(" ", "")

    while out < sim.taken[line.n] and i < len(text):
        t = line._time(1, out + 1)
        k = 1                           # bytes sent in one burst belong together
        while out + k < sim.taken[line.n] and line._time(1, out + k + 1) - t < 0.002:
            k += 1
        scr.feed(bytes(sim.all[line.n][out:out + k]))
        out += k
        t = line._time(1, out)
        while i < len(text):
            if text[i] in " \r":
                i += 1
                continue
            typed = line._time(0, first + i + 1)
            if typed > t or not there():
                break
            got.append((typed, t - typed))
            i += 1
    return got, len(re.sub(r"\s", "", text)) - len(got)


def percentile(v, p):
    v = sorted(v)
    return v[min(int(len(v) * p), len(v) - 1)] if v else None


def groups(keys):
    """At how many places keys waited longer than SLOW: one that was typed while the
    slow one before it still waited has met the same thing."""
    n, end = 0, -1
    for typed, took in keys:
        if took > SLOW:
            n += typed > end
            end = max(end, typed + took)
    return n


class Users:
    def __init__(self, build, offset=0, seed=1, short=False, where="users"):
        """short: only the typing, without the checks that come after it."""
        self.build, self.offset, self.short = build, offset, short
        self.seed = seed * 1000 + offset + 1
        # Milliseconds after which Plan, Notes and Calc begin.
        self.shift = [offset * k % 1000 for k in (137, 311, 523)]
        self.out = os.path.join(build, "gate2", "%s%s" % (where, offset or ""))
        shutil.rmtree(self.out, ignore_errors=True)
        os.makedirs(self.out)
        self.m = Cmmc(build, os.path.join(self.out, "work"))
        self.m.size = "64m"
        self.m.typist = self.seed
        self.r = {"memory": [], "echo": {}, "menu": {}, "checks": []}
        self.failed = 0

    def check(self, name, ok, text):
        self.failed += ok is False
        self.r["checks"].append(dict(check=name, ok=ok, text=text))
        if self.short and ok is not False:
            return
        print("users%s %s %s: %s" % (" %d" % self.offset if self.short else "", {True: "ok  ", False: "FAIL", None: "note"}[ok], name, text), flush=True)

    def files(self):
        para = "".join("@p %s\n" % D.paragraph(i) for i in range(1, 241))
        f = {"ann/report.gw": ("%gus write 1\n" + para).encode(), "bob/sums.gc": base_calc(self.build),
             "cat/gus/x": b"", "dan/x": b"-", "sample.sh": SAMPLE.encode()}
        rc = subprocess.run([os.path.join(self.build, "host", "bin", "gus"), "plan", "--import", "csv", "plan.grf"],
                            input=D.project_csv(), cwd=self.out, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            env=dict(os.environ, HOME=self.out))
        need(rc.returncode == 0, "the plan cannot be made: %r" % rc.stdout)
        with open(os.path.join(self.out, "plan.grf"), "rb") as g:
            f["cat/plan.grf"] = g.read()
        for name in ("g2as", "g2pty"):
            with open(helper(self.out, name), "rb") as g:
                f[name] = g.read()
        return f

    def memory(self, label, text):
        n = numbers(text)
        ps = []
        for m in re.finditer(r"^\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+([\d:.]+)\s+(\S+)\s*$", text, re.M):
            ps.append(list(m.groups()))
        clock = lambda t: sum(float(x) * 60 ** k for k, x in enumerate(reversed(t.split(":"))))
        everyone = {p[1]: (p[6], clock(p[5])) for p in ps}
        ps = [p for p in ps if p[6] == "gus"]
        total = n.get("pages managed", 0)
        row = dict(label=label, managed=total * PAGE, free=n.get("pages free", 0) * PAGE,
                   file=(n.get("cached file pages", 0) + n.get("cached exec pages", 0)) * PAGE,
                   anon=n.get("anonymous pages", 0) * PAGE, swap=n.get("swap pages in use", 0) * PAGE,
                   procs=[dict(uid=int(p[0]), rss=int(p[2]) * 1024, vsz=int(p[3]) * 1024, text=int(p[4]) * 1024,
                               cpu=clock(p[5])) for p in ps], everyone=everyone, raw=text)
        self.r["memory"].append(row)
        return row

    def command(self, i):
        name, _, module, arg, _ = USERS[i]
        return ("cd /mnt/home/%s; exec env HOME=/mnt/home/%s TERM=vt100 GUSLIB=/mnt/lib TZ=UTC /mnt/bin/gus %s %s"
                % (name, name, module, arg))

    def at_line(self, i):
        """User i sits down at a serial line."""
        name, uid, _, _, where = USERS[i]
        line = SimLine(self.m.sim, 1 if where == "line 1" else 0)
        if line.n:                          # this line has a getty
            self.answer(line, b"", b"login: ")
            self.answer(line, b"root\r", b"assword:")
            self.answer(line, b"root\r", b"# ")
        line.send(b"exec /mnt/home/g2as %d %s - /bin/sh -c '%s'\r" % (uid, name.encode(), self.command(i).encode()))
        s = Session(line, "vt100", 24, open(os.path.join(self.out, name + ".tty"), "wb"))
        s.wait("Window  Help", secs=90, what="start")
        s.settle(2.0, secs=120)
        return s

    def at_pty(self, i, script):
        # The two helpers take a sixth of the processor and interrupt Write in the
        # middle of a key, which no user at a serial line would do. They go, and these
        # two users get lines, when the port has a driver for the second serial card.
        name, uid, _, _, _ = USERS[i]
        sh = self.m.sh
        script = ["seed %d" % (self.seed * 2 + i)] + script
        for k, l in enumerate(script):
            sh("echo '%s' %s /tmp/%s" % (l, ">>" if k else ">", name))
        sh("( /mnt/home/g2pty %d %s /tmp/%s /mnt/home/%s.log /bin/sh -c '%s' & )" % (uid, name, name, name, self.command(i)))
        sh("sleep 25", 60)                  # until it has started and is at rest

    def answer(self, line, data, want):
        line.send(data)
        t, buf = line.clock(), b""
        while want not in buf:
            need(line.clock() - t < 60, "line %d says %r" % (line.n, buf))
            buf += line.pump(0.05) or b""

    def until(self, epoch):
        while self.m.con.clock() < epoch - self.epoch:
            self.users[0].pump(0.05)
            self.users[-1].pump(0.05)

    def run(self):
        m = self.m
        m.make(self.files())
        m.boot(when(1))
        sh = m.sh
        for name, uid, _, _, _ in USERS:
            sh("chown -R %d /mnt/home/%s" % (uid, name))
        sh("chmod 777 /mnt/home; chmod 755 /mnt/home/g2as /mnt/home/g2pty /mnt/home/sample.sh")
        # What the kernel keeps for itself counts as part of the 64 MB.
        self.r["physical"] = int(sh("sysctl -n hw.physmem64").split()[-1])
        extra = self.r["physical"] - LIMIT
        sh("mkdir -p /tmp/b; mount_tmpfs -s %d tmpfs /tmp/b && dd if=/dev/zero of=/tmp/b/x bs=65536 count=%d"
           % (extra + (4 << 20), extra // 65536), 600)
        self.r["ballast"] = extra
        self.memory("no user", sh("/mnt/home/sample.sh"))
        now = int(sh("date +%s"))
        self.epoch = now - m.con.clock()    # of cycle 0
        if self.offset * GRID % TICK:       # from here on all keys come so much later
            m.sim.run(self.offset * GRID % TICK)
        go = now + 360                      # when all four begin to type
        text = " ".join(D.SENTENCES).lower().replace("'", "")
        ann = self.at_line(0)
        sh("sleep 25", 60)
        self.memory("1 user at rest", sh("/mnt/home/sample.sh"))
        task = lambda a, b: ["type \\e7%s\\r" % text[k * 50:k * 50 + 40] for k in range(a, b)]
        at = lambda s, k: ["at %d" % s, "rest %d" % self.shift[k]]
        self.at_pty(1, at(go, 0) + ["gap 200"] + task(0, 4) + at(go + 40, 0) + ["gap 90"] + task(4, 40) + ["end"])
        self.memory("2 users at rest", sh("/mnt/home/sample.sh"))
        prose = lambda a, b: ["type %s" % text[k * 97:k * 97 + 100] for k in range(a, b)]
        self.at_pty(2, ["at %d" % (go - 30), "type \\cNFour users\\r"] + at(go, 1) + ["gap 200"] + prose(0, 2) +
                    at(go + 40, 1) + ["gap 90"] + prose(2, 18) + ["end"])
        self.memory("3 users at rest", sh("/mnt/home/sample.sh"))
        left = go - int(sh("date +%s"))
        need(left > 75, "the preparations took too long: %d s are left" % left)
        sh("( (sleep %d; /mnt/home/sample.sh > /mnt/home/s1; sleep %d; /mnt/home/sample.sh > /mnt/home/s2; sync) "
           "> /dev/null 2>&1 & )" % (left - 45, 45 + 162))
        bob = self.at_line(3)
        self.users = [ann, bob]
        need(m.con.clock() < go - 45 - self.epoch, "the fourth user came too late")
        ann.key("Ctrl+End")
        ann.settle(1.0)
        self.until(go - 25)
        scr = copy.deepcopy(ann.screen)
        at = ann.line.typed(text[:200].encode())
        while ann.line.busy():
            ann.pump(0.05)
        ann.settle(1.0)
        self.r["echo"]["Write, the others at rest"] = self.timed(ann, scr, at, text[:200])
        # Phases of 25 s. First all type 5 characters a second (60 words a minute),
        # then 11; Calc's user enters a cell every four seconds, does nothing, or
        # types without a pause as the others do.
        self.until(go + 2)
        ann.line.typist = bob.line.typist = 0.2
        e, c = self.phase(ann, bob, text[1100:1225], 4.0)
        self.r["echo"]["Write, all four at 5 characters a second"] = e
        ann.line.typist = bob.line.typist = 0.09
        self.until(go + 42)
        self.r["echo"]["Write, with Plan and Notes typing"] = self.phase(ann, bob, text[200:475], 0)[0]
        e, c = self.phase(ann, bob, text[475:750], 4.0)
        self.r["echo"]["Write, all four typing"] = e
        self.r["echo"]["Calc, a cell every 4 s"] = c
        self.menus(ann, bob)
        self.until(go + 115)
        e, c = self.phase(ann, bob, text[750:1080], 0.01)
        self.r["echo"]["Write, all four typing, Calc without a pause"] = e
        self.r["echo"]["Calc, without a pause"] = c
        self.until(go + 370)
        ann.settle(1.0)
        # One user types, three have a document open and do nothing; what their
        # sessions do in the background has long been finished.
        self.until(go + 400)
        ann.line.typist = 0.09
        self.r["echo"]["Write, three sessions idle for minutes"] = self.phase(ann, bob, text[200:475], 0)[0]
        self.verdict()

    def phase(self, ann, bob, text, pause):
        """Write's user types text; Calc's an entry with that pause after it."""
        while ann.line.busy() or bob.line.busy():
            ann.pump(0.02)
            bob.pump(0.02)
        self.until(int(self.epoch + ann.line.clock()) + 2)
        scr, bcr = copy.deepcopy(ann.screen), copy.deepcopy(bob.screen)
        at, bat = ann.line.typed(text.encode()), None
        cells, due = "", ann.line.clock() + self.shift[2] / 1000
        while ann.line.busy():
            if pause and not bob.line.busy() and ann.line.clock() >= due:
                self.entry += 1
                part = "item%d\r" % self.entry
                b = bob.line.typed(part.encode())
                bat = bat or b
                cells += part
                due = ann.line.clock() + pause
            ann.pump(0.02)
            bob.pump(0.02)
        t = ann.line.clock()            # what is late still comes
        while max(ann.last_out, bob.last_out, t) + 3 > ann.line.clock():
            ann.pump(0.02)
            bob.pump(0.02)
            need(ann.line.clock() - t < 150, "Write or Calc never gets done with what was typed")
        return (self.timed(ann, scr, at, text), self.timed(bob, bcr, bat, cells, True) if cells else None)

    entry = 1000

    def timed(self, s, before, at, text, entries=False):
        got, lost = shown_after(s, before, at, text, entries)
        need(len(got) > len(text) // 3, "only %d of %d characters were seen on the screen:\n%s" % (
            len(got), len(text), s.screen))
        return dict(self.stats([w for _, w in got]), missed=lost, groups=groups(got),
                    keys=[(round(t, 5), round(w, 5)) for t, w in got])

    @staticmethod
    def stats(v):
        return dict(n=len(v), median=percentile(v, .5), p95=percentile(v, .95), longest=max(v) if v else None,
                    slow=sum(w > SLOW for w in v))

    def menus(self, w, other):
        """One opens a menu while the other three type."""
        got = []
        for _ in range(5):
            before = w.nout
            w.send(encode("Alt+f", "vt100"), "menu")
            t = w.line.clock()
            while not w.sees("Page Set", "Exit"):
                w.pump(0.02)
                other.pump(0.02)
                need(w.line.clock() - t < 60, "the menu does not open")
            t = w.line.clock()
            while w.line.clock() - t < 1.0:
                w.pump(0.02)
                other.pump(0.02)
            got.append(w.last_out - w.line.key_time())
            self.r["menu"]["bytes"] = w.nout - before
            w.send(b"\033", "Esc")
            t = w.line.clock()
            while w.sees("Page Set") or w.line.clock() - t < 1.5:
                w.pump(0.02)
                other.pump(0.02)
                need(w.line.clock() - t < 60, "the menu does not close")
        self.r["menu"].update(self.stats(got))

    def verdict(self):
        m = self.m
        m.cut_power()                   # the samples were synced
        m.boot(when(1) + 3600)
        a, b = m.sh("cat /mnt/home/s1"), m.sh("cat /mnt/home/s2")
        for f in () if self.short else (self.second_session, self.full_disk):
            try:
                f()
            except Bad as e:
                self.check(f.__doc__.split(":")[0], False, str(e))
                m.cut_power()
                m.boot(when(1) + 7200)
        m.halt()
        for i, title in ((1, "Plan"), (2, "Notes")):
            data = m.files().get(USERS[i][0] + ".log", b"")
            keys = [int(x) / 1e6 for x in re.findall(rb"(?m)^key (\d+)$", data)]
            need(len(keys) > 50, "%s: the helper has only %d keys" % (title, len(keys)))
            self.r["echo"]["%s, all four typing" % title] = self.stats(keys)
            scr = Screen(80, 24)
            scr.feed(data.split(b"\nbytes ", 1)[1].split(b"\n", 1)[1])
            with open(os.path.join(self.out, USERS[i][0] + ".txt"), "w") as f:
                f.write(str(scr))
        rest, peak = self.memory("4 users at rest", a), self.memory("4 users typing", b)
        rows = self.r["memory"]
        for r in (rest, peak):
            need(len(r["procs"]) == 4, "%d processes in the sample:\n%s" % (len(r["procs"]), r["raw"]))
            used = LIMIT - r["free"]
            self.check(r["label"] + ": inside 64 MB", r["swap"] == 0 and r["free"] > 0,
                       "%.1f MB in use with the kernel, %.1f MB free, no swap" % (used / 1048576, r["free"] / 1048576))
        base = rows[0]
        first = base["free"] - rows[1]["free"]
        more = (rows[1]["free"] - rest["free"]) / 3
        text = rest["procs"][0]["text"]
        used = {}
        for pid, (name, t) in peak["everyone"].items():
            used[name] = used.get(name, 0) + t - rest["everyone"].get(pid, (name, 0))[1]
        self.r["cpu"] = used
        cpu = {p["uid"]: p["cpu"] for p in rest["procs"]}
        total = sum(used.values())
        self.check("processor time while they typed", None, "%s; the system's threads %.0f s, the two helpers of the "
                   "gate %.0f s (%.0f%%), all together %.0f s" % (", ".join("%s %.0f s" % (next(
                       u[2] for u in USERS if u[1] == p["uid"]).capitalize(), p["cpu"] - cpu[p["uid"]])
                       for p in peak["procs"]), used.get("system", 0), used.get("g2pty", 0),
                       100 * used.get("g2pty", 0) / total, total))
        self.check("the program is in memory once", rest["file"] - rows[1]["file"] < text,
                   "the first user took %.2f MB, each further one %.2f MB; file pages grew by %.2f MB with three "
                   "more users, the program text has %.2f MB" % (first / 1048576, more / 1048576, (
                       rest["file"] - rows[1]["file"]) / 1048576, text / 1048576))
        private = (peak["anon"] - base["anon"]) / 4
        self.check("private memory of a user", private <= 3.5 * 1048576, "%.2f MB each on average (budget 3.5 MB)"
                   % (private / 1048576))

    def shell(self, line, cmd):
        """A command on the second line, at the root shell there."""
        line.send(b"%s; echo OK$((41+1))\r" % cmd.encode())
        t, buf = line.clock(), b""
        while b"OK42\r" not in buf:
            need(line.clock() - t < 120, "line %d says %r" % (line.n, buf))
            buf += line.pump(0.05) or b""
        return buf.split(b"OK42")[-2].split(b"+1))\r\n")[-1].decode(errors="replace").replace("\r", "")

    def second_session(self):
        """a second session opens a document that is open: one user twice, on two
        terminals."""
        ann = self.at_line(0)
        t = ann.line.clock()            # GUS tells what the end of the leg took from her
        while not ann.sees(boxed) and ann.line.clock() - t < 15:
            ann.pump(0.05)
        if ann.sees(boxed):
            ann.key("Enter")
            ann.settle()
        m = self.m
        b = m.login(when(1) + 3600)
        b.wait("GUS Desk", "Files", secs=60)
        b.settle()
        b.key("Ctrl+O")
        b.wait("File name")
        b.settle()
        b.type("/mnt/home/ann/report.gw")
        b.key("Enter")
        b.wait("is being changed by", secs=60)
        b.settle()
        said = " ".join(re.findall(r"(report.gw is being changed by|\S+ on \S+, since [\d: -]+\d)", b.text()))
        b.key("Enter")
        b.wait(Gone("is being changed by"), "(read only)", secs=60)
        b.settle()
        b.type("x")
        b.wait(refused)
        b.settle()
        ann.type("Ann goes on. ")
        ann.wait("Ann goes on.")
        ann.key("Save")
        ann.settle(8.0)
        b.key("Alt+x")
        try:
            b.settle(8.0)
        except Died:
            pass
        m.leave()
        need("Ann goes on." in m.sh("grep -c 'Ann goes on.' /mnt/home/ann/report.gw; "
                                    "grep 'Ann goes on.' /mnt/home/ann/report.gw | cut -c1-40"), "Ann's text is not saved")
        ann.key("Alt+x")
        ann.settle(8.0) if ann.line.ended else None
        self.check("a second session opens a document that is open", True, "it is told so and may read: %s" % said)

    def full_disk(self):
        """the disk is full when saving: a file system of 400 KB, a document of
        50 KB, and the rest taken away by another user."""
        m = self.m
        m.sh("mkdir -p /tmp/s; mount_tmpfs -s 400k tmpfs /tmp/s; chmod 777 /tmp/s")
        m.sh("head -n 121 /mnt/home/ann/report.gw > /tmp/s/big.gw; ls -l /tmp/s", 60)
        s = m.login(when(1) + 3700)
        s.wait("GUS Desk", "Files", secs=60)
        s.settle()
        s.key("Ctrl+O")
        s.wait("File name")
        s.settle()
        s.type("/tmp/s/big.gw")
        s.key("Enter")
        s.wait(Gone("File name"), "big.gw", "Point 1.", secs=60)
        s.type("Firstword ")
        s.settle(3.0)
        line = SimLine(m.sim, 1)
        line.pump(0.05)
        for data, want in ((b"\r", b"login: "), (b"root\r", b"assword:"), (b"root\r", b"# ")):
            self.answer(line, data, want)
        whole = self.shell(line, "grep -c '^@p' /tmp/s/big.gw").split()[0]
        look = "grep -c %s /tmp/s/big.gw; ls /tmp/s"

        def save(word, secs):
            s.type(word + " ")
            s.settle(3.0)
            t = s.line.clock()
            s.key("Save")
            told = lambda: re.search(r"(?i)the disk is full.*|cannot .*", s.screen.row(s.screen.rows - 1))
            while s.line.clock() - t < secs and not s.sees(boxed) and not told():
                s.pump(0.05)
            row = s.screen.row(s.screen.rows - 1)
            s.settle(1.5)               # a Save that fails opens a box after the line
            said = "the status line: " + row.strip() if re.search("(?i)the disk is full|cannot ", row) else "no message, status line: " + row[-6:].strip()
            if s.sees(boxed):
                m2 = re.search(r"Cannot [^#|]*", s.text())
                said += "; a message: " + (m2.group(0).strip() if m2 else "?")
                for _ in range(4):
                    if s.sees(boxed):
                        s.key("Enter")
                        s.settle(1.5)
            return said
        self.shell(line, "dd if=/dev/zero of=/tmp/s/fill bs=1024 count=310 2>/dev/null; df -k /tmp/s")
        said = save("Secondword", 60)
        n = self.shell(line, look % "Secondword")
        self.check("disk with room for the journal and not for the file", "disk is full" in said, "%s; the word is %s the file; there are %s"
                   % (said, "in" if n.split()[0] != "0" else "not in", " ".join(n.split()[1:])))
        self.shell(line, "dd if=/dev/zero of=/tmp/s/fill2 bs=512 2>/dev/null; df -k /tmp/s")
        for i in range(14):             # the last block of the journal has some room left
            said = save("Thirdword " * 30, 6)
            if "is not safe" in said or "is not saf" in said or "annot" in said:
                break
        self.check("disk is full when saving: the user is told", "disk is full" in said, said)
        self.check("disk is full when saving: the file is still whole",
                   self.shell(line, "grep -c '^@p' /tmp/s/big.gw").split()[0] == whole, whole + " paragraphs are in it")
        self.shell(line, "rm /tmp/s/fill /tmp/s/fill2")
        said = save("Fourthword", 40)
        n = self.shell(line, "grep -c 'Secondword.*Thirdword.*Fourthword' /tmp/s/big.gw; ls /tmp/s")
        self.check("room again: Save writes all that was typed", n.split()[0] == "1", "%s; there are %s" % (
            said, " ".join(n.split()[1:])))
        s.key("Alt+x")
        try:
            s.settle(8.0)
        except Died:
            pass
        m.leave()


def run(build, offset=0, seed=1, short=False, where="users"):
    u = Users(build, offset, seed, short, where)
    try:
        u.run()
    except (Bad, OSError, KeyError, IndexError, subprocess.CalledProcessError) as e:
        u.check("the session of four", False, "%s: %s" % (type(e).__name__, e))
    finally:
        u.m.shut()
    with open(os.path.join(u.out, "result.json"), "w") as f:
        json.dump(u.r, f)
    if short and not u.failed:          # 64 MB for each run
        shutil.rmtree(os.path.join(u.out, "work"), ignore_errors=True)
    return u.failed


# ---------------------------------------------------------------- many runs

def results(build, offsets, where="users"):
    """offset -> what the run left, for those that came to their end."""
    got = {}
    for n in offsets:
        try:
            with open(os.path.join(build, "gate2", "%s%s" % (where, n or ""), "result.json")) as f:
                r = json.load(f)
        except (OSError, ValueError):
            continue
        if "Notes, all four typing" in r["echo"]:       # the last to be written
            r["echo"][MENU] = r["menu"]
            got[n] = r
    return got


MENU = "a menu in Write while the others type"


def mean(v):
    """Mean, and its standard error from the spread between the runs."""
    m = sum(v) / len(v)
    return m, math.sqrt(sum((x - m) ** 2 for x in v) / (len(v) - 1) / len(v)) if len(v) > 1 else None


def told(v):
    m, e = mean(v)
    return "%5.0f %4s %11s" % (m, "-" if e is None else "%.0f" % e, "%.0f to %.0f" % (min(v), max(v)))


def judge(build, offsets):
    """The figures of all runs, and the budget. Returns the number of failures."""
    got = results(build, offsets)
    if not got:
        print("users FAIL typing: no run came to its end", flush=True)
        return 1
    runs = list(got.values())
    table = {}
    print("\nFour users typing, %d run%s. Milliseconds: mean, its standard error between the runs, range" % (
        len(runs), "s" * (len(runs) > 1)))
    print("%-45s %-22s   %-22s   %s" % ("", "median", "95%", "keys over %.0f ms in a run" % (SLOW * 1e3)))
    for name in runs[0]["echo"]:
        e = [r["echo"][name] for r in runs]
        row = table[name] = {k: [x[k] * 1e3 for x in e] for k in ("median", "p95")}
        row["slow"], row["n"] = [x["slow"] for x in e], [x["n"] for x in e]
        slow = "%5.1f of %.0f" % (mean(row["slow"])[0], mean(row["n"])[0])
        if "groups" in e[0]:
            row["groups"] = [x["groups"] for x in e]
            slow += ", at %.1f places" % mean(row["groups"])[0]
        print("%-45s %s   %s   %s" % (name, told(row["median"]), told(row["p95"]), slow))
    v = table[BUDGETED]["p95"]
    m, e = mean(v)
    if e is None:
        ok, say = None, "one run has no error and cannot be judged"
    elif m - BUDGET > 2 * e:
        ok, say = False, "OVER by more than twice the error"
    elif abs(m - BUDGET) <= 2 * e:
        ok, say = None, "%s, but within twice the error" % ("over" if m > BUDGET else "met")
    else:
        ok, say = True, "met"
    text = "mean %.1f ms, standard error %s, range %.0f to %.0f ms, %d run%s; budget %d ms: %s" % (
        m, "-" if e is None else "%.1f" % e, min(v), max(v), len(v), "s" * (len(v) > 1), BUDGET, say)
    name = "typing in %s, 95th percentile" % BUDGETED
    print("users %s %s: %s\n" % ({True: "ok  ", False: "FAIL", None: "note"}[ok], name, text), flush=True)
    with open(os.path.join(build, "gate2", "typing.json"), "w") as f:
        json.dump(dict(check=name, ok=ok, text=text, runs=len(runs), table=table), f, indent=1)
    return int(ok is False)

