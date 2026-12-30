#!/usr/bin/env python3
"""marks.py FILE.pdf -- checks the links, destinations and the outline that
pr_pdfx.c wrote into the file of parts.c, with a parser of its own."""
import re, sys, zlib


def fail(what):
    sys.exit("marks: " + what)


def main():
    data = open(sys.argv[1], "rb").read()
    objs = {}
    for m in re.finditer(rb"(?:^|\n)(\d+) 0 obj\n(.*?)\nendobj", data, re.S):
        objs[int(m.group(1))] = m.group(2)
    root = objs[1].decode()
    kids = [int(k) for k in re.findall(r"(\d+) 0 R", re.search(
        r"/Kids\[(.*?)\]", objs[2].decode(), re.S).group(1))]
    ref = lambda key, s: int((re.search(r"/%s (\d+) 0 R" % key, s) or [0, 0])[1])

    def text_of(page):
        n = ref("Contents", objs[page].decode())
        s = re.search(rb"stream\n(.*?)\n?endstream", objs[n], re.S).group(1)
        return zlib.decompress(s) if b"FlateDecode" in objs[n] else s

    # Destinations: the page, and a heading of the text there just below.
    dests = {}
    for m in re.finditer(r"/d(\d+)\[(\d+) 0 R/XYZ null (\d+) null\]",
                         objs[ref("Dests", root)].decode()):
        dests[int(m.group(1))] = (kids.index(int(m.group(2))) + 1, int(m.group(3)))
    want = {1: 1, 2: 1, 3: 3, 4: 4, 5: 1, 6: 1}
    if {k: v[0] for k, v in dests.items()} != want:
        fail("destinations %r" % dests)
    # Links, by page.
    links = []
    for i, k in enumerate(kids):
        for m in re.finditer(r"/Subtype/Link/Border\[0 0 0\]/Rect\[([\d. ]+)\]/Dest/d(\d+)>>",
                             objs[k].decode()):
            x0, y0, x1, y1 = map(float, m.group(1).split())
            if not (56 < x0 < x1 < 786 and 40 < y0 < y1 < 800 and 9 < y1 - y0 < 12):
                fail("rectangle " + m.group(1))
            links.append((i + 1, int(m.group(2))))
    if links != [(1, 1), (1, 2), (1, 3), (1, 4), (4, 3)]:
        fail("links %r" % links)

    # The outline, all references in both directions.
    seen = []

    def walk(parent, level):
        s = objs[parent].decode("latin-1")
        k, prev, n = ref("First", s), 0, 0
        while k:
            s = objs[k].decode("latin-1")
            if ref("Parent", s) != parent or ref("Prev", s) != prev:
                fail("entry %d hangs wrong" % k)
            page = kids.index(int(re.search(r"/Dest\[(\d+) 0 R", s).group(1))) + 1
            title = re.search(r"/Title\((.*?)\)/", s).group(1)
            seen.append((level, title, page))
            c = walk(k, level + 1)
            if c != -int((re.search(r"/Count (-\d+)", s) or [0, "0"])[1]):
                fail("count of entry %d" % k)
            prev, k, n = k, ref("Next", s), n + 1
        if prev != ref("Last", objs[parent].decode("latin-1")):
            fail("last entry of %d" % parent)
        return n

    walk(ref("Outlines", root), 1)
    if seen != [(1, "AWAY WITH Two Columns", 1), (2, "Balance", 1), (2, "One Column Again", 1),
                (1, "The Table", 1), (1, "The Picture", 3), (1, "Three Columns", 4)]:
        fail("outline %r" % seen)
    for level, title, page in seen:
        t = re.sub(rb"\)-?\d*\(", b"", text_of(kids[page - 1]))
        if title.encode() not in t:
            fail("%s is not on page %d" % (title, page))
    print("marks: %d links, %d destinations, %d entries in the outline" %
          (len(links), len(dests), len(seen)))


main()
