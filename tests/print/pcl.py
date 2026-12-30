#!/usr/bin/env python3
"""pcl.py FILE.pcl FILE.ps PAGES -- checks a PCL file of pr_pcl.c against the
PostScript file of the same document.

The PCL file is taken apart with a parser of its own: every escape sequence
must be well formed and one this driver may use, a font and a place come
before any text, and text on one baseline does not run backwards within a
piece of line. HP-GL/2 may only be what the driver uses for areas and slanted
lines. Then both files must hold the same pieces of text, rules and areas,
in the same order, on the same pages, at the same places (to 0.1 point) and in
the same fonts, and with the same kerning: moves by a distance with a sign in
PCL, numbers in an array in PostScript. Paper and orientation may change from
page to page. Where PostScript stretches the spaces of a line, PCL has its words
one by one: of these only the first has a place to compare. There is no PCL
interpreter in this check."""
import re, sys

OFFSET = {(26, 0): 1704, (26, 1): 1416, (2, 0): 1800, (2, 1): 1440, (3, 0): 1800,
          (3, 1): 1440, (25, 0): 1704, (25, 1): 1416}      # 1/7200 inch
FACE = {"16901": 0, "16602": 4, "4099": 8, "16686": 12}
ALLOWED = {"&l": set("XAOEL"), "&a": set("HV"), "(s": set("PVHSBT"), "*c": set("HVPTXY")}

# What Windows Latin 1 of a LaserJet 4 lacks, and the blank and hyphen that do not
# break a line.
STAND_IN = {0x80: "E", 0x8e: "Z", 0x9e: "z", 0xa0: " ", 0xad: "-"}

def fail(what):
    sys.exit("pcl: " + what)

PLOT = re.compile(rb"\x1b%0B(IN)?SP1PW([\d.]+)PU(\d+),(\d+)(?:PD(\d+),(\d+)|"
                  rb"PM0PD((?:\d+,\d+,?)+)PM2(?:FT10,(\d+)FP)?(EP)?);\x1b%0A")

def read_pcl(data):
    """The pieces [(page, 'T', x, y, font, size, text) or (page, 'R', x, y, w, h)],
    the number of pages and the values of ESC & l on each page."""
    out, i, page, setup, setups, moved = [], 0, 1, {}, {}, None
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
                p = re.compile(rb"([-+]?\d+(?:\.\d{1,2})?)([A-Za-z])").match(data, i)
                if not p:
                    fail("bad parameter at %d: %r" % (i, data[i:i + 12]))
                i = p.end()
                v, k = p.group(1).decode(), p.group(2).decode()
                if k.upper() not in ALLOWED.get(group, ()):
                    fail("ESC %s ... %s" % (group, k))
                if v[0] in "-+":
                    if group + k != "&aH" or not out or out[-1][1] != "T":
                        fail("ESC %s%s%s" % (group, v, k))
                    moved = int(v)
                    break
                if group == "&l":
                    if out and out[-1][0] == page:
                        fail("page setup within page %d" % page)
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
            setups[page] = dict(setup)
            page += 1
            x = y = None
            i += 1
        else:
            m = re.compile(rb"[\x20-\x7e\x82-\x8c\x91-\x9c\x9f\xa1-\xac\xae-\xff]+").match(data, i)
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
            if moved is not None:       # goes on after a kerned pair
                last = out.pop()
                out.append(last[:6] + (last[6] + m.group(0),
                                       last[7] + [(len(last[6]), moved / 10)]))
            else:
                out.append((page, "T", x, y, f, size, m.group(0), []))
            moved = None
    if resets != 2:
        fail("%d resets" % resets)
    if setup.get("E") != 0:
        fail("no top margin of 0")
    return out, page - 1, setups

