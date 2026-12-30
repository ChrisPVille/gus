#!/usr/bin/env python3
"""notices.py MAPFILE NETBSD -- the copyright notices of what NetBSD puts into the
statically linked program for the CMMC-68, on standard output.

MAPFILE is the linker's map: it names the members of libc.a and libgcc.a that
were looked at. NETBSD is the repository of the port. Its build left a .d file
for each member in obj/lib/libc, which names the source; the start-up code is
from lib/csu. The comments about copyright and licence in these sources are
written once each. Sources without one are listed at the end.
"""
import os, re, sys

CSU = ("lib/csu/arch/m68k/crt0.S", "lib/csu/common/crt0-common.c", "lib/csu/common/crtbegin.c",
       "lib/csu/arch/m68k/crtbegin.h", "lib/csu/arch/m68k/crtend.S", "lib/csu/common/sysident.S")
RT = "sys/external/bsd/compiler_rt/dist/"


def members(path):
    """(library, object) of what was linked, without our own library."""
    with open(path) as f:
        text = f.read().split("Memory Configuration")[0].split("Discarded input sections")[0]
    return sorted(m for m in set(re.findall(r"/(lib\w+)\.a\(([^)]+)\.o\)", text)) if m[0] != "libgus")


def source(top, name):
    """The source of an object of libc, relative to the top of the NetBSD tree."""
    obj = os.path.join(top, "obj", "lib", "libc", name)
    with open(obj + ".d") as f:
        first = next(w for w in f.read().replace("\\\n", " ").split()[1:] if w[-2:] in (".c", ".S"))
    if first.startswith("/usr/src/"):
        return os.path.normpath(first[len("/usr/src/"):])
    # Made by the build: the system calls, and the names of the errors.
    return "sys/sys/errno.h" if name == "errlist" else "lib/libc/arch/m68k/SYS.h"


def notice(src, path):
    """The comments of a source that speak of a copyright or a licence, or those
    of the assembler file that it includes."""
    with open(os.path.join(src, path), encoding="latin-1") as f:
        text = f.read()
    got = []
    for c in re.findall(r"/\*.*?\*/", text, re.S):
        if re.search(r"copyright|public domain|licen[sc]e|SPDX", c, re.I):
            lines = [re.sub(r"^\s*(/\*[-+*]*|\*/|\*(?!/))? ?", "", l) for l in c[:-2].split("\n")]
            lines = [l.rstrip() for l in lines if not re.search(r"\$(NetBSD|FreeBSD|OpenBSD)", l)]
            got.append("\n".join(lines).strip("\n"))
    if not got:
        for inc in re.findall(r'#include\s+"([^"]+\.[Sh])"', text):
            for d in (os.path.dirname(path), "lib/libc/arch/m68k"):
                if path.endswith(".S") and os.path.exists(os.path.join(src, d, inc)):
                    return notice(src, os.path.join(d, inc))
    return "\n\n".join(got)


def main():
    mapfile, top = sys.argv[1:3]
    src = os.path.join(top, "src")
    texts, lost, gcc = {}, [], []
    files = list(CSU)
    for lib, name in members(mapfile):
        if lib == "libgcc":
            gcc.append(name)
        else:
            files.append(source(top, name))
    rt = [f for f in files if f.startswith(RT)]
    for f in sorted(set(files) - set(rt)):
        n = notice(src, f)
        if n:
            texts.setdefault(n, []).append(f)
        else:
            lost.append(f)
    if rt:
        with open(os.path.join(src, RT, "LICENSE.TXT")) as f:
            texts[f.read().strip()] = rt
    print("The program for NetBSD/cmmc68 is linked statically. It has in it parts of\n"
          "NetBSD: its C library and the code that starts a program. The following notices\n"
          "go with them. The names of the sources are those of the NetBSD tree.\n")
    for n, names in sorted(texts.items(), key=lambda x: x[1]):
        print("=" * 72 + "\n" + "\n".join(sorted(set(names))) + "\n" + "-" * 72 + "\n" + n + "\n")
    if gcc:
        print("=" * 72 + "\nFrom libgcc of GCC: " + " ".join(gcc) + "\n" + "-" * 72 + "\n"
              "GNU General Public License, version 3 or later, with the GCC Runtime Library\n"
              "Exception, version 3.1.\n")
    if lost:
        print("=" * 72 + "\nThese sources have no notice of their own:\n" + "\n".join(lost))


if __name__ == "__main__":
    main()
