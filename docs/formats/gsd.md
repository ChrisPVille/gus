# Spelling dictionaries: `.gsd` (version 1.0)

A sorted, compressed word list that can be searched on the disk, reading one
block of 1 KB for a lookup. `tools/mkdict.py` writes it from word lists on the
build host, `src/spell/spdict.c` reads it. `mkdict.py --dump FILE.gsd` checks
a file and prints it as text; so does `gus dump`.

All integers are big-endian. The file has four parts:

| Offset | Size | Part |
|---|---|---|
| 0 | 32 | header |
| 32 | `ncodes` x 8 | code table |
| after it | `nblocks` x 8 | index |
| next multiple of 1024 | `nblocks` x 1024 | blocks |

The gap before the first block is zero. The file ends with the last block.

## Header

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `G` `S` `D` 0x1A |
| 4 | 1 | major version, 1: a reader refuses any other |
| 5 | 1 | minor version, 0: a reader ignores it |
| 6 | 2 | block size, 1024 |
| 8 | 4 | number of words |
| 12 | 2 | `nblocks`, 1 to 512 |
| 14 | 2 | `ncodes`, 0 to 128 |
| 16 | 4 | CRC-32 of header bytes 0 to 15, the code table and the index |
| 20 | 4 | CRC-32 of all blocks |
| 24 | 8 | reserved, zero |

GUS checks the first CRC and the file size when it opens a dictionary. The
second CRC is for `--dump`: checking it would take about ten seconds on a
CMMC-68. A block that turns out to be malformed is reported as an error by
the lookup.

## Words

A word is 2 to 40 ASCII letters and inner apostrophes. It is stored as its
letters in lower case and a *class* that says how it is capitalised. Words
are sorted by the bytes of the lower-case letters (the apostrophe comes
before the letters), then by class. A list may hold the same letters in
several classes (`kB`, `Kb`), but no form that another one admits:

| Class | Example | Admits |
|---|---|---|
| 0 | `bridge` | `bridge`, `Bridge`, `BRIDGE` |
| 1, first letter | `London` | `London`, `LONDON` |
| 2, all capitals | `NASA` | `NASA` |
| 3, other | `McDonald` | `McDonald`, `MCDONALD` |

Regular possessives (`bridge's`) are not listed; the checker admits the
possessive of every word it knows.

## Index

One key of 8 bytes for each block, padded with zeros. The key of the first
block is empty. The key of another block is the shortest string that comes
after the last word of the block before it and not after its own first word;
the writer ends a block early where that would take more than 8 letters. A
word, if listed, is in the last block whose key is not after it. Entries with
the same letters are never split between blocks.

## Blocks

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | end: offset after the last entry |
| 2 | 1 | `n`, number of groups, at least 1 |
| 3 | 2 x `n` | offset of the first entry of each group, ascending |
| 3 + 2 x `n` | | entries |

The rest of the block is zero. A group is 48 words (the last one may be
shorter); a reader takes the offsets as they are and does not rely on the
number.

An entry is:

1. A byte: high four bits `p`, low four bits `k`.
2. If `p` is 15, a byte to add to it.
3. If `k` is 15, a byte to add to it.
4. `k` bytes, the tail.

The word is the first `p` letters of the word before it, followed by the
letters of the tail. `p` is always as large as possible, except that it is 0
for the first entry of a group. A reader may therefore skip an entry without
decoding it: if `m` letters of the word sought agree with the previous entry,
an entry with `p > m` still comes before it, and one with `p < m` after it.

Bytes of a tail:

| Byte | Meaning |
|---|---|
| 0x80 to 0xFF | the string number (byte - 0x80) of the code table |
| 0x27, 0x61 to 0x7A | the character itself |
| 0x01 to 0x07 | the class byte; the letters end here |

The class byte holds the class in bits 0 and 1. Bit 2 marks a word that is
correct but never suggested (vulgar words). It is left out if it would be 0.
In class 3 it is followed by the positions of the capitals, ascending, one
byte each, up to the end of the tail.

## Code table

Strings of 2 to 7 characters that occur often in tails, padded with zeros to
8 bytes. `mkdict.py` chooses them for each dictionary. Unused codes must not
occur.

## Text form

`mkdict.py --dump` prints one word a line in file order, as it is written
(`McDonald`), with a `!` after words that are not to be suggested. The same
text is accepted as a word list, so a dictionary can be edited:

```
tools/mkdict.py --dump english.gsd > words.txt
tools/mkdict.py -o english.gsd words.txt
```
