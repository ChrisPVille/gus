"""g2vig.py -- the vignettes of gate G2: short pieces of work that a user would
really do, each with a handful of the features that the week leaves out.

A vignette has a number, a story, its own input files and its own steps
(g2viga.py, g2vigb.py). It runs on a machine of its own with an empty home, so
no vignette knows of another one, and they run side by side in any order. On
DOS a step for which the catalogue says "Full" is left out with that reason;
the steps before and after it are done.

    tests/gate/g2.sh build/x --vignette 3 --target host --show
"""
import collections, csv, glob, importlib, io, json, os, pty, re, shutil, subprocess, sys, tempfile, time, tty

import g2data as D
from g2rig import TOP, Bad, Cmmc, Died, Dos, Gone, Host, NoKey, Session, SimLine, Stuck, need, rmtree
from g2week import Skip, Week, differ, grf_read, gw_plain, gw_read, pdf_pages, pdf_text, ps_pages, when, with_file, words
from g2days import calculated, cell, entry, event, gc_read, highlight, notes_have, shown, tool
import term                     # tools/rig: g2rig has it in the path

VIGS = collections.OrderedDict()
ERRORS = (Bad, NoKey, OSError, ValueError, KeyError, IndexError, AttributeError, TypeError)


class Vignette:
    def __init__(self, n, title, files=None, day=1, terms=None, only=None):
        """files: name -> bytes, or a function(build, target) that makes them. terms:
        target -> another terminal. only: targets that can do any of it."""
        self.n, self.title, self.files, self.day = n, title, files or {}, day
        self.terms, self.only, self.steps = terms or {}, only, []
        need(n not in VIGS, "two vignettes have the number %d" % n)
        VIGS[n] = self

    def step(self, name, reqs="", full=None):
        """A step. full: why DOS leaves it out (the feature is not in its edition)."""
        def put(f):
            self.steps.append((name, reqs.split(), f, full))
            return f
        return put


# ---------------------------------------------------------------- dialogs

def _dialogs():
    """The dialogs of the resources: where each control is, and its marked letter."""
    got = {}
    line = re.compile(r'\s+(label|text|edit|button|check|radio|combo|list|group|tabs|grid|progress)'
                      r'\s+(\S+)\s+(\d+)\s+(\d+)\s+(\d+)(?:\s+(\d+))?(?:\s+"([^"]*)")?')
    for name in glob.glob(os.path.join(TOP, "src", "res", "*.grc")):
        cur = None
        with open(name) as f:
            for l in f:
                m = re.match(r'dialog (\w+) "([^"]*)" (\d+) (\d+)', l)
                if m:
                    cur = got[m.group(1)] = dict(title=m.group(2).replace("&&", "\0").replace("&", "")
                                                 .replace("\0", "&"), items=[])
                elif l.startswith("end"):
                    cur = None
                elif cur is not None and line.match(l):
                    k, i, x, y, w, h, t = line.match(l).groups()
                    t = (t or "").replace("&&", "\0")
                    mark = re.search(r"&(.)", t)
                    cur["items"].append(dict(kind=k, id=i, x=int(x), y=int(y), w=int(w), h=int(h or 1),
                                             text=t.replace("&", "").replace("\0", "&"),
                                             key=mark and mark.group(1).lower()))
    return got


DIALOGS = _dialogs()


