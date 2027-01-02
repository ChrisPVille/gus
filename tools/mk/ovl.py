#!/usr/bin/env python3
"""ovl.py -- the overlays of GUS.EXE (docs/phase0/dosfit.md).

    ovl.py build OBJ SOURCE COPY COMPILER ARGUMENT...
    ovl.py link LNK "SECTIONS" "RESIDENT" "OPTIONS" OBJ...
    ovl.py split LNK OBJ...
    ovl.py check EXE MAP OBJ...
    ovl.py loads EXE MAP LOG

build    Compiles SOURCE. If tools/mk/ovl.hot names functions of it, the compiler
         gets a COPY in which these are in a segment that stays resident.
         The linker gives a function in a section a vector when it sees its
         segment being taken. The compiler loads the segment only once when
         two functions of a file are passed together, and the other function
         then gets a wild address. Such a file is compiled again, with a
         table of those functions: a pointer in data always makes a vector.
         Functions that tools/mk/ovl.hot lists for MODULE_h, MODULE_w or MODULE_r are
         compiled into an object of their own, OBJ with _h, _w or _r, which is
         another module for the sections of tools/mk/ovl.mk.
link     Writes the wlink directives of the sections to LNK, and the layout to
         the file beside it that ends in .lay. An OBJ that is in no section and
         not among the RESIDENT ones gets a section, with a warning.
         OPTIONS: cap=24 joins cold sections of one directory up to 24 KB,
         where that saves vectors; not hot ones (with a MODULE_h or MODULE_w) and those of
         the modules keep=M,M..., but those of join=M,M...
         gate=1 gives sections one vector for all functions that only other
         sections call: see STUB. The files for that are in the directory beside
         LNK that ends in .gat.
split    Prints the directives that `link` has printed again, but with the sections
         of the modules in files of their own beside GUS.EXE: the release, from
         which a user installs what he wants (LT-7; src/app/appparts.h).
check    Looks for pointers that go past the vectors, and for near references
         to data that is not in DGROUP: files that do not agree on where an
         extern constant lies. Prints the sizes.
loads    Counts the sections loaded in a log of emu2 (EMU2_DEBUG=dos).
"""
import concurrent.futures, functools, os, re, struct, subprocess, sys

# Resident code and data and the area, without the stack: over this check warns. What is
# not to be exceeded is the memory of a whole session (make room-dos).
FIXED_MAX = (220 + 64) << 10
OFFSET16, SEGMENT16, POINTER = 1, 2, 3   # kinds of fixup
PARTS = ("_h", "_w", "_r")            # a module may have these besides itself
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

    def number(self):
        self.at += self.wide
        return int.from_bytes(self.body[self.at - self.wide:self.at], "little")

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

class Object:
    """What the overlays need to know of an object:
    publics    [(symbol, class of its segment)], without static functions
    functions  {symbol: class}, with them
    fixes      [(kind, symbol, class of the segment it is in, is it a far call or jump)],
               the segment-relative ones to external and local symbols
    code       bytes that go into the overlay"""

    def __init__(self, path):
        names, ext, threads = [""], [""], {}
        segments, last = [""], (0, 0, b"")
        self.path, self.module = path, os.path.basename(path)[:-4]
        self.directory = os.path.basename(os.path.dirname(path))
        self.publics, self.functions, self.fixes, self.code = [], {}, [], 0
        for r in records(path):
            if r.kind in (0x96, 0xCA):                  # LNAMES, LLNAMES
                while r.more():
                    names.append(r.name())
            elif r.kind == 0x98:                        # SEGDEF
                r.skip(3 if r.byte() >> 5 == 0 else 0)
                size = r.number()
                r.index()
                segments.append(names[r.index()])
                self.code += size if segments[-1] == "CODE" else 0
            elif r.kind in (0x90, 0xB6):                # PUBDEF, LPUBDEF
                r.index()
                seg = r.index()
                if seg == 0:
                    r.skip(2)
                while r.more():
                    symbol = r.name()
                    r.number()
                    r.index()
                    self.functions[symbol] = segments[seg]
                    if r.kind == 0x90:
                        self.publics.append((symbol, segments[seg]))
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
            elif r.kind == 0xA0:                        # LEDATA
                seg = r.index()
                r.number()
                last = (seg, r.body[r.at:])
            elif r.kind == 0xA2:                        # LIDATA
                last = (r.index(), None)
            elif r.kind == 0x9C:                        # FIXUPP
                self.fixupp(r, threads, ext, last, segments)

    def fixupp(self, r, threads, ext, last, segments):
        while r.more():
            c = r.byte()
            if not c & 0x80:                            # a thread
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
                kind, at, (seg, data) = where >> 10 & 15, where & 0x3FF, last
                call = kind == POINTER and data is not None and at > 0 and \
                    data[at - 1] in (0x9A, 0xEA) and segments[seg].endswith("CODE")
                self.fixes.append((kind, ext[datum], segments[seg], call))

