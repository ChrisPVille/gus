"""g2vigc.py -- vignettes 7 and 8 of gate G2: a talk, and the office calendar."""
from g2vig import *

# ================================================================ 7

OUTLINE = b"""%gus write 1
%title A New Pump for the Village
@h1 A New Pump for the Village
@h2 Why Now
@li The old pump is from 1961
@li Spare parts
@li2 none since 2019
@li2 one was made by hand
@p Begin with the winter of last year, when the whole of Mill Road had no water for three days and nobody knew whom to call.
@h2 What It Must Do
@ol Lift 40 litres a second
@ol Run without a guard at night
@h2 Questions
"""

# As people write it: four blanks a level, a table without bars at the ends would be another matter.
FIELD = b"""# From the Field

## The Survey

- Three wells were measured
    - all at the end of summer
- The deepest has 38 metres

Note: The numbers are those of September. Ask Bruno if somebody wants the older ones.

## What People Say

> We carried water for three days.

Clara Carter, Mill Road

## How It Is Switched

```
at 06:00  start
  if level < 2: stop
```

## The Wells

| Well | Metres |
|---|---|
| Mill | 38 |
| Church | 31 |
"""

OFFERS = b"Firm,Pump,Work\r\nSmith,4200,900\r\nJones,3900,1500\r\n"


def talk_files(build, target):
    book = gus(build, ["calc", "--import", "csv", "--export", "gc"], OFFERS)
    return dict(settings(target), **{"outline.gw": OUTLINE, "field.md": FIELD, "offers.gc": book})


V7 = Vignette(7, "A talk", talk_files)


def deck(w, name):
    if not w.titled(name)(w.s.screen):
        w.open(name)


def slide(w, n):
    """Go to Slide: the cursor is in its title then, in the outline."""
    s = w.s
    s.menu("e", "g")
    s.wait("Number of the slide:")
    s.settle()
    s.type("%d" % n)
    s.key("Enter")
    s.wait(Gone("Number of the slide:"), lambda scr: re.search(r"Slide +%d/" % n, scr.row(scr.rows - 1)))
    s.settle()


def layout(w, name):
    w.bar("s", "l")
    d = w.dlg("DLG_SH_LAYOUT")
    d.line("ID_SH_LAYOUTS", name)
    d.ok()


@V7.step("the outline from Write becomes slides", "SH-5")
def _(w):
    s = w.s
    w.new("Show", "Slide")
    s.menu("f", "i")
    w.file_dialog("outline.gw", "Made a new deck from", "A New Pump for the Village", "What It Must Do", "1/4")
    w.save("talk.gs")

    def check(files):
        got = [x for x in gw_read(files["talk.gs"])]
        want = [["slide-title", "A New Pump for the Village"], ["slide", "Why Now"],
                ["li", "The old pump is from 1961"], ["li", "Spare parts"], ["li2", "none since 2019"],
                ["li2", "one was made by hand"], ["note", OUTLINE.decode().split("@p ")[1].split("\n")[0]],
                ["slide", "What It Must Do"], ["ol", "Lift 40 litres a second"],
                ["ol", "Run without a guard at night"]]
        differ(got[:len(want)], want, "paragraphs of the deck")
        need(files["talk.gs"].startswith(b"%gus show 1"), "not a deck")
    w.evening(check)


@V7.step("the slides of a colleague, in Markdown", "SH-5 SH-7")
def _(w):
    s = w.s
    w.new("Show", "Slide")
    s.menu("f", "i")
    w.file_dialog("field.md", "Made a new deck from", "From the Field", "1/5")
    w.save("field.gs")

    def check(files):
        want = [["slide-title", "From the Field"], ["slide", "The Survey"], ["li", "Three wells were measured"],
                ["li2", "all at the end of summer"], ["li", "The deepest has 38 metres"],
                ["note", "The numbers are those of September. Ask Bruno if somebody wants the older ones."],
                ["slide-quote", "What People Say"], ["quote", "We carried water for three days."],
                ["p", "Clara Carter, Mill Road"], ["slide-code", "How It Is Switched"],
                ["code", "at 06:00  start"], ["code", "  if level < 2: stop"], ["slide-table", "The Wells"],
                ["th", "Well\tMetres"], ["tr", "Mill\t38"], ["tr", "Church\t31"]]
        differ(gw_read(files["field.gs"]), want, "paragraphs of the deck")
    w.evening(check)


@V7.step("for and against, in two columns", "SH-7")
def _(w):
    s = w.s
    deck(w, "talk.gs")
    slide(w, 3)
    s.key("Alt+i")
    s.settle()
    s.type("For and Against")
    layout(w, "Two columns")
    s.key("Enter")
    for i, t in enumerate(("Less noise", "No guard", "Costs money", "Needs a new roof")):
        if i:
            s.key("Enter")
        s.settle()
        s.type(t)
    s.wait("Needs a new roof")
    s.settle()
    s.key("Up")
    w.bar("t", "u")
    s.settle()
    s.key("F6") if s.term != "vt100" else s.key("Alt+|")
    s.wait(lambda scr: any(re.search(r"Less noise {8,}.*Costs money", scr.row(y)) for y in range(scr.rows)),
           what="the slide in two columns")
    s.settle()
    s.key("F6") if s.term != "vt100" else s.key("Alt+|")
    s.wait("Questions")
    w.save(what="talk.gs")

    def check(files):
        text = files["talk.gs"].decode()
        need("@slide-two For and Against" in text and re.search(r"@li:pb Costs money", text),
             "the columns are not in the file:\n" + text)
    w.evening(check)


def look_at(w):
    """The slide as the audience sees it, and back to the outline by the same key."""
    w.s.key("F6") if w.s.term != "vt100" else w.s.key("Alt+|")
    w.s.settle()


