#!/usr/bin/env python3
"""smoke.py -- runs the real gus program on a target and uses it.

    smoke.py host|cmmc|dos|room BUILDDIR

BUILDDIR is what B= says (build); the session works in BUILDDIR/smoke. The
program runs on a terminal (host: a pty; cmmc: the console of NetBSD in the
emulator; dos: a pty under emu2). On the ptys the rig has the program's clock in its hand
(vpty.py): its pauses cost no time. Keys are sent when a text has appeared, and what the program
sends is shown on a small terminal model. It must open the file manager, view
a file and leave with status 0 and the terminal as it was. On DOS another
session goes through Write, Find, Print and the file manager, for the overlays.
room checks the memory budget of GUS.EXE, and opens all programs with little memory.
--show prints every screen.
"""
import argparse, codecs, concurrent.futures, os, re, shutil, sys, termios, time

sys.dont_write_bytecode = True          # nothing beside the sources
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import simrun, vpty

class Screen:
    """As much of a VT100 and of a colour terminal as GUS and emu2 use."""

    def __init__(self, cols, rows):
        self.cols, self.rows = cols, rows
        self.cell = [[" "] * cols for _ in range(rows)]
        self.x = self.y = 0
        self.top, self.bot = 0, rows - 1
        self.sgr = ""               # attributes in effect
        self.wrap = True
        self.graphics = False       # SO is in effect
        self.unknown = set()
        self.text = codecs.getincrementaldecoder("utf-8")("replace")
        self.rest = ""
        self.reply = b""           # what the terminal says to a question

    def row(self, y):
        return "".join(self.cell[y]).rstrip()

    def shows(self, s):
        """Whether a text is on the screen, letter for letter unless it is a Name."""
        if isinstance(s, State):
            return re.search(r"(^| )%s$" % re.escape(s), self.row(self.rows - 1)) is not None
        if isinstance(s, Name):
            return any(s.lower() in self.row(y).lower() for y in range(self.rows))
        return any(s in self.row(y) for y in range(self.rows))

    def __str__(self):
        return "\n".join("|%-*s|" % (self.cols, self.row(y)) for y in range(self.rows))

    def scroll(self, n):
        for _ in range(abs(n)):
            if n > 0:
                del self.cell[self.top]
                self.cell.insert(self.bot, [" "] * self.cols)
            else:
                del self.cell[self.bot]
                self.cell.insert(self.top, [" "] * self.cols)

    def feed(self, data):
        s = self.rest + self.text.decode(data)
        i = 0
        while i < len(s):
            c = s[i]
            if c == "\033":
                m = re.compile(r"\033(?:\[([?><]?)([\d;]*)([@-~])|([()])(.)|([0-9A-Z=>]))").match(s, i)
                if not m:
                    if len(s) - i < 24:
                        break       # the end is still to come
                    self.unknown.add(s[i:i + 6])
                    i += 1
                    continue
                self.escape(m)
                i = m.end()
                continue
            i += 1
            if c == "\r":
                self.x = 0
            elif c == "\n":
                self.down()
            elif c == "\b":
                # After a character in the last column the cursor still is on it.
                self.x = max(min(self.x, self.cols - 1) - 1, 0)
            elif c == "\016":
                self.graphics = True
            elif c == "\017":
                self.graphics = False
            elif c >= " ":
                if self.x == self.cols and self.wrap:
                    self.x = 0
                    self.down()
                self.x = min(self.x, self.cols - 1)
                self.cell[self.y][self.x] = self.drawn("#" if self.graphics and c >= "_" else c)
                self.x += 1
        self.rest = s[i:]

    def drawn(self, c):
        """What a cell keeps of a character; the gates note its attributes, too."""
        return c

    def down(self):
        if self.y == self.bot:
            self.scroll(1)
        elif self.y < self.rows - 1:
            self.y += 1

    def escape(self, m):
        private, args, final, _, _, short = m.groups()
        if short:
            if short == "M":
                if self.y == self.top:
                    self.scroll(-1)
                else:
                    self.y = max(self.y - 1, 0)
            elif short in "DE":
                self.down()
            return
        if final is None:
            return
        n = [int(a) if a else 0 for a in args.split(";")]
        one = max(n[0], 1)
        self.x = min(self.x, self.cols - 1)
        if private:
            if n[0] == 7:
                self.wrap = final == "h"
        elif final in "Hf":
            self.y = min(one, self.rows) - 1
            self.x = min(max(n[1] if len(n) > 1 else 1, 1), self.cols) - 1
        elif final in "ABCD":
            dx, dy = {"A": (0, -1), "B": (0, 1), "C": (1, 0), "D": (-1, 0)}[final]
            self.x = min(max(self.x + dx * one, 0), self.cols - 1)
            self.y = min(max(self.y + dy * one, 0), self.rows - 1)
        elif final == "K" and n[0] == 0:
            self.cell[self.y][self.x:] = [" "] * (self.cols - self.x)
        elif final == "J" and n[0] in (0, 2):
            first = self.y + 1 if n[0] == 0 else 0
            if n[0] == 0:
                self.cell[self.y][self.x:] = [" "] * (self.cols - self.x)
            for y in range(first, self.rows):
                self.cell[y] = [" "] * self.cols
        elif final == "m":
            self.sgr = "" if args in ("", "0") else self.sgr + args
        elif final == "r":
            self.top = one - 1
            self.bot = (n[1] if len(n) > 1 and n[1] else self.rows) - 1
            self.x = self.y = 0
        elif final == "b" and self.x > 0:   # the last character again
            end = min(self.x + one, self.cols)
            self.cell[self.y][self.x:end] = [self.cell[self.y][self.x - 1]] * (end - self.x)
            self.x = end
        elif final == "X":                  # erases, the cursor stays
            end = min(self.x + one, self.cols)
            self.cell[self.y][self.x:end] = [" "] * (end - self.x)
        elif final == "n" and n[0] == 6:    # where is the cursor?
            self.reply += b"\033[%d;%dR" % (self.y + 1, min(self.x, self.cols - 1) + 1)
        elif final == "c":                  # what are you? A VT220
            self.reply += b"\033[?62;1;2;6c"
        elif final not in "hl":
            self.unknown.add(m.group(0)[1:])

