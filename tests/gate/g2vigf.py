"""g2vigf.py -- vignettes 14 and 15 of gate G2: the bookkeeper checks the
function sheet, with the arithmetic card and without it.

The sheet has every function of Calc. What its formulas must give stands in
tests/data/form/conform.inc and conform2.inc, which were computed with exact
fractions and long decimals or by hand, never by this program (their heads say
more); the few that depend on the day are worked out here."""
import datetime
from decimal import Decimal
from g2vig import *


def vectors(name):
    """The lines of a file of vectors: (kind, first, second)."""
    text = lambda s: re.sub(r"\\(.)", r"\1", s)
    with open(os.path.join(TOP, "tests", "data", "form", name), encoding="latin-1") as f:
        for m in re.finditer(r'^([SVA])\("((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\)', f.read(), re.M):
            need(not re.search(r"\\[^\"\\?]", re.sub(r"\\\\", "", m[0])), "an escape that is not known: " + m[0])
            yield m[1], text(m[2]), text(m[3])


def functions(name, dos):
    """The functions in a table of the program, those of the DOS edition or all."""
    got, full = [], False
    with open(os.path.join(TOP, "src", "form", name)) as f:
        for l in f:
            if l.startswith("#ifdef GUS_FULL"):
                full = True
            elif l.startswith("#e"):
                full = False
            m = re.match(r'    \{ "([A-Z0-9]+)", \d+, \d+,', l)
            # fmmore.c has every function's row in both editions (one numbering);
            # GUS-Lite has only those of the kind F_SUB, the others give #LITE!.
            lacked = name == "fmmore.c" and not re.search(r", F_SUB \}", l)
            if m and not (dos and (full or lacked)):
                got.append(m[1])
    return got


def used(formula):
    """The functions in a formula; not what looks like one in a text."""
    return set(re.findall(r"\b([A-Z][A-Z0-9]*)\(", re.sub(r'"[^"]*"', '""', formula.upper())))


def serial(y, m, d):
    return (datetime.date(y, m, d) - datetime.date(1899, 12, 30)).days


def typed(s):
    """What is typed into a cell as the file has it (docs/formats/gc.md)."""
    m = re.match(r"(\d{4})-(\d\d)-(\d\d)(?: (\d\d):(\d\d))?$", s)
    if m:
        return repr(serial(*map(int, m.groups()[:3])) + (int(m[4]) * 60 + int(m[5])) / 1440 if m[4]
                    else serial(*map(int, m.groups()[:3])))
    m = re.match(r"(\d\d):(\d\d):(\d\d)$", s)
    if m:
        return repr((int(m[1]) * 3600 + int(m[2]) * 60 + int(m[3])) / 86400)
    if s[0] == "=" or s in ("TRUE", "FALSE") or re.match(r"-?[\d.]+(E[-+]?\d+)?$", s):
        return s
    return '"' + s.lstrip("'").replace("\\", "\\\\")


# These look at the cell they stand in, or at its row or column. The vectors are
# for P1, here they stand below each other: they are left to the unit test, but
# for the first row, and those of other vectors have the functions, too.
HERE = re.compile(r"\b(ROW|COLUMN)\(\)")
# The clock of the vectors is not that of the machine; see today().
CLOCK = re.compile(r"\b(NOW|TODAY)\(\)|DATEVALUE\(\"29 Dec\"\)")
# Names of a value, not of cells, are not in the format; blanks before "=" make a text.
NOT_HERE = re.compile(r"\b(rate|label)\b| ")


def today():
    d = D.MONDAY
    n = serial(d.year, d.month, d.day)
    return [("V", "=TODAY()", str(n)), ("V", "=INT(NOW())", str(n)), ("V", "=YEAR(TODAY())", str(d.year)),
            ("V", '=DATEVALUE("29 Dec")', str(serial(d.year, 12, 29))),
            ("V", "=AND(NOW()-TODAY()>=0,NOW()-TODAY()<1)", "TRUE")]


# By hand: eight steps, their averages in pairs (0.5 2.5 4.5 6.5 of 0 to 7) as in
# t_calc_rules.c, and one number too few. CODE shows what the file has.
SPARK = [("V", '=LEN(SPARK(A1:A5))', "5"), ("V", "=CODE(SPARK(A1:A5))", "1"),
         ("V", "=CODE(RIGHT(SPARK(A1:A5),1))", "8"), ("V", "=LEN(SPARK(A1:A10,4))", "4"),
         ("V", "=SPARK(A1:A5,500)", "#NUM!")]


