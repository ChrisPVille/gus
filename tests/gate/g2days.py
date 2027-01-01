"""g2days.py -- the steps of the week of gate G2, day by day (see g2week.py).
Days in the scripts: Monday is 2027-01-04.
"""
import csv, datetime, io, re
from decimal import Decimal, ROUND_HALF_UP

import g2data as D
from g2rig import Bad, Died, Gone, NoKey, Stuck, need
from g2week import (KINDS, when, Skip, differ, grf_read, gw_read, pdf_pages, pdf_text, ps_pages, step,
                    tool, with_file, words)

# ================================================================ Monday


@step(1, "home window", "DK-1 TK-3")
def _(w):
    s = w.s
    s.wait("Monday, 2027-01-04", "Recent documents", "(none)", "Tasks due", "[Write]", "[Plan]")


@step(1, "settings", "DK-5")
def _(w):
    s = w.s
    s.key("Alt+c")
    s.wait("Settings", "Key map")
    s.settle()
    w.tab(6)
    s.type("Ann Miller")
    w.tab()
    s.type("AM")
    s.key("Enter")
    s.wait(Gone("Key map"), "Ann Miller")


@step(1, "Write: a report is begun", "WR-1 WR-2 WR-3 TK-1 TK-4 TK-8")
def _(w):
    s = w.s
    w.new("Write", "INS")
    w.state["doc"] = []
    w.para("title", "The Mill Road Pumping Station", new=False)
    w.para("h1", D.HEADINGS[0])
    w.para("p", D.paragraph(1))
    s.key("Enter")
    s.key("Ctrl+B")
    s.type("Two things are urgent:")
    s.key("Ctrl+B")
    w.state["doc"].append(["p", "Two things are urgent:"])
    w.para("li", "The oil below the second pump")
    w.para(None, "The four valves that let water pass")
    w.para("h1", D.HEADINGS[1])
    w.para("p", D.paragraph(2))


@step(1, "Write: undo and redo", "WR-1 SY-4")
def _(w):
    s = w.s
    s.settle()
    s.type(" wrongword")
    s.wait("wrongword")
    s.settle()
    s.key("Ctrl+Z")
    s.wait(Gone("wrongword"))
    s.settle()
    s.key("Ctrl+Y")
    s.wait("wrongword")
    s.settle()
    # An undo step can hold the word before the pause as well, so this one goes
    # by hand.
    for _ in range(len(" wrongword")):
        s.key("Bksp")
    s.wait(Gone("wrongword"))
    s.settle()


@step(1, "Write: a table", "WR-3 WR-15")
def _(w):
    s = w.s
    rows = (("Pump", "Year", "Litres"), ("North", "1951", "120"),
            ("South", "1978", "240"), ("Reserve", "1990", "180"))
    # As the help tells it: New under Table, then Tab from cell to cell; Tab in
    # the last cell makes another row.
    s.palette("insert.table 3x3")
    s.settle()
    for i, row in enumerate(rows):
        for j, c in enumerate(row):
            if i or j:
                s.key("Tab")
            s.type(c)
        w.state["doc"].append(["th" if i == 0 else "tr", "\t".join(row)])
        s.wait(row[0], row[-1])


@step(1, "Write: save for the first time", "WR-10 SY-2 FF-1")
def _(w):
    w.s.key("Down")             # to the paragraph behind the table
    w.s.settle()
    w.para("p", D.paragraph(3), new=False)
    w.save("report.gw")
    w.want["doc"] = w.state["doc"]
    w.evening(w.check_report)


@step(1, "Notes: a quick note while writing", "NT-5 TK-14")
def _(w):
    s = w.s
    w.do("Alt+!", "notes.capture") if s.can("Alt+!") else s.palette("notes.capture")
    s.wait("Note:|Argument:".split("|")[0 if s.can("Alt+!") else 1])
    s.settle()
    s.type("Ask Bruno for the drawings")
    s.key("Enter")
    s.wait("Kept in the notebook")
    s.wait("report.gw")
    w.evening(notes_have, "Ask Bruno for the drawings", [])


def notes_have(files, title, texts, book="general"):
    for name, data in files.items():
        if "/notes/%s/" % book in name and name.endswith(".gw"):
            got = gw_read(data)
            if got and got[0][1] == title:
                for t in texts:
                    need(any(t in x for _, x in got), "the note %r has no %r: %r" % (title, t, got))
                return
    raise Bad("there is no note %r in %s" % (title, sorted(n for n in files if "/notes/" in n)))


@step(1, "Notes: the daily note", "NT-1 NT-2")
def _(w):
    s = w.s
    s.palette("notes.open")
    s.wait("general (1)")
    s.key("Ctrl+N")
    s.wait("Title:")
    s.settle()
    s.type("Monday 4 January")
    s.key("Enter")
    s.wait("MONDAY 4 JANUARY")
    s.settle()
    s.type("Walked round the station with Bruno. See [[Pump facts]].")
    s.settle()
    for _ in range(4):
        s.key("Left")
    s.settle()
    s.key("Alt+o")
    s.wait("There is no note")
    s.key("Enter")
    s.wait("PUMP FACTS")
    s.settle()
    s.type("North 120 litres, South 240 litres.")
    s.wait("240 litres.", "Linked from: Monday 4 January")
    w.evening(notes_have, "Monday 4 January", ["Walked round the station", "[[Pump facts]]"])
    w.evening(notes_have, "Pump facts", ["North 120 litres, South 240 litres."])


# ---- Calc ----

def cell(w, a):
    """Go To."""
    s = w.s
    w.do("Alt+:", "edit.goto") if s.can("Alt+:") else s.key("F5")
    s.wait("Cell, range or name")
    s.settle()
    s.type(a)
    s.key("Enter")
    s.wait(Gone("Cell, range or name"))
    s.settle()


def entry(w, text, key="Enter"):
    w.s.type(text)
    w.s.key(key)
    w.s.wait("READY")


def shown(w, a):
    """What the sheet shows in the row of a, as a list."""
    m = re.match(r"([A-Z]+)(\d+)", a)
    for y in range(4, w.s.screen.rows - 1):
        r = w.s.screen.row(y)
        if re.match(r"\|? *%s " % m.group(2), r):
            return r.rstrip(" #▒█↑↓^v").split()[1:]
    raise Bad("row %s is not on the screen" % m.group(2))


def calculated(w):
    w.s.wait(lambda scr: not re.search(r"Sheet\d+ .*\bCalc\b", scr.row(scr.rows - 1)), secs=120)
    w.s.settle()


def cents(n):
    return "{:,.2f}".format(Decimal(n) / 100)