class Name(str):
    """A file name: DOS has it in capitals, and so has the viewer everywhere."""

class State(str):
    """The state of the document at the end of the last line: "Saved" there is
    neither the message "Saved ..." nor "Not saved"."""

class Gone(str):
    """In the place of a text: one that must not be on the screen (any more).
    What a dialog or a box shows, for its end is what a step has to wait for,
    not a message in the status line, which goes by itself."""

class Smoke:
    """Sends the keys of a step when its text is on the screen. A step is
    (text, keys); text may be a tuple of texts that must all be there, or gone. A
    string between the steps names the part of the session that begins:
    parts gets it with what tell() returns then."""

    def __init__(self, screen, steps, write, show, tell=lambda: 0):
        self.screen, self.steps, self.write = screen, list(steps), write
        self.tell, self.parts = tell, []
        self.show, self.raw, self.quiet = show, b"", 0

    def output(self, data):
        self.raw += data
        self.screen.feed(data)
        if self.screen.reply:
            self.write(self.screen.reply)
            self.screen.reply = b""
        if data:
            self.quiet = 0
            return
        # Silent for a moment: the program waits for a key.
        self.quiet += 1
        if not self.steps or self.quiet < 2:
            return
        if isinstance(self.steps[0], str):
            self.parts.append((self.steps.pop(0), self.tell()))
        want, keys = self.steps[0]
        if all(self.screen.shows(t) != isinstance(t, Gone) for t in ((want,) if isinstance(want, str) else want)):
            if self.show:
                print(self.screen, "\n%r" % (keys,), flush=True)
            self.steps.pop(0)
            self.quiet = 0
            self.write(keys)

    def failed(self, status):
        """Reports what went wrong. Returns 1 if anything did."""
        bad = []
        if self.steps:
            bad.append("never saw %r" % (self.steps[0][0],))
        if status != 0:
            bad.append("exit status %d" % status)
        if self.screen.sgr or not self.screen.wrap or self.screen.graphics or \
           (self.screen.top, self.screen.bot) != (0, self.screen.rows - 1):
            bad.append("the terminal was not put back in order")
        if self.screen.unknown:
            bad.append("unknown sequences %s" % sorted(self.screen.unknown))
        for b in bad:
            print("smoke: " + b)
        if bad:
            print(self.screen)
        return 1 if bad else 0

NOTES = "Notes for the smoke test\nsecond line of the notes\n"

def scenario(k):
    """Home, file manager, viewer, File menu, Exit."""
    return [
        (("GUS Desk", "Recent documents", "(none)"), k["files"]),
        (("File Manager", Name("notes.txt"), Name("letters")), b"not"),
        ("entries", k["view"]),
        ((Name("View NOTES.TXT"), "second line of the notes", "bytes"), b"h"),
        (("4E 6F 74 65 73", "00000010"), b"q"),
        (Name("letters"), k["menu"]),
        (("Open Entry", "Exit"), b"x"),
    ]

# Only on Unix: a command of the system on the whole screen, and back.
RUN = [
    (("GUS Desk", "Recent documents"), b"\033r"),
    ("Run Command", b"echo smoke-$((40+2))\r"),
    (("smoke-42", "Press any key"), b" "),
]

VT = {"files": b"\033a", "view": b"\0333", "menu": b"\033OP", "add": b"\x0e",
      "palette": b"\033OS", "list": b"\0330", "chart": b"\033b", "sug": b"\033#", "save": b"\033-"}
PC = {"files": b"\033a", "view": b"\033OR", "menu": b"\033[21~",
      "add": b"\x0e", "save": b"\x13", "palette": b"\033[21;3~",
      "list": b"\033[21~\033wl", "chart": b"\033b",
      "sug": b"\033[21~\033lus"}      # emu2 cannot send Alt+Shift+3

