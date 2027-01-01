#!/usr/bin/env python3
"""distcheck.py --version V --dist DIR BUILDDIR [--only dos|floppy|cmmc|host|src] -- uses the archives.

Unpacks each archive of DIR (make dist) into a directory of its own below
BUILDDIR/pkg/check and works with what is in it and nothing else:

    host   the program, on a pty here
    dos    GUS.EXE under emu2 ($EMU2), the unpacked directory being drive C
    floppy INSTALL.EXE under emu2 from the files in the disk images: all of GUS
           from each set, with one drive in which the disks are changed; GUS with
           Calc alone; and the floppies that Write runs from, made in two drives
           and in one. How many disks a set has does not matter. A drive of emu2
           is a directory without a size, which INSTALL is told by /S
    cmmc   the program in NetBSD on the CMMC-68 emulator ($SIM, $NBIMAGE,
           $NBTOOLS as for the other rigs), started by "rungus"
    src    is built (make host) and asked for its version

A session opens the sample documents, which must not cause a message, and the
help, sees a misspelt word marked, so that the dictionary is there, and leaves
with the terminal in order. The version must be V, SHA256SUMS must be right, and
no path of the machine it was built on may be in a program.
"""
import argparse, hashlib, os, re, select, shutil, subprocess, sys, tarfile, time, zipfile

sys.dont_write_bytecode = True          # nothing beside the sources
import floppy
from session import Failed, HERE, Pty, Session, TOP

sys.path.insert(1, os.path.join(TOP, "tools", "rig"))
import simrun

# What to open, and what must be on the screen then.
DOCS = (("report.gw", "The Garden in Its First Year"), ("budget.gc", "Garden budget 2026"),
        ("deck.gs", "The Garden Next Year"), ("contacts.grf", "Castellane"),
        ("calendar.grf", "Mon        Tue"), ("plan.grf", "Set up the tank"),
        ("notes/watering.gw", "In the evening only"))


class Guest:
    """The console of NetBSD in the emulator as a line for Session."""

    def __init__(self, image):
        self.guest = simrun.start(image)
        if self.guest is None:
            raise Failed("the emulator does not start")
        self.fd = self.guest[1]
        self.end, self.code, self.left = re.compile(rb"GUS-END-(\d+)\r\n"), None, b""
        self.expect(b"login: ", b"root\r")
        self.expect(b"assword:", b"root\r")
        self.expect(b"# ", b"mount /dev/sd0c /mnt; sh /mnt/session\r")
        self.expect(b"GUS-BEGIN\r\n", b"")

    def expect(self, text, answer):
        got = b""
        while text not in got:
            if not select.select([self.fd], [], [], 120)[0]:
                raise Failed("NetBSD does not say %r but %r" % (text, got[-300:]))
            got += os.read(self.fd, 4096)
        os.write(self.fd, answer)
        self.left = got.split(text, 1)[1] if not answer else b""

    def read(self, secs):
        if self.code is not None:
            return None
        if select.select([self.fd], [], [], secs)[0]:
            self.left += os.read(self.fd, 65536)
        m = self.end.search(self.left)
        if m:
            self.code = int(m.group(1))
            data, self.left = self.left[:m.start()], b""
            return data
        # What may be the start of the mark waits.
        i = self.left.rfind(b"GUS-END-")
        if i < 0:
            i = len(self.left)
            i -= next((n for n in range(7, 0, -1) if self.left.endswith(b"GUS-END-"[:n])), 0)
        data, self.left = self.left[:i], self.left[i:]
        return data

    def write(self, data):
        os.write(self.fd, data)

    def status(self):
        return self.code

    def close(self):
        simrun.stop(self.guest)


