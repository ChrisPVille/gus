#!/usr/bin/env python3
"""grc.py -- compiles the TUI resources (docs/formats/grc.md).

    grc.py -o DIR FILE...       writes DIR/gusres.h, gusres.c and gus.hlp
    grc.py --check FILE...      only reports errors

FILE is a .grc resource file or a .txt help source. Files are compiled in
alphabetical order. Output files are touched only when their contents
change. The layout of the tables is documented in src/tui/tui_int.h.
"""
import argparse, os, re, sys

POOL_BYTES = 32000          # per string pool, below the 32 KB object limit
POOL_MAX = 4
HELP_TOPIC_MAX = 32000
HELP_NAME_MAX = 31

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
    "edit": (3, False, False, ("max", "num", "password")),
    "check": (4, False, True, ()),
    "radio": (5, False, True, ()),
    "list": (6, True, False, ()),
    "combo": (7, False, False, ("edit", "max")),
    "group": (8, True, True, ()),
    "progress": (9, False, False, ()),
    "button": (10, False, True, ("default",)),
}
OPTION_BITS = {"default": 1, "num": 2, "password": 4, "edit": 8}

NAME = re.compile(r"[A-Z][A-Z0-9_]*$")
COMMAND = re.compile(r"[a-z0-9]+(\.[a-z0-9]+)*$")


class Error(Exception):
    pass


class Str(str):
    """A token that was written in quotes."""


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
        if c in "SQ":
            raise Error("key '%s' is flow control on a serial line and "
                        "cannot be bound" % name)
        if c in "HIM[":
            raise Error("key '%s' arrives as %s" % (name, {
                "H": "Bksp", "I": "Tab", "M": "Enter", "[": "Esc"}[c]))
        if not ("A" <= c <= "Z" or c in "\\]^_"):
            raise Error("key '%s' cannot be sent by a terminal" % name)
        key = ord(c)
    elif mods & ALT:
        key = ord(chr(key).lower())
    return key | mods