def showing(w, n, *want):
    """While presenting: slide n, with all its steps."""
    s = w.s
    s.type("%d" % n)
    s.key("Enter")
    s.wait(Gone("%d_" % n), what=False)
    for _ in range(12):
        s.settle()
        if s.sees(*want):
            return
        s.key("Space")
    raise Bad("slide %d does not show %r:\n%s" % (n, want, s.screen))


@V7.step("another look: themes on the screen and on paper", "SH-8")
def _(w):
    s = w.s
    deck(w, "talk.gs")
    for theme, plain in (("board", False), ("plain", True), ("paper", True)):
        s.menu("f", "d")
        d = w.dlg("DLG_SH_SETUP")
        d.choose("ID_SH_THEME", theme, ("classic", "plain", "board", "paper").index(theme))
        d.ok()
        s.key("Alt+s")
        s.wait(Gone("Window"), what="present")
        s.settle()
        showing(w, 2, "The old pump is from 1961", "one was made by hand")
        # Block letters are no letters that can be read here; a plain title is.
        title = [y for y in range(s.screen.rows) if re.match(r"\W*Why Now\W*$", s.screen.row(y))]
        need(bool(title) == plain, "%s: the title is %s:\n%s" % (theme, "text" if title else "not text", s.screen))
        if s.term == "dos":
            y = s.screen.find("The old pump")
            look = s.screen.look(s.screen.row(y).index("The old"), y)
            need({"board": "42", "plain": "40", "paper": "47"}[theme] in look or theme == "plain",
                 "%s has the colours %r" % (theme, look))
        s.key("Esc")
        s.wait("Window", "Slide")
        s.settle()
        if theme != "plain":
            w.export(theme + ".pdf", "ID_SH_X_PDF", dlg="DLG_SH_EXPORT")
            s.wait("Exported " + theme, what=False, secs=600)
            s.settle()
    w.save(what="talk.gs")

    def check(files):
        need(b"%theme paper" in files["talk.gs"], "the theme is not in the file")
        # The line at the foot of a page is in Times for all documents.
        for name, font in (("board.pdf", "Helvetica"), ("paper.pdf", "Times")):
            xml = with_file(files[name], ".pdf", lambda n: tool(["pdftohtml", "-xml", "-stdout", n])[1])
            for t in ("Why Now", "Spare parts", "No guard"):
                m = re.search(r'font="(\d+)">[^\n]*' + t, xml)
                need(m, "%r is not in %s" % (t, name))
                got = re.search(r'<fontspec id="%s"[^>]*family="([^"]*)"' % m.group(1), xml).group(1)
                need(font in got, "%s: %r is in %s, not in %s" % (name, t, got, font))
    w.evening(check)


NO_LINKS = "charts and tables from a workbook"


@V7.step("the offers, from the workbook", "SH-9", full=NO_LINKS)
def _(w):
    s = w.s
    deck(w, "talk.gs")
    slide(w, 4)
    s.key("Alt+i")
    s.settle()
    s.type("The Offers")
    w.bar("s", "c")
    d = w.dlg("DLG_SH_CHART")
    d.radio("ID_SH_CH_BAR")
    d.fill("ID_SH_CH_FILE", "offers.gc")
    d.fill("ID_SH_CH_RANGE", "A1:C3")
    d.fill("ID_SH_CH_TITLE", "Pump and work")
    d.ok()
    s.key("Alt+i")
    s.settle()
    s.type("In Numbers")
    w.bar("s", "t")
    d = w.dlg("DLG_SH_TABLE")
    d.fill("ID_SH_TB_FILE", "offers.gc")
    d.fill("ID_SH_TB_RANGE", "A1:C3")
    d.mark("ID_SH_TB_HEADS")
    d.ok()
    s.wait(lambda scr: re.search(r"6/7", scr.row(scr.rows - 1)))
    look_at(w)
    s.wait("Firm", "Smith", "3900")
    look_at(w)
    w.save(what="talk.gs")
    # Jones has come down with his price.
    w.open("offers.gc", "READY")
    cell(w, "B3")
    entry(w, "3700")
    w.save(what="offers.gc")
    deck(w, "talk.gs")
    s.menu("f", "f")
    s.settle()
    slide(w, 6)
    look_at(w)
    s.wait("Jones", "3700", Gone("3900"))
    look_at(w)
    # The chart is changed by the same dialog, which knows what it shows.
    slide(w, 5)
    w.bar("s", "c")
    d = w.dlg("DLG_SH_CHART")
    need(d.shown("ID_SH_CH_FILE") == "offers.gc" and d.shown("ID_SH_CH_RANGE") == "A1:C3",
         "the dialog does not show the chart:\n%s" % s.screen)
    d.fill("ID_SH_CH_TITLE", "What we were offered")
    d.ok()
    look_at(w)
    s.wait("What we were offered", "Smith", "Jones")
    look_at(w)
    w.save(what="talk.gs")

    def check(files):
        text = files["talk.gs"].decode()
        got = [t for st, t in gw_read(files["talk.gs"]) if st == "object"]
        need(len(got) == 2 and got[0].startswith("chart ") and "file=offers.gc" in got[0] and
             got[1].startswith("table ") and "range=A1:C3" in got[1], "the objects are %r" % got)
        need("3700" not in text and "3900" not in text, "the numbers were copied into the deck")
    w.evening(check)


def second_line(w):
    """The second serial line of the CMMC-68, with a shell."""
    if not hasattr(w, "line2"):
        w.line2 = SimLine(w.m.sim, 1)
        w.line2.pump(0.05)
        say(w, b"\r", b"login: ")
        say(w, b"root\r", b"assword:")
        say(w, b"root\r", b"# ")
    return w.line2


