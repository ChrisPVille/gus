# The search index (`words.gfi`, version 2)

Which words are in which files (DK-17), in `<config>/index/words.gfi`. `gus index`
makes it, or brings it up to date, and so does Search Index in Desk's Tools menu.
Find in Files asks it which files cannot have a hit and reads only the others:
the index never decides that there is a hit, so an old one costs time, not hits.
The setting `index.file` names an index that was made elsewhere, for instance on a
Unix system for the same disk; it is then only read.

`src/find/fnindex.c` reads it, `src/find/fnbuild.c` writes it, `gus dump` shows it.
Integers are big-endian; varints are those of gj.md. The header has 40 bytes:

| At | Bytes | |
|---|---|---|
| 0 | 8 | `GUSGFI`, CR, LF |
| 8 | 2 | version, 2: words of files in UTF-8 are those of the set of GUS |
| 10 | 2 | 0 |
| 12 | 4 | time when the work began, seconds since 1970, UTC |
| 16 | 4 | number of files |
| 20 | 4 | number of words |
| 24 | 4 | where the files begin |
| 28 | 4 | where the words begin |
| 32 | 4 | length of the whole |
| 36 | 4 | CRC-32 of the 36 bytes before |

**Directories** follow the header: their number (one byte), then for each a varint
length and the absolute path. Files outside of them are not known to the index.

**Files**, numbered from 1 in this order. For each:

- one byte: how many bytes its path has in common with the one before
- a varint, and as many bytes: the rest of the path
- one byte: the number of its directory
- one byte of flags; 1: always read this file (see below)
- four bytes each: time of the last change, and size

**Words**, sorted by bytes, in lower case, with at most 40 characters. For each:

- one byte: how many bytes it has in common with the word before
- one byte, and as many bytes: the rest
- a varint: how many bytes of file numbers follow
- the numbers of the files, ascending, each as a varint of what it is above the
  one before (the first: above 0)

The last 8 bytes are the checksum of the words.

## What it is safe to leave out

A file is left out of a search only if it is in the index with the time and the
size it has now and none of its words fits. It is read in any case if

- it was changed since, or is not in the index
- it was changed less than 3 seconds before the work began, so that a second change
  could have the same time (flag 1)
- it has a word of more than 40 characters (flag 1)
- the search has no word that the index could answer.

An index that is damaged or of another version is not used; all files are read.

## Writing

The index is made beside the old one and replaces it when it is complete and on the
disk: `files.tmp`, sorted runs of words `run1.tmp` and so on, `words.tmp`, then a
rename. `lock` in the same directory keeps a second session from doing the same.
Files whose time and size are as in the old index are not read again; their words
are taken from it. An interrupted run leaves the old index in use.

At most 8,000 files, 2,000 when it is made on DOS; the search reads the others.
