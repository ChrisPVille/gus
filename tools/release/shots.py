#!/usr/bin/env python3
"""shots.py BUILDDIR [--only NAME] -- pictures of the program at work (make shots).

Runs BUILDDIR/release/gus on a terminal of its own with the documents of
samples/, goes to the screens listed in SESSIONS and keeps what the terminal
shows then: BUILDDIR/shots/NAME-LOOK.scr has the characters and attributes
(tests/screens/README.md), docs/images/screens/NAME-LOOK.svg and, if rsvg-convert is
installed, .png the picture. docs/SCREENS.md is the list of them. Every picture
is a screen the program painted; a screen that cannot be reached is an error,
left out and said at the end.

The looks: "mono" is a VT100 with the theme mono, "colour" an xterm with the
theme blue, which GUS chooses by itself there. The clock and the user are those
of the samples (env.sh).
"""
import argparse, os, shutil, subprocess, sys

sys.dont_write_bytecode = True          # nothing beside the sources
from session import Failed, Pty, Session, TOP

HOME = "/tmp/tester"            # it is in the pictures, so it has to be the same everywhere
OUT = os.path.join(TOP, "docs", "images", "screens")
LOOKS = {"mono": "vt100", "colour": "xterm"}


def desk(s, snap):
    s.wait("GUS Desk", "report.gw").settle(1)
    snap("desk-home", "Desk: the home window; a marked letter goes to its program")
    s.run("desk.files").wait("File Manager").settle()
    snap("desk-files", "Desk: the file manager")
    s.run("desk.settings").wait("Settings", "Theme")
    snap("desk-settings", "Settings")
    s.key(*["Tab"] * 4).key(" ").wait("WordStar")
    snap("settings-keys", "Settings: the key maps to choose from")
    s.key("Esc", "Esc").key("Palette").wait("Command Palette").type("print")
    snap("palette", "The command palette, after typing \"print\"")
    s.key("Esc")
    s.run("desk.home").key("Help").settle()
    snap("help", "Help on the home window")
    s.run("window.close")
    s.run("desk.search").wait("Find in Files").type("tank").key("Enter").settle(1)
    snap("find-in-files", "Find in Files: all places with the word \"tank\"")


def write(s, snap):
    s.wait("The Garden in Its First Year", "INS").settle(3)
    snap("write-text", "Write: a report with two suggestions and a comment")
    s.key("Alt+t").settle()
    snap("write-menu", "Write: a menu")
    s.key("Esc")
    s.run("edit.find", "twenty beds").settle(1)
    snap("write-letters", "Write: the last line names the formatting of the selected words, b for bold")
    s.run("view.marks").settle(1)
    snap("write-marks", "Write: Show Marks, with the formatting as tags in the text")
    s.run("view.marks").run("edit.top").settle(1)
    s.key("Alt+f", "e").wait("Export")
    snap("write-export", "Write: the export dialog")
    s.key("Esc")
    s.run("note.list").wait("Comments and Suggestions")
    snap("write-comments", "Write: comments and suggestions")
    s.key("Esc").run("file.print").wait("Print as")
    snap("write-print", "Write: the print dialog")
    s.key("Esc").run("file.preview").settle(1.5)
    snap("write-preview", "Write: the pages as they will be printed")


def table(s, snap):
    s.wait("The Garden in Its First Year", "INS").settle(1)
    s.run("edit.find", "quarter of all hours").run("edit.end")
    s.key("Alt+t", "t", "n").wait("Rows:")
    snap("write-newtable", "Write: putting in a table")
    s.key("Esc").run("edit.find", "Together").settle(1)
    snap("write-table", "Write: a table with a sum, and one linked to a workbook")


def printing(s, snap):
    s.wait("The Garden in Its First Year", "INS").settle(1)
    s.run("file.print").wait("Print as").key("Enter").settle(1.5)
    s.run("file.export", "report.pdf").settle(1.5).key("Down").settle(1)
    s.run("desk.queue").wait("Print Queue", "thesis").settle()
    snap("print-queue", "Desk: the print queue; what the spooler says is made up")
    s.key("Esc").run("desk.notices").wait("Notifications").settle()
    snap("notifications", "Desk: what has been finished in this session")
    s.key("Esc")