# Every module is opened and used a little, on all targets.
def modules(k):
    return [
        "Write",
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Write"), b"\r"),
        ("INS", b"Some words."),
        "Calc",
        ("Some words.", b"\033g"),
        ("Recent documents", b"\x0e"),
        (("New Document", "Calc"), b"\033[B\r"),
        ("READY", b"12\r"),
        ("A2", b"30\r"),
        ("A3", b"=A1+A2\r"),
        "Cards",
        (("A4", "42"), b"\033g"),
        ("Recent documents", b"\x0e"),
        (("New Document", "Cards"), b"\033[B\033[B\r"),
        ("0 of 0", k["add"]),
        ("New Contact", b"Smith\r"),
        "Notes",
        ("1 of 1", k["palette"]),
        ("Command Palette", b"notes.open\r"),
        ("No notes yet", b"\x0e"),
        ("Title:", b"Idea\r"),
        ("IDEA", b"Buy a stamp."),
        "search and viewer",
        ("a stamp.", b"\033\\"),
        ("Find in Files", b"second line\r"),
        (Name("notes.txt"), k["view"]),
    ]
# From window to window: the list numbers them, the one used last first.
def switching(k):
    steps, seen = [], ("second line of the notes", "bytes")
    a = 5                       # the row of the next number in Calc is a - 1
    for n, (write, calc, cards) in enumerate((("7", "7", "6"), ("3", "3", "3"), ("3", "3", "3"))):
        words = "Round %d." % (n + 1)
        steps += ["to Write, %d" % (n + 1),
                  (seen, k["list"]), ("Untitled 1", write.encode()),
                  ("INS", words.encode()),
                  "more in Write", (words, b"More%d words." % n),
                  "to Calc, %d" % (n + 1),
                  ("More%d words." % n, k["list"]), ("Workbook 1", calc.encode()),
                  ("READY", b"7%d\r" % n), (("A%d" % a, "7%d" % n), b"=A3+%d\r" % n),
                  "more in Calc",
                  (("A%d" % (a + 1), "%d" % (42 + n)), b"9%d\r" % n),
                  (("A%d" % (a + 2), "9%d" % n), b"=A2*2+A3+%d\r" % n),
                  "to Cards, %d" % (n + 1),
                  (("A%d" % (a + 3), "%d" % (102 + n)), k["list"]), ("cards.grf", cards.encode()),
                  ("1 of 1", b"\033[B"),
                  "more in Cards", ("1 of 1", b"\033[A")]
        a += 4
        seen = "1 of 1"
    return steps

# On DOS background work waits until no key has come for 2 s (tui_resting()), which
# switching() never grants it. So here the user rests: the pages are counted and
# the record index is made, and after that typing must not load anything, either.
REST = [("", b"")] * 30         # about 0.2 s each

def resting(k):
    return ["to Write, 4", ("1 of 1", k["list"]), ("Untitled 1", b"3"), ("INS", b"Rest.")] + \
        ["rest in Write"] + REST + \
        ["more after a rest in Write", ("Rest.", b"Typed again."),
         "to Calc, 4", ("Typed again.", k["list"]), ("Workbook 1", b"3"),
         ("READY", b"81\r"), (("A17", "81"), b"=A3+5\r")] + \
        ["rest in Calc", (("A18", "47"), b"")] + REST + \
        ["more after a rest in Calc", ("READY", b"95\r"), (("A19", "95"), b"=A2*2+A3+5\r"),
         "to Cards, 4", (("A20", "107"), k["list"]), ("cards.grf", b"3"), ("1 of 1", b"\033[B")] + \
        ["rest in Cards"] + REST + \
        ["more after a rest in Cards", ("1 of 1", b"\033[A")]

LEAVE = [
    "leaving",
    ("1 of 1", b"\033x"),
    (("Save the changes", "Workbook"), b"n"),
    (("Save the changes", "Untitled"), b"n"),
]

# Plan, in a session of its own: tasks in one line, a subtask, the four views,
# pages, save.
FULL = 1                        # a step for a requirement marked "Full"

def without(k, steps):
    """The steps without those marked FULL, which the DOS edition lacks; what
    follows such a step waits for the text before it."""
    return [s[:2] for s in steps if len(s) == 2 or k is not PC]

def plan(k):
    return without(k, [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Plan"), b"p\r"),
        (("2 Outline", "0 of 0"), k["add"]),
        ("New Task", b"Paint the fence /+3 !high @Home\r"),
        (("[ ] ! Paint the fence", "1 of 1"), b"2"),
        (("Open tasks", "1 of 1"), k["add"]),
        ("New Task", b"Buy a brush /tomorrow\r"),
        (("[ ] Buy a brush", "2 of 2"), b"\033'"),
        ("  [ ] Buy a brush", b" "),
        ("1 of 2", b"3"),
        (("To do (1)", "Done (1)", "Buy a brush"), b"4"),
        (("[ ] ! Paint", "Title"), b"\x10", FULL),
        (("Print", "Chart"), b"\033fPLAN.PS\r", FULL),
        (("1 of 2", Gone("Or file")), k["save"]),
        (State("Saved"), b"\033x"),
    ])

# A document that was never saved, in a session that is killed: the home window
# has it again. The same in Calc when the line is lost: gus calc offers it itself.
LOST = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", b"Nearly lost."),
    ("Nearly lost.", b""),
]

def found(k):
    return [
        ("1 unsaved document from last time", k["palette"]),
        ("Command Palette", b"desk.unsaved\r"),
        (("GUS ended before", "Write"), b"\r"),
        (("GUS ended without saving Untitled 1", "restored"), b"\r"),
        (("Nearly lost.", Gone("restored")), b"\033x"),
        (("Save the changes", "Untitled 1"), b"n"),
    ]

