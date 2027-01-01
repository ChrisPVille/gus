#!/usr/bin/env python3
"""dist.py --version V --arch A --strip TOOL --watcom DIR --netbsd DIR --out DIR BUILDDIR

Makes the archives of a release from BUILDDIR in the directory --out (make dist),
which has to end in /V and is emptied first:

    gus-V-dos.zip                  GUS.EXE and what it needs, names in 8.3
    gus-V-dos-144-diskN.img        floppies of 1.44 MB with INSTALL.EXE, as many
    gus-V-dos-720-diskN.img        as are needed, and the same for 720 KB
    gus-V-cmmc68-netbsd.tar.gz     the static program for the CMMC-68
    gus-V-host-A.tar.gz            the program for this kind of machine
    gus-V-src.tar.gz               the sources, from git
    SHA256SUMS

The same files give the same bytes: times are those of the commit, owners and
order are fixed.
"""
import argparse, gzip, hashlib, io, os, re, shutil, subprocess, sys, tarfile, time, zipfile

sys.dont_write_bytecode = True          # nothing beside the sources
import floppy

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
SAMPLES = ("report.gw", "budget.gc", "deck.gs", "contacts.grf", "calendar.grf", "plan.grf")
# The parts that INSTALL.EXE asks for: overlay files with a question. Which others a
# module needs is in src/res/core.grc (overlays()).
PARTS = (("CALC", "Calc, the spreadsheet?"), ("SHOW", "Show, slides?"),
         ("NOTES", "Notes?"), ("CARDS", "Cards, contacts?"), ("CAL", "Cal, the calendar?"),
         ("PLAN", "Plan, tasks?"), ("TERM", "Term, the terminal?"),
         ("MORE", "PDF files, and hyphenation in print?"),
         ("TOOLS", "Packets for other PCs, and repair tools?"),
         ("SAMPLES", "Sample documents?"))
PROGRAMS = ("bin/gus", "rungus", "install.sh")
# What a PC's character set lacks.
PLAIN = str.maketrans({"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"', "\u2013": "-",
                       "\u2014": "-", "\u00a9": "(C)", "\u2026": "..."})


def read(*path):
    with open(os.path.join(TOP, *path), "rb") as f:
        return f.read()


def git(*args):
    return subprocess.run(("git", "-C", TOP) + args, capture_output=True, text=True, check=True).stdout.strip()


def templates():
    """The templates of Write."""
    return sorted(n for n in os.listdir(os.path.join(TOP, "src", "res", "tmpl")) if n.endswith(".gw"))

