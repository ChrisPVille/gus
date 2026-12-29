#!/usr/bin/env python3
"""ovl.py -- the overlays of GUS.EXE (docs/phase0/dosfit.md).

    ovl.py build OBJ SOURCE COPY COMPILER ARGUMENT...
    ovl.py link "SECTIONS" "RESIDENT" OBJ...
    ovl.py check EXE MAP OBJ...
    ovl.py budget EXE MAP
    ovl.py loads EXE MAP LOG

build    Compiles SOURCE. If mk/ovl.hot names functions of it, the compiler
         gets a COPY in which these are in a segment that stays resident.
         The linker gives a function in a section a vector when it sees its
         segment being taken. The compiler loads the segment only once when
         two functions of a file are passed together, and the other function
         then gets a wild address. Such a file is compiled again, with a
         table of those functions: a pointer in data always makes a vector.
         Functions that mk/ovl.hot lists for MODULE_h are compiled into an
         object of their own, OBJ with _h, which is another module for the
         sections of mk/ovl.mk.
link     Prints the wlink directives of the sections. Every OBJ has to be in a
         section or among the RESIDENT ones: the memory that a new file takes
         is nothing to find out later.
check    Looks for pointers that go past the vectors, and for near references
         to data that is not in DGROUP: files that do not agree on where an
         extern constant lies. Prints the sizes.
budget   Prints the sizes and fails if they are over the budget.
loads    Counts the sections loaded in a log of emu2 (EMU2_DEBUG=dos).
"""
import os, re, struct, subprocess, sys

ROOT_MAX = 220 << 10            # resident code and data without the stack
AREA_MAX = 64 << 10
OFFSET16, SEGMENT16 = 1, 2      # kinds of fixup
DATA = 0x8000                   # flag of the section with the data: always loaded

class Record:
    """A record of an OMF object, read from the front."""

    def __init__(self, kind, body):
        self.kind, self.body, self.at = kind & 0xFE, body, 0
        self.wide = 4 if kind & 1 else 2

    def more(self):
        return self.at < len(self.body)

    def byte(self):
        self.at += 1
        return self.body[self.at - 1]

    def skip(self, n):
        self.at += n

    def index(self):
        v = self.byte()
        return (v & 0x7F) << 8 | self.byte() if v & 0x80 else v

    def name(self):
        n = self.byte()
        self.at += n
        return self.body[self.at - n:self.at].decode("latin-1")

def records(path):
    d, p = open(path, "rb").read(), 0
    while p < len(d):
        n = struct.unpack_from("<H", d, p + 1)[0]
        yield Record(d[p], d[p + 3:p + 2 + n])
        p += 3 + n

def fixups(path):
    """The segment-relative fixups of an object to external and local
    symbols: (kind, symbol)."""
    names, ext, threads, out = [""], [""], {}, []
    for r in records(path):
        if r.kind in (0x96, 0xCA):                  # LNAMES, LLNAMES
            while r.more():
                names.append(r.name())
        elif r.kind in (0x8C, 0xB4):                # EXTDEF, LEXTDEF
            while r.more():
                ext.append(r.name())
                r.index()
        elif r.kind in (0xB0, 0xB8):                # COMDEF, LCOMDEF
            while r.more():
                ext.append(r.name())
                r.index()
                for _ in range(2 if r.byte() == 0x61 else 1):
                    r.skip({0x81: 2, 0x84: 3, 0x88: 4}.get(r.byte(), 0))
        elif r.kind == 0xBC:                        # CEXTDEF
            while r.more():
                ext.append(names[r.index()])
                r.index()
        elif r.kind == 0x9C:                        # FIXUPP
            while r.more():
                c = r.byte()
                if not c & 0x80:                    # a thread
                    method = c >> 2 & 7
                    datum = r.index() if not c & 0x40 or method < 3 else 0
                    if not c & 0x40:
                        threads[c & 3] = (method, datum)
                    continue
                where = c << 8 | r.byte()
                f = r.byte()
                if not f & 0x80 and (f >> 4 & 7) < 3:
                    r.index()
                method, datum = threads[f & 3] if f & 8 else (f & 3, r.index())
                if not f & 4:
                    r.skip(r.wide)
                if method & 3 == 2 and where & 0x4000:
                    out.append((where >> 10 & 15, ext[datum]))
    return out

