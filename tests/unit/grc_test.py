#!/usr/bin/env python3
"""grc_test.py DIR -- checks tools/grc.py: error messages with file and line,
the help file format, and that unchanged outputs are left alone. Run by
"make test"; DIR is a scratch directory."""
import os, re, subprocess, sys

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
    ("keymap k\n * a b a.b\nend", 6, "cannot begin with a character"),
    ("keymap k\n * F2 a.b\n * F2 x a.b\nend", 7, "begin a sequence, too"),
    ("keymap k\n * F2 x a.b\n * F2 a.b\nend", 7, "begin a sequence, too"),
    ("keymap k\n * F2 x a.b\n * F2 Ctrl+X a.b\nend", 7, "already bound"),
    ("keymap abcdefghij\n * F2 a.b\nend", 5, "more than 9 letters"),
    ('extend "&Help"\n  item "X" a.c\nend', 6, "unknown command a.c"),
    ('dialog DLG_A "T" 20 5\n page 1\nend', 6, "tabs control before"),
    ('dialog DLG_A "T" 20 5\n tabs ID_A 0 0 9 "A|B"\n page 3\nend', 7,
     "from 0 to 2"),
    ("keymap k\n * Ctrl+[ a.b\nend", 6, "arrives as Esc"),
    ("keymap k\n * Ctrl+M a.b\nend", 6, "a.b needs a second key"),
    ("keymap k\n * Esc Enter a.b\nend", 6, "cannot begin with Esc"),
    # What a program does to the keys that are the same everywhere.
    ('context KC_E\ncommand c.d "U"\nkeymap m\n KC_E F1 c.d\nend', 8,
     "F1 is a.b elsewhere (e.grc:3)"),
    ('context KC_E\ncontext KC_F in KC_E\ncommand c.d "U"\nkeymap m\n KC_E F2 c.d\n'
     " KC_F F2 a.b\nend", 10, "F2 is c.d elsewhere (e.grc:9)"),
    ("context KC_E\nown KC_E F2", 6, "F2 in KC_E hides nothing"),
    ("context KC_E in KC_F", 5, "no context defined before"),
    ('context KC_E\ncommand c.d "U"\nkeymap m\n KC_E Alt+X c.d\nend\nmenu MENU_A KC_E\n'
     ' popup "&X"\n  separator\n end\n popup "&Y"\n  separator\n end\nend', 11,
     'Alt+X cannot open "&X" in KC_E: it is c.d (e.grc:8)'),
    ("keymap k\n * Shift+a a.b\nend", 6, "write a shifted character"),
    ("keymap k\n * F13 a.b\nend", 6, "unknown key"),
    ("keymap k\n * F2 a.c\nend", 6, "unknown command a.c"),
    ("keymap k\n KC_X F2 a.b\nend", 6, "unknown context"),
    ("keymap k\n * F2 a.b\n * F2 a.b\nend", 7, "already bound"),
    ("keymap k inherits z\nend", 5, "unknown key map z"),
    ("keymap k inherits k\nend", 5, "inherits itself"),
    ("keymap m inherits m\nend", 5, "already defined (e.grc:2)"),
    ("keymap m\n * F1 a.b\nend", 6, "already bound in key map m (e.grc:3)"),
    ("keymap m\n * F1 none\nend", 6, "already bound"),
    ("menu MENU_A\n item \"X\" a.b\nend", 6, "inside a popup"),
    ('menu MENU_A\n popup "X"\n  item "Y" a.c\n end\nend', 7,
     "unknown command a.c"),
    ('menu MENU_A\n popup "X"\n popup "Y"\n popup "Z"\n  separator\n'
     ' end\n end\n end\nend', 8, "one level"),
    ('menu MENU_A\n popup "X"\n  separator\n end', 5, "no 'end'"),
    # The marked letters of a menu bar: each once, and none that is a key everywhere.
    ('menu MENU_A\n popup "&X"\n  separator\n end\n popup "Y&x"\n  separator\n end\nend', 9,
     '"&X" and "Y&x" have the same marked letter'),
    ('menu MENU_A\n popup "&X"\n  separator\n end\n popup "A&&&b"\n  separator\n end\nend\n'
     'keymap k\n * Alt+b a.b\nend', 9, 'Alt+B cannot open "A&&&b": it is a.b everywhere (e.grc:14)'),
    ('dialog DLG_A "T" 20 5\n label - 0 0 19 "x"\nend', 6, "client area"),
    ('dialog DLG_A "T" 20 5\n edit - 0 0 9 max=300\nend', 6, "from 1 to 255"),
    ('dialog DLG_A "T" 20 5\n check - 0 0 9 "x" max=3\nend', 6,
     "unknown option"),
    ('dialog DLG_A "T" 20 5\n edit ID_A 0 0 9\n edit ID_A 0 1 9\nend', 7,
     "used twice"),
    ('dialog DLG_A "T" 20 5\n knob ID_A 0 0 9\nend', 6, "unknown control"),
    # Every field and button has a marked letter of its own, and O and C are free.
    ('dialog DLG_A "T" 20 5\n label - 0 0 9 "x"\n edit ID_A 0 1 9\nend', 5,
     "a edit at 0,1 has no label with a marked letter"),
    ('dialog DLG_A "T" 20 5\n button ID_A 0 0 9 "x"\nend', 5, '"x" has no marked letter'),
    ('dialog DLG_A "T" 20 5\n check ID_A 0 0 9 "&x"\n check ID_B 0 1 9 "a&x"\nend', 5,
     '"&x" and "a&x" have the same marked letter'),
    ('dialog DLG_A "T" 20 5\n check ID_A 0 0 9 "&oat"\n button IDOK 0 1 9 "OK"\nend', 5,
     'Alt+O is OK in a dialog; "&oat" can have A'),
    ('dialog DLG_A "T" 20 5\n label - 0 0 9 "&x"\n edit ID_A 0 0 9\n edit ID_B 0 1 9 with\nend',
     5, "nothing with a marked letter is before the edit at 0,1"),
]
HELP_ERRORS = [
    ("stray", 1, "before the first @topic"),
    ("@topic a", 1, "expected: @topic"),
    ("@topic a T\n\nsee [[b|x]]", 3, "unknown topic 'b'"),
    ("@topic a T\n@topic a U", 2, "already defined"),
    ("@topic a T\n@topic index U", 2, "made by the compiler"),
    ("@index word", 1, "before the first @topic"),
    ("@topic a T\n@index t", 2, "in the index already"),
    ("@topic a T\n@index x, X", 2, "in the index already"),
    ("@topic a T\n@index x|y", 2, "cannot be in the index"),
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
          "@topic b First\n@index start, zero\nto [[z.last|the end]]\n")
    files = ["ok.grc", "h.txt", "a.grc"]
    rc, err = grc("-o", "out", *files)
    check(rc == 0 and err == "", "valid files: " + err)
    with open("out/gus.hlp", "rb") as f:
        h = f.read()
    check(h[:12] == b"GUSHLP1\n\0\3\0\2", "help header %r" % h[:12])
    topics = {}
    for i in range(3):
        e = h[12 + 38 * i:50 + 38 * i]
        at, n = int.from_bytes(e[32:36], "big"), int.from_bytes(e[36:], "big")
        topics[e[:32].rstrip(b"\0")] = h[at:at + n]
    check(topics == {b"b": b"First\nto \1z.last\2the end\3\n",
                     b"index": b"Index\n  \1b\2First\3\n"
                               b"  \1z.last\2Last\3\n"
                               b"  \1b\2start\3\n  \1b\2zero\3\n",
                     b"z.last": b"Last\none two\n\n  as is\n"},
          "help topics %r" % topics)

    # A later file adds to a map: its heirs get that too, unless one of
    # their own blocks, wherever it is, says otherwise.
    write("k1.grc", 'command c.d "U"\ncontext KC_E\n'
          "keymap n inherits m\n  * F2 c.d\nend\n")
    write("k2.grc", "keymap m\n  * F2 a.b\n  * F3 a.b\n  KC_E F4 a.b\n"
          "  * F5 a.b\nend\nkeymap n\n  * F5 c.d\nend\n")
    os.replace("ok.grc", "k0.grc")
    rc, err = grc("-o", "maps", "k0.grc", "k1.grc", "k2.grc")
    check(rc == 0, "adding to key maps: " + err)
    F1 = 0x111
    want = [[F1, 1, F1 + 1, 1, F1 + 2, 1, F1 + 4, 1, F1 + 3, 1],
            [F1, 1, F1 + 1, 2, F1 + 2, 1, F1 + 4, 2, F1 + 3, 1]]
    if rc == 0:
        with open("maps/gr_maps.c") as f:
            start, data = [[int(v) for v in re.findall(r"(\d+)U", m)] for m in
                           re.findall(r"\[\d+\] = \{(.*?)\}", f.read(), re.S)]
        # Behind the ranges of two contexts, before the order of the commands.
        got = [data[at + 3:at + 3 + 10] for at in start[:-1]]
        check(got == want, "bindings %r" % got)
    os.replace("k0.grc", "ok.grc")

    # O and C where nothing else is free: told, but no mistake. A test's dialog is
    # not looked at, and the DOS edition has no twins of the key maps.
    write("d.grc", BASE + 'dialog DLG_A "T" 20 5\n check ID_A 0 0 9 "&o"\n'
          ' check ID_B 0 1 9 "&x"\n edit ID_C 9 1 5 with\n button IDOK 0 2 9 "OK"\nend\n'
          'dialog DLG_B "T" 20 5 test\n check - 0 0 9 "o"\nend\n'
          "keymap mvt inherits m\n  * F2 a.b\nend\nkeymap k inherits mvt\nend\n")
    write("out.lst", "keymap mvt\n")
    r = subprocess.run([sys.executable, GRC, "--notes", "--leave-out", "out.lst", "-o", "dos",
                        "d.grc"], capture_output=True, text=True)
    check(r.returncode == 0 and r.stdout == 'DLG_A: Alt+O is not OK but "&o"\n',
          "letters of a dialog: %r %r" % (r.stdout, r.stderr))
    with open("dos/gusres.c") as f:
        c = f.read()
    check('"k"' in c and '"mvt"' not in c, "a key map left out")

    # The constants of the kit do not depend on what the modules define: its
    # tests are linked with other resources than the library was compiled for.
    res = [os.path.join(TOP, "src", "res", f) for f in os.listdir(os.path.join(TOP, "src", "res"))
           if f.endswith(".grc") and f != "test.grc"]
    kit = [os.path.join(TOP, "src", "res", f) for f in ("core.grc", "dialogs.grc")]
    const = []
    for name, some in (("kit", kit), ("all", res)):
        rc, err = grc("-o", name, *some)
        check(rc == 0, "compiling src/res/: " + err)
        with open(name + "/gusres.h") as f:
            const.append(dict(re.findall(r"^#define (\w+) (\d+)$", f.read(), re.M)))
    check(len(const[0]) > 100 and const[0].items() <= const[1].items(),
          "constants of the kit change with other files")

    os.utime("out/gusres.h", (1, 1))
    grc("-o", "out", *files)
    check(os.stat("out/gusres.h").st_mtime == 1, "unchanged file rewritten")
    print("%s grc_test.py (%d cases)" % ("FAIL" if fails else "PASS",
                                         len(ERRORS) + len(HELP_ERRORS) + 11))
    return 1 if fails else 0


sys.exit(main())
