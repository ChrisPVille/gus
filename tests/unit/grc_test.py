#!/usr/bin/env python3
"""grc_test.py DIR -- checks tools/grc.py: error messages with file and line,
the help file format, and that unchanged outputs are left alone. Run by
"make test"; DIR is a scratch directory."""
import os, subprocess, sys

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GRC = os.path.join(TOP, "tools", "grc.py")
BASE = 'command a.b "T"\nkeymap m\n  * F1 a.b\nend\n'     # lines 1-4

# (text appended to BASE, line of the error, part of the message)
ERRORS = [
    ("bogus x", 5, "unknown keyword"),
    ('command a.b "X"', 5, "already defined"),
    ('command A.b "X"', 5, "not a command name"),
    ('command x.y "X" "h" foo', 5, "unexpected 'foo'"),
    ('command x.y Title', 5, "must be a quoted string"),
    ('string STR_A "abc', 5, "closing quote"),
    (r'string STR_A "a\q"', 5, "unknown escape"),
    ('string FOO "a"', 5, "of the form STR_"),
    ('string STR_A "\u00e9"', 5, "not ASCII"),
    ("context KC_GLOBAL", 5, "already defined"),
    ("keymap k\n * Ctrl+S a.b\nend", 6, "flow control"),
    ("keymap k\n * Ctrl+Q a.b\nend", 6, "flow control"),
    ("keymap k\n * Ctrl+M a.b\nend", 6, "arrives as Enter"),
    ("keymap k\n * Shift+a a.b\nend", 6, "write a shifted character"),
    ("keymap k\n * F13 a.b\nend", 6, "unknown key"),
    ("keymap k\n * F2 a.c\nend", 6, "unknown command a.c"),
    ("keymap k\n KC_X F2 a.b\nend", 6, "unknown context"),
    ("keymap k\n * F2 a.b\n * F2 a.b\nend", 7, "already bound"),
    ("keymap k inherits z\nend", 5, "unknown key map z"),
    ("keymap k inherits k\nend", 5, "inherits itself"),
    ("keymap m\nend", 5, "already defined"),
    ("menu MENU_A\n item \"X\" a.b\nend", 6, "inside a popup"),
    ('menu MENU_A\n popup "X"\n  item "Y" a.c\n end\nend', 7,
     "unknown command a.c"),
    ('menu MENU_A\n popup "X"\n popup "Y"\n popup "Z"\n  separator\n'
     ' end\n end\n end\nend', 8, "one level"),
    ('menu MENU_A\n popup "X"\n  separator\n end', 5, "no 'end'"),
    ('dialog DLG_A "T" 20 5\n label - 0 0 19 "x"\nend', 6, "client area"),
    ('dialog DLG_A "T" 20 5\n edit - 0 0 9 max=300\nend', 6, "from 1 to 255"),
    ('dialog DLG_A "T" 20 5\n check - 0 0 9 "x" max=3\nend', 6,
     "unknown option"),
    ('dialog DLG_A "T" 20 5\n edit ID_A 0 0 9\n edit ID_A 0 1 9\nend', 7,
     "used twice"),
    ('dialog DLG_A "T" 20 5\n knob ID_A 0 0 9\nend', 6, "unknown control"),
]
HELP_ERRORS = [
    ("stray", 1, "before the first @topic"),
    ("@topic a", 1, "expected: @topic"),
    ("@topic a T\n\nsee [[b|x]]", 3, "unknown topic 'b'"),
    ("@topic a T\n@topic a U", 2, "already defined"),
]
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL grc_test:", what)


def write(name, text):
    with open(name, "w", encoding="utf-8") as f:
        f.write(text)


def grc(*args):
    r = subprocess.run([sys.executable, GRC] + list(args),
                       capture_output=True, text=True)
    return r.returncode, r.stderr


def expect(files, name, line, part):
    rc, err = grc("--check", *files)
    lines = err.splitlines()
    check(rc == 1 and len(lines) == 1 and
          lines[0].startswith("%s:%d: " % (name, line)) and part in lines[0],
          "wanted %s:%d ...%s..., got %r" % (name, line, part, err))


def main():
    d = sys.argv[1]
    os.makedirs(d, exist_ok=True)
    os.chdir(d)
    for text, line, part in ERRORS:
        write("e.grc", BASE + text + "\n")
        expect(["e.grc"], "e.grc", line, part)
    write("ok.grc", BASE)
    for text, line, part in HELP_ERRORS:
        write("h.txt", text + "\n")
        expect(["ok.grc", "h.txt"], "h.txt", line, part)

    # A command may be used before the file that defines it.
    write("a.grc", 'menu MENU_A\n popup "&X"\n  item "Y" a.b\n end\nend\n')
    write("h.txt", "@topic z.last Last\none\ntwo\n\n  as is\n"
          "@topic b First\nto [[z.last|the end]]\n")
    files = ["ok.grc", "h.txt", "a.grc"]
    rc, err = grc("-o", "out", *files)
    check(rc == 0 and err == "", "valid files: " + err)
    with open("out/gus.hlp", "rb") as f:
        h = f.read()
    check(h[:12] == b"GUSHLP1\n\0\2\0\1", "help header %r" % h[:12])
    topics = {}
    for i in range(2):
        e = h[12 + 38 * i:50 + 38 * i]
        at, n = int.from_bytes(e[32:36], "big"), int.from_bytes(e[36:], "big")
        topics[e[:32].rstrip(b"\0")] = h[at:at + n]
    check(topics == {b"b": b"First\nto \1z.last\2the end\3\n",
                     b"z.last": b"Last\none two\n\n  as is\n"},
          "help topics %r" % topics)
    os.utime("out/gusres.h", (1, 1))
    grc("-o", "out", *files)
    check(os.stat("out/gusres.h").st_mtime == 1, "unchanged file rewritten")
    print("%s grc_test.py (%d cases)" % ("FAIL" if fails else "PASS",
                                         len(ERRORS) + len(HELP_ERRORS) + 4))
    return 1 if fails else 0


sys.exit(main())