def say(w, data, want):
    line = w.line2
    line.send(data)
    t, buf = line.clock(), b""
    while want not in buf:
        need(line.clock() - t < 60, "the second line says %r" % buf)
        buf += line.pump(0.05)
    return buf


def second(w):
    """The same user at a second terminal: a session of its own."""
    m = w.m
    if m.name == "host":
        line = m.line
        b = m.login(w.now())
        m.line = line
        return b
    line = second_line(w)
    say(w, b"(cd /mnt/home; TERM=vt100 GUSLIB=/mnt/lib HOME=/mnt/home LOGNAME=chris TZ=UTC "
           b"/mnt/bin/gus; echo G2-$((41+2))-$?)\r", b"+2))-$?)\r\n")
    line.ended = b"G2-43-"
    return Session(line, m.term, m.rows, None)


@V7.step("rehearsal: notes and time on a second terminal", "SH-6", full="the presenter view: DOS has one screen")
def _(w):
    a = w.s
    deck(w, "talk.gs")
    slides = re.search(r"/(\d+)", w.last_row()).group(1)
    b = second(w)
    try:
        b.wait("GUS Desk", "Files", secs=120)
        b.settle()
        w.s = b
        w.new("Show", "Slide")
        w.bar("s", "v")
        b.wait("No presentation is running")
        a.key("Alt+s")
        a.wait(Gone("Window"))
        a.settle()
        t0 = a.line.clock()
        b.wait("Slide 1 of " + slides, "A New Pump for the Village", "Next: Why Now", secs=10)
        a.key("+")
        a.wait("2/" + slides)
        b.wait("Slide 2 of " + slides, "Next: What It Must Do", "Begin with the winter of last year",
               "whom to call.", secs=10)
        a.settle()
        a.key("Space")
        a.wait("The old pump is from 1961")
        b.wait("step 1 of 2", secs=10)

        def clock():
            m = re.search(r"\b(\d+):(\d\d):(\d\d)\b", "\n".join(b.screen.row(y) for y in range(2, 6)))
            return m and int(m.group(1)) * 3600 + int(m.group(2)) * 60 + int(m.group(3))
        first = clock()
        need(first is not None, "there is no time:\n%s" % b.screen)
        b.wait(lambda scr: clock() >= first + 3, what=False, secs=10)
        took = a.line.clock() - t0
        need(abs(clock() - took) <= 3, "%s s are shown after %.0f s" % (clock(), took))
        a.settle()
        a.key("Esc")
        a.wait("Window")
        b.wait("No presentation is running", secs=10)
        b.settle()
        b.key("Alt+x")
        try:
            for _ in range(6):
                b.settle(1.0)
                if b.sees("Save the changes"):
                    b.key("n")
            raise Bad("the second session does not end:\n%s" % b.screen)
        except Died:
            pass
    finally:
        w.s = a
        if w.m.name == "host":
            b.line.kill()
    a.settle()


@V7.step("the slides for the projector, and a handout", "SH-5 SH-7")
def _(w):
    s = w.s
    deck(w, "talk.gs")
    w.export("talk.pdf", "ID_SH_X_PDF", dlg="DLG_SH_EXPORT")
    s.wait("Exported talk.pdf", what=False, secs=600)
    w.open("field.gs")
    w.export("field.pdf", "ID_SH_X_PDF", dlg="DLG_SH_EXPORT")
    s.wait("Exported field.pdf", what=False, secs=600)
    s.settle()

    def check(files):
        text = pdf_text(files["talk.pdf"])
        pages = text.split("\f")
        two = next(p for p in pages if "For and Against" in p)
        need(re.search(r"Less noise {3,}\S? *Costs money", two), "not two columns:\n" + two)
        if w.m.name != "dos":
            need(len(pages) == 8, "%d pages for 7 slides" % (len(pages) - 1))
            chart = next(p for p in pages if "The Offers" in p)
            need("What we were offered" in chart and "Smith" in chart and "Jones" in chart, "no chart:\n" + chart)
            table = next(p for p in pages if "In Numbers" in p)
            need(re.search(r"Jones +3700 +1500", table), "no table:\n" + table)
        text = pdf_text(files["field.pdf"])
        pages = text.split("\f")
        need(len(pages) == 6, "%d pages for 5 slides" % (len(pages) - 1))
        need("We carried water" in pages[2] and "Clara Carter" in pages[2] and "  if level < 2: stop" in pages[3] and
             re.search(r"Mill +38", pages[4]), "quotation, code or table is wrong:\n" + text)
        need("numbers are those of September" not in text, "the notes are on the slides")
    w.evening(check)


# ================================================================ 8

STAFF = """Last name,First name,Company,Phone,Street,City,Postcode,E-mail,Categories
Miller,Ann,Club office,555-1000,,Ashford,12001,ann@office.example,
Baker,Bruno,Club office,555-1002,,Ashford,12002,bruno@office.example,
Carter,Clara,Carter Works,555-1003,,Ashford,12003,clara@works.example,
Sato,Kenji,Sato Pumps,+81 3 5550,,Tokyo,,kenji@sato.example,
""".replace("\n", "\r\n").encode()


OFFER = b"""%gus write 1
%title The trench
@p Dear Clara Carter,
@p Please tell us what the trench costs from the well to the tower.
@p Ann Miller
"""