class Dialog:
    """A dialog on the screen. Its controls are named as in the resources, and
    reached with the keys that the help describes: Tab, arrows, Space, Enter."""

    def __init__(self, w, name, secs=60, title=None):
        self.w, self.s, self.d, self.name = w, w.s, DIALOGS[name], name
        self.last = None            # the kind of control at() went to
        title = self.title = title or self.d["title"]
        # Three texts of it: another dialog may have some of them, too.
        marks = [i["text"].split("\\n")[0] for i in self.d["items"] if i["kind"] != "group" and len(i["text"].strip()) > 2]
        self.s.wait(*(([self.up] if title else []) + marks[:3]), secs=secs, what="dialog " + title)
        self.s.settle()
        self.place()

    def up(self, scr):
        """Whether its title is on the screen, in a frame."""
        return any(re.search("[#\u2500\u2550] %s( \\([^)]*\\))? [#\u2500\u2550]" % re.escape(self.title), scr.row(y))
                   for y in range(scr.rows))

    def down(self, scr):
        return not self.up(scr)

    def place(self):
        """Where the dialog lies: what most of its texts agree on."""
        votes = collections.Counter()
        for i in self.d["items"]:
            t = i["text"].split("\\n")[0]
            if len(t.strip()) < 2 or i["kind"] == "group":
                continue
            dx = 4 if i["kind"] in ("check", "radio") else 0
            for y in range(self.s.screen.rows):
                row, at = self.s.screen.row(y), -1
                if i["kind"] == "button":
                    m = re.search(r"< *%s *>" % re.escape(t), row)
                    if m:
                        votes[(m.start() - i["x"], y - i["y"])] += 1
                    continue
                while (at := row.find(t, at + 1)) >= 0:
                    votes[(at - dx - i["x"], y - i["y"])] += 1
        if votes:
            self.x, self.y = votes.most_common(1)[0][0]
            return
        raise Bad("the dialog %s cannot be made out:\n%s" % (self.name, self.s.screen))

    def item(self, i):
        return next(x for x in self.d["items"] if x["id"] == i)

    def lit(self, it):
        """On DOS: whether a button is drawn as the one with the focus, on black. The
        cursor is hidden then, and may lie anywhere, such as behind the button."""
        look = self.s.screen.look(self.x + it["x"], self.y + it["y"])
        ground = [a for a in look.split(";") if len(a) == 2 and a[0] == "4"]
        return it["kind"] == "button" and ground[-1:] == ["40"]

    def on(self, it):
        if self.s.term == "dos" and (it["kind"] == "button" or any(self.lit(b) for b in self.d["items"])):
            return self.lit(it)
        x, y = self.s.screen.x - self.x, self.s.screen.y - self.y
        return it["y"] <= y < it["y"] + it["h"] and it["x"] - 1 <= x <= it["x"] + it["w"]

    def shown(self, i):
        """What stands in the control: a text, or the lines of a list."""
        it = self.item(i)
        rows = [self.s.screen.row(self.y + it["y"] + k).ljust(80)[self.x + it["x"]:self.x + it["x"] + it["w"]]
                for k in range(it["h"])]
        return rows[0].strip() if it["kind"] != "list" else \
            [r.strip(" |\u2502\u2588\u2592\u2191\u2193#^v") for r in rows]

    def at(self, i):
        """Tab until the cursor is in the control."""
        it = self.item(i)
        self.last = it["kind"]
        if self.s.term == "dos" and it["kind"] in ("combo", "list"):    # no cursor there: by its label
            before = self.d["items"][self.d["items"].index(it) - 1]
            if before["kind"] == "label" and before["key"]:
                self.s.key("Alt+" + before["key"])
                self.s.settle(0.2)
                return self
        near = [x for x in self.d["items"] if x["kind"] == "radio"] if it["kind"] == "radio" else []
        for _ in range(len(self.d["items"]) + 2):
            if self.on(it) or (near and any(self.on(x) and self.group(x) == self.group(it) for x in near)):
                return self
            was = self.s.screen.x, self.s.screen.y
            self.s.key("Tab")
            self.s.settle(0.15)
            if (self.s.screen.x, self.s.screen.y) == was:
                self.s.settle()
        raise Bad("Tab does not reach %s, the cursor is at %d,%d:\n%s" % (i, self.s.screen.x, self.s.screen.y, self.s.screen))

    def group(self, it):
        """The radio buttons that belong together stand together in the list."""
        items, n = self.d["items"], 0
        for x in items:
            if x["kind"] != "radio":
                n += 1
            if x is it:
                return n

    def fill(self, i, text):
        self.at(i)
        if self.shown(i) and not text:
            self.s.key("Space", "Bksp")         # what was there is selected
        self.s.type(text)
        it = self.item(i)
        want = text[-min(it["w"] - 4, 12):].strip()      # a long one is scrolled
        if want:
            self.s.wait(lambda scr: want in self.shown(i), what=False, secs=20)
        self.s.settle(0.2)
        return self

    def mark(self, i, on=True):
        """Ticks a check box, or takes the tick away."""
        it = self.item(i)
        want = "[x]" if on else "[ ]"

        def now():
            return self.shown(i)[:3].lower()
        if now() == want:
            return self
        if self.s.term == "dos":
            self.s.key("Alt+" + it["key"])
        else:
            self.at(i)
            self.s.key("Space")
        self.s.wait(lambda scr: now() == want, what=False, secs=20)
        return self

    def radio(self, i):
        it = self.item(i)

        def now():
            return self.shown(i)[:3] == "(*)"
        if now():
            return self
        if self.s.term == "dos":
            self.s.key("Alt+" + it["key"])
        else:
            self.at(i)
            for _ in range(14):
                if now():
                    break
                self.s.key("Down")
                self.s.settle(0.2)
        self.s.wait(lambda scr: now(), what=False, secs=20)
        return self

    def choose(self, i, text, guess=0):
        """The line with this text from the list of a combo box. guess: which
        line it probably is; the others are tried after it."""
        for n in [guess] + [k for k in range(24) if k != guess]:
            if text.lower() in self.shown(i).lower():
                return self
            self.at(i)
            self.s.key("Space")
            self.s.settle(0.3)
            self.top()
            for _ in range(n):
                self.s.key("Down")
            self.s.settle(0.2)
            self.s.key("Enter")
            self.s.settle(0.3)
        raise Bad("there is no %r to choose in %s:\n%s" % (text, i, self.s.screen))

    def top(self):
        if self.s.term == "vt100":          # there Home begins with Esc, which cancels
            for _ in range(24):
                self.s.key("Up")
        elif self.s.can("Home"):
            self.s.key("Home")
        else:
            for _ in range(4):
                self.s.key("PgUp")
        self.s.settle(0.2)

    def bar(self, i):
        """Which line of a list is highlighted: the one that looks different."""
        it, scr = self.item(i), self.s.screen
        look = [scr.look(self.x + it["x"] + 3, self.y + it["y"] + k) for k in range(it["h"])]
        odd = [k for k, a in enumerate(look) if look.count(a) == 1]
        if len(odd) != 1:               # empty lines may look different, too
            odd = [k for k, r in enumerate(self.shown(i)) if r and "7" in look[k].split(";")]
        return odd[0] if len(odd) == 1 else -1

    def line(self, i, text, secs=30):
        """Moves the highlight of a list to the line with this text."""
        it = self.item(i)
        self.s.wait(lambda scr: any(self.shown(i)), what=False, secs=secs)
        self.s.settle()
        if self.s.term != "dos":
            self.at(i)
        else:
            for _ in range(len(self.d["items"])):       # no cursor there: see what an arrow does
                was = self.bar(i)
                self.s.key("Down")
                self.s.settle(0.2)
                if self.bar(i) != was:
                    break
                self.s.key("Up")
                self.s.settle(0.2)
                if self.bar(i) != was or was >= 0 and len([r for r in self.shown(i) if r]) == 1:
                    break
                self.s.key("Tab")
                self.s.settle(0.2)
        for _ in range(40):                 # further down in a long list
            rows = self.shown(i)
            if any(text.lower() in r.lower() for r in rows):
                break
            for _ in range(it["h"] if self.s.term == "vt100" else 1):   # there Esc would cancel
                self.s.key("Down" if self.s.term == "vt100" else "PgDn")
            self.s.settle(0.2)
            if self.shown(i) == rows:
                break
        for _ in range(60):
            rows = self.shown(i)
            y = self.bar(i)
            hit = [k for k, r in enumerate(rows) if text.lower() in r.lower()]
            if y in hit:
                return self
            need(hit, "%r is not in the list:\n%s" % (text, self.s.screen))
            self.s.key("Down" if hit[0] > y else "Up")
            self.s.settle(0.2)
        raise Bad("the highlight does not reach %r:\n%s" % (text, self.s.screen))

    def press(self, i, *want, secs=60):
        """A button. With want the dialog may stay; without, it goes."""
        it = self.item(i)
        if it["key"] and self.s.term == "dos":
            self.s.key("Alt+" + it["key"])
        else:
            self.at(i)
            self.s.key("Enter")
        self.s.wait(*(want or (self.down,)), secs=secs, what="button " + it["text"])
        self.s.settle()
        return self

    def ok(self, *want, secs=60):
        """Enter, for the button drawn bold; on a drop-down it would open that."""
        if self.last == "combo":
            self.at("IDOK")
        self.s.key("Enter")
        self.s.wait(*(want or (self.down,)), secs=secs, what="dialog " + self.d["title"])
        self.s.settle()

    def close(self):
        self.s.key("Esc")
        self.s.wait(self.down, what=False)
        self.s.settle()


