#!/usr/bin/env python3
"""mkdict.py -- builds a GUS spelling dictionary (docs/formats/gsd.md).

    mkdict.py -o english.gsd [--max-words N [--common FILE]] LIST...
    mkdict.py --words [--max-words N [--common FILE]] LIST...
                                 the words that would go in
    mkdict.py --dump FILE.gsd    the words of a dictionary, after checking it

A LIST is a Hunspell dictionary (x.dic, with its affix file x.aff beside it)
or a plain text file: one word a line, '#' starts a comment. A '!' after a
word means that it is spelled correctly but must not be suggested. Words are
ASCII letters with inner apostrophes; others are left out.

--words and --dump print one word a line, with its '!', in dictionary order:
the two agree for a dictionary and the lists it was made from.

--max-words keeps N words: first those in the --common file (a text file),
then those formed from a root in it, then the rest, each in the order of
rank().
"""
import argparse, re, struct, sys, zlib
from collections import Counter

MAGIC = b"GSD\x1a"
VERSION = (1, 0)
HEADER = 32
BLOCK = 1024            # size of a block
GROUP = 48              # words in a group within a block
KEY = 8                 # bytes of an index key
MAX_BLOCKS = 512
CODE0, NCODES, CODELEN = 0x80, 128, 8
WORD_MAX = 40
LOWER, CAPITALISED, UPPER, MIXED = range(4)
QUIET = 4               # flag in the class byte: do not suggest

WORD = re.compile(r"[A-Za-z]+(?:'[A-Za-z]+)*\Z")


class Bad(Exception):
    pass


# ---------------------------------------------------------------- lists

def read_affixes(path):
    """{flag: (is_prefix, combines, [(strip, add, condition)])}"""
    aff = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.split()
            if not p or p[0] not in ("PFX", "SFX"):
                continue
            pfx = p[0] == "PFX"
            if p[1] not in aff:         # the header line of this flag
                aff[p[1]] = (pfx, p[2] == "Y", [])
                continue
            cond = "" if p[4] == "." else p[4]
            aff[p[1]][2].append(("" if p[2] == "0" else p[2], "" if p[3] == "0" else p[3],
                                 re.compile("^" + cond if pfx else cond + "$")))
    return aff


def read_hunspell(path):
    """Yields (word, quiet, root, number of affix flags of the root)."""
    aff = read_affixes(path[:-4] + ".aff")
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")[1:]
    for line in lines:
        root, _, flags = line.strip().partition("/")
        if not root or "c" in flags:    # c: only within compounds (1th)
            continue
        quiet = "!" in flags
        # The possessive (flag M) is a rule of the checker, not a word.
        rules = [aff[c] for c in flags if c in aff and c != "M"]
        forms = [(root, True)]
        for pfx, combines, subs in rules:
            if not pfx:
                forms += [(root[:len(root) - len(cut)] + add, combines)
                          for cut, add, cond in subs if cond.search(root)]
        for pfx, combines, subs in rules:
            if pfx:
                forms += [(add + w[len(cut):], False) for cut, add, cond in subs
                          for w, both in forms if both and cond.search(w)]
        for w, _ in forms:
            yield w, quiet, root, len(rules)


def read_text(path):
    with open(path, encoding="utf-8") as f:
        for line in f:
            w = line.split("#")[0].strip()
            if w:
                yield w.rstrip("!"), w.endswith("!"), w.rstrip("!"), 0


def rank(word, root, nrules, common):
    """Smaller is more likely to be met in ordinary text. Within a tier,
    short words first; a root that takes many affixes counts as shorter,
    since everyday verbs and adjectives do, and a name as longer."""
    tier = 0 if word.lower() in common else 1 if root.lower() in common else 2
    return (tier, len(root) + 2 * len(word) - 3 * min(nrules, 6)
            + (6 if word != word.lower() else 0))


def case_class(word):
    caps = [i for i, c in enumerate(word) if c.isupper()]
    if not caps:
        return LOWER
    if caps == [0]:
        return CAPITALISED
    return UPPER if word == word.upper() else MIXED