def publics(path):
    """The public symbols of an object: (symbol, class of its segment)."""
    names, segments, out = [""], [""], []
    for r in records(path):
        if r.kind in (0x96, 0xCA):
            while r.more():
                names.append(r.name())
        elif r.kind == 0x98:                        # SEGDEF
            r.skip(3 if r.byte() >> 5 == 0 else 0)
            r.skip(r.wide)
            r.index()
            segments.append(names[r.index()])
        elif r.kind == 0x90:                        # PUBDEF
            r.index()
            seg = r.index()
            if seg == 0:
                r.skip(2)
            while r.more():
                out.append((r.name(), segments[seg]))
                r.skip(r.wide)
                r.index()
    return out

def hot_list(module):
    """The resident functions of an overlaid module: see mk/ovl.hot."""
    here = os.path.dirname(os.path.abspath(__file__))
    text = open(os.environ.get("OVL_HOT", os.path.join(here, "ovl.hot"))).read()
    for m, names in re.findall(r"^(\w+):((?:.*\\\n)*.*)", re.sub("#.*", "", text), re.M):
        if m == module:
            return set(names.replace("\\", " ").split())
    return set()

def split(text, source, module, hot):
    """The source with its hot functions in a segment of the class HOTCODE,
    which the link leaves out of the overlays (mk/dos.lnk). Static ones
    become public under a name of their own, because link() must name them."""
    lines, i, left = text.split("\n"), 0, set(hot)
    out = []
    for h in sorted(hot):
        for k, s in enumerate(lines):
            if re.match(r"static\b[^=;]*\b%s\(" % h, s):
                lines[k] = re.sub(r"^static\s+", "", s)
                if len(out) == 0 or out[-1].split()[1] != h:
                    out.append("#define %s hot_%s_%s" % (h, module, h))
    out.append('#line 1 "%s"' % source)
    pragma = '#pragma code_seg("%s_%s", "%s")\n#line %d "%s"'
    while i < len(lines):
        m = re.match(r"[A-Za-z_][\w \t*]*?(\w+)\(", lines[i])
        # Each one of that name: there may be others for other targets.
        if m and m.group(1) in hot and \
           re.match(r"[^;{]*\{", "\n".join(lines[i:i + 12]).split(")\n", 1)[-1]):
            left.discard(m.group(1))
            out.append(pragma % (module, "HOT", "HOTCODE", i + 1, source))
            while lines[i] != "}":
                out.append(lines[i])
                i += 1
            out += [lines[i], pragma % (module, "TEXT", "CODE", i + 2, source)]
        else:
            out.append(lines[i])
        i += 1
    if left:
        sys.exit("ovl: mk/ovl.hot: %s has no function %s" % (source, ", ".join(sorted(left))))
    return "\n".join(out)

def bare(s):
    """A declaration with blanks for all in brackets, comments,
    literals and initializers: same length, so that places in it are those in s."""
    s = re.sub(r"/\*.*?\*/|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'",
               lambda m: " " * len(m.group(0)), s, flags=re.S)
    out, depth, init = "", 0, False
    for c in s:
        depth -= c in ")}]"
        if depth == 0 and c in ",;":
            init = False
        out += c if depth == 0 and not init else " "
        init = init or depth == 0 and c == "="
        depth += c in "({["
    return out