def office_files(build, target):
    docs = "GUSDATA/CARDS.GRF" if target == "dos" else "gus/cards.grf"
    book = gus(build, ["cards", "--import", "csv", "cards.grf"], STAFF, keep="cards.grf")
    files = dict(settings(target), **{docs: book, "offer.gw": OFFER})
    if target == "cmmc":            # the disk of the emulator has no zones, see zones()
        for name in ("zone.tab", "UTC", "Europe/Berlin", "Asia/Tokyo", "America/New_York"):
            with open(os.path.join("/usr/share/zoneinfo", name), "rb") as f:
                files["zones/" + name] = f.read()
    return files


def zones(w):
    """The system disk of the emulator is so small that it lacks /usr/share/zoneinfo,
    which every installed NetBSD has: here they are at home."""
    if w.m.name == "cmmc":
        w.m.envs["TZDIR"] = "/mnt/home/zones"
        w.later_on(1800)


V8 = Vignette(8, "The office calendar", office_files)


def cal(w):
    """The calendar in front."""
    w.s.palette("cal.open", " d w m a")


def new_event(w, title, day, start=None, end=None, allday=False, place=None, to=None, rule=None, zone=None,
              notes=None):
    """A new event by F7. rule and zone fill in the dialogs behind the buttons."""
    s = w.s
    s.key("F7") if s.term != "vt100" else s.key("Alt+7")
    d = w.dlg("DLG_CL_EVENT", title="New Event")
    d.fill("ID_CL_TITLE", title)
    if place:
        d.fill("ID_CL_PLACE", place)
    d.fill("ID_CL_START", day)
    if allday:
        d.mark("ID_CL_ALLDAY")
    else:
        d.fill("ID_CL_START_T", start)
        d.fill("ID_CL_END_T", end)
    if zone:
        d.press("ID_CL_ZONE", "Find:")
        z = w.dlg("DLG_CL_ZONE")
        z.fill("ID_CL_Z_FIND", zone)
        z.ok()
    if rule:
        d.press("ID_CL_RULE", "Period")
        r = w.dlg("DLG_CL_REPEAT")
        rule(r)
        r.ok()
    if to:
        d.choose("ID_CL_CAL", to, 1)
    if notes:
        d.press("ID_CL_NOTE", "keeps the text")
        for i, t in enumerate(notes):
            if i:
                s.key("Enter")
            s.type(t)
            s.settle()
        s.key("Ctrl+W")
        s.wait("Repeats:")
        s.settle()
    d.press("IDOK")


def on_event(w, date, title):
    """Shows the day and goes to the event in it."""
    s = w.s
    s.palette("cal.goto " + date, date)
    s.settle()
    s.key("d")
    s.wait(lambda scr: re.match(r"\W*\w+, " + date, scr.row(2)), title)
    s.settle()
    for _ in range(16):
        s.settle(0.5 if s.term != "vt100" else 1.5)     # the details come last, in idle time
        if s.sees(lambda scr: title in scr.row(3)[46:]):
            return
        s.key("Down")
    raise Bad("the highlight does not reach %r:\n%s" % (title, s.screen))


def listed(w, files, name, start, days):
    """What gus cal --list says of a calendar of the user's, on this host."""
    got = gus(w.m.build, ["cal", "--list", "--from", start, "--days", str(days), "c.grf"], files={"c.grf": files[name]})
    return got.decode()


@V8.step("a calendar for the office, one for home", "CL-5")
def _(w):
    s = w.s
    w.new("Cal", "January 2027")
    s.key("F4") if s.term != "vt100" else s.key("Alt+4")
    d = w.dlg("DLG_CL_CALS")
    for name, mark in (("Office", "O"), ("Home", "H")):
        d.press("ID_CL_CAL_NEW", "New Calendar", "Name:")
        s.type(name)
        s.key("Enter")
        s.wait(Gone("New Calendar"), name)
        s.settle()
        d.line("ID_CL_CALS", name)
        d.press("ID_CL_CAL_NAME", "Rename Calendar", "Mark:")
        r = w.dlg("DLG_CL_NAME")
        r.fill("ID_CL_MARK", mark)
        r.ok()
        s.wait("[x] %s %s" % (mark, name))
    d.press("IDCANCEL")
    new_event(w, "Stocktaking", "2027-01-11", "14:00", "16:00", to="Office")
    new_event(w, "Piano lesson", "2027-01-11", "17:00", "17:45", to="Home")
    s.key("m")
    s.wait("January 2027", lambda scr: re.search(r"O\W*14", _all(scr)) and re.search(r"H\W*17", _all(scr)))
    # At work nobody need see what is at home.
    s.palette("cal.goto 2027-01-11", "2027-01-11")
    s.key("d")
    s.wait("Stocktaking", "Piano")
    s.settle()
    s.key("F4") if s.term != "vt100" else s.key("Alt+4")
    d = w.dlg("DLG_CL_CALS")
    d.line("ID_CL_CALS", "Home")
    d.press("ID_CL_CAL_SHOW", "[ ] H Home")
    d.press("IDCANCEL")
    s.wait("Stocktaking", Gone("Piano"))
    s.settle()
    s.key("F4") if s.term != "vt100" else s.key("Alt+4")
    d = w.dlg("DLG_CL_CALS")
    d.line("ID_CL_CALS", "Home")
    d.press("ID_CL_CAL_SHOW", "[x] H Home")
    d.press("IDCANCEL")
    s.wait("Stocktaking", "Piano")
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        for name, title, other, mark in (("office.grf", "Stocktaking", "Piano lesson", b"%mark O"),
                                         ("home.grf", "Piano lesson", "Stocktaking", b"%mark H")):
            got = [r["title"] for r in grf_read(files[w.m.docs + name])]
            need(title in got and other not in got and mark in files[w.m.docs + name], "%s has %r" % (name, got))
    w.evening(check)


def _all(scr):
    return "\n".join(scr.row(y) for y in range(scr.rows))


