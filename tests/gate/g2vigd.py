"""g2vigd.py -- vignettes 9 and 10 of gate G2: a project in Plan, the notebook."""
from g2vig import *

# ================================================================ 9

V9 = Vignette(9, "A fence is built: a project in Plan", lambda build, target: dict(settings(target), **{
    "offer.gw": gus(build, ["write", "--import", "md", "--export", "gw"], b"# Offer\n\nOak posts, 12 each.\n")}))


def quick(w, text, key="F7", title="New Task"):
    """A new task in one line."""
    s = w.s
    s.key(key)
    s.wait(title, "Task:", "In the same line:", "Cancel")
    s.settle()
    s.type(text)
    s.wait(text[-20:], what=False)
    s.settle()
    s.key("Enter")
    s.wait(Gone("In the same line:"), text.split(" /")[0])
    s.settle()


def plan(w, view="1"):
    s = w.s
    s.palette("plan.open", "plan.grf")
    s.key(view)
    s.settle()


def task(w, title, *want):
    """Shows the task alone: the letters of its title are typed, as the help says."""
    s = w.s
    s.palette("plan.all")
    s.palette("plan.find")
    s.wait("Argument:")
    s.type(title)
    s.key("Enter")
    s.wait(Gone("Argument:"), title, "1 of", *want)
    s.settle(1.0)


def tasks(w, files):
    return {r["title"]: r for r in grf_read(files[w.m.docs + "plan.grf"])}


def choice(w, label, value):
    """A field of the form with a choice: its letter goes through what begins so."""
    s = w.s
    for _ in range(16):
        if label in s.screen.row(s.screen.y):
            break
        w.tab()
    for _ in range(5):
        if re.search(label + " +" + value, s.screen.row(s.screen.y)):
            return
        s.type(value[0])
        s.settle()
    raise Bad("%s cannot be %s:\n%s" % (label, value, s.screen))


def keep(w):
    w.s.key("Ctrl+W")
    w.s.wait(lambda scr: scr.row(scr.rows - 1).endswith(" saved"), secs=120, what="save plan.grf")
    w.s.settle()


@V9.step("what is to be done, each in one line", "PL-1 PL-2")
def _(w):
    s = w.s
    w.new("Plan", "0 of 0")
    s.key("2")
    s.settle()
    for t in ("Buy stamps /today @Home #buy", "Order the wood /today @Fence #buy !high",
              "Dig the holes /+2 @Fence #work", "Set the posts /+3 @Fence #work",
              "Paint the fence /2027-01-18 @Fence #work #buy"):
        quick(w, t)
    quick(w, "Brushes /2027-01-15 #buy", "Ctrl+U", "New Subtask")
    keep(w)

    def check(files):
        got = tasks(w, files)
        r = got["Order the wood"]
        need((r["due"], r["list"], r["tags"], r["prio"]) == ("2027-01-04", "Fence", "buy", "high"), "%r" % r)
        need(got["Brushes"]["level"] == "1" and got["Paint the fence"]["tags"].split(",") == ["work", "buy"], "%r" % got)
    w.evening(check)


@V9.step("two reminders: one while GUS is closed, one while writing", "PL-4 DK-10")
def _(w):
    s = w.s
    plan(w)
    for title, at in (("Order the wood", "2027-01-04 8:10"), ("Buy stamps", "2027-01-04 8:30")):
        task(w, title)
        s.key("Enter")
        s.wait("Remind at", "Repeats")
        s.settle()
        w.form("Remind at", at)
        s.key("Enter")
        s.wait(Gone("Cancel >"), title)
        s.settle()
    s.palette("plan.all")
    keep(w)
    w.later_on(29 * 60 + 30, ready=False)       # 8:29:30
    s = w.s
    s.wait("GUS Desk", what=False, secs=120)
    s.wait("Reminder: Order the wood", what=False, secs=60)
    s.settle()
    w.new("Write", "INS")
    s.type("Dear neighbour, we build a fence")
    s.wait(lambda scr: "Reminder: Buy" in scr.row(scr.rows - 1), what=False, secs=120)
    late = w.now() - (when(1) + 1800)       # the CMMC-68 has its time some seconds before GUS starts
    need(-20 < late < 60, "the reminder came %d s after 8:30" % late)
    s.type(" next week.")
    s.wait("fence next week.")
    s.palette("desk.notices")
    s.wait("Notifications", "Order the wood", "Buy stamps")
    s.settle()
    w.esc()
    w.throw_away()


