# Golden screens

Each `*.scr` file here is a screen that a test expects to see, character by
character and attribute by attribute. The helper is `tests/unit/scr_golden.h`;
it compares a virtual terminal or the memory driver's screen with a file.

    gus-screen 1            format and version
    size 80 24              columns and rows
    cursor 12 5             column and row from 0, or "cursor off"
    text                    one line per row, between bars
    |+- Open ---+   |
    attr                    one line per row, one letter per cell
    |aabbbbbaaaa....|
    legend                  what the letters mean
    a mono=01 color=1F sg
    b mono=01 color=1F

- In the text plane semigraphic characters (`SG_*`) appear as their ASCII
  look-alikes (`- | + # : ^ v < > *`), and other bytes outside 32..126 as `?`.
- In the attribute plane `.` is an ordinary character in the default
  attribute (mono 00, colour 07). Every other combination has a letter,
  given out in the order of appearance and listed in the legend. `mono` is
  the `SCR_*` flags and `color` the PC attribute byte, both in hexadecimal.
  `sg` marks semigraphic cells, so a line-drawing dash and a minus sign differ.

Tests find the files through the environment variable `GUS_TOP`, the top of
the source tree. Where it is not set (DOS and the CMMC-68) the comparison is
skipped with a note. To accept changed screens, run the host test with
`GUS_GOLDEN_UPDATE=1` as well, then read the difference before committing it:

    GUS_TOP=$PWD GUS_GOLDEN_UPDATE=1 make test
    git diff tests/screens
