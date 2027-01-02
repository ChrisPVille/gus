"""g2week.py -- the week of gate G2: what its user does from Monday to Friday, as
steps that are the same on every target. A step works through the screen, by the
keys and menus that the help describes, and checks what it finds there; what must
be in the files is checked in the evening (Week.evening). A step that fails is
a line in the report with its screen, and the week goes on.
"""
import collections, csv, datetime, io, json, os, re, subprocess, sys, tempfile, time
from decimal import Decimal, ROUND_HALF_UP

import g2data as D
from g2rig import Bad, Died, Gone, NoKey, Session, Stuck, boxed, need, rmtree

STEPS = collections.OrderedDict((d, []) for d in range(1, 6))
KINDS = "Write Calc Cards Cal Show Plan".split()


def step(day, name, reqs=""):
    """A step of that day; reqs are the requirements that it exercises."""
    def put(f):
        STEPS[day].append((name, reqs.split(), f))
        return f
    return put


class Skip(Exception):
    """This target cannot do it; the text says why."""


# ---------------------------------------------------------------- files

def gw_plain(s):
    """The text of a paragraph of a .gw file without its marks; what is only
    suggested to be deleted counts as text."""
    out, i, depth = [], 0, 0
    s = re.sub(r"\\(cs|ce|si|se|sd|cp)\{\d+\}", "", s)
    while i < len(s):
        m = re.compile(r"\\([a-z]+)\{").match(s, i)
        if m:
            depth += 1
            i = m.end()
        elif s[i] == "\\" and i + 1 < len(s):
            out.append(s[i + 1])
            i += 2
        elif s[i] == "}" and depth:
            depth -= 1
            i += 1
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def gw_read(data):
    """[style, text] of each paragraph of a .gw or .gs file."""
    got = []
    for line in data.decode("ascii").replace("\r\n", "\n").split("\n"):
        m = re.match(r"@([a-z0-9-]+)((?: [a-z]+=\S+)*)(?:[ \t](.*))?$", line)
        if m and m.group(1) not in ("cm", "sg"):
            got.append([m.group(1), gw_plain(m.group(3) or "")])
    return got


def grf_read(data):
    """The records of a .grf file as dicts."""
    names, got = [], []
    for line in data.decode("ascii").replace("\r\n", "\n").split("\n"):
        if line.startswith("%field "):
            names.append(line.split()[1])
        elif line.startswith("@"):
            v = line.split("\t")
            got.append(dict(zip(names, v[1:]), id=v[0][1:]))
    return got


def differ(a, b, what):
    """Raises Bad with the first difference of two lists."""
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else "(nothing)"
        y = b[i] if i < len(b) else "(nothing)"
        if x != y:
            raise Bad("%s: number %d is %r, not %r (%d of them, not %d)" % (
                what, i + 1, x, y, len(a), len(b)))