@V9.step("a task that comes again, until it is over", "PL-6")
def _(w):
    s = w.s
    plan(w)
    task(w, "Buy stamps")
    s.key("Enter")
    s.wait("Remind at", "Repeats")
    s.settle()
    choice(w, "Repeats", "weekly")
    w.form("Every", "2")
    w.form("Until", "2027-01-25")
    s.key("Enter")
    s.wait(Gone("Cancel >"), "weekly, every 2")
    s.settle()
    s.key("Space")
    s.wait("Done. The next one is due 2027-01-18", "01-18")
    s.palette("plan.all")
    quick(w, "Pay the rent /2027-01-31 @Home")
    task(w, "Pay the rent")
    s.key("Enter")
    s.wait("Remind at", "Repeats")
    s.settle()
    choice(w, "Repeats", "monthly")
    s.key("Enter")
    s.wait(Gone("Cancel >"), "monthly")
    s.settle()
    s.key("Space")
    s.wait("Done. The next one is due 2027-02-28")      # the 31st is the last day of the month
    s.settle()
    s.key("Space")
    s.wait("Done. The next one is due 2027-03-31")
    s.settle()
    task(w, "Buy stamps")
    s.key("Space")                      # the next one would be on February 1st
    s.wait("0 of")
    s.palette("plan.all")
    keep(w)

    def check(files):
        got = tasks(w, files)
        r = got["Buy stamps"]
        need((r["status"], r["due"], r["done"]) == ("done", "2027-01-18", "2027-01-04"), "it is not over: %r" % r)
        need(r["remind"].replace("T", " ").startswith("2027-01-18"), "the reminder did not move with it: %r" % r)
        r = got["Pay the rent"]
        need((r["status"] or "todo", r["due"], r["repeat"]) == ("todo", "2027-03-31", "monthly"), "%r" % r)
    w.evening(check)


@V9.step("the board, and only what has a tag", "PL-7 PL-5")
def _(w):
    s = w.s
    plan(w, "3")
    s.palette("plan.find")
    s.wait("Argument:")
    s.type("Order")
    s.key("Enter")
    s.wait("To do (1)", "Doing (0)")
    s.settle()
    s.palette("plan.right", "To do (0)", "Doing (1)")
    s.palette("plan.all")
    keep(w)
    s.key("F5")
    s.wait("(all)", "buy", "work")
    w.pick("Tag", "work")
    s.wait("tag work", "Dig the holes", "Set the posts", "Paint the", Gone("Order the"), Gone("Brushes"))
    s.settle(1.0)
    s.key("1")
    s.wait("3 of", Gone("Pay the rent"))
    s.settle()
    s.menu("f", "e")
    w.file_dialog("work.csv")
    s.wait("work.csv")
    s.key("F5")
    w.pick("Tag", "buy")
    s.wait("Order the wood", "Brushes", "Paint the fence", Gone("Dig the holes"))
    s.settle()
    s.key("F4")
    w.pick("List", "Home")
    s.wait("list Home", Gone("Order the wood"))
    s.palette("plan.all")
    s.wait("Dig the holes", "Pay the rent")

    def check(files):
        rows = list(csv.DictReader(io.StringIO(files["work.csv"].decode())))
        need(sorted(r["title"] for r in rows) == ["Dig the holes", "Paint the fence", "Set the posts"],
             "not what has the tag: %r" % rows)
        need(tasks(w, files)["Order the wood"]["status"] == "doing", "the card did not move")
    w.evening(check)


