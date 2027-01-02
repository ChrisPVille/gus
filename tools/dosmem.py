#!/usr/bin/env python3
"""dosmem.py EXE MAP [TABLE...] -- where the memory of GUS.EXE goes.

Prints the tables of docs/phase3/dosmem.md, as Markdown, from the map of the linker
and the objects it names; all of them, or those named. Run it at the top of the tree
after `make B=build/w dos`:

    tools/dosmem.py build/w/dos/gus.exe build/w/dos/gus.map

    layout     the parts of the program in memory
    libraries  resident bytes by directory of src/
    modules    the largest resident modules (--all: each of them)
    symbols    the 40 largest spans between two resident symbols
    strings    how much of the constants is text
    features   resident and overlaid bytes of the groups in GROUPS
    sections   the overlay sections, the largest and those of ovl.mk's hot sets
    memory     what is free in emu2 with a document open
    trial      links the program again without each group of GROUPS, in the
               directory trial/ beside EXE, and prints what that frees (slow)

A module is a C file; its halves _h and _w count with it. Each byte of a resident
segment belongs to the module whose object it came from; what the linker put
between two objects is in "Gaps" of the table layout. What was made with a private copy of
GUS or of emu2 is not here; docs/phase3/dosmem.md says how.
"""
import collections, concurrent.futures, os, re, shlex, shutil, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "mk")]
import ovl, ovlcheck

KINDS = ("code", "hot", "far", "const", "data", "bss", "vector")

# What a feature consists of, by module; a module may be in more than one group. The
# calls and menu words that other modules have for a feature are not in it. Resources
# (gr_*) are named where a file of src/res belongs to the feature alone.
GROUPS = collections.OrderedDict((title, names.split()) for title, names in (
    ("Links between documents", ""),
    ("Mail merge", ""),
    ("Usage statistics", ""),
    ("Charts, all of them", "chdesc chaxis chdraw chcells chprint chsay pr_bits pr_pic cachart cachwin "
        "cashow wrchart"),
    ("  of these, in Write", "wrchart"),
    ("Search across modules", "fnfind fnwalk fnscan dksearch gr_find"),
    ("Change packets", "systate symain syout syrec syin gr_sync gr_pack dkpack"),
    ("Clipboard with formats", "appclip appclipf appcells appaccli caclip edclip"),
    ("  of these, files and history", "appclipf appaccli"),
    ("Help and manual", "tui_help tui_hlp appman appmanb cafhelp gr_man gr_func"),
    ("Print: PostScript", "pr_ps"),
    ("Print: PDF", "pr_pdf pr_zip pr_pdfx"),
    ("Print: PCL", "pr_pcl"),
    ("Print: dot matrix and plain", "pr_escp pr_text pr_grid"),
    ("Print: all four", "pr_ps pr_pdf pr_zip pr_pdfx pr_pcl pr_escp pr_text pr_grid"),
    ("Print: preview", "pr_cells wrprev"),
    ("Print: in the background, queue", "appprint dkqueue"),
    ("Spelling", "gusspell spdict splist spsugg wrspell"),
    ("Progress boxes", "apptell"),
    ("Journal and recovery", "docjrnl docmend appdoc docstray appunsav dochist mtjrnl"),
    ("  of these, versions", "dochist"),
    ("Comments and suggestions", "txcmt txsug txsugv edsug edrev wrsug"),
    ("Macros", "tui_macro"),
    ("Linear mode", "tui_lin tui_lindl scr_lin dklist casay cdsay recsay clsay plsay shsay chsay"),
    ("VT100 driver for DOS", "scr_tty scr_key scr_move"),
    ("Swapping, EMS and XMS", "memswap os_xmem_dos"),
    ("8087 driver", "os_fpu_dos"),
    ("Charts, search, packets, clipboard, macros", ""),
    ("Module: Term", "tmwin teemu tmconn tmtext tmdial tmback tmxfer tmxfui os_ser_dos os_irq_dos gr_term"),
    ("Module: Show", "shwin shdeck shedit shobj shcell shbig shpres shsay shmain shconv shpage shprint shpic "
        "shbatch shtheme gr_show"),
    ("Module: Plan", "plmain plshow plkeys plcmd pltree pldone plquick pldate pltext plchart plsay plsched "
        "plconv plwatch gr_plan"),
    ("Module: Cal", "clwin clpaint clsay clgather clindex cltext cldates clmain clcmd cldlg clfind clical "
        "cliout clbatch clwatch clzone clpeople clfree gusrep gr_cal"),
    ("Module: Notes", "ntmain ntwin ntindex ntscan ntnote ntkeep ntcmd ntlink nttext ntfile ntout ntexp "
        "ntbatch gr_notes"),
    ("Module: Cards", "cdsay cdmain cdtext cdpick cdconv cdvcard cdgroup cdfield gr_cards"),
    ("All six modules above", ""),
))
GROUPS["Charts, search, packets, clipboard, macros"] = [
    m for g in ("Charts, all of them", "Search across modules", "Change packets", "Clipboard with formats", "Macros")
    for m in GROUPS[g]]