@V8.step("what comes again: tapes, the rota, the board, the rent", "CL-3")
def _(w):
    s = w.s
    cal(w)

    def tapes(r):               # every three days, five times
        r.radio("ID_CL_DAILY")
        r.fill("ID_CL_EVERY", "3")
        r.radio("ID_CL_TIMES")
        r.fill("ID_CL_TIMES_N", "5")

    def rota(r):                # every second week until March
        r.radio("ID_CL_WEEKLY")
        r.fill("ID_CL_EVERY", "2")
        r.radio("ID_CL_UNTIL")
        r.fill("ID_CL_UNTIL_D", "2027-03-05")

    def board(r):               # the last Friday of the month
        r.radio("ID_CL_MONTHLY")
        r.choose("ID_CL_MDAY", "last Fri", 2)

    new_event(w, "Change tapes", "2027-01-04", "7:00", "7:10", to="Office", rule=tapes)
    new_event(w, "Rota", "2027-01-05", "17:00", "17:30", to="Office", rule=rota)
    new_event(w, "Board", "2027-01-29", "18:00", "19:30", to="Office", rule=board)
    new_event(w, "Rent due", "2027-02-01", allday=True, to="Office", rule=lambda r: r.radio("ID_CL_YEARLY"))
    # The rota is off once, the board meets a day earlier in February, and
    # from the middle of February the rota is half an hour later.
    on_event(w, "2027-02-02", "Rota")
    s.key("F8") if s.term != "vt100" else s.key("Alt+8")
    s.wait("Only Tuesday, 2027-02-02", "This one and all later dates")
    s.settle()
    s.key("Enter")
    s.wait(Gone("Only Tuesday"), Gone("17:00-17:30"))
    on_event(w, "2027-02-26", "Board")
    changed(w, "Only Friday, 2027-02-26", 0, day="2027-02-25")
    on_event(w, "2027-02-16", "Rota")
    changed(w, "This one and all later dates", 2, start="17:30", end="18:00")
    on_event(w, "2027-03-02", "Rota")
    s.wait("17:30-18:00")
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        got = listed(w, files, w.m.docs + "office.grf", "2027-01-01", 120)
        dates = {t: re.findall(r"(\d{4}-\d\d-\d\d)\s+(\S*)[^\n]*" + t, got)
                 for t in ("Change tapes", "Rota", "Board", "Rent due")}
        want = {"Change tapes": [("2027-01-%02d" % d, "7:00-7:10") for d in (4, 7, 10, 13, 16)],
                "Rota": [("2027-01-05", "17:00-17:30"), ("2027-01-19", "17:00-17:30"),
                         ("2027-02-16", "17:30-18:00"), ("2027-03-02", "17:30-18:00")],
                "Board": [(d, "18:00-19:30") for d in ("2027-01-29", "2027-02-25", "2027-03-26", "2027-04-30")]}
        for t in want:
            differ(dates[t], want[t], t)
        need([d for d, _ in dates["Rent due"]] == ["2027-02-01"], "the rent: %r" % dates["Rent due"])
        need("Rent due" in listed(w, files, w.m.docs + "office.grf", "2031-02-01", 1), "no rent in 2031")
    w.evening(check)


def changed(w, which, n, day=None, start=None, end=None):
    """Enter on the event highlighted, and which of its dates are meant."""
    s = w.s
    s.key("Enter")
    s.wait("Change a Repeating Event", which)
    s.settle()
    for _ in range(n):
        s.key("Down")
    s.settle()
    s.key("Enter")
    d = w.dlg("DLG_CL_EVENT")
    if day:
        d.fill("ID_CL_START", day)
    if start:
        d.fill("ID_CL_START_T", start)
        d.fill("ID_CL_END_T", end)
    d.press("IDOK")


