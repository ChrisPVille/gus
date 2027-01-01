"""term.py -- a terminal in memory, with attributes, for tools/release.

Term takes the bytes that GUS sends to a VT100, an ANSI terminal or an xterm and
keeps every cell: character, attributes, colours, and whether it came from the
line-drawing set. What GUS asks the terminal it answers, in reply, as an xterm
that is not in its UTF-8 mode: a byte is a character. dump() writes the screen in
the format of tests/screens ("gus-screen 1"), svg() draws it.
"""
import re
from xml.sax.saxutils import escape

BOLD, UNDER, REVERSE, BLINK = 1, 2, 4, 8        # as SCR_* in gusscr.h
SEQ = re.compile(rb"\033(?:\[([?<=>]?)([\d;]*)([@-~])|([()*.])(.)|([0-9A-Z=>}]))", re.S)
BLANK = (" ", 0, 7, False)
# DEC special graphics: what they look like in ASCII, as in scr_sg_ascii.
ASCII = {"q": "-", "x": "|", "a": ":", "~": "*", "`": "*", "f": "o", "_": " ",
         "d": "$", "g": "?", "}": "?"}
# The arms of each line-drawing character: up, down, left, right.
ARMS = {"q": "lr", "x": "ud", "l": "dr", "k": "dl", "m": "ur", "j": "ul", "t": "udr",
        "u": "udl", "w": "dlr", "v": "ulr", "n": "udlr"}


def pc_color(n):
    """ANSI colour number to PC colour number."""
    return n & 2 | (n & 1) << 2 | (n & 4) >> 2