GROUPS["All six modules above"] = [m for g in GROUPS if g.startswith("Module: ") for m in GROUPS[g]]

class Module:
    def __init__(self, name, where):
        self.name, self.where = name, where
        self.size = collections.Counter()       # of KINDS; "overlay": in sections
        self.text = self.empty = 0      # of the data: in texts; zero at the start

    def resident(self):
        return sum(self.size[k] for k in KINDS)

    def data(self):
        return sum(self.size[k] for k in ("far", "const", "data", "bss"))

def strings(data):
    """Bytes of data in printable texts of three characters and more, with their zeros."""
    return sum(len(m.group()) for m in re.finditer(rb"[\x20-\x7e\n\r\t]{3,}\0", data))

def zeros(seg, kind):
    """Bytes of variables and buffers that are zero when the program starts. Those in far
    data are written out as zeros: a run of 48 and more counts."""
    if kind == "bss":
        return len(seg.data)
    bare = bytes(0 if m != ovlcheck.FIXUP and not b else 1 for b, m in zip(seg.data, seg.mark))
    return sum(len(r.group()) for r in re.finditer(rb"\0{48,}", bare))

class Program:
    def __init__(self, exe, mapfile):
        self.image = ovl.Image(exe, mapfile)
        self.objects = ovlcheck.Objects([])
        self.text = self.image.text
        self.modules = {}
        self.owner = {}                         # (section, function): modules that have one
        self.spans = []                         # (size, symbol, kind, module)
        self.sections = []                      # (bytes, [modules])
        parts = self.text.split("\nOverlay section ")
        for n, text in enumerate(parts):
            self.part(n, text)
        self.vectors()

    def home(self, path, member):
        """(module, directory of src/) for an object as the map names it."""
        name = re.sub(r"\.(c|asm|obj)$", "", re.split(r"[/\\]", member)[-1])
        name = re.sub(r"_[hw]$", "", name)
        if "clibl.lib" in path:
            return name, "C runtime"
        if "wovl.lib" in path:
            return name, "overlay manager"
        if name.startswith("gr_") or name == "gusres":
            return name, "resources"
        if re.match(r"gate\d+$", name):
            return name, "gates"
        return name, self.directory(name)

    def directory(self, name, known={}):
        if not known:
            for top, _, files in os.walk("src"):
                for f in files:
                    if f.endswith(".c"):
                        known[f[:-2]] = "src/" + top.split(os.sep)[1]
        return known.get(name, "?")

    def part(self, n, text):
        pieces = re.split(r"^Module: (.*)$", text.split("|   Overlay Vectors   |")[0], flags=re.M)[1:]
        modules = []
        for full, body in zip(pieces[::2], pieces[1::2]):
            path, member = re.match(r"(.*)\((.*)\)$", full).groups()
            name, where = self.home(path, member)
            m = self.modules.setdefault((name, where), Module(name, where))
            modules.append(name)
            known = {s: ovlcheck.linear(seg, off) for seg, off, s in
                     re.findall(r"^([0-9a-f]{4}):([0-9a-f]{4})[+*]? +(\S+)$", body.split("\n\n")[0], re.M)}
            for records in self.objects.read(full):
                segs, symbols = ovlcheck.segments(records)
                if set(known) <= {s for s, _, _ in symbols}:
                    break
            for number, seg in enumerate(segs, 1):
                size = len(seg.data)
                kind = "overlay" if n and seg.kind == "CODE" else \
                    {"CODE": "code", "_OVLCODE": "code", "HOTCODE": "hot", "FAR_DATA": "far"}.get(seg.kind) or \
                    {"_BSS": "bss", "CONST": "const", "CONST2": "const"}.get(seg.name, "data")
                if seg.name == "STACK":
                    continue
                m.size[kind] += size
                if kind in ("const", "data", "far"):
                    m.text += strings(bytes(seg.data))
                if kind in ("const", "data", "far", "bss"):
                    m.empty += zeros(seg, kind)
                mine = sorted((at, s) for s, k, at in symbols if k == number)
                for at, s in mine:
                    if kind == "overlay":
                        self.owner.setdefault((n, s), []).append(m)
                if kind != "overlay":
                    ends = [at for at, _ in mine[1:]] + [size]
                    if mine and mine[0][0] > 0 or not mine and size:
                        self.spans.append((mine[0][0] if mine else size, "(constants without a name)", kind, name))
                    self.spans += [(e - at, s, kind, name) for (at, s), e in zip(mine, ends)]
        if n and not self.image.sections[n - 1][0] & ovl.DATA:
            self.sections.append((self.image.sections[n - 1][4] * 16, n, modules))

    def vectors(self):
        """Ten bytes for each function that is called from outside its section."""
        for n, symbol in re.findall(r" section (\d+) : (\w+)", self.text):
            there = self.owner.get((int(n), symbol), [])
            if there:                           # static ones of the same name take turns
                there[0].size["vector"] += 10
                there.append(there.pop(0))
        self.count = len(re.findall(r" section \d+ : ", self.text))

    def at(self, symbol):
        return ovlcheck.linear(*re.search(r"^([0-9a-f]+):([0-9a-f]+)[+* ]+%s$" % symbol, self.text, re.M).groups())

    def resident(self):
        return self.image.number("Memory size") - self.image.number("Stack size") - self.image.area * 16

    def hot_sets(self):
        """What the loops of ovl.mk need at once: see its head."""
        sets = (("Calc: a key or an Enter", "cawin_h cacalc_h fmdec_h fmcomp_h caop_h cakind_h"),
                ("Calc: and functions, decimals, formats",
                 "cawin_h cacalc_h fmdec_h fmcomp_h caop_h cakind_h fmeval_w fmdec_w cabook_w"),
                ("Cards: a key", "rechead_h recval_h recview_h cdmain_h"),
                ("Plan: a key", "plmain_h"), ("Show: a key", "shwin_h shdeck_h"))
        for title, names in sets:
            found = {n: size for n in names.split() for size, _, name in self.named() if n in name.split("+")}
            yield title, found

    def named(self):
        return [(s[4] * 16, k, n) for k, (s, n) in enumerate(zip(self.image.sections, self.image.names), 1)
                if not s[0] & ovl.DATA]

