#!/usr/bin/env python3
"""keycheck.py DOCUMENT FILE.grc... -- the key maps against their document.

Section c of docs/phase2a/keys.md says, command by command, which keys the map
"modern" has in each program and what a VT100 and a VT220 send. This compares it
with the maps in both directions: a key of the document that is not in the map,
a key of the map that is not in the document, a key given twice, a command of
any map that the document does not name, and a first key that is not the one the
menus will show. Who changes a key changes the table, too. Run by "make test".

What needs no document (a program's key that hides a common one or the title of
a menu) is checked by tools/grc.py whenever the resources are compiled."""
import os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import grc

# The programs as the document calls them, and the contexts of their keys.
PROGRAMS = {
    "Write": "KC_EDIT", "Show": "KC_SHOW", "Notes (text)": "KC_NOTE", "Notes (list)": "KC_NOTES",
    "Calc": "KC_CALC", "Calc (chart)": "KC_CHART", "Cards": "KC_CARDS", "Cal": "KC_CAL",
    "Plan": "KC_PLAN", "Desk": "KC_HOME", "Files": "KC_FILES", "Viewer": "KC_VIEW",
    "Desk lists": "KC_DKLIST", "Found": "KC_FOUND", "Preview": "KC_PREVIEW",
    "Showing": "KC_SHOWING", "Term": "KC_TERM"}
# Sections whose tables have no column "Programs".
SECTIONS = {"Cards": "Cards", "Cal": "Cal", "Plan": "Plan", "Files": "Files",
            "Print preview": "Preview", "Term": "Term"}
TESTS = ("testseq",)                    # a map for the unit tests
# The editor's contexts are one inside the other: only Write does this one.
NOT_THERE = [("Show", "view.outline"), ("Notes (text)", "view.outline")]


def names(cell):
    """The keys in a cell of a table; `Esc X` is Alt+X."""
    found = re.findall(r"`` (.+?) ``|`([^`]+)`", cell.replace("\\|", "\1"))
    keys = [(a or b).replace("\1", "|") for a, b in found]
    return ["Alt+" + k[4:] if k.startswith("Esc ") else k for k in keys]


class Check:
    def __init__(self, document):
        self.faults = []
        self.named = set()              # commands, all sections
        self.first = {}                 # (program, command): the key of the menus
        self.keys = {p: {} for p in PROGRAMS}   # key: command
        self.vt = {p: {} for p in PROGRAMS}
        self.document(document)

    def say(self, *words):
        self.faults.append(" ".join(words))

    def programs(self, section, cells):
        if section in SECTIONS and len(cells) == 6:
            return [SECTIONS[section]]
        text = cells[6]
        if text == "everywhere":
            return list(PROGRAMS)
        but = text.startswith("everywhere but ")
        some = (text[15:] if but else text).split(", ")
        for p in some:
            if p not in PROGRAMS:
                self.say("the document names a program", p)
        return [p for p in PROGRAMS if (p in some) != but]

    def document(self, text):
        section = ""
        for line in text.split("## c. The key table")[1].split("\n## d.")[0].split("\n"):
            if line.startswith("### "):
                section = line[4:]
            m = re.match(r"\| [^`|]+ `([a-z]+\.[a-z0-9. ]+)` \|", line)
            if not m:
                continue
            cmd = m.group(1)
            self.named.add(cmd)
            if "only WordStar" in section:
                continue
            cells = [x.strip() for x in re.split(r"(?<!\\)\|", line)[1:-1]]
            for p in self.programs(section, cells):
                keys = names(cells[1]) + names(cells[2])
                if keys:
                    self.first[p, cmd] = keys[0]
                self.add(self.keys[p], p, keys, cmd)
                if "then move" not in cells[3]:
                    self.add(self.vt[p], p, names(cells[3]), cmd)

    def add(self, table, p, keys, cmd):
        for k in keys:
            if table.get(k, cmd) != cmd:
                self.say("the document has", k, "twice in %s:" % p, table[k], "and", cmd)
            table[k] = cmd

    def compare(self, c):
        maps = {m["name"]: m for m in c.maps}
        for m in c.maps:
            if m["name"] in TESTS:
                continue
            for _, _, _, cmd, arg, _ in m["binds"]:
                if cmd and cmd[0] not in self.named and \
                        "%s %s" % (cmd[0], arg) not in self.named:
                    self.say("the document does not name", cmd[0], "of the map", m["name"])
        for p, context in PROGRAMS.items():
            has, first = in_force(c, maps, "modern", context)
            vt, _ = in_force(c, maps, "modernvt", context)
            for k, cmd in self.keys[p].items():
                if has.get(k) != cmd:
                    self.say(p + ":", k, "is", str(has.get(k)), "but", cmd, "in the document")
            for k, cmd in has.items():
                if k not in self.keys[p] and (p, cmd) not in NOT_THERE:
                    self.say(p + ":", k, "is", cmd, "and not in the document")
            for (program, cmd), k in self.first.items():
                if program == p and first.get(cmd) != k:
                    self.say(p + ": the menu shows", str(first.get(cmd)), "for", cmd, "and not", k)
            for k, cmd in self.vt[p].items():
                if vt.get(k) != cmd:
                    self.say(p + ":", k, "is", str(vt.get(k)), "on a VT100, but", cmd,
                             "in the document")
            for k, cmd in vt.items():
                if has.get(k) != cmd and self.vt[p].get(k) != cmd:
                    self.say(p + ":", k, "is", cmd, "on a VT100 and not in the document")


def in_force(c, maps, name, context):
    """What the keys do in a context, and the first key of each command."""
    force = c.in_force(maps[name])
    keys, first = {}, {}
    for where in c.around(context):
        new = {grc.key_name(key): cmd + (" " + arg if arg else "")
               for (ctx, key), (cmd, arg, _) in force.items() if ctx == where and cmd}
        for k, cmd in new.items():
            if k not in keys:
                keys[k] = cmd
                first.setdefault(cmd, k)
    return keys, first


def main():
    if len(sys.argv) < 3:
        sys.exit("usage: keycheck.py DOCUMENT FILE.grc...")
    with open(sys.argv[1], encoding="utf-8") as f:
        check = Check(f.read())
    c = grc.Compiler()
    for path in sorted(sys.argv[2:], key=lambda p: (
            grc.KIT.index(os.path.basename(p)) if os.path.basename(p) in grc.KIT else len(grc.KIT),
            os.path.basename(p))):
        c.read_grc(path)
    if c.errors:
        sys.exit("\n".join(c.errors))
    check.compare(c)
    for x in check.faults:
        print("keycheck.py:", x)
    print("%s keycheck.py (%d commands, %d keys)" % (
        "FAIL" if check.faults else "PASS", len(check.named),
        sum(len(k) for k in check.keys.values())))
    return 1 if check.faults else 0


if __name__ == "__main__":
    sys.exit(main())