@V9.step("the holes take longer: chart and schedule", "PL-11")
def _(w):
    s = w.s
    plan(w)
    task(w, "Set the posts")
    s.key("Ctrl+D")
    d = w.dlg("DLG_PL_PICK")
    d.fill("ID_PL_PICK_FIND", "holes")
    s.wait(lambda scr: any("Dig the holes" in r for r in d.shown("ID_PL_PICK_LIST")), what=False)
    s.settle()
    s.key("Enter")
    s.wait("* [ ] Dig the holes")
    d.close()
    task(w, "Dig the holes")
    s.key("4")
    s.settle(1.0)
    for day in ("2027-01-07", "2027-01-08"):
        s.palette("plan.right", "Dig the holes: " + day)
    s.palette("plan.all")
    s.menu("t", "c")
    s.wait("Tasks moved: 1")
    keep(w)

    def check(files):
        got = tasks(w, files)
        need((got["Dig the holes"]["due"], got["Set the posts"]["due"]) == ("2027-01-08", "2027-01-09"), "%r" % got)
        need(got["Set the posts"]["after"] == got["Dig the holes"]["id"], "%r" % got["Set the posts"])
    w.evening(check)


@V9.step("the chart on paper", "PL-12", full="printing from Plan")
def _(w):
    s = w.s
    plan(w, "4")
    s.settle(1.0)
    s.menu("f", "p")
    d = w.dlg("DLG_PL_PRINT")
    d.radio("ID_PL_P_CHART")
    d.fill("ID_PL_P_FILE", "chart.pdf")
    d.press("IDOK")
    s.wait("Exported chart.pdf", what=False, secs=300)

    def check(files):
        need(pdf_pages(files["chart.pdf"]) >= 1, "no page")
        text = pdf_text(files["chart.pdf"])
        for t in ("Dig the holes", "Set the posts", "Paint the fence", "01-04", "01-18"):
            need(t in text, "%r is not on the chart:\n%s" % (t, text))
    w.evening(check)


@V9.step("the offer for the wood belongs to the task", "PL-9")
def _(w):
    s = w.s
    plan(w)
    task(w, "Order the wood")
    s.key("Enter")
    s.wait("Remind at", "Repeats")
    s.settle()
    w.form("Source", "offer.gw")
    s.key("Enter")
    s.wait(Gone("Cancel >"), "offer.gw")
    s.settle()
    s.menu("k", "g")
    s.wait(w.titled("offer.gw"), "Oak posts, 12 each.")
    s.settle()
    s.key("Ctrl+F4")
    s.wait(w.titled("plan.grf"))
    s.palette("plan.all")
    keep(w)


@V9.step("a note for the shop: its lines become tasks", "PL-9", full="tasks from notes, links to anything")
def _(w):
    s = w.s
    s.palette("notes.open", "general (")
    s.key("Ctrl+N")
    s.wait("Title:")
    s.settle()
    s.type("Shopping for the fence")
    s.key("Enter")
    s.wait("SHOPPING FOR THE FENCE")
    s.settle()
    for i, t in enumerate(("Screws, 200", "Wood stain")):
        if i:
            s.key("Enter")
        s.type(t)
        s.wait(t)
        s.settle()
        w.bar("n", "m")
        s.wait("Added to Plan: " + t, "|task]]")
        s.settle()
        s.key("End")
    s.key("Enter")
    s.type("Ask Bruno for his drill")
    s.wait("drill")
    s.palette("notes.check", "[ ] Ask Bruno")
    s.key("Ctrl+W")
    s.settle()
    plan(w)
    task(w, "Screws")
    s.wait("Source", "Shopping")
    s.menu("k", "g")
    s.wait("Notes", "[ ] Screws, 200")
    s.settle()

    def check(files):
        for t in ("Screws, 200", "Wood stain"):
            r = tasks(w, files)[t]
            need("Shopping for the fence" in r["source"] and "gus:" in r["source"], "no way back to the note: %r" % r)
            notes_have(files, "Shopping for the fence", ["%s [[gus:plan.grf#%s|task]]" % (t, r["id"])])
    w.evening(check)