# ------------------------------------------------------------------ tables

def table(heads, rows):
    print("| " + " | ".join(heads) + " |")
    print("|---|" + "---:|" * (len(heads) - 1))
    for r in rows:
        print("| " + " | ".join("{:,}".format(c) if isinstance(c, int) else str(c) for c in r) + " |")
    print()

def layout(p):
    total = collections.Counter()
    for m in p.modules.values():
        total.update(m.size)
    empty = sum(m.empty for m in p.modules.values())
    runtime = [m for m in p.modules.values() if m.where == "C runtime"]
    manager = [m for m in p.modules.values() if m.where == "overlay manager"]
    code = total["code"] - sum(m.size["code"] for m in runtime + manager)
    tab, vec = p.at("__OVLTABEND__") - p.at("__OVLTAB__"), p.count * 10
    data = sum(total[k] for k in ("far", "const", "data", "bss"))
    rows = [("Code of modules that are resident as a whole", code),
            ("Functions of overlaid modules that are kept resident", total["hot"]),
            ("C runtime, code", sum(m.size["code"] for m in runtime)),
            ("Overlay manager, code", sum(m.size["code"] for m in manager)),
            ("Overlay manager, table of sections", tab),
            ("Overlay manager, vectors (%d of 10 bytes)" % p.count, vec),
            ("Data: constants, tables, texts", data - empty),
            ("Data that is zero at the start: buffers, variables", empty)]
    rest = p.resident() - sum(n for _, n in rows)
    rows += [("Gaps between objects and segments", rest), ("**Resident, as `ovl.py budget` counts it**", p.resident()),
             ("Overlay area", p.image.area * 16), ("Stack", p.image.number("Stack size")),
             ("**The program in memory when it starts**", p.image.number("Memory size"))]
    table(("Part", "Bytes"), rows)
    whole = [m for m in p.modules.values() if m.size["code"]]
    parts = [m for m in p.modules.values() if not m.size["code"]]
    table(("Of the data", "Constants", "Texts among them", "Zero at the start"),
          [(t, sum(m.data() - m.empty for m in ms), sum(m.text for m in ms), sum(m.empty for m in ms)) for t, ms in (
              ("of modules that are resident as a whole", whole), ("of modules in overlays, and resources", parts))])

