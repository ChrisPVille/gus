# The `.gw` format: Write documents and Notes pages (version 1)

Line-oriented ASCII. One line is one header or one paragraph. Lines end in
LF; CR LF is accepted on input and written on DOS (FF-1). Bytes above 127
are data and are kept unchanged. A line has no length limit.

## Header

```
%gus write 1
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
document service).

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
break before), `kn` (keep with next); `xi` and `xd` (the end of this
paragraph is a suggested insertion or deletion, see below). Unknown flags are dropped with a
warning count (they cannot be represented in the 16-bit paragraph
attribute).

Table rows (`tr`, `th`) separate cells with TAB characters. TAB elsewhere is
a tab.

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
| `\f{...}` | field, the text is its code (`page`, `pages`, `date`, `title`, `author`, `ref name`, `toc`) | `TXA_FIELD` |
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
`\del{...}`, and the end of a paragraph has the flag `xi` or `xd`. Who
suggested it is said as for a comment, with numbers from the same series:

```
@p The \sd{1}\del{old}\se{1}\si{2}\ins{new}\se{2} mill\sf{3}\b{ stood}\se{3}.
@sg 1 0 1767000000 Ann Lee<TAB>
@sg 2 1 1767000000 Ann Lee<TAB>
@sg 3 0 1767000060 Bob<TAB>-b
```

- `\si{N}`, `\sd{N}` and `\sf{N}` stand where the range of suggestion N starts:
  an insertion, a deletion or a change of the format. `\se{N}` ends each.
- To an insertion belong the characters of its range that have `\ins` or `xi`,
  to a deletion those with `\del` or `xd`; where ranges overlap, the shortest
  one of the kind has them. Other text in the range is not part of it.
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

These additions leave the version at 1. A program that does not know them
keeps the marks and the lines as it does those of comments, and `\ins` and
`\del`, which version 1 always had. It loses only `xi` and `xd`: there, a
paragraph end that was suggested counts as accepted, and one that was to go
stays.

## Properties the program sets

`%rev N` is the revision (gj.md). `%history N` is the size in KB beyond which
the journal beside the document is made smaller, 0 to 9999; without it 64.