@V9.step("a tick in the note, a tick in Plan", "NT-12", full="checklists")
def _(w):
    s = w.s
    s.palette("notes.open", "Shopping for the fence")
    s.settle(1.0)
    if s.screen.x < 28:
        s.key("Enter")
        s.settle()
    s.key("Ctrl+Home", "Down")
    s.settle()
    s.palette("notes.check", "[x] Screws, 200")
    plan(w)
    task_gone = "Screws, 200"
    s.palette("plan.all")
    s.wait("Wood stain", Gone(task_gone))
    task(w, "Wood stain")
    s.key("Space")
    s.wait("0 of")
    s.palette("plan.all")
    s.palette("notes.open", "[x] Screws, 200", "[x] Wood stain", "[ ] Ask Bruno")
    s.key("Ctrl+W")
    plan(w)
    keep(w)

    def check(files):
        got = tasks(w, files)
        need([got[t]["status"] for t in ("Screws, 200", "Wood stain")] == ["done"] * 2, "not done in Plan: %r" % got)
        notes_have(files, "Shopping for the fence", ["[x] Screws, 200", "[x] Wood stain", "[ ] Ask Bruno"])
    w.evening(check)


@V9.step("the time spent, by the clock and by hand, goes to Calc", "PL-13")
def _(w):
    s = w.s
    plan(w)
    task(w, "Dig the holes")
    s.key("Ctrl+K")
    s.wait("The clock is running", "clock since")
    s.palette("plan.all")
    keep(w)
    w.later_on(2 * 3600)                # GUS need not run meanwhile
    s = w.s
    plan(w)
    task(w, "Dig the holes")
    s.key("Ctrl+K")
    s.wait(lambda scr: re.search(r"Time logged: 1:[23]\d", scr.row(scr.rows - 1)))
    task(w, "Order the wood")
    s.menu("k", "l")
    d = w.dlg("DLG_PL_LOG")
    d.fill("ID_PL_LOG_TIME", "0:45")
    d.fill("ID_PL_LOG_WHAT", "Three calls, one visit")
    d.ok()
    s.wait("0:45")
    s.palette("plan.all")
    keep(w)
    s.menu("f", "t")
    w.file_dialog("time.csv", "time.csv")
    w.home()
    s.key("Ctrl+O")
    w.file_dialog("time.csv", "Made a new workbook from time.csv", "Minutes", "Three")
    cell(w, "D4")
    entry(w, "=SUM(D2:D3)")
    s.wait(lambda scr: shown(w, "D4"), what=False, secs=120)

    def check(files):
        rows = list(csv.reader(io.StringIO(files["time.csv"].decode())))
        need(rows[0] == ["Date", "List", "Task", "Minutes", "What"], "%r" % rows)
        got = {r[2]: r for r in rows[1:]}
        need(got["Order the wood"] == ["2027-01-04", "Fence", "Order the wood", "45", "Three calls, one visit"], "%r" % rows)
        mins = int(got["Dig the holes"][3])
        need(len(rows) == 3 and 80 <= mins <= 95, "%r" % rows)
        need(w.state["sum"] == str(mins + 45), "Calc has %r for %r" % (w.state["sum"], rows))
    w.state["sum"] = shown(w, "D4")[-1]
    w.evening(check)
    w.save("time.gc")

# ================================================================ 10

FLOW = b"Pump,Litres,Hours\r\nNorth,120,6\r\nSouth,240,5\r\n"
REPORT = b"# Station Report\n\nThe pumps are **very loud** at night.\n\n## Costs\n\nNobody knows them yet.\n"
TALK = b"# The Station\n\n- Two pumps\n\n# Next Year\n\n- A third one\n"
PEOPLE = b"Last name,First name,Company,Phone\r\nYoung,Bruno,Station,555-2001\r\nBell,Ada,Pump Works,555-2002\r\n"


def station(build, target):
    docs = "GUSDATA/" if target == "dos" else "gus/"
    return dict(settings(target), **{
        "flow.gc": gus(build, ["calc", "--import", "csv", "--export", "gc"], FLOW),
        "report.gw": gus(build, ["write", "--import", "md", "--export", "gw"], REPORT),
        "talk.gs": gus(build, ["show", "--import", "md", "--export", "gs"], TALK),
        docs + "cards.grf": gus(build, ["cards", "--import", "csv", "cards.grf"], PEOPLE, keep="cards.grf")})