def use(s, where, upper):
    """Opens the documents one after the other in one session."""
    s.wait("GUS Desk", "Recent documents").settle()
    for name, text in DOCS:
        s.run("file.open", where + (name.upper().replace("/", "\\") if upper else name)).wait(text)
        s.settle()
        if re.search(r"<\s*OK\s*>", s.screen.text()):
            s.fail("%s does not open without a message" % name)
    s.run("desk.home").wait("Recent documents")
    s.key("Help").wait("The Home Window")       # gus.hlp
    s.run("window.close").wait("Recent documents", gone="Help: ")
    s.run("file.new").wait("New Document").key("Enter").wait("INS")
    s.type("A wrod is wrong.").run("edit.top").run("spell.check").wait("wrod", "Ignore")
    s.key("Esc")
    s.line.write(b"\033x")
    s.wait("Save the changes").line.write(b"n")
    s.ended()


def session(line, term, rows, where, upper, **more):
    s = Session(line, term, 80, rows, **more)
    try:
        use(s, where, upper)
    finally:
        line.close()


def part_of_it(s):
    """GUS without most of its modules: nothing may call what is not there."""
    s.wait("GUS Desk", "Recent documents").settle()
    for name, text in (("report.gw", "The Garden in Its First Year"), ("budget.gc", "Garden budget 2026"),
                       ("plan.grf", "%gus rec"), ("deck.gs", "%gus show")):
        s.run("file.open", "SAMPLES\\" + name.upper()).wait(text).settle()
    s.run("desk.home").wait("Recent documents").settle()
    s.run("file.new").wait("New Document").key("Esc").settle()
    if "Slides" in s.screen.text() or "Calendar" in s.screen.text():
        raise Failed("the home window offers modules that are not there")
    s.line.write(b"\033x")
    s.ended()


