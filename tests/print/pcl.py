#!/usr/bin/env python3
"""pcl.py FILE.pcl FILE.ps PAGES -- checks a PCL file of pr_pcl.c against the
PostScript file of the same document.

The PCL file is taken apart with a parser of its own: every escape sequence
must be well formed and one this driver may use, a font and a place come
before any text, and text on one baseline does not run backwards within a
piece of line. HP-GL/2 may only be what the driver uses for areas and slanted
lines. Then both files must hold the same pieces of text, rules and areas,
in the same order, on the same pages, at the same places (to 0.1 point) and in
the same fonts. There is no PCL interpreter in this check."""
import re, sys

OFFSET = {(26, 0): 1704, (26, 1): 1416, (2, 0): 1800, (2, 1): 1440, (3, 0): 1800,
          (3, 1): 1440, (25, 0): 1704, (25, 1): 1416}      # 1/7200 inch
FACE = {"16901": 0, "16602": 4, "4099": 8, "16686": 12}
ALLOWED = {"&l": set("XAOEL"), "&a": set("HV"), "(s": set("PVHSBT"), "*c": set("HVPTXY")}

def fail(what):
    sys.exit("pcl: " + what)

PLOT = re.compile(rb"\x1b%0B(IN)?SP1PW([\d.]+)PU(\d+),(\d+)(?:PD(\d+),(\d+)|"
                  rb"PM0PD((?:\d+,\d+,?)+)PM2(?:FT10,(\d+)FP)?(EP)?);\x1b%0A")

def read_pcl(data):
    """The pieces [(page, 'T', x, y, font, size, text) or (page, 'R', x, y, w, h)],
    the number of pages and the values of ESC & l."""
    out, i, page, setup = [], 0, 1, {}
    x = y = None
    font, rect, frame, framed = {}, {}, {}, set()
    if not data.startswith(b"\x1bE") or not data.endswith(b"\x0c\x1bE"):
        fail("does not begin with a reset or end with a page and a reset")
    n = len(data)
    resets = 0
    while i < n:
        c = data[i]
        if data.startswith(b"\x1b%", i):
            m = PLOT.match(data, i)
            if not m:
                fail("HP-GL/2 at %d: %r" % (i, data[i:i + 60]))
            i = m.end()
            if (page in framed) == bool(m.group(1)) or frame == {}:
                fail("picture frame on page %d" % page)
            framed.add(page)
            at = [int(m.group(3)), int(m.group(4))]
            if m.group(5):
                at += [int(m.group(5)), int(m.group(6))]
                out.append((page, "L", frame["Y"], at, float(m.group(2))))
            else:
                at += [int(v) for v in m.group(7).split(b",")]
                out.append((page, "A", frame["Y"], at, float(m.group(2)) if m.group(9) else 0,
                            int(m.group(8) or 0)))
        elif c == 0x1b:
            m = re.compile(rb"\x1bE|\x1b\((\d+)([A-Z])|\x1b([&(*])([a-z])").match(data, i)
            if not m:
                fail("bad sequence at %d: %r" % (i, data[i:i + 12]))
            i = m.end()
            if m.group(0) == b"\x1bE":
                resets += 1
                continue
            if m.group(1):
                if m.group(1) + m.group(2) not in (b"19U", b"19M"):
                    fail("symbol set %r" % m.group(0))
                font["set"] = m.group(0)[2:].decode()
                continue
            group = (m.group(3) + m.group(4)).decode()
            while True:
                p = re.compile(rb"(\d+(?:\.\d{1,2})?)([A-Za-z])").match(data, i)
                if not p:
                    fail("bad parameter at %d: %r" % (i, data[i:i + 12]))
                i = p.end()
                v, k = p.group(1).decode(), p.group(2).decode()
                if k.upper() not in ALLOWED.get(group, ()):
                    fail("ESC %s ... %s" % (group, k))
                if group == "&l":
                    setup[k.upper()] = int(v)
                elif group == "&a":
                    if k.upper() == "H":
                        x = int(v)
                    else:
                        y = int(v)
                elif group == "(s":
                    font[k.upper()] = v
                else:
                    (frame if k.upper() in "TXY" else rect)[k.upper()] = int(v)
                    if k == "P":
                        out.append((page, "R", x, y, rect["H"], rect["V"]))
                if k.isupper():
                    break
        elif c == 0x0c:
            page += 1
            x = y = None
            i += 1
        else:
            m = re.compile(rb"[\x20-\x7e\x95]+").match(data, i)
            if not m:
                fail("control character %02x at %d" % (c, i))
            i = m.end()
            if x is None or y is None:
                fail("text without a place on page %d: %r" % (page, m.group(0)))
            if "T" not in font or "set" not in font:
                fail("text before a font: %r" % m.group(0))
            f = FACE.get(font["T"])
            if f is None:
                fail("typeface " + font["T"])
            if (f == 12) != (font["set"] == "19M"):
                fail("symbol set %s for typeface %s" % (font["set"], font["T"]))
            size = 120 / float(font["H"]) if f == 8 else float(font["V"])
            if (f == 8) != (font["P"] == "0"):
                fail("spacing of typeface " + font["T"])
            f += (font["B"] == "3") + 2 * (font["S"] == "1")
            out.append((page, "T", x, y, f, size, m.group(0)))
    if resets != 2:
        fail("%d resets" % resets)
    if setup.get("E") != 0:
        fail("no top margin of 0")
    return out, page - 1, setup