def libraries(p):
    by = collections.defaultdict(lambda: collections.Counter())
    for m in p.modules.values():
        by[m.where].update(m.size)
        by[m.where]["data"] += m.size["far"] + m.size["const"] + m.size["bss"]
        by[m.where]["text"] += m.text
        by[m.where]["empty"] += m.empty
        by[m.where]["all"] += m.resident()
    keys = ("all", "code", "hot", "data", "vector", "text", "empty", "overlay")
    rows = [[w] + [c[k] for k in keys] for w, c in sorted(by.items(), key=lambda x: -x[1]["all"])]
    rows.append(["**Together**"] + [sum(r[k] for r in rows) for k in range(1, len(keys) + 1)])
    table(("Directory", "Resident", "Code", "Functions kept", "Data", "Vectors", "of data: texts",
           "of data: zero", "In overlays"), rows)

def modules(p, most=40):
    ms = sorted(p.modules.values(), key=lambda m: -m.resident())
    table(("Module", "Of", "Resident", "Code", "Data", "Vectors", "In overlays"),
          [(m.name, m.where, m.resident(), m.size["code"] + m.size["hot"], m.data(), m.size["vector"],
            m.size["overlay"]) for m in ms[:most] if m.resident()])

def symbols(p, most=40):
    say = {"code": "code", "hot": "code", "far": "data", "const": "data", "data": "data", "bss": "data"}
    table(("Symbol", "Module", "Kind", "Bytes"),
          [(re.sub(r"^_?(own|hot)_%s_" % m, "", s).strip("_"), m, say[k], n)
           for n, s, k, m in sorted(p.spans, key=lambda x: (-x[0], x[1]))[:most]])

def texts(p):
    ms = sorted(p.modules.values(), key=lambda m: -m.text)
    print("%d bytes of text in the resident data; the most in:\n" % sum(m.text for m in ms))
    table(("Module", "Of", "Text"), [(m.name, m.where, m.text) for m in ms[:12]])

def members_of(p, names):
    """The modules of a group, a resource with its second half."""
    return [m for m in p.modules.values() if m.name in names or
            m.name.endswith("_m") and m.name[:-2] in names]

def features(p):
    rows = []
    for title, names in GROUPS.items():
        ms = members_of(p, names)
        c = collections.Counter()
        for m in ms:
            c.update(m.size)
        rows.append((title, sum(m.resident() for m in ms), c["code"] + c["hot"], sum(m.data() for m in ms),
                     c["vector"], c["overlay"], len(ms)))
    table(("Group", "Resident", "Code", "Data", "Vectors", "In overlays", "Files"), rows)

def sections(p, most=12):
    named = sorted(p.named(), reverse=True)
    sizes = [n for n, _, _ in named]
    print("%d sections, %s bytes.\n" % (len(sizes), "{:,}".format(sum(sizes))))
    table(("Size", "Sections", "Bytes"),
          [(title, len(s), sum(s)) for title, s in (
              ("over 16 KB", [n for n in sizes if n > 16384]), ("8 to 16 KB", [n for n in sizes if 8192 < n <= 16384]),
              ("4 to 8 KB", [n for n in sizes if 4096 < n <= 8192]), ("up to 4 KB", [n for n in sizes if n <= 4096]))])
    table(("Section", "Bytes"), [(re.sub(r"\+gate\d+", "", n).replace("+", " + "), s) for s, _, n in named[:most]])
    table(("Together in the area", "Bytes", "Parts"),
          [(t, sum(f.values()), ", ".join("%s %s" % (n, "{:,}".format(s)) for n, s in f.items()))
           for t, f in p.hot_sets()])

# ------------------------------------------------------------------ trials