def halves(source, module, part):
    """Two sources from one, for a module with functions in two sections: the
    first has all but the functions in `part`, the second these. Statics get
    public names; the variables are defined in the first."""
    lines = open(source).read().split("\n")
    first, second, names, left = [], [], [], set(part)
    i, comment = 0, False
    while i < len(lines):
        n = 1
        if comment or not re.match(r"[A-Za-z_]", lines[i]) or \
           re.match(r"(typedef|extern|enum|struct \w+ \{|union \w+ \{)", lines[i]):
            if not comment and re.match(r"(typedef|enum|struct|union)\b.*\{[^}]*$", lines[i]):
                while not lines[i + n - 1].startswith("}"):
                    n += 1
            text = lines[i:i + n]
            for s in text:
                k = s.rfind("/*")
                comment = k > s.rfind("*/") if k >= 0 or "*/" in s else comment
            first += text
            second += text
            i += n
            continue
        # A function, or a declaration to its semicolon.
        while True:
            text = "\n".join(lines[i:i + n])
            flat = bare(text)
            if ";" in flat and flat.rstrip().endswith(";"):
                body = None
                break
            if lines[i + n - 1] == "}":
                body = text
                break
            n += 1
        if text.startswith("static "):
            own, text, flat = True, text[7:], flat[7:]
        else:
            own = False
        gap = "\n" * (n - 1)
        if body is not None:
            head = text[:text.index("\n{")]
            name = re.search(r"(\w+)\)?\s*\(", head).group(1)  # "(f)(int)": f is a macro, too
            proto = head + ";" + "\n" * (text.count("\n") - head.count("\n"))
            first.append(proto if name in part else text)
            second.append(text if name in part else proto)
            left.discard(name)
            found = [name]
        elif re.search(r"\w\s*\(", flat.split("=")[0]) and "(*" not in text:
            first.append(text)
            second.append(text)
            found = [re.search(r"(\w+)\s*\(", flat).group(1)]
        else:
            first.append(text)
            keep, at, flat = "", 0, flat
            # Without the initializers.
            for m in re.finditer(r"[^,;]*[,;]", flat):
                piece = text[m.start():m.end()]
                eq = flat.find("=", m.start(), m.end())
                keep += piece if eq < 0 else text[m.start():eq].rstrip() + piece[-1]
            second.append("extern " + keep + "\n" * (text.count("\n") - keep.count("\n")))
            found = [re.findall(r"\w+", d)[-1] for d in re.split("[,;]", flat.rstrip()[:-1])]
        if own:
            names += found
        i += n
    if left:
        sys.exit("ovl: mk/ovl.hot: %s has no function %s" % (source, ", ".join(sorted(left))))
    # Not what is a macro on this target and a function on another.
    names = set(names) - set(re.findall(r"^#define (\w+)", "\n".join(lines), re.M))
    head = "".join("#define %s own_%s_%s\n" % (s, module, s) for s in sorted(names))
    line = '#line 1 "%s"\n' % source
    return head + line + "\n".join(first), head + line + "\n".join(second)

def compile(obj, copy, text, module, cc):
    """Compiles a changed source, twice if functions need a table."""
    def run():
        os.makedirs(os.path.dirname(copy), exist_ok=True)
        with open(copy, "w") as f:
            f.write(text)
        return subprocess.call(cc + ["-fo=" + obj, copy])

    rc = run()
    if rc:
        return rc
    fix = fixups(obj)
    # Functions are "name_", data is "_name".
    lone = {s for k, s in fix if k == OFFSET16 and s.endswith("_") and not s.startswith("_")}
    lone -= {s for k, s in fix if k == SEGMENT16}
    if not lone:
        return 0
    text += ("\ntypedef void (*OvlFn)(void);\nextern const OvlFn %s_vectors[];\n"
             "const OvlFn %s_vectors[] = {\n    %s\n};\n" % (
                 module, module, ",\n    ".join("(OvlFn)" + re.sub("^(own|hot)_%s_" % module, "", s[:-1])
                                               for s in sorted(lone))))
    return run()

