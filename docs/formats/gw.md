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
break before), `kn` (keep with next). Unknown flags are dropped with a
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