class Pools:
    """Strings, each stored once, at even offsets. A reference is
    pool << 14 | offset / 2; 0 is the empty string."""

    def __init__(self):
        self.pools = [bytearray(b"\0\0")]
        self.refs = {"": 0}

    def ref(self, s):
        if s in self.refs:
            return self.refs[s]
        data = s.encode("ascii") + b"\0"
        data += b"\0" * (len(data) & 1)
        if len(self.pools[-1]) + len(data) > POOL_BYTES:
            if len(self.pools) == POOL_MAX:
                raise Error("more than %d KB of text"
                            % (POOL_MAX * POOL_BYTES // 1000))
            self.pools.append(bytearray())
        pool = self.pools[-1]
        r = (len(self.pools) - 1) << 14 | len(pool) >> 1
        pool.extend(data)
        self.refs[s] = r
        return r


class Compiler:
    def __init__(self):
        self.errors = []
        self.names = {"KC_GLOBAL": "predefined"}    # constant -> where
        self.names.update((n, "predefined") for n in PREDEFINED_IDS)
        self.pools = Pools()
        self.commands = []      # (name, title, help, arg)
        self.cmd_no = {}
        self.contexts = ["KC_GLOBAL"]
        self.strings = []       # (name, text)
        self.maps = []          # dict name, parent, binds, where
        self.menus = []         # (name, popups)
        self.dialogs = []       # (name, title, w, h, controls)
        self.ids = dict(PREDEFINED_IDS)
        self.topics = []        # dict name, title, lines, where
        self.where = ("?", 0)
        self.block = None       # handler of lines inside a block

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
    def read_grc(self, path):
        with open(path, "rb") as f:
            lines = f.read().split(b"\n")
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
        if name == "none":
            raise Error("'none' is reserved")
        self.define("CMD_" + name.upper().replace(".", "_"))
        self.commands.append((name, title, help_line, arg))
        self.cmd_no[name] = len(self.commands)

    def top_context(self, t):
        self.count(t, 2, 2, "context KC_NAME")
        self.define(self.want_name(t[1], "KC_"))
        self.contexts.append(t[1])

    def top_string(self, t):
        self.count(t, 3, 3, 'string STR_NAME "text"')
        self.define(self.want_name(t[1], "STR_"))
        self.strings.append((t[1], self.want_str(t[2], "the text")))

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
        self.count(t, 3, 4, "CONTEXT KEY COMMAND [ARGUMENT]")
        key = parse_key(t[1])
        ctx = "KC_GLOBAL" if t[0] == "*" else str(t[0])
        binds = self.map["binds"]
        for b in binds:
            if b[0] == ctx and b[1] == key:
                raise Error("%s is already bound in key map %s (%s:%d)"
                            % ((t[1], self.map["name"]) + b[4]))
        cmd = None if t[2] == "none" else self.command(t[2])
        binds.append((ctx, key, cmd, str(t[3]) if len(t) == 4 else "",
                      self.where))

    def finish_map(self, m):
        """Called when all files are read, so that a map inherits what later
        blocks add to its parent. Table rows (context, key, command value, argument) of a map in
        order of preference for labels: its own, then the inherited ones."""
        rows, seen, chain = [], set(), []
        while m:
            if m["name"] in chain:
                self.error("key map %s inherits itself" % m["name"],
                           m["where"])
                break
            chain.append(m["name"])
            for ctx, key, cmd, arg, where in m["binds"]:
                if ctx not in self.contexts:
                    if len(chain) == 1:
                        self.error("unknown context %s" % ctx, where)
                    continue
                c = self.contexts.index(ctx)
                if (c, key) in seen:
                    continue
                seen.add((c, key))
                if cmd:
                    n = self.resolve(cmd) if len(chain) == 1 else \
                        self.cmd_no.get(cmd[0], 0)
                    rows.append((c, key, n, arg))
            parent = m["parent"]
            nxt = [x for x in self.maps if x["name"] == parent]
            if parent and not nxt:
                self.error("unknown key map %s" % parent, m["where"])
            m = nxt[0] if nxt else None
        return rows

    # ---- menus ----
    def top_menu(self, t):
        self.count(t, 2, 2, "menu MENU_NAME")
        self.menus.append((t[1], []))
        self.stack = [self.menus[-1][1]]
        self.block = self.in_menu
        self.menu_errors = len(self.errors)
        self.define(self.want_name(t[1], "MENU_"))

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

    def menu_words(self, out, popup):
        """Appends a popup to out and returns its offset."""
        rows = []
        for it in popup:
            if it[0] == "separator":
                rows += [0, 0, 0]
            elif it[0] == "item":
                rows += [self.pools.ref(it[1]), self.resolve(it[2]),
                         self.pools.ref(it[3])]
            else:
                rows += [self.pools.ref(it[1]), 0,
                         self.menu_words(out, it[2])]
        at = len(out)
        out += [len(popup)] + rows
        return at

    # ---- dialogs ----
    def top_dialog(self, t):
        self.count(t, 5, 5, 'dialog DLG_NAME "Title" WIDTH HEIGHT')
        self.block = self.in_dialog
        self.dlg = [t[1], str(t[2]), 82, 26, []]
        self.dialogs.append(self.dlg)
        self.define(self.want_name(t[1], "DLG_"))
        self.want_str(t[2], "the title")
        self.dlg[2] = self.want_int(t[3], "the width", 4, 80)
        self.dlg[3] = self.want_int(t[4], "the height", 3, 24)

    def in_dialog(self, t):
        if t == ["end"]:
            self.block = None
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
        no = 0
        if name != "-":
            if name not in self.ids:
                self.ids[name] = 100 + len(self.ids) - len(PREDEFINED_IDS)
            no = self.ids[name]
            if any(c[1] == no for c in self.dlg[4]):
                raise Error("%s is used twice in this dialog" % name)
        self.dlg[4].append((kind, no, x, y, w, h, flags, limit, label))

    # ---- help ----
    def read_help(self, path):
        with open(path, "rb") as f:
            lines = f.read().split(b"\n")
        topic = None
        for n, raw in enumerate(lines, 1):
            self.where = (path, n)
            try:
                line = raw.rstrip().decode("ascii")
            except UnicodeDecodeError:
                self.error("not ASCII")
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
                         "where": self.where}
                self.topics.append(topic)
            elif topic:
                topic["lines"].append((line.replace("\t", "        "),
                                       self.where))
            elif line:
                self.error("text before the first @topic")

    def help_text(self, topic):
        """The body: one line per paragraph, indented lines kept as they
        are, links as \\1 name \\2 text \\3."""
        out, para = [], []
        known = set(t["name"] for t in self.topics)

        def flush():
            if para:
                out.append(" ".join(p for p, _ in para))
                self.where = para[0][1]
                out[-1] = re.sub(r"\[\[([^]|]*)(?:\|([^]]*))?\]\]", link,
                                 out[-1])
                del para[:]

        def link(m):
            name = m.group(1).strip()
            if name not in known:
                self.error("link to unknown topic '%s'" % name)
            return "\1%s\2%s\3" % (name, m.group(2) or name)

        for line, where in topic["lines"]:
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
        while out and out[-1] == "":
            out.pop()
        return "".join(p + "\n" for p in out)

    def add_index(self):
        """The topic "index": links to all others, sorted by title."""
        if not self.topics:
            return
        for t in self.topics:
            if t["name"] == "index":
                self.error("topic index is made by the compiler", t["where"])
                return
        self.topics.append({
            "name": "index", "title": "Index", "where": self.where,
            "lines": [("  [[%s|%s]]" % (t["name"], t["title"]), self.where)
                      for t in sorted(self.topics,
                                      key=lambda t: t["title"].lower())]})

    def help_file(self):
        self.add_index()
        topics = sorted(self.topics, key=lambda t: t["name"])
        first = 0
        if self.topics:
            names = [t["name"] for t in topics]
            first = names.index("contents" if "contents" in names
                                else self.topics[0]["name"])
        head = b"GUSHLP1\n" + len(topics).to_bytes(2, "big") + \
            first.to_bytes(2, "big")
        at = len(head) + len(topics) * (HELP_NAME_MAX + 1 + 6)
        index, body = b"", b""
        for t in topics:
            text = (t["title"] + "\n" + self.help_text(t)).encode("ascii")
            if len(text) > HELP_TOPIC_MAX:
                self.error("topic %s is longer than %d bytes"
                           % (t["name"], HELP_TOPIC_MAX), t["where"])
            index += t["name"].encode("ascii").ljust(HELP_NAME_MAX + 1, b"\0")
            index += (at + len(body)).to_bytes(4, "big")
            index += (len(text) & 0xFFFF).to_bytes(2, "big")
            body += text
        return head + index + body

    # ---- output ----
    def tables(self):
        """All tables: a list of (C type, name, values), and the maps."""
        ref = self.pools.ref
        out = []
        cmds = []
        for name, title, help_line, _ in self.commands:
            cmds += [ref(name), ref(title), ref(help_line)]
        byname = sorted(range(len(self.commands)),
                        key=lambda i: self.commands[i][0])
        out.append(("u16", "gr_cmds", cmds))
        out.append(("u16", "gr_cmd_sorted", [i + 1 for i in byname]))
        out.append(("u8", "gr_cmd_arg", [c[3] for c in self.commands]))
        out.append(("u16", "gr_contexts", [ref(c) for c in self.contexts]))
        out.append(("u16", "gr_strings", [ref(s) for _, s in self.strings]))

        words, starts = [], []
        for _, popups in self.menus:
            tops = []
            for p in popups:
                tops += [ref(p[1]), self.menu_words(words, p[2])]
            starts.append(len(words))
            words += [len(popups)] + tops
        out.append(("u16", "gr_menus", starts))
        out.append(("u16", "gr_menu_data", words))

        words, starts = [], []
        for _, title, w, h, controls in self.dialogs:
            starts.append(len(words))
            words += [ref(title), w << 8 | h, len(controls)]
            for kind, no, x, y, cw, ch, flags, limit, label in controls:
                words += [kind << 8 | flags, no, x << 8 | y, cw << 8 | ch,
                          limit, ref(label)]
        out.append(("u16", "gr_dlgs", starts))
        out.append(("u16", "gr_dlg_data", words))

        maps, args = [], []
        for i, m in enumerate(self.maps):
            rows = self.finish_map(m)
            order = sorted(range(len(rows)), key=lambda r: rows[r][:2])
            ents, ctx = [], []
            for c in range(len(self.contexts) + 1):
                ctx.append(sum(1 for r in rows if r[0] < c))
            for r in order:
                _, key, cmd, arg = rows[r]
                if arg:
                    if [cmd, ref(arg)] not in args:
                        args.append([cmd, ref(arg)])
                    cmd = 0x8000 | args.index([cmd, ref(arg)])
                ents += [key, cmd]
            pos = dict((r, k) for k, r in enumerate(order))
            pref = [pos[r] for r in
                    sorted(range(len(rows)), key=lambda r: (rows[r][2], r))]
            out.append(("u16", "gr_map%d_ctx" % i, ctx))
            out.append(("u16", "gr_map%d_ents" % i, ents))
            out.append(("u16", "gr_map%d_pref" % i, pref))
            maps.append((m["name"], ref(m["name"]), len(rows)))
        out.append(("u16", "gr_key_args", [v for a in args or [[0, 0]]
                                            for v in a]))
        for i in range(POOL_MAX):
            pool = self.pools.pools[i] if i < len(self.pools.pools) else b""
            out.append(("u8", "gr_text%d" % i, list(pool)))
        for _, name, values in out:
            if len(values) * 2 > 32000 and not name.startswith("gr_text"):
                self.error("table %s is too large" % name)
        return out, maps

    def header(self, tables, maps):
        out = ["/* gusres.h -- generated by tools/grc.py from res/. */",
               "#ifndef GUSRES_H", "#define GUSRES_H", "",
               '#include "gus.h"', ""]

        def group(title, rows):
            out.append("/* %s */" % title)
            out.extend("#define %s %d" % r for r in rows)
            out.append("")

        group("commands", [("CMD_" + c[0].upper().replace(".", "_"), i)
                           for i, c in enumerate(self.commands, 1)])
        group("key contexts", [(c, i) for i, c in enumerate(self.contexts)])
        group("strings", [(s[0], i) for i, s in enumerate(self.strings, 1)])
        group("menus", [(m[0], i) for i, m in enumerate(self.menus, 1)])
        group("dialogs", [(d[0], i) for i, d in enumerate(self.dialogs, 1)])
        group("control ids", list(self.ids.items()))
        group("table sizes, for src/tui/tui_res.c and tui_keys.c",
              [("GR_NCMD", len(self.commands)),
               ("GR_NCONTEXT", len(self.contexts)),
               ("GR_NSTRING", len(self.strings)),
               ("GR_NMENU", len(self.menus)), ("GR_NDLG", len(self.dialogs)),
               ("GR_NMAP", len(maps))])
        out += ["/* A key map: see tui_int.h. */", "typedef struct GrMap {",
                "    u16 name;", "    u16 n;", "    const u16 *ctx;",
                "    const u16 *ents;", "    const u16 *pref;", "} GrMap;",
                "", "extern const GrMap gr_maps[GR_NMAP];"]
        for ctype, name, values in tables:
            if not name.startswith("gr_map"):
                out.append("extern const %s %s[%d];"
                           % (ctype, name, max(1, len(values))))
        out += ["", "#endif", ""]
        return "\n".join(out)

    def source(self, tables, maps):
        out = ["/* gusres.c -- generated by tools/grc.py from res/. */",
               '#include "gus.h"', '#include "gusres.h"']
        for ctype, name, values in tables:
            static = "static " if name.startswith("gr_map") else ""
            out += ["", "%sconst %s %s[%d] = {"
                    % (static, ctype, name, max(1, len(values)))]
            values = values or [0]
            for i in range(0, len(values), 12):
                out.append("    " + ", ".join(
                    "%dU" % v if ctype == "u16" else "%d" % v
                    for v in values[i:i + 12]) +
                    ("," if i + 12 < len(values) else ""))
            out.append("};")
        out += ["", "const GrMap gr_maps[GR_NMAP] = {"]
        for i, (_, ref, n) in enumerate(maps):
            out.append("    { %dU, %d, gr_map%d_ctx, gr_map%d_ents, "
                       "gr_map%d_pref }%s"
                       % (ref, n, i, i, i, "," if i + 1 < len(maps) else ""))
        out += ["};", ""]
        return "\n".join(out)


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
    ap.add_argument("files", nargs="+")
    a = ap.parse_args()
    if not a.check and not a.out:
        ap.error("-o DIR or --check is needed")

    c = Compiler()
    # core.grc has the key maps the others add to.
    for path in sorted(a.files, key=lambda p: (os.path.basename(p) != "core.grc",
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
    try:
        tables, maps = c.tables()
        hlp = c.help_file()
    except Error as e:
        c.error(str(e))
    if c.errors:
        for e in c.errors:
            sys.stderr.write(e + "\n")
        return 1
    if not a.check:
        os.makedirs(a.out, exist_ok=True)
        for name, data in (("gusres.h", c.header(tables, maps).encode()),
                           ("gusres.c", c.source(tables, maps).encode()),
                           ("gus.hlp", hlp)):
            write_changed(os.path.join(a.out, name), data)
    return 0


if __name__ == "__main__":
    sys.exit(main())