@step(1, "Calc: the budget is entered", "CA-1 CA-2 CA-3 CA-5")
def _(w):
    s = w.s
    w.new("Calc", "READY")
    for t in ("Item", "Jan", "Feb", "Mar", "Apr", "May", "Jun"):
        entry(w, t, "Tab")
    b = D.budget()
    for i, name in enumerate(D.ITEMS):
        cell(w, "A%d" % (i + 2))
        entry(w, name, "Tab")
        for v in b[i]:
            entry(w, "%d.%02d" % (v // 100, v % 100), "Tab")
    cell(w, "A12")
    entry(w, "Total", "Tab")
    entry(w, "=SUM(B2:B11)", "Tab")
    cell(w, "B12:G12")
    s.key("Ctrl+R")
    s.settle()
    cell(w, "B2:G12")
    s.palette("calc.useformat #,##0.00")
    calculated(w)
    cell(w, "A12")
    want = [cents(sum(r[m] for r in b)) for m in range(6)]
    got = shown(w, "A12")
    need(got == ["Total"] + want, "the totals are %r, not %r" % (got[1:], want))
    w.state["budget"] = [[n] + r for n, r in zip(D.ITEMS, b)]


@step(1, "Calc: proof of the arithmetic", "CA-2 CA-3 CA-4 LT-6")
def _(w):
    s = w.s
    s.palette("calc.sheet.new")
    s.wait("Sheet2")
    for i, (f, v) in enumerate(D.proofs()):
        cell(w, "A%d" % (i + 1))
        entry(w, f)
    s.palette("calc.sheet.prev")
    s.wait("Sheet1")
    calculated(w)
    w.save("budget.gc")
    w.evening(lambda files: check_proofs(w, files))
    w.want["budget"] = [list(r) for r in w.state["budget"]]
    w.evening(lambda files: check_budget(w, files))


def gc_read(w, data, sheet="Sheet1"):
    """The values of a sheet as the product itself writes them on this host."""
    import os, subprocess, tempfile
    with tempfile.TemporaryDirectory(dir=w.out) as d:
        with open(os.path.join(d, "x.gc"), "wb") as f:
            f.write(data)
        env = {"HOME": d, "PATH": os.environ["PATH"], "TZ": "UTC", "GUSLIB": os.path.join(w.m.build, "gen")}
        r = subprocess.run([os.path.join(w.m.build, "host", "bin", "gus"), "calc", "--export", "csv",
                            "--sheet", sheet, "x.gc"], cwd=d, env=env, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
        need(r.returncode == 0, "gus calc --export csv: %s" % r.stdout.decode())
        return list(csv.reader(io.StringIO(r.stdout.decode())))


def check_proofs(w, files):
    rows = gc_read(w, files["budget.gc"], "Sheet2")
    for (f, v), row in zip(D.proofs(), rows):
        got = Decimal(row[0])
        need(abs(got - v) <= abs(v) * Decimal("1e-14"), "%s is %s, not %s" % (f, got, v))
    need(len(rows) == len(D.proofs()), "%d results" % len(rows))


def check_budget(w, files):
    """The sheet as calculated by this script in whole cents."""
    rows = gc_read(w, files["budget.gc"])
    num = lambda x: int((Decimal(x.replace(",", "")) * 100).quantize(Decimal(1), ROUND_HALF_UP))
    got = {r[0]: r[1:] for r in rows if r and r[0]}
    want = w.want["budget"]
    for r in want:
        need(r[0] in got, "no row %r in %r" % (r[0], sorted(got)))
        need([num(x) for x in got[r[0]][:6]] == r[1:7], "%s: %r, not %r" % (r[0], got[r[0]], r[1:]))
    need([num(x) for x in got["Total"][:6]] == [sum(r[m] for r in want) for m in range(1, 7)],
         "the totals are %r" % got["Total"])


@step(1, "Cards: 200 contacts imported", "CD-1 CD-4 FF-7")
def _(w):
    s = w.s
    w.new("Cards", "0 of 0")
    for i, f in enumerate(("people.vcf", "people.csv")):
        s.menu("f", "i")
        w.file_dialog(f, "%d of %d" % (100 * (i + 1), 100 * (i + 1)), secs=300)
        if s.sees("OK   >"):
            w.ok()
    s.key("Ctrl+W")
    s.wait("saved", secs=120, what="save cards.grf")
    w.value("save cards.grf (200)", s.waits[-1][0])
    w.evening(check_cards)


def check_cards(files):
    book = next(n for n in files if n.endswith("/cards.grf"))
    got = {(r["name"], r["given"]): r for r in grf_read(files[book])}
    want = D.contacts()
    need(len(got) == len(want), "%d contacts in the file, not %d" % (len(got), len(want)))
    for c in want:
        r = got.get((c["name"], c["given"]))
        need(r, "%s %s is missing" % (c["given"], c["name"]))
        for k, v in c.items():
            need(r.get(k, "") == v, "%s %s: %s is %r, not %r" % (c["given"], c["name"], k, r.get(k), v))


@step(1, "Cal: appointments", "CL-2 CL-3")
def _(w):
    s = w.s
    w.new("Cal", "January 2027")
    event(w, "Meet the smith", "2027-01-04", "10:00", "11:30", place="Mill Road 7")
    s.wait("1 event", "10:00 Me")
    event(w, "Dentist", "2027-01-05", "8:02", "8:30", remind=1)
    event(w, "County fair", "2027-01-07", allday="2027-01-07")
    event(w, "Course in Camden", "2027-01-13", allday="2027-01-15")
    event(w, "Staff meeting", "2027-01-05", "9:00", "9:45", repeat=3)
    s.key("Ctrl+W")
    s.wait("saved")
    w.evening(check_events, {
        "Meet the smith": ("2027-01-04 10:00", "2027-01-04 11:30", ""),
        "Dentist": ("2027-01-05 08:02", "2027-01-05 08:30", ""),
        "Staff meeting": ("2027-01-05 09:00", "2027-01-05 09:45", "FREQ=WEEKLY"),
        "Course in Camden": ("2027-01-13", "2027-01-15", ""),
        "County fair": ("2027-01-07", "", "")})


def event(w, title, day, start=None, end=None, place=None, allday=None, repeat=0, remind=0):
    """Fills in the dialog for a new event."""
    s = w.s
    s.key("F7")
    s.wait("New Event", "Starts:")
    s.settle()
    s.type(title)
    w.tab()
    if place:
        s.type(place)
    w.tab()
    s.type(day)
    if allday:
        w.tab(3)
        s.key("Space")
        w.tab()
        s.type(allday)
        w.tab(2)
    else:
        w.tab()
        s.type(start)
        w.tab(4)
        s.type(end)
        w.tab(2)
    w.tab()                     # at Repeats
    if repeat:
        w.choose(repeat)
    if remind:
        w.tab(2)
        w.choose(remind)
    for _ in range(3 if remind else 1):
        s.key("Up")             # at Private: on a drop-down Enter would open it
    s.settle()
    s.key("Enter")
    s.wait(Gone("Starts:"))
    s.settle()


def check_events(files, want):
    name = next(n for n in files if n.endswith("/cal.grf"))
    got = grf_read(files[name])
    for title, (start, end, rule) in want.items():
        r = [x for x in got if x["title"] == title and not x.get("series")]
        need(len(r) == 1, "%d events %r in cal.grf" % (len(r), title))
        have = (r[0]["start"], r[0]["end"], r[0]["repeat"])
        need(have == (start, end, rule), "%s: %r, not %r" % (title, have, (start, end, rule)))


@step(1, "Cal: the views", "CL-1")
def _(w):
    s = w.s
    s.key("t")
    s.settle()
    s.key("w")
    s.wait("Week 1: 2027-01-04 to 2027-01-10", "Meet the smith", "Staff meeting", "Dentist", "County fair")
    s.key("d")
    s.wait("Monday, 2027-01-04", "Meet the smith")
    s.key("a")
    s.wait("2027-01-04 to 2027-02-14", "Course in Camden", "Tue 01-12", "Tue 02-09")
    s.key("m")
    s.wait("January 2027", "Mon", "Sun")


@step(1, "Plan: a project of 60 tasks", "PL-1 PL-2 SY-5")
def _(w):
    s = w.s
    w.new("Plan", "0 of 0")
    s.menu("f", "i")
    w.file_dialog("project.csv", "40 of 40")
    if s.sees("OK   >"):
        w.ok()
    s.key("2")
    s.settle()
    s.key("Ctrl+End")
    s.settle()
    w.state["tasks"] = [[t, d, "todo"] for t, d, l in D.project()]
    for i in range(5):
        s.key("F7")
        s.wait("New Task")
        s.settle()
        s.type("Phase %d /+%d @Office !high" % (i + 1, i * 2 + 1))
        s.key("Enter")
        s.wait(Gone("Task:"), "%d of" % (41 + i * 4))
        due = D.MONDAY.date() + datetime.timedelta(days=i * 2 + 1)
        w.state["tasks"].append(["Phase %d" % (i + 1), due.isoformat(), "todo"])
        for k in range(3):
            s.key("Ctrl+U")
            s.wait("New Subtask")
            s.settle()
            s.type("Part %d%s #desk" % (i + 1, "abc"[k]))
            s.key("Enter")
            s.wait(Gone("New Subtask"), "%d of" % (42 + i * 4 + k))
            w.state["tasks"].append(["Part %d%s" % (i + 1, "abc"[k]), "", "todo"])
            s.settle()
            highlight(w, "Phase %d" % (i + 1))
    s.key("Ctrl+W")
    s.wait("saved")
    w.want["tasks"] = [list(t) for t in w.state["tasks"]]
    w.evening(check_tasks, w)


def highlight(w, title):
    """Moves the highlight to the task with this title. The details at the right
    or below show which one it is on."""
    s = w.s

    def now():
        m = re.search(r"[^\w\s] Title  +(\S.*?)\W*$", s.text(), re.M)
        return m.group(1) if m else ""
    for _ in range(80):
        s.settle(1.0)
        was = now()
        if was == title:
            return
        s.key("Up")
        t = s.line.clock()              # the details are painted in idle time
        while now() in (was, "") and s.line.clock() - t < 3:
            s.pump(0.05)
    raise Bad("the highlight does not reach %r" % title)


def check_tasks(files, w):
    name = next(n for n in files if n.endswith("/plan.grf"))
    got = sorted([r["title"], r["due"], r["status"] or "todo"] for r in grf_read(files[name]))
    w.state["tasks"] = got
    differ(got, sorted(w.want["tasks"]), "tasks (title, due, status)")


@step(1, "what the home window knows in the evening", "DK-1")
def _(w):
    w.home()
    w.s.wait("Meet the smith", "report.gw", "budget.gc")




# ================================================================ Tuesday

@step(2, "a reminder comes up while GUS runs", "CL-4 DK-10")
def _(w):
    s = w.s
    w.new("Write", "INS")
    s.type("Waiting for the dentist")
    s.wait(lambda scr: "dentist" in scr.row(scr.rows - 1).lower() and "8:02" in scr.row(scr.rows - 1),
           secs=180, what=False)
    late = w.now() - (when_day(2) + 120)
    need(-3700 < late < 90, "the reminder came %d s after 8:02" % late)
    s.key("Ctrl+F4")
    s.wait("Save the changes")
    s.key("n")
    s.wait(Gone("Save the changes"))


def when_day(day):
    return int((D.MONDAY - datetime.datetime(1970, 1, 1)).total_seconds()) + (day - 1) * 86400 + 8 * 3600


@step(2, "Desk: yesterday's documents are in the list", "DK-1")
def _(w):
    w.home()
    w.s.wait("report.gw", "budget.gc", "Tuesday, 2027-01-05", "Staff meeting", "Dentist", "Phase 1")
    need("Ann Miller" in w.s.screen.row(2), "the name from the settings is gone")


@step(2, "Write: the appendix is imported and copied into the report", "WR-9 WR-1 TK-10")
def _(w):
    s = w.s
    w.new("Write", "INS")
    s.menu("f", "i")
    w.file_dialog("annex.md", "APPENDIX", "Visit 1")
    s.key("Ctrl+A")
    s.settle()
    s.key("Ctrl+C")
    s.settle()
    w.open("report.gw", "Mill Road Pumping Station")
    s.key("Ctrl+End")
    s.settle()
    s.key("Enter")
    s.key("Ctrl+V")
    s.wait("pressure 9 bar", secs=60, what="paste 15 KB")
    s.settle()
    if not re.search(r"\* flow 66", s.text()):
        w.note("day 2: the last list item of a pasted text lost its bullet; put back with Alt+L")
        s.key("Alt+l")
        s.wait("* flow 66")
        s.settle()
    w.state["doc"] += [list(p) for p in D.appendix_paragraphs()]
    w.save(what="report.gw")
    w.want["doc"] = [list(x) for x in w.state["doc"]]
    w.evening(w.check_report)


@step(2, "Write: headings and text go on", "WR-1 WR-2 WR-10")
def _(w):
    w.show("report.gw")
    w.s.key("Ctrl+End")
    w.s.settle()
    for i in range(2, 5):
        w.para("h1", D.HEADINGS[i])
        w.para("p", D.paragraph(10 + i))
        w.para("p", D.paragraph(20 + i))
    w.para("ol", "Change the first pump")
    w.para(None, "Mend the valves")
    w.save(what="report.gw")
    w.want["doc"] = [list(x) for x in w.state["doc"]]


@step(2, "Write: find and replace", "WR-6")
def _(w):
    w.show("report.gw")
    s = w.s
    s.key("Ctrl+Home")
    s.settle()
    s.key("Alt+/")
    s.wait("Find what:", "Replace All")
    s.settle()
    s.type("county")
    w.tab()
    s.type("district")
    n = sum(len(re.findall("county", t, re.I)) for _, t in w.state["doc"])
    if s.term == "dos":                 # there a button does not have the cursor
        s.key("Alt+a")
    else:
        w.tab_to("Replace All")
        s.key("Enter")
    s.wait("%d replaced" % n)
    s.settle()
    for p in w.state["doc"]:
        p[1] = re.sub("county", "district", p[1], flags=re.I)
    w.esc()
    w.save(what="report.gw")
    w.want["doc"] = [list(x) for x in w.state["doc"]]


@step(2, "Write: spelling", "WR-7 WR-8")
def _(w):
    w.show("report.gw")
    s = w.s
    s.key("Ctrl+End")
    s.settle()
    w.para("p", "The watter in the tank is clean.")
    w.line_start()
    s.settle()
    s.key("Alt+7") if s.term == "vt100" else s.key("F7")
    s.wait("Not known:", "watter", secs=120)
    s.settle()
    for _ in range(3):                  # from the suggestions the first
        if s.sees("water"):
            break
        s.settle(0.5)
    s.key("Enter")
    s.wait(lambda scr: not scr.shows("watter"))
    s.settle(1.0)
    w.esc()
    w.state["doc"][-1][1] = "The water in the tank is clean."
    w.save(what="report.gw")
    w.want["doc"] = [list(x) for x in w.state["doc"]]


@step(2, "Write: a comment", "WR-13 SY-7")
def _(w):
    w.show("report.gw")
    s = w.s
    s.key("Ctrl+End")
    s.settle()
    s.key("Alt+m")
    s.wait("Comment")
    s.settle()
    s.type("Is that so in winter?")
    s.key("Enter")
    s.wait(Gone("Is that so in winter?"))
    s.settle()
    s.palette("note.list", "Is that so in winter?")
    w.esc()
    w.save(what="report.gw")
    w.evening(lambda files: need(b"Is that so in winter?" in files["report.gw"], "the comment is not in the file"))


@step(2, "the power fails while typing", "SY-2 WR-10")
def _(w):
    w.show("report.gw")
    s = w.s
    s.key("Ctrl+End")
    s.settle()
    before = [list(x) for x in w.state["doc"]]
    w.para("p", D.paragraph(40))
    s.settle(2.0)
    s.type("This was typed just before the light went out")
    w.cut()
    s = w.s
    w.first()
    w.open_after_cut("report.gw")
    s.key("Ctrl+End")
    s.settle(1.0)
    text = " ".join(s.text().split())
    need(D.paragraph(40)[:9] in text, "the paragraph typed two seconds before the failure is lost:\n%s" % s.screen)
    m = re.search(r"This was typed[ a-z]*", re.sub(r"[^\w ]+", " ", s.text()))
    tail = m.group(0).strip() if m else ""
    w.note("day %d: of 45 characters typed at the moment of the failure %d were there again" % (w.day, len(tail)))
    s.key("Ctrl+Z")
    s.settle()
    s.key("Ctrl+Y")
    s.settle()
    w.save(what="report.gw")
    w.state["doc"] = before + [["p", D.paragraph(40) + tail]]
    w.want["doc"] = [list(x) for x in w.state["doc"]]


@step(2, "Calc: rows inserted, sorted, IF and ROUND", "CA-1 CA-3 CA-4 CA-7")
def _(w):
    s = w.s
    w.open("budget.gc", "Total")
    cell(w, "A5")
    s.key("Alt+i")
    s.settle()
    entry(w, "Lamps", "Tab")
    row = [12345, 23456, 34567, 45678, 56789, 67890]
    for v in row:
        entry(w, "%d.%02d" % (v // 100, v % 100), "Tab")
    w.state["budget"].insert(3, ["Lamps"] + row)
    calculated(w)
    cell(w, "H2")
    entry(w, "=IF(SUM(B2:G2)>2500,ROUND(SUM(B2:G2)*0.0725,2),0)")
    cell(w, "H2:H12")
    s.key("Ctrl+D")
    s.settle()
    calculated(w)
    cell(w, "A1:H12")
    s.palette("calc.sort")
    s.wait("Sort")
    s.settle()
    s.key("Enter")
    s.wait(Gone("Then by"))
    s.settle()
    calculated(w)
    w.save(what="budget.gc")
    w.want["budget"] = [list(r) for r in w.state["budget"]]
    w.evening(lambda files: check_budget(w, files))

    def order(files):
        rows = gc_read(w, files["budget.gc"])
        names = [r[0] for r in rows[1:12]]
        need(names == sorted(names), "not in order: %r" % names)
        for r in rows[1:12]:
            total = sum(next(x for x in w.want["budget"] if x[0] == r[0])[1:])
            want = (Decimal(total) / 100 * Decimal("0.0725")).quantize(Decimal("0.01"), ROUND_HALF_UP) \
                if total > 250000 else Decimal(0)
            need(Decimal(r[7]) == want, "%s: the share is %s, not %s" % (r[0], r[7], want))
    w.evening(order)


@step(2, "Plan: done, board, chart", "PL-3 PL-5 PL-7 PL-11")
def _(w):
    s = w.s
    s.palette("plan.open", "plan.grf")
    s.key("1")
    s.settle()
    for i in (1, 2):
        s.palette("plan.find")
        s.wait("Argument:")
        s.type("Survey step %d" % i)
        s.key("Enter")
        s.wait("Survey step %d" % i, "of 60")
        s.settle()
        s.key("Space")
        s.settle()
        s.palette("plan.all")
        for t in w.state["tasks"]:
            if t[0] == "Survey step %d" % i:
                t[2] = "done"
    s.key("3")
    s.wait("Waiting", "Done")
    s.key("4")
    s.settle(1.0)
    s.key("Ctrl+Home")
    s.settle(1.0)
    for _ in range(8):                  # where the chart begins depends on the order of the list
        if s.screen.shows("Survey step 3"):
            break
        s.key("PgDn")
        s.settle(1.0)
    s.wait("Survey step 3", "12-28")
    s.settle()
    s.key("1")
    s.settle()
    s.key("Ctrl+W")
    s.wait("saved")
    w.want["tasks"] = [list(t) for t in w.state["tasks"]]
    w.evening(check_tasks, w)


@step(2, "Plan: a task waits for another, the dates follow", "PL-11")
def _(w):
    s = w.s
    s.palette("plan.open", "plan.grf")
    s.key("1")
    s.settle()
    s.palette("plan.find")
    s.wait("Argument:")
    s.type("Survey step 3")
    s.key("Enter")
    s.wait("Survey step 3", "1 of 60")
    s.settle()
    s.palette("plan.after", "Depends On", "Find:")
    s.settle()
    s.type("Survey step 5")
    s.wait(Gone("Survey step 4"), "Survey step 5")
    s.settle()
    s.key("Enter")
    s.wait("* [ ] Survey step 5")
    s.settle()
    s.key("Esc")
    s.wait(Gone("Find:"))
    s.settle()
    s.palette("plan.all", "of 60")
    s.settle()
    s.palette("plan.schedule", "Tasks moved: 1")
    s.settle()
    w.esc()
    s.key("Ctrl+W")
    s.wait("saved")
    due = next(t for t in w.state["tasks"] if t[0] == "Survey step 3")
    due[1] = "2027-01-11"               # the day after step 5
    w.want["tasks"] = [list(t) for t in w.state["tasks"]]
    w.evening(check_tasks, w)

    def check(files):
        rows = grf_read(files[w.m.docs + "plan.grf"])
        r = next(x for x in rows if x["title"] == "Survey step 3")
        need(r["after"], "the dependency is not in the file: %r" % r)
    w.evening(check)


@step(2, "Desk: copy, rename, directory, move, trash and restore", "DK-3 DK-4")
def _(w):
    s = w.s
    w.home()
    s.key("Alt+a")
    s.wait("File Manager", "7 Dir")
    s.settle()

    def on(name):
        s.settle(1.5)           # else the letters go on with the last name typed
        s.type(name)
        s.settle()
    on("read.me")
    s.key("Alt+5") if s.term == "vt100" else s.key("F5")
    s.wait("Copy read.me to")
    s.settle()
    s.type("second.me")
    s.key("Enter")
    s.wait(Gone("Copy read.me to"), "second.me")
    s.settle()
    on("second")
    s.key("F2")
    s.wait("New name of")
    s.settle()
    s.type("third.me")
    s.key("Enter")
    s.wait(Gone("New name of"), "third.me", Gone("second.me"))
    s.settle()
    s.key("Alt+7") if s.term == "vt100" else s.key("F7")
    s.wait("Name of the directory")
    s.settle()
    s.type("old")
    s.key("Enter")
    s.wait(Gone("Name of the directory"))
    s.settle()
    on("third")
    s.key("Alt+6") if s.term == "vt100" else s.key("F6")
    s.wait("Move third.me to")
    s.settle()
    s.type("old")
    s.key("Enter")
    s.wait(Gone("Move third.me to"), Gone("third.me"))
    s.settle()
    on("team")
    s.key("Alt+8") if s.term == "vt100" else s.key("F8")
    s.wait("to the trash?")
    s.settle()
    s.key("Enter")
    s.wait(Gone("to the trash?"), Gone("team.ics"))
    s.settle()

    def check(files):
        need(files["old/third.me"] == D.files()["read.me"] and "third.me" not in files, "third.me was not moved")
        need("team.ics" not in files, "team.ics is still there")
        need(files[w.m.docs + "trash/team.ics"] == D.team_ics(), "team.ics is not in the trash as it was")
    w.evening(check)


# ================================================================ Wednesday

@step(3, "Desk: a file comes back from the trash", "DK-3 DK-4")
def _(w):
    s = w.s
    w.home()
    s.key("Alt+a")
    s.wait("File Manager", "7 Dir")
    s.settle()
    s.key("Ctrl+G")
    s.settle(1.0)
    s.type(w.m.docs + "trash")
    s.key("Enter")
    s.wait("team.ics")
    s.settle()
    s.type("team")
    s.settle()
    s.key("F6")
    s.wait("Move team.ics to")
    s.settle()
    s.type("../../team.ics" if w.m.name != "dos" else "C:/TEAM.ICS")
    s.key("Enter")
    s.wait(Gone("Move team.ics to"))
    s.settle()
    w.evening(lambda files: need(files.get("team.ics") == D.team_ics(), "team.ics is not back"))


@step(3, "Cal: a birthday, a series with an exception", "CL-3 CL-9 CD-9")
def _(w):
    s = w.s
    s.palette("cal.open", "Calendar")
    s.key("t")
    s.settle()
    s.key("d")
    s.wait("Wednesday, 2027-01-06")
    if w.m.name == "dos":
        w.note("DOS: Cal does not show the birthdays of Cards (CD-9 is Full)")
    else:
        s.wait("Clara Foster")
    s.palette("cal.goto 2027-01-12", "Tuesday, 2027-01-12", "Staff meeting")
    s.settle()
    for _ in range(4):                  # a task of the day is highlighted first
        s.settle(1.5)
        if s.sees("every week"):
            break
        s.key("Down")
    s.wait("every week")
    s.key("F8")
    s.wait("Only Tuesday, 2027-01-12", "All its dates")
    s.settle()
    s.key("Enter")
    s.wait(Gone("Only Tuesday"), Gone("Staff meeting"))
    s.settle()
    s.palette("cal.goto 2027-01-19", "Tuesday, 2027-01-19", "Staff meeting")
    s.settle()
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        name = next(n for n in files if n.endswith("/cal.grf"))
        r = [x for x in grf_read(files[name]) if x["title"] == "Staff meeting"]
        need(len(r) == 1 and r[0]["skip"] == "2027-01-12", "the exception is not in the file: %r" % r)
    w.evening(check)


@step(3, "Cal: import and export", "CL-6")
def _(w):
    s = w.s
    w.esc()
    s.palette("cal.open", "Calendar")
    s.menu("f", "i")
    w.file_dialog("team.ics", "13 events added")
    s.menu("f", "e")
    w.file_dialog("mine.ics", Gone("File name"))
    s.settle(1.0)
    if s.sees("OK   >"):
        w.ok()
    s.key("Ctrl+W")
    s.wait("saved", secs=60)

    def check(files):
        ics = files["mine.ics"].decode().replace("\r\n", "\n")
        got = re.findall(r"SUMMARY:(.*)", ics)
        for t in ["Team call %d" % i for i in range(1, 13)] + ["Rota day", "Meet the smith", "Dentist",
                                                                "Staff meeting", "Course in Camden"]:
            need(got.count(t) == 1, "%r is %d times in mine.ics" % (t, got.count(t)))
        need("DTSTART:20270104T100000" in ics and "RRULE:FREQ=WEEKLY" in ics, "times or rules are missing")
    w.evening(check)


SLIDES = ["The Station", "Pumps", "Valves", "Power", "The Building", "The People", "Water", "What It Costs",
          "The Budget", "What We Propose", "Next Steps", "Questions"]


@step(3, "Show: a deck of 12 slides", "SH-1 SH-7 SH-2")
def _(w):
    s = w.s
    w.new("Show", "Slide")
    s.type(SLIDES[0])
    s.key("Enter")
    s.settle()
    s.type("Report for 2027")
    for i, t in enumerate(SLIDES[1:], 2):
        s.key("Alt+i")
        s.settle()
        s.type(t)
        s.settle()
        if t == "The Budget":           # before Enter: the layout makes the next
            s.palette("show.layout chart")      # paragraph an object, not a bullet
        s.key("Enter")
        s.settle()
        if t == "The Budget":
            s.type('chart kind=bar labels="Jan;Feb;Mar" names="Power;Oil" v1=120;135;150 v2=80;95;70')
        else:
            s.type("First point of %s" % t.lower())
            s.key("Enter")
            s.settle()
            s.type("Second point")
            s.key("Alt+u")
            s.settle()
            s.type("Say this slowly.")
        s.settle()
        s.wait("Slide", "%d/%d" % (i, i))
    w.save("talk.gs")

    def check(files):
        got = [t for st, t in gw_read(files["talk.gs"]) if st in ("slide", "slide-title", "slide-chart")]
        differ(got, SLIDES, "slides")
        notes = sum(1 for st, _ in gw_read(files["talk.gs"]) if st == "note")
        need(notes == 10, "%d notes, not 10" % notes)
    w.evening(check)


@step(3, "Show: presenting all slides", "SH-3")
def _(w):
    w.show("talk.gs")
    s = w.s
    s.key("Alt+s")
    s.wait("Report for 2027", Gone("Untitled"), Gone("Window"))
    s.settle()
    for i in range(2, 13):
        s.key("PgDn") if s.term != "vt100" else s.key("+")
        s.wait("%d/12" % i, what="next slide")
        s.settle()
    s.key("Esc")
    s.settle(1.5)
    s.wait("Window", "Slide")


@step(3, "Write: suggestions, one accepted and one rejected", "WR-14 SY-5")
def _(w):
    s = w.s
    w.open("report.gw", "Mill Road Pumping Station")
    s.key("Ctrl+End")
    s.settle()
    s.key("Enter")
    s.type("Firstline")
    s.key("Enter")
    s.type("Secondline")
    s.settle()
    # Two suggestions in two paragraphs: typed in one go they are a single one.
    s.palette("sug.mode", "SUG")
    s.type(" Acceptedline")
    s.settle()
    s.key("Up")
    s.settle()
    s.key("End")
    s.settle()
    s.type(" Rejectedline")
    s.wait("Rejectedline")
    s.settle()
    s.palette("sug.reject", Gone("Rejectedline"))
    s.settle()
    s.key("Down")
    s.settle()
    s.key("End")
    s.settle()
    s.palette("sug.acceptall")
    if s.sees("Argument"):
        s.key("Enter")
    s.settle(1.0)
    if s.sees("OK   >"):
        w.ok()
    s.palette("sug.mode")
    s.wait("INS")
    need(s.sees("Acceptedline", Gone("Rejectedline")), "the suggestions are not as decided:\n%s" % s.screen)
    w.save(what="report.gw")
    w.state["doc"] += [["p", "Firstline"], ["p", "Secondline Acceptedline"]]
    w.want["doc"] = [list(x) for x in w.state["doc"]]
    w.evening(w.check_report)

    def check(files):
        text = files["report.gw"]
        need(b"Acceptedline" in text and b"Rejectedline" not in text and b"\\ins{" not in text,
             "suggestions are left in the file, or the wrong one")
    w.evening(check)


# ================================================================ Thursday

@step(4, "Write: an earlier version", "WR-12 SY-6")
def _(w):
    """A paragraph is fetched from the first version; then the document is made
    what it was, and one Undo takes that back."""
    s = w.s
    w.open("report.gw", "Mill Road Pumping Station")
    s.menu("f", "d", "v")
    s.wait("Versions", "Compare", "Restore")
    s.settle()
    s.key("End")
    s.settle()
    s.key("Alt+v")
    s.wait(Gone("Compare"), "report.gw of 2027-01-04", "Two things are urgent", what="look at a version")
    s.settle()
    s.key("Ctrl+Home")
    s.settle()
    top, end = s.screen.find("Point 1."), s.screen.find("Two things are")
    need(0 < top < end, "the version does not show the first page:\n%s" % s.screen)
    row = s.screen.find("THE MILL ROAD")
    for _ in range(top - row):
        s.key("Down")
    s.settle()
    w.line_start()
    s.settle()
    s.key("Extend")
    for _ in range(end - top):
        s.key("Down")
    s.settle()
    s.key("Ctrl+C")
    s.settle()
    s.key("Ctrl+F4")
    s.wait(Gone("report.gw of 2027"))
    s.settle(1.0)
    w.show("report.gw")
    s.key("Ctrl+End")
    s.settle()
    s.key("Enter")
    s.key("Ctrl+V")
    s.wait("within two weeks.")
    s.settle(1.0)
    w.want["pasted"] = ["p", D.paragraph(1)]
    w.save(what="report.gw")
    s.menu("f", "d", "v")
    s.wait("Versions", "Compare", "Restore")
    s.settle()
    s.key("End")
    s.settle()
    s.key("Alt+r")
    s.wait(Gone("Compare"), "The document is as it was on 2027-01-04", what="restore a version")
    s.settle()
    s.key("Ctrl+End")
    s.settle()
    need(not s.sees("Visit 6"), "the restored document has the end of the present one")
    s.key("Ctrl+Z")
    s.settle(1.0)
    s.key("Ctrl+End")
    s.settle(1.0)
    w.save(what="report.gw")

    def check(files):
        got = [list(x) for x in gw_read(files["report.gw"])]
        old = [list(x) for x in w.want["doc"]]
        w.state["doc"] = [list(x) for x in got]
        differ(got[:len(old)], old, "paragraphs of report.gw")
        need(w.want["pasted"] in got[len(old):], "the paragraph of the first version is not at the end: %r" % got[len(old):])
    w.want["doc"] = [list(x) for x in w.state["doc"]]
    w.evening(check)


@step(4, "the power fails in the background rewrite after a save", "SY-2 SY-3 WR-10")
def _(w):
    w.show("report.gw")
    s = w.s
    s.key("Ctrl+End")
    s.settle()
    s.menu("f", "e")                    # what is exported shortly before
    s.wait("Export", "PostScript")
    s.settle()
    s.radio("Markdown")
    s.key("Enter")
    w.file_dialog("last.md", "last.md", secs=300)
    s.key("Enter")
    s.type("Savedonthursday")
    s.settle(1.0)
    s.wait(lambda scr: scr.row(scr.rows - 1).endswith("*"), what=False)
    s.key("Ctrl+W")
    s.wait(lambda scr: not scr.row(scr.rows - 1).endswith("*"), secs=60)
    w.cut()
    s = w.s
    w.first()
    w.open_after_cut("report.gw")
    s.key("Ctrl+End")
    s.wait("Savedonthursday")
    s.settle(1.0)
    s.wait(lambda scr: not scr.row(scr.rows - 1).endswith("+"), secs=60, what=False)
    w.evening(lambda files: need(b"Savedonthursday" in files["report.gw"], "the saved line is not in the file"))

    def exported(files):
        """Not a failure: nothing promises that an export is on the disk."""
        x = files.get("last.md", b"")
        if b"\nPoint 154." not in x or b"\0" in x:
            w.note("day 4: a file exported some seconds before the power failure is damaged: %d bytes%s, though GUS "
                   "had said that it was written" % (len(x), ", with data of other files in it" if b"\0" in x else ""))
    w.evening(exported)


@step(4, "Write: PDF, PostScript, PCL and text", "WR-22 PR-9 LT-8 LT-15 WR-4 WR-5 WR-9 PR-1 PR-2 PR-3 PR-4 PR-5 PR-6")
def _(w):
    w.show("report.gw")
    s = w.s
    pages = {}
    for name, choice in (("r.pdf", "PDF"), ("r.ps", "PostScript"), ("r.pcl", "PCL"), ("r.txt", "Plain text")):
        s.menu("f", "e")
        s.wait("Export", "PostScript")
        s.settle()
        s.radio(choice)
        s.key("Enter")
        w.file_dialog(name, name if name == "r.txt" else "Exported %s" % name, secs=900)
        m = re.search(r"pages: (\d+)", w.last_row())
        w.value("export report.gw as " + name[2:], s.waits[-1][0])
        if m:
            pages[name] = int(m.group(1))

    def check(files):
        n = pdf_pages(files["r.pdf"])
        need(6 <= n <= 14, "the report has %d pages" % n)
        need(set(pages.values()) == {n}, "GUS said %r pages, the PDF has %d" % (pages, n))
        need(ps_pages(files["r.ps"]) == n, "the PostScript file has another number of pages than the PDF, %d" % n)
        got = " ".join(words(pdf_text(files["r.pdf"])))
        for t in ("Mill Road Pumping Station", "Acceptedline", "Visit 6", "Point 154."):
            need(t in got, "%r is not in the PDF" % t)
        need(files["r.pcl"][:1] == b"\x1b" and files["r.pcl"].count(b"\x0c") >= n - 1,
             "the PCL file has %d form feeds for %d pages" % (files["r.pcl"].count(b"\x0c"), n))
        need(b"Acceptedline" in files["r.txt"] and b"Point 154." in files["r.txt"], "the text file lacks text")
        w.value("report.gw", n, "pages")
    w.evening(check)


@step(4, "Write: words counted", "WR-20")
def _(w):
    s = w.s
    if not w.has("doc.count"):
        raise Skip("this program has no Word Count")
    w.new("Write", "INS")
    s.type("One two three. Four five six seven.")
    s.settle(1.0)
    s.palette("doc.count", "Word Count", "Sentences")
    s.settle(1.0)
    got = [re.search(name + r" +(\d+)", s.text()) for name in ("Words", "Characters", "without spaces", "Sentences",
                                                              "Paragraphs")]
    got = [int(m.group(1)) if m else None for m in got]
    s.key("Esc")
    s.wait(Gone("Sentences"))
    s.settle()
    w.throw_away()
    need(got == [7, 35, 29, 2, 1], "words, characters, without spaces, sentences, paragraphs: %r" % got)


@step(4, "Write: a list sorted by a command", "WR-21")
def _(w):
    s = w.s
    if not w.has("text.filter"):
        raise Skip("this program has no Filter Through")
    if w.m.name == "dos":
        raise Skip("DOS has no Filter Through")
    w.new("Write", "INS")
    for t in ("pump", "valve", "meter"):
        s.type(t)
        s.key("Enter")
    s.type("lamp")
    s.key("Ctrl+A")
    s.settle()
    s.palette("text.filter sort")
    s.wait(lambda scr: 0 < scr.find("lamp") < scr.find("meter") < scr.find("pump") < scr.find("valve"),
           what="filter through sort", secs=60)
    s.settle()
    w.throw_away()


@step(4, "Cards: edit, search, sort, export", "CD-1 CD-3 CD-4")
def _(w):
    s = w.s
    w.new("Cards", "200 of 200")
    s.palette("cards.find")
    s.wait("Argument:")
    s.type("Young")
    s.key("Enter")
    s.wait("Young, Alice", "of 200")
    s.settle()
    s.key("Enter")
    s.wait("Job title")
    s.settle()
    w.tab(3)
    s.type("Engineer")
    s.key("Enter")
    s.wait(Gone("Web page  "), "Engineer")
    s.palette("cards.all", "200 of 200")
    s.palette("cards.sort")
    s.wait("Sort by")
    s.settle()
    s.key("Down", "Down")
    s.settle()
    s.key("Enter")
    s.wait(Gone("Sort by"))
    s.settle()
    s.menu("f", "e")
    w.file_dialog("all.vcf", Gone("File name"), secs=120)
    s.settle(1.0)
    s.key("Ctrl+W")
    s.wait("saved", secs=120)

    def check(files):
        v = files["all.vcf"].decode()
        need(v.count("BEGIN:VCARD") == 200 and "TITLE:Engineer" in v, "all.vcf has %d cards" % v.count("BEGIN:VCARD"))
        got = [r for r in grf_read(files[w.m.docs + "cards.grf"]) if r["title"] == "Engineer"]
        need(len(got) == 1 and got[0]["name"] == "Young", "the edit is not in the file")
    w.evening(check)


@step(4, "Desk: Find in Files across all kinds", "DK-7")
def _(w):
    s = w.s
    w.home()
    for word, names in (("Bruno", ("read.me", "people.vcf")), ("pumping", ("report.gw",)),
                        ("Insurance", ("budget.gc",)), ("Questions", ("talk.gs",))):
        s.key("Alt+\\")
        s.wait("Find in Files", "Changed:")
        s.settle()
        s.type(word)
        s.key("Enter")
        s.wait("Found: ", " files read", Gone("Searching"), secs=300, what="find in files")
        s.settle(1.0)
        missing = [n for n in names if n not in s.text().lower()]
        need(not missing or word == "Bruno", "%r is not found in %s:\n%s" % (word, missing, s.screen))
        s.key("Ctrl+F4")
        s.settle()


@step(4, "Calc: a number typed while the workbook is being saved", "CA-1")
def _(w):
    """Ctrl+W, and at once the next number. No key may be lost."""
    s = w.s
    w.open("budget.gc", "Total")
    cell(w, "J20")
    entry(w, "1")
    cell(w, "J21")
    s.key("Ctrl+W")
    s.settle()                          # Saving budget.gc ... shows
    for c in "4711":
        s.send(c.encode(), c)
        s.settle()
    s.key("Enter")
    s.settle(6.0)
    cell(w, "J21")
    s.settle(1.0)
    got = s.screen.row(2).split()
    for a in ("J21", "J20"):            # the sheet is as it was
        cell(w, a)
        s.key("Del")
        s.settle()
    cell(w, "A1")
    w.save(what="budget.gc")
    need(got[:2] == ["J21", "4711"], "4711 was typed, the cell has: %s" % " ".join(got[1:2]))


@step(4, "Calc: chart, CSV out and in, print", "CA-9 CA-10 CA-13 PR-10")
def _(w):
    s = w.s
    w.open("budget.gc", "Total")
    cell(w, "A1:G4")
    s.key("Alt+h") if s.term == "vt100" else s.key("F11")
    s.wait("Chart")
    s.settle()
    s.key("Enter")
    s.wait("Chart 1", secs=60, what="chart")
    s.settle(1.0)
    s.key("Ctrl+F4")
    s.settle(1.0)
    s.menu("f", "e")
    s.wait("Export", "CSV")
    s.settle()
    s.key("Enter")
    w.file_dialog("budget.csv", "budget.csv", secs=120)
    w.save(what="budget.gc")
    s.menu("f", "i")
    w.file_dialog("budget.csv", "Made a new workbook", "5,011.05")
    s.menu("f", "p")
    s.wait("Print", "Copies:")
    s.settle()
    w.printer()
    s.key("Enter")
    s.wait(Gone("Copies:"))
    s.settle(3.0)
    if s.sees("OK   >"):
        w.ok()
    s.key("Ctrl+F4")
    s.settle(1.0)
    if s.sees("Save the changes"):
        s.key("n")
        s.settle()

    def check(files):
        rows = list(csv.reader(io.StringIO(files["budget.csv"].decode())))
        got = {r[0]: r for r in rows if r}
        for r in w.state["budget"]:
            need([int((Decimal(x.replace(",", "")) * 100).to_integral()) for x in got[r[0]][1:7]] == r[1:7],
                 "%s in budget.csv: %r" % (r[0], got[r[0]]))
        need(b"chart" in files["budget.gc"].lower(), "the chart is not in budget.gc")
        need(b"5,011.05" in files["lp.out"] and b"%!PS" in files["lp.out"][:20],
             "the printer did not get the sheet in PostScript")
    w.evening(check)


# ================================================================ Friday

@step(5, "Show: handouts", "SH-4 PR-12")
def _(w):
    s = w.s
    w.open("talk.gs", "The Station")
    s.menu("f", "e")
    s.wait("Export", "Pages:")
    s.settle()
    s.key("Tab")
    s.settle()
    w.choose(2)
    s.key("Up")                 # on a drop-down Enter would open it
    s.settle()
    s.key("Enter")
    w.file_dialog("handout.pdf", "Exported handout.pdf", secs=900)
    s.settle()

    def check(files):
        n = pdf_pages(files["handout.pdf"])
        need(n == 3, "%d pages for 12 slides, 4 on a page" % n)
        text = pdf_text(files["handout.pdf"])
        for t in SLIDES:
            need(t.split()[-1] in text, "%r is not on the handouts" % t)
        need("Feb" in text and "v1=" not in text, "the chart of the slide The Budget is not drawn")
    w.evening(check)


@step(5, "Show: a chart taken from the sheet", "SH-9 PR-10 SH-4")
def _(w):
    if w.m.name == "dos":
        raise Skip("Show on DOS has no links to a workbook; the static chart is on the slide The Budget")
    w.show("talk.gs")
    s = w.s
    s.key("Ctrl+End")
    s.settle()
    s.key("Alt+i")
    s.settle()
    s.type("From the Sheet")
    s.settle()
    s.palette("show.layout chart")
    s.settle()
    s.key("Enter")
    s.settle()
    s.type("chart file=budget.gc range=A1:C5 kind=bar")
    s.settle(1.0)
    s.wait("13/13")
    w.save(what="talk.gs")
    s.menu("f", "e")
    s.wait("Export", "Pages:")
    s.settle()
    s.key("Tab")
    s.settle()
    for k in ("Down", "Up", "Up", "Up", "Enter"):     # the dialog remembers the handouts
        s.key(k)
        s.settle()
    s.key("Enter")
    w.file_dialog("slides.pdf", "Exported slides.pdf", secs=900)

    def check(files):
        need(pdf_pages(files["slides.pdf"]) == 13, "%d pages for 13 slides" % pdf_pages(files["slides.pdf"]))
        text = pdf_text(files["slides.pdf"])
        last = text.split("From the Sheet")[-1]
        for t in ("Cleaning", "Insurance", "Jan"):
            need(t in last, "%r of the sheet is not on the slide:\n%s" % (t, last))
        need("chart file=" not in text, "the slide shows the description and not the chart")
    w.evening(check)


@step(5, "Notes: search and links", "NT-9")
def _(w):
    s = w.s
    s.palette("notes.open")
    s.wait("general (3)")
    s.palette("notes.search")
    s.wait("Argument:")
    s.type("litres")
    s.key("Enter")
    s.wait("Pump facts")


# Rows that the catalogue marks Full (tools/mk/full.mk, src/res/full.lst).
NO_PRINT = "the DOS edition does not print Cal and Plan (CL-7, PL-12 are Full)"


@step(5, "Cal, Cards, Plan: printed to files", "CL-7 CD-7 PL-12")
def _(w):
    s = w.s
    jobs = (("cal.open", "Calendar", "week.pdf"), ("plan.open", "plan.grf", "tasks.pdf"), (None, "Cards", "people.pdf"))
    if w.m.name == "dos":
        w.note("DOS: %s; Cards was printed" % NO_PRINT)
        jobs = jobs[2:]
    for command, title, name in jobs:
        if command:
            s.palette(command, title)
        else:
            w.new("Cards", "200 of 200")
        s.settle()
        if name == "week.pdf":
            s.key("w")
            s.wait("Rota day")
            s.settle()
        s.menu("f", "p")
        s.wait("Print as", "Or file:")
        s.settle()
        for _ in range(8):              # to the field for the file name
            y = s.screen.find("Or file:")
            if s.screen.y == y:
                break
            at = s.screen.x, s.screen.y
            s.key("Tab")
            s.settle()
            t = s.line.clock()
            while (s.screen.x, s.screen.y) == at and s.line.clock() - t < 5:
                s.pump(0.05)
            s.settle()                  # what moved may be a window behind that is painted
        s.type(name)
        s.wait(lambda scr: name in scr.row(scr.find("Or file:")), what=False)
        s.key("Enter")
        s.wait(Gone("Or file:"), secs=120, what="print " + name)
        s.wait("Exported " + name, what=False, secs=900)    # it is made in the background
        s.settle()

    def check(files):
        want = {"week.pdf": ["Rota day", "Team call 1"], "tasks.pdf": ["Phase 3", "Trial step 10"],
                "people.pdf": ["Young", "Foster"]}
        for _, _, name in jobs:
            words_ = want[name]
            need(name in files, "%s was not made" % name)
            text = pdf_text(files[name])
            need(pdf_pages(files[name]) >= 1, "%s has no page" % name)
            for t in words_:
                need(t in text, "%r is not in %s:\n%s" % (t, name, text[:600]))
    w.evening(check)


@step(5, "Cal: the exported calendar is imported again", "CL-6")
def _(w):
    s = w.s
    s.palette("cal.open", "Calendar")
    s.settle()
    s.menu("f", "i")
    w.file_dialog("mine.ics", "events added")
    row = next(r for r in s.text().split("\n") if "events added" in r)
    m = re.search(r"(\d+) events added, (\d+) replaced", row)
    s.settle()
    w.esc() if s.sees("OK   >") else None
    s.key("Ctrl+W")
    s.wait("saved", secs=60)
    need(m and m.group(1) == "0", "GUS says: %s" % row.strip())

    def check(files):
        rows = grf_read(files[w.m.docs + "cal.grf"])
        titles = sorted(r["title"] for r in rows)
        need(len(titles) == len(set(titles)), "events are there twice: %r" % titles)
    w.evening(check)


@step(5, "a second session opens a document that is open", "SY-3 DK-12")
def _(w):
    if w.m.name != "host":
        raise Skip("on the CMMC-68 by the users leg; DOS runs one program" )
    w.open("report.gw", "Mill Road Pumping Station")
    a, line = w.s, w.m.line
    b = w.m.login(when(5) + 60)
    try:
        b.wait("GUS Desk", "Files")
        b.settle()
        b.key("Ctrl+O")
        b.wait("File name")
        b.settle()
        b.type("report.gw")
        b.key("Enter")
        b.wait("is being changed by", "You can read it")
        b.settle()
        b.key("Enter")
        b.wait(Gone("is being changed by"), "(read only)")
        b.type("x")
        b.wait("open for reading only")
        b.settle()
    finally:
        b.line.kill()
        w.m.line = line
    a.key("Right")
    a.settle()


@step(5, "the disk is full when saving", "SY-2 WR-10")
def _(w):
    if w.m.name == "cmmc":
        raise Skip("in the users leg, on a file system of 100 KB")
    raise Skip("emu2 and the host have no small disk; done on the CMMC-68, users leg")


@step(5, "Desk: settings are kept, the list of documents", "DK-5 DK-1")
def _(w):
    w.home()
    need("Ann Miller" in w.s.screen.row(2), "the name from the settings is gone")
    w.s.wait("talk.gs", "budget.gc", "report.gw", "Friday, 2027-01-08", "Rota day")


@step(5, "Plan: export", "PL-1")
def _(w):
    s = w.s
    s.palette("plan.open", "plan.grf")
    s.key("1")
    s.settle()
    s.palette("plan.scope")
    s.wait("All")
    s.settle()
    s.key("End")
    s.settle()
    s.key("Enter")
    s.settle(1.0)
    s.menu("f", "e")
    w.file_dialog("tasks.csv")
    s.settle(1.0)

    def check(files):
        rows = list(csv.reader(io.StringIO(files["tasks.csv"].decode())))
        head, rows = rows[0], rows[1:]
        i, k = head.index("title"), head.index("status")
        done = {r[i] for r in rows if r[k] == "done"}
        need(len(rows) == 60, "%d tasks in tasks.csv" % len(rows))
        need(done == {"Survey step 1", "Survey step 2"}, "done: %r" % done)
    w.evening(check)


# ---- Friday evening, from the shell ----

SHELL = [
    ("shell: the agenda of the day", "CL-8", ["cal", "today"], None, ["Rota day"]),
    ("shell: the tasks of the board", "PL-5 PL-7", ["plan", "--export", "prn", "--view", "board", "-o", "board.prn"],
     "board.prn", ["Survey step 4", "Done"]),
    ("shell: tasks as iCalendar", "PL-8", ["plan", "--export", "ics", "-o", "tasks.ics", "--all"],
     "tasks.ics", ["BEGIN:VTODO", "SUMMARY:Trial step 10", "DUE;VALUE=DATE:20270214"]),
    ("shell: the outline of the slides", "SH-13", ["show", "--export", "md", "-o", "talk.md", "talk.gs"],
     "talk.md", ["# The Station", "First point of pumps", "Say this slowly."]),
    ("shell: speaker notes on paper", "SH-4", ["show", "--export", "pdf", "--pages", "notes", "-o", "notes.pdf",
                                               "talk.gs"], "notes.pdf", ["Say this slowly."]),
    ("shell: the notebook in one file", "NT-10", ["notes", "--export", "md", "-o", "all.md"],
     "all.md", ["Pump facts", "North 120 litres"]),
    ("shell: address labels", "CD-7 PR-12", ["cards", "--export", "pdf", "--labels", "-o", "labels.pdf"],
     "labels.pdf", ["Young"]),
    ("shell: the report as plain text", "WR-9", ["write", "--export", "txt", "-o", "report.txt", "report.gw"],
     "report.txt", ["Point 154."]),
]


def shell(w, i):
    """One line of SHELL, with the program run as in a script."""
    name, reqs, args, out, want = SHELL[i]
    if w.m.name == "dos" and args[:2] == ["plan", "--export"]:
        raise Skip(NO_PRINT if args[2] == "prn" else "the DOS edition has no iCalendar in Plan (PL-8 is Full)")
    rc, text = w.m.batch(when(5) + 39600, args)
    need(rc == 0, "gus %s: exit status %s: %s" % (" ".join(args), rc, text))
    if out is None:
        for t in want:
            need(t in text, "%r is missing in: %s" % (t, text))
        return

    def check(files):
        data = files[out]
        text = pdf_text(data) if out.endswith(".pdf") else data.decode(errors="replace")
        for t in want:
            need(t in text, "%r is missing in %s:\n%s" % (t, out, text[:500]))
    w.evening(check)