V10 = Vignette(10, "The notebook of the station", station)


def book(w, name):
    """Another notebook, from the list of them."""
    s = w.s
    if not s.sees(name + " ("):
        w.bar("f", "b")
        w.pick("Notebooks", name)
        s.wait(name + " (")
        s.settle()


def note(w, title, name="general"):
    """A new note with this title; the cursor is in its text."""
    s = w.s
    s.palette("notes.open")
    s.settle(1.0)
    book(w, name)
    s.palette("notes.new")
    s.wait("Cancel")
    s.settle()
    s.type(title)
    s.key("Enter")
    s.wait(Gone("Cancel >"), title.upper()[:40])
    s.settle()


def show_note(w, title, name="general"):
    """The note in front, the cursor at the end of its text: found by typing, as the help says."""
    s = w.s
    s.palette("notes.open")
    s.settle(1.0)
    book(w, name)
    if s.sees("Edit  Ctrl+N") is False and s.screen.x > 28:
        s.palette("notes.other")
    s.palette("notes.unfilter")
    s.type(title)
    s.wait("Find: " + title, title.upper()[:40])
    s.settle()
    s.key("Enter")
    s.settle()
    s.palette("notes.unfilter")
    s.key("Ctrl+End")
    s.settle()


def the_note(files, title, book="general"):
    """The paragraphs of a note, and the file as it is."""
    for name, data in files.items():
        if "/notes/%s/" % book in name and name.endswith(".gw"):
            got = gw_read(data)
            if got and got[0][1] == title:
                return got, data.decode("ascii")
    raise Bad("there is no note %r in %s: %r" % (title, book, sorted(n for n in files if "/notes/" in n)))


@V10.step("the outline of a note: hide, show, move, lower", "NT-3")
def _(w):
    s = w.s
    note(w, "Pump house")
    for i, (style, text) in enumerate((("h1", "Pumps"), ("h2", "North"), ("p", "120 litres"), ("h2", "South"),
                                       ("p", "240 litres"), ("h1", "Pipes"), ("li", "Iron"), ("h1", "Valves"))):
        if i:
            s.key("Enter")
        s.palette("para.style " + style)
        s.type(text)
        s.wait(text.upper() if style == "h1" else text)
        s.settle()
    s.palette("notes.outline", "- Pumps", "- Pipes")
    s.palette("edit.top")
    s.settle()
    s.key("Down", "Left")
    s.wait("+ Pumps", Gone("120 litres"), Gone("South"))
    s.settle()
    s.palette("edit.paradown")          # with all that is hidden below it
    s.wait(lambda scr: scr.find("- Pipes") < scr.find("+ Pumps"))
    s.settle()
    s.key("Right")
    s.wait("- Pumps", "120 litres", "South")
    s.settle()
    s.key("Down")
    s.settle()
    s.palette("edit.paradown")          # North behind South
    s.wait(lambda scr: scr.find("- South") < scr.find("- North"))
    s.palette("edit.bottom")
    s.settle()
    s.palette("para.demote")            # Valves become a part of the pumps
    s.settle()
    s.palette("notes.outline", Gone("- Pumps"), "PUMPS")
    s.palette("notes.other")

    def check(files):
        differ(the_note(files, "Pump house")[0][1:],
               [["h1", "Pipes"], ["li", "Iron"], ["h1", "Pumps"], ["h2", "South"], ["p", "240 litres"],
                ["h2", "North"], ["p", "120 litres"], ["h2", "Valves"]], "paragraphs of the note")
    w.evening(check)


