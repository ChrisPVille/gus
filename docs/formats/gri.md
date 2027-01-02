# The index of a record file: `.gi` (version 1)

Beside a record file (grf.md) GUS keeps an index: where the records are, the
orders that views had, and a few bytes for each record that Cal and Plan look
at in place of the record. With it a file opens without being looked through
or sorted. Written and read by `src/rec/recidx.c`.

| Unix | DOS |
|---|---|
| `dir/.name.ext.gi` | `NAME.EXI` (the last letter of the extension is `I`) |

It can be deleted at any time: the next opening finds everything in the file
itself, as versions of GUS without an index do, and writes a new one in idle
time. Tools that change record files need not know about it. On DOS a file
whose own name is that of its index has none. No index is written where the
directory cannot be written, and then all works without.

## When it is valid

The index is a function of the bytes of one record file, and names them by
length and checksum. The file is read whole and summed at every opening
anyway, so an index either belongs to these bytes or is not used. It has no
revision, no lock and no time, and is not forced to the disk. Writing begins
with a head of version 0; the real one, which holds the checksums of all parts,
comes last. Whatever part of that reaches the disk, the sums tell whether it is
one whole index.

Beyond that each record is looked at when it is entered: `@` must stand where
it begins, and a line end where the index says it ends. If one does not fit,
the index is dropped and the file is looked through.

Changes that the journal brings back (gj.md) are applied to what was read from
the index in the same way as changes by the user: the index is of the file, not
of the journal. After a save a new one is written, as the last stage of the save
or later in idle time; parts that did not change are copied. Import from the
command line writes it too, before it ends. While a file that has none is
looked through and indexed the status line says "being indexed".

## Layout

Numbers are in the byte order of the machine that wrote it; on a machine of
the other order the version does not fit and the index is made anew. Checksums
are the pair of sums that the journal uses (gj.md).

| Offset | Size | |
|---|---|---|
| 0 | 8 | `GUSGRI\r\n` |
| 8 | 2 | version, 1 |
| 10 | 2 | number of records |
| 12 | 4 | length of the record file |
| 16 | 8 | its checksum |
| 24 | 4 | id for the next new record |
| 28 | 1 | 1: lines end with CR LF |
| 29 | 1 | 1: the records are in the order of `%sort` |
| 30 | 1 | number of parts, 10 at most |
| 31 | 1 | 0 |
| 32 | 280 | 10 entries of 28 bytes, one for each part, unused ones 0 |
| 312 | 8 | checksum of the 312 bytes before |

An entry: kind (1 byte), bytes for each record (1), info (10), offset in the
index (4), length (4), checksum (8). Each part is an array with one element a
record, in the order of the record file but for ORDER.

| Kind | | Element |
|---|---|---|
| 1 | ID | the id, 2 bytes, or 4 if one is above 65535 |
| 2 | LEN | 2 bytes: length of the record without `@id`, its tab and the line end |
| 3 | ORDER | 2 bytes: which record of the file comes next in this order. Info: number of fields, up to 3 field numbers, bits of those that descend |
| 4 | KEYS | 2 to 16 bytes: the keys of a module. Info: their name |

An index with another version, more parts, or a part of another length is not
used. Whoever changes the layout raises the version; whoever changes what the
keys of a module mean gives them another name, and those of the old name are
left out when the index is written the next time.

## Keys in use

`cal2` (8 bytes, `ClKey` in src/cal/cal_int.h): first and last day as days
since 1970, 0 to 65534 (a repeating event: of all its dates; 65535: none, or
later), flags, and the rule if it is a simple one. `cal1` was the same before
events had zones; an index with it gets the new keys in its place.

`plan1` (6 bytes, `PlKey` in src/plan/pl_int.h): due and start day, status,
priority and flags (a reminder, comes after others, a date outside of 1970 to
2149), level in the outline.

## Many records in one operation

Imports journal operations of a kind that adds many records at once. In the
journal (gj.md) the bytes of such an operation are `B`, the first id as a
varint, then the records as in the file without `@id` and tab, each ended by
LF; the ids count up. `C` with the same bytes is its inverse and removes them.
Versions of GUS before this one do not know these operations: save, so that the
journal is empty, before opening the file with one of them.
