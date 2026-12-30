#!/usr/bin/env python3
"""mkhyph.py > src/print/pr_hytab.c -- packs the hyphenation patterns of
src/res/hyph for pr_hyph.c.

    mkhyph.py --words FILE     hyphenates the words of FILE, one on a line, the
                               plain way: the reference for the tests

The trie is a string of nodes, equal ones stored once. A node is a list of
edges in the order of their letters:

    byte     letter (0 for the end of a word, 1..26) | 0x80 last edge of the
             node | 0x40 a pattern ends here | 0x20 there is a next node
    value    if a pattern ends: 0x00-0x7F one digit d at a distance n from the
             end of the pattern, d * 8 + n;
             0x80-0xFE string number b - 0x80 of the list; 0xFF: number
             0x7F + the next byte
    node     1 byte 0x80 + n: n bytes after this byte; or 2 bytes, high first:
             its place in the trie

A string of the list is made of bytes digit * 16 + distance, the last one with
0x80 added. Digits are at most 7, and distances 8.
The first node has a table of its own: the place of the next node for each of
the 27 letters. No pattern is one letter long.
"""
import os, re, sys

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "res", "hyph")

def group(name, what):
    with open(os.path.join(HERE, name), encoding="ascii") as f:
        body = re.sub(r"%.*", "", f.read())
    return re.search(r"\\%s\{(.*?)\}" % what, body, re.S).group(1).split()

def patterns():
    """[(letters, [(digit, distance from the end)])]"""
    out = []
    for p in group("patterns.txt", "patterns"):
        letters, digits = "", [0]
        for c in p:
            if c.isdigit():
                digits[-1] = int(c)
            else:
                letters += c
                digits.append(0)
        out.append((letters, tuple((d, len(letters) - i) for i, d in enumerate(digits) if d)))
    return out

def exceptions():
    words = {}
    for w in group("patterns.txt", "hyphenation") + group("except.txt", "hyphenation"):
        parts = w.split("-")
        words["".join(parts)] = [sum(map(len, parts[:i])) for i in range(1, len(parts))]
    return words

def code(c):
    return 0 if c == "." else ord(c) - 96

class Trie:
    def __init__(self):
        root = {}
        for letters, value in patterns():
            n = root
            for c in letters:
                e = n.setdefault(code(c), [None, {}])
                n = e[1]
            assert e[0] is None or e[0] == value, letters
            e[0] = value
        count = {}
        for _, v in patterns():
            count[v] = count.get(v, 0) + 1
        self.lists = sorted((v for v in count if not self.short(v)), key=lambda v: (-count[v], v))
        self.known, self.nodes = {}, []
        self.root = {c: self.node(e[1]) for c, e in root.items()}
        assert all(e[0] is None for e in root.values())
        self.place()

    @staticmethod
    def short(v):
        return len(v) == 1 and v[0][0] < 16 and v[0][1] < 8 and v[0][0] * 8 + v[0][1] < 0x80

    def node(self, n):
        """The number of a node equal to n."""
        key = tuple((c, e[0], self.node(e[1]) if e[1] else None) for c, e in sorted(n.items()))
        if key not in self.known:
            self.known[key] = len(self.nodes)
            self.nodes.append(key)
        return self.known[key]

    def value(self, v):
        if self.short(v):
            return [v[0][0] * 8 + v[0][1]]
        i = self.lists.index(v)
        return [0x80 + i] if i < 0x7F else [0xFF, i - 0x7F]

    def place(self):
        """Parents before children, depth first; places shift as long as short
        references come in reach."""
        order, seen = [], set()
        def visit(k):
            if k in seen:
                return
            seen.add(k)
            order.append(k)
            for _, _, child in reversed(self.nodes[k]):
                if child is not None:
                    visit(child)
        for c in sorted(self.root):
            visit(self.root[c])
        # All references are short until they prove to be too far.
        at, far = {}, set()
        while True:
            data, wide, refs = bytearray(), len(far), []
            for k in order:
                at[k] = len(data)
                for i, (c, v, child) in enumerate(self.nodes[k]):
                    data.append(c | (0x80 if i + 1 == len(self.nodes[k]) else 0) |
                                (v is not None and 0x40) | (child is not None and 0x20))
                    if v is not None:
                        data += bytes(self.value(v))
                    if child is not None:
                        refs.append((len(data), child, (k, i)))
                        data += bytes(2 if (k, i) in far else 1)
            for pos, child, ref in refs:
                if ref in far:
                    data[pos:pos + 2] = bytes((at[child] >> 8, at[child] & 0xFF))
                elif 0 <= at[child] - pos - 1 < 0x80:
                    data[pos] = 0x80 + at[child] - pos - 1
                else:
                    far.add(ref)
            if len(far) == wide:
                break
        assert len(data) < 0x8000
        self.data, self.at = bytes(data), at