def make_vars(build):
    """The lists of the Makefile that `ovl.py link` gets."""
    names = ("OVL", "RESIDENT", "OVL_OPTIONS", "GOBJ", "WENV", "WLINK", "MAINSRC")
    say = "".join("$(info @%s=$(%s))" % (n, n) for n in names)
    text = subprocess.run(["make", "-s", "B=" + build, "--eval=dosmem-vars: ; @:" + say, "dosmem-vars"],
                          check=True, capture_output=True, text=True).stdout
    return dict(re.findall(r"^@(\w+)=(.*)$", text, re.M))

def link_without(build, v, names, title, where):
    """Links GUS.EXE without the modules `names`; what others want of them is one stub."""
    gone = set(names) | {n + "_m" for n in names if n.startswith("gr_")}
    short = lambda path: os.path.basename(path)[:-4]
    objs = v["GOBJ"].split()
    kept = [o for o in objs if short(o) not in gone]
    out = os.path.join(where, re.sub(r"\W+", "-", title.strip().lower()))
    os.makedirs(out, exist_ok=True)
    have = {s for o in kept for part in ovl.with_parts([o]) for s, _ in ovl.publics(part)}
    want = {s for o in kept for part in ovl.with_parts([o]) for _, s in ovl.fixups(part)}
    lost = sorted({s for o in objs if short(o) in gone for part in ovl.with_parts([o])
                   for s, _ in ovl.publics(part)} & want - have)
    code, data = [s for s in lost if s.endswith("_")], [s for s in lost if not s.endswith("_")]
    with open(out + "/stub.asm", "w") as f:
        f.write("".join("        public  %s\n" % s for s in lost))
        f.write("stub_TEXT segment byte public 'CODE'\n        assume  cs:stub_TEXT\n")
        f.write("".join("%s label far\n" % s for s in code) + "        xor     ax,ax\n        retf\nstub_TEXT ends\n")
        f.write("stub_DATA segment byte public 'FAR_DATA'\n" + "".join("%s label byte\n" % s for s in data) +
                "        db      2 dup (0)\nstub_DATA ends\n        end\n")
    sh = lambda command: subprocess.run(v["WENV"] + " " + command, shell=True, check=True)
    sh("wasm -q -0 -ml -fo=%s/stub.obj -fr=%s/stub.err %s/stub.asm" % (out, out, out))
    lists = [" ".join("+".join(m for m in s.split("+") if re.sub("_[hw]$", "", m) not in gone)
                      for s in v[n].split()) for n in ("OVL", "RESIDENT")]
    sections = " ".join(s for s in lists[0].split() if s)
    sh(" ".join(map(shlex.quote, [sys.executable, "tools/mk/ovl.py", "link", out + "/gus.lnk", sections,
                                  lists[1] + " stub", v["OVL_OPTIONS"]] + kept + [out + "/stub.obj"])))
    mains = " ".join("file %s/dos/gobj/%s.obj" % (build, s[:-2]) for s in v["MAINSRC"].split())
    sh("%s option quiet @tools/mk/dos.lnk option map=%s/gus.map name %s/gus.exe %s file %s/stub.obj @%s/gus.lnk "
       "library %s/dos/root.lib" % (v["WLINK"], out, out, mains, out, out, build))
    return ovl.Image(out + "/gus.exe", out + "/gus.map"), len(lost)

def resident_of(image):
    return image.number("Memory size") - image.number("Stack size") - image.area * 16

def overlaid(image):
    return sum(s[4] * 16 for s in image.sections if not s[0] & ovl.DATA)

def trial(p, exe):
    """Each against a link that has the stub and leaves out nothing."""
    build = os.path.dirname(os.path.dirname(os.path.relpath(exe)))
    v, where = make_vars(build), os.path.join(build, "dos", "trial")
    wanted = [("nothing", [])] + [(t, n) for t, n in GROUPS.items() if n]
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        done = list(pool.map(lambda w: link_without(build, v, w[1], w[0], where), wanted))
    full = done[0][0]
    table(("Left out", "Resident bytes freed", "Overlay bytes freed", "Names that others still use"),
          [(t, resident_of(full) - resident_of(image), overlaid(full) - overlaid(image), lost)
           for (t, _), (image, lost) in zip(wanted[1:], done[1:])])

# ------------------------------------------------------------------ in emu2

PALETTE = b"\033[21;3~"

