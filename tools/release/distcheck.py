#!/usr/bin/env python3
"""distcheck.py --version V BUILDDIR [--only dos|cmmc|host|src] -- uses the archives.

Unpacks each archive of BUILDDIR/dist (make dist) into a directory of its own
below BUILDDIR/dist-check and works with what is in it and nothing else:

    host   the program, on a pty here
    dos    GUS.EXE under emu2 ($EMU2), the unpacked directory being drive C
    cmmc   the program in NetBSD on the CMMC-68 emulator ($SIM, $NBIMAGE,
           $NBTOOLS as for the other rigs), started by "rungus"
    src    is built (make host) and asked for its version

A session opens the sample documents and the help, sees a misspelt word marked,
so that the dictionary is there, and leaves with the terminal in order. The
version must be V, SHA256SUMS must be right, and no path of the machine it was
built on may be in a program.
"""
import argparse, hashlib, os, re, select, shutil, subprocess, sys, tarfile, zipfile

from session import Failed, HERE, Pty, Session, TOP

sys.path.insert(1, os.path.join(TOP, "tools", "rig"))
import simrun

# What to open, and what must be on the screen then.
DOCS = (("report.gw", "The Garden in Its First Year"), ("budget.gc", "Garden budget 2026"),
        ("deck.gs", "The Garden Next Year"), ("contacts.grf", "Castellane"),
        ("calendar.grf", "Mon        Tue"), ("plan.grf", "Set up the tank"))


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
        s.run("file.open", where + (name.upper() if upper else name)).wait(text)
        s.settle()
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


class Check:
    def __init__(self, a):
        self.v, self.build = a.version, os.path.abspath(a.build)
        self.dist = os.path.join(self.build, "dist")

    def unpack(self, kind, name):
        """An empty directory with the archive in it."""
        d = os.path.join(self.build, "dist-check", kind)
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

    def dos(self):
        d = os.path.join(self.unpack("dos", "gus-%s-dos.zip" % self.v), "GUS")
        self.program(os.path.join(d, "GUS.EXE"))
        emu = os.path.abspath(os.environ.get("EMU2") or os.path.join(TOP, ".tools/emu2/emu2"))
        env = {"EMU2_DRIVE_C": d, "EMU2_DEFAULT_DRIVE": "C", "EMU2_CWD": "C:\\", "TERM": "xterm",
               "PATH": os.environ["PATH"], "HOME": d}
        session(Pty([emu, "GUS.EXE"], d, env, 80, 25), "dos", 25, "SAMPLES\\", True)
        self.says(subprocess.run([emu, "GUS.EXE", "--version"], cwd=d, env=env, capture_output=True,
                                 stdin=subprocess.DEVNULL, text=True).stdout)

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
    ap.add_argument("--only", choices=("host", "dos", "cmmc", "src"))
    ap.add_argument("build")
    a = ap.parse_args()
    c, bad = Check(a), 0
    for leg in (a.only,) if a.only else ("sums", "src", "host", "dos", "cmmc"):
        try:
            getattr(c, leg)()
            print("dist-check %-5s ok" % leg, flush=True)
        except (Failed, OSError, StopIteration) as e:
            print("dist-check %-5s FAILED: %s" % (leg, e), flush=True)
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main())