@V8.step("who comes to the meeting: an invitation and its answers", "CL-11")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.settle()
    s.palette("cards.find")
    s.wait("Argument:")
    s.type("Miller")
    s.key("Enter")
    s.wait("1 of 4")
    s.settle()
    s.palette("cards.me", "is the sender on envelopes")
    s.palette("cards.all")
    cal(w)
    s.key("F7") if s.term != "vt100" else s.key("Alt+7")
    d = w.dlg("DLG_CL_EVENT", title="New Event")
    d.fill("ID_CL_TITLE", "Pump meeting")
    d.fill("ID_CL_PLACE", "Town hall")
    d.fill("ID_CL_START", "2027-01-20")
    d.fill("ID_CL_START_T", "10:00")
    d.fill("ID_CL_END_T", "11:30")
    d.choose("ID_CL_CAL", "Office", 1)
    d.press("ID_CL_PEOPLE", "Organizer:")
    p = w.dlg("DLG_CL_PEOPLE")
    for name in ("Baker", "Carter"):
        p.press("ID_CL_P_CARDS", "Choose a Contact")
        c = w.dlg("DLG_CD_PICK")
        c.fill("ID_CD_PICK_FIND", name)
        s.wait(lambda scr: any(name in r for r in c.shown("ID_CD_PICK_LIST")))
        s.key("Enter")
        s.wait(c.down, name)
        s.settle()
    p.fill("ID_CL_P_WHO", "Kenji Sato <kenji@sato.example>")
    p.press("ID_CL_P_ADD", lambda scr: any("Kenji" in r for r in p.shown("ID_CL_P_LIST")))
    need("ann@office.example" in p.shown("ID_CL_P_ORG"), "it is not Ann who invites:\n%s" % s.screen)
    # Enter in the empty field is OK, too. (On DOS the hidden cursor behind Remove
    # looks to the frame like one in OK beside it.)
    p.at("ID_CL_P_WHO")
    p.ok()
    d.press("ID_CL_NOTE", "keeps the text")
    s.type("The two offers")
    s.key("Enter")
    s.type("Who digs the trench")
    s.settle()
    s.key("Ctrl+W")
    s.wait("Repeats:")
    s.settle()
    d.press("IDOK")
    on_event(w, "2027-01-20", "Pump meeting")
    s.menu("f", "v")
    w.file_dialog("pump.ics", "pump.ics written")
    # They answer with programs of their own.
    ics = fetch(w, "pump.ics").replace("\n ", "")
    uid = re.search(r"^UID:(.*)$", ics, re.M).group(1)
    for who, name, state in (("clara@works.example", "Clara Carter", "ACCEPTED"),
                             ("bruno@office.example", "Bruno Baker", "TENTATIVE"),
                             ("kenji@sato.example", "Kenji Sato", "DECLINED")):
        put_file(w, "answer.ics", """BEGIN:VCALENDAR
PRODID:-//Example//Mail 1.0//EN
VERSION:2.0
METHOD:REPLY
BEGIN:VEVENT
UID:%s
DTSTAMP:20270104T090000Z
ORGANIZER:mailto:ann@office.example
ATTENDEE;PARTSTAT=%s;CN=%s:mailto:%s
SEQUENCE:0
SUMMARY:Pump meeting
END:VEVENT
END:VCALENDAR
""" % (uid, state, name, who))
        s.menu("f", "i")
        w.file_dialog("answer.ics")
        s.settle(1.0)
        if s.sees("Import into"):
            s.key("Enter")
        s.wait("answers to 1 event", what=False)
        s.settle()
    on_event(w, "2027-01-20", "Pump meeting")
    s.wait("(maybe)", "(yes)", "(no)")
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        ics = files["pump.ics"].decode()
        plain = ics.replace("\r\n ", "")
        need("\r\n" in ics and max(len(l) for l in ics.split("\r\n")) <= 75, "lines are not as RFC 5545 has them")
        for t in ("METHOD:REQUEST", "SUMMARY:Pump meeting", "LOCATION:Town hall", "DTSTART:20270120T100000",
                  "mailto:ann@office.example", "mailto:clara@works.example", "mailto:kenji@sato.example"):
            need(t in plain, "%s is not in the invitation:\n%s" % (t, plain))
        need(plain.count("BEGIN:VEVENT") == 1 and plain.count("\r\nATTENDEE") == 3, "the invitation is\n" + plain)
        r = [x for x in grf_read(files[w.m.docs + "office.grf"]) if x["title"] == "Pump meeting"]
        need(len(r) == 1, "%d meetings" % len(r))
        got = set(r[0]["people"].split("\\n"))
        need(got == {"~ Bruno Baker <bruno@office.example>", "+ Clara Carter <clara@works.example>",
                     "- Kenji Sato <kenji@sato.example>"}, "the answers are %r" % got)
    w.evening(check)


def fetch(w, name):
    """A file of the user's, while his session runs: his mail program would read it."""
    if w.m.name != "cmmc":
        there = [n for n in os.listdir(w.m.home) if n.lower() == name]      # DOS: in either case
        need(there, "%s was not written" % name)
        with open(os.path.join(w.m.home, there[0]), "rb") as f:
            return f.read().decode().replace("\r\n", "\n")
    second_line(w)
    got = say(w, b"cat /mnt/home/%s; echo OK$((41+1))\r" % name.encode(), b"OK42")
    return got.decode().split("+1))")[1].split("OK42")[0].replace("\r", "")


def put_file(w, name, text):
    """A file that comes by mail."""
    if w.m.name != "cmmc":
        w.m.put({name: text.replace("\n", "\r\n").encode()})
        return
    second_line(w)
    say(w, b"cat > /mnt/home/%s << 'EOF'\r" % name.encode(), b"> ")
    for l in text.split("\n")[:-1]:
        say(w, l.encode() + b"\r", b"> ")
    say(w, b"EOF\r", b"# ")


# As its secretary sends it: council of the town, for all who dig.
COUNCIL = """BEGIN:VCALENDAR
PRODID:-//Example//Mail 1.0//EN
VERSION:2.0
METHOD:REQUEST
BEGIN:VEVENT
UID:council-7@town.example
DTSTAMP:%s
ORGANIZER;CN=Town Council:mailto:council@town.example
ATTENDEE;PARTSTAT=NEEDS-ACTION;RSVP=TRUE;CN=Ann Miller:mailto:ann@office.example
SEQUENCE:%d
DTSTART:20270121T%s
DTEND:20270121T%s
LOCATION:Room 2
SUMMARY:Permit for the trench
END:VEVENT
END:VCALENDAR
"""


@V8.step("invited by the council, who then change the hour", "CL-11")
def _(w):
    s = w.s
    cal(w)
    first = COUNCIL % ("20270104T080000Z", 0, "090000", "093000")
    for name, text, hours in (("council1.ics", first, "9:00-9:30"),
                              ("council2.ics", COUNCIL % ("20270105T080000Z", 1, "140000", "143000"), "14:00-14:30"),
                              ("council1.ics", first, "14:00-14:30")):      # the old one once more
        put_file(w, name, text)
        s.menu("f", "i")
        w.file_dialog(name, "Import into")
        s.settle()
        s.key("Enter")
        s.wait("1 left out" if hours == "14:00-14:30" and text == first else "events added", what=False)
        s.settle()
        on_event(w, "2027-01-21", "Permit for the")
        s.wait(hours, "Room 2")
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        r = [x for x in grf_read(files[w.m.docs + "cal.grf"]) if x["title"] == "Permit for the trench"]
        need(len(r) == 1 and r[0]["start"] == "2027-01-21 14:00" and "council@town.example" in r[0]["organizer"] and
             r[0]["uid"] == "council-7@town.example", "the event is %r" % r)
    w.evening(check)