def sheet(dos):
    """The vectors for this edition, and the cells that they need."""
    core = set(functions("fmfunc.c", dos)) | set(functions("fmmore.c", dos)) | (set() if dos else {"SPARK"})
    cells, tests = [], []
    for name in ("conform.inc", "conform2.inc"):
        for kind, a, b in vectors(name):
            if kind == "S":
                cells.append((a, b))
            elif not HERE.search(a) and not CLOCK.search(a) and not NOT_HERE.match(a.lstrip("=")) and used(a) <= core:
                tests.append((kind, a, b))
    tests += today() + ([] if dos else SPARK)
    missing = core - set().union(*(used(a) for _, a, _ in tests))
    need(not missing, "no formula has " + " ".join(sorted(missing)))
    need(dos or len(core) == 191, "%d functions, not 191" % len(core))
    return core, cells, tests


def place(a):
    m = re.match(r"(?:My Data!)?([A-Z]+)(\d+)$", a)
    return int(m[2]), len(m[1]), m[1]


def workbook(dos):
    """The sheet as somebody writes it in an editor: no values, no checksums, so
    whoever opens it has to work all of it out."""
    _, cells, tests = sheet(dos)
    first = {a: typed(b) for a, b in cells if "!" not in a}
    other = {a: typed(b) for a, b in cells if "!" in a}
    first.update(("P%d" % (i + 1), f) for i, (_, f, _) in enumerate(tests))
    out = ["%gus calc 1", "%name 0 tax 0 K1", "%name 1 sales 0 D1:D5", "%sheet 0 Sheet1", "%col P 30"]
    out += ["%s\t%s" % (a, first[a]) for a in sorted(first, key=place)]
    out += ["%sheet 1 My Data"] + ["%s\t%s" % (a.split("!")[1], other[a]) for a in sorted(other, key=place)]
    return ("\r\n" if dos else "\n").join(out + [""]).encode("latin-1")


def result(data):
    """The values that a saved workbook has in column P of its first sheet."""
    got, n = {}, 0
    for l in data.decode("latin-1").replace("\r\n", "\n").split("\n"):
        n += l.startswith("%sheet")
        f = l.split("\t")
        if n == 1 and re.match(r"P\d+$", f[0]):
            v = f[3] if len(f) > 3 else ""
            got[int(f[0][1:])] = re.sub(r"\\(x[0-9A-Fa-f]{2}|.)", lambda m: chr(int(m[1][1:], 16)) if m[1][0] == "x" and
                                        len(m[1]) == 3 else {"t": "\t", "n": "\n"}.get(m[1], m[1]), v)
    return got


def right(kind, got, want, card):
    """15 digits are in the file. Where the card does the functions the last of
    them can differ in those marked A (docs/formats/formula.md)."""
    if want[:1] == '"':
        return got == want[:-1]
    if want in ("TRUE", "FALSE") or want[:1] == "#":
        return got == want
    try:
        a, b = Decimal(got), Decimal(want)
    except ArithmeticError:
        return False
    if a == b or a == Decimal("%.15g" % float(want)):
        return True
    return kind == "A" and card and b != 0 and abs(a - b) <= Decimal(1).scaleb(b.adjusted() - 14)


def check(w, files, card):
    core, _, tests = sheet(w.m.name == "dos")
    got = result(files["funcs.gc"])
    bad = ["%s is %s, not %s" % (f, got.get(i + 1), x) for i, (k, f, x) in enumerate(tests)
           if not right(k, got.get(i + 1, ""), x, card)]
    need(not bad, "%d of %d are wrong: %s" % (len(bad), len(tests), "; ".join(bad[:12])))
    w.note("%d formulas with all %d functions" % (len(tests), len(core)))


def work_it_out(w, card):
    s = w.s
    w.open("funcs.gc", "READY")
    s.key("F9")                         # and all once more
    s.settle(2.0)
    s.wait("READY", Gone("Not calculated"), Gone("Calculating"), secs=300)
    w.save(what="funcs.gc")
    # 1,400 formulas: the file is completed behind "Saved", for some 20 s on the
    # CMMC-68. Who leaves before that waits for it then, longer than end() does.
    s.wait(lambda scr: scr.row(scr.rows - 1).endswith("Saved"), what=False)
    w.evening(lambda files: check(w, files, card))


def files(*lines):
    return lambda build, target: dict(settings(target, *lines), **{"funcs.gc": workbook(target == "dos")})


V14 = Vignette(14, "The bookkeeper checks the function sheet", files())


@V14.step("every function, with the card if there is one", "CA-3")
def _(w):
    work_it_out(w, True)


V15 = Vignette(15, "The function sheet without the arithmetic card", files("fpu=off"))


@V15.step("every function, in whole numbers only", "CA-3")
def _(w):
    work_it_out(w, False)