class Term:
    def __init__(self, cols=80, rows=24):
        self.cols, self.rows = cols, rows
        self.cell = [[BLANK] * cols for _ in range(rows)]
        self.x = self.y = 0
        self.top, self.bot = 0, rows - 1
        self.mono, self.color = 0, 7
        self.graphics = self.insert = self.pending = False
        self.wrap = self.cursor = True
        # How keys are reported: levels on the stack of kitty, modifyOtherKeys of xterm.
        self.key_levels = self.other_keys = 0
        self.last = None
        self.unknown = set()
        self.rest = b""
        self.reply = b""        # what the terminal says to a question
        self.single = False     # the next character comes from G2

    # ---- what is on the screen ----
    def row(self, y):
        return "".join(ASCII.get(c, "+") if g else c for c, _, _, g in self.cell[y]).rstrip()

    def text(self):
        return "\n".join(self.row(y) for y in range(self.rows))

    def shows(self, s):
        return any(s.lower() in self.row(y).lower() for y in range(self.rows))

    def in_order(self):
        """Whether a program has left the terminal as it found it."""
        return (self.mono, self.color, self.graphics, self.insert, self.wrap, self.cursor,
                self.key_levels, self.other_keys) == \
            (0, 7, False, False, True, True, 0, 0) and (self.top, self.bot) == (0, self.rows - 1)

    # ---- output of the program ----
    def blank(self, n=1):
        return [(" ", self.mono, self.color, False)] * n

    def scroll(self, top, bot, n):
        for _ in range(min(abs(n), bot - top + 1)):
            del self.cell[top if n > 0 else bot]
            self.cell.insert(bot if n > 0 else top, self.blank(self.cols))

    def feed(self, data):
        s, i = self.rest + data, 0
        while i < len(s):
            c = s[i]
            if c == 27:
                m = SEQ.match(s, i)
                if m:
                    self.escape(m)
                    i = m.end()
                    continue
                if len(s) - i < 32:
                    break               # the end is still to come
                self.unknown.add(s[i:i + 6])
            elif c == 13:
                self.x, self.pending = 0, False
            elif c in (10, 11, 12):
                self.feed_line()
            elif c == 8:
                self.x, self.pending = max(self.x - 1, 0), False
            elif c in (14, 15):
                self.graphics = c == 14
            elif c >= 32:
                self.show(chr(c | 128 if self.single else c))
                self.single = False
            i += 1
        self.rest = s[i:]

    def show(self, ch):
        if self.pending:
            self.x = 0
            self.feed_line()
        cell = (ch, self.mono, self.color, self.graphics and "_" <= ch <= "~")
        if cell[3] and ch == "_":
            cell = (" ",) + cell[1:3] + (False,)
        row = self.cell[self.y]
        if self.insert:
            row.insert(self.x, cell)
            row.pop()
        row[self.x] = cell
        self.last = ch
        if self.x < self.cols - 1:
            self.x += 1
        else:
            self.pending = self.wrap

    def feed_line(self):
        self.pending = False
        if self.y == self.bot:
            self.scroll(self.top, self.bot, 1)
        elif self.y < self.rows - 1:
            self.y += 1

    def escape(self, m):
        private, args, final, _, _, short = (g and g.decode("latin-1") for g in m.groups())
        if final is None:
            if short == "M":
                self.pending = False
                if self.y == self.top:
                    self.scroll(self.top, self.bot, -1)
                else:
                    self.y = max(self.y - 1, 0)
            elif short in ("D", "E"):
                self.x = 0 if short == "E" else self.x
                self.feed_line()
            elif short == "N":
                self.single = True
            elif short:
                if short not in "=>78}":
                    self.unknown.add(short)
            return
        p = [int(a or 0) for a in (args or "").split(";")]
        n, row = max(p[0], 1), self.cell[self.y]
        if not private and final == "n" and p[0] == 6:      # where is the cursor?
            self.reply += b"\033[%d;%dR" % (self.y + 1, self.x + 1)
            return
        if not private and final == "c":                    # what are you?
            self.reply += b"\033[?64;1;2;6;9;15;16;17;18;21;22;28c"
            return
        if final != "m" and final not in "hl":
            self.pending = False
        if private == ">" and final == "m" and p[0] == 4:
            self.other_keys = (p + [0])[1]
        elif private in (">", "<") and final == "u":
            self.key_levels += 1 if private == ">" else -n
        elif final == "m" and not private:
            for a in p:
                self.rendition(a)
        elif final in "hl":
            for a in p:
                if private and a == 7:
                    self.wrap = final == "h"
                elif private and a == 25:
                    self.cursor = final == "h"
                elif not private and a == 4:
                    self.insert = final == "h"
        elif private:
            self.unknown.add(m.group(0))
        elif final in "Hf":
            self.y = min(n, self.rows) - 1
            self.x = min(max((p + [0])[1], 1), self.cols) - 1
        elif final == "A":
            self.y = max(self.y - n, self.top if self.y >= self.top else 0)
        elif final == "B":
            self.y = min(self.y + n, self.bot if self.y <= self.bot else self.rows - 1)
        elif final == "C":
            self.x = min(self.x + n, self.cols - 1)
        elif final == "D":
            self.x = max(self.x - n, 0)
        elif final == "G":
            self.x = min(n, self.cols) - 1
        elif final == "d":
            self.y = min(n, self.rows) - 1
        elif final in "JK":
            self.erase(final, p[0])
        elif final == "@":
            row[self.x:] = (self.blank(n) + row[self.x:])[:self.cols - self.x]
        elif final == "P":
            row[self.x:] = (row[self.x + n:] + self.blank(n))[:self.cols - self.x] \
                if n < self.cols - self.x else self.blank(self.cols - self.x)
        elif final == "X":
            n = min(n, self.cols - self.x)
            row[self.x:self.x + n] = self.blank(n)
        elif final == "b" and self.last:
            for _ in range(n):
                self.show(self.last)
        elif final in "LM":
            if self.top <= self.y <= self.bot:
                self.scroll(self.y, self.bot, -n if final == "L" else n)
        elif final == "r":
            self.top = n - 1
            self.bot = ((p + [0])[1] or self.rows) - 1
            self.x = self.y = 0
        else:
            self.unknown.add(m.group(0))

    def erase(self, final, how):
        if final == "J":
            for y in range(self.rows):
                if how == 2 or how == 0 and y > self.y or how == 1 and y < self.y:
                    self.cell[y] = self.blank(self.cols)
        a, b = self.x if how == 0 else 0, self.x + 1 if how == 1 else self.cols
        self.cell[self.y][a:b] = self.blank(b - a)

    def rendition(self, a):
        on = {1: BOLD, 4: UNDER, 5: BLINK, 7: REVERSE}
        off = {22: BOLD, 24: UNDER, 25: BLINK, 27: REVERSE}
        if a == 0:
            self.mono, self.color = 0, 7
        elif a in on:
            self.mono |= on[a]
        elif a in off:
            self.mono &= ~off[a]
        elif 30 <= a <= 37 or a == 39:
            self.color = self.color & 0xF0 | (7 if a == 39 else pc_color(a - 30))
        elif 40 <= a <= 47 or a == 49:
            self.color = self.color & 0x0F | (0 if a == 49 else pc_color(a - 40) << 4)
        elif 90 <= a <= 97:
            self.color = self.color & 0xF0 | 8 | pc_color(a - 90)
        else:
            self.unknown.add("SGR %d" % a)

    # ---- the pictures ----
    def dump(self):
        """The screen as a golden file has it (tests/screens/README.md)."""
        legend, attr = {}, []
        for row in self.cell:
            line = ""
            for _, mono, color, g in row:
                k = (mono, color, g)
                if k == (0, 7, False):
                    line += "."
                else:
                    line += chr(97 + legend.setdefault(k, len(legend)))
            attr.append("|%s|\n" % line)
        text = ["|%s|\n" % "".join(
            ASCII.get(c, "+") if g else c if " " <= c <= "~" else "?" for c, _, _, g in row)
            for row in self.cell]
        return "gus-screen 1\nsize %d %d\n" % (self.cols, self.rows) + \
            ("cursor %d %d\n" % (self.x, self.y) if self.cursor else "cursor off\n") + \
            "text\n" + "".join(text) + "attr\n" + "".join(attr) + "legend\n" + \
            "".join("%s mono=%02x color=%02x%s\n" % (chr(97 + i), m, c, " sg" if g else "")
                    for (m, c, g), i in legend.items())

    def svg(self, title):
        return Svg(self, title).out()


