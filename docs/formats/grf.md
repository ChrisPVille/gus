# Record files: `.grf` (version 1)

A record file holds the records of one kind: the contacts of Cards, the events
of Cal, the tasks of Plan. It is text (FF-1), one record to a line, so that
`grep`, `diff` and `sort` work on it and version control shows what changed.
`src/rec` (gusrec.h) reads and writes it. The text is in code page 1252, lines end with
LF (CR LF on DOS; both are read).

    %gus rec 1
    %schema cards
    %sort name given
    %field name text:18 Last name
    %field given text:14 First name
    %field cat tags:14 Categories
    %field note memo Notes
    %next 4
    %rev 12
    @1	Babbage	Charles	maths,friends	Owes me a machine.\nAsk again.
    @3	Lovelace	Ada	maths

## Header

The first line is `%gus rec 1`. Another number means a later, incompatible
version: the file is refused (GE_VERSION). A first line of another kind is
GE_FORMAT. Then come lines `%key value`, up to the first record:

| Line | Meaning |
|---|---|
| `%schema NAME` | Which tool the file belongs to. Required. A file with the schema of another tool is refused, and Cards passes it on to that tool |
| `%sort FIELD ...` | Order of the records in the file, at most 3 fields; `-` before a name: descending |
| `%field NAME TYPE LABEL` | A column, in the order of the columns |
| `%next N` | Id for the next new record |
| `%rev N` | Counts changes, for the journal |
| any other | Properties of the tool that made the file. They are kept |

A field is `%field NAME TYPE[(ARGS)][:WIDTH] LABEL`. NAME has letters, digits
and `_`, at most 15. WIDTH is a hint for lists, in cells. LABEL goes to the end
of the line. At most 48 fields.

| Type | Value |
|---|---|
| `text` | One line |
| `memo` | Several lines |
| `int` | A whole number, 32 bits |
| `date` | `2026-12-29` |
| `time` | `09:30` |
| `stamp` | `2026-12-29 09:30`, local time |
| `bool` | `1`, or empty for no |
| `choice(a\|b\|c)` | One of the words. They sort in this order |
| `tags` | Words separated by commas, without blanks around them |
| `ref(SCHEMA)` | A record of another file: its id, a blank and a text to show, `17 Ada Lovelace` |

A field whose LABEL begins with `-` is hidden: kept, exported and searched, but
lists, details, forms and pages leave it out. A version of GUS that does not know
this shows it, with the `-`.

## Records

A record is a line `@ID`, a tab, and the values separated by tabs, in the order
of the `%field` lines. Empty values at the end are left out. In a value `\t`,
`\n` and `\\` stand for a tab, a line end and a backslash; a backslash before
another character stands for itself. A line has at most 7,800 bytes, a value
3,800, a file 8,000 records; what is larger is refused as a whole
(GE_TOOBIG), never cut.

A large file (over 16 KB) is read once when it is opened, for its checksum and
one for each piece of about 4 KB. Its text stays in the file, which GUS keeps
locked, and is read again through a small cache when it is needed; memory holds
ids, places and what has changed. A piece whose checksum is not the one it had
at first means that something else wrote into the file: the user is told, and
the document can be neither changed nor saved. After a save GUS reads from the
new file, from the moment it has taken the place of the old one. Only its first
records are looked at at first; the others follow in idle time, or at once
when something needs them. If one of the limits turns out to be exceeded then,
the user is told, the records before that place can be looked at, and the file
can be neither changed nor saved: it stays as it is. Nothing in the format
depends on this.

Ids are 1 or more and never used again. A record whose id is missing, 0, too
large or there already gets a new one, so lines can be added by hand as `@`,
a tab and the values.

GUS writes the records in the order of `%sort`: letters without regard to
capitals, by the first 40 bytes; empty values last; the id decides between equal
ones. A file in another order is read too, it only opens more slowly. If the
sort fields are the first fields and none descends, a sorted file needs no
sorting at all: schemas should be laid out that way.

Two copies of one document that several people change at a time hold the same
records, and a file saved from each can still differ: header lines other than
`%field` are in the order in which they were added there, and `%rev` counts the
changes each copy has seen. Records do not differ in their order, since the ids
decide where the sort does not. New ids in such a copy come from ranges that the
server has granted it, so they do not go up one by one
(docs/phase3/transform.md, 1.8).

An index beside the file (gri.md) keeps other orders and saves looking through
the file. It is made anew when it does not belong to the file's bytes.

## Versions

- A tool adds the `%field` lines it needs and the file lacks, at the end. So a
  new version of a tool can open an old file, and a user's own fields stay.
- Columns are found by name. A tool must not count on their order.
- A type that this version does not know is treated as `text`.
- Kept as they are (FF-3): unknown `%` lines, in their place; values beyond
  the last field; values that are not valid for their type; lines between the
  records that do not begin with `@`, which go to the end of the file. Blank
  lines are dropped.

## Cards

`~/gus/cards.grf` has the schema `cards`; its fields are in `src/res/cards.grc`
(STR_CD_SCHEMA). `gus cards --export csv` and `--export vcf` write other
formats, `--import` reads them. In CSV (RFC 4180) the first line has the names
of the fields; labels are accepted too. CSV is written in the character set of
the export dialog or of the setting `export.charset`, UTF-8 if nothing is chosen;
see "Text for other programs" in versions.md. vCards are read in versions 2.1 to
4.0 and written as 3.0 in UTF-8; what has no field goes to the notes, pictures
and keys are left out. `anniv` is the last field, as books from before
2026-12-29 lack it; it is written as X-ANNIVERSARY, which 3.0 does not know,
and read under that name and ANNIVERSARY (4.0).

`kind` and `members` (both hidden) came later as well. A record with kind `group`
is a group: `name` has its name, `members` the ids of the records in it,
`3,17,20`, groups among them. An id that is not in the book is passed over. Older
versions of GUS show a group as a contact with nothing but a name. In vCards it
has X-ADDRESSBOOKSERVER-KIND and -MEMBER, as 3.0 has no word for it; KIND and
MEMBER (4.0) are read as well.

A `%field` that is not in the schema is one of the user: Fields in the Tools
menu adds it at the end, with a name made from its label (`x_shoesize`). In
vCards it is `X-GUS-SHOESIZE;X-LABEL="Shoe size":`. In CSV it is a column like
all others.

`%different 3-17 4-9` says which pairs the user has declared not to be the same
person, so that Find Duplicates does not ask again. When the line is full the
oldest go.