LOST_CALC = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Calc"), b"\033[B\r"),
    ("READY", b"4711\r"),
    ("4711", b""),
]

FOUND_CALC = [
    (("GUS ended before", "Calc"), b"\r"),
    (("GUS ended without saving Workbook 1", "restored"), b"\r"),
    # The helper of the entry line comes by itself after a pause, and follows.
    (("4711", Gone("restored")), b"=SUM"),
    ("SUM(number, ...)", b"\t"),
    ("number: a number, or cells", b"4000,58)\r"),
    ("4058", b"\033x"),
    (("Save the changes", "Workbook 1"), b"n"),
]

NONE_LEFT = [
    (("GUS Desk", "Recent documents", Gone("from last time")), b"\033x"),
]

def printed(d, file):
    """Whether a session has written its pages."""
    for name in os.listdir(d):
        if name.lower() == file:
            with open(os.path.join(d, name), "rb") as f:
                data = f.read()
            if data.startswith(b"%!PS") and b"%%EOF" in data[-16:]:
                return True
    print("smoke: %s is not a complete PostScript file" % file)
    return False

# Show, in a session of its own: an outline typed, the slide, the list, a
# presentation, its pages, save.
def slides(k):
    return [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Show"), b"s\r"),
        (("Type the title, Enter for bullets", "INS"), b"Pumps\rThe year"),
        ("The year", b"\033i"),
        ("2/2", b"Sales\rOne point\rmore of it"),
        ("more of it", b"\t"),
        ("- more of it", b"\033i"),
        ("3/3", b"Outlook\rGood"),
        ("Good", k["palette"]),
        ("Command Palette", b"show.list\r"),
        (("Pumps", "Sales", "3  Outlook"), b"\033[A"),
        (("One point", "more of it"), k["palette"]),
        ("Command Palette", b"show.present\r"),
        ("The year", b" "),
        ("2/3", b" "),
        (("One point", "more of it"), b"3\r"),
        ("3/3", b"q"),
        ("3  Outlook", k["palette"]),
        ("Command Palette", b"file.export\r"),
        ("Argument", b"SHOW.PS\r"),
        (("Good", Gone("Argument")), k["save"]),
        ("Save", b"TALK.GS\r"),
        (("TALK.GS", "Good", Gone("File name")), b"\033x"),
    ]