def read_lists(paths, max_words=None, common=frozenset()):
    """The words as sorted [(letters in lower case, class byte + capitals)]."""
    words = {}
    for path in paths:
        read = read_hunspell if path.endswith(".dic") else read_text
        for w, quiet, root, nrules in read(path):
            if not WORD.match(w) or not 1 < len(w) <= WORD_MAX:
                continue
            r = rank(w, root, nrules, common)
            old = words.get(w)
            words[w] = (min(r, old[0]), quiet or old[1]) if old else (r, quiet)
    # A word is not needed where another form admits it: "May" where there
    # is "may", "MAC" where there is "Mac".
    for w in list(words):
        low = w.lower()
        k = case_class(w)
        if (k != LOWER and k != MIXED and low in words or
                k == UPPER and low[0].upper() + low[1:] in words):
            del words[w]
    if max_words is not None:
        keep = sorted(words, key=lambda w: (words[w][0], w))[:max_words]
        words = {w: words[w] for w in keep}
    out = []
    for w, (_, quiet) in words.items():
        k = case_class(w)
        mark = bytes([k | (QUIET if quiet else 0)]) if k or quiet else b""
        if k == MIXED:
            mark += bytes(i for i, c in enumerate(w) if c.isupper())
        out.append((w.lower().encode(), mark))
    return sorted(out)


def spell_out(letters, mark):
    """The word as --dump prints it."""
    w = letters.decode()
    if not mark:
        return w
    k = mark[0] & 3
    if k == CAPITALISED:
        w = w[0].upper() + w[1:]
    elif k == UPPER:
        w = w.upper()
    elif k == MIXED:
        w = "".join(c.upper() if i in mark[1:] else c for i, c in enumerate(w))
    return w + ("!" if mark[0] & QUIET else "")


# ------------------------------------------------------------- the coding

def shared(a, b):
    n = 0
    for x, y in zip(a, b):
        if x != y:
            break
        n += 1
    return n


def encode(text, codes):
    """The shortest coding of text, as a list of the strings it is cut into."""
    n = len(text)
    best = [0] * (n + 1)
    step = [1] * (n + 1)
    for i in range(n - 1, -1, -1):
        best[i] = best[i + 1] + 1
        for k in range(2, min(CODELEN - 1, n - i) + 1):
            if best[i + k] + 1 < best[i] and text[i:i + k] in codes:
                best[i] = best[i + k] + 1
                step[i] = k
    cut = []
    i = 0
    while i < n:
        cut.append(text[i:i + step[i]])
        i += step[i]
    return cut


def choose_codes(words):
    """The strings that get a one-byte code: starts with the most promising
    ones and improves the choice by looking at how texts are really cut."""
    tails = Counter()
    prev = b""
    for w, _ in words:
        tails[w[shared(prev, w):]] += 1
        prev = w
    gain = Counter()
    for t, n in tails.items():
        for i in range(len(t)):
            for k in range(2, min(CODELEN - 1, len(t) - i) + 1):
                gain[t[i:i + k]] += n * (k - 1)
    for _ in range(6):
        codes = set(sorted(gain, key=lambda s: (-gain[s], s))[:NCODES])
        gain = Counter()
        for t, n in tails.items():
            cut = encode(t, codes)
            for a, b in zip(cut, cut[1:] + [b""]):
                if len(a) > 1:
                    gain[a] += n * (len(a) - 1)
                if b and len(a) + len(b) < CODELEN:
                    gain[a + b] += n        # one byte less if joined
    return sorted(codes)


def nibble(n):
    return (n, b"") if n < 15 else (15, bytes([n - 15]))


class Encoder:
    def __init__(self, codes):
        self.code = {s: bytes([CODE0 + i]) for i, s in enumerate(codes)}
        self.memo = {}

    def entry(self, prev, word, mark):
        """One word: prefix shared with prev, then the coded rest."""
        p = shared(prev, word)
        t = word[p:]
        if t not in self.memo:
            self.memo[t] = b"".join(self.code.get(s, s) for s in encode(t, self.code))
        tail = self.memo[t] + mark
        hi, x = nibble(p)
        lo, y = nibble(len(tail))
        return bytes([hi << 4 | lo]) + x + y + tail


def separator(a, b):
    """The shortest string above a and not above b."""
    return b[:shared(a, b) + 1]