@V8.step("the page for the notes of the meeting", "CL-15", full="meeting notes")
def _(w):
    s = w.s
    cal(w)
    on_event(w, "2027-01-20", "Pump meeting")
    s.key("F6") if s.term != "vt100" else s.key("Alt+6")
    s.wait("Notes", "Attendees", "Clara Carter", "Agenda", "Who digs the trench", secs=60)
    s.settle()
    s.key("Ctrl+End")
    s.settle()
    s.type("ask Jones for his price")
    s.wait("for his price")
    s.settle()
    s.key("Ctrl+W")
    s.settle(2.0)
    # Back by the link, and to the page again: it is there, not a new one.
    s.key("Ctrl+Home")
    s.settle()
    s.key("Down", "Down", "Right")
    s.settle()
    s.key("Alt+o")
    s.wait("Calendar", "2027-01-20", "Town hall")
    s.settle()
    on_event(w, "2027-01-20", "Pump meeting")
    s.key("F6") if s.term != "vt100" else s.key("Alt+6")
    s.wait("meetings (1)", "Attendees")
    s.settle()

    def check(files):
        got = [gw_read(d) for n, d in files.items() if "/meetings/" in "/" + n and n.endswith(".gw")]
        need(len(got) == 1, "%d pages of notes" % len(got))
        text = [t for _, t in got[0]]
        need(text[0] == "Pump meeting, 2027-01-20" and any("10:00-11:30" in t and "Town hall" in t for t in text),
             "the page is %r" % text)

        def under(a, b):
            return [t for t in text[text.index(a) + 1:text.index(b)] if t]
        need([t.split(" <")[0] for t in under("Attendees", "Agenda")] == ["Bruno Baker", "Clara Carter", "Kenji Sato"],
             "the attendees are %r" % under("Attendees", "Agenda"))
        need(under("Agenda", "Notes") == ["The two offers", "Who digs the trench"], "the agenda is %r" % text)
        need(any("ask Jones for his price" in t for t in text), "what was typed is not there: %r" % text)
    w.evening(check)


@V8.step("what was there with Clara", "CD-11", full="the history of a contact")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.settle()
    s.palette("cards.find")
    s.wait("Argument:")
    s.type("Carter")
    s.key("Enter")
    s.wait("1 of 4")
    s.settle()
    w.bar("c", "h")             # Alt+C is the key of the settings everywhere
    d = w.dlg("DLG_CD_HISTORY", title="History: Clara Carter")
    s.wait("Enter opens the event", what=False, secs=120)
    s.settle()
    rows = [r for r in d.shown("ID_CD_HIST_LIST") if r]
    need(any("2027-01-20" in r and "Pump meeting" in r for r in rows), "the event is not there: %r" % rows)
    need(any("pumpmeet.gw" in r for r in rows), "the notes are not there: %r" % rows)
    need(any("offer.gw" in r for r in rows), "the letter is not there: %r" % rows)
    need(not any("Stocktaking" in r or "Permit" in r for r in rows), "what is hers? %r" % rows)
    d.line("ID_CD_HIST_LIST", "offer.gw")
    s.key("Enter")
    s.wait("offer.gw", "Clara Carter", "Dear")
    s.settle()
    s.key("Ctrl+F4")
    s.settle()
    s.palette("cards.open", "Last name")
    s.palette("cards.all")


@V8.step("hours, holidays and the next free time", "CL-14", full="free time and holidays")
def _(w):
    s = w.s
    cal(w)
    w.bar("l", "t")
    d = w.dlg("DLG_CL_OPTIONS")
    d.fill("ID_CL_O_FROM", "8:00")
    d.fill("ID_CL_O_TO", "16:30")
    d.mark("ID_CL_O_D4", False)             # Friday
    d.press("IDOK")
    w.bar("l", "h")
    s.wait("US federal holidays")
    s.settle()
    s.key("Enter")
    s.wait("hol-us.grf made")
    s.settle()
    new_event(w, "Staff meeting", "2027-01-19", "8:00", "9:15", to="Office")
    on_event(w, "2027-01-18", "Martin Luther King")
    # From Friday the 15th on: Friday is free, then the weekend, the
    # holiday, and on Tuesday the staff meeting.
    s.palette("cal.goto 2027-01-15", "2027-01-15")
    s.settle()
    s.key("f")
    s.wait("Minutes:")
    s.settle()
    s.type("90")
    s.key("Enter")
    d = w.dlg("DLG_CL_EVENT", title="New Event")
    need((d.shown("ID_CL_START"), d.shown("ID_CL_START_T"), d.shown("ID_CL_END_T")) == ("2027-01-19", "9:15", "10:45"),
         "not the next free time:\n%s" % s.screen)
    d.fill("ID_CL_TITLE", "Visit of the wells")
    d.press("IDOK")
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        ini = files[".gus/gus.ini"].decode()
        need("cal.hours=8:00-16:30" in ini and "cal.workdays=1234\n" in ini, "the settings are\n" + ini)
        got = listed(w, files, w.m.docs + "hol-us.grf", "2027-01-01", 365)
        for day, name in (("2027-01-01", "New Year"), ("2027-01-18", "Martin Luther"), ("2027-05-31", "Memorial Day"),
                          ("2027-07-04", "Independence"), ("2027-09-06", "Labor Day"), ("2027-11-25", "Thanksgiving")):
            need(re.search(day + r"[^\n]*" + name, got), "%s is not on %s:\n%s" % (name, day, got))
    w.evening(check)