class Maker:
    def __init__(self, a):
        self.v, self.b = a.version, os.path.abspath(a.build)
        self.a = a
        self.out = a.out and os.path.abspath(a.out)
        if not os.path.exists(os.path.join(TOP, ".git")):
            if not a.tree:
                sys.exit("dist: a release is made from a git repository")
            self.when, self.commit = int(time.time()), "of the source archive"
            return
        self.when = int(git("log", "-1", "--format=%ct"))
        dirty = " with uncommitted changes" if git("status", "--porcelain", "--untracked-files=no") else ""
        self.commit = git("rev-parse", "--short=12", "HEAD") + dirty
        if dirty and not a.tree:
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
        f = {"GUS.EXE": self.built("dos", "gus.exe"), "GUS.HLP": self.built("gendos", "gus.hlp"),
             "ENGLISH.GSD": self.built("gen", "english.gsd"),
             "COPYING.TXT": crlf(read("COPYING")), "LICENSES.TXT": crlf(read("docs/LICENSES.md")),
             "WATCOM.TXT": crlf(read(self.a.watcom, "license.txt")),
             "SCOWL.TXT": crlf(read("src/res/dict/COPYRIGHT")),
             "TESTING.TXT": crlf(read("docs/TESTING.md")), "FEEDBACK.TXT": crlf(read("docs/FEEDBACK.md")),
             "RELNOTES.TXT": crlf(read("docs/RELEASE-%s.md" % self.v)),
             "SAMPLES/GUS.INI": crlf(read(HERE, "data", "gus.ini"))}
        for n in templates():
            f["TMPL/" + n.upper()] = self.built("gen", "tmpl", n)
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
        self.dosfiles = f
        return name, sum(map(len, f.values()))

    def overlays(self):
        """The overlay files of the build, and for each the part it comes with. A
        file without a question comes with all parts whose modules need it by
        STR_PARTS and STR_NEEDS (src/app/appparts.c), or else always."""
        text = read("src/res/core.grc").decode()
        files, needs = (re.search(r'^string %s "(.*)"' % n, text, re.M).group(1).split()
                        for n in ("STR_PARTS", "STR_NEEDS"))
        needs = [{files[ord(c) - ord("a")] for c in n.split("=")[1]} for n in needs]
        asked, out = [p for p, _ in PARTS], {}
        for n in sorted(os.listdir(os.path.join(self.b, "pkg", "dos"))):
            if n.endswith(".OVL"):
                o = n[:-4]
                out[n] = o if o in asked else \
                    "+".join(p for p in asked if any(o in s and p in s for s in needs)) or "base"
                if out[n] == "base":
                    print("  %s: no part of PARTS or STR_NEEDS has it; it is always installed" % n)
        return out

    def floppies(self):
        """The disks with INSTALL.EXE and everything packed (LT-7), in both sizes."""
        def split(name):
            return self.built("pkg", "dos", name)
        f = dict(self.dosfiles)
        f["GUS.EXE"] = split("GUS.EXE")
        parts = {n: "SAMPLES" if n.startswith("SAMPLES/") else "base" for n in f}
        parts.update(self.overlays())
        f.update((n, split(n)) for n in parts if n not in f)
        # What Write on floppies needs: P the program disk, D the data disk, W one disk
        # with both (install.c).
        uses = {"GUS.EXE": "HPW", "GUS.HLP": "HDW", "ENGLISH.GSD": "HDW", "MORE.OVL": "HPW"}
        items = []
        for n in sorted(f):
            p = floppy.Packed(floppy.pack(f[n]), len(f[n]))
            if floppy.unpack(p.bytes) != f[n]:
                sys.exit("dist: %s cannot be packed" % n)
            items.append(floppy.Item(n.replace("/", "\\"), p, parts[n], uses.get(n, "H")))
        for name, use in ("WRITE.BAT", "P"), ("WRITE1.BAT", "W"):
            items.append(floppy.Item("WRITE.BAT", read(HERE, "data", name).replace(b"\n", b"\r\n"), "base", use))
        have = set(parts.values())
        asked = [p for p in PARTS if p[0] in have]
        plain = {"INSTALL.EXE": split("INSTALL.EXE"), "README.TXT": f["README.TXT"]}
        made = []
        for size, title in ("144", "1.44 MB"), ("720", "720 KB"):
            d = floppy.DISKS[size]
            disks = floppy.install_set(items, asked, plain, size)
            print("  %s set: %d disks" % (title, len(disks)))
            for k, files in enumerate(disks, 1):
                name = os.path.join(self.out, "gus-%s-dos-%s-disk%d.img" % (self.v, size, k))
                with open(name, "wb") as g:
                    g.write(d.image(files, "GUS DISK %d" % k, self.when))
                used = sum(d.used(len(x)) for x in files.values())
                print("    disk %d: %2d files, %7d bytes free of %d" % (k, len(files), d.room - used, d.room))
                made.append((name, used))
            for use, what in ("P", "program disk"), ("D", "data disk"), ("W", "one disk with all of it"):
                left = d.room - sum(d.used(i.data.size if isinstance(i.data, floppy.Packed) else len(i.data))
                                    for i in items if use in i.uses)
                print("    Write from floppies, %s: %s" % (
                    what, "%d bytes free" % left if left >= 0 else "%d bytes too much" % -left))
        return made

    # ---- Unix ----
    def unix(self, tail, target, program, licences):
        d = "gus-%s-%s/" % (self.v, tail)
        f = {"bin/gus": program, "share/gus/gus.hlp": self.built("gen", "gus.hlp"),
             "share/gus/english.gsd": self.built("gen", "english.gsd"),
             "share/gus/english.gth": self.built("gen", "english.gth"),
             "share/gus/english.phr": self.built("gen", "english.phr"),
             "README": self.text(read(HERE, "data", "README.unix"), TARGET=target),
             "COPYING": read("COPYING"),
             "rungus": b"#!/bin/sh\n# Starts GUS from where this archive was unpacked.\n"
                       b'd=$(cd "${0%/*}" && pwd)\n'
                       b'GUSLIB=${GUSLIB:-$d/share/gus}; export GUSLIB\nexec "$d/bin/gus" "$@"\n',
             "install.sh": read(HERE, "data", "install.sh"),
             "share/examples/gus/gus.ini": read(HERE, "data", "gus.ini")}
        doc = "share/doc/gus/"
        for n in ("TESTING.md", "FEEDBACK.md", "LICENSES.md", "RELEASE-%s.md" % self.v):
            f[doc + n] = read("docs", n)
        f[doc + "licenses/scowl.txt"] = read("src/res/dict/COPYRIGHT")
        for n, data in licences.items():
            f[doc + "licenses/" + n] = data
        for n in templates():
            f["share/gus/tmpl/" + n] = self.built("gen", "tmpl", n)
        for n in SAMPLES:
            f["share/examples/gus/" + n] = read("samples", n)
        for n in os.listdir(os.path.join(TOP, "samples", "notes")):
            f["share/examples/gus/notes/" + n] = read("samples/notes", n)
        if self.a.tree:
            for n, data in f.items():
                p = os.path.join(self.a.tree, n)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as g:
                    g.write(data)
                os.chmod(p, 0o755 if n in PROGRAMS else 0o644)
            return self.a.tree, 0
        name = os.path.join(self.out, d[:-1] + ".tar.gz")
        # Directories, too: some versions of tar make them for root only.
        dirs = {n[:i] for n in f for i, c in enumerate(n) if c == "/"} | {""}
        with self.gzip(name) as g, tarfile.open(fileobj=g, mode="w", format=tarfile.USTAR_FORMAT) as t:
            for n in sorted(dirs | set(f)):
                i = tarfile.TarInfo((d + n).rstrip("/"))
                i.mtime, i.uname, i.gname = self.when, "root", "root"
                i.mode = 0o755 if n in dirs or n in PROGRAMS else 0o644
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
        gus = os.path.join(self.b, "pkg", "cmmc", "gus")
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


