#!/usr/bin/env python3
"""mkthes.py -- builds a thesaurus for Write (docs/formats/gth.md).

  mkthes.py -o english.gth FILE...

FILE is either a list in the form of src/res/thes/english.txt, or the .dat file of
a thesaurus in the format of MyThes, which many languages have.
"""
import argparse, collections, re, struct, sys

KINDS = {"": 0, "noun": 1, "verb": 2, "adj": 3, "adv": 4}
SAME, OPPOSITE, WIDER, RELATED = range(4)
WORD_MAX, SENSES, ITEMS = 40, 16, 60


def latin(word):
    """The word as the suite has it, or None if it cannot be written so."""
    word = word.replace("\u2019", "'").replace("_", " ").strip().lower()
    try:
        b = word.encode("latin-1")
    except UnicodeEncodeError:
        return None
    ok = 0 < len(b) <= WORD_MAX and all(c >= 0xC0 or chr(c).isalpha() or c in b" '-" for c in b)
    return b if ok else None


def read_groups(name, senses):
    """kind: word, word, ... | opposite, ... -- every word gets the others."""
    with open(name, encoding="utf-8") as f:
        for no, line in enumerate(f, 1):
            line = line.split("#")[0].strip()
            if not line:
                continue
            m = re.match(r"(noun|verb|adj|adv): ([^|]+)(?:\|(.+))?$", line)
            if not m:
                sys.exit("%s:%d: not \"kind: word, word\"" % (name, no))
            same, other = ([w.strip() for w in (m.group(i) or "").split(",") if w.strip()] for i in (2, 3))
            if len(set(same)) != len(same):
                sys.exit("%s:%d: a word is there twice" % (name, no))
            for mine, theirs in (same, other), (other, same):
                for w in mine:
                    items = [(v, SAME) for v in mine if v != w] + [(v, OPPOSITE) for v in theirs]
                    if items:
                        senses[w].append((KINDS[m.group(1)], items))


def read_mythes(name, senses):
    with open(name, "rb") as f:
        code = f.readline().decode("ascii").strip()
        lines = iter(f.read().decode(code).splitlines())
    for head in lines:
        word, _, count = head.rpartition("|")
        for _ in range(int(count)):
            kind, *items = next(lines).split("|")
            kind = kind.strip("()-").split(".")[0]
            out = []
            for i in items:
                m = re.match(r"(.*?)(?: \((antonym|generic term|related term|similar term)\))?$", i)
                out.append((m.group(1), {"antonym": OPPOSITE, "generic term": WIDER,
                                         "related term": RELATED}.get(m.group(2), SAME)))
            senses[word].append((KINDS.get(kind, 0), out))


def varint(v):
    out = bytearray()
    while v > 127:
        out.append(v & 127 | 128)
        v >>= 7
    out.append(v)
    return bytes(out)


def build(raw):
    """The bytes of the file. Words that nothing is known about but that others
    name are there, too, with no sense."""
    senses = collections.defaultdict(list)
    for word, all_ in raw.items():
        w = latin(word)
        if w is None:
            continue
        for kind, items in all_:
            items = [(latin(v), k) for v, k in items]
            items = [(v, k) for v, k in dict.fromkeys(items) if v and v != w]
            if items:
                senses[w].append((kind, items[:ITEMS]))
    words = sorted(set(senses) | {v for all_ in senses.values() for _, items in all_ for v, _ in items})
    number = {w: i for i, w in enumerate(words)}
    area, where = bytearray(b"\0"), {}
    for w in words:
        if w not in senses:
            where[w] = 0
            continue
        rec = bytearray([min(len(senses[w]), SENSES)])
        for kind, items in senses[w][:SENSES]:
            data = b"".join(varint(number[v] << 2 | k) for v, k in items)
            rec += struct.pack("<BBH", kind, len(items), len(data)) + data
        where[w] = len(area)
        area += rec
    if len(area) >= 1 << 24:
        sys.exit("mkthes.py: too much for the format")
    text, blocks, old = bytearray(), [], b""
    for i, w in enumerate(words):
        if i % 16 == 0:
            blocks.append(24 + len(text))
            old = b""
        same = next((k for k, (a, b) in enumerate(zip(old, w)) if a != b), min(len(old), len(w)))
        text += bytes([same, len(w) - same]) + w[same:] + where[w].to_bytes(3, "little")
        old = w
    at = 24 + len(text)
    head = struct.pack("<4sBBHIIII", b"GTH\x1a", 1, 0, 0, len(words), at, at + 4 * len(blocks), 0)
    return head + text + struct.pack("<%dI" % len(blocks), *blocks) + area, len(words), len(senses)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("-o", required=True)
    p.add_argument("files", nargs="+")
    a = p.parse_args()
    raw = collections.defaultdict(list)
    for name in a.files:
        (read_mythes if name.endswith(".dat") else read_groups)(name, raw)
    data, words, known = build(raw)
    with open(a.o, "wb") as f:
        f.write(data)
    print("%s: %d words, %d of them with synonyms, %d bytes" % (a.o, words, known, len(data)))


if __name__ == "__main__":
    main()