def take_block(words, start, enc):
    """Fills one block. Returns it and the index of the first word after."""
    body, offs, ends = [], [], []
    size = 0
    prev = b""
    i = start
    while i < len(words):
        new = (i - start) % GROUP == 0
        e = enc.entry(b"" if new else prev, *words[i])
        head = 3 + 2 * (len(offs) + new)
        if head + size + len(e) > BLOCK:
            break
        if new:
            offs.append(size)
        body.append(e)
        size += len(e)
        ends.append(size)
        prev = words[i][0]
        i += 1
    # Cut where the next block's index key fits.
    while i < len(words) and (words[i - 1][0] == words[i][0] or
                              len(separator(words[i - 1][0], words[i][0])) > KEY):
        i -= 1
        if i == start:
            raise Bad("no place to cut the block at " + words[start][0].decode())
    n = i - start
    offs = offs[:(n + GROUP - 1) // GROUP]
    head = 3 + 2 * len(offs)
    end = head + ends[n - 1]
    block = struct.pack(">HB", end, len(offs))
    block += b"".join(struct.pack(">H", head + o) for o in offs) + b"".join(body[:n])
    return block.ljust(BLOCK, b"\0"), i


def first_block(ncodes, nblocks):
    n = HEADER + ncodes * CODELEN + nblocks * KEY
    return (n + BLOCK - 1) // BLOCK * BLOCK


def build(words):
    if not words:
        raise Bad("the word list is empty")
    codes = choose_codes(words)
    enc = Encoder(codes)
    blocks, keys = [], []
    i = 0
    while i < len(words):
        keys.append(separator(words[i - 1][0], words[i][0]) if i else b"")
        b, i = take_block(words, i, enc)
        blocks.append(b)
    if len(blocks) > MAX_BLOCKS:
        raise Bad("%d blocks, more than %d" % (len(blocks), MAX_BLOCKS))
    data = b"".join(blocks)
    table = b"".join(s.ljust(CODELEN, b"\0") for s in codes)
    table += b"".join(k.ljust(KEY, b"\0") for k in keys)
    head = MAGIC + struct.pack(">BBHIHH", *VERSION, BLOCK, len(words), len(blocks), len(codes))
    crc = zlib.crc32(table, zlib.crc32(head))
    head += struct.pack(">II", crc, zlib.crc32(data)) + bytes(8)
    return (head + table).ljust(first_block(len(codes), len(blocks)), b"\0") + data


# ---------------------------------------------------------------- reading

def dump(data):
    """The words of a dictionary, after checking all of it."""
    if len(data) < HEADER or data[:4] != MAGIC:
        raise Bad("not a dictionary")
    major, _, bsize, nwords, nblocks, ncodes, crc, bcrc = struct.unpack(">BBHIHHII", data[4:24])
    if major != VERSION[0]:
        raise Bad("unknown version %d" % major)
    base = first_block(ncodes, nblocks)
    if bsize != BLOCK or len(data) != base + nblocks * BLOCK:
        raise Bad("wrong size")
    table = data[HEADER:HEADER + ncodes * CODELEN + nblocks * KEY]
    if zlib.crc32(table, zlib.crc32(data[:16])) != crc or zlib.crc32(data[base:]) != bcrc:
        raise Bad("wrong checksum")
    codes = [table[i * CODELEN:(i + 1) * CODELEN].rstrip(b"\0") for i in range(ncodes)]
    words = []
    for n in range(nblocks):
        b = data[base + n * BLOCK:base + (n + 1) * BLOCK]
        key = table[ncodes * CODELEN + n * KEY:][:KEY].rstrip(b"\0")
        end, groups = struct.unpack(">HB", b[:3])
        starts = struct.unpack(">%dH" % groups, b[3:3 + 2 * groups])
        at = 3 + 2 * groups
        w = b""
        first = len(words)
        while at < end:
            if at in starts:
                w = b""
            p, k = b[at] >> 4, b[at] & 15
            at += 1
            if p == 15:
                p += b[at]
                at += 1
            if k == 15:
                k += b[at]
                at += 1
            tail = b[at:at + k]
            at += k
            j = 0
            w = w[:p]
            while j < k and tail[j] >= 8:
                w += codes[tail[j] - CODE0] if tail[j] >= CODE0 else tail[j:j + 1]
                j += 1
            words.append((w, tail[j:]))
        if not key <= words[first][0] or first and not words[first - 1][0] < key:
            raise Bad("wrong index key of block %d" % n)
    if len(words) != nwords or words != sorted(words):
        raise Bad("wrong number or order of words")
    return words


def main():
    ap = argparse.ArgumentParser(description="Builds a GUS spelling dictionary.")
    ap.add_argument("-o", dest="out")
    ap.add_argument("--max-words", type=int)
    ap.add_argument("--common", metavar="FILE")
    ap.add_argument("--words", action="store_true")
    ap.add_argument("--dump", metavar="FILE")
    ap.add_argument("lists", nargs="*")
    a = ap.parse_args()
    try:
        if a.dump:
            with open(a.dump, "rb") as f:
                words = dump(f.read())
        else:
            common = {w.lower() for w, _, _, _ in read_text(a.common)} if a.common else ()
            words = read_lists(a.lists, a.max_words, common)
        if a.out:
            data = build(words)
            with open(a.out, "wb") as f:
                f.write(data)
            print("%s: %d words, %d bytes" % (a.out, len(words), len(data)))
        else:
            sys.stdout.write("".join(spell_out(*w) + "\n" for w in words))
    except (Bad, OSError) as e:
        sys.exit("mkdict: %s" % e)


if __name__ == "__main__":
    main()
