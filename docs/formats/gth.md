# The thesaurus: `.gth` (version 1), and the phrases: `.phr`

## `.gth`

`tools/mkthes.py` writes it on the build host from `src/res/thes/english.txt`, or from
the `.dat` file of a thesaurus in the format of MyThes; `src/spell/spthes.c`
reads it, a few bytes at a time. Integers are big-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `G` `T` `H` 0x1A |
| 4 | 1 | major version, 1: a reader refuses any other |
| 5 | 1 | minor version, 0 |
| 6 | 2 | 0 |
| 8 | 4 | number of words |
| 12 | 4 | place of the index |
| 16 | 4 | place of the senses |
| 20 | 4 | 0 |
| 24 | | blocks of words, then the index, then the senses |

**Words** are in lower case, Latin-1, at most 40 bytes, sorted by their bytes and
numbered from 0. Sixteen are a block. Of each word there are: how many bytes it
has in common with the one before (0 for the first of a block), how many follow, these
bytes, and in 3 bytes where its senses are, counted from the place of the senses.

**The index** has the place of each block in the file, 4 bytes each.

**Senses** of a word: one byte, how many there are (at most 16). Each is a byte for the
kind (0 none, 1 noun, 2 verb, 3 adjective, 4 adverb), one for the number of items,
two for the length of the items in bytes, and the items. An item is a number with 7
bits in a byte, the lowest first, bit 7 set if more follow: the number of a word times 4,
plus 0 (means about the same), 1 (the opposite), 2 (a wider term) or 3 (related).

## `src/res/thes/english.txt`

One group in a line: `noun`, `verb`, `adj` or `adv`, a colon, words with commas between
them that mean about the same, and after `|` those that mean the opposite. `#`
begins a comment.

## `.phr`

What the style checker remarks on: `english.phr` beside the program's other files and
`personal.phr` in the settings directory of the user. A line is a phrase in small
letters, a tab, and what to say instead. If that is empty the phrase can be left
out; if it begins with `?` it is advice and not put into the text. `#` begins a
comment.