class Check:
    def __init__(self, a):
        self.v, self.build = a.version, os.path.abspath(a.build)
        self.dist = os.path.abspath(a.dist)

    def unpack(self, kind, name):
        """An empty directory with the archive in it."""
        d = os.path.join(self.build, "pkg", "check", kind)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        name = os.path.join(self.dist, name)
        if name.endswith(".zip"):
            with zipfile.ZipFile(name) as z:
                z.extractall(d)
        else:
            with tarfile.open(name) as t:
                t.extractall(d, filter="tar")
        return d

    def sums(self):
        with open(os.path.join(self.dist, "SHA256SUMS")) as f:
            for line in f:
                want, name = line.split()
                with open(os.path.join(self.dist, name), "rb") as g:
                    if hashlib.sha256(g.read()).hexdigest() != want:
                        raise Failed("%s is not what SHA256SUMS says" % name)

    def program(self, path):
        with open(path, "rb") as f:
            data = f.read()
        for p in (os.path.dirname(TOP), os.path.expanduser("~")):
            if len(p) > 4 and p.encode() in data:
                raise Failed("%s has the path %s in it" % (os.path.basename(path), p))

    def says(self, text):
        want = "GUS " + self.v
        if want not in text.replace("\r", "").split("\n"):
            raise Failed("gus --version says %r, not %r" % (text.strip(), want))

    def host(self):
        name = next(n for n in os.listdir(self.dist) if "-host-" in n)
        d = os.path.join(self.unpack("host", name), name[:-len(".tar.gz")])
        self.program(os.path.join(d, "bin", "gus"))
        env = {"HOME": os.path.join(d, "home"), "PATH": os.environ["PATH"], "TERM": "xterm", "TZ": "UTC"}
        os.mkdir(env["HOME"])
        run = os.path.join(d, "rungus")
        session(Pty([run], d, env), "xterm", 24, "share/examples/gus/", False)
        self.says(subprocess.run([run, "--version"], env=env, capture_output=True, text=True).stdout)

        # install.sh (AD-1): into a root of its own; started by a link, found in PATH.
        root = os.path.join(d, "root")
        script = [os.path.join(d, "install.sh"), "-p", "/opt/gus", "-d", root]
        subprocess.run(script, check=True, capture_output=True)
        subprocess.run(script, check=True, capture_output=True)     # over an older one
        own = os.path.join(root, "opt/gus/bin/guscalc.keep")
        open(own, "w").close()
        env["PATH"] = os.path.join(root, "opt/gus/bin") + ":" + env["PATH"]
        for p, _, l in os.walk(root):
            for n in l:
                if os.lstat(os.path.join(p, n)).st_mode & 0o6000:
                    raise Failed("%s is setuid or setgid" % n)
        s = Session(Pty(["guswrite", "share/examples/gus/report.gw"], d, env), "xterm", 80, 24)
        try:
            s.wait("The Garden in Its First Year").settle().key("Help").wait("Help: ")
            s.run("window.close").leave()
        finally:
            s.line.close()
        subprocess.run(script + ["-u"], check=True, capture_output=True)
        left = [n for _, _, l in os.walk(root) for n in l]
        if left != ["guscalc.keep"]:
            raise Failed("install.sh -u leaves %s" % left)

    def dos(self):
        d = os.path.join(self.unpack("dos", "gus-%s-dos.zip" % self.v), "GUS")
        self.program(os.path.join(d, "GUS.EXE"))
        emu = os.path.abspath(os.environ.get("EMU2") or os.path.join(TOP, ".tools/emu2/emu2"))
        env = {"EMU2_DRIVE_C": d, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\", "TERM": "xterm",
               "PATH": os.environ["PATH"], "HOME": d}
        session(Pty([emu, "GUS.EXE"], d, env, 80, 25), "dos", 25, "SAMPLES\\", True)
        self.says(subprocess.run([emu, "GUS.EXE", "--version"], cwd=d, env=env, capture_output=True,
                                 stdin=subprocess.DEVNULL, text=True).stdout)

    def disks(self, size):
        """The disks of a set, as {name: bytes} each."""
        out = []
        while True:
            name = os.path.join(self.dist, "gus-%s-dos-%s-disk%d.img" % (self.v, size, len(out) + 1))
            if not os.path.exists(name):
                break
            with open(name, "rb") as f:
                out.append(floppy.read_image(f.read()))
        if not out or ("GUSDISKS %d\r\n" % len(out)).encode() not in out[0]["INSTALL.LST"]:
            raise Failed("the set of %s has other disks than INSTALL.LST says" % size)
        return out

    def small(self, disks):
        """The same files on disks of 360 KB, so that some go over several."""
        items, parts, plain = [], [], {n: disks[0][n] for n in ("INSTALL.EXE", "README.TXT")}
        for line in disks[0]["INSTALL.LST"].decode().split("\r\n")[1:]:
            if line.startswith("*"):
                parts.append(tuple(line[1:].split(" ", 1)))
            elif line:
                disk, name, to, size, part, uses = line.split()
                data = disks[int(disk) - 1][name]
                if disk[0] == "+":
                    last = items.pop()
                    data, size = last.data.bytes + data, last.data.size
                items.append(floppy.Item(to, floppy.Packed(data, int(size)), part, uses))
        d = floppy.DISKS["360"]
        made = floppy.install_set(items, parts, plain, "360")
        if b"\r\n+" not in made[0]["INSTALL.LST"]:
            raise Failed("no file goes over two disks of 360 KB: this is no test any more")
        return [floppy.read_image(d.image(files, "TEST %d" % k, 1000000000)) for k, files in enumerate(made)]

    def floppy(self):
        """LT-7. A and B are drives, C is the hard disk."""
        top = os.path.join(self.build, "pkg", "check", "floppy")
        shutil.rmtree(top, ignore_errors=True)
        emu = os.path.abspath(os.environ.get("EMU2") or os.path.join(TOP, ".tools/emu2/emu2"))
        drive = {k: os.path.join(top, k) for k in "abcde"}
        env = {"TERM": "xterm", "PATH": os.environ["PATH"], "HOME": top, "EMU2_DEFAULT_DRIVE": "C",
               "EMU2_CWD": "C:\\"}
        env.update({"EMU2_DRIVE_" + k.upper(): d for k, d in drive.items()})
        with zipfile.ZipFile(os.path.join(self.dist, "gus-%s-dos.zip" % self.v)) as z:
            whole = {n[4:]: z.read(n) for n in z.namelist()}
        built = os.path.join(self.build, "pkg", "dos")
        overlays = [n for n in os.listdir(built) if n.endswith(".OVL")]
        for n in ["GUS.EXE"] + overlays:
            with open(os.path.join(built, n), "rb") as f:
                whole[n] = f.read()

        def insert(k, files):
            shutil.rmtree(drive[k], ignore_errors=True)
            os.makedirs(drive[k])
            for name, data in files.items():
                with open(os.path.join(drive[k], name), "wb") as f:
                    f.write(data)

        def put_away(k, n):
            """Takes the disk out of a drive, and puts an empty one in."""
            kept = os.path.join(top, "made%d" % n)
            shutil.rmtree(kept, ignore_errors=True)
            shutil.move(drive[k], kept)
            insert(k, {})
            return kept

        def files(d):
            # emu2 makes files with names in small letters.
            return sorted(os.path.relpath(os.path.join(p, n), d).upper() for p, _, l in os.walk(d) for n in l)

        def at(d, n):
            return next(p for p in (os.path.join(d, n), os.path.join(d, n.lower())) if os.path.exists(p))

        def same(d, names):
            """These files and no others, as they were before they were packed."""
            if files(d) != sorted(names):
                raise Failed("there are other files: %s" % sorted(set(files(d)) ^ set(names)))
            for n in names:
                with open(at(d, n), "rb") as f:
                    if f.read() != whole[n]:
                        raise Failed("%s is not what it was before it was packed" % n)

        def install(disks, *args, made=None, fails=None):
            """INSTALL from drive A. Returns how often a disk was asked for. made: a list
            that gets the floppies it makes in drive D: the directories they are put
            away in when it asks for the next one. The first time the old one is left
            in the drive, which it has to notice. fails: what it says then."""
            insert("a", disks[0])
            line, text, asked = Pty([emu, os.path.join(drive["a"], "INSTALL.EXE")] + list(args),
                                    drive["c"], env, 80, 25), "", 0
            wanted = 0
            try:
                end = time.time() + 600
                while True:
                    data = line.read(1)
                    if data is None:
                        break
                    text += data.decode("latin-1")
                    m = re.findall(r"Insert GUS disk (\d+) of (\d+) and press Enter[^\]]*\] ", text)
                    if len(m) > asked:
                        asked = len(m)
                        if int(m[-1][1]) != len(disks) or asked > 3 * len(disks):
                            raise Failed("INSTALL asks for disk %s of %s" % m[-1])
                        insert("a", disks[int(m[-1][0]) - 1])
                        line.write(b"\r")
                    m = re.findall(r"Insert disk (\d+) of \d+ in D: and press Enter; Esc stops ", text)
                    if len(m) > wanted:
                        wanted = len(m)
                        if made is None or wanted > 2 * int(m[-1]):
                            raise Failed("INSTALL asks for a floppy: %s" % text[-600:])
                        if wanted % 2 == 0:
                            if "That is disk %d" % (int(m[-1]) - 1) not in text:
                                raise Failed("INSTALL does not see that the disk was not changed")
                            made.append(put_away("d", len(made) + 1))
                        line.write(b"\r")
                    if time.time() > end:
                        raise Failed("INSTALL does not end: %s" % text[-600:])
                if fails:
                    if not line.status() or fails not in " ".join(text.split()):
                        raise Failed("INSTALL %s does not say %r: %s" % (" ".join(args), fails, text[-600:]))
                elif line.status():
                    raise Failed("INSTALL %s: %s" % (" ".join(args), text[-600:]))
            finally:
                line.close()
            return asked

        def gus(d, cwd, *args, **more):
            return Pty([emu, at(d, "GUS.EXE")] + list(args), d, dict(env, EMU2_CWD=cwd, **more), 80, 25)

        insert("b", {})
        os.makedirs(drive["c"])
        sets = {size: self.disks(size) for size in ("144", "720")}
        for size, disks in sets.items():
            d = floppy.DISKS[size]
            print("  %s: %d disks, free %s" % (size, len(disks), ", ".join(
                str(d.room - sum(d.used(len(x)) for x in k.values())) for k in disks)))
        sets["360"] = self.small(sets["720"])

        # Everything from each set, with one drive.
        for size, disks in sets.items():
            name = "GUS" + size
            asked = install(disks, "/Y", "C:\\" + name)
            same(at(drive["c"], name), whole)
            print("  %s: all of it installed, disks changed %d times" % (size, asked), flush=True)
            if asked != len(disks) - 1:
                raise Failed("a disk was asked for more than once")
        d = at(drive["c"], "GUS144")
        got = subprocess.run((emu, at(d, "GUS.EXE"), "--version"), cwd=d, env=env, capture_output=True,
                             stdin=subprocess.DEVNULL, timeout=300, text=True)
        self.says(got.stdout)
        session(gus(d, "C:\\GUS144"), "dos", 25, "SAMPLES\\", True)

        # Two drives, and Calc alone: the others are not to be seen, and their files are texts.
        insert("b", {n: x for k in sets["720"][1:] for n, x in k.items()})
        if install(sets["720"][:1], "/M:CALC,SAMPLES", "/2:B:", "C:\\SMALL"):
            raise Failed("INSTALL /2:B: does not look in drive B")
        d = at(drive["c"], "SMALL")
        if "CALC.OVL" not in files(d) or "PLAN.OVL" in files(d):
            raise Failed("INSTALL /M:CALC has copied %s" % files(d))
        got = subprocess.run((emu, at(d, "GUS.EXE"), "--help"), cwd=d, env=env, capture_output=True,
                             stdin=subprocess.DEVNULL, timeout=300, text=True).stdout
        if "  calc " not in got or "  plan " in got or "  dump " in got:
            raise Failed("gus --help with Calc alone: %s" % got)
        s = Session(gus(d, "C:\\SMALL"), "dos", 80, 25)
        try:
            part_of_it(s)
        finally:
            s.line.close()

        # Write from floppies: in two drives (d and e here), and made in one; one disk, if
        # all fits there, or two: program and data. What does not fit is refused.
        bat = {}
        for n in "WRITE.BAT", "WRITE1.BAT":
            with open(os.path.join(HERE, "data", n), "rb") as f:
                bat[n] = f.read().replace(b"\n", b"\r\n")
        program, data = {"GUS.EXE", "MORE.OVL"} & set(whole), {"GUS.HLP", "ENGLISH.GSD"}
        for size in "144", "720":
            disk = floppy.DISKS[size]
            kb = "/S:%s" % {"144": 1440}.get(size, size)
            left = lambda names, b: disk.room - len(bat[b]) // 1024 * 1024 - 1024 - sum(
                disk.used(len(whole[n])) for n in names)
            one, two = left(program | data, "WRITE1.BAT"), (left(program, "WRITE.BAT"), left(data, "WRITE.BAT") + 1024)
            print("  Write from floppies of %s: free on one %d, on two %d and %d" % ((size, one) + two))
            for k in "de":
                insert(k, {})
            if one < 0 and min(two) < 0:
                install(sets[size], "/F:D:", kb, fails="the program does not fit on a floppy of this size")
                if files(drive["d"]):
                    raise Failed("INSTALL /F has begun what it cannot end: %s" % files(drive["d"]))
                print("  Write from floppies of %s: does not fit, and INSTALL says so" % size)
                continue
            made = []
            whole["WRITE.BAT"] = bat["WRITE1.BAT" if one >= 0 else "WRITE.BAT"]
            install(sets[size], "/F:D:", kb, made=made)
            made.append(put_away("d", len(made) + 1))
            names = [program | data] if one >= 0 else [program, data]
            names[0] = names[0] | {"WRITE.BAT"}
            if len(made) != len(names):
                raise Failed("INSTALL /F has made %d disks, not %d" % (len(made), len(names)))
            for d, n in zip(made, names):
                same(d, n)
            print("  Write from floppies of %s: %d made in one drive" % (size, len(made)))
            self.write_on(made, gus)
            if min(two) >= 0:
                whole["WRITE.BAT"] = bat["WRITE.BAT"]
                install(sets[size], "/F:D:,E:")
                same(drive["d"], program | {"WRITE.BAT"})
                same(drive["e"], data)
                self.write_on([drive["d"], drive["e"]], gus)
                print("  Write from floppies of %s: 2 made in two drives" % size, flush=True)

    def write_on(self, disks, gus):
        """A session of Write with these disks in A and B, as WRITE.BAT starts it."""
        shutil.copy(os.path.join(TOP, "samples", "report.gw"), os.path.join(disks[-1], "REPORT.GW"))
        letter = "AB"[len(disks) - 1]
        drives = {"EMU2_DRIVE_A": disks[0], "EMU2_DRIVE_B": disks[-1], "EMU2_DEFAULT_DRIVE": letter}
        args = ["write", "REPORT.GW"] + (["--", "GUSLIB=B:\\", "GUSHOME=B:\\"] if len(disks) > 1 else [])
        s = Session(gus(disks[0], letter + ":\\", *args, **drives), "dos", 80, 25)
        try:
            s.wait("The Garden in Its First Year").settle()
            s.key("Help").wait("Help: ").run("window.close").wait("The Garden", gone="Help: ")
            s.run("edit.bottom").type("A wrod is wrong.").run("file.save").wait("Saved")
            s.run("spell.check").wait("Go on from the beginning").key("Enter").wait("Millbrook", "Ignore")
            s.key("Esc")
            s.run("file.export", "OUT.PDF").settle(3)       # MORE.OVL, beside GUS.EXE
            s.line.write(b"\033x")
            s.ended()
        finally:
            s.line.close()
        pdf = [n for n in os.listdir(disks[-1]) if n.upper() == "OUT.PDF"]
        with open(os.path.join(disks[-1], (pdf + ["OUT.PDF"])[0]), "rb") as f:
            if not f.read().rstrip().endswith(b"%%EOF"):
                raise Failed("the PDF file is not whole")

    def cmmc(self):
        name = "gus-%s-cmmc68-netbsd" % self.v
        d = self.unpack("cmmc", name + ".tar.gz")
        self.program(os.path.join(d, name, "bin", "gus"))
        os.mkdir(os.path.join(d, "home"))
        with open(os.path.join(d, "session"), "w") as f:
            f.write("cd /mnt/%s\necho GUS-BEGIN\nHOME=/mnt/home TERM=vt100 ./rungus\nrc=$?\n"
                    "./rungus --version\necho GUS-END-$rc\n" % name)
        if not simrun.pack(d, d + ".fs"):
            raise Failed("no disk image")
        line = Guest(d + ".fs")
        s = Session(line, "vt100", quiet=1, patience=240)
        try:
            use(s, "share/examples/gus/", False)
        finally:
            line.close()
        self.says(s.screen.text())

    def src(self):
        d = os.path.join(self.unpack("src", "gus-%s-src.tar.gz" % self.v), "gus-" + self.v)
        env = {k: v for k, v in os.environ.items() if not k.startswith(("MAKE", "MFLAGS"))}
        r = subprocess.run(["make", "-j%d" % (os.cpu_count() or 1), "release-host"], cwd=d,
                           env=env, capture_output=True, text=True)
        if r.returncode:
            raise Failed("the sources do not build:\n" + r.stderr[-2000:])
        self.says(subprocess.run([os.path.join(d, "build/release/gus"), "--version"],
                                 env={"HOME": d}, capture_output=True, text=True).stdout)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", required=True)
    ap.add_argument("--dist", required=True, help="where the archives are: dist/V")
    ap.add_argument("--only", choices=("host", "dos", "floppy", "cmmc", "src"))
    ap.add_argument("build")
    a = ap.parse_args()
    c, bad = Check(a), 0
    for leg in (a.only,) if a.only else ("sums", "src", "host", "dos", "floppy", "cmmc"):
        try:
            getattr(c, leg)()
            print("dist-check %-5s ok" % leg, flush=True)
        except (Failed, OSError, StopIteration) as e:
            print("dist-check %-5s FAILED: %s" % (leg, e), flush=True)
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main())