# Charts, in a session of their own: one of cells in Calc and its page, one on a
# slide.
def charts(k):
    return [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Calc"), b"\033[B\r"),
        ("READY", b"12\r"),
        ("A2", b"30\r"),
        ("A3", k["chart"]),
        (("Cells:", "Legend"), b"\r"),
        (("Chart 1 of Sheet1", "30", "20", "10"), k["palette"]),
        ("Command Palette", b"file.export\r"),
        ("Argument", b"CHART.PS\r"),
        (("Chart 1 of Sheet1", "15"), b"\033g"),   # not the message, as above
        ("Recent documents", b"\x0e"),
        (("New Document", "Show"), b"s\r"),
        (("Type the title, Enter for bullets", "INS"), b"Pumps"),
        ("Pumps", b"\033i"),
        ("2/2", b"Sales"),
        ("Sales", k["palette"]),
        ("Command Palette", b"show.layout\r"),
        ("Argument", b"chart\r"),
        (("Chart", "Sales"), b"\rchart kind=bar labels=\"May;Jun\" v1=120;150"),
        ("v1=120;150", k["palette"]),
        ("Command Palette", b"show.slide\r"),
        (("May", "Jun", "150", "100"), b"\033x"),
        (("Save the changes", "Untitled"), b"n"),
        (("Save the changes", "Workbook"), b"n"),
    ]

# Suggestions, in a session of their own: made in Write, listed, one rejected,
# the rest accepted, its pages.
def suggesting(k):
    return [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Write"), b"\r"),
        ("INS", b"The mill stood."),
        ("The mill stood.", k["sug"]),
        ("SUG", b" Long ago."),
        ("stood. Long ago.", b"\rNever."),
        ("Never.", k["palette"]),
        ("Command Palette", b"note.list\r"),
        (("Comments and Suggestions", "Insert"), b"\033"),
        ("Never.", k["palette"]),
        ("Command Palette", b"file.export\r"),
        ("Argument", b"SUGG.PS\r"),
        ("Never.", k["palette"]),
        ("Command Palette", b"sug.reject\r"),
        ("SUG", b"Always."),
        ("Always.", k["palette"]),
        ("Command Palette", b"sug.acceptall\r"),
        ("Argument", b"*\r"),
        ("SUG", b" Then."),         # not the message: it goes by itself
        ("Always. Then.", k["sug"]),
        ("INS", b"\033x"),
        (("Save the changes", "Untitled"), b"n"),
    ]

# A packet for another machine, merging it, and the usage statistics.
def exchange(k):
    return without(k, [
        (("GUS Desk", "Recent documents"), k["files"]),
        (("File Manager", Name("notes.txt"), Name("letters")), b"not"),
        ("entries", k["palette"]),
        ("Command Palette", b"sync.export\r"),
        ("For which machine", b"Office\r"),
        (Name("office.gsp"), b"\r"),
        (("Summary", "is in the packet"), b"\r"),
        (Name("letters"), b"off"),
        (Name("office.gsp"), b"\r"),
        (("Merge Changes", "New documents go to"), b"\033"),
        (Name("letters"), k["palette"], FULL),
        ("Command Palette", b"stats.show\r", FULL),
        (("Usage Statistics", "app.palette", "Nothing leaves this machine"), b"\033", FULL),
        (Name("letters"), b"\033x"),
    ])

# Cal, in a session of its own: two events of today, one of them every week, the
# views, pages, undo, save.
def calendar(k):
    return without(k, [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Cal"), b"\033[B\033[B\033[B\r"),
        ("0 events", k["add"]),
        ("New Event", b"Dentist\r"),
        (("Dent", "1 event"), k["add"]),
        ("New Event", b"Yoga\033h"),
        ("Repeat", b"\033v2\r"),
        ("every 2 weeks", b"\r"),
        ("2 events", b"d"),
        (("Dentist", "Yoga"), b"\033[B"),
        ("every 2 weeks", b"a"),
        (("Dentist", "Yoga"), b"\x10", FULL),
        (("Print Calendar", "How many"), b"\033m\033fCAL.PS\r", FULL),
        (("Dentist", Gone("Or file")), k["save"]),   # it may be saved already
        (("Dentist", State("Saved")), b"\033x"),
    ])

# Only on the host: the key maps and the line.
def saving(save, close, leave, note="Recent documents"):
    """Writes, saves, closes and leaves by these keys."""
    return [
        (("GUS Desk", "Recent documents"), b"\x0e"),
        (("New Document", "Write"), b"\r"),
        ("INS", b"Dear Ada,"),
        ("Dear Ada,", save),
        ("File name", b"ADA.GW\r"),
        ((Name("ada.gw"), "Dear Ada,", Gone("File name")), close),
        (("Recent documents", Name("ada.gw"), note, Gone("Dear Ada,")), leave),
    ]

# The first session on a terminal without Alt says so, for some seconds: the
# emulator of the CMMC-68 is too fast to look at it.
TOLD = [(RUN[0][0] + ("press Esc, then the key",), RUN[0][1])] + RUN[1:]

# A terminal with Alt and the long key codes, without flow control: Ctrl+H is
# Replace and not Backspace, and a lone Esc is never a prefix.
XTERM = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", b"one two\033[104;5u"),
    (("Replace", "Replace with"), b"\033"),
    (("one two", Gone("Replace with")), b"\033"),
    (("one two", Gone("now a key")), b"f"),
    ("one twof", b"\033f"),
    (("Save As", "Ctrl+Q"), b"\033[21~"),
    (("one twof", Gone("Save As")), b"\x11"),
    (("Save the changes", "Untitled"), b"n"),
]

# Letters with accents: a terminal with UTF-8, and the code page of DOS, for which
# emu2 translates both ways.
ACCENTS = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", "na\u00efve caf\u00e9, \u00bd \u00b0".encode()),
    ("na\u00efve caf\u00e9, \u00bd \u00b0", b"\033x"),
    (("Save the changes", "Untitled"), b"n"),
]

# The line has flow control: Ctrl+S, meant as Save, stops the output. When it
# goes on, the last line says what happened.
STOPPED = "Ctrl+S stopped the screen. Save: Esc -"
HELD = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", b"word"),
    ("word", b"\x13"),
    ("word", b" and more"),
] + [("word", b"")] * 8 + [
    (("word", Gone("and more")), b"\x11"),
    (("word and more", STOPPED), b"\033x"),
    (("Save the changes", "Untitled"), b"n"),
]

def host_keys(gus, d, env, show):
    """A short session under each of these settings."""
    def run(term, settings, steps):
        ini = os.path.join(d, ".gus", "gus.ini")
        os.makedirs(os.path.dirname(ini), exist_ok=True)
        with open(ini, "w") as f:
            f.write("home.dir=.\n" + settings)     # file dialogs begin here
        for name in "ada.gw", "ADA.GW":
            if os.path.exists(os.path.join(d, name)):
                os.remove(os.path.join(d, name))
        bad = on_pty(gus, d, dict(env, TERM=term), 24, steps, show, 30)
        os.remove(ini)
        return bad

    return run("xterm", "", saving(b"\x13", b"\x17", b"\x11", "Ctrl+W closes now. Save is Ctrl+S")) or run("xterm", "", XTERM) or \
        run("xterm", "", ACCENTS) or \
        run("vt100", "keymap=classic\n", saving(b"\x17", b"\033-", b"\033x")) or \
        run("vt100", "flow=on\n", saving(b"\033-", b"\x17", b"\033x")) or \
        run("vt100", "flow=on\n", HELD)

# Only on DOS: a session that needs most overlays of GUS.EXE in turn.
OVERLAYS = [
    (("GUS Desk", "Recent documents"), b"\x0e"),
    (("New Document", "Write"), b"\r"),
    ("INS", b"Some words to print, some to find."),
    ("some to find.", b"\x06"),
    (("Find what", "Match case"), b"words\r"),
    ("end of the document is reached", b"y"),
    ("Col 6-10", b"\x10"),
    (("Print as", "From page"), b"OUT.PS\r"),
    ("Printed", PC["files"]),
    (("File Manager", "OUT.PS"), b"\033x"),
    ("Save the changes", b"n"),
]
# Loads of overlays: more mean that they thrash.
MOST_LOADS = 150                # OVERLAYS: 58 sections, most of them once
# Going to a module that is in use: up to 8 for the old and the new module, and
# as many again when Write counts its pages in the idle time after an edit.
# Working on in the module must load nothing, also after a rest (see REST).
MOST_AGAIN = 20

# A whole session in these modules, with export where there is one.
# The count is the same in every run, since the clock is steady (STEADY_FROM).
MOST_IN = {"plan": 300, "show": 290, "cal": 300, "chart": 430, "sugg": 300, "exchange": 150}

def logged(d, env):
    """env with a log of the DOS calls, and its name."""
    log = os.path.join(d, "log")
    return dict(env, EMU2_DEBUG="dos", EMU2_DEBUG_NAME=log), log + "-dos.0.log"

def loads(build, d, log, parts):
    """The names of the sections loaded in each part of a session."""
    sys.path.insert(0, os.path.join(HERE, "..", "mk"))
    import ovl
    image = ovl.Image(os.path.join(d, "GUS.EXE"), os.path.join(build, "dos", "gus.map"))
    with open(log, "rb") as f:
        data = f.read()
    ends = [at for _, at in parts[1:]] + [len(data)]
    return [(name, image.loads_in(data[at:end].decode("latin-1")))
            for (name, at), end in zip(parts, ends)]

def overlays(build, d, argv, env, show):
    """Runs OVERLAYS and modules(), looks at what the first printed and counts
    the loads."""
    env, log = logged(d, env)

    def size():
        return os.path.getsize(log) if os.path.exists(log) else 0

    def count(parts):
        return loads(build, d, log, parts)

    parts = [("all", 0)]
    if on_pty(argv, d, env, 25, OVERLAYS, show, 60):
        return 1
    with open(os.path.join(d, "out.ps"), "rb") as f:
        out = f.read()
    if not out.startswith(b"%!PS") or b"%%EOF" not in out[-16:]:
        print("smoke: OUT.PS is not a complete PostScript file")
        return 1
    if max(out) > 126:
        # A GUS_CODE text whose address was taken (gus.h) comes out as garbage.
        print("smoke: OUT.PS has bytes that are not ASCII")
        return 1
    n = len(count(parts)[0][1])
    print("overlays: %d loads to write, find, print and leave%s" % (
        n, ": " + " ".join(count(parts)[0][1]) if show else ""))
    bad = not 0 < n <= MOST_LOADS
    os.remove(log)
    parts = [("start", 0)]
    if on_pty(argv, d, env, 25, modules(PC) + switching(PC) + resting(PC) + LEAVE, show, 150, size, parts):
        return 1
    for name, names in count(parts):
        print("overlays: %3d loads, %s%s" % (len(names), name,
              ": " + " ".join(names) if show else ""))
        bad |= name[:3] == "to " and name[-1] != "1" and len(names) > MOST_AGAIN
        bad |= name[:5] == "more " and len(names) > 0
        if name == "rest in Write" and len(names) == 0:
            print("smoke: no background work was done in a pause")
            bad = 1
    if bad:
        print("smoke: too many loads of overlays")
    return bad

# The memory budget of GUS-Lite (docs/phase0/decisions.md, 2027-01-01): a PC of 640 KB
# with MS-DOS, COMMAND.COM, a mouse driver, KEYB, a small disk cache and a packet driver
# loaded, 106 KB together, leaves 160 KB for documents in Write with one document open.
# emu2 takes 2 KB for its DOS, so 104 KB more would be taken there; what has to be free
# in emu2 with an empty document in Write is 160 + 104 = 264 KB.
OTHERS_KB, EMU2_KB, DOCUMENTS_KB = 106, 2, 160
ROOM_KB = DOCUMENTS_KB + OTHERS_KB - EMU2_KB

def about(there):
    """Asks About GUS for the free memory, from a screen that shows `there`."""
    return [(there, PC["palette"]), ("Command Palette", b"app.about\r")]

def room(build, show):
    """The budget, and a session of all programs on a PC where more is loaded."""
    d = os.path.join(build, "smoke", "room")
    emu, env = dos_files(build, d)
    free = []

    class Watch(Smoke):
        def output(self, data):
            super().output(data)
            m = re.search(r"(\d+) KB free of (\d+) KB", str(self.screen))
            if m:
                free.append(int(m.group(1)))

    if on_pty([emu, "GUS.EXE"], d, env, 25, [
            (("GUS Desk", "Recent documents"), b"\x0e"), (("New Document", "Write"), b"\r")] +
            about("INS") + [("KB free of", b"\033"), ((Gone("KB free of"), "INS"), b"\033x")],
            show, 60, kind=Watch) or not free:
        print("room: no answer from About GUS")
        return 1
    print("gus.exe: %d KB free in emu2 with an empty document in Write, %d KB needed" % (free[-1], ROOM_KB))
    if free[-1] < ROOM_KB:
        print("room: over the memory budget by %d KB. With %d KB of DOS and drivers loaded, "
              "%d KB would be left for documents in Write, not %d (docs/phase0/decisions.md; "
              "tools/dosmem.py shows where the memory is)" % (
                  ROOM_KB - free[-1], OTHERS_KB, free[-1] + EMU2_KB - OTHERS_KB, DOCUMENTS_KB))
        return 1
    # The only other size emu2 has: 128 KB less, as if 130 KB were taken.
    # All but the viewer, the last of them: for a fifth program there is no promise.
    if on_pty([emu, "GUS.EXE"], d, dict(env, EMU2_LOWMEM="1"), 25, modules(PC)[:-1] +
              [(("1 found", Name("notes.txt")), b"\033x")] + LEAVE[2:], show, 60):
        print("room: not all programs can be open when 130 KB are taken")
        return 1
    return 0

def make_files(d):
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "letters"))
    with open(os.path.join(d, "notes.txt"), "w") as f:
        f.write(NOTES)

