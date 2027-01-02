# RTF in Write (WR-32)

Read by `src/write/wrrtf.c`, written by `src/write/wrrtfo.c`; not in GUS for DOS. Any
file gives a document or an error (`GE_FORMAT` if it does not begin with `{\rtf`).

## Reading

| In the file | In the document |
|---|---|
| `\ansi`, `\ansicpgN`, `\pc`, `\pca`, `\mac`, `\'hh` | characters of code pages 1252, 437, 850 and of the Macintosh, as those of GUS; other pages are taken for 1252 |
| `\uN` with `\ucN` | the character if GUS has it, a look-alike, or a tag like `{u+03a9}` |
| `\b \i \ul...` `\strike` `\super` `\sub` | the same formats; every underline is one |
| a font of the family `\fmodern` or with fixed pitch | typewriter |
| styles | by name: `heading 1` is `h1`, `Normal` is `p`, and so on; others keep a name made of theirs |
| `\ql \qc \qr`, `\keepn`, `\pagebb`, `\page`, `\sect` | alignment, keep with next, a new page |
| `\ls`, `\ilvl`, `\pn...`, `\listtext` | lists to three levels; the marker itself is dropped |
| `\trowd`, `\cell`, `\row`, `\trhdr` | rows of a table, the first ones as header rows |
| `\footnote` | a footnote |
| fields `PAGE`, `NUMPAGES`, `DATE`, `TIME`, `TITLE`, `MERGEFIELD` | fields; of all others the result is kept as text |
| `\paperw`, margins, `\landscape`, `\pgnstart` | page setup |
| header and footer | the parts at the left, centre and right |
| `\title`, `\author` in `\info` | the title and author |

Left out: pictures, objects, colours, sizes and names of fonts, indents, hidden text
(`\v`) and text marked as deleted.

## Writing

`\ansi\ansicpg1252`, three fonts, the styles of the style sheet in use as RTF styles, page
setup, header and footer, footnotes and tables. Fields are RTF fields. A tag such as `{u+0141}` is written as `\u321?`. Of suggestions
the view chosen for the export is written. A chart is a line with its title.
