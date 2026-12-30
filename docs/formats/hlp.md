# The help file: `gus.hlp` (version 1)

`tools/grc.py` writes it from `src/res/help/*.txt` when GUS is built;
`src/tui/tui_hlp.c` reads one topic at a time. `gus dump gus.hlp` prints it. It is the
only file that the resource compiler makes for the running program: its other
output is C source that becomes a part of it (grc.md).

Numbers are big-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | `GUSHLP1` and a line feed; a later version has another digit and is refused |
| 8 | 2 | number of topics |
| 10 | 2 | place of the contents topic in the index |
| 12 | 38 each | index, sorted by name |
| after it | | the topics |

An entry of the index:

| Offset | Size | Field |
|---|---|---|
| 0 | 32 | name, filled up with NULs, at least one |
| 32 | 4 | offset of the topic in the file |
| 36 | 2 | its length in bytes |

A topic is its title and a line feed, then lines of text. A line that begins with
a space is shown as it is; any other is a paragraph, to be wrapped; empty lines are
between paragraphs. The bytes that mark a link are `HLP_LINK`, `HLP_SHOWN` and
`HLP_ENDLINK` in `src/tui/tui_int.h`.

The file has no checksum. A reader must check that an entry lies within the file.