def tool(argv, data=b""):
    r = subprocess.run(argv, input=data, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    return r.returncode, r.stdout.decode(errors="replace")


def with_file(data, suffix, f):
    with tempfile.NamedTemporaryFile(suffix=suffix) as t:
        t.write(data)
        t.flush()
        return f(t.name)


def pdf_pages(data):
    def look(name):
        rc, out = tool(["qpdf", "--check", name])
        need(rc == 0, "qpdf: " + out)
        rc, out = tool(["pdfinfo", name])
        return int(re.search(r"^Pages: *(\d+)", out, re.M).group(1))
    return with_file(data, ".pdf", look)


def pdf_text(data):
    return with_file(data, ".pdf", lambda n: tool(["pdftotext", "-layout", n, "-"])[1])


def ps_pages(data):
    text = data.decode("latin-1")
    m = re.search(r"^%%Pages: (\d+)", text, re.M)
    need(text.startswith("%!PS") and m and "%%EOF" in text[-20:], "not a complete PostScript file")
    rc, out = with_file(data, ".ps", lambda n: tool(
        ["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=nullpage", n]))
    need(rc == 0 and out == "", "gs: " + out)
    need(text.count("\n%%Page: ") == int(m.group(1)), "%%Pages does not agree with the pages")
    return int(m.group(1))


def message(scr):
    """The text of the message box, in one line."""
    for y in range(scr.rows):
        m = re.search(r"GUS ended|Cannot |There is ", scr.row(y))
        if m:
            got = []
            for z in range(y, scr.rows):
                part = re.split(r"[#|│║▒█]", scr.row(z)[m.start():])[0].strip()
                if not part or "OK  " in part:
                    break
                got.append(part)
            return " ".join(got)
    return ""


def words(s):
    return re.findall(r"[A-Za-z0-9.,-]+", s)


# ---------------------------------------------------------------- the user

class Week:
    def __init__(self, machine, out, loud=False):
        self.m, self.out, self.loud = machine, out, loud
        self.s = None
        self.results = []       # dicts: day, step, reqs, ok, text
        self.values = collections.OrderedDict()     # name -> (value, unit)
        self.notes = []
        self.waits = []         # (seconds, day, step, key)
        self.echo = []
        self.bursts = []
        self.sessions = []      # (day, bytes, seconds, longest second)
        self.state = {}
        self.later = []         # checks of the evening
        self.day = 0

    # ---- bookkeeping ----
    def path(self, *names):
        return os.path.join(self.out, *names)

    def result(self, name, reqs, ok, text=""):
        r = dict(day=self.day, step=name, reqs=reqs, ok=ok, text=text)
        self.results.append(r)
        mark = {True: "ok  ", False: "FAIL", None: "--  "}[ok]
        print("%-5s day %d  %s %s%s" % (self.m.name, self.day, mark, name,
                                        ": " + text.split("\n")[0][:150] if text else ""), flush=True)
        if ok is False:
            n = sum(1 for x in self.results if x["ok"] is False and x["day"] == self.day)
            with open(self.path("day%d-fail%02d.txt" % (self.day, n)), "w") as f:
                f.write("%s, day %d: %s\n%s\n" % (self.m.name, self.day, name, text))
                if self.s:
                    f.write("\n%s\n\nlast keys: %r\nterminal: %r\n" % (
                        self.s.screen, self.s.last_key, self.s.keep[-600:]))

    def value(self, name, v, unit="s"):
        """A measurement; of several of the same name the largest counts."""
        old = self.values.get(name)
        if old is None or v > old[0]:
            self.values[name] = (v, unit)

    def note(self, text):
        if text not in self.notes:
            self.notes.append(text)

    def evening(self, f, *args):
        """Checks the files when the day is over: f(files, *args)."""
        self.later.append((self.step_name, self.step_reqs, f, args))

    # ---- sessions ----
    def now(self):
        """The time on the machine."""
        return self.t0 + int(self.m.line.clock() - self.c0)

    def begin(self, when, args=()):
        log = open(self.path("day%d.tty" % self.day), "ab")
        self.t0 = when
        self.s = self.m.login(when, args, log)
        self.c0 = getattr(self.m, "t_start", 0) if self.m.name == "cmmc" else 0

    def first(self, *want):
        """Waits for the first screen. Returns the seconds since the start."""
        self.s.wait("GUS Desk", "Files", *want, what=False, secs=120)
        t = self.s.last_out - self.c0
        self.s.settle()
        return t

    def end(self):
        """Leaves GUS as the user does; all is saved by then."""
        s = self.s
        try:
            s.key("Alt+x")
            for _ in range(12):
                s.settle(1.0)
                if s.sees("Save the changes"):
                    self.note("day %d: GUS asked to save when leaving: %s" % (
                        self.day, re.sub(r"\W+", " ", s.screen.row(s.screen.find("Save the changes")))))
                    asked = s.screen.row(s.screen.find("Save the changes")).strip()
                    s.key(self.keeps(asked))
                    s.wait(Gone(asked))         # the next document may ask the same
                elif s.sees(boxed):
                    s.key("Enter")
            raise Bad("the program does not end with Alt+X:\n%s" % s.screen)
        except Died:
            pass
        self.closed()
        rc = self.m.leave()
        self.s = None
        need(rc == 0, "the exit status is %s" % rc)

    def keeps(self, question):
        """The answer to "Save the changes to ...?" when leaving."""
        return "y"

    def closed(self):
        s = self.s
        self.waits += [(t, self.day, k) for t, k in s.waits]
        self.echo += s.echo
        if self.m.name == "dos":
            n = self.values.get("overlay loads in a day", (0,))[0] + self.m.loads()
            self.values["overlay loads in a day"] = (n, "")
            self.value("free conventional memory with the program loaded", self.m.free(), "bytes")
        self.sessions.append((self.day, s.nout, s.line.clock() - self.c0, s.nin))
        self.bursts += s.bursts[1:]
        if s.log:
            s.log.close()

    def cut(self, wait=30):
        """The power fails, and the user starts again."""
        when = self.now() + wait
        self.closed()
        self.m.cut_power()
        self.begin(when)

    # ---- things that users do ----
    def esc(self):
        """Leaves a dialog or a menu."""
        s = self.s
        for _ in range(4):
            s.key("Esc")
            s.settle(1.2)
            if not s.sees("letter choose") and not s.sees("now a key"):
                return

    def home(self):
        self.s.key("Alt+g")
        self.s.wait("GUS Desk", "Recent documents")
        self.s.settle()

    def reminded(self, text, key):
        """A reminder stays on the last line until a key that comes when it can have
        been read, and then goes."""
        last = lambda scr: text in scr.row(scr.rows - 1)
        self.s.settle(4.0)          # three ticks, and the first may take its time
        if not last(self.s.screen):
            raise Bad("the reminder of %s did not stay:\n%s" % (text, self.s.screen))
        self.s.key(key)
        self.s.wait(lambda scr: not last(scr), secs=30, what="the reminder of %s goes" % text)
        self.s.settle()

    def recover(self):
        """After a step that failed: back to the home window, or a new session."""
        try:
            for _ in range(5):
                self.esc()
                try:
                    self.s.key("Alt+g")
                    self.s.wait("GUS Desk", "Recent documents", secs=15)
                    self.s.settle()
                    return
                except Stuck:
                    if self.s.sees(boxed):
                        self.s.key("Enter")
                        self.s.settle()
            raise Died("the home window cannot be reached")
        except (Died, Stuck):
            self.cut()
            self.first()
            while self.s.sees(boxed):
                self.s.key("Enter")
                self.s.settle()

    def new(self, kind, *want):
        self.home()
        self.s.key("Ctrl+N")
        self.s.wait("New Document")
        self.s.settle()
        for _ in range(KINDS.index(kind)):
            self.s.key("Down")
        self.s.settle()
        self.s.key("Enter")
        self.s.wait(Gone("New Document"), *want)
        self.s.settle()

    def open(self, name, *want):
        """Opens a document by Ctrl+O. Returns the seconds until it shows."""
        s = self.s
        self.home()
        s.key("Ctrl+O")
        s.wait("File name")
        s.settle()
        s.type(name)
        s.key("Enter")
        s.wait(Gone("File name"), self.titled(name), *want, what="open " + name, secs=120)
        t = s.waits[-1][0]
        s.settle()
        self.value("open " + name, t)
        return t

    def show(self, name):
        """Has the document in front: the steps can be run one by one."""
        if not self.titled(name)(self.s.screen):
            self.open(name)

    def open_after_cut(self, name):
        """Opens a document after a power failure and answers what GUS says."""
        s = self.s
        self.home()
        s.key("Ctrl+O")
        s.wait("File name")
        s.settle()
        s.type(name)
        s.key("Enter")
        s.wait(Gone("File name"), self.titled(name), secs=120, what="open after a failure")
        s.settle(1.0)
        if s.sees(boxed):
            self.note("day %d: %s" % (self.day, message(s.screen)))
            self.ok()

    def titled(self, name):
        return lambda scr: name.split("/")[-1].lower() in scr.row(1).lower()

    def tab(self, n=1):
        for _ in range(n):
            self.s.key("Tab")
            self.s.settle(0.15)

    def tab_to(self, text):
        """Tab until the cursor is on the button or in the field with this text."""
        s = self.s
        for _ in range(16):
            y = s.screen.find(text)
            need(y >= 0, "there is no %r:\n%s" % (text, s.screen))
            x = s.screen.row(y).index(text)
            if s.screen.y == y and x - 4 <= s.screen.x <= x + len(text):
                return
            self.tab()
            s.settle()
        raise Bad("Tab does not reach %r:\n%s" % (text, s.screen))

    def throw_away(self):
        """Closes a document that was only a trial."""
        s = self.s
        s.key("Ctrl+F4")
        s.wait("Save the changes")
        s.settle()
        s.key("n")
        s.wait(Gone("Save the changes"))
        s.settle()

    def choose(self, n):
        """Line n of the list of a combo box."""
        self.s.key("Space")
        self.s.settle(0.2)
        for _ in range(n):
            self.s.key("Down")
        self.s.settle(0.2)
        self.s.key("Enter")
        self.s.settle(0.2)

    def do(self, key, command):
        """Presses the key of a command; where the terminal cannot send it the
        command palette does."""
        s = self.s
        if s.can(key):
            s.key(key)
        else:
            self.note("%s: %s is not sent by this terminal; used the palette (%s)" % (
                self.m.name, key, command))
            s.palette(command)
        s.settle()

    def ok(self):
        """Answers a message box. It may be one with an error that the step has
        seen: of that only the upper rows need be there by then."""
        self.s.wait(boxed, error=True)
        self.s.key("Enter")
        self.s.settle()

    def save(self, name=None, what=None, key="Save"):
        """The Save key; with a name, for the first time. Until "Saved" shows."""
        s = self.s
        try:                    # the status line lags behind the typing
            s.wait(lambda scr: re.search(r"Changed$", scr.row(scr.rows - 1)), what=False, secs=5)
        except Stuck:
            pass                # nothing to save
        s.key(key)
        if name:
            s.wait("Save As")
            s.settle()
            s.type(name)
            s.key("Enter")
            s.wait(Gone("File name"), self.titled(name))
        done = r"^ ?Saved | Saved$"
        if (what or name).endswith(".gc"):      # Calc says it once
            done = "Saved " + re.escape(what or name)
        s.wait(lambda scr: re.search(done, scr.row(scr.rows - 1))
               and "Saving" not in scr.row(scr.rows - 1), what="save", secs=120)
        if s.waits:
            self.value("save %s: Saved shows" % (what or name), s.waits[-1][0])
        s.wait(lambda scr: not scr.row(scr.rows - 1).endswith("Saving"), what=False, secs=120)
        took = max(s.last_out - s.line.key_time(), 0)
        self.value("save %s: the file is complete" % (what or name), took)
        # Nobody types here: longer means that it waited for its last resort.
        need(took < 25, "%s was complete only %.0f s after it was saved" % (what or name, took))
        s.settle()

    def file_dialog(self, name, *want, secs=120):
        """Types a name into the dialog that asks for a file."""
        s = self.s
        s.wait("File name")
        s.settle()
        s.type(name)
        s.key("Enter")
        s.wait(Gone("File name"), *want, secs=secs)
        s.settle()

    def printer(self):
        """In a print dialog, with the cursor in the field Printer. On Unix the
        spooler is $GUSLPR, which writes lp.out; DOS prints into a file."""
        if self.m.name == "dos":
            self.s.type("LP.OUT")

    def last_row(self):
        return self.s.screen.row(self.s.screen.rows - 1)

    def has(self, command):
        """Whether the program that is tested knows the command."""
        with open(os.path.join(self.m.build, "gen", "gusres.h")) as f:
            return "CMD_%s " % command.upper().replace(".", "_") in f.read()

    # ---- Write ----
    def line_start(self):
        s = self.s
        if s.can("Home"):
            s.key("Home")
        else:
            self.note("emu2 sends a wrong code for Home; the command palette did it (edit.home)")
            s.palette("edit.home")

    STYLE = {"h1": "Alt+1", "h2": "Alt+2", "title": "Alt+5", "p": "Alt+p", "li": "Alt+b",
             "ol": "Alt+."}

    def para(self, style, text, new=True):
        """Types a paragraph at the end of the report. Without a style it has
        that of the paragraph before, as Enter gives it."""
        s = self.s
        given, style = style, style or self.state["doc"][-1][0]
        if new:
            s.key("Enter")
        if given in self.STYLE and s.term != "dos":     # emu2 has no Alt+digit
            s.key(self.STYLE[given])
        elif given:
            s.palette("para.style " + style)
        s.type(text)
        doc = self.state["doc"]
        doc.append([style, text])
        tail = words(text)[-1]
        s.wait(tail.upper() if style[0] == "h" or style == "title" else tail)

    def check_report(self, files, name="report.gw", key="doc"):
        got = gw_read(files[name])
        want = [list(x) for x in self.want[key]]
        self.state[key] = got   # what is there counts from now on
        differ(got, want, "paragraphs of " + name)


# ---------------------------------------------------------------- running

START = {1: (8, 0, 0), 2: (8, 1, 0), 3: (8, 0, 0), 4: (8, 0, 0), 5: (8, 0, 0)}


def when(day):
    t = D.MONDAY + datetime.timedelta(days=day - 1)
    h, m, s = START[day]
    return int((t - datetime.datetime(1970, 1, 1)).total_seconds()) + h * 3600 + m * 60 + s


from g2days import *            # the steps


def run_day(w, day, only=None):
    """One working day. Returns the number of steps that failed."""
    w.day, w.later = day, []
    w.want = {}
    tty_log = w.path("day%d.tty" % day)
    if os.path.exists(tty_log):
        os.remove(tty_log)
    for n in os.listdir(w.out):
        if n.startswith("day%d-fail" % day):
            os.remove(w.path(n))
    w.m.term = w.TERMS.get(day, w.m.term) if hasattr(w, "TERMS") else w.m.term
    w.step_name, w.step_reqs = "start", []
    before = len([r for r in w.results if r["ok"] is False])
    try:
        w.begin(when(day))
        w.value("start to the first screen, just after the machine", w.first())
    except Bad as e:
        w.result("start", ["DK-1"], False, str(e))
        w.m.shut()
        return 1
    for name, reqs, f in STEPS[day]:
        if only and only not in name:
            continue
        w.step_name, w.step_reqs = name, reqs
        w.s.doing = name
        try:
            f(w)
            w.result(name, reqs, True)
        except Skip as e:
            w.result(name, reqs, None, "not exercised: %s" % e)
        except (Bad, NoKey, OSError, ValueError, KeyError, IndexError, AttributeError) as e:
            w.result(name, reqs, False, "%s%s" % (
                "" if isinstance(e, Bad) else type(e).__name__ + ": ", e))
            w.recover()
        if w.loud:
            print(w.s.screen if w.s else "", flush=True)
    w.step_name = "leaving"
    try:
        w.end()
        w.result("leaving", ["DK-1"], True)
        if w.m.name != "host" and not only:
            w.begin(when(day) + 36000)
            w.value("start to the first screen, once more", w.first())
            w.end()
    except (Bad, OSError) as e:
        w.result("leaving", ["DK-1"], False, str(e))
        if w.m.line:
            w.m.line = w.m.line if w.m.name == "cmmc" else w.m.cut_power()
    if day == 5 and not only:
        for i, (name, reqs, *_) in enumerate(SHELL):
            w.step_name, w.step_reqs = name, reqs.split()
            try:
                shell(w, i)
                w.result(name, reqs.split(), True)
            except Skip as e:
                w.result(name, reqs.split(), None, "not exercised: %s" % e)
            except (Bad, OSError, ValueError, IndexError, subprocess.TimeoutExpired) as e:
                w.result(name, reqs.split(), False, str(e))
    if hasattr(w.m, "halt"):
        try:
            w.m.halt()
        except Bad as e:
            w.result("the end of the day", ["SY-2"], False, str(e))
            w.m.shut()
            return 1
    files = w.m.files()
    for kind, what in ((".gw", "document"), (".gc", "workbook"), (".gs", "deck"), ("cards.grf", "address book"),
                       ("plan.grf", "plan"), ("cal.grf", "calendar")):
        sizes = [len(v) for n, v in files.items() if n.endswith(kind) and "/." not in "/" + n]
        if sizes:
            w.value("largest %s" % what, max(sizes), "bytes")
    for name, reqs, f, args in w.later:
        try:
            f(files, *args)
            w.result("files: " + name, reqs, True)
        except (Bad, OSError, ValueError, KeyError, IndexError, AttributeError) as e:
            w.result("files: " + name, reqs, False, "%s: %s" % (type(e).__name__, e))
    return len([r for r in w.results if r["ok"] is False]) - before