@functools.lru_cache(maxsize=None)
def read(path):
    return Object(path)

def fixups(path):
    return [f[:2] for f in Object(path).fixes]

def publics(path):
    return read(path).publics

def hot_list(module):
    """The resident functions of an overlaid module: see tools/mk/ovl.hot."""
    here = os.path.dirname(os.path.abspath(__file__))
    text = open(os.environ.get("OVL_HOT", os.path.join(here, "ovl.hot"))).read()
    for m, names in re.findall(r"^(\w+):((?:.*\\\n)*.*)", re.sub("#.*", "", text), re.M):
        if m == module:
            return set(names.replace("\\", " ").split())
    return set()

def stale(source, left):
    """Names in tools/mk/ovl.hot that are no longer there: whatever took their place
    is in a section now."""
    if left:
        print("ovl: warning: tools/mk/ovl.hot: %s has no function %s; was it renamed or moved?" % (
            source, ", ".join(sorted(left))), file=sys.stderr)

def split(text, source, module, hot):
    """The source with its hot functions in a segment of the class HOTCODE,
    which the link leaves out of the overlays (tools/mk/dos.lnk). Static ones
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
    stale(source, left)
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

def divide(source, module, parts):
    """Several sources from one, for a module with functions in several sections:
    the first has all but the functions in `parts`, the others those of a part
    each. Statics get public names; the variables are defined in the first."""
    lines = open(source).read().split("\n")
    part = set().union(*parts)
    for name in sorted(n for n in part if sum(n in p for p in parts) > 1):
        sys.exit("ovl: tools/mk/ovl.hot: %s of %s is in two parts" % (name, source))
    first, others, names, left = [], [[] for _ in parts], [], set(part)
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
            for out in [first] + others:
                out += text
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
            for p, out in zip(parts, others):
                out.append(text if name in p else proto)
            left.discard(name)
            found = [name]
        elif re.search(r"\w\s*\(", flat.split("=")[0]) and "(*" not in text:
            for out in [first] + others:
                out.append(text)
            found = [re.search(r"(\w+)\s*\(", flat).group(1)]
        else:
            first.append(text)
            keep, at, flat = "", 0, flat
            # Without the initializers.
            for m in re.finditer(r"[^,;]*[,;]", flat):
                piece = text[m.start():m.end()]
                eq = flat.find("=", m.start(), m.end())
                keep += piece if eq < 0 else text[m.start():eq].rstrip() + piece[-1]
            for out in others:
                out.append("extern " + keep + "\n" * (text.count("\n") - keep.count("\n")))
            found = [re.findall(r"\w+", d)[-1] for d in re.split("[,;]", flat.rstrip()[:-1])]
            pointer = re.match(r"[\w \t*]*\(\*(\w+)\)\(", text)     # to a function
            if pointer:
                found = [pointer.group(1)]
        if own:
            names += found
        i += n
    stale(source, left)
    # Not what is a macro on this target and a function on another.
    names = set(names) - set(re.findall(r"^#define (\w+)", "\n".join(lines), re.M))
    head = "".join("#define %s own_%s_%s\n" % (s, module, s) for s in sorted(names))
    line = '#line 1 "%s"\n' % source
    return [head + line + "\n".join(out) for out in [first] + others]

def compile(obj, copy, text, module, cc):
    """Compiles a changed source, twice if functions need a table."""
    def run():
        os.makedirs(os.path.dirname(copy), exist_ok=True)
        with open(copy, "w") as f:
            f.write(text)
        return subprocess.call(cc + ["-fo=" + obj, "-fr=" + obj[:-4] + ".err", copy])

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
    hot = hot_list(module)
    there = [(p, hot_list(module + p)) for p in PARTS if hot_list(module + p)]
    if not there:
        text = split(open(source).read(), source, module, hot) if hot else \
            '#include "%s"\n' % os.path.abspath(source)
        return compile(obj, copy, text, module, cc)
    first, *others = divide(source, module, [names for _, names in there])
    if hot:
        first = split(first, source, module, hot)
    rc = compile(obj, copy, first, module, cc)
    for (p, _), text in zip(there, others):
        rc = rc or compile(part_of(obj, p), copy[:-2] + p + ".c", text, module + p, cc)
    return rc

def part_of(obj, p):
    return obj[:-4] + p + ".obj"

def with_parts(objs):
    """All objects made of these sources."""
    return [o for obj in objs for o in [obj] + [part_of(obj, p) for p in PARTS
            if hot_list(os.path.basename(obj)[:-4] + p)]]

def options(text):
    """"cap=24 keep=a,b" as a dictionary."""
    return dict(w.split("=", 1) for w in text.split())

def place(sections, resident, where):
    """The sections of tools/mk/ovl.mk as lists of modules, and the modules that are
    not in it: each gets a section of its own."""
    sections = [s.split("+") for s in sections.split()]
    placed, resident = [m for s in sections for m in s], resident.split()
    wrong = ["%s is in OVL or RESIDENT, but there is no such module" % m
             for m in sorted(set(placed + resident) - set(where))]
    wrong += ["%s is listed twice" % m for m in sorted(set(placed + resident))
              if (placed + resident).count(m) > 1]
    if wrong:
        sys.exit("\n".join("ovl: tools/mk/ovl.mk: " + w for w in wrong))
    new = sorted(set(where) - set(placed) - set(resident))
    for m in new:
        print("ovl: warning: tools/mk/ovl.mk: %s has no place and gets a section of its own: put it into "
              "OVL, or into RESIDENT if a key, a repaint or an idle slice always needs it" % m,
              file=sys.stderr)
    return sections + [[m] for m in new], new

class Calls:
    """Who uses the overlaid functions of whom."""

    def __init__(self, objs):
        at = {s: o.module for o in objs for s, _ in o.publics}
        self.users = {}         # (module, function): [is its address taken?, resident caller?, modules]
        code = {o.module: o.functions for o in objs}
        for o in objs:
            for kind, symbol, inside, call in o.fixes:
                if kind == OFFSET16:        # the segment is taken elsewhere
                    continue
                m = o.module if symbol in o.functions else at.get(symbol)
                if m is None or code[m][symbol] != "CODE":
                    continue
                user = self.users.setdefault((m, symbol), [False, False, set()])
                if not call:
                    user[0] = True
                elif inside != "CODE":
                    user[1] = True
                else:
                    user[2].add(o.module)

    def callers(self, section_of):
        """(module, function): None if it has a vector in any case, else the
        other sections that call it."""
        for (m, symbol), (taken, resident, modules) in self.users.items():
            here = section_of.get(m)
            if here is None:
                continue
            there = {section_of.get(x) for x in modules} - {here}
            yield m, symbol, None if taken or resident or None in there else there

    def vectors(self, section_of):
        return sum(there is None or len(there) > 0 for _, _, there in self.callers(section_of))

def merge(sections, objs, calls, cap, keep, join):
    """Joins sections, two at a time: those that save the most vectors, and the
    first ones of these. Only cold ones of the same directory and of the same
    file of the release, up to cap bytes together. The new section lies where the
    first one was."""
    size = [sum(objs[m].code for m in s) for s in sections]
    sections = [list(s) for s in sections]

    def group(s):
        hot = any(m.endswith(PARTS) and m not in join or m in keep for m in s)
        where = {objs[m].directory for m in s}
        return None if hot or len(where) > 1 or where == {"gen"} else (where.pop(), file_of(s))

    groups = [group(s) for s in sections]
    while True:
        of = {m: k for k, s in enumerate(sections) for m in s}
        gain = {}
        for m, _, there in calls.callers(of):
            if there is not None and len(there) == 1:
                pair = tuple(sorted((of[m], min(there))))
                gain[pair] = gain.get(pair, 0) + 1
        pairs = [(-n, a, b) for (a, b), n in gain.items()
                 if groups[a] is not None and groups[a] == groups[b] and size[a] + size[b] <= cap]
        if not pairs:
            return [s for s in sections if s]
        _, a, b = min(pairs)
        sections[a] += sections[b]
        size[a] += size[b]
        sections[b], groups[b] = [], None

# A function that only other sections call needs no vector of its own. The calls
# go to a stub in the section of the caller; it leaves the number of the function
# in ES and jumps through the one vector of the function's section to the gate
# there, and this jumps to the function. Neither changes the stack, or another
# register; ES belongs to nobody in a call: arguments are in AX, DX, BX and CX,
# and the compiler takes it as destroyed.
STUB = """\
        public  %(stub)s
