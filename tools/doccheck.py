#!/usr/bin/env python3
"""doccheck.py -- dead links in the documents.

    python3 tools/doccheck.py            all of docs/ and README.md
    python3 tools/doccheck.py FILE...    only these

Looks at each relative link [text](path#heading) of the Markdown files in git: the file
must be there, and the heading in it. Links to the web are not followed. Then at each path
below docs/ that a source, test, tool or document names in its text: that file must be
there, too. (A path in a string of a C file is not looked at: it is a file of the test.) Release notes that lie in docs/releases say what was there at the time, so the
names in their text are not looked at. Prints what is dead; the exit status is 1 if there
is any.
"""
import os, re, subprocess, sys

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINK = re.compile(r"!?\[(?:[^\[\]]|\[[^\]]*\])*\]\(([^()\s]+)\)")
NAMED = re.compile(r"(?<![\w/.-])docs/[\w./-]+\.(?:md|tsv|py)\b")
HEAD = re.compile(r"#{1,6}\s+(.*?)\s*#*\s*$")


def lines(path):
    """The lines of a Markdown file with their numbers, without blocks of code."""
    fence = None
    with open(os.path.join(TOP, path), encoding="utf-8", errors="replace") as f:
        for no, l in enumerate(f, 1):
            m = re.match(r"\s*(```+|~~~+)", l)
            if m and (fence is None or m.group(1).startswith(fence)):
                fence = None if fence else m.group(1)
            elif fence is None:
                yield no, l.rstrip("\n")


def anchors(path, seen={}):
    """The names of the headings of a file, as GitHub makes them."""
    if path not in seen:
        out, n = set(), {}
        for _, l in lines(path):
            m = HEAD.match(l)
            if m:
                t = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", m.group(1)).lower()
                t = re.sub(r"[^\w\- ]", "", t).replace(" ", "-")
                n[t] = n.get(t, -1) + 1
                out.add("%s-%d" % (t, n[t]) if n[t] else t)
            out.update(re.findall(r'<a (?:name|id)="([^"]+)"', l))
        seen[path] = out
    return seen[path]


def links(path):
    """What is dead in one document: number of the line, link, what is wrong."""
    for no, l in lines(path):
        for to in LINK.findall(re.sub(r"`[^`]*`", "", l)):
            if re.match(r"[a-z]+:", to):
                continue
            name, _, place = to.partition("#")
            file = os.path.normpath(os.path.join(os.path.dirname(path), name)) if name else path
            if not os.path.exists(os.path.join(TOP, file)):
                yield no, to, "no such file"
            elif place and file.endswith(".md") and place not in anchors(file):
                yield no, to, "no such heading"


def named(path):
    try:
        with open(os.path.join(TOP, path), encoding="utf-8") as f:
            text = f.read()
    except (UnicodeDecodeError, OSError):
        return
    for no, l in enumerate(text.split("\n"), 1):
        if path.endswith(".c"):
            l = re.sub(r'"[^"]*"', "", l)
        for to in NAMED.findall(l):
            if not os.path.exists(os.path.join(TOP, to)):
                yield no, to, "no such file, named in the text"


def main():
    files = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], cwd=TOP, check=True,
                           stdout=subprocess.PIPE, universal_newlines=True).stdout.split("\n")
    files = [f for f in files if f and os.path.exists(os.path.join(TOP, f))]
    if sys.argv[1:]:
        want = {os.path.relpath(os.path.abspath(a), TOP) for a in sys.argv[1:]}
        files = [f for f in files if f in want]
    dead = nlinks = 0
    for f in files:
        doc = f.endswith(".md") and (f == "README.md" or f.startswith("docs/"))
        found = list(links(f)) if doc else []
        nlinks += doc
        if not f.startswith("docs/releases/"):
            found += named(f)
        for no, to, why in found:
            print("%s:%d: %s: %s" % (f, no, to, why))
            dead += 1
    print("doccheck: %d documents, %d dead link%s" % (nlinks, dead, "" if dead == 1 else "s"))
    return 1 if dead else 0


if __name__ == "__main__":
    sys.exit(main())
