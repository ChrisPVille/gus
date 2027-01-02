#!/usr/bin/env python3
"""grc.py -- compiles the TUI resources (docs/formats/grc.md).

    grc.py -o DIR FILE...       writes DIR/gusres.h, gusres.c, gus.hlp and
                                gr_NAME.c and gr_NAME_m.c for each NAME.grc
    grc.py --check FILE...      only reports errors
    grc.py --anchors FILE...    lists the commands of menus and the dialogs that
                                have no place in the help (@for)
    grc.py --leave-out LIST ... the same without what LIST names (src/res/full.lst);
                                all numbers in gusres.h stay the same

FILE is a .grc resource file or a .txt help source. The files of the kit are
compiled first (KIT), then the others in alphabetical order, so that the kit's
constants are the same whatever else there is. Output files are touched only
when their contents change. The layout of the tables is documented in
src/tui/tui_grc.h.
"""
import argparse, os, re, sys

DATA_MAX = 32000            # bytes of a file, below the 32 KB object limit
TEXT_MAX = 1000             # of a string: see RING in src/tui/tui_res.c
KIT = ("core.grc", "dialogs.grc", "export.grc", "test.grc")
HELP_TOPIC_MAX = 32000
HELP_NAME_MAX = 31
HELP_WIDTH = 68             # of a line in the box over a dialog, 80 columns
HELP_TABLE = HELP_WIDTH // 2    # the last column of a table that is wrapped

SHIFT, CTRL, ALT = 0x1000, 0x2000, 0x4000
SPECIAL = {"Enter": 0x100, "Tab": 0x101, "Esc": 0x102, "Bksp": 0x103,
           "Up": 0x104, "Down": 0x105, "Left": 0x106, "Right": 0x107,
           "Home": 0x108, "End": 0x109, "PgUp": 0x10A, "PgDn": 0x10B,
           "Ins": 0x10C, "Del": 0x10D, "Space": 0x20}
SPECIAL.update(("F%d" % n, 0x110 + n) for n in range(1, 13))
SPECIAL.update(("PF%d" % n, 0x120 + n) for n in range(1, 5))

PREDEFINED_IDS = {"IDOK": 1, "IDCANCEL": 2, "IDYES": 3, "IDNO": 4,
                  "IDHELP": 5}
# kind: (number, has height, has label, options)
CONTROLS = {
    "label": (1, False, True, ()),
    "text": (2, True, None, ()),
    "edit": (3, False, False, ("max", "num", "password", "with", "file")),
    "check": (4, False, True, ()),
    "radio": (5, False, True, ()),
    "list": (6, True, False, ()),
    "combo": (7, False, False, ("edit", "max", "with")),
    "group": (8, True, True, ()),
    "progress": (9, False, False, ()),
    "button": (10, False, True, ("default", "with")),
    "tabs": (11, False, True, ()),
    "tree": (12, True, False, ()),
    "grid": (13, True, False, ()),
}
HINT_W = 78                 # of the help of a command, on the last line of 80 columns
PAGES = 9                   # of a tabs control
OPTION_BITS = {"default": 1, "num": 2, "password": 4, "edit": 8, "with": 16, "file": 32}
# Key maps from before Phase 2A, kept for who knows them: their keys may hide a
# menu or a key that is the same everywhere (docs/phase2a/keys.md).
OLD_MAPS = ("classic", "classicvt", "wordstar", "lotus", "testseq")
# Keys that not every terminal can tell from Tab, Enter, Bksp and byte 0.
UNSURE = [CTRL | 0x49, CTRL | 0x4D, CTRL | 0x48, CTRL | 0x20]

NAME = re.compile(r"[A-Z][A-Z0-9_]*$")
COMMAND = re.compile(r"[a-z0-9]+(\.[a-z0-9]+)*$")


def name_sum(name):
    """As tui_res_drop() in tui_res.c computes it."""
    k = 0
    for c in name.encode():
        k = (k * 31 + c) & 0xFFFF
    return k

class Error(Exception):
    pass


class Str(str):
    """A token that was written in quotes."""


class Anchor(str):
    """The names behind @for, among the lines of a help topic."""


def tokens(line):
    """Splits a line; quoted strings become Str."""
    out, i, n = [], 0, len(line)
    while True:
        while i < n and line[i] in " \t":
            i += 1
        if i >= n or line[i] == "#":
            return out
        if line[i] != '"':
            j = i
            while j < n and line[j] not in ' \t"':
                j += 1
            out.append(line[i:j])
            i = j
            continue
        s, i = "", i + 1
        while True:
            if i >= n:
                raise Error("string without closing quote")
            c = line[i]
            i += 1
            if c == '"':
                break
            if c == "\\":
                e = line[i:i + 1]
                if e not in ('"', "\\", "n") or not e:
                    raise Error("unknown escape \\%s in string" % e)
                c = "\n" if e == "n" else e
                i += 1
            s += c
        out.append(Str(s))


def parse_key(name):
    """Key code of a key name such as Ctrl+B."""
    mods, base = 0, name
    for prefix, bit in (("Shift+", SHIFT), ("Ctrl+", CTRL), ("Alt+", ALT)):
        if base.startswith(prefix) and len(base) > len(prefix):
            mods |= bit
            base = base[len(prefix):]
    if base in SPECIAL:
        key = SPECIAL[base]
    elif len(base) == 1 and 32 < ord(base) < 127:
        key = ord(base)
    else:
        raise Error("unknown key '%s' (prefixes go in the order "
                    "Shift+ Ctrl+ Alt+)" % name)
    if key >= 0x100:
        return key | mods
    if mods & SHIFT:
        raise Error("key '%s': write a shifted character as itself" % name)
    if mods & CTRL:
        c = chr(key).upper()
        if c == "[":
            raise Error("key '%s' arrives as Esc" % name)
        if not ("A" <= c <= "Z" or c in "\\]^_ "):
            raise Error("key '%s' cannot be sent by a terminal" % name)
        key = ord(c)
    elif mods & ALT:
        key = ord(chr(key).lower())
    return key | mods


def key_name(key):
    """The name of a key code, as a map writes it."""
    base = key & 0xFFF
    name = next((n for n, k in SPECIAL.items() if k == base), chr(base & 0xFF))
    return "".join(p for p, bit in (("Shift+", SHIFT), ("Ctrl+", CTRL), ("Alt+", ALT))
                   if key & bit) + (name.upper() if len(name) == 1 and key & ALT else name)


def shown(label):
    """The cells that a label takes: without the marks of its letters."""
    return len(re.sub("&(.)", r"\1", label))


def wrapped(text, width):
    """The lines of a text, broken as tui_wrap() in tui_std.c does; a word that is
    longer than a line stays whole."""
    rows = []
    for line in text.split("\n"):
        while len(line) > width:
            cut = line.rfind(" ", 1, width + 1)
            if cut < 0:
                cut = line.find(" ", width)
            if cut < 0:
                break
            rows.append(line[:cut].rstrip())
            line = line[cut:].lstrip()
        rows.append(line.rstrip())
    return rows


def marked(label):
    """The marked letter of a label, "" if it has none."""
    m = re.search("&([^&])", label.replace("&&", ""))
    return m.group(1).lower() if m else ""


def second_key(key):
    """The second key of a sequence: a letter whatever Shift and Ctrl say."""
    if key & CTRL and key & 0xFFF < 0x100:
        key &= ~CTRL
    base = key & 0xFFF
    return key + 32 if ord("A") <= base <= ord("Z") else key