def memory(p, exe):
    """What About GUS says is free, in emu2 (DOS and its drivers take 2 KB there)."""
    sys.path.insert(0, os.path.join(HERE, "rig"))
    import smoke
    build = os.path.dirname(os.path.dirname(os.path.abspath(exe)))
    d, seen = os.path.join(build, "memory", "dos"), []
    emu = os.path.abspath(os.environ.get("EMU2", ".tools/emu2/emu2"))
    env = {"EMU2_DRIVE_C": d, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\", "TERM": "xterm",
           "PATH": os.environ["PATH"], "HOME": d}

    class Watch(smoke.Smoke):
        def output(self, data):
            super().output(data)
            m = re.search(r"(\d+) KB free of (\d+) KB", str(self.screen))
            if m:
                seen.append((int(m.group(1)), int(m.group(2))))

    def run(title, args, begin, there, end=(), files=()):
        smoke.make_files(d)
        shutil.copy(exe, d + "/GUS.EXE")
        shutil.copy(os.path.join(build, "gendos", "gus.hlp"), d + "/GUS.HLP")
        for name, text in files:
            with open(os.path.join(d, name), "wb") as f:
                f.write(text)
        del seen[:]
        steps = list(begin) + [(there, PALETTE), ("Command Palette", b"app.about\r"), ("KB free of", b"\033"),
                               ((smoke.Gone("KB free of"),) + there, b"\033x")] + list(end)
        if smoke.on_pty([emu, "GUS.EXE"] + args, d, env, 25, steps, False, 60) or not seen:
            sys.exit("dosmem: the session in emu2 failed: " + title)
        rows.append((title, seen[-1][0], seen[-1][1] - seen[-1][0]))
        return seen[-1][1]

    def windows():
        """The windows of smoke.py's modules(), one after the other and all left open."""
        steps, at = [], []
        for step in smoke.modules(smoke.PC):
            if isinstance(step, str):
                at.append(step)
            elif len(at) > 1 and at[-1] != at[-2]:
                there = step[0] if isinstance(step[0], tuple) else (step[0],)
                steps += [(there, PALETTE), ("Command Palette", b"app.about\r"), ("KB free of", b"\033"),
                          ((smoke.Gone("KB free of"),) + there, step[1])]
                at.append(at[-1])
            else:
                steps.append(step)
        return steps, [a for a, b in zip(at, at[1:] + [""]) if a != b]

    line = b"Paragraph %d of a long letter, with enough words in it to fill a line or two of the screen, and then some more.\n"
    letter = b"".join(line % n for n in range(500))
    smoke.Smoke, was, rows = Watch, smoke.Smoke, []
    desk = ("GUS Desk", "Recent documents")
    new = lambda name, keys: [(desk, b"\x0e"), (("New Document", name), keys)]
    try:
        total = run("Desk only", [], [], desk)
        run("Write, an empty document", [], new("Write", b"\r"), ("INS",))
        run("Calc, an empty workbook", [], new("Calc", b"\033[B\r"), ("READY",))
        run("Write, a text of %d bytes" % len(letter), ["write", "BIG.TXT"], [], ("Paragraph 3",), files=[("BIG.TXT", letter)])
        steps, names = windows()
        leave = [(("Save the changes", n), b"n") for n in ("Workbook", "Untitled")]
        run("viewer", [], steps, ("second line of the notes", "bytes"), leave)
        rows.pop()
        states = [x for x, y in zip(seen, seen[1:] + [None]) if x != y]
        rows.extend(("Windows left open: %s%s" % ("and " if k else "", n), free, all_ - free)
                    for k, (n, (free, all_)) in enumerate(zip(names, states)))
    finally:
        smoke.Smoke = was
    print("%d KB are taken for the heap when the program starts.\n" % total)
    table(("With", "Free, KB", "In use, KB"), rows)

def main(a):
    if len(a) < 2:
        sys.exit(__doc__)
    exe, mapfile, want = a[0], a[1], [w for w in a[2:] if w != "--all"]
    most = {"most": 10000} if "--all" in a else {}
    p = Program(exe, mapfile)
    tables = (("layout", layout), ("libraries", libraries), ("modules", lambda p: modules(p, **most)),
              ("symbols", symbols), ("strings", texts), ("features", features), ("sections", sections),
              ("memory", lambda p: memory(p, exe)), ("trial", lambda p: trial(p, exe)))
    for name in set(want) - {n for n, _ in tables}:
        sys.exit("dosmem: no table " + name)
    for name, show in tables:
        if name in want or not want:
            print("### %s\n" % name, flush=True)
            show(p)
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