# DOS: the loads of overlays are counted, so each run has the same time (vpty.py), that of
# this day at 10:12 h. STEADY=0 in the environment: the time of this host, in which a
# session differs by some 5 loads from run to run, as it would for a user.
STEADY_FROM = 1781518320        # 2026-06-15, UTC
CLOCKS = {}                     # the time of the machine whose disk is this directory

def on_pty(argv, cwd, env, rows, steps, show, timeout, tell=lambda: 0, parts=None, end=None, pace=False, kind=None):
    """Runs a program on a pty of its own, in a time of its own (vpty.py). Returns
    1 if the test failed. For tell and parts see Smoke. end: "kill" or "hangup" ends
    it two seconds after the last step, as a crash or a lost line does. pace: it
    talks to somebody who has the time of this host."""
    build = os.path.dirname(os.path.dirname(cwd))
    if cwd not in CLOCKS:
        CLOCKS[cwd] = vpty.Clock(cwd + ".time")
    clock = CLOCKS[cwd]
    at = int(max(time.time(), clock.wall() + 1))
    if "G2_STEADY" in env:
        # The timer of a PC has 18.2 ticks a second: 1080 s are a whole number of them.
        at = STEADY_FROM + max(0, -(-int(clock.wall() + 1 - STEADY_FROM) // 1080)) * 1080
    line = vpty.Line(argv, cwd, dict(env, G2_TIME=str(at)), rows, clock, build)
    line.pace = pace
    t = (kind or Smoke)(Screen(80, rows), steps, line.put, show, tell)
    if parts is not None:
        t.parts = parts
    data, last = b"", 0.0
    while data is not None and line.clock() < timeout:
        data = line.pump(0.02)
        # Silence counts from the last output on, in tenths of a second: what GUS does
        # in idle time, and loads for it on DOS, depends on when the next key comes.
        if data or data is None or line.clock() - max(last, line.last_out()) >= 0.1:
            last = line.clock()
            t.output(data or b"")
        if end is not None and not t.steps and data is not None:
            line.pause(2)               # the user pauses; the journal is written
            if end == "kill":
                line.close()
                return 0
            if line.hang_up(20):
                return 0
            print("smoke: the program did not notice that the line was gone")
            return 1
    if data is not None:
        print("smoke: the program did not end")
        line.kill()
    bad = t.failed(line.p.wait())
    if termios.tcgetattr(line.slave) != line.before:
        print("smoke: the modes of the terminal changed")
        bad = 1
    line.close()
    return bad

def host(build, show):
    d = os.path.join(build, "smoke", "host")
    make_files(d)
    env = {"HOME": d, "TERM": "vt100", "PATH": os.environ["PATH"], "TZ": "UTC",
           "GUSLIB": os.path.join(build, "gen"), "ASAN_OPTIONS": "detect_stack_use_after_return=1"}
    return on_pty([os.path.join(build, "host", "gus")], d, env, 24, TOLD + scenario(VT), show, 30) or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, modules(VT) + switching(VT) + LEAVE, show, 60) or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, plan(VT), show, 30) or \
        not printed(d, "plan.ps") or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, slides(VT), show, 30) or \
        not printed(d, "show.ps") or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, charts(VT), show, 30) or \
        not printed(d, "chart.ps") or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, suggesting(VT), show, 30) or \
        not printed(d, "sugg.ps") or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, calendar(VT), show, 30) or \
        not printed(d, "cal.ps") or \
        on_pty([os.path.join(build, "host", "gus")], d, env, 24, exchange(VT), show, 30) or \
        host_keys([os.path.join(build, "host", "gus")], d, env, show) or \
        recovery([os.path.join(build, "host", "gus")], d, env, show)