def is_key(tok):
    if isinstance(tok, Str):
        return False
    try:
        parse_key(tok)
    except Error:
        return tok.startswith("Ctrl+")      # let it be reported
    return True


class Blob:
    """A menu or dialog: big-endian words, then its texts. A text is given by
    its place in the blob; 0 is the empty string."""

    def __init__(self):
        self.words, self.texts = [], {}

    def ref(self, text):
        """Stands for the text in words until the blob is complete."""
        if text == "":
            return 0
        self.texts.setdefault(text, None)
        return ("text", text)

    def data(self):
        body, at = b"", 2 * len(self.words)
        for t in self.texts:
            self.texts[t] = at + len(body)
            body += t.encode("ascii") + b"\0"
        return b"".join((self.texts[w[1]] if isinstance(w, tuple) else w)
                        .to_bytes(2, "big") for w in self.words) + body


class Compiler:
    def __init__(self):
        self.errors = []
        self.names = {"KC_GLOBAL": "predefined"}    # constant -> where
        self.names.update((n, "predefined") for n in PREDEFINED_IDS)
        self.files = []         # (name, numbers of the first items) of .grc files
        self.anchors = {}       # number of a command or 0x8000 + that of a
                                # dialog: [(topic, offset behind the title)]
        self.commands = []      # (name, title, help, arg)
        self.cmd_no = {}
        self.contexts = ["KC_GLOBAL"]
        self.inside = {}        # context -> the one that has the rest of its keys
        self.own = []           # (context, key, where): hides another on purpose
        self.notes = []         # what the author should know, no errors
        self.strings = []       # (name, text)
        self.maps = []          # dict name, parent, binds, where
        self.menus = []         # (name, popups)
        self.marks = []         # (menu, letter, label, where) of the menu bars
        self.menu_of = {}       # menu -> contexts of the windows that show it
        self.extends = []       # (label of a popup, lines to add, where)
        self.dialogs = []       # (name, title, w, h, controls)
        self.ids = dict(PREDEFINED_IDS)
        self.topics = []        # dict name, title, lines, where
        self.where = ("?", 0)
        self.block = None       # handler of lines inside a block
        self.out_cmds, self.out_items = {}, {}      # left out: name -> where,
        self.out_funcs = set()
        self.out_topics = {}                        # (menu, command) -> where
        self.out_text = []      # (cut or change, string, words, where)
        self.out_maps = {}      # key map -> where

    # ---- what an edition leaves out ----
    def read_list(self, path):
        with open(path) as f:
            for n, line in enumerate(f, 1):
                self.where = (path, n)
                try:
                    t = tokens(line.rstrip("\n"))
                except Error as e:
                    self.error(str(e))
                    continue
                if not t:
                    continue
                if t[0] == "command":
                    self.out_cmds.update((x, self.where) for x in t[1:])
                elif t[0] == "topic":
                    self.out_topics.update((x, self.where) for x in t[1:])
                elif t[0] == "function":
                    self.out_funcs.update(t[1:])
                elif t[0] == "keymap":
                    self.out_maps.update((x, self.where) for x in t[1:])
                elif t[0] == "item" and len(t) > 2:
                    self.out_items.update(((t[1], x), self.where) for x in t[2:])
                elif t[0] == "control" and len(t) == 3:
                    self.out_text.append((t[0], t[1], t[2:], self.where))
                elif t[0] in ("cut", "change") and len(t) > 2 and (t[0] == "cut" or len(t) == 4):
                    self.out_text.append((t[0], t[1], t[2:], self.where))
                else:
                    self.error("expected: command, item, topic, function, keymap, control, cut or change, and names")

    def leave_out(self):
        """Called when all files are read. A command keeps its number, but has
        no name and no title: it cannot be found, and the palette passes it
        over. Its keys, menu items and words of the menu of 1-2-3 go."""
        for name, where in self.out_maps.items():
            if not any(m["name"] == name for m in self.maps):
                self.error("unknown key map %s" % name, where)
        if not (self.out_cmds or self.out_items or self.out_topics):
            return
        for name, where in self.out_cmds.items():
            if name not in self.cmd_no:
                self.error("unknown command %s" % name, where)
        self.commands = [("", "", "", arg) if name in self.out_cmds else (name, title, text, arg)
                         for name, title, text, arg in self.commands]
        for m in self.maps:
            m["binds"] = [b for b in m["binds"] if not b[3] or b[3][0] not in self.out_cmds]
        found = set()

        def lines(menu, items):
            out = []
            for it in items:
                if it[0] == "popup":
                    it = ("popup", it[1], lines(menu, it[2]))
                    if not it[2]:
                        continue
                elif it[0] == "item":
                    if (menu, it[2][0]) in self.out_items:
                        found.add((menu, it[2][0]))
                        continue
                    if it[2][0] in self.out_cmds:
                        continue
                elif not out or out[-1][0] == "separator":
                    continue
                out.append(it)
            while out and out[-1][0] == "separator":
                out.pop()
            return out
        self.menus = [(name, lines(name, popups)) for name, popups in self.menus]
        # What is added to a popup may begin with a separator.
        self.extends = [(label, items[:1] * (items[0][0] == "separator" and len(rest) > 0) + rest)
                        for label, items in self.extends for rest in [lines(None, items)]]
        for key, where in self.out_items.items():
            if key not in found:
                self.error("no item %s in %s" % (key[1], key[0]), where)
        self.slash()
        at = {name: i for i, (name, _) in enumerate(self.strings)}
        for do, name, words, where in self.out_text:
            if do == "control":
                for d in self.dialogs:
                    if d[0] == name:
                        i = next((i for i, c in enumerate(d[4])
                                  if c[1] == self.ids.get(words[0])), -1)
                        if i < 0:
                            continue
                        # With the label in front of a field.
                        label = CONTROLS["label"][0]
                        fields = [CONTROLS[k][0] for k in ("edit", "combo", "list")]
                        alone = not (i and d[4][i][0] & 15 in fields and
                                     d[4][i - 1][0] & 15 == label and d[4][i - 1][1] == 0)
                        del d[4][i - (not alone):i + 1]
                        break
                else:
                    self.error("no %s in %s" % (words[0], name), where)
                continue
            text = self.strings[at[name]][1] if name in at else ""
            if any(w not in text for w in words[:1 if do == "change" else None]):
                self.error("%s has no such text" % name, where)
            elif do == "cut":
                text = "\n".join(x for x in text.split("\n") if not any(w in x for w in words))
            else:
                text = text.replace(*words)
            if name in at:
                self.strings[at[name]] = (name, text)
        names = set(t["name"] for t in self.topics)
        for name, where in self.out_topics.items():
            if name not in names:
                self.error("unknown topic %s" % name, where)
        self.topics = [t for t in self.topics if t["name"] not in self.out_topics]

    def slash(self):
        """The strings STR_SL_* are the menu of 1-2-3: see src/calc/ca123.c."""
        gone = set()
        while True:
            again = False
            for i, (name, text) in enumerate(self.strings):
                if not name.startswith("STR_SL_") or name in gone:
                    continue
                keep = []
                for line in text.split("\n"):
                    do = line.split("|")[-1].split() if line.count("|") >= 2 else []
                    if do and do[0][0] == "?":
                        do = do[1:]
                    if do and (do[0] in self.out_cmds or
                               (do[0][0] == ">" and "STR_SL_" + do[0][1] in gone)):
                        continue
                    keep.append(line)
                if keep != text.split("\n"):
                    again = True
                    self.strings[i] = (name, "\n".join(keep))
                    if not any(keep):
                        gone.add(name)
            if not again:
                return

    # ---- errors and names ----
    def error(self, msg, where=None):
        f, n = where or self.where
        self.errors.append("%s:%d: %s" % (f, n, msg))

    def define(self, name):
        if name in self.names:
            raise Error("%s is already defined (%s)"
                        % (name, self.names[name]))
        self.names[name] = "%s:%d" % self.where

    @staticmethod
    def want_str(tok, what):
        if not isinstance(tok, Str):
            raise Error("%s must be a quoted string, not '%s'" % (what, tok))
        return str(tok)

    @staticmethod
    def want_name(tok, prefix):
        if isinstance(tok, Str) or not NAME.match(tok) or \
                not tok.startswith(prefix):
            raise Error("'%s' is not a name of the form %s..." % (tok, prefix))
        return tok

    @staticmethod
    def want_int(tok, what, lo, hi):
        if isinstance(tok, Str) or not re.match(r"\d+$", tok) or \
                not lo <= int(tok) <= hi:
            raise Error("%s must be a number from %d to %d, not '%s'"
                        % (what, lo, hi, tok))
        return int(tok)

    @staticmethod
    def count(t, lo, hi, usage):
        if not lo <= len(t) <= hi:
            raise Error("expected: " + usage)

    def command(self, tok):
        """Checks the form now; the number is looked up when all files are
        read, as a command may be defined later."""
        if isinstance(tok, Str) or not COMMAND.match(tok):
            raise Error("'%s' is not a command name" % tok)
        return (tok, self.where)

    def resolve(self, ref):
        name, where = ref
        if name not in self.cmd_no:
            self.error("unknown command %s" % name, where)
            return 0
        return self.cmd_no[name]

    # ---- .grc files ----
    def firsts(self):
        """Numbers of the next string, command, menu, dialog and context."""
        return [len(self.strings) + 1, len(self.commands) + 1, len(self.menus) + 1,
                len(self.dialogs) + 1, len(self.contexts)]

    def read_grc(self, path):
        with open(path, "rb") as f:
            lines = f.read().split(b"\n")
        name = os.path.splitext(os.path.basename(path))[0]
        self.where = (path, 1)
        if not re.match(r"[a-z][a-z0-9_]*$", name) or \
                any(name == f[0] for f in self.files):
            self.error("the name of the file is not one for C, or there are two")
        self.files.append((name, self.firsts()))
        self.block = None
        opened = None
        for n, raw in enumerate(lines, 1):
            self.where = (path, n)
            try:
                try:
                    line = raw.rstrip(b"\r").decode("ascii")
                except UnicodeDecodeError:
                    raise Error("not ASCII")
                t = tokens(line)
                if not t:
                    continue
                if self.block:
                    self.block(t)
                else:
                    self.top(t)
                    opened = self.where
            except Error as e:
                self.error(str(e))
        if self.block:
            self.error("this block has no 'end'", opened)
            self.block = None

    def top(self, t):
        fn = getattr(self, "top_" + t[0], None)
        if isinstance(t[0], Str) or fn is None:
            raise Error("unknown keyword '%s'" % t[0])
        fn(t)

    def top_command(self, t):
        self.count(t, 3, 5, 'command NAME "Title" ["Help line"] [arg]')
        name = self.command(t[1])[0]
        title = self.want_str(t[2], "the title")
        rest = t[3:]
        help_line, arg = "", 0
        if rest and isinstance(rest[0], Str):
            help_line = str(rest.pop(0))
        if rest and rest[0] == "arg" and not isinstance(rest[0], Str):
            arg = 1
            rest.pop(0)
        if rest:
            raise Error("unexpected '%s'" % rest[0])
        if len(help_line) > HINT_W:
            self.error("the help of %s has %d characters: the last line has room for %d"
                       % (name, len(help_line), HINT_W))
        if name == "none":
            raise Error("'none' is reserved")
        self.define("CMD_" + name.upper().replace(".", "_"))
        self.commands.append((name, title, help_line, arg))
        self.cmd_no[name] = len(self.commands)

    def top_context(self, t):
        self.count(t, 2, 4, "context KC_NAME [in KC_OTHER]")
        if len(t) == 3 or (len(t) == 4 and t[2] != "in"):
            raise Error("expected: context KC_NAME [in KC_OTHER]")
        self.define(self.want_name(t[1], "KC_"))
        self.contexts.append(t[1])
        if len(t) == 4:
            if t[3] not in self.contexts[1:-1] or t[3] in self.inside:
                raise Error("%s is no context defined before, or itself in another" % t[3])
            self.inside[t[1]] = t[3]

    def top_own(self, t):
        """own KC_NAME KEY...: here these keys of everywhere, or of the context
        around it, mean something else, and docs/phase2a/keys.md says so."""
        self.count(t, 3, 99, "own KC_NAME KEY...")
        self.own += [(t[1], parse_key(k), self.where) for k in t[2:]]

    def top_string(self, t):
        self.count(t, 3, 3, 'string STR_NAME "text"')
        self.define(self.want_name(t[1], "STR_"))
        text = self.want_str(t[2], "the text")
        if len(text) > TEXT_MAX:
            raise Error("the text is longer than %d characters" % TEXT_MAX)
        self.strings.append((t[1], text))

    # ---- key maps ----
    def top_keymap(self, t):
        self.count(t, 2, 4, "keymap NAME [inherits NAME]")
        if len(t) == 3 or (len(t) == 4 and t[2] != "inherits"):
            raise Error("expected: keymap NAME [inherits NAME]")
        self.block = self.in_keymap
        for self.map in self.maps:
            if self.map["name"] == t[1]:
                # A later block adds to the map.
                if len(t) == 4:
                    raise Error("key map %s is already defined (%s:%d); a "
                                "block that adds to it cannot say 'inherits'"
                                % ((t[1],) + self.map["where"]))
                return
        self.map = {"name": str(t[1]), "binds": [],
                    "parent": str(t[3]) if len(t) == 4 else None,
                    "where": self.where}
        self.maps.append(self.map)

    def in_keymap(self, t):
        if t == ["end"]:
            self.block = None
            return
        t = list(t)
        if len(t) >= 4 and t[1] == "Esc" and len(t[2]) == 1:
            t[1:3] = ["Alt+" + t[2]]
        pre = 0
        if len(t) >= 4 and is_key(t[2]):
            if t[1] == "Esc":
                raise Error("a sequence cannot begin with Esc; write Alt+%s" % t[2])
            pre = parse_key(t.pop(1))
            if pre < 0x100:
                raise Error("a sequence cannot begin with a character")
        self.count(t, 3, 4, "CONTEXT KEY [KEY] COMMAND [ARGUMENT]")
        key = second_key(parse_key(t[1])) if pre else parse_key(t[1])
        ctx = "KC_GLOBAL" if t[0] == "*" else str(t[0])
        binds = self.map["binds"]
        for b in binds:
            if b[0] == ctx and b[1:3] == (pre, key):
                raise Error("%s is already bound in key map %s (%s:%d)"
                            % ((t[1], self.map["name"]) + b[5]))
            if b[0] == ctx and ((pre and b[1:3] == (0, pre)) or
                                (not pre and b[1] == key)):
                raise Error("a key cannot be bound and begin a sequence, too "
                            "(%s:%d)" % b[5])
        cmd = None if t[2] == "none" else self.command(t[2])
        binds.append((ctx, pre, key, cmd, str(t[3]) if len(t) == 4 else "",
                      self.where))

    def finish_map(self, m):
        """Called when all files are read, so that a map inherits what later
        blocks add to its parent. Table rows (context, key, command value, argument) of a map in
        order of preference for labels: its own, then the inherited ones; and
        the first keys of sequences, (context, key). The second keys are bound
        in contexts behind the real ones, one for each first key."""
        rows, seen, chain, pres = [], set(), [], []
        while m:
            if m["name"] in chain:
                self.error("key map %s inherits itself" % m["name"],
                           m["where"])
                break
            chain.append(m["name"])
            for ctx, pre, key, cmd, arg, where in m["binds"]:
                if ctx not in self.contexts:
                    if len(chain) == 1:
                        self.error("unknown context %s" % ctx, where)
                    continue
                c = self.contexts.index(ctx)
                # What a map binds hides an inherited sequence, and the other
                # way round.
                if (c, pre, key) in seen or \
                        (pre and (c, 0, pre) in seen) or \
                        (not pre and (c, key) in pres):
                    continue
                seen.add((c, pre, key))
                if pre:
                    if (c, pre) not in pres:
                        pres.append((c, pre))
                    c = len(self.contexts) + pres.index((c, pre))
                if cmd:
                    n = self.resolve(cmd) if len(chain) == 1 else \
                        self.cmd_no.get(cmd[0], 0)
                    rows.append((c, key, n, arg))
            parent = m["parent"]
            nxt = [x for x in self.maps if x["name"] == parent]
            if parent and not nxt:
                self.error("unknown key map %s" % parent, m["where"])
            m = nxt[0] if nxt else None
        return rows, pres

    # ---- menus ----
    def top_menu(self, t):
        self.count(t, 2, 9, "menu MENU_NAME [KC_NAME...]")
        self.menus.append((t[1], []))
        self.stack = [self.menus[-1][1]]
        self.block = self.in_menu
        self.menu_errors = len(self.errors)
        self.define(self.want_name(t[1], "MENU_"))
        self.menu_of[t[1]] = [(c, self.where) for c in t[2:]]

    def top_extend(self, t):
        """Lines for every popup with this label, whatever file it is in."""
        self.count(t, 2, 2, 'extend "Label"')
        self.extends.append((self.want_str(t[1], "the label"), []))
        self.stack = [[], self.extends[-1][1]]
        self.block = self.in_extend
        self.menu_errors = len(self.errors)

    def in_extend(self, t):
        self.in_menu(t)
        if len(self.stack) == 1:
            self.block = None

    def in_menu(self, t):
        here = self.stack[-1]
        depth = len(self.stack) - 1         # 0 = in the bar
        if t == ["end"]:
            self.stack.pop()
            if not self.stack:
                self.block = None
            # Lines refused for an error do not make it empty.
            if not here and len(self.errors) == self.menu_errors:
                raise Error("empty menu")
        elif t[0] == "popup":
            self.count(t, 2, 2, 'popup "Label"')
            if depth == 2:
                # Read on to its end, or every later line is an error too.
                self.stack.append([])
                raise Error("popups nest only one level deep")
            items = []
            here.append(("popup", self.want_str(t[1], "the label"), items))
            hot = re.search("&([^&])", t[1].replace("&&", ""))
            if depth == 0 and hot:
                self.mark(hot.group(1).lower(), t[1])
            self.stack.append(items)
        elif t[0] == "item":
            if depth == 0:
                raise Error("an item must be inside a popup")
            self.count(t, 3, 4, 'item "Label" COMMAND ["argument"]')
            here.append(("item", self.want_str(t[1], "the label"),
                         self.command(t[2]),
                         str(t[3]) if len(t) == 4 else ""))
        elif t[0] == "separator":
            if depth == 0:
                raise Error("a separator must be inside a popup")
            self.count(t, 1, 1, "separator")
            here.append(("separator",))
        else:
            raise Error("unknown menu line '%s'" % t[0])

    def mark(self, letter, label):
        """Notes the marked letter of a menu in the bar."""
        menu = self.menus[-1][0]
        for m, c, other, _ in self.marks:
            if m == menu and c == letter:
                self.error('"%s" and "%s" have the same marked letter' % (other, label))
        self.marks.append((menu, letter, label, self.where))

    def check_marks(self):
        """A key that is bound everywhere comes before the menus: Alt+letter
        would never open one that has this letter. A menu with one popup has no
        bar, it comes up at the cursor."""
        bound = {}
        for m in self.maps:
            for ctx, pre, key, cmd, _, where in m["binds"]:
                if ctx == "KC_GLOBAL" and cmd and (pre or key) & 0xF000 == ALT:
                    bound.setdefault((pre or key) & 0xFFF, (cmd[0],) + where)
        bars = [name for name, popups in self.menus if len(popups) > 1]
        for menu, letter, label, where in self.marks:
            if menu in bars and ord(letter) in bound:
                self.error('Alt+%s cannot open "%s": it is %s everywhere (%s:%d)'
                           % ((letter.upper(), label) + bound[ord(letter)]), where)

    def in_force(self, m):
        """(context, key) -> (command, argument, where) of a map, with what it
        inherits. None: the map says "none". First keys of sequences count."""
        out, seen = {}, set()
        while m and m["name"] not in seen:
            seen.add(m["name"])
            for ctx, pre, key, cmd, arg, where in m["binds"]:
                out.setdefault((ctx, pre or key), (cmd and cmd[0], arg, where))
            m = next((x for x in self.maps if x["name"] == m["parent"]), None)
        return out

    def around(self, ctx):
        """The contexts that are asked for a key, one after the other."""
        out = [ctx] + ([self.inside[ctx]] if ctx in self.inside else [])
        return out + ["KC_GLOBAL"] * (ctx != "KC_GLOBAL")

    def check_keys(self):
        """What the maps of today promise (docs/phase2a/keys.md, a and f.3): no key
        of a program hides one of its menus; none hides a key that means the same
        everywhere unless a line "own" says that it shall; a key that some
        terminals cannot tell from another is not the only one of its command."""
        for menu, ctxs in self.menu_of.items():
            for ctx, where in ctxs:
                if ctx not in self.contexts:
                    self.error("unknown context %s" % ctx, where)
        own = {}
        for ctx, key, where in self.own:
            if ctx not in self.contexts:
                self.error("unknown context %s" % ctx, where)
            own[ctx, key] = where
        used = set()
        for m in self.maps:
            force = self.in_force(m)
            force = {k: v for k, v in force.items() if v[0]}
            for (ctx, key), (cmd, arg, where) in force.items():
                if m["name"] in OLD_MAPS:
                    continue
                for outer in self.around(ctx)[1:]:
                    other = force.get((outer, key))
                    if other and other[:2] != (cmd, arg):
                        used.add((ctx, key))
                        if (ctx, key) not in own:
                            self.error("%s is %s elsewhere (%s:%d); if it shall be %s in %s, say "
                                       "'own'" % ((key_name(key), other[0]) + other[2] + (cmd, ctx)),
                                       where)
                if key in UNSURE and not any(
                        v[:2] == (cmd, arg) and k[0] == ctx and k[1] not in UNSURE
                        for k, v in force.items()):
                    self.error("%s cannot be told apart on every terminal: %s needs a second key"
                               % (key_name(key), cmd), where)
            if m["name"] in OLD_MAPS:
                continue
            for menu, letter, label, where in self.marks:
                for ctx, _ in self.menu_of.get(menu, ()):
                    for c in self.around(ctx):
                        hit = force.get((c, ALT | ord(letter)))
                        if hit:
                            self.error('Alt+%s cannot open "%s" in %s: it is %s (%s:%d)' % (
                                (letter.upper(), label, ctx, hit[0]) + hit[2]), where)
                            break
        if any(m["name"] not in OLD_MAPS for m in self.maps):
            for (ctx, key), where in own.items():
                if (ctx, key) not in used and ctx in self.contexts:
                    self.error("%s in %s hides nothing" % (key_name(key), ctx), where)

    def popup_words(self, blob, popup):
        """Appends a popup to the blob and returns its place."""
        rows = []
        for it in popup:
            if it[0] == "separator":
                rows += [0, 0, 0]
            elif it[0] == "item":
                rows += [blob.ref(it[1]), self.resolve(it[2]), blob.ref(it[3])]
            else:
                rows += [blob.ref(it[1]), 0, self.popup_words(blob, it[2])]
        at = 2 * len(blob.words)
        blob.words += [len(popup)] + rows
        return at

    def menu_blob(self, popups):
        blob = Blob()
        blob.words = [len(popups)] + 2 * len(popups) * [0]
        for i, p in enumerate(popups):
            more = [line for label, lines in self.extends if label == p[1]
                    for line in lines]
            blob.words[1 + 2 * i] = blob.ref(p[1])
            blob.words[2 + 2 * i] = self.popup_words(blob, p[2] + more)
        return blob.data()

    # ---- dialogs ----
    def top_dialog(self, t):
        self.count(t, 5, 6, 'dialog DLG_NAME "Title" WIDTH HEIGHT [test]')
        if len(t) == 6 and t[5] != "test":
            raise Error("unknown option '%s'" % t[5])
        self.letters = len(t) == 5
        self.dlg_where = self.where
        self.dlg_errors = len(self.errors)
        self.block = self.in_dialog
        self.dlg = [t[1], str(t[2]), 82, 26, []]
        self.page = 0
        self.dialogs.append(self.dlg)
        self.define(self.want_name(t[1], "DLG_"))
        self.want_str(t[2], "the title")
        self.dlg[2] = self.want_int(t[3], "the width", 4, 80)
        self.dlg[3] = self.want_int(t[4], "the height", 3, 24)

    def in_dialog(self, t):
        if t == ["end"]:
            self.block = None
            if self.letters and len(self.errors) == self.dlg_errors:
                self.check_letters(self.dlg)
            return
        if t[0] == "page" and not isinstance(t[0], Str):
            self.count(t, 2, 2, "page NUMBER")
            tabs = [c for c in self.dlg[4] if c[0] == CONTROLS["tabs"][0]]
            if not tabs:
                raise Error("a page needs a tabs control before it")
            self.page = self.want_int(t[1], "the page", 0,
                                      tabs[0][8].count("|") + 1)
            return
        if isinstance(t[0], Str) or t[0] not in CONTROLS:
            raise Error("unknown control '%s'" % t[0])
        kind, tall, labelled, options = CONTROLS[t[0]]
        usage = "%s ID X Y WIDTH%s%s%s" % (
            t[0], " HEIGHT" if tall else "",
            ' "Label"' if labelled else "",
            "".join(" [%s]" % o for o in options))
        rest = list(t[1:])
        if len(rest) < 4 + tall:
            raise Error("expected: " + usage)
        name = rest.pop(0)
        if name != "-" and name not in PREDEFINED_IDS:
            self.want_name(name, "ID_")
        x = self.want_int(rest.pop(0), "x", 0, 79)
        y = self.want_int(rest.pop(0), "y", 0, 23)
        w = self.want_int(rest.pop(0), "the width", 1, 80)
        h = self.want_int(rest.pop(0), "the height", 1, 24) if tall else 1
        label, flags, limit = "", 0, 80 if "max" in options else 0
        if rest and isinstance(rest[0], Str):
            if labelled is False:
                raise Error("a control of kind %s has no label" % t[0])
            label = str(rest.pop(0))
        elif labelled:
            raise Error("expected: " + usage)
        for o in rest:
            key, eq, value = o.partition("=")
            if isinstance(o, Str) or key not in options or \
                    bool(eq) != (key == "max"):
                raise Error("unknown option '%s'; expected: %s" % (o, usage))
            if eq:
                limit = self.want_int(value, "max", 1, 255)
            else:
                flags |= OPTION_BITS[key]
        if x + w > self.dlg[2] - 2 or y + h > self.dlg[3] - 2:
            raise Error("the control reaches outside the client area "
                        "(%d x %d)" % (self.dlg[2] - 2, self.dlg[3] - 2))
        self.check_fits(t[0], label, w, h)
        no = 0
        if name != "-":
            if name not in self.ids:
                self.ids[name] = 100 + len(self.ids) - len(PREDEFINED_IDS)
            no = self.ids[name]
            if any(c[1] == no for c in self.dlg[4]):
                raise Error("%s is used twice in this dialog" % name)
        if t[0] == "tabs":
            if self.page or any(c[0] == kind for c in self.dlg[4]):
                raise Error("a dialog has one tabs control, before its pages")
            if label.count("|") >= PAGES:
                raise Error("more than %d pages" % PAGES)
        self.dlg[4].append((kind | self.page << 4, no, x, y, w, h, flags, limit,
                            label))

    def check_fits(self, kind, label, w, h):
        """The text of a control has to be inside of it, as tui_ctl.c paints it. What
        the program puts there is not known here."""
        if kind == "text":
            rows = wrapped(label, w)
            if len(rows) > h or any(len(r) > w for r in rows):
                self.error("the text takes %d lines of %d, the field has %d of %d: %s" % (
                    len(rows), max(map(len, rows)), h, w, " / ".join(rows)))
            return
        need = shown(label)
        if kind == "tabs":
            need = sum(shown(x) + 3 for x in label.split("|")) - 1
        elif need:
            need += {"check": 4, "radio": 4, "button": 2, "group": 4}.get(kind, 0)
        if need > w:
            self.error('the %s "%s" needs a width of %d, not %d' % (kind, label, need, w))

    def check_letters(self, dlg):
        """Every field, list, box and button has a marked letter, and none stands
        twice on a page (OWN-13). O and C are OK and Cancel, unless a label has no
        other letter. Whose label is set by the program has to see to it."""
        kinds = {v[0]: k for k, v in CONTROLS.items()}
        name, where = dlg[0], self.dlg_where
        found, label = [], ""           # (page, letter, label)
        rows = set()                    # (page, y) where "with" has its letter

        for c in dlg[4]:
            kind, page, text = kinds[c[0] & 15], c[0] >> 4, c[8]
            if kind in ("text", "progress"):
                continue
            if kind == "tabs":
                found += [(0, marked(x), x) for x in text.split("|")]
                label = ""
                continue
            if kind in ("label", "group"):
                if marked(text):
                    found.append((page, marked(text), text))
                if marked(text) or (kind == "label" and c[1]):
                    label = text or "set by the program"
                continue
            if c[6] & OPTION_BITS["with"]:
                if (page, c[3]) not in rows:
                    self.error("%s: nothing with a marked letter is before the %s at %d,%d" % (
                        name, kind, c[2], c[3]), where)
                label = ""
                continue
            if kind in ("edit", "combo", "list", "tree", "grid"):
                if not label:
                    self.error("%s: a %s at %d,%d has no label with a marked letter" % (
                        name, kind, c[2], c[3]), where)
                rows.add((page, c[3]))
                label = ""
                continue
            rows.add((page, c[3]))
            if kind == "check" and c[1] and not text:
                continue                # the program does it with tui_dlg_mark()
            if c[1] in (PREDEFINED_IDS["IDOK"], PREDEFINED_IDS["IDCANCEL"]) and not marked(text):
                continue
            if marked(text) != {1: "o", 2: "c"}.get(c[1], "-"):
                found.append((page, marked(text), text))
            label = ""
        taken = [x for _, x, _ in found]
        for i, (page, x, text) in enumerate(found):
            if not x:
                self.error('%s: "%s" has no marked letter' % (name, text), where)
                continue
            for page2, y, other in found[:i]:
                if x == y and (page == page2 or 0 in (page, page2)):
                    self.error('%s: "%s" and "%s" have the same marked letter' % (
                        name, other, text), where)
            if x in "oc" and any(c[1] == (1 if x == "o" else 2) for c in dlg[4]):
                free = [y for y in text.replace("&", "").lower()
                        if y.isalpha() and y not in taken and y not in "oc"]
                if free:
                    self.error('%s: Alt+%s is %s in a dialog; "%s" can have %s' % (
                        name, x.upper(), "OK" if x == "o" else "Cancel", text, free[0].upper()),
                        where)
                else:
                    self.notes.append('%s: Alt+%s is not %s but "%s"' % (
                        name, x.upper(), "OK" if x == "o" else "Cancel", text))

    # ---- help ----
    def read_help(self, path):
        with open(path, "rb") as f:
            lines = f.read().split(b"\n")
        topic, full = None, False
        for n, raw in enumerate(lines, 1):
            self.where = (path, n)
            if raw.strip() in (b"@full", b"@all"):
                full = raw.strip() == b"@full"
                continue
            if full and self.out_topics:
                continue
            try:
                line = raw.rstrip().decode("ascii")
            except UnicodeDecodeError:
                self.error("not ASCII")
                continue
            if line.startswith("@index "):
                if not topic:
                    self.error("@index before the first @topic")
                    continue
                topic["words"] += [(w.strip(), self.where) for w in
                                   line[7:].split(",") if w.strip()]
                continue
            if line.startswith("@for "):
                if not topic:
                    self.error("@for before the first @topic")
                    continue
                topic["lines"].append((Anchor(line[5:]), self.where))
                continue
            m = re.match(r"@functions\s+([A-Z])\s+([A-Z])$", line)
            if m and topic:
                # The strings come later: see functions().
                topic["lines"].append((m.groups(), self.where))
                continue
            if line.startswith("@"):
                m = re.match(r"@topic\s+([a-z0-9.]+)\s+(\S.*)$", line)
                if not m:
                    self.error("expected: @topic name Title")
                    continue
                name = m.group(1)
                if len(name) > HELP_NAME_MAX:
                    self.error("topic name longer than %d characters"
                               % HELP_NAME_MAX)
                if any(x["name"] == name for x in self.topics):
                    self.error("topic %s is already defined" % name)
                topic = {"name": name, "title": m.group(2), "lines": [],
                         "words": [],
                         "where": self.where}
                self.topics.append(topic)
            elif topic:
                topic["lines"].append((line.replace("\t", "        "),
                                       self.where))
            elif line:
                self.error("text before the first @topic")

    def functions(self, lines):
        """Puts the functions of Calc from one letter to another, with what they
        do, in the place of a line "@functions A F": the strings STR_FN_*."""
        for line, where in lines:
            if not isinstance(line, tuple):
                yield line, where
                continue
            for name, text in self.strings:
                if name.startswith("STR_FN_") and line[0] <= name[7] <= line[1] and \
                        name[7:] not in self.out_funcs:
                    head, does = text.split("\n")[:2]
                    yield "  " + head, where
                    yield "      " + does, where

    def help_text(self, topic):
        """The body: one line per paragraph, indented lines kept as they
        are, links as \\1 name \\2 text \\3. Notes where the lines behind
        @for begin."""
        out, para, waiting = [], [], []
        known = set(t["name"] for t in self.topics)
        only = re.compile(r"\s+(\[\[[^]]*\]\][,;.\s]*)+$")

        def gone(line):
            return only.match(line) and all(x.strip() in self.out_topics for x in
                                            re.findall(r"\[\[([^]|]*)", line))

        def flush():
            if para:
                for names, where in waiting:
                    self.anchor(names, topic, sum(len(p) + 1 for p in out), where)
                del waiting[:]
                out.append(" ".join(p for p, _ in para))
                self.where = para[0][1]
                out[-1] = re.sub(r"(?<!\\)\[\[([^]|]*)(?:\|([^]]*))?\]\]", link,
                                 out[-1]).replace("\\[[", "[[")
                if out[-1][0] == " ":
                    self.check_width(re.sub("\1[^\2]*\2|\3", "", out[-1]))
                del para[:]

        def link(m):
            name = m.group(1).strip()
            if name in self.out_topics:
                return m.group(2) or name
            if name not in known:
                self.error("link to unknown topic '%s'" % name)
            return "\1%s\2%s\3" % (name, m.group(2) or name)

        for line, where in self.functions(topic["lines"]):
            if isinstance(line, Anchor):
                flush()
                waiting.append((line.split(), where))
                continue
            if gone(line):
                continue
            if line == "" or line[0] == " ":
                flush()
                if line:
                    para.append((line, where))
                    flush()
                elif out and out[-1]:
                    out.append("")
            else:
                para.append((line, where))
        flush()
        if waiting and not self.out_topics:
            self.error("nothing follows the @for", waiting[0][1])
        while out and out[-1] == "":
            out.pop()
        return "".join(p + "\n" for p in out)

    def check_width(self, line):
        """A line shown as it is must fit into the narrowest box. Of a longer one
        the viewer wraps the last column, if that begins in the left half
        (hang() in src/tui/tui_help.c)."""
        cols = [m.end() for m in re.finditer(r"(?<=\S)  +", line)]
        if len(line) > HELP_WIDTH and not (cols and cols[-1] <= HELP_TABLE):
            self.error("%d characters: at most %d fit, unless the last column "
                       "begins before %d" % (len(line), HELP_WIDTH, HELP_TABLE + 1))

    def anchor(self, names, topic, at, where):
        """F1 on these commands and in these dialogs leads to this place. Each
        program can have one for a command that several have."""
        for name in names:
            no = self.cmd_no.get(name)
            if name.startswith("DLG_"):
                no = [0x8000 + i for i, d in enumerate(self.dialogs, 1)
                      if d[0] == name]
                no = no[0] if no else None
            if no is None:
                self.error("unknown command or dialog '%s'" % name, where)
            elif name not in self.out_cmds:
                top = topic["name"].split(".")[0]
                places = self.anchors.setdefault(no, [])
                if top in [t.split(".")[0] for t, _ in places]:
                    self.error("%s has a place in the help already" % name, where)
                places.append((topic["name"], at))

    def without_anchor(self):
        """The commands that are in menus and the dialogs F1 knows nothing of."""
        used = set()

        def walk(rows):
            for it in rows:
                if it[0] == "item":
                    used.add(self.resolve(it[2]))
                elif it[0] == "popup":
                    walk(it[2])

        for _, popups in self.menus:
            for p in popups:
                walk(p[2])
        for _, rows in self.extends:
            walk(rows)
        return ([c[0] for i, c in enumerate(self.commands, 1)
                 if i in used and i not in self.anchors],
                [d[0] for i, d in enumerate(self.dialogs, 1)
                 if i | 0x8000 not in self.anchors])

    def index_entries(self):
        """(word, topic, where) for the title and the @index words of each topic.
        What several have in common is told apart by the program it is of, or
        else by the title: "Export and Import (Calc)"."""
        titles = dict((t["name"], t["title"]) for t in self.topics)
        found = [(t["title"], t["name"], t["where"]) for t in self.topics]
        for t in self.topics:
            found += [(w, t["name"], where) for w, where in t["words"]]
        groups = {}
        for word, name, _ in found:
            groups.setdefault(word.lower(), []).append(name)
        entries = []
        for word, name, where in found:
            same = groups[word.lower()]
            if len(set(same)) > 1:
                tops = [n.split(".")[0] for n in same]
                top = name.split(".")[0]
                if tops.count(top) > 1 or titles.get(top, word) == word:
                    top = name
                if titles.get(top, word) != word:
                    word = "%s (%s)" % (word, titles[top])
            entries.append((word, name, where))
        return entries

    def add_index(self):
        """The topic "index": a link to each of the others under its title and
        under the words of its @index lines, sorted. The printed manual makes
        its index of it, too (src/app/appman.c)."""
        if not self.topics:
            return
        for t in self.topics:
            if t["name"] == "index":
                self.error("topic index is made by the compiler", t["where"])
                return
        entries = self.index_entries()
        seen = set()
        for word, name, where in entries:
            if (word.lower(), name) in seen:
                self.error("'%s' is in the index already" % word, where)
            if "|" in word or "]" in word or len(word) > 60:
                self.error("'%s' cannot be in the index" % word, where)
            seen.add((word.lower(), name))
        self.topics.append({
            "name": "index", "title": "Index", "where": self.where,
            "lines": [("  [[%s|%s]]" % (name, word), where) for
                      word, name, where in
                      sorted(entries, key=lambda e: (e[0].lower(), e[1]))]})

    def help_file(self):
        self.add_index()
        topics = sorted(self.topics, key=lambda t: t["name"])
        first = 0
        if self.topics:
            names = [t["name"] for t in topics]
            first = names.index("contents" if "contents" in names
                                else self.topics[0]["name"])
        texts = [(t["title"] + "\n" + self.help_text(t)).encode("ascii")
                 for t in topics]
        anchors = b"".join(
            no.to_bytes(2, "big") + names.index(name).to_bytes(2, "big") +
            at.to_bytes(2, "big") for no in sorted(self.anchors) for name, at in self.anchors[no])
        head = b"GUSHLP2\n" + len(topics).to_bytes(2, "big") + \
            first.to_bytes(2, "big") + (len(anchors) // 6).to_bytes(2, "big")
        at = len(head) + len(topics) * (HELP_NAME_MAX + 1 + 6) + len(anchors)
        index, body = b"", b""
        for t, text in zip(topics, texts):
            if len(text) > HELP_TOPIC_MAX:
                self.error("topic %s is longer than %d bytes"
                           % (t["name"], HELP_TOPIC_MAX), t["where"])
            index += t["name"].encode("ascii").ljust(HELP_NAME_MAX + 1, b"\0")
            index += (at + len(body)).to_bytes(4, "big")
            index += (len(text) & 0xFFFF).to_bytes(2, "big")
            body += text
        return head + index + anchors + body

    # ---- output ----
    @staticmethod
    def dialog_blob(dlg):
        _, title, w, h, controls = dlg
        blob = Blob()
        blob.words += [blob.ref(title), w << 8 | h, len(controls)]
        for kind, no, x, y, cw, ch, flags, limit, label in controls:
            blob.words += [kind << 8 | flags, no, x << 8 | y, cw << 8 | ch,
                           limit, blob.ref(label)]
        return blob.data()

    def items(self, lo, hi):
        """The data of the items numbered lo[kind] .. hi[kind] - 1: those of
        gr_NAME.c and those of gr_NAME_m.c."""
        def z(text):
            return text.encode("ascii") + b"\0"

        texts = [z(t) for _, t in self.strings[lo[0] - 1:hi[0] - 1]]
        texts += [z(c) for c in self.contexts[lo[4]:hi[4]]]
        out = []
        for name, title, help_line, arg in self.commands[lo[1] - 1:hi[1] - 1]:
            out += [z(name), z(title), z(help_line), b"1\0" if arg else b"\0"]
        out += [self.menu_blob(m[1]) for m in self.menus[lo[2] - 1:hi[2] - 1]]
        out += [self.dialog_blob(d) for d in self.dialogs[lo[3] - 1:hi[3] - 1]]
        return texts, out

    def tables(self):
        """All of the output that needs checking."""
        self.last = self.firsts()
        for _, lines in self.extends:
            self.popup_words(Blob(), lines)     # errors, if no menu has it
        ends = [f[1] for f in self.files[1:]] + [self.last]
        self.data = []          # (file name, items)
        for (name, lo), hi in zip(self.files, ends):
            for end, its in zip(("", "_m"), self.items(lo, hi)):
                if sum(len(d) + (len(d) & 1) for d in its) > DATA_MAX:
                    self.error("more than %d bytes of resources" % DATA_MAX,
                               (name + ".grc", 1))
                self.data.append((name + end, its))
        self.key_maps, self.key_args = [], []
        for m in self.maps:
            rows, pres = self.finish_map(m)
            if m["name"] in self.out_maps:
                continue
            order = sorted(range(len(rows)), key=lambda r: rows[r][:2])
            ents = []
            ctx = [sum(1 for r in rows if r[0] < c)
                   for c in range(len(self.contexts) + len(pres) + 1)]
            for r in order:
                _, key, cmd, arg = rows[r]
                if arg:
                    if (cmd, arg) not in self.key_args:
                        self.key_args.append((cmd, arg))
                    cmd = 0x8000 | self.key_args.index((cmd, arg))
                ents += [key, cmd]
            pos = dict((r, k) for k, r in enumerate(order))
            pref = [pos[r] for r in
                    sorted(range(len(rows)), key=lambda r: (rows[r][2], r))]
            if len(m["name"]) > 9:
                self.error("the name of a key map has more than 9 letters", m["where"])
            self.key_maps.append((m["name"], len(rows), len(pres),
                                  ctx + ents + pref + [v for p in pres for v in p]))

    def header(self):
        out = ["/* gusres.h -- generated by tools/grc.py from src/res/. */",
               "#ifndef GUSRES_H", "#define GUSRES_H", "",
               '#include "gus.h"', ""]

        def group(title, rows):
            out.append("/* %s */" % title)
            out.extend("#define %s %d" % r for r in rows)
            out.append("")

        group("commands", [("CMD_" + name.upper().replace(".", "_"), i)
                           for name, i in self.cmd_no.items()])
        group("key contexts", [(c, i) for i, c in enumerate(self.contexts)])
        group("strings", [(s[0], i) for i, s in enumerate(self.strings, 1)])
        group("menus", [(m[0], i) for i, m in enumerate(self.menus, 1)])
        group("dialogs", [(d[0], i) for i, d in enumerate(self.dialogs, 1)])
        group("control ids", list(self.ids.items()))
        return "\n".join(out + ["#endif", ""])

    @staticmethod
    def array(kind, name, values):
        out = ["", "%s %s[%d] = {" % (kind, name, len(values))]
        u = "U" if "u16" in kind else ""
        for i in range(0, len(values), 12):
            out.append("    " + ", ".join("%d%s" % (v, u) for v in values[i:i + 12]) +
                       ("," if i + 12 < len(values) else ""))
        return out + ["};"]

    def source(self):
        """gusres.c: what stays in memory, and the key maps."""
        out = ["/* gusres.c -- generated by tools/grc.py from src/res/. */",
               '#include "gus.h"', '#include "tui_grc.h"', ""]
        for name, _ in self.data:
            out.append("extern const u8 *gr_%s(u16 item, u8 *to, u16 *len);" % name)
        if len({name_sum(name) for name, _ in self.files}) < len(self.files):
            raise Error("two files of src/res/ have one sum of their names; change name_sum()")
        out += ["", "const GrFile GR_FAR gr_files[] = {"]
        for name, first in self.files:
            out.append("    { { gr_%s, gr_%s_m }, { %s }, %uU }," % (
                name, name, ", ".join(map(str, first)), name_sum(name)))
        out += ["    { { 0, 0 }, { %s }, 0 }" % ", ".join(map(str, self.last)), "};",
                "const u16 gr_nfile = %d;" % len(self.files)]
        byname = sorted((i for i, c in enumerate(self.commands) if c[0]),
                        key=lambda i: self.commands[i][0])
        out += self.array("const u16 GR_FAR", "gr_cmd_sorted", [i + 1 for i in byname] or [0])
        out.append("const u16 gr_ncmd = %d;" % len(byname))
        sums = []
        for name in [c[0] for c in self.commands] or [""]:
            h = 0
            for x in name.encode("ascii"):
                h = (h * 31 + x) & 0xFFFF
            sums.append(h)
        out += self.array("const u16 GR_FAR", "gr_cmd_sum", sums)
        out += ["", "const GrMap GR_FAR gr_maps[] = {"]
        out += ['    { "%s", %d, %d }%s' % (name, n, k, "," if i + 1 < len(self.key_maps) else "")
                for i, (name, n, k, _) in enumerate(self.key_maps)]
        out += ["};", "const u16 gr_nmap = %d;" % len(self.key_maps)]
        out += self.array("const u8 GR_FAR", "gr_inside",
                          [self.contexts.index(self.inside.get(c, "KC_GLOBAL")) for c in self.contexts])
        args, text = [], b"\0"
        for cmd, arg in self.key_args or [(0, "")]:
            args += [cmd, len(text)]
            text += arg.encode("ascii") + b"\0"
        out += self.array("const u16 GR_FAR", "gr_key_args", args)
        out += self.array("const u8 GR_FAR", "gr_key_text", list(text))
        return "\n".join(out + [""])

    def maps_source(self):
        """gr_maps.c: the key maps, one after the other."""
        words, at = [], []
        for _, _, _, w in self.key_maps:
            at.append(len(words))
            words += w
        at.append(len(words))
        return "\n".join(
            ["/* gr_maps.c -- generated by tools/grc.py from src/res/. */",
             '#include "gus.h"', '#include "tui_grc.h"'] +
            self.array("static const u16 GR_CODE", "start", at) +
            self.array("static const u16 GR_CODE", "data", words) +
            ["", "const u16 *gr_map(u16 map, u16 *to)", "{",
             "    GR_WORDS(to, data, start[map], start[map + 1]);", "}", ""])

    def file_source(self, name, items):
        """gr_NAME.c or gr_NAME_m.c: items of a file."""
        start, data = [], b""
        for d in items:
            start.append(len(data))
            data += d + b"\0" * (len(d) & 1)
        start.append(len(data))
        return "\n".join(
            ["/* gr_%s.c -- generated by tools/grc.py from src/res/%s.grc. */" % (
                name, name[:-2] if name.endswith("_m") else name),
             '#include "gus.h"', '#include "tui_grc.h"', "",
             "const u8 *gr_%s(u16 item, u8 *to, u16 *len);" % name] +
            self.array("static const u16 GR_CODE", "start", start) +
            self.array("static const u8 GR_CODE", "data", list(data) or [0]) +
            ["", "const u8 *gr_%s(u16 item, u8 *to, u16 *len)" % name, "{",
             "    GR_BYTES(to, len, data, start[item], start[item + 1]);", "}", ""])


def write_changed(path, data):
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return
    except OSError:
        pass
    with open(path, "wb") as f:
        f.write(data)


def main():
    ap = argparse.ArgumentParser(description="TUI resource compiler")
    ap.add_argument("--check", action="store_true",
                    help="report errors, write nothing")
    ap.add_argument("-o", dest="out", help="output directory")
    ap.add_argument("--anchors", action="store_true",
                    help="list what F1 has no place for, write nothing")
    ap.add_argument("--leave-out", metavar="LIST", help="what an edition does not have")
    ap.add_argument("--notes", action="store_true",
                    help="also tell where Alt+O and Alt+C are not OK and Cancel")
    ap.add_argument("files", nargs="+")
    a = ap.parse_args()
    if not (a.check or a.anchors or a.out):
        ap.error("-o DIR, --check or --anchors is needed")

    c = Compiler()
    if a.leave_out:
        c.read_list(a.leave_out)
    for path in sorted(a.files, key=lambda p: (
            KIT.index(os.path.basename(p)) if os.path.basename(p) in KIT else len(KIT),
            os.path.basename(p), p)):
        try:
            if path.endswith(".grc"):
                c.read_grc(path)
            elif path.endswith(".txt"):
                c.read_help(path)
            else:
                c.error("neither .grc nor .txt", (path, 0))
        except OSError as e:
            c.error(e.strerror, (path, 0))
    if not c.maps and not c.errors:
        c.error("no key map is defined", (a.files[0], 0))
    c.check_marks()
    c.check_keys()
    c.leave_out()
    try:
        c.tables()
        hlp = c.help_file()
    except Error as e:
        c.error(str(e))
    if c.errors:
        for e in c.errors:
            sys.stderr.write(e + "\n")
        return 1
    if a.notes:
        for note in c.notes:
            print(note)
    if a.anchors:
        cmds, dlgs = c.without_anchor()
        print("help: no @for line for %d commands of menus and %d dialogs" %
              (len(cmds), len(dlgs)))
        for n in cmds + dlgs:
            print("  " + n)
    elif not a.check:
        os.makedirs(a.out, exist_ok=True)
        out = [("gusres.h", c.header()), ("gusres.c", c.source()),
               ("gr_maps.c", c.maps_source())]
        out += [("gr_%s.c" % n, c.file_source(n, d)) for n, d in c.data]
        for name, text in out:
            write_changed(os.path.join(a.out, name), text.encode())
        write_changed(os.path.join(a.out, "gus.hlp"), hlp)
    return 0


if __name__ == "__main__":
    sys.exit(main())
