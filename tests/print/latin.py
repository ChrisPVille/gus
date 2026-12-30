#!/usr/bin/env python3
"""latin.py FILE.gw FILE.txt -- compares the words of a document in the character
set of the suite (Latin-1, and 128 to 159 as in code page 1252) with the text that
pdftotext found in its pages."""
import sys

doc = open(sys.argv[1], "rb").read().decode("cp1252")
want = [w for line in doc.split("\n") if line.startswith("@")
        for w in line.split()[1:]]
got = open(sys.argv[2], encoding="utf-8").read().replace("\f", " ").split()
got = got[:-1]          # the page number
if got != want:
    for g, w in zip(got, want):
        if g != w:
            sys.exit("%r in place of %r" % (g, w))
    sys.exit("%d words, not %d" % (len(got), len(want)))