def recovery(gus, d, env, show):
    return on_pty(gus, d, env, 24, LOST, show, 30, end="kill") or \
        on_pty(gus, d, env, 24, found(VT), show, 30) or \
        on_pty(gus, d, env, 24, LOST_CALC, show, 30, end="hangup") or \
        on_pty(gus + ["calc"], d, env, 24, FOUND_CALC, show, 30) or \
        on_pty(gus, d, env, 24, NONE_LEFT, show, 30)

def dos_files(build, d):
    """Makes drive C: in d. Returns the emulator and its environment."""
    make_files(d)
    shutil.copy(os.path.join(build, "dos", "gus.exe"), os.path.join(d, "GUS.EXE"))
    shutil.copy(os.path.join(build, "gendos", "gus.hlp"), os.path.join(d, "GUS.HLP"))
    return os.path.abspath(os.environ.get("EMU2", "emu2")), {
        "EMU2_DRIVE_C": d, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\",
        "TERM": "xterm", "PATH": os.environ["PATH"], "HOME": d, "TZ": "UTC",
        **({} if os.environ.get("STEADY") == "0" else {"G2_STEADY": "1"})}

def dos(build, show):
    d = os.path.join(build, "smoke", "dos")
    emu, env = dos_files(build, d)
    if on_pty([emu, "GUS.EXE"], d, env, 25, scenario(PC), show, 60):
        return 1
    if on_pty([emu, "GUS.EXE"], d, env, 25, ACCENTS, show, 60):
        return 1
    # Arguments and the environment are read after the near heap has been given back.
    if on_pty([emu, "GUS.EXE", "write", "NOTES.TXT", "--", "PATH=C:\\", "GUSHOME=C:\\LETTERS"],
              d, env, 25, about("second line of the notes") +
              [("LETTERS", b"\033"), ((Gone("KB free of"), "INS"), b"\033x")], show, 60):
        return 1
    # Alt+X leaves from anywhere.
    if on_pty([emu, "GUS.EXE"], d, env, 25,
              [("GUS Desk", PC["files"]), ("File Manager", b"\033x")], show, 60):
        return 1
    bad = 0
    for name, steps in (("plan", plan), ("show", slides), ("chart", charts), ("sugg", suggesting),
                        ("cal", calendar), ("exchange", exchange)):
        logs, log = logged(d, env)
        if on_pty([emu, "GUS.EXE"], d, logs, 25, steps(PC), show, 60) or \
                name not in ("plan", "cal", "exchange") and not printed(d, name + ".ps"):
            return 1                    # Plan and Cal do not print on DOS
        n = len(loads(build, d, log, [(name, 0)])[0][1])
        print("overlays: %3d loads, session of %s" % (n, name))
        if not 0 < n <= MOST_IN[name]:
            print("smoke: too many loads of overlays, more than %d" % MOST_IN[name])
            bad = 1
        os.remove(log)
    return overlays(build, d, [emu, "GUS.EXE"], env, show) or bad