def build(obj, source, copy, cc):
    module = os.path.splitext(os.path.basename(source))[0]
    hot, part = hot_list(module), hot_list(module + "_h")
    if not part:
        text = split(open(source).read(), source, module, hot) if hot else \
            '#include "%s"\n' % os.path.abspath(source)
        return compile(obj, copy, text, module, cc)
    first, second = halves(source, module, part)
    if hot:
        first = split(first, source, module, hot)
    return compile(obj, copy, first, module, cc) or \
        compile(half_of(obj), copy[:-2] + "_h.c", second, module + "_h", cc)

def half_of(obj):
    return obj[:-4] + "_h.obj"

def with_halves(objs):
    """All objects made of these sources."""
    return [o for obj in objs for o in (obj, half_of(obj))
            if o == obj or hot_list(os.path.basename(obj)[:-4] + "_h")]

def link(sections, resident, objs):
    objs = with_halves(objs)
    where = {os.path.splitext(os.path.basename(o))[0]: o for o in objs}
    placed, resident = sections.replace("+", " ").split(), resident.split()
    wrong = ["%s has no place: give it a section in OVL, or list it in RESIDENT "
             "if a key, a repaint or an idle slice always needs it" % m
             for m in sorted(set(where) - set(placed) - set(resident))]
    wrong += ["%s is in OVL or RESIDENT, but there is no such module" % m
              for m in sorted(set(placed + resident) - set(where))]
    wrong += ["%s is listed twice" % m for m in sorted(set(placed + resident))
              if (placed + resident).count(m) > 1]
    if wrong:
        sys.exit("\n".join("ovl: mk/ovl.mk: " + w for w in wrong))
    # The linker counts resident code of an overlaid file as a section of its
    # own, and a vector to it would load that again, over the live data.
    for o in objs:
        for symbol, kind in publics(o):
            if kind == "HOTCODE":
                print("novector " + symbol)
    print("begin")
    for s in sections.split():
        print("section file " + ", ".join(where[m] for m in s.split("+")))
    print("end")
    return 0

