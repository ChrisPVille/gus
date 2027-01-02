# Versions of the formats, titles and character sets

## Versions (AD-2)

A document names its format and major version in its first line (`%gus write 1`).
Unknown properties, fields and tags are kept, so most additions need no new number.
A program refuses a file with a higher major version ("made by a newer version of
GUS") and does not write to it.

| Format | Version | What older files lack or have | On opening | `gus migrate` |
|---|---|---|---|---|
| `.gw` | 1 | suggestions, comments, notes, merge fields, chapters, links, sections, pictures, contents and index came later | nothing to do | nothing to do |
| `.gs` | 1 | | nothing to do | nothing to do |
| `.gc` | 1 | a fifth field of a cell, the byte code of its formula; no stored values | the field is ignored, values are calculated | drops the field |
| `.grf`, cards | 1 | no field `anniv` | works without it | adds `%field anniv date Anniversary` |
| `.gss` | 1 | | nothing to do | nothing to do |

`src/maint/mtmigr.c` has this table: each format with its version and a chain of
steps. A step gets the file line by line and writes it as the next version wants it.

`gus migrate PATH...` says which files are of an older form. With `--write` it
writes them anew and keeps the old file beside them once: `BUDGET.GC1`, `book.gr1`;
a copy that is there is never replaced. The journal of the old file cannot be
applied to the new one, so the earlier versions in it can no longer be opened. A
document that is open, or whose journal has unsaved work, is left alone.

Not there yet: no format has had a second major version. When one gets it, opening
such a file has to run the same steps in memory first, and src/doc needs a place to
call them from. There is no export to an older version; none is needed while
all versions are 1.

## Dumps (FF-8)

| Format | Specification | `gus dump` |
|---|---|---|
| journal `.gj`, `.GWJ` ... | gj.md | yes |
| record index `.gi` ... | gri.md | yes |
| dictionary `.gsd` | gsd.md | yes |
| thesaurus `.gth` | gth.md | no |
| help `gus.hlp` | hlp.md | yes |
| search index `words.gfi` | gfi.md | yes |
| packet `.gsp` | gsp.md | yes |
| what two machines have in common `.gsx` | gsp.md | as bytes |

A new binary format adds a line to `dumpers[]` in `src/maint/mtdump.c`. Memory that
is swapped to `GUSSWAPn.TMP` has no format: the file means nothing to any other
session and goes when the session ends.

## File names and titles (FF-5, LT-4)

Names of files that GUS makes itself fit into 8.3: extensions have at most three
characters, and none depends on capitals. The long title of a document is inside
it:

| Format | Where |
|---|---|
| `.gw`, `.gs`, `.gc`, `.grf` | the line `%title TEXT` at the front, one line, up to 119 characters; in UTF-8 if the file says so (gw.md) |
| `.gt` (a template) | as the document it is a template of |
| `.gss`, `.gsd`, `.gsp` | none: they are known by their file names |

Desk shows the title of the file under the cursor and in the list of recent documents;
file dialogs show it, too, and windows have both, `REPORT.GW - Third-quarter
report`. Title, under Document in the File menu, changes it, and Title in the File menu of
the file manager does so for a document that is not open; neither renames the
file. A new document that has a title is offered a name made of it, on
DOS in 8.3: `The Garden, 2nd Year` becomes `THEGARDE.GW`, and
`THEGARD2.GW` if that name is taken.

`<config>/recent` is a list of paths, the newest first, one in each line; after a tab
follows the title the document had when it was last open. Lines without one are valid.
After a second tab follows the name of a module (`write`) if the user has opened the file
in another one than that for its extension, as with `gus write README`: from the list it
opens there again.

## Text for other programs

CSV, TSV, plain text and Markdown are written in the character set that the export
dialog or the setting `export.charset` names: `utf8` (the default), `1252`, `437`, `850`
or `ascii`, without a byte order mark. What the set has not is written as a tag: `{e'}`,
or `{u+20ac}` where no two signs stand for a character. vCard and iCalendar are always in UTF-8.
A tag in the text, `{u+0141}`, is written as the character wherever the set has it: always in UTF-8,
vCard, iCalendar, HTML, RTF and troff, and in TeX and PDF if it is a Latin letter. `{u+007b}` is a
brace there (but not in a PDF), for a text that is to have such a tag as it stands.

Reading such files, a sequence that is valid UTF-8 is that character, and any other byte
is code page 1252; on DOS the code page of the system. A character that GUS has not becomes
a tag like `{u+0159}`, and GUS says how many there were. [characters.md](../characters.md) has the
exact form of a tag.
