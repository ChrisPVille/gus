#!/usr/bin/env python3
"""dist.py --version V --arch A --strip TOOL --watcom DIR --netbsd DIR BUILDDIR

Makes the archives of a release in BUILDDIR/dist (make dist):

    gus-V-dos.zip                  GUS.EXE and what it needs, names in 8.3
    gus-V-cmmc68-netbsd.tar.gz     the static program for the CMMC-68
    gus-V-host-A.tar.gz            the program for this kind of machine
    gus-V-src.tar.gz               the sources, from git
    SHA256SUMS

The same files give the same bytes: times are those of the commit, owners and
order are fixed.
"""
import argparse, gzip, hashlib, io, os, subprocess, sys, tarfile, time, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
SAMPLES = ("report.gw", "budget.gc", "deck.gs", "contacts.grf", "calendar.grf", "plan.grf")
FLOPPIES = (("720 KB", 713 * 1024), ("1.44 MB", 2847 * 512))    # room for files
# What a PC's character set lacks.
PLAIN = str.maketrans({"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"', "\u2013": "-",
                       "\u2014": "-", "\u00a9": "(C)", "\u2026": "..."})


def read(*path):
    with open(os.path.join(TOP, *path), "rb") as f:
        return f.read()


def git(*args):
    return subprocess.run(("git", "-C", TOP) + args, capture_output=True, text=True, check=True).stdout.strip()