@V10.step("tags, and only the notes that have one", "NT-4")
def _(w):
    s = w.s
    show_note(w, "Pump house")
    s.palette("notes.tags")
    s.wait("Tags", "Cancel")
    s.settle()
    s.type("pumps station")
    s.key("Enter")
    s.wait("Tags: pumps station")
    s.settle()
    s.palette("notes.outline", "- Pipes")
    note(w, "Holiday list")             # for writing, although the last one was an outline
    s.type("Take the ferry")
    s.wait("Take the ferry", "HOLIDAY LIST")
    s.settle()
    s.palette("notes.tags")
    s.wait("Cancel")
    s.settle()
    s.type("private")
    s.key("Enter")
    s.wait("Tags: private")
    s.settle()
    s.palette("notes.other")
    s.type("#pumps")
    s.wait("Find: #pumps", " Pump house", Gone(" Holiday list"))
    s.settle()
    s.palette("notes.unfilter", " Pump house", " Holiday list")

    def check(files):
        need("%tags pumps station" in the_note(files, "Pump house")[1], "no tags in the file")
        need("%tags private" in the_note(files, "Holiday list")[1], "no tags in the file")
        notes_have(files, "Holiday list", ["Take the ferry"])
    w.evening(check)


def select(w, *keys):
    s = w.s
    s.key("Extend")
    s.settle()
    s.key(*keys)
    s.settle()
    s.palette("edit.copy")


@V10.step("cells and words go from one to the other, an older clip again", "DK-8")
def _(w):
    s = w.s
    w.open("flow.gc", "READY")
    cell(w, "A1")
    select(w, "Right", "Right", "Down", "Down")
    s.wait("Copied")
    w.open("report.gw")
    s.key("Ctrl+Home")
    s.settle()
    s.key("Down")
    s.settle()
    select(w, "End")
    note(w, "Flow")
    s.key("Ctrl+V")                     # with its bold words
    s.wait("very loud at night.")
    s.key("Enter")
    s.settle()
    s.palette("acc.clipboard")
    d = w.dlg("DLG_ACC_CLIP")
    d.line("ID_AB_LIST", "Litres")
    d.press("IDOK")                     # the cells, copied before that
    s.wait("Pump", "North", "South", "240")
    s.settle()
    s.palette("notes.other")
    w.new("Calc", "READY")
    cell(w, "B2")
    s.key("Ctrl+V")                     # what was pasted last is the first now
    s.wait("North", "240")
    s.settle()
    s.palette("acc.clipboard")
    d = w.dlg("DLG_ACC_CLIP")
    d.line("ID_AB_LIST", "The pumps")
    d.press("ID_AB_DROP", Gone("The pumps are very"))
    d.close()
    w.save("copy.gc")

    def check(files):
        got, raw = the_note(files, "Flow")
        need("very loud" in raw and re.search(r"\\b\{very loud\}", raw), "the bold words are lost: %r" % raw)
        need([t.split("\t") for k, t in got if k in ("tr", "th")] ==
             [["Pump", "Litres", "Hours"], ["North", "120", "6"], ["South", "240", "5"]], "no table: %r" % got)
        rows = gc_read(w, files["copy.gc"])
        need([r[1:4] for r in rows[1:4]] == [["Pump", "Litres", "Hours"], ["North", "120", "6"], ["South", "240", "5"]],
             "the cells are %r" % rows)
    w.evening(check)


@V10.step("a page of the notebook for others: Write and Markdown", "NT-10")
def _(w):
    s = w.s
    show_note(w, "Pump house")
    for name in ("pump.md", "pump.gw"):
        s.menu("f", "e")
        w.file_dialog(name, "Written to")
    s.menu("f", "o")
    w.file_dialog("all.gw", "Written to")
    w.open("pump.gw", "PIPES")

    def check(files):
        text = files["pump.md"].decode().replace("\r\n", "\n")
        need("# Pumps\n" in text and "## South\n" in text and "- Iron" in text and
             text.index("South") < text.index("North"), "the Markdown is\n" + text)
        need(["h2", "South"] in gw_read(files["pump.gw"]), "%r" % gw_read(files["pump.gw"]))
        got = [t for _, t in gw_read(files["all.gw"])]
        need({"Pump house", "Holiday list", "Flow", "240 litres"} <= set(got), "not the whole notebook: %r" % got)
    w.evening(check)


