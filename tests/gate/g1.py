#!/usr/bin/env python3
"""g1.py BUILDDIR [host] [cmmc] [dos] [use] -- gate G1.

host  the 20-page report tests/data/print/report.gw as PostScript, PDF and PCL by
      `gus write --export`, checked with Ghostscript, qpdf and poppler
cmmc  the same in NetBSD on the CMMC-68 emulator, timed with the guest's
      clock (it has no `time`); the files must be those of the host, byte for byte. Then the
      benchmark tests/bench/b_write.c for the table of budgets. Opening is measured
      as b_write.c says there: once, without practice, and the lock (on
      the journal) must be held and name its holder when the document is on the screen. Rows without a budget show what
      opening leaves for later, and what it costs before the memory is resident.
dos   the same with GUS.EXE under the DOS emulator, and plain printer text
use   a user at a VT100: new document, typing, a heading, saving, export by
      the menu, leaving

The files come back from the guest on a second SCSI disk without a file
system: the guest writes a tar archive to its raw partition (/dev/rsd1c), and
the host reads the image as one.

A leg that fails makes the exit status 1. A missed budget is shown in the
table, but does not fail the gate: the budgets are a matter for a decision.
"""
import os, re, shutil, subprocess, sys, tarfile

sys.dont_write_bytecode = True          # nothing beside the sources
HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
RIG = os.path.join(TOP, "tools", "rig")
sys.path.insert(0, RIG)
import simrun, smoke

DATA = os.path.join(TOP, "tests", "data", "print")
DATE = "2026-12-29"             # as tests/print/report.py expects it
PAGES = 20
MHZ = 8

class Bad(Exception):
    pass

def need(ok, what):
    if not ok:
        raise Bad(what)

def sh(argv, **kw):
    r = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kw)
    return r.returncode, r.stdout.decode(errors="replace")

def same(a, b):
    """Raises Bad with the first difference of two files."""
    x, y = open(a, "rb").read(), open(b, "rb").read()
    if x == y and x:
        return
    n = next((i for i, (p, q) in enumerate(zip(x, y)) if p != q), min(len(x), len(y)))
    raise Bad("%s (%d bytes) and %s (%d) differ at %d: %r, %r" % (
        os.path.basename(a), len(x), os.path.basename(b), len(y), n, x[n:n + 40], y[n:n + 40]))

def check_pdf(path, pages):
    rc, out = sh(["pdfinfo", path])
    m = re.search(r"^Pages: *(\d+)", out, re.M)
    need(rc == 0 and m, "pdfinfo %s: %s" % (path, out))
    need(int(m.group(1)) == pages, "%s has %s pages, not %d" % (path, m.group(1), pages))