class Maker:
    def __init__(self, a):
        self.v, self.b = a.version, os.path.abspath(a.build)
        self.a = a
        self.out = os.path.join(self.b, "dist")
        self.when = int(git("log", "-1", "--format=%ct"))
        dirty = " with uncommitted changes" if git("status", "--porcelain", "--untracked-files=no") else ""
        self.commit = git("rev-parse", "--short=12", "HEAD") + dirty
        if dirty:
            print("dist: NOT A RELEASE: the tree has uncommitted changes", file=sys.stderr)

    def built(self, *path):
        return read(self.b, *path)

    def text(self, data, **more):
        """Fills in a file of data/."""
        s = data.decode()
        for k, v in dict(more, VERSION=self.v, COMMIT=self.commit).items():
            s = s.replace("@%s@" % k, str(v))
        return s.encode()

    # ---- DOS ----
    def dos(self):
        def crlf(data):
            s = data.decode("utf-8").replace("\r\n", "\n").translate(PLAIN)
            return s.replace("\n", "\r\n").encode("cp437")
        f = {"GUS.EXE": self.built("dos", "gus.exe"), "GUS.HLP": self.built("gen", "gus.hlp"),
             "ENGLISH.GSD": self.built("gen", "english.gsd"),
             "COPYING.TXT": crlf(read("COPYING")), "LICENSES.TXT": crlf(read("docs/LICENSES.md")),
             "WATCOM.TXT": crlf(read(self.a.watcom, "license.txt")),
             "SCOWL.TXT": crlf(read("res/dict/COPYRIGHT")),
             "TESTING.TXT": crlf(read("docs/TESTING.md")), "FEEDBACK.TXT": crlf(read("docs/FEEDBACK.md")),
             "RELNOTES.TXT": crlf(read("docs/RELEASE-%s.md" % self.v)),
             "SAMPLES/GUS.INI": crlf(read(HERE, "data", "gus.ini"))}
        for n in SAMPLES:
            f["SAMPLES/" + n.upper()] = read("samples", n)
        for n in sorted(os.listdir(os.path.join(TOP, "samples", "notes"))):
            f["SAMPLES/NOTES/" + n.upper()] = read("samples/notes", n)
        size = sum((len(d) + 1023) // 1024 for d in f.values()) + 4
        f["README.TXT"] = crlf(self.text(read(HERE, "data", "README.dos"), SIZE=size))
        for n in f:
            for part in n.split("/"):
                base, _, ext = part.partition(".")
                if len(base) > 8 or len(ext) > 3 or "." in ext:
                    sys.exit("dist: %s is no name for DOS" % n)
        name = os.path.join(self.out, "gus-%s-dos.zip" % self.v)
        with zipfile.ZipFile(name, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for n in sorted(f):
                i = zipfile.ZipInfo("GUS/" + n, time.gmtime(self.when)[:6])
                i.compress_type, i.create_system, i.external_attr = zipfile.ZIP_DEFLATED, 0, 0x20
                z.writestr(i, f[n])
        packed = os.path.getsize(name)
        need = sum(len(f[n]) for n in ("GUS.EXE", "GUS.HLP", "ENGLISH.GSD"))
        for floppy, room in FLOPPIES:
            print("  %s floppy: the archive: %s; program, help and dictionary: %s; all files: %s" % (
                (floppy,) + tuple("fits" if n <= room else "does not fit"
                                  for n in (packed, need, size * 1024))))
        return name, sum(map(len, f.values()))

    # ---- Unix ----
    def unix(self, tail, target, program, licences):
        d = "gus-%s-%s/" % (self.v, tail)
        f = {"bin/gus": program, "share/gus/gus.hlp": self.built("gen", "gus.hlp"),
             "share/gus/english.gsd": self.built("gen", "english.gsd"),
             "README": self.text(read(HERE, "data", "README.unix"), TARGET=target),
             "COPYING": read("COPYING"),
             "rungus": b"#!/bin/sh\n# Starts GUS from where this archive was unpacked.\n"
                       b'd=$(cd "${0%/*}" && pwd)\n'
                       b'GUSLIB=${GUSLIB:-$d/share/gus}; export GUSLIB\nexec "$d/bin/gus" "$@"\n',
             "share/examples/gus/gus.ini": read(HERE, "data", "gus.ini")}
        doc = "share/doc/gus/"
        for n in ("TESTING.md", "FEEDBACK.md", "LICENSES.md", "RELEASE-%s.md" % self.v):
            f[doc + n] = read("docs", n)
        f[doc + "licenses/scowl.txt"] = read("res/dict/COPYRIGHT")
        for n, data in licences.items():
            f[doc + "licenses/" + n] = data
        for n in SAMPLES:
            f["share/examples/gus/" + n] = read("samples", n)
        for n in os.listdir(os.path.join(TOP, "samples", "notes")):
            f["share/examples/gus/notes/" + n] = read("samples/notes", n)
        name = os.path.join(self.out, d[:-1] + ".tar.gz")
        # Directories, too: some versions of tar make them for root only.
        dirs = {n[:i] for n in f for i, c in enumerate(n) if c == "/"} | {""}
        with self.gzip(name) as g, tarfile.open(fileobj=g, mode="w", format=tarfile.USTAR_FORMAT) as t:
            for n in sorted(dirs | set(f)):
                i = tarfile.TarInfo((d + n).rstrip("/"))
                i.mtime, i.uname, i.gname = self.when, "root", "root"
                i.mode = 0o755 if n in dirs or n in ("bin/gus", "rungus") else 0o644
                if n in dirs:
                    i.type = tarfile.DIRTYPE
                    t.addfile(i)
                else:
                    i.size = len(f[n])
                    t.addfile(i, io.BytesIO(f[n]))
        return name, sum(map(len, f.values()))

    def gzip(self, name):
        return gzip.GzipFile(name, "wb", 9, mtime=self.when)

    def cmmc(self):
        gus = os.path.join(self.b, "release", "cmmc", "gus")
        subprocess.run([self.a.strip, "-o", gus + ".stripped", gus], check=True)
        notices = subprocess.run([sys.executable, os.path.join(HERE, "notices.py"), gus + ".map",
                                  self.a.netbsd], capture_output=True, check=True).stdout
        return self.unix("cmmc68-netbsd", "NetBSD on the CMMC-68 (68010); it is linked statically",
                         read(gus + ".stripped"), {"netbsd.txt": notices})

    def host(self):
        return self.unix("host-" + self.a.arch, "%s; it needs %s" % (self.a.arch, self.libc()),
                         self.built("release", "gus"), {})

    def libc(self):
        """The oldest C library that the program for this host runs with."""
        import re
        got = re.findall(rb"GLIBC_(\d+)\.(\d+)", self.built("release", "gus"))
        return "GNU libc %d.%d or later" % max((int(a), int(b)) for a, b in got) if got \
            else "the C library of the system it was built on"

    def src(self):
        name = os.path.join(self.out, "gus-%s-src.tar.gz" % self.v)
        tar = subprocess.run(["git", "-C", TOP, "archive", "--format=tar",
                              "--prefix=gus-%s/" % self.v, "HEAD"], capture_output=True, check=True).stdout
        with self.gzip(name) as g:
            g.write(tar)
        return name, len(tar)


def main():
    ap = argparse.ArgumentParser()
    for o in ("version", "arch", "strip", "watcom", "netbsd"):
        ap.add_argument("--" + o, required=True)
    ap.add_argument("build")
    m = Maker(ap.parse_args())
    os.makedirs(m.out, exist_ok=True)
    for n in os.listdir(m.out):
        if n.startswith("gus-") or n == "SHA256SUMS":
            os.remove(os.path.join(m.out, n))
    sums = ""
    for make in (m.dos, m.cmmc, m.host, m.src):
        name, size = make()
        with open(name, "rb") as f:
            data = f.read()
        sums += "%s  %s\n" % (hashlib.sha256(data).hexdigest(), os.path.basename(name))
        print("%-42s %9d bytes, unpacked %9d" % (os.path.basename(name), len(data), size))
    with open(os.path.join(m.out, "SHA256SUMS"), "w") as f:
        f.write(sums)


if __name__ == "__main__":
    main()