# ---------------------------------------------------------------- the user

class Far(term.Far):
    ready = False

    def lull(self):
        term.Far.lull(self)
        self.ready = True

    def run(self):
        try:
            term.Far.run(self)
        except (ValueError, TypeError):
            pass                        # the machine is off


class Vig(Week):
    """The user of a vignette: that of the week, with an own bookkeeping."""

    def __init__(self, machine, out, v, loud=False):
        Week.__init__(self, machine, out, loud)
        self.v, self.day = v, v.day
        self.state["doc"] = []
        Session.limit = float(os.environ.get("G2_LIMIT", "1e9"))      # for work on the scripts
        self.fars = []
        self.others = []        # more machines: they are shut down at the end

    def result(self, name, reqs, ok, text=""):
        self.results.append(dict(day=self.v.n, step=name, reqs=reqs, ok=ok, text=text))
        mark = {True: "ok  ", False: "FAIL", None: "--  "}[ok]
        print("%-5s vig %-2d %s %s%s" % (self.m.name, self.v.n, mark, name,
                                         ": " + text.split("\n")[0][:170] if text else ""), flush=True)
        if ok is False:
            n = sum(1 for x in self.results if x["ok"] is False)
            with open(self.path("fail%02d.txt" % n), "w") as f:
                f.write("%s, vignette %d: %s\n%s\n" % (self.m.name, self.v.n, name, text))
                if self.s:
                    f.write("\n%s\n\nlast keys: %r\nterminal: %r\n" % (
                        self.s.screen, self.s.last_key, self.s.keep[-600:]))

    def keeps(self, question):
        return "n" if "Untitled" in question or "Workbook" in question else "y"     # only a trial

    def dlg(self, name, secs=60, title=None):
        return Dialog(self, name, secs, title)

    def begin(self, when, args=()):
        if self.m.name == "cmmc" and self.m.sim is not None:
            self.m.sh("date -u %s > /dev/null 2>&1" % time.strftime("%Y%m%d%H%M.%S", time.gmtime(when)))
        Week.begin(self, when, args)

    def later_on(self, secs, args=(), ready=True):
        """Leaves GUS and comes back so many seconds after the vignette began."""
        self.end()
        self.begin(when(self.v.day) + secs, args)
        if ready:
            self.first()

    def ask(self, command, text, *want, secs=60):
        """A command of the palette that asks for one text."""
        s = self.s
        s.palette(command)
        s.wait(lambda scr: re.search(r"Cancel", screen_text(scr)), what=False)
        s.settle()
        s.type(text)
        s.key("Enter")
        s.wait(*(want or (Gone("Cancel"),)), secs=secs, what=command)
        s.settle()

    def bar(self, *path):
        """The menu bar by its key, for a menu whose Alt key is that of a style."""
        s = self.s
        s.key("Menu")
        s.settle()
        s.key("Alt+" + path[0])
        for p in path[1:]:
            s.settle()
            s.send(p.encode(), "menu " + " ".join(path))
        s.settle()

    def find(self, text):
        """Find in Write, from the beginning: the text is selected then."""
        self.s.key("Ctrl+Home")
        self.s.settle()
        self.s.key("Ctrl+F")
        d = self.dlg("DLG_WR_FIND")
        d.fill("ID_WR_FIND", text)
        d.ok()
        self.s.settle()

    def pick(self, title, line):
        """A line of a list to choose from, by its first letters."""
        s = self.s
        s.wait(title, line)
        s.settle()
        for _ in range(8):
            s.type(line[0])
            s.settle(0.3)
            if s.term == "dos" or line in s.screen.row(s.screen.y):
                break
        s.key("Enter")
        s.wait(Gone("Cancel >"), what=False)
        s.settle()

    def form(self, label, text):
        """A field of the form for a record, by its label. Forms have two columns."""
        s = self.s
        for _ in range(50):
            y = s.screen.find(label + " ")
            row = s.screen.row(y).ljust(80) if y >= 0 else ""
            m = re.search(re.escape(label) + r":? {1,14}", row)
            if m and s.screen.y == y and m.start() < s.screen.x < m.end() + 26 and \
                    not (m.start() < 38 <= s.screen.x):
                s.type(text)
                s.wait(lambda scr: text[-10:] in scr.row(y)[m.start():], what=False, secs=20)
                s.settle(0.2)
                return
            self.tab()
        raise Bad("Tab does not reach the field %s:\n%s" % (label, s.screen))

    def far(self):
        """Something at the other end of a serial line, a modem with a machine
        behind it: that of tools/rig/term.py. .name is the line for the user."""
        m, s = self.m, self.s
        need(m.name != "dos", "emu2 knows no serial port")
        if m.name == "host":
            fd, slave = pty.openpty()
            tty.setraw(slave)
            f = Far(term.PtyLine(fd))
            f.name_of_line, f.ready = os.ttyname(slave), True
        else:
            line = term.SimLine2(m.sim, SimLine(m.sim, 1))
            f = Far(line)
            f.name_of_line, f.login = "/dev/ttyd1", True
            pump = s.pump

            def both(secs):
                got = pump(secs)
                line.got, m.sim.got[1] = line.got + m.sim.got[1], b""
                return got
            s.pump = both
        f.start()
        self.fars.append(f)
        s.wait(lambda scr: f.ready, what=False, secs=60)
        return f

    def export(self, name, choice, *want, secs=300, dlg="DLG_WR_EXPORT", before=None):
        """Export of a document: by the menu, with the format of the dialog."""
        s = self.s
        s.menu("f", "e")
        d = self.dlg(dlg)
        d.radio(choice)
        if before:
            before(d)
        s.key("Enter")
        self.file_dialog(name, *(want or (name,)), secs=secs)

    def gone(self, text="File name", secs=60):
        self.s.wait(Gone(text), secs=secs, what=False)
        self.s.settle()