class Gate:
    def __init__(self, build):
        self.build = os.path.abspath(build)
        self.dir = os.path.join(self.build, "gate")
        self.gen = os.path.join(self.build, "gen")
        self.table = []         # (what, measured, budget, ok)

    def clean(self, name):
        d = os.path.join(self.dir, name)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        return d

    def env(self, home):
        return {"HOME": home, "TERM": "vt100", "TZ": "UTC", "GUSLIB": self.gen,
                "PATH": os.environ["PATH"]}

    def export(self, d, fmt, name):
        out = os.path.join(d, name)
        rc, text = sh([os.path.join(self.build, "host", "gus"), "write", "--export", fmt,
                       "--date", DATE, "-o", out, os.path.join(DATA, "report.gw")], env=self.env(d))
        need(rc == 0 and text == "", "host --export %s: %d %s" % (fmt, rc, text))
        return out

    def reference(self):
        """The host's files, which the other targets are compared with."""
        d = os.path.join(self.dir, "ref")
        if not os.path.isdir(d):
            self.clean("ref")
            for fmt, name in (("ps", "out.ps"), ("pdf", "out.pdf"), ("pcl", "out.pcl"),
                              ("text", "out.prn")):
                self.export(d, fmt, name)
        return d

    # ---- (a) ----
    def leg_host(self):
        shutil.rmtree(os.path.join(self.dir, "ref"), ignore_errors=True)
        d = self.reference()
        ps, pdf = os.path.join(d, "out.ps"), os.path.join(d, "out.pdf")
        rc, out = sh(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=nullpage", ps])
        need(rc == 0 and out == "", "gs: " + out)
        text = open(ps, encoding="latin-1").read()
        need("%%%%Pages: %d\n" % PAGES in text and text.count("\n%%Page: ") == PAGES,
             "the PostScript file does not have %d pages" % PAGES)
        rc, out = sh([sys.executable, os.path.join(TOP, "tests", "print", "pcl.py"),
                      os.path.join(d, "out.pcl"), ps, str(PAGES)])
        need(rc == 0, out)
        back = os.path.join(d, "ps.pdf")
        rc, out = sh(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=pdfwrite", "-o", back, ps])
        need(rc == 0, "gs pdfwrite: " + out)
        rc, out = sh(["qpdf", "--check", pdf])
        need(rc == 0, "qpdf: " + out)
        for f in (pdf, back):
            check_pdf(f, PAGES)
            rc, out = sh(["pdftotext", "-layout", f, f + ".txt"])
            need(rc == 0, "pdftotext: " + out)
            rc, out = sh([sys.executable, os.path.join(TOP, "tests", "print", "report.py"),
                          os.path.join(DATA, "report.gw"), f + ".txt", str(PAGES)])
            need(rc == 0, "text of %s: %s" % (f, out))
        return "%d pages, gs, qpdf, poppler and the text agree" % PAGES

    # ---- (b) ----
    def leg_cmmc(self):
        ref = self.reference()
        d = self.clean("cmmc")
        stage = os.path.join(d, "stage")
        for s in ("bin", "lib", "w"):
            os.makedirs(os.path.join(stage, s))
        for f, to in ((os.path.join(self.build, "cmmc", "gus"), "bin"),
                      (os.path.join(self.build, "cmmc", "bench", "b_write"), "bin"),
                      (os.path.join(self.gen, "gus.hlp"), "lib"),
                      (os.path.join(self.gen, "english.gsd"), "lib"),
                      (os.path.join(DATA, "report.gw"), "w"),
                      (os.path.join(DATA, "report.gss"), "w")):
            shutil.copy(f, os.path.join(stage, to))
        disk = os.path.join(d, "back.img")
        with open(disk, "wb") as f:
            f.truncate(4 << 20)
        cmd = "cd /mnt/w; export HOME=/mnt/w GUSLIB=/mnt/lib TZ=UTC; "
        for fmt in ("ps", "pdf", "pcl"):
            cmd += ("a=`date +%%s`; /mnt/bin/gus write --export %s --date %s -o out.%s report.gw "
                    "|| exit 1; b=`date +%%s`; echo TOOK $((b-a)); " % (fmt, DATE, fmt))
        cmd += ("tar cf - out.ps out.pdf out.pcl | dd of=/dev/rsd1c obs=10240 2> /dev/null || exit 2; "
                "mkdir b; cd b; HOME=. /mnt/bin/b_write || exit 3; "
                "mkdir ../c; cd ../c; HOME=. /mnt/bin/b_write start")
        got = []
        need(simrun.pack(stage, stage + ".fs", "24m"), "cannot make the disk image")
        guest = simrun.start(stage + ".fs", ["-scsi1", disk])
        need(guest is not None, "the emulator did not start")
        try:
            rc = simrun.run(guest, cmd, 900, got.append)
        finally:
            simrun.stop(guest)
        out = b"".join(got).decode(errors="replace").replace("\r", "")
        with open(os.path.join(d, "out.txt"), "w") as f:
            f.write(out)
        need(rc == 0, "status %d in the guest:\n%s" % (rc, out))
        with tarfile.open(disk, "r:") as t:
            for name in ("out.ps", "out.pdf", "out.pcl"):
                with open(os.path.join(d, name), "wb") as f:
                    f.write(t.extractfile(name).read())
        real = [int(t) for t in re.findall(r"TOOK (\d+)", out)]
        need(len(real) == 3, "no times in:\n" + out)
        for t, what in zip(real, ("PostScript", "PDF", "PCL")):
            self.row("the report as %s, a page" % what, t / PAGES * MHZ * 1e6, 16e6)
        self.budgets(out)
        for name in ("out.ps", "out.pdf", "out.pcl"):
            same(os.path.join(d, name), os.path.join(ref, name))
        return "the files are those of the host; %d s, %d s and %d s for %d pages, start included" % (
            real[0], real[1], real[2], PAGES)

    def row(self, what, cycles, budget, nbytes=None, most=None):
        """budget None: shown for information."""
        ok = None if budget is None else cycles <= budget and (most is None or nbytes <= most)
        self.table.append((what, cycles, budget, nbytes, most, ok))

    def batches(self, what, budget, rest):
        """The rows of typing are medians of batches of 10 keys: a stall of the
        system in one batch does not decide, but it is shown, and more than one
        batch in five over the budget is a cost of our own. The File menu is
        opened seven times: there a batch is one opening."""
        m = re.match(r"\s+mean +(\d+) cycles, worst batch (\d+), (\d+) of (\d+) over budget", rest)
        if m is None:
            return
        mean, worst, over, n = map(int, m.groups())
        self.table.append(("  its mean; %d of %d batches over, worst %d K" % (over, n, worst // 1000),
                           mean, None, None, None, over * 5 <= n))

    def budgets(self, out):
        """Rows of the table from what b_write printed."""
        for line, what, budget, most in (
                ("type at the end of a line", "a character at the end of a line", 200e3, 16),
                ("the same, wrapping", "the same, lines wrapping", 200e3, 16),
                ("type within the first of 4 lines", "a character in the first of 4 lines", 200e3, None),
                ("type before 20 stand-ins in 4 lines", "a character before 20 stand-ins, 4 lines", 200e3, None),
                ("type before 20 stand-ins in a line", "a character before 20 stand-ins, 1 line", 200e3, None),
                ("open the File menu", "the File menu", 1.2e6, 600),
                ("open in Write, on the screen", "open 100 KB", 8e6, None),
                ("find at the end of 250 KB", "find at the end of 250 KB", 12e6, None),
                ("export one page as PostScript", "export of one page, PostScript", 16e6, None),
                ("export one page as PDF", "export of one page, PDF", 16e6, None)):
            m = re.search(re.escape(line) + r" +(\d+) cycles +(\d+) bytes", out)
            need(m, "b_write does not say: " + line)
            self.row(what, int(m.group(1)), budget, int(m.group(2)), most)
            self.batches(what, budget, out[m.end():])
        m = re.search(r"background page breaks .*mean +(\d+)", out)
        need(m, "b_write does not say: background page breaks")
        self.row("a slice of page breaks, mean", int(m.group(1)), 160e3)
        need(out.count("the lock names its holder then: yes") == 2,
             "a document was on the screen before its journal was locked and said who holds it")
        for line, what in (
                ("the first key after opening", "  then the first key"),
                ("longest wait in the second after it", "  then the longest idle slice"),
                ("open in Write, at the start of a session", "open 100 KB, memory not resident"),
                ("close it unchanged", "close it unchanged")):
            m = re.search(re.escape(line) + r" +(\d+) cycles", out)
            need(m, "b_write does not say: " + line)
            self.row(what, int(m.group(1)), None)
        # They belong below the row of opening.
        at = next(i for i, r in enumerate(self.table) if r[0] == "open 100 KB") + 1
        self.table[at:at] = self.table[-4:]
        del self.table[-4:]

    # ---- (c) ----
    def leg_dos(self):
        ref = self.reference()
        d = self.clean("dos")
        for f, to in ((os.path.join(self.build, "dos", "gus.exe"), "GUS.EXE"),
                      (os.path.join(DATA, "report.gw"), "REPORT.GW"),
                      (os.path.join(DATA, "report.gss"), "REPORT.GSS")):
            shutil.copy(f, os.path.join(d, to))
        emu = os.environ.get("EMU2") or os.path.join(TOP, ".tools", "emu2", "emu2")
        env = dict(self.env(d), EMU2_DRIVE_C=d, EMU2_DEFAULT_DRIVE="C", EMU2_CWD="C:\\")
        for fmt, name in (("ps", "OUT.PS"), ("pdf", "OUT.PDF"), ("pcl", "OUT.PCL"),
                          ("text", "OUT.PRN")):
            rc, out = sh([emu, "GUS.EXE", "write", "--export", fmt, "--date", DATE, "-o", name,
                          "REPORT.GW"], cwd=d, env=env, stdin=subprocess.DEVNULL, timeout=300)
            real = {f.upper(): f for f in os.listdir(d)}.get(name)
            need(rc == 0 and real, "GUS.EXE --export %s: %d %s" % (fmt, rc, out))
            same(os.path.join(d, real), os.path.join(ref, name.lower()))
        return "PostScript, PDF, PCL and printer text are those of the host"

    # ---- (d) ----
    def leg_use(self):
        d = self.clean("use")
        os.mkdir(os.path.join(d, ".gus"))
        with open(os.path.join(d, ".gus", "gus.ini"), "w") as f:
            f.write("home.dir=.\n")            # Save As begins here and not in ~/gus
        steps = [
            (("GUS Desk", "Recent documents"), b"\x0e"),
            (("New Document", "Write"), b"\r"),
            (("Untitled 1", "INS"), b"Gate report"),
            ("Gate report", b"\0331"),                  # heading 1
            ("GATE REPORT", b"\r"),
            (("GATE REPORT", "Par   2"), b"\033pThis paragraph was typed at the gate, and it is "
                                         b"long enough to go on in a second line."),
            ("second line", b"\033-"),                  # Save
            (("Save As", "File name"), b"gate.gw\r"),
            ("Saved gate.gw", b"\033f"),
            (("Export...", "Page Setup"), b"e"),
            (("PDF document", "Markdown", "gate.pdf"), b"\r"),   # PDF is the first choice
            ("Exported gate.pdf", b"\033x"),
        ]
        bad = smoke.on_pty([os.path.join(self.build, "host", "gus")], d, self.env(d), 24, steps,
                           False, 60)
        need(not bad, "the session did not go as planned")
        text = open(os.path.join(d, "gate.gw")).read()
        need(text.startswith("%gus write 1\n") and "@h1 Gate report\n@p This paragraph was typed at "
             "the gate, and it is long enough to go on in a second line.\n" in text,
             "gate.gw holds:\n" + text)
        pdf = os.path.join(d, "gate.pdf")
        rc, out = sh(["qpdf", "--check", pdf])
        need(rc == 0, "qpdf: " + out)
        check_pdf(pdf, 1)
        rc, out = sh(["pdftotext", "-layout", pdf, "-"])
        need("Gate report" in out and "typed at the gate" in out, "text of gate.pdf: " + out)
        return "typed, styled, saved, exported and left"

    def show_table(self):
        if not self.table:
            return
        print("\nCMMC-68 at %d MHz %26s %11s %7s %6s" % (MHZ, "cycles", "budget", "bytes", "most"))
        for what, cycles, budget, n, most, ok in self.table:
            print("  %-36s %9d %11s %7s %6s  %s" % (
                what, cycles, "" if budget is None else "%d" % budget,
                "" if n is None else n, "" if most is None else most,
                "" if ok is None else "ok" if ok else "OVER"))

def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    gate = Gate(sys.argv[1])
    os.makedirs(gate.dir, exist_ok=True)
    failed = 0
    for name in sys.argv[2:] or ("host", "cmmc", "dos", "use"):
        try:
            print("G1 %-5s ok: %s" % (name, getattr(gate, "leg_" + name)()), flush=True)
        except (Bad, OSError, subprocess.SubprocessError, tarfile.TarError) as e:
            failed += 1
            print("G1 %-5s FAILED: %s" % (name, e), flush=True)
    gate.show_table()
    print("\nG1: %s" % ("%d legs failed" % failed if failed else "all legs passed"))
    return 1 if failed else 0

if __name__ == "__main__":
    sys.exit(main())