def plain(word, table, wrong):
    """Liang's algorithm with nothing packed."""
    if word in wrong:
        cuts = wrong[word]
    else:
        w, v = "." + word + ".", [0] * (len(word) + 3)
        for i in range(len(w)):
            for j in range(i + 1, len(w) + 1):
                for d, far in table.get(w[i:j], ()):
                    v[j - far] = max(v[j - far], d)
        cuts = [i for i in range(1, len(word)) if v[i + 1] & 1]
    cuts = [i for i in cuts if 2 <= i <= len(word) - 3]
    return "-".join(word[a:b] for a, b in zip([0] + cuts, cuts + [len(word)]))

def rows(values, per, fmt):
    return ",\n".join("    " + ", ".join(fmt % v for v in values[i:i + per])
                      for i in range(0, len(values), per))

def main():
    if len(sys.argv) > 2 and sys.argv[1] == "--words":
        table, wrong = dict(patterns()), exceptions()
        for w in open(sys.argv[2]).read().split():
            print(plain(w, table, wrong))
        return
    t = Trie()
    heads, lists = [], bytearray()
    for v in t.lists:
        heads.append(len(lists))
        for i, (d, far) in enumerate(v):
            assert d < 8 and far < 16, v
            lists.append(d * 16 + far + (0x80 if i + 1 == len(v) else 0))
    words = bytearray()
    for w, cuts in sorted(exceptions().items()):
        words.append(len(w))
        words += bytes(ord(c) | (0x80 if i + 1 in cuts else 0) for i, c in enumerate(w))
    words.append(0)
    root = [t.at[t.root[c]] if c in t.root else 0xFFFF for c in range(27)]
    print("""/* pr_hytab.c -- GENERATED by tools/mkhyph.py from src/res/hyph; do not edit.
 * The hyphenation patterns of American English as a packed trie.
 *
 * Copyright (C) 1990, 2004, 2005 Gerard D.C. Kuiken. Copying and distribution
 * of this file, with or without modification, are permitted in any medium
 * without royalty provided the copyright notice and this notice are preserved.
 * With words of the exception log of TUGboat, Copyright 2008 TeX Users Group,
 * which may be freely used, modified and distributed. */
#include "pr_int.h"
#include <string.h>
""")
    print("static const u8 PR_CODE trie[%d] = {\n%s\n};" % (len(t.data), rows(t.data, 16, "%d")))
    print("static const u16 PR_CODE root[27] = {\n%s\n};" % rows(root, 10, "%u"))
    print("static const u16 PR_CODE heads[%d] = {\n%s\n};" % (len(heads), rows(heads, 12, "%d")))
    print("static const u8 PR_CODE lists[%d] = {\n%s\n};" % (len(lists), rows(lists, 16, "%d")))
    print("static const u8 PR_CODE words[%d] = {\n%s\n};" % (len(words), rows(words, 16, "%d")))
    total = len(t.data) + 54 + 2 * len(heads) + len(lists) + len(words)
    print("""
/* The tables one after the other, as PrHyTab says. */
#if PR_HYPH_SIZE != %d
#error "PR_HYPH_SIZE does not fit the tables"
#endif
PR_HYTAB_FN(trie, root, heads, lists, words)""" % total)
    sys.stderr.write("trie %d, lists %d + %d, words %d, all %d bytes\n" %
                     (len(t.data), 2 * len(heads), len(lists), len(words), total))

if __name__ == "__main__":
    main()
