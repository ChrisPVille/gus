#!/usr/bin/env python3
"""order.py HOTFILE -- writes the section ordering file for the linker (ld
--section-ordering-file) from tools/mk/cmmc.hot: what is named there is laid out side
by side, at the beginning of the code, the constants and the variables of the
program for the CMMC-68."""
import re, sys

text, consts, data, bss = [], [], [], []
for line in open(sys.argv[1]):
    line = line.split("#")[0].strip()
    if not line:
        continue
    m = re.match(r"(\w+): *([\w -]*)$", line)
    if not m:
        sys.exit("%s: not understood: %s" % (sys.argv[1], line))
    module, names = m.group(1), m.group(2).split()
    for name in names:
        if module in ("libc", "libgcc"):    # one section for each file
            f = "*%s.a:%s.o" % (module, name)
            text.append("%s(.text .text.*)" % f)
            consts.append("%s(.rodata .rodata.*)" % f)
            data.append("%s(.data .data.*)" % f)
            bss.append("%s(.bss .bss.*)" % f)
            continue
        f = "*" if module == "main" else "*libgus.a:%s.o" % module
        # The compiler adds a number or .part.0 and the like to some names.
        for out, kind in (text, "text"), (consts, "rodata"), (data, "data"), (bss, "bss"):
            out.append("%s(.%s.%s .%s.%s.*)" % (f, kind, name, kind, name))
for name, rules in (".text", text), (".rodata", consts), (".data", data), (".bss", bss):
    print("%s : {\n  %s\n}" % (name, "\n  ".join(rules)))