def cmmc(build, show):
    stage = os.path.join(build, "smoke", "cmmc")
    shutil.rmtree(stage, ignore_errors=True)
    for d in ("bin", "lib"):
        os.makedirs(os.path.join(stage, d))
    make_files(os.path.join(stage, "home"))
    shutil.copy(os.path.join(build, "cmmc", "gus"), os.path.join(stage, "bin"))
    shutil.copy(os.path.join(build, "gen", "gus.hlp"), os.path.join(stage, "lib"))
    # On a real line. The message is gone before the rig looks: the emulator is fast.
    held = [(("word and more",) if STOPPED in want else want, keys) for want, keys in HELD]
    sessions = [(RUN + scenario(VT),), (modules(VT) + switching(VT) + LEAVE,), (plan(VT),), (slides(VT),),
                (charts(VT),), (suggesting(VT),), (calendar(VT),), (exchange(VT),), (held, STOPPED)]
    # Each has a machine and a disk of its own, so they can run side by side.
    with concurrent.futures.ThreadPoolExecutor(1 if show else min(len(sessions), max(1, (os.cpu_count() or 2) // 2))) as pool:
        bad = list(pool.map(lambda n: cmmc_session(stage, "%s%d.fs" % (stage, n), sessions[n][0], show, *sessions[n][1:]),
                            range(len(sessions))))
    for n, b in enumerate(bad):
        if b:
            print("smoke: session %d of %d failed" % (n + 1, len(bad)))
    return int(any(bad))

def cmmc_session(stage, image, steps, show, sent=""):
    """One session on a machine of its own. `sent` must be in what it writes."""
    if not simrun.pack(stage, image):
        return 1
    guest = simrun.start(image)
    if guest is None:
        return 1
    try:
        t = Smoke(Screen(80, 24), steps, lambda b: os.write(guest[1], b), show)
        status = simrun.run(guest, "cd /mnt/home; a=`stty -g`; "
                            "TERM=vt100 GUSLIB=/mnt/lib HOME=/mnt/home /mnt/bin/gus; rc=$?; "
                            "[ \"$a\" = \"`stty -g`\" ] || exit 9; exit $rc",
                            240, t.output)
    finally:
        simrun.stop(guest)
    if sent.encode() not in t.raw:
        print("smoke: %r was never sent" % sent)
        status = status or 1
    return t.failed(status)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("target", choices=("host", "cmmc", "dos", "room"))
    ap.add_argument("build")
    ap.add_argument("--show", action="store_true")
    a = ap.parse_args()
    bad = {"host": host, "cmmc": cmmc, "dos": dos, "room": room}[a.target](os.path.abspath(a.build), a.show)
    print("%s smoke (%s)" % ("FAILED:" if bad else "PASS", a.target))
    return bad

if __name__ == "__main__":
    sys.exit(main())
