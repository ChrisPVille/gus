"""report.py REPORT.gw TEXT PAGES -- checks the text that pdftotext found in
the printed report: every paragraph starts in its order, with the marker that
its list gives it, the footnotes are there, and so are the header and footer
of every page."""
import re
import sys


def paragraphs(path):
    """(style, text without marks, footnotes) of each paragraph."""
    for line in open(path, encoding="ascii"):
        m = re.match(r"@([a-z0-9_-]+)\S*(?: (.*))?$", line)
        if m:
            text = m.group(2) or ""
            notes = re.findall(r"\\fn\{([^{}]*)\}", text)
            text = re.sub(r"\\fn\{[^{}]*\}", "", text)
            yield m.group(1), re.sub(r"\\[a-z]+\{|\}", "", text), notes


def marker(style, count):
    """What stands before a paragraph; count holds the items per level."""
    m = re.match(r"(li|ol)([23]?)$", style)
    if not m:
        count.clear()
        return ""
    level = int(m.group(2) or 1)
    for k in [k for k in count if k > level]:
        del count[k]
    kind, n = count.get(level, (None, 0))
    n = n + 1 if kind == m.group(1) else 1
    count[level] = m.group(1), n
    if m.group(1) == "li":
        return "- " if level == 2 else "\u2022 "
    return "%c. " % (96 + n) if level == 2 else "%d. " % n


def main():
    report, path, pages = sys.argv[1:]
    raw = open(path, encoding="utf-8").read()
    text = " ".join(raw.split())
    pos, count, seen, bad = 0, {}, 0, []
    for style, para, notes in paragraphs(report):
        # A row's cells may wrap, other lines are longer than this.
        words = para.split("\t")[0].split()[:2] if style in ("tr", "th") \
            else para.split()[:5]
        want = marker(style, count) + " ".join(words)
        at = text.find(want, pos)
        if at < 0:
            bad.append("missing or out of order: " + want)
        else:
            pos, seen = at + len(want), seen + 1
        for note in notes:
            if " ".join(note.split()[:6]) not in text:
                bad.append("missing footnote: " + note)
    sheets = raw.split("\f")[:-1]
    if len(sheets) != int(pages):
        bad.append("%d pages of text" % len(sheets))
    for i, sheet in enumerate(sheets, 1):
        lines = [" ".join(s.split()) for s in sheet.splitlines() if s.strip()]
        if lines[0] != "Survey of the Small Bridges of Aldermoor 2026-12-29":
            bad.append("header of page %d: %s" % (i, lines[0]))
        if lines[-1] != "Page %d of %s" % (i, pages):
            bad.append("footer of page %d: %s" % (i, lines[-1]))
    if seen < 200:
        bad.append("only %d paragraphs checked" % seen)
    if bad:
        sys.exit("\n".join(bad[:10]))


main()