def read_ps(text):
    out, page, y, font, size = [], 0, 0, 0, 0
    land = "%%Orientation: Landscape" in text
    text = text[text.index("%%EndSetup"):].replace("\\\n", "")
    num = r"(-?[\d.]+)"
    pat = re.compile(r"%%Page: |" + num + r" (\d+) F\n|" + num + r" Y\n|\(((?:[^\\()]|\\.)*?)\)" +
                     num + r" T\n|" + " ".join([num] * 5) + r" R\n|" +
                     r"((?:-?[\d.]+ -?[\d.]+ [NV]\n)+)" + num + " " + num + r" A\n", re.S)
    for m in pat.finditer(text):
        if m.group(0) == "%%Page: ":
            page += 1
        elif m.group(1):
            size, font = float(m.group(1)), int(m.group(2))
        elif m.group(3):
            y = float(m.group(3))
        elif m.group(5):
            s = re.sub(r"\\(\d{3}|.)", lambda q: chr(int(q.group(1), 8)) if len(q.group(1)) == 3
                       else q.group(1), m.group(4), flags=re.S)
            out.append((page, "T", float(m.group(5)), y, font, size, s.encode("latin-1")))
        elif m.group(11):
            at = [float(v) for v in re.findall(r"-?[\d.]+", m.group(11))]
            out.append((page, "A", at, float(m.group(12)), 100 - 100 * float(m.group(13))))
        elif m.group(6) != m.group(8) and m.group(7) != m.group(9):
            out.append((page, "L", [float(m.group(k)) for k in range(6, 10)],
                        float(m.group(10))))
        else:
            out.append((page, "R") + tuple(float(m.group(k)) for k in range(6, 11)))
    return out, page, land

def main():
    data = open(sys.argv[1], "rb").read()
    pcl, pages, setup = read_pcl(data)
    ps, n, land = read_ps(open(sys.argv[2], encoding="latin-1").read())
    want = int(sys.argv[3])
    if pages != want or n != want:
        fail("%d pages, PostScript %d, not %d" % (pages, n, want))
    if setup.get("O") != int(land):
        fail("orientation")
    left = OFFSET[setup["A"], setup["O"]] / 100
    height = {26: (841.89, 595.276), 2: (792, 612), 3: (1008, 612), 25: (595.276, 419.528)}
    height = height[setup["A"]][setup["O"]]
    if len(pcl) != len(ps):
        fail("%d pieces, PostScript has %d" % (len(pcl), len(ps)))
    prev = None
    for a, b in zip(pcl, ps):
        if a[:2] != b[:2]:
            fail("pieces differ: %r, %r" % (a, b))
        if a[1] in "AL":
            # Plotter units of 1/1016 inch from the lower left corner.
            at = [v * 72 / 1016 + (0 if k % 2 else left) for k, v in enumerate(a[3])]
            ok = (len(at) == len(b[2]) and abs(a[2] / 10 - height) < 0.06 and
                  all(abs(p - q) < 0.08 for p, q in zip(at, b[2])) and
                  abs(a[4] / 0.353 - b[3]) < 0.02 and
                  (a[1] == "L" or abs(a[5] - b[4]) < 0.01))
            if not ok:
                fail("pieces differ: %r, %r" % (a, b))
            continue
        x, y = a[2] / 10 + left, height - a[3] / 10
        if a[1] == "T":
            ok = (abs(x - b[2]) < 0.06 and abs(y - b[3]) < 0.06 and a[4] == b[4] and
                  abs(a[5] - b[5]) < 0.02 and a[6] == b[6])
            if prev and prev[0] == a[0] and prev[3] == a[3] and a[2] < prev[2]:
                fail("text runs backwards: %r after %r" % (a, prev))
            prev = a
        else:
            x0, y0, x1, y1, w = b[2:]
            if y0 == y1:
                bx = (min(x0, x1), y0 + w / 2, abs(x1 - x0), w)
            else:
                bx = (x0 - w / 2, max(y0, y1), w, abs(y1 - y0))
            ok = all(abs(p - q) < 0.11 for p, q in zip((x, y, a[4] / 10, a[5] / 10), bx))
        if not ok:
            fail("pieces differ: %r, %r" % (a, b))
    print("pcl: %d pages, %d pieces as in PostScript" % (pages, len(pcl)))

main()