def screen_text(scr):
    return "\n".join(scr.row(y) for y in range(scr.rows))


def gus(build, args, data=b"", files=None, keep=None):
    """What gus writes without a screen, on this host, or the file keep that it
    makes: for input files, and to look at those of a user."""
    with tempfile.TemporaryDirectory(dir=build) as d:
        for name, x in (files or {}).items():
            with open(os.path.join(d, name), "wb") as f:
                f.write(x)
        r = subprocess.run([os.path.join(build, "host", "bin", "gus")] + args, input=data, cwd=d,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120,
                           env=dict(HOME=d, PATH=os.environ["PATH"], TZ="UTC", GUSLIB=os.path.join(build, "gen")))
        need(r.returncode == 0, "gus %s: %s" % (" ".join(args), r.stderr.decode(errors="replace")))
        if keep:
            with open(os.path.join(d, keep), "rb") as f:
                return f.read()
        return r.stdout


def gw_all(data):
    """gw_read with the paragraphs that are aligned in a way of their own."""
    return gw_read(re.sub(rb"(?m)^(@[a-z0-9-]+):[a-z]+", rb"\1", data))


def groff(d, name):
    """The PDF that groff makes of a file in directory d."""
    r = subprocess.run("groff -t -Tps %s | ps2pdf - -" % name, shell=True, cwd=d, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE)
    need(r.returncode == 0 and r.stdout[:4] == b"%PDF" and not r.stderr, "groff: " + r.stderr.decode(errors="replace"))
    return r.stdout


