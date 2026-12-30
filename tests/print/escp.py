#!/usr/bin/env python3
"""escp.py FILE PAGES [show] -- reads a file of pr_escp.c as an Epson printer
would and prints its pages as text.

Every command must be one that ESC/P has, every character has to be on the
paper, bold, underline and the others have to be switched off before a line
ends, and a page may not be longer than the length that was set."""
import sys

PLAIN = {"@", "P", "M", "g", "0", "O", "E", "F", "4", "5", "6"}
WITH = {"3", "C", "-", "W", "t"}
WIDTH = 11.7                                # inches: A4 lengthwise, on a wide printer


def fail(what):
    sys.exit("escp: " + what)


def read(data):
    pages, rows, row = [], [], {}
    cpi, condensed, step, length, col = 10, False, 36, 66, 0
    on, seen, i, top = set(), set(), 0, 0
    if not data.startswith(b"\x1b@") or not data.endswith(b"\f\x1b@"):
        fail("no reset at both ends")
    while i < len(data):
        c = data[i]
        i += 1
        if c == 27:
            k = chr(data[i])
            i += 1
            seen.add(k)
            if k in WITH:
                v = data[i]
                i += 1
            elif k not in PLAIN:
                fail("unknown command %r at %d" % (k, i))
            if k in "PMg":
                cpi = {"P": 10, "M": 12, "g": 15}[k]
            elif k == "0":
                step = 0
            elif k == "3":
                step = v
            elif k == "C":
                if rows or row:
                    fail("page length within a page")
                length = v
            elif k == "-" or k == "W":
                (on.add if v else on.discard)(k)
            elif k in "E4":
                on.add(k)
            elif k in "F5":
                on.discard({"F": "E", "5": "4"}[k])
        elif c == 0x0F or c == 0x12:
            condensed = c == 0x0F
        elif c == 13:
            col = 0
            if on:
                fail("%s is on at the end of a line" % on)
        elif c == 10:
            rows.append(row)
            row = {}
        elif c == 12:
            if row:
                fail("a form feed within a line")
            if len(rows) > length:
                fail("%d lines on a page of %d" % (len(rows), length))
            pages.append(rows)
            rows, col = [], 0
        elif c < 32:
            fail("control character %d at %d" % (c, i))
        else:
            if col in row and c != ord(" "):
                if c != ord("-"):
                    fail("%c over %c" % (c, row[col]))
            elif col not in row:
                row[col] = c
            col += 2 if "W" in on else 1
            if col > WIDTH * (17.15 if condensed else cpi):
                fail("beyond the right edge: column %d" % col)
    return pages, seen, step, length


def text(rows):
    out = []
    for row in rows:
        s = bytearray(b" " * (max(row) + 1 if row else 0))
        for c, v in row.items():
            s[c] = v
        out.append(s.decode("cp437").rstrip())
    return out


def main():
    pages, seen, step, length = read(open(sys.argv[1], "rb").read())
    if len(pages) != int(sys.argv[2]):
        fail("%d pages, not %s" % (len(pages), sys.argv[2]))
    sys.stdout.reconfigure(encoding="utf-8")
    for p in pages:
        print("\n".join(text(p)) + "\f", end="")


main()