def not_ours(out, version):
    """Why OUT may not be emptied for VERSION, or None: it has to be a directory
    .../VERSION, or not to be there yet. Only looks."""
    if not re.fullmatch(r"[0-9][0-9A-Za-z.+-]*", version):
        return "%r is no version" % version
    if os.path.basename(out) != version:
        return "%r does not end in /%s" % (out, version)
    if os.path.islink(out) or os.path.exists(out) and not os.path.isdir(out):
        return "%r is not a directory" % out
    return None


def main():
    ap = argparse.ArgumentParser()
    for o in ("version", "arch", "strip", "watcom", "netbsd"):
        ap.add_argument("--" + o, required=True)
    ap.add_argument("--out", help="where the archives go: dist/V")
    ap.add_argument("--tree", help="only the files of one archive, below this directory")
    ap.add_argument("--only", choices=("host", "cmmc", "dos"), default=None,
                    help="with --tree: which one; dos: only what is for DOS")
    ap.add_argument("build")
    a = ap.parse_args()
    if not a.out and not a.tree:
        ap.error("--out or --tree is needed")
    m = Maker(a)
    if a.tree:
        getattr(m, a.only or "host")()
        return
    wrong = not_ours(a.out, a.version)
    if wrong:
        sys.exit("dist: %s: nothing removed" % wrong)
    if os.path.isdir(m.out):
        shutil.rmtree(m.out)
    os.makedirs(m.out)
    sums = ""
    made = [m.dos()] + m.floppies()
    if a.only != "dos":
        made += [make() for make in (m.cmmc, m.host, m.src)]
    for name, size in made:
        with open(name, "rb") as f:
            data = f.read()
        sums += "%s  %s\n" % (hashlib.sha256(data).hexdigest(), os.path.basename(name))
        print("%-42s %9d bytes, unpacked %9d" % (os.path.basename(name), len(data), size))
    with open(os.path.join(m.out, "SHA256SUMS"), "w") as f:
        f.write(sums)


if __name__ == "__main__":
    main()