def change_one(s, snap):
    s.wait("The Garden in Its First Year", "INS").settle(1)
    s.run("edit.find", "Five beds belong").run("edit.end").type(" and its three classes")
    s.key("Save").settle(1.5)


def change_two(s, snap):
    s.wait("The Garden in Its First Year", "INS").settle(1)
    s.run("edit.find", "Nine beds are mixed").type("Eight beds are mixed")
    s.key("Save").settle(1.5)
    s.run("file.versions").wait("Versions", "nella").key("Down", "Down")
    s.key("Alt+m").settle(1.5)
    s.run("edit.find", "three classes").settle(1)
    snap("write-compare", "Write: compared with an earlier version, with who changed it and when")


def linear(s, snap):
    s.wait("A1: Garden budget").settle(1)
    s.key(*["Down"] * 9).key("Right", "Right", "Right", "Right", "Right")
    s.key("\x1e").settle(1)
    snap("calc-linear", "Calc in linear mode, line by line for a screen reader")


def calc(s, snap):
    s.wait("READY", "Garden budget").run("edit.goto", "F10").settle()
    snap("calc-sheet", "Calc: a budget with formulas")
    s.run("calc.chart.list").settle(1)
    if not s.screen.shows("Chart 1"):
        s.fail("no chart")
    if s.screen.shows("Close"):         # the list; Enter shows the first one
        s.key("Enter").settle(1)
    snap("calc-chart", "Calc: a chart of the sheet")
    s.key("Alt+f", "e").wait("Export").key("Down", "Down").wait("budget.bmp")
    snap("calc-export", "Calc: exporting a chart as a picture")
    s.key("Esc")


def helper(s, snap):
    # It comes half a second after the last key.
    s.wait("READY", "Garden budget").run("edit.goto", "H10").type("=SU").wait("SUM(number").settle(1)
    snap("calc-helper", "Calc: after a pause in a formula the helper lists functions; Enter still enters what was typed")
    s.key("Down").settle(1)
    snap("calc-helper-chosen", "Calc: Down goes into the list, and now Enter takes the function")
    # One Esc closes the box and one drops the entry; on a VT100 each is typed twice.
    s.key(*["Esc"] * (4 if s.term == "vt100" else 2)).settle(1)


def accents(s, snap):
    s.wait("Create it?").key("Enter").wait("INS")
    for text, signs in (("The caf", "e'"), (" of Zo", 'e"'), (" and ", "A*"), ("se opens in May. Cr", "e`"),
                        ("me br", "u^"), ("l", "e'"), ("e is on the menu, at 4 ", "e=")):
        s.type(text).key("Ctrl+]").type(signs)
    s.type(" a piece.").run("edit.top").key(*["Right"] * 7).settle(1)
    snap("write-accents", "Write: accents typed with Compose; what the terminal lacks is underlined and named on the last line")
    s.key("Save").settle(1.5)


def lost(s, snap):
    s.wait("INS").type("Minutes of the meeting in the tool shed, not saved yet.").settle(4)
    return True                 # the session is killed


def unsaved(s, snap):
    s.wait("GUS Desk", "unsaved").settle(1)
    snap("desk-unsaved", "Desk: after a crash, with a document that was never saved")
    s.run("desk.unsaved").settle(1)
    snap("unsaved-list", "Desk: the unsaved documents, to open or discard")
    s.key("Esc")


def show(s, snap):
    s.wait("The Garden Next Year").settle(1)
    snap("show-outline", "Show: a deck as an outline")
    s.run("show.list").wait("1  The Garden").run("edit.down").settle(1)
    snap("show-list", "Show: the list of slides")
    s.run("show.present").settle(1)
    snap("show-title", "Show: presenting, the title")
    s.key("2", "Enter", " ", " ", " ").settle(1)
    snap("show-slide", "Show: presenting, a slide with bullets")
    s.key("4", "Enter", " ").settle(1)
    snap("show-chart", "Show: presenting, a slide with a chart")
    s.key("5", "Enter", " ").settle(1)
    snap("show-table", "Show: presenting, a slide with a table from a workbook")
    s.key("Esc")


