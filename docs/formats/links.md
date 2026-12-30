# Links to anything in GUS

A link is text, so it can stand in every document. `src/app/applink.c`
(gusapp.h) reads, writes and follows it.

    [[gus:report.gw#Third Quarter]]
    [[gus:budget.gc#Sheet1!B3:D9|the budget]]
    [[gus:cards.grf#17|Ada Lovelace]]

`[[gus:PATH#POSITION|LABEL]]`: POSITION and LABEL may be missing.

- PATH is absolute, or is looked for in the directory of the document that has the
  link, then in that of the user's data (`~/gus`, GUSDATA). GUS writes a relative
  path where it can.
- POSITION is made and read by the module of the document alone, at most 79 bytes.
  If it is no longer there the document opens and the user is told.
- LABEL is what the reader sees.
- `%`, `#`, `|`, `[` and `]` in them are written `%25`, `%23` and so on. A whole
  link has less than 360 bytes and stands in one paragraph.
- `[[Title]]` without `gus:` is a link to the note with this title (notes.md).
- `mail:` at the beginning of PATH is kept for messages of Post. As long as there
  is no Post the user is told so.

| Document | Position |
|---|---|
| contact, group (`cards`) | id of the record: `17` |
| task (`plan`) | id of the record |
| event (`cal`) | id; with a date for one of a series, `17@2026-12-29` |
| note | text of a heading, or `par 12`, the paragraph |
| `.gw` | text of a heading, else name of a bookmark; or `par 12` |
| `.gs` | title of a slide, or `par 12`, a paragraph of the deck |
| `.gc` | cells as `Sheet1!B7` or `'Year 2026'!B3:D9`, or a name of the workbook; without a sheet, the one that is shown |

Texts are compared without case, cut to 79 bytes, and the first that fits is meant.
So Copy Link writes `par N`, counted from 1, for a heading or a slide whose text
stands further up, too, and where there is no heading. Such a link goes astray
when paragraphs are put in before it; a bookmark does not.

A module says how to get to a position with `app_go_set()`, and answers the
command `link.copy` with `app_link_copy()`. Ids are never used again (grf.md), so
a link to a record that was deleted does not lead to another one.