%(stub)s:
        push    ax
        mov     ax, %(number)d
        mov     es, ax
        pop     ax
        db      0EAh
        dd      %(gate)s
"""
GATE = """\
        public  %(gate)s
%(gate)s:
        push    bp
        mov     bp, sp
        push    bx
        mov     bx, es
        add     bx, offset table
        xchg    bx, [bp-2]
        mov     bp, [bp]
        retn    2
table:
"""
STUB_SIZE, GATE_SIZE, ENTRY_SIZE = 12, 19, 5

def stub_name(symbol, section):
    return "%s_g%d_" % (symbol, section)

def gate_name(section):
    return "ovl_gate%d_" % section

def gates(layout, calls):
    """{section: [functions called through its gate]}, sections counted from 1."""
    of = {m: k for k, s in enumerate(layout, 1) for m in s}
    out, users = {}, {}
    for m, symbol, there in calls.callers(of):
        # "name_" is a function that is called in the usual way.
        if there and re.match(r"[A-Za-z]\w*_$", symbol):
            out.setdefault(of[m], []).append(symbol)
            users[symbol] = there
    out = {k: sorted(v) for k, v in out.items() if len(v) > 1}
    return out, {f: users[f] for v in out.values() for f in v}

def renamed(path, names, out):
    """A copy of an object that calls other functions: `names` for theirs."""
    data, at = b"", 0
    raw = open(path, "rb").read()
    while at < len(raw):
        end = at + 3 + struct.unpack_from("<H", raw, at + 1)[0]
        if raw[at] & 0xFE == 0x8C:                      # EXTDEF
            r, body = Record(raw[at], raw[at + 3:end - 1]), b""
            while r.more():
                name = r.name()
                kind = r.at
                r.index()
                name = names.get(name, name).encode("latin-1")
                more = bytes([len(name)]) + name + r.body[kind:r.at]
                if len(body) + len(more) > 1000:
                    data += record(raw[at], body)
                    body = b""
                body += more
            data += record(raw[at], body)
        else:
            data += raw[at:end]
        at = end
    write_new(out, data)

def record(kind, body):
    head = struct.pack("<BH", kind, len(body) + 1)
    return head + body + bytes([-(sum(head) + sum(body)) & 0xFF])

def write_new(path, data):
    """Writes a file if it is not there with this content. Returns whether."""
    if os.path.exists(path) and open(path, "rb").read() == data:
        return False
    with open(path, "wb") as f:
        f.write(data)
    return True

def assemble(path, text):
    """Makes PATH.obj."""
    if write_new(path + ".asm", text.encode()) or not os.path.exists(path + ".obj"):
        if subprocess.call(["wasm", "-q", "-0", "-ml", "-fo=" + path + ".obj", "-fr=" + path + ".err",
                            path + ".asm"]):
            os.remove(path + ".asm")
            sys.exit("ovl: %s.asm: no object" % path)

def make_gates(layout, objs, calls, where):
    """Makes the stubs and gates in the directory `where`. Returns the objects of
    each section and how many functions have lost their vector."""
    os.makedirs(where, exist_ok=True)
    inside, users = gates(layout, calls)
    paths, jobs = [], []
    for k, s in enumerate(layout, 1):
        stubs = sorted(f for f, there in users.items() if k in there)
        text, number = "", {f: (n, i) for n, v in inside.items() for i, f in enumerate(v)}
        for f in stubs:
            n, i = number[f]
            text += STUB % {"stub": stub_name(f, k), "number": i * ENTRY_SIZE, "gate": gate_name(n)}
        if k in inside:
            text += GATE % {"gate": gate_name(k)}
            text += "".join("        db      0EAh\n        dd      %s\n" % f for f in inside[k])
        out = []
        for m in s:
            mine = {f: stub_name(f, k) for f in stubs
                    if any(x == f and call for _, x, _, call in objs[m].fixes)}
            out.append(objs[m].path)
            if mine:
                out[-1] = os.path.join(where, m + ".obj")
                renamed(objs[m].path, mine, out[-1])
        if text:
            far = sorted({gate_name(number[f][0]) for f in stubs} | set(inside.get(k, [])))
            out.append(os.path.join(where, "gate%d.obj" % k))
            jobs.append((out[-1][:-4],
                         "".join("        extrn   %s:far\n" % f for f in far) +
                         "gate%d  segment byte public 'CODE'\n        assume  cs:gate%d\n" % (k, k) +
                         text + "gate%d  ends\n        end\n" % k))
        paths.append(out)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(lambda j: assemble(*j), jobs))
    return paths, len(users) - len(inside), sum(len(v) for v in users.values()), len(users)

def uses_full(objs, without):
    """Calls of files that this edition does not have (FULLONLY in tools/mk/full.mk)."""
    has = {s for o in objs for s, _ in o.publics}
    texts = [(f, open(f, errors="replace").read()) for f in without]
    for o in objs:
        for symbol in sorted({s for _, s, _, _ in o.fixes} - has):
            for f, text in texts:
                if re.search(r"^(?!static|extern)\w[^;{}#=\n]*\b%s\b\s*[(\[=]" % re.escape(symbol.strip("_")),
                             text, re.M):
                    yield "%s uses %s of %s, which tools/mk/full.mk leaves out: put the use in " \
                        "#ifdef GUS_FULL" % (o.module, symbol.strip("_"), f)

def link(out, sections, resident, opts, objs):
    """The directives go to OUT, the layout for people beside it."""
    objs, opts = with_parts(objs), options(opts)
    objs = {o.module: o for o in map(read, objs)}
    without = [f for f in opts.get("without", "").split(",") if f]
    bad = list(uses_full(objs.values(), without))
    if bad:
        sys.exit("\n".join("ovl: " + b for b in bad))
    names = {os.path.basename(f)[:-2] for f in without}
    kept = [[m for m in s.split("+") if re.sub("_[hwr]$", "", m) not in names]
            for s in sections.split()]
    sections = " ".join("+".join(s) for s in kept if s)
    listed, new = place(sections, resident, objs)
    calls = Calls(list(objs.values()))
    names = {k: [m for m in opts.get(k, "").split(",") if m] for k in ("keep", "join")}
    for m in sorted(set(names["keep"] + names["join"]) - {m for s in listed for m in s}):
        print("ovl: warning: tools/mk/ovl.mk: %s in OVL_KEEP or OVL_JOIN is not in a section" % m,
              file=sys.stderr)
    cap = int(opts.get("cap", 0)) << 10
    done = merge(listed, objs, calls, cap, names["keep"], names["join"]) if cap else listed
    paths, saved = [[objs[m].path for m in s] for s in done], 0
    if int(opts.get("gate", 0)):
        paths, saved, stubs, gated = make_gates(done, objs, calls, os.path.splitext(out)[0] + ".gat")
    lines = ["# unplaced: " + m for m in new]
    # The linker counts resident code of an overlaid file as a section of its
    # own, and a vector to it would load that again, over the live data.
    lines += ["novector " + symbol for o in objs.values()
              for symbol, kind in o.publics if kind == "HOTCODE"]
    lines.append("begin")
    lines += ["section file " + ", ".join(s) for s in paths]
    lines.append("end")
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")
    with open(os.path.splitext(out)[0] + ".lay", "w") as f:
        for title, layout in ("as linked", done), ("as listed in tools/mk/ovl.mk", listed):
            of = {m: k for k, s in enumerate(layout) for m in s}
            f.write("%s: %d sections, %d vectors\n" % (title, len(layout), calls.vectors(of)))
            if layout is done:
                if saved:
                    f.write("gates: %d vectors less, for %d functions; %d stubs\n" % (
                        saved, gated, stubs))
                was = {m: k for k, s in enumerate(listed) for m in s}
                for k, s in enumerate(done, 1):
                    parts = [m if n == 0 or was[m] == was[s[n - 1]] else "| " + m
                             for n, m in enumerate(s)]
                    f.write("%4d %6d  %s\n" % (k, sum(objs[m].code for m in s), " ".join(parts)))
    return 0

# Where a section goes when GUS.EXE is split; the first that fits. What is shared
# comes first: a section with a part of it has to be there for all.
FILES = (
    ("MATH", r"(fm|ch)|gr_chart|pr_(bits|pic)"), ("RECORDS", r"rec|gusrep|gr_rec"),
    ("TOOLS", r"mt|sy|ad|gr_(maint|sync(?!_m)|admin)"), ("MORE", r"pr_(hytab|pdf|zip)"),
    ("CALC", r"ca(?!l_)|ff|gr_calc(_m)?$"), ("NOTES", r"nt|gr_notes"),
    ("CARDS", r"cd|gr_cards"), ("CAL", r"cl|gr_cal(_m)?$"), ("PLAN", r"pl|gr_plan"),
    ("SHOW", r"sh|gr_show"), ("TERM", r"tm|teemu|gr_term"))

def file_of(modules):
    return next((name for name, what in FILES if any(re.match(what, m) for m in modules)), None)

# Which files may call which. NEEDS is what appparts.c asks for before it lets a
# module be used; the calls of ASKS look first whether the other one is there.
NEEDS = {"CALC": "MATH", "SHOW": "MATH", "MATH": "CALC", "CARDS": "RECORDS",
         "CAL": "RECORDS", "PLAN": "RECORDS", "TOOLS": "RECORDS"}
ASKS = {("camain", "SHOW"), ("cashow", "SHOW"), ("apptitdo", "CALC"), ("apptitdo", "RECORDS"), ("appmain", "MATH"),
        ("appaccal", "MATH"), ("clpeople", "CARDS"), ("wrform", "MATH"), ("wrtable", "MATH"),
        ("pr_hyph", "MORE"), ("dkpack", "TOOLS"),
        # These by the type of a document that is open: then its module is there.
        ("apppeers", "CALC"), ("apppeers", "RECORDS")}

def check_split(lnk, more):
    """A call into a file that is not installed ends the program."""
    where, own, bad = {}, {}, []
    # The objects themselves, not copies that call gates.
    objs = with_parts(more)
    path = {os.path.basename(o)[:-4]: o for o in objs}
    for line in open(lnk).read().splitlines():
        m = re.match(r"section file (.*)", line)
        modules = [os.path.basename(o)[:-4] for o in m.group(1).split(", ")] if m else []
        for x in modules:
            if x in path:
                where[path[x]] = file_of(modules)
    for o in objs:
        for s, _ in publics(o):
            if s.endswith("_"):                     # a function; data are in DGROUP
                own[s] = where.get(o)
    for o in objs:
        name, here = os.path.basename(o)[:-4], where.get(o)
        for s in sorted({s for _, s in fixups(o)}):
            there = own.get(s)
            if there and there != here and NEEDS.get(here) != there and \
                    (name, there) not in ASKS and not (name == "gusres" and s.startswith("gr_")):
                bad.append("%s calls %s in %s.OVL" % (name, s, there))
    for b in bad:
        print("ovl.py split: %s: ask app_module() first, then see ASKS" % b, file=sys.stderr)
    return bad

def split_files(lnk, more):
    new = re.findall(r"^# unplaced: (\w+)", open(lnk).read(), re.M)
    for m in new:
        print("ovl.py split: %s has no place in tools/mk/ovl.mk" % m, file=sys.stderr)
    if new or check_split(lnk, more):
        return 1
    for line in open(lnk).read().splitlines():
        m = re.match(r"section file (.*)", line)
        objs = [os.path.abspath(o) for o in m.group(1).split(", ")] if m else []
        name = file_of([os.path.basename(o)[:-4] for o in objs])
        into = "into %s.OVL " % name if name else ""
        # A file to a line: wlink does not take a line with all of a section if the
        # directory has a long name, as a git worktree has.
        print("section %sfile %s" % (into, ",\n    ".join(objs)) if m else line)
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
        self.stubs = 0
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

    def gated(self):
        """Calls through a gate that do not come to their function."""
        parts = self.text.split("\nOverlay section ")[1:]
        at = []                 # for each section: {symbol: its place in the section}
        for t, sec in zip(parts, self.sections):
            at.append({n: int(s, 16) * 16 + int(o, 16) - sec[2] * 16 for s, o, n in
                       re.findall(r"^([0-9a-f]+):([0-9a-f]+)[+* ]+(\w+)$", t, re.M)})
        m = re.search(r"^([0-9a-f]+):([0-9a-f]+)[+* ]+__OVLSTARTVEC__$", self.text, re.M)
        frame = int(m.group(1), 16) * 16
        for here, (sec, symbols) in enumerate(zip(self.sections, at), 1):
            for name, a in symbols.items():
                f = re.match(r"(\w+_)_g%d_$" % here, name)
                if not f:
                    continue
                self.stubs += 1
                p = sec[6] + a
                off, seg = struct.unpack_from("<2H", self.data, p + 8)
                v = self.image + seg * 16 + off         # the vector of the gate
                n = self.word(v + 3)
                gate = at[n - 1].get(gate_name(n), -1)
                e = gate + GATE_SIZE + self.word(p + 2)
                jump, off2, seg2 = struct.unpack_from("<B2H", self.data, self.sections[n - 1][6] + e)
                to = (seg2 - self.sections[n - 1][2]) * 16 + off2
                if jump == 0xE9:                        # wlink makes it a near one
                    jump, to = 0xEA, e + 3 + off2 & 0xFFFF
                elif seg2 * 16 == frame:                # it has a vector as well
                    to = self.word(self.image + frame + off2 + 6)
                if self.data[p + 7] != 0xEA or seg * 16 != frame or gate != self.word(v + 6) or \
                   jump != 0xEA or at[n - 1].get(f.group(1)) != to:
                    yield "the call of %s in section %d goes elsewhere" % (f.group(1), here)

    def torn(self):
        """Sections in more than one segment: wlink's vectors only have the first."""
        for t, name in zip(self.text.split("\nOverlay section ")[1:], self.names):
            t = t[:t.find("Memory Map")]
            if len(set(re.findall(r"^\w+ +CODE +AUTO +([0-9a-f]+):", t, re.M))) > 1:
                yield "section %s is larger than option packcode in tools/mk/dos.lnk" % name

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
        """Prints the sizes, and a warning if they have grown much."""
        code = [(s[4] * 16, n) for s, n in zip(self.sections, self.names) if not s[0] & DATA]
        area, stack = self.area * 16, self.number("Stack size")
        root = self.number("Memory size") - stack - area
        print("gus.exe: resident %d bytes, overlay area %d, stack %d; "
              "%d sections, %d bytes, largest %s %d; %d vectors%s" % (
                  root, area, stack, len(code), sum(n for n, _ in code),
                  max(code)[1], max(code)[0], len(re.findall(r" section \d+ : ", self.text)),
                      ", %d calls through gates" % self.stubs if self.stubs else ""))
        if root + area > FIXED_MAX:
            print("gus.exe: warning: %d bytes more than usual are always in memory "
                  "(docs/phase3/dosmem.md)" % (root + area - FIXED_MAX))

    def loads(self, log):
        """The names of the sections loaded, in order."""
        return self.loads_in(open(log, errors="replace").read())

    def loads_in(self, text):
        at = {s[6]: n for s, n in zip(self.sections, self.names) if not s[0] & DATA}
        seeks = re.findall(r"lseek-00 pos = (\d+)", text)
        return [at[int(p)] for p in seeks if int(p) in at]