def cal(s, snap):
    s.wait("October", "*16 Garden").settle(1)
    snap("cal-month", "Cal: a month")
    s.key("w").settle(1)
    snap("cal-week", "Cal: a week")


def cards(s, snap):
    s.wait("Ambrose").settle(1).key("Down", "Down")
    snap("cards", "Cards: the list and a card")


def plan(s, snap):
    s.wait("Build the third").settle(1)
    snap("plan-list", "Plan: the tasks as a list")
    s.key("2").settle()
    snap("plan-outline", "Plan: tasks with their subtasks")
    s.key("3").settle()
    snap("plan-board", "Plan: the board")
    s.key("4").settle()
    snap("plan-chart", "Plan: the tasks along the days")


def notes(s, snap):
    s.wait("Compost").settle(1).type("water").settle(1)
    snap("notes", "Notes: those with the word \"water\"")


# (function, arguments of gus, columns, rows)
SESSIONS = (
    (write, ("write", "report.gw"), 80, 24),
    (table, ("write", "report.gw"), 80, 24),
    (calc, ("calc", "budget.gc"), 80, 24),
    (helper, ("calc", "budget.gc"), 80, 24),
    (linear, ("--linear", "calc", "budget.gc"), 80, 24),
    (show, ("show", "deck.gs"), 80, 24),
    (cal, ("cal",), 80, 24),
    (cards, ("cards",), 80, 24),
    (plan, ("plan",), 80, 24),
    (notes, ("notes",), 80, 24),
    (desk, (), 80, 24),         # after the others: it shows what they opened
    (printing, ("write", "report.gw"), 80, 24),
    (change_one, ("write", "report.gw"), 80, 24),
    (change_two, ("write", "report.gw"), 80, 24),
    (accents, ("write", "cafe.gw"), 80, 24),
)
# Who works in a session and when, if not the one of env.sh: the day before, and
# that morning.
USERS = {change_one: {"REL_USER": "nella", "REL_TIME": "1791825600"},
         change_two: {"REL_USER": "corbin", "REL_TIME": "1791878700"}}


def wide(s, snap):
    s.wait("October", "Board").settle(1)
    snap("wide-cal", "Cal on a terminal of 132 columns and 43 lines")


WIDE = ((wide, ("cal",), 132, 43),)
# At the end: every program tells of the document that the first one leaves.
CRASH = ((lost, ("write",), 80, 24), (unsaved, (), 80, 24))


def make_home():
    """The samples as a user would have them."""
    try:
        os.mkdir(HOME)
    except FileExistsError:
        sys.exit("shots: %s is there already; remove it if nothing needs it" % HOME)
    samples = os.path.join(TOP, "samples")
    for d in ("garden", "gus/notes", "tmp"):
        os.makedirs(os.path.join(HOME, d))
    for f in ("report.gw", "budget.gc", "deck.gs"):
        shutil.copy(os.path.join(samples, f), os.path.join(HOME, "garden", f))
    for f, to in (("contacts", "cards"), ("calendar", "cal"), ("plan", "plan")):
        shutil.copy(os.path.join(samples, f + ".grf"), os.path.join(HOME, "gus", to + ".grf"))
    # What the spooler would say: printing goes nowhere.
    os.mkdir(os.path.join(HOME, ".gus"))
    with open(os.path.join(HOME, "tmp", "jobs"), "w") as f:
        f.write("Rank   Owner      Job  Files          Total Size\n"
                "active corbin     41   thesis.ps      1234567 bytes\n"
                "1st    tester     42   report.gw      25114 bytes\n")
    with open(os.path.join(HOME, ".gus", "gus.ini"), "w") as f:
        f.write("print.list=echo laser is ready; cat %s/tmp/jobs\n" % HOME)
    shutil.copytree(os.path.join(samples, "notes"), os.path.join(HOME, "gus", "notes", "general"))