@V8.step("the month, a day and the agenda for the board on the wall", "CL-7", full="printing")
def _(w):
    s = w.s
    cal(w)
    s.palette("cal.goto 2027-01-20", "2027-01-20")
    s.settle()
    for name, what, many in (("month.pdf", "MONTH", "2"), ("day.ps", "DAY", "1"), ("agenda.pdf", "AGENDA", "8")):
        s.menu("f", "p")
        d = w.dlg("DLG_CL_PRINT")
        d.radio("ID_CL_P_" + what)
        d.fill("ID_CL_P_COUNT", many)
        d.fill("ID_CL_P_FILE", name)
        d.press("IDOK")
        s.wait("Exported " + name, what=False, secs=600)
        s.settle()

    def check(files):
        need(pdf_pages(files["month.pdf"]) == 2, "%d pages for 2 months" % pdf_pages(files["month.pdf"]))
        jan, feb = pdf_text(files["month.pdf"]).split("\f")[:2]
        need("January 2027" in jan and "February 2027" in feb, "the months are wrong:\n" + jan)
        for t, page in (("Stocktaking", jan), ("Martin Luther", jan), ("Rent due", feb), ("17:30 Rota", feb)):
            need(t in page, "%r is not in the month:\n%s" % (t, page))
        need(ps_pages(files["day.ps"]) == 1, "the day has %d pages" % ps_pages(files["day.ps"]))
        rc, day = with_file(files["day.ps"], ".ps", lambda n: tool(["ps2ascii", n]))
        flat = " ".join(day.split())
        need("Wednesday" in flat and "Pump meeting" in flat and "Town hall" in flat and "Stocktaking" not in flat,
             "the day is\n" + day)
        text = pdf_text(files["agenda.pdf"])
        last = -1
        for day, t in (("2027-01-20", "Pump meeting"), ("2027-01-21", "Permit"), ("2027-01-29", "Board"),
                       ("2027-02-01", "Rent due"), ("2027-02-16", "Rota"), ("2027-02-25", "Board")):
            m = re.search(day + r"(?:(?!\d{4}-\d\d-\d\d)[\s\S])*?" + t, text)
            need(m and m.start() > last, "%s with %s is not in the agenda, or not in order:\n%s" % (day, t, text))
            last = m.start()
        need("Stocktaking" not in text, "the agenda begins too early:\n" + text)
    w.evening(check)


@V8.step("Ann is in Berlin, Kenji in Tokyo", "CL-10", full="time zones")
def _(w):
    zones(w)
    s = w.s
    cal(w)
    # The machine has the time of Greenwich, and it is some minutes past 8 there.
    w.bar("l", "t")
    d = w.dlg("DLG_CL_OPTIONS")
    d.press("ID_CL_O_CHANGE", "Find:")
    z = w.dlg("DLG_CL_ZONE")
    z.fill("ID_CL_Z_FIND", "berlin")
    s.wait("Europe/Berlin")
    z.press("IDOK")
    d.press("IDOK")
    new_event(w, "Call Kenji", "2027-01-14", "17:00", "17:30", to="Office", zone="tokyo")
    new_event(w, "Call New York", "2027-03-16", "9:00", "9:30", to="Office", zone="new york")
    on_event(w, "2027-01-14", "Call Kenji")
    s.wait("9:00-9:30", "Tokyo")
    # America has summer time since the 14th, Europe has it from the 28th on.
    on_event(w, "2027-03-16", "Call New York")
    s.wait("14:00-14:30", "New_York")
    s.key("t")
    s.settle()
    s.key("f")
    s.wait("Minutes:")
    s.settle()
    s.type("15")
    s.key("Enter")
    d = w.dlg("DLG_CL_EVENT", title="New Event")
    now = w.now() % 86400 // 60 + 60
    at = [int(x) for x in d.shown("ID_CL_START_T").split(":")]
    need(d.shown("ID_CL_START") == "2027-01-04" and now <= at[0] * 60 + at[1] <= now + 16,
         "it is %d:%02d in Berlin, and the next free time is\n%s" % (now // 60, now % 60, s.screen))
    d.close()
    s.key("Ctrl+W")
    s.wait("saved")

    def check(files):
        got = {r["title"]: r for r in grf_read(files[w.m.docs + "office.grf"])}
        for t, start, zone in (("Call Kenji", "2027-01-14 17:00", "Asia/Tokyo "),
                               ("Call New York", "2027-03-16 09:00", "America/New_York ")):
            need(got[t]["start"] == start and got[t]["zone"].startswith(zone), "%s is %r" % (t, got[t]))
    w.evening(check)


@V8.step("the reminder comes when it is time in Berlin", "CL-10", full="time zones")
def _(w):
    s = w.s
    cal(w)
    on_event(w, "2027-01-14", "Call Kenji")
    s.key("Enter")
    d = w.dlg("DLG_CL_EVENT")
    d.choose("ID_CL_REMIND", "at the start", 1)
    d.press("IDOK")
    s.key("Ctrl+W")
    s.wait("saved")
    s.settle(8.0)               # the reminders are made when all is quiet
    w.later_on(9 * 86400 + 86400 - 40)      # Thursday the 14th, 8:59:20 in Berlin
    s = w.s
    need(not s.sees("Call Kenji  9"), "the reminder is too early:\n%s" % s.screen)
    s.wait(lambda scr: "Call Kenji" in scr.row(scr.rows - 1), what=False, secs=90)
    now = w.now() % 86400
    need(8 * 3600 - 5 <= now <= 8 * 3600 + 65, "the reminder came at %d:%02d in Greenwich" % (now // 3600, now % 3600 // 60))