def twice(objs):
    """Symbols that two parts of a module define."""
    for o in objs:
        seen = set()
        for part in with_parts([o]):
            own = {s for s, _ in publics(part)}
            for s in sorted(own & seen):
                yield "two parts of %s define %s" % (os.path.basename(o), s)
            seen |= own

def check(exe, mapfile, objs):
    i = Image(exe, mapfile)
    bad = list(i.stray()) + list(i.torn()) + list(i.gated()) + \
        list(i.wrong_near(with_parts(objs))) + list(twice(objs))
    for b in bad:
        print("ovl: " + b)
    i.sizes()
    return 1 if bad else 0

def loads(exe, mapfile, log):
    names = Image(exe, mapfile).loads(log)
    print("%d loads of %d sections: %s" % (len(names), len(set(names)), " ".join(names)))
    return 0

def main(a):
    if a[:1] == ["build"] and len(a) > 4:
        return build(a[1], a[2], a[3], a[4:])
    if a[:1] == ["link"] and len(a) > 5:
        return link(a[1], a[2], a[3], a[4], a[5:])
    if a[:1] == ["split"] and len(a) > 1:
        return split_files(a[1], a[2:])
    if a[:1] == ["check"] and len(a) > 3:
        return check(a[1], a[2], a[3:])
    if a[:1] == ["loads"] and len(a) == 4:
        return loads(*a[1:])
    sys.exit(__doc__)

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