def environment(build):
    """What env.sh sets, but with the home directory of the pictures."""
    text = subprocess.run(["sh", "-c", '. "$0" "$1" && env', os.path.join(TOP, "tools/release/env.sh"),
                           build], env={"PATH": os.environ["PATH"], "H": HOME},
                          capture_output=True, text=True, check=True).stdout
    env = dict(l.split("=", 1) for l in text.splitlines() if "=" in l)
    env["GUSLPR"] = "cat > /dev/null; :"
    env["LD_PRELOAD"] = os.path.join(build, "release", "relshim.so")
    return env


def take(build, env, look, sessions, only, shots, missing):
    """Runs the sessions on one terminal. Adds (name, title, size) to shots."""
    for run, args, cols, rows in sessions:
        line = Pty([os.path.join(build, "release", "gus")] + list(args),
                   os.path.join(HOME, "garden"),
                   dict(env, TERM=LOOKS[look], **USERS.get(run, {})), cols, rows)
        s = Session(line, LOOKS[look], cols, rows, quiet=0.25)
        s.term = LOOKS[look]

        def snap(name, title):
            if only and only not in name:
                return
            base = "%s-%s" % (name, look)
            with open(os.path.join(build, "shots", base + ".scr"), "w") as f:
                f.write(s.screen.dump())
            with open(os.path.join(OUT, base + ".svg"), "w") as f:
                f.write(s.screen.svg("GUS: " + title))
            shots.setdefault(name, (title, cols, rows, []))[3].append(look)
        try:
            if not run(s, snap):
                s.leave()
        except Failed as e:
            missing.append("%s, %s: %s" % (run.__name__, look, e))
        finally:
            line.close()


# What a picture needs said beside it.
NOTES = {
    "cal-month":
        "On a screen smaller than 120 x 40 each day has a strip behind its number: six signs for the two\n"
        "hours from 8:00, 10:00 and so on to 18:00, `.` free, `:` partly taken, `#` taken for an hour and a\n"
        "half or more (a shade and a solid block where the terminal has colours, and on a PC). Under it are\n"
        "the events or, if they do not all fit, how many there are: `2 all day`, `5 timed`, `+4 timed`.",
}


def index(shots, version, png):
    ext = "png" if png else "svg"
    o = ["# Screens of GUS %s" % version, "",
         "Made by `make shots` (tools/release/shots.py); do not edit. Each picture is what the program",
         "sent to a terminal, taken from a running session of the build for the host with the documents",
         "of `samples/`. On the left a VT100 with the theme mono, on the right an xterm with the",
         "theme blue. The same pictures as SVG lie beside them in `docs/images/screens/`.", ""]
    for name, (title, cols, rows, looks) in shots.items():
        o += ["## " + title, ""]
        if cols > 80:
            o += ["%d columns, %d lines." % (cols, rows), ""]
        if name in NOTES:
            o += [NOTES[name], ""]
        o += [" ".join('<img src="images/screens/%s-%s.%s" width="%s" alt="%s">' % (
            name, look, ext, "49%" if len(looks) > 1 else "100%", title.replace('"', "&quot;") + ", " + look)
            for look in looks), ""]
    with open(os.path.join(TOP, "docs", "SCREENS.md"), "w") as f:
        f.write("\n".join(o).rstrip() + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--only", help="only pictures with this in their name; the list stays as it is")
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    if not a.only:
        shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(os.path.join(build, "shots"), exist_ok=True)
    shots, missing = {}, []
    for look in LOOKS:
        make_home()
        try:
            env = environment(build)
            take(build, env, look, SESSIONS, a.only, shots, missing)
            if look == "colour":
                take(build, env, look, WIDE, a.only, shots, missing)
            take(build, env, look, CRASH, a.only, shots, missing)
        finally:
            shutil.rmtree(HOME)
    png = shutil.which("rsvg-convert")
    if png:
        for name, (_, _, _, looks) in shots.items():
            for look in looks:
                base = os.path.join(OUT, "%s-%s" % (name, look))
                subprocess.run([png, "-o", base + ".png", base + ".svg"], check=True)
    if not a.only:
        with open(os.path.join(TOP, "VERSION")) as f:
            index(shots, f.read().strip(), png)
    print("shots: %d screens, %d pictures" % (len(shots), sum(len(x[3]) for x in shots.values())))
    for m in missing:
        print("MISSING " + m)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