class Image:
    """An overlaid EXE file and its map."""

    def __init__(self, exe, mapfile):
        self.data, self.text = open(exe, "rb").read(), open(mapfile).read()
        self.head = struct.unpack_from("<14H", self.data)
        self.image = self.head[4] * 16
        # The table of the overlay manager: see ovltab.h in Open Watcom.
        at = re.search(r"^([0-9a-f]+):([0-9a-f]+)[+* ]+__OVLTAB__$", self.text, re.M)
        p = self.image + int(at.group(1), 16) * 16 + int(at.group(2), 16)
        self.area = self.word(p + 8)
        self.sections = []      # flags, relocations, start, -, paragraphs, -, place in the file
        p += 10
        while self.word(p) != 0xFFFF:
            self.sections.append(struct.unpack_from("<6HL", self.data, p))
            p += 16
        self.names = ["+".join(re.findall(r"^(\w+)_TEXT +CODE", t, re.M))
                      for t in self.text.split("\nOverlay section ")[1:]]

    def word(self, at):
        return struct.unpack_from("<H", self.data, at)[0]

    def number(self, what):
        return int(re.search(r"^%s: +([0-9a-f]+)" % what, self.text, re.M).group(1), 16)

    def stray(self):
        """Pointers into a section that do not go to a vector."""
        start = self.sections[0][2]

        def inside(seg):
            return start <= seg < start + self.area

        for k in range(self.head[3]):
            off, seg = struct.unpack_from("<2H", self.data, self.head[12] + 4 * k)
            if inside(self.word(self.image + seg * 16 + off)):
                yield "a pointer without a vector in resident code, %04x:%04x" % (seg, off)
        for (flags, relocs, first, _, paras, _, disk), name in zip(self.sections, self.names):
            for k in range(relocs):
                off, seg = struct.unpack_from("<2H", self.data, disk + paras * 16 + 4 * k)
                at = disk + seg * 16 + off
                # Only a call or a jump may go straight into its own section.
                if not inside(self.word(at)) or (
                        not flags & DATA and first <= self.word(at) < first + paras and
                        self.data[at - 3] in (0x9A, 0xEA)):
                    continue
                yield "a pointer without a vector in %s, %04x:%04x" % (
                    "data" if flags & DATA else name, seg, off)
        data = [k for k, s in enumerate(self.sections, 1) if s[0] & DATA]
        for n, symbol in re.findall(r" section (\d+) : (\w+)", self.text):
            if int(n) in data:
                yield "a vector to %s, which is resident" % symbol

    def wrong_near(self, objs):
        """Near references to data that is not in DGROUP."""
        m = re.search(r"^DGROUP +([0-9a-f]+):0000 +([0-9a-f]+)", self.text, re.M)
        low, size = int(m.group(1), 16) * 16, int(m.group(2), 16)
        where = {}
        for seg, off, name in re.findall(r"^([0-9a-f]{4}):([0-9a-f]{4})[+*]? +(\w+)$", self.text, re.M):
            where.setdefault(name, []).append(int(seg, 16) * 16 + int(off, 16) - low)
        for o in objs:
            # No segment is taken anywhere: the file expects it in DGROUP.
            fix, own = fixups(o), {s for s, _ in publics(o)}
            near = {s for k, s in fix if k == OFFSET16} - {s for k, s in fix if k == SEGMENT16}
            for name in sorted(near - own):
                if name.startswith("_") and name in where and \
                   not any(0 <= a < size for a in where[name]):
                    yield "%s takes %s for near data" % (os.path.basename(o), name)

    def sizes(self):
        """Prints the sizes; returns 1 if they are within the budget."""
        code = [(s[4] * 16, n) for s, n in zip(self.sections, self.names) if not s[0] & DATA]
        area, stack = self.area * 16, self.number("Stack size")
        root = self.number("Memory size") - stack - area
        print("gus.exe: resident %d bytes (budget %d), overlay area %d, stack %d; "
              "%d sections, %d bytes, largest %s %d; %d vectors" % (
                  root, ROOT_MAX, area, stack, len(code), sum(n for n, _ in code),
                  max(code)[1], max(code)[0], len(re.findall(r" section \d+ : ", self.text))))
        return root <= ROOT_MAX and area <= AREA_MAX

    def loads(self, log):
        """The names of the sections loaded, in order."""
        return self.loads_in(open(log, errors="replace").read())

    def loads_in(self, text):
        at = {s[6]: n for s, n in zip(self.sections, self.names) if not s[0] & DATA}
        seeks = re.findall(r"lseek-00 pos = (\d+)", text)
        return [at[int(p)] for p in seeks if int(p) in at]

def twice(objs):
    """Symbols that both halves of a module define."""
    for o in objs:
        if len(with_halves([o])) > 1:
            for s in sorted({s for s, _ in publics(o)} & {s for s, _ in publics(half_of(o))}):
                yield "%s and its half both define %s" % (os.path.basename(o), s)

def check(exe, mapfile, objs):
    i = Image(exe, mapfile)
    bad = list(i.stray()) + list(i.wrong_near(with_halves(objs))) + list(twice(objs))
    for b in bad:
        print("ovl: " + b)
    i.sizes()
    return 1 if bad else 0

def budget(exe, mapfile):
    if Image(exe, mapfile).sizes():
        return 0
    print("gus.exe: over the budget")
    return 1

def loads(exe, mapfile, log):
    names = Image(exe, mapfile).loads(log)
    print("%d loads of %d sections: %s" % (len(names), len(set(names)), " ".join(names)))
    return 0

def main(a):
    if a[:1] == ["build"] and len(a) > 4:
        return build(a[1], a[2], a[3], a[4:])
    if a[:1] == ["link"] and len(a) > 3:
        return link(a[1], a[2], a[3:])
    if a[:1] == ["check"] and len(a) > 3:
        return check(a[1], a[2], a[3:])
    if a[:1] == ["budget"] and len(a) == 3:
        return budget(*a[1:])
    if a[:1] == ["loads"] and len(a) == 4:
        return loads(*a[1:])
    sys.exit(__doc__)

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