@V10.step("templates: a project, one of their own, a meeting", "NT-7", full="templates for notes")
def _(w):
    s = w.s
    for tmpl, title in (("project", "New roof"), ("Pump visit", "North in January")):
        if tmpl == "Pump visit":            # GUS has made the notebook of templates by now
            note(w, tmpl, "template")
            s.type("Visited on {date} by {user}: {title}")
            s.key("Enter")
            s.type("With {people}")
            s.wait("With {people}")
            s.settle()
            s.palette("notes.other")
        s.palette("notes.open")
        s.settle(1.0)
        book(w, "general")
        w.bar("f", "t")
        s.wait("New from Template", tmpl)
        s.settle()
        for _ in range(5):              # another one can begin with the same letter
            if tmpl in s.screen.row(s.screen.y):
                break
            s.type(tmpl[0])
            s.settle(0.3)
        s.key("Enter")
        s.wait("Title:")
        s.settle()
        s.type(title)
        s.key("Enter")
        s.wait(title.upper(), "2027-01-04", "Ann Miller")
        s.settle()
    s.palette("notes.other")
    s.palette("cal.open", "January 2027")
    event(w, "Station meeting", "2027-01-05", "9:00", "10:00", "Town hall")
    s.key("Ctrl+W")
    s.wait(lambda scr: scr.row(scr.rows - 1).endswith(" saved"))
    s.settle()
    s.palette("cal.meeting", "STATION MEETING", "2027-01-05, 9:00-10:00, Town hall", "To Do")
    s.settle()
    s.type("Order a pump")
    s.wait("[ ] Order a pump")
    s.palette("notes.other")

    def check(files):
        got = [t for _, t in the_note(files, "New roof")[0]]
        need("Begun on 2027-01-04 by Ann Miller" in got and "Goal" in got and "Next Steps" in got, "%r" % got)
        got = [t for _, t in the_note(files, "North in January")[0]]
        need(got[1:] == ["Visited on 2027-01-04 by Ann Miller: North in January"], "%r" % got)
        got = [t for _, t in the_note(files, "Station meeting, 2027-01-05", "meetings")[0]]
        need("[ ] Order a pump" in got and "2027-01-05, 9:00-10:00, Town hall" in got, "%r" % got)
        need("" not in got[:got.index("Notes")], "lines with nothing in them: %r" % got)
    w.evening(check)


# What is linked: how it is opened, how the place is reached, how it is left, and what is seen when
# the link has led there.
def on_row(text):
    return lambda scr: text.lower() in scr.row(scr.y).lower()


LINKS = (
    ("Bruno Young", lambda w: w.s.palette("cards.open", "Young, Bruno"), ("Down",), ("Up",), on_row("Young, Bruno")),
    ("Costs", lambda w: w.open("report.gw"), ("Ctrl+End",), ("Ctrl+Home",), on_row("Costs")),
    ("Next Year", lambda w: w.open("talk.gs"), ("Ctrl+End",), ("Ctrl+Home",), "2/2"),
    ("B3", lambda w: w.open("flow.gc"), None, None, lambda scr: scr.row(2).startswith("B3")),
    ("Mend the valve", lambda w: w.s.palette("plan.open", "plan.grf"), None, None, on_row("Mend the valve")),
    ("Station visit", lambda w: w.s.palette("cal.open", "2027"), None, None, "2027-02-11"),
)


@V10.step("a note with links to a contact, a document, a slide, a cell, a task, an event", "NT-8",
          full="links to anything")