def ps2pdf(data):
    r = subprocess.run(["ps2pdf", "-", "-"], input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    need(r.returncode == 0, "ps2pdf: " + r.stderr.decode(errors="replace"))
    return r.stdout


def settings(target, *lines):
    """The file of settings with these lines."""
    return {"GUSCFG/GUS.INI" if target == "dos" else ".gus/gus.ini":
            "".join(l + "\n" for l in ("user.name=Ann Miller", "user.initials=AM") + lines).encode()}


def machine(target, build, work):
    return {"host": Host, "dos": Dos, "cmmc": Cmmc}[target](build, work)


def run(build, target, n, step=None, show=False):
    """One vignette on one target. Returns the number of steps that failed."""
    v = VIGS[n]
    out = os.path.join(build, "gate2", target, "vig%d" % n)
    t0 = time.time()
    m = machine(target, build, os.path.join(out, "work"))       # it locks the place
    for f in os.listdir(out):
        if f != "work.lock":
            rmtree(os.path.join(out, f)) if os.path.isdir(os.path.join(out, f)) else os.remove(os.path.join(out, f))
    m.term = v.terms.get(target, m.term)
    w = Vig(m, out, v, show)
    if v.only and target not in v.only:
        for name, reqs, _, _ in v.steps:
            w.result(name, reqs, None, "not exercised: only on " + ", ".join(v.only))
        return save(w, build, target, t0)
    try:
        m.make(v.files(build, target) if callable(v.files) else v.files)
        _steps(w, v, step)
    except ERRORS as e:
        w.result("the machine", [], False, "%s: %s" % (type(e).__name__, e))
    finally:
        for f in w.fars:
            f.stop = True
            f.join(5)
        for x in [m] + w.others:
            x.shut()
    if not any(r["ok"] is False for r in w.results):
        rmtree(m.work)                  # 48 MB for each on the CMMC-68
    return save(w, build, target, t0)


def _steps(w, v, only):
    w.step_name, w.step_reqs = "start", []
    w.begin(when(v.day))
    w.first()
    for name, reqs, f, full in v.steps:
        if only and only not in name:
            continue
        w.step_name, w.step_reqs = name, reqs
        try:
            if full and w.m.name == "dos":
                raise Skip(full + " (Full: not in the DOS edition)")
            w.s.doing = name
            f(w)
            w.result(name, reqs, True)
        except Skip as e:
            w.result(name, reqs, None, "not exercised: %s" % e)
        except ERRORS as e:
            w.result(name, reqs, False, "%s%s" % ("" if isinstance(e, Bad) else type(e).__name__ + ": ", e))
            if w.s is None:             # it failed between two sessions
                w.begin(when(v.day) + 80000)
                w.first()
            else:
                w.recover()
        if w.loud:
            print(w.s.screen if w.s else "", flush=True)
    w.step_name = "leaving"
    try:
        w.end()
    except ERRORS as e:
        w.result("leaving", ["DK-1"], False, str(e))
        if w.m.line:
            w.m.cut_power()
        if hasattr(w.m, "boot"):
            w.m.boot(when(v.day) + 80000)
    if hasattr(w.m, "halt"):
        w.m.halt()
    files = w.m.files()
    for name, reqs, f, args in w.later:
        try:
            f(files, *args)
            w.result("files: " + name, reqs, True)
        except ERRORS as e:
            w.result("files: " + name, reqs, False, "%s: %s" % (type(e).__name__, e))


def save(w, build, target, t0):
    with open(os.path.join(build, "gate2", target, "vig%d.json" % w.v.n), "w") as f:
        json.dump(dict(secs=time.time() - t0, title=w.v.title, results=w.results, notes=w.notes), f, indent=1)
    return sum(1 for r in w.results if r["ok"] is False)


BROKEN = {}     # file of vignettes that cannot be loaded -> why; g2.py fails for it
for _name in ("g2viga", "g2vigb", "g2vigc", "g2vigd", "g2vige", "g2vigf"):
    if os.path.exists(os.path.join(os.path.dirname(os.path.abspath(__file__)), _name + ".py")):
        try:
            importlib.import_module(_name)
        except Exception as _e:
            BROKEN[_name] = "%s: %s" % (type(_e).__name__, _e)
            print("%s.py cannot be loaded: %s" % (_name, BROKEN[_name]), file=sys.stderr)