PALETTE = ("#000000 #0000aa #00aa00 #00aaaa #aa0000 #aa00aa #aa5500 #aaaaaa "
           "#555555 #5555ff #55ff55 #55ffff #ff5555 #ff55ff #ffff55 #ffffff").split()
CW, CH, SIZE, BASE, PAD = 9.03, 20, 15, 14.8, 10    # cell, font size, baseline, border
FONTS = "'DejaVu Sans Mono','Liberation Mono',Menlo,Consolas,monospace"


class Svg:
    """A screen as SVG: backgrounds, then text in runs, lines as paths, so that
    frames close whatever font there is."""

    def __init__(self, term, title):
        self.t, self.title = term, title

    def colors(self, cell):
        """(foreground, background) of a cell."""
        _, mono, color, _ = cell
        fg, bg = PALETTE[color & 15], PALETTE[color >> 4]
        if color == 7:
            fg = "#ffffff" if mono & BOLD else "#c0c0c0"
            bg = "#101010"
        return (bg, fg) if mono & REVERSE else (fg, bg)

    def out(self):
        t = self.t
        w, h = round(t.cols * CW + 2 * PAD, 2), t.rows * CH + 2 * PAD
        o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%g" height="%g" viewBox="0 0 %g %g">'
             % (w, h, w, h), "<title>%s</title>" % escape(self.title),
             '<rect width="100%" height="100%" fill="#101010"/>',
             '<g font-family="%s" font-size="%d" xml:space="preserve">' % (FONTS, SIZE)]
        back, front = [], []
        for y, row in enumerate(t.cell):
            x = 0
            while x < t.cols:
                n = 1
                while x + n < t.cols and self.colors(row[x + n])[1] == self.colors(row[x])[1]:
                    n += 1
                if self.colors(row[x])[1] != "#101010":
                    back.append(self.rect(x, y, n, self.colors(row[x])[1]))
                x += n
            self.words(row, y, front)
            self.lines(row, y, front)
        if t.cursor:
            front.append('<rect x="%s" y="%s" width="%g" height="3" fill="#ffffff"/>' % (
                self.px(t.x), PAD + t.y * CH + CH - 3, CW))
        return "\n".join(o + back + front + ["</g>", "</svg>", ""])

    @staticmethod
    def px(x):
        return "%g" % round(PAD + x * CW, 2)

    def rect(self, x, y, n, fill, extra="", more=.3):
        # A little wider and higher than the cells: no gaps between neighbours.
        return '<rect x="%s" y="%g" width="%g" height="%g" fill="%s"%s/>' % (
            self.px(x), PAD + y * CH, round(n * CW + more, 2), CH + more, fill, extra)

    def words(self, row, y, o):
        """Text without gaps of two blanks, in one colour, is an element."""
        def kind(c):
            return self.colors(c)[0], c[1] & (BOLD | UNDER)
        x = 0
        while x < len(row):
            if row[x][3] or row[x][0] == " " and not row[x][1] & UNDER:
                x += 1
                continue
            n = 1
            while x + n < len(row) and not row[x + n][3] and kind(row[x + n]) == kind(row[x]) and \
                    (row[x + n - 1][0] + row[x + n][0] != "  " or row[x][1] & UNDER):
                n += 1
            text = "".join(c[0] for c in row[x:x + n])
            fg, flags = kind(row[x])
            if flags & UNDER:
                o.append('<path d="M%s %g h%g" stroke="%s"/>' % (
                    self.px(x), PAD + y * CH + CH - 2.5, round(n * CW, 2), fg))
            text = text.rstrip()
            if text:
                o.append('<text x="%s" y="%g" textLength="%g" fill="%s"%s>%s</text>' % (
                    self.px(x), PAD + y * CH + BASE, round(len(text) * CW, 2), fg,
                    ' font-weight="bold"' if flags & BOLD else "", escape(text)))
            x += n

    def lines(self, row, y, o):
        """The line-drawing characters."""
        x = 0
        while x < len(row):
            c, _, _, g = row[x]
            if not g:
                x += 1
                continue
            fg, n = self.colors(row[x])[0], 1
            while x + n < len(row) and row[x + n] == row[x] and c in "qa":
                n += 1
            left, top = PAD + x * CW, PAD + y * CH
            mx, my = round(left + CW / 2, 2), top + CH / 2
            if c in ARMS:
                d = "".join("M%g %g" % (mx, my) + {
                    "u": "V%g" % top, "d": "V%g" % (top + CH),
                    "l": "H%g" % round(left, 2),
                    "r": "H%g" % round(left + n * CW, 2)}[a] for a in ARMS[c])
                o.append('<path d="%s" stroke="%s" stroke-width="1.4" stroke-linecap="square" fill="none"/>'
                         % (d, fg))
            elif c == "a":
                o.append(self.rect(x, y, n, fg, ' fill-opacity="0.45"', 0))
            else:
                o.append('<text x="%s" y="%g" fill="%s">%s</text>' % (
                    self.px(x), PAD + y * CH + BASE, fg,
                    {"~": "\u2022", "`": "\u25c6", "f": "\u00b0", "d": "\u240d",
                     "g": "\u00b1", "}": "\u00a3"}.get(c, "?")))
            x += n