def _(w):
    s = w.s
    note(w, "Where all is")
    s.palette("notes.other")
    for label, go, there, away, _ in LINKS:
        go(w)
        s.settle(1.0)
        if label == "B3":
            cell(w, "B3")
        elif label == "Mend the valve":
            for t in ("Mend the valve", "Sweep the floor"):
                quick(w, t)
            for _ in range(3):
                s.key("Up")
            s.settle(1.0)
        elif label == "Station visit":
            event(w, label, "2027-02-11", "9:00", "10:00")
            s.settle()
        else:
            s.key(*there)
            s.settle(1.0)
        s.palette("link.copy", "The link is on the")
        if label in ("Mend the valve", "Station visit"):
            keep(w)
        if label == "B3":
            cell(w, "A1")
        elif label == "Mend the valve":
            s.key("Down")
        elif label == "Station visit":
            s.palette("cal.today", "January 2027")
        else:
            s.key(*away)
        s.settle()
        show_note(w, "Where all is")
        s.key("Enter")
        s.key("Ctrl+V")
        s.settle(1.0)
        s.palette("notes.other")
    for n, (label, _, _, _, seen) in enumerate(LINKS):
        show_note(w, "Where all is")
        s.key("Ctrl+Home")
        s.key("Ctrl+F")
        s.wait("Find what:")
        s.settle()
        s.type("|" + (label if label != "B3" else "flow"))
        s.key("Enter")
        s.wait(Gone("Find what:"))
        s.settle()
        s.palette("notes.follow", seen)
        s.settle()

    def check(files):
        got = [t for _, t in the_note(files, "Where all is")[0] if t][1:]
        need(len(got) == 6 and all(re.match(r"\[\[gus:[^|]+#[^|]+\|.+\]\]$", t) for t in got), "%r" % got)
    w.evening(check)


@V10.step("the journal: today, tomorrow, and from the calendar", "NT-6", full="the journal")
def _(w):
    s = w.s
    s.palette("notes.journal", "days2027 (1)", "2027-01-04", "To Do")
    s.settle()
    s.type("Mend the gate")
    s.wait("[ ] Mend the gate")
    s.palette("notes.other")
    w.later_on(86400)                   # Tuesday
    s = w.s
    s.palette("notes.journal", "days2027 (2)", "2027-01-05")
    s.settle()
    s.type("Gate mended")
    s.wait("Gate mended")
    s.palette("notes.other")
    s.palette("cal.open", "January 2027")
    s.key("Left")
    s.settle()
    s.key("j")
    s.wait("days2027 (2)", "[ ] Mend the gate")     # the page that was there, not a new one

    def check(files):
        for day, text in (("2027-01-04", "[ ] Mend the gate"), ("2027-01-05", "[ ] Gate mended")):
            got, raw = the_note(files, day, "days2027")
            need([t for _, t in got].count(text) == 1 and "%tags journal" in raw, "%s: %r" % (day, got))
        need(len([n for n in files if "/notes/days2027/2027" in n and n.endswith(".gw")]) == 2, "not two pages")
    w.evening(check)


@V10.step("the notebook as web pages", "NT-13", full="publishing")
def _(w):
    s = w.s
    show_note(w, "Flow")
    s.key("Enter")
    s.type("More in [[Pump house]] <&>")
    s.wait("<&>")
    w.bar("f", "u")
    s.wait("Directory:")
    s.settle()
    s.type("web")
    s.key("Enter")
    s.wait("files written to web", secs=120)

    def check(files):
        import html.parser
        pages = {n[4:]: d.decode("ascii") for n, d in files.items() if n.startswith("web/") and n.endswith(".html")}
        need("index.html" in pages and len(pages) >= 5, "the pages are %r" % sorted(pages))
        refs = {}
        for name, text in pages.items():
            class P(html.parser.HTMLParser):
                def handle_starttag(self, tag, attrs):
                    if tag == "a" and dict(attrs).get("href"):
                        refs.setdefault(name, []).append(dict(attrs)["href"])
            P().feed(text)
        for name, l in refs.items():
            for r in l:
                need("web/" + r.split("#")[0].lower() in files, "%s has a link to %s, which is not there" % (name, r))
        need(len(set(refs["index.html"])) >= len(pages) - 1, "the index has only %r" % refs["index.html"])
        flow = next(t for t in pages.values() if "&lt;&amp;&gt;" in t)
        need("<b>very loud</b>" in flow and re.search(r"<td>North</td>\s*<td>120</td>", flow) and
             re.search(r'<a href="[^"]+">Pump house</a>', flow), "the page is\n" + flow)
        links = next(t for t in pages.values() if "Bruno Young" in t)
        need('files/report.gw">Costs</a>' in links and "cards.grf" not in links, "the page is\n" + links)
        need(files["web/files/report.gw"] == files["report.gw"], "the copy of the report is another")
        need(not any(n.startswith("web/") and n.endswith(".grf") for n in files), "an address book is published")
    w.evening(check)
