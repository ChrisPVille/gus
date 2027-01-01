# LaTeX and troff from Write (WR-32)

Written only, by `src/write/wrtex.c` and `src/write/wrtroff.c`; not in GUS for DOS. Both
are source to go on with, not pictures of the printed page: headings, lists,
footnotes, tables, alignment, page setup, header and footer are kept; the typesetter
breaks lines and pages itself. A chart is a line with its title.

## LaTeX

The class `article`, for LaTeX and pdfLaTeX, in code page 1252 (`\usepackage[cp1252]{inputenc}`).
It needs only `fontenc`, `inputenc`, `textcomp` and `longtable`, which come with every
LaTeX. Run it twice: `&P`, the number of pages, is a reference to the label
`guslast`. Commands the file defines: `\gustitle`, `\guscaption`, `\guscode`,
`\gussub`, `\gusstrike` and the page style `gus`.

## troff

For `groff -t -K latin1`, with no macro package: the characters 128 to 159 of code
page 1252 have their names of groff, as `\(lq`. The requests are in the file, with
macros for the head and foot of a page and for footnotes. Tables are for `tbl`. The
number of pages is not known to troff in one run.
