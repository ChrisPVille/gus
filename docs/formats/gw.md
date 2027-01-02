# The `.gw` format: Write documents and Notes pages (version 1)

Line-oriented text. One line is one header or one paragraph. Lines end in
LF; CR LF is accepted on input and written on DOS (FF-1). A line has no length
limit.

## Header

```
%gus write 1
%charset utf-8
%title Third-quarter report
%style report.gss
%page a4 margins=25mm
```

- The first line is exactly `%gus write <major>`; a reader refuses a major
  version other than 1 with "unknown version" (FF-4). A leading UTF-8 byte
  order mark is not accepted.
- Every further line starting with `%` before the first paragraph is a
  property: `%key value` (one space, value may be empty). Keys match
  `[a-z0-9_-]{1,15}`. Unknown keys are kept and written back in their
  original order (FF-3). A key appears once; a repeat replaces the value.
- A header line that does not parse as a property is kept as the value of a
  property whose key is `_raw<n>` and written back verbatim without the
  key.

Known properties: `title`, `author`, `style`, `page`, `lang`, `header`,
`footer`, `rev` (the revision this snapshot represents, written by the
document service), `made` (GUS has written the text, `style`: the style
checker's report; its tables, lists and main headings are not spell-checked).

`page` is a paper (`a4`, `a5`, `letter`, `legal`) and words after it:
`landscape`, `margins=`, `top=`, `bottom=`, `left=`, `right=` with `mm`, `in` or
`pt`; `kern` (kerning pairs), `hyphen` (justified paragraphs are hyphenated);
for printers with characters only `cpi=` (10, 12, 15 or 17) and `lpi=` (6 or
8). Unknown words are ignored in print.

### Characters

What is ASCII is written as ASCII. If a document has any other character the
file is in UTF-8, and its second line says so: `%charset utf-8`. The line is no
property: GUS writes it, or leaves it out, as the text needs it. In memory, in
the journal, on the clipboard and in packets for other users a character is one
byte: the set of GUS, which is code page 1252 with its 218 characters above 127
(`src/core/guschar.c`).

Reading:

- With the line: UTF-8. A character that GUS has not becomes the mark
  `\c{u+0159}`, which is kept and written back. A byte that is no UTF-8 is taken
  as code page 1252.
- Without it, as 0.2.0-alpha1 and the versions before have written it: code page
  1252; but a sequence that is valid UTF-8 for a character of GUS is that
  character. This repairs what was typed on a terminal with UTF-8. Other bytes are
  kept. If the beginning of the file (one buffer) has nothing that is no UTF-8, the
  file is read as with the line: so a file that was written or changed in another
  editor loses no character that GUS has not.
- A character that GUS has not and that was typed, pasted or imported is the text
  `{u+0141}`, in the file `\{u+0141\}`. It means the same as the mark `\c{u+0141}`;
  exports write the character for both ([characters.md](../characters.md)).
- `%charset` with any other value is a property like others, and is ignored.

Older versions keep the line and show the bytes of UTF-8 one by one; what they
add is read as above. `.gs` and `.gss` have the same rules.

## Paragraphs

```
@h1 Results
@p Sales rose \b{12 per cent} over the second quarter.\fn{Unaudited figures.}
@li Hardware grew in every region
@li2 Fastest in the north
@p:c A centred paragraph
@tr North	1,200	1,410
```

A paragraph line is `@tag`, optional `:flags`, then, if there is text, one
space and the text. `@p` alone is an empty paragraph. A line that starts
with neither `%` nor `@` is read as `@p` followed by a space and the line
(lenient input); it is written back as `@p`.

Tags are style names, `[a-z0-9_-]{1,15}`. Built in: `p h1 h2 h3 h4 li li2
li3 ol ol2 ol3 quote code caption title tr th`. Any other tag (for example
`@table link=...`) names a style the reader does not know: the paragraph
keeps that style name and is written back unchanged.

Flags, comma-separated after a colon: `l`, `c`, `r` (alignment), `pb` (page
break before), `kn` (keep with next); `xi` and `xd` (whether the end of this
paragraph is a suggested insertion or deletion is the reverse of what the ranges
say, see below). Unknown flags are dropped with a
warning count (they cannot be represented in the 16-bit paragraph
attribute).

Table rows (`tr`, `th`) separate cells with TAB characters. TAB elsewhere is
a tab. See "Tables, sections and other objects" below.

An empty document is the header and one `@p` line. A file whose last
paragraph line is missing is still one (empty) paragraph.

## Inline marks

Inside paragraph text a backslash introduces a mark or an escape:

| Source | Meaning | Attribute |
|---|---|---|
| `\\` `\{` `\}` | literal backslash and braces | |
| `\b{...}` | bold | `TXA_BOLD` |
| `\i{...}` | italic | `TXA_ITALIC` |
| `\u{...}` | underline | `TXA_UNDER` |
| `\sup{...}` `\sub{...}` | superscript, subscript | `TXA_SUPER`, `TXA_SUB` |
| `\m{...}` | monospace | `TXA_MONO` |
| `\s{...}` | strike-through | `TXA_STRIKE` |
| `\ins{...}` `\del{...}` | suggested insertion, deletion | `TXA_SUG_INS`, `TXA_SUG_DEL` |
| `\fn{...}` | footnote with this text | `TXA_NOTE` |
| `\f{...}` | field, the text is its code (`page`, `pages`, `date`, `title`, `author`, `ref NAME` ..., see below) | `TXA_FIELD` |
| `\n` | a line break inside a paragraph is not supported in version 1; kept raw | `TXA_RAW` |

Marks nest (`\b{bold \i{and italic}}`); the attributes combine. Braces
inside a mark must balance or be escaped. An unknown mark, `\name{...}` or
`\name`, is kept: its complete source text, from the backslash to the
closing brace, becomes a run with `TXA_RAW` and is written back byte for
byte (FF-3). A backslash followed by anything else that is not a letter is
kept raw likewise.

On output a writer emits marks in the fixed order b, i, u, sup, sub, m, s,
ins, del, fn, f from outermost to innermost, opening and closing them only
where the attribute set changes, and escapes `\`, `{` and `}` in text. A
paragraph whose text begins with a space is written as it is (the single
separator space is not part of the text). Reading a file and writing it
back yields the same bytes when the file was written by this rule; any
readable file reaches that fixed point after one round trip.

Two footnotes, or two fields, side by side are two: `\fn{a}\fn{b}`. A writer puts
an empty mark `\b{}` between them, as writers always did for a reader that joins
them. Pieces of ONE note that differ in their look (`\fn{a}\b{\fn{b}}`), or that have
the mark of a comment, a suggestion or the like between them, belong together: files
were written so before each note had its own beginning. In a document that is open
the first character of each note and field has the attribute `TXA_FIRST`.

## Tables, sections and other objects

A table is a run of `@tr` and `@th` lines. In front of it there may be a line with
its settings; without one every column has the same share of the width:

```
@table cols=30mm,2*,* align=l,-,r rules=all
@th Name	Kind	Price
@tr Bolt	M4	2.50
@tr Sum		=SUM(ABOVE)
```

- `cols=` has for each column a length, `N*` for a share of what is left, or `*` or `auto`
  for one share.
- `align=` has `l`, `c`, `r` or `-`, which is the alignment of the row. A formula with
  `-` stands at the right.
- `rules=` is `all`, `rows` (between rows), `box` (around the table) or `none`.
- `link=`, `range=` and `sheet=` are explained below. Unknown words are kept.
- `@th` rows at the front are repeated on each page. A row with fewer cells than others
  has empty ones at its end.
- A cell that begins with `=` is a formula ([formula.md](formula.md)) with the cells of
  the same table as A1, B2, ...; every row counts, also `@th`. `ABOVE` and `LEFT` are the
  cells above in the column, without those of `@th` rows at the front, and to the left in
  the row. Only the formula is in the file. In Markdown, plain text, RTF and so on there
  is its value.

A length is a number with `mm`, `in` or `pt`; without one it is in mm.

A section break is a paragraph of its own. It counts up to the next one:

```
@section start=page cols=2 gutter=8mm line=0.5mm balance=1 restart=1<TAB>a5 landscape<TAB>left|centre|right<TAB>|&p|
```

- Words: `start=` is `page`, `here`, `odd` or `even`; `cols=` 1 to 6; `gutter=` the gap
  between columns; `line=` the thickness of a line in it; `balance=1` makes the last
  columns equally long; `restart=N` gives the first page the number N.
- Then, each after a TAB, the page as in `%page`, the header and the footer. What is
  empty or missing is as before the break.

Other objects:

- `@image w=60mm h=40mm<TAB>FILE` is a picture, an EPS file. FILE counts from the place of
  the document. Without `w` and `h` its own size counts; one of them gives the other.
- `@toc levels=3` stands in front of the table of contents: the lines `@toc1` to `@toc4`
  after it, `Heading<TAB>page`, which are made anew by the program.
- `@index cols=2` is the same for the index: lines `@ix1` and `@ix2` (entries below an
  entry) up to the line `@index end`.
- Codes of fields: `ref NAME` (text of the paragraph, or of the footnote, where the
  bookmark NAME is), `pageref NAME` (its page), `noteref NAME` (the number of the footnote
  in front of it), `bm NAME` (a bookmark: prints nothing), `xe TERM` or `xe TERM:PART`
  (entry for the index: prints nothing). Names that begin with `_` are made by the program.

These are ordinary paragraphs with styles of their own, and ordinary fields: a program
that does not know them keeps them, in the file as in the journal.

## Fields, files and tools

- The field `merge NAME` stands for the field NAME of a record in a mail merge
  (WR-26). NAME is without regard to capitals; `person` and `address` are made of the
  fields of an address book.
- `%data FILE` is the file with the records, from the place of the document.
- `%template NAME` makes a file in `<lib>/tmpl` or `<config>/tmpl` a template, and is its
  name in the list (WR-19). A new document made of it does not have the line.
- A paragraph `@chapter FILE` stands for the text of another document (WR-31).
  FILE counts from the place of the book. In files of this kind it is not looked into.
- `@table link=FILE range=RANGE sheet=SHEET` in front of the rows of a table: they
  are cells of a workbook (WR-27). A blank in a value is `%20` and a `%` is `%25`.
  Without a sheet the first one counts. Other words are those of the table.
- `@object chart link=FILE sheet=SHEET range=RANGE kind=KIND title=TITLE labels=...
  names=... x=... v1=... v6=...` is a chart, with the words of one on a slide
  ([gs.md](gs.md)) but for `link`, `sheet` and `range`. The numbers are those last read,
  so that it can be shown without the workbook. At most 3,000 bytes; an `@object` with
  another first word is kept as it is.

## Comments

A comment (WR-13) has a number, 1 to 65535. Its place in the text is given by
two marks without content that a reader needs to show, its text by a line of
style `cm` after the last paragraph:

```
@p The \cs{1}mill\ce{1} stood by the river.
@cm 1 0 open 1767000000 Ann Lee<TAB>Which \{one\}?\n{}There are two.
@cm 2 1 done 1767000060 Bob<TAB>The upper one
```

- `\cs{N}` and `\ce{N}` stand where the range of comment N starts and ends.
  Both at one place are an empty range: all of its text was deleted.
- `@cm N PARENT STATE TIME AUTHOR<TAB>TEXT`. PARENT is 0, or the number of the
  comment this one answers; an answer has no range of its own, and its STATE
  counts for nothing. STATE is `open` or `done`. TIME is seconds since 1970.
  AUTHOR has at most 31 bytes, TEXT at most 1000. In both `\\`, `\{` and `\}`
  stand for these characters, and `\n{}` for a line break.
- Lines are written in the order of the numbers.
- A `@cm` line of another form is an ordinary paragraph of the unknown style
  `cm`. If a number is used twice, the first line counts and the other
  is such a paragraph. Marks without a comment are dropped; a comment without
  marks gets the beginning of the text, one with only one mark an empty
  range there. `\cs{...}` with anything but a number is an unknown mark.
- Inside an unknown mark, which is kept byte for byte, there is no place for
  these marks: they are written after it.

A program that does not know comments keeps them by the rules above: the
marks are unknown marks, the lines paragraphs of an unknown style. There the
comments follow the text only as far as its user moves the marks with it.

## Suggestions

A suggestion (WR-14) is a change that is still to be accepted. Suggested text
has the mark `\ins{...}`, text that is to go stays in the file with
`\del{...}`. Who
suggested it is said as for a comment, with numbers from the same series:

```
@p The \sd{1}\del{old}\se{1}\si{2}\ins{new}\se{2} mill\sf{3}\b{ stood}\se{3}.
@sg 1 0 1767000000 Ann Lee<TAB>
@sg 2 1 1767000000 Ann Lee<TAB>
@sg 3 0 1767000060 Bob<TAB>-b
```

- `\si{N}`, `\sd{N}` and `\sf{N}` stand where the range of suggestion N starts:
  an insertion, a deletion or a change of the format. `\se{N}` ends each.
- To an insertion belong the characters of its range that have `\ins`, to a
  deletion those with `\del`; where ranges overlap, the shortest
  one of the kind has them. Other text in the range is not part of it.
- The end of a paragraph that is in the range of an insertion belongs to it, and
  so with a deletion. The flag `xi`, for a deletion `xd`, says that it is the
  other way: in such a range the end is no part of it, and outside of one it is
  suggested, by nobody in particular. The latter is rare: one user
  settles a suggestion while another one goes on with it. GUS 0.2.0 reads it as
  an end that is not suggested.
- `@sg N LINK TIME AUTHOR<TAB>DATA`. LINK is the suggestion this one goes
  with, or 0: a replacement is a deletion and an insertion, settled together.
  TIME and AUTHOR are as in `@cm`. DATA is empty but for a format.
- The text has the new format; DATA says what rejecting the suggestion gives
  back. For characters that is `+` or `-` and the name of a mark, for each
  that changed: `-b` for text made bold, `+i-u` for text that was italic and
  not underlined. For paragraphs it is `@`, the style if that changed, and
  after a colon flags as in a paragraph line, `n` for no alignment and `-pb`,
  `-kn` for a flag that was not there: `@p`, `@h1:c,-pb`.
- `@sg` lines stand among the `@cm` lines, in the order of the numbers. A
  `@cm` line can answer a suggestion.
- An `@sg` line of another form, or whose number is in use, is a paragraph of
  the unknown style `sg`; one whose number has no marks is dropped, and so
  are marks without a line. The text keeps `\ins` and `\del` in any case: it
  is shown as suggested, by nobody in particular.

- In the file of a document that is shared (`gj.md`, version 4), a suggestion
  of which no text is left keeps its line, and the DATA of that line begins
  with `!`. Others can still have text of it, or bring it back by an undo. Such
  a line has no marks. The file of any other document never has one: there the
  suggestion is dropped.

These additions leave the version at 1. A program that does not know them
keeps the marks and the lines as it does those of comments, and `\ins` and
`\del`, which version 1 always had. It loses only `xi` and `xd`: there, a
paragraph end that was suggested counts as accepted, and one that was to go
stays.

## Properties the program sets

`%rev N` is the revision (gj.md). `%history N` is the size in KB beyond which
the journal beside the document is made smaller, 0 to 9999; without it 64.