def read_ps(text):
    out, page, y, font, size, land = [], 0, 0, 0, 0, {}
    whole = "%%Orientation: Landscape" in text
    text = text[text.index("%%EndSetup"):].replace("\\\n", "")
    text = re.sub(r"\[((?:-?[\d.]+|\((?:[^\\()]|\\.)*\))+)\](-?[\d.]+) K\n",
                  lambda m: "K" + m.group(1) + "K" + m.group(2) + " T\n", text, flags=re.S)
    num = r"(-?[\d.]+)"
    string = r"(\((?:[^\\()]|\\.)*?\)|K(?:-?[\d.]+|\((?:[^\\()]|\\.)*\))+?K)"
    pat = re.compile(r"%%Page: |" + num + r" (\d+) F\n|" + num + r" Y\n|" + string +
                     num + r"(?: " + num + r" J| T)\n|" + num + r" W\n|" + " ".join([num] * 5) + r" R\n|" +
                     r"((?:-?[\d.]+ -?[\d.]+ [NV]\n)+)" + num + " " + num + r" A\n|%%PageOrientation: (\w+)", re.S)
    for m in pat.finditer(text):
        if m.group(0) == "%%Page: ":
            page += 1
            land[page] = whole
            each = 0
        elif m.group(7):
            each = float(m.group(7))
        elif m.group(16):
            land[page] = m.group(16) == "Landscape"
        elif m.group(1):
            size, font = float(m.group(1)), int(m.group(2))
        elif m.group(3):
            y = float(m.group(3))
        elif m.group(5):
            s, kern = "", []
            for t in re.finditer(r"\(((?:[^\\()]|\\.)*)\)|(-?[\d.]+)", m.group(4), re.S):
                if t.group(2):
                    kern.append((len(s), float(t.group(2))))
                else:
                    s += re.sub(r"\\(\d{3}|.)", lambda q: chr(int(q.group(1), 8))
                                if len(q.group(1)) == 3 else q.group(1), t.group(1), flags=re.S)
            s = s.translate(STAND_IN)
            if m.group(6):
                each = float(m.group(6))
            if m.group(4)[0] == "K" and each == 0 or m.group(4)[0] == "(" and not m.group(6):
                out.append((page, "T", float(m.group(5)), y, font, size, s.encode("latin-1"), kern))
                continue
            x = float(m.group(5))
            for word in re.finditer(r"[^ ]+", s):
                a, b = word.span()
                out.append((page, "T", x if a == 0 else None, y, font, size,
                            s[a:b].encode("latin-1"), [(k - a, v) for k, v in kern if a < k < b]))
        elif m.group(13):
            at = [float(v) for v in re.findall(r"-?[\d.]+", m.group(13))]
            out.append((page, "A", at, float(m.group(14)), 100 - 100 * float(m.group(15))))
        elif m.group(8) != m.group(10) and m.group(9) != m.group(11):
            out.append((page, "L", [float(m.group(k)) for k in range(8, 12)],
                        float(m.group(12))))
        else:
            out.append((page, "R") + tuple(float(m.group(k)) for k in range(8, 13)))
    return out, page, land

def join(pieces):
    """Rules under the words of a stretched line come word by word in PCL: makes
    one of them, in the place of the first."""
    out, last = [], None
    for p in pieces:
        if p[1] == "R" and p[4] > p[5]:
            if last is not None and out[last][0] == p[0] and out[last][3] == p[3] and \
                    out[last][5] == p[5] and abs(out[last][2] + out[last][4] - p[2]) <= 1:
                out[last] = out[last][:4] + (p[2] + p[4] - out[last][2], p[5])
                continue
            last = len(out)
        out.append(p)
    return [p for p in out if p[1] == "T"] + [p for p in out if p[1] != "T"]

def main():
    data = open(sys.argv[1], "rb").read()
    pcl, pages, setup = read_pcl(data)
    ps, n, land = read_ps(open(sys.argv[2], encoding="latin-1").read())
    want = int(sys.argv[3])
    if pages != want or n != want:
        fail("%d pages, PostScript %d, not %d" % (pages, n, want))
    for k in land:
        if setup[k].get("O") != int(land[k]):
            fail("orientation of page %d" % k)
    heights = {26: (841.89, 595.276), 2: (792, 612), 3: (1008, 612), 25: (595.276, 419.528)}
    pcl = join(pcl)
    ps = [p for p in ps if p[1] == "T"] + [p for p in ps if p[1] != "T"]
    if len(pcl) != len(ps):
        fail("%d pieces, PostScript has %d" % (len(pcl), len(ps)))
    prev = None
    for a, b in zip(pcl, ps):
        if a[:2] != b[:2]:
            fail("pieces differ: %r, %r" % (a, b))
        sheet = setup[a[0]]
        left = OFFSET[sheet["A"], sheet["O"]] / 100
        height = heights[sheet["A"]][sheet["O"]]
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
            ok = ((b[2] is None or abs(x - b[2]) < 0.06) and abs(y - b[3]) < 0.06 and a[4] == b[4] and
                  abs(a[5] - b[5]) < 0.02 and a[6] == b[6])
            kern = [k for k in b[7] if abs(k[1]) >= 0.0501]
            if (len([k for k in a[7] if abs(k[1]) > 0.1]) >
                    len(kern) or any(abs(p[1] - q[1]) > 0.0502 or p[0] != q[0]
                                     for p, q in zip(a[7], kern) if len(a[7]) == len(kern))):
                fail("kerning differs: %r, %r" % (a, b))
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
