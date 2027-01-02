# Packets of changes: `.gsp`, and `.gsx`, what two machines have in common

A packet carries what has changed in some documents to another machine, by
floppy, mail or file transfer (LT-10, SY-8). `src/sync` (gussync.h) writes and
merges it; `gus dump FILE.gsp` prints it. All documents of a packet belong to
one pair of machines, which know each other by names that their users choose.

What is merged how:

| Document | Unit | Changed on one side | Changed on both |
|---|---|---|---|
| Record file (`.grf`) | record, by id | that side's record | the text of the machine that merges stays; the other goes to `NAME-1.grf` beside it |
| ... deleted on one side | record | deleted | deleted; the changed text goes to that file, too |
| Any other | the whole file | that side's version; the old one goes to the trash with its journal | the file of the machine that merges stays; the other is put beside it as `NAME-1.EXT` |

The next packet back settles a conflict on both machines with what the merging
one has then. Operations are not merged: that needs the transformation of SY-9,
which belongs to Phase 3. A later version of this format can carry operations as
another kind of document; a reader refuses kinds it does not know.

## Packet

All of it is bytes: `varint` as in gj.md, `u32` big-endian, `text` a varint
length and that many bytes.

    magic       8 bytes, "GUSPKT1\n"; another digit is a later version, refused
    text        name of the sender
    text        name of the receiver
    u32         when it was written, seconds since 1970, UTC
    varint      number of documents
    documents
    'E'
    u32         CRC-32 of everything before it

Nothing of a packet is merged before this checksum was compared. A document:

    byte        'R' a record file, 'F' any other
    text        file name, without a directory; from DOS in small letters
    text        for 'R' the schema ("cards"), else empty
    u32         id of the document, the same on both machines, given by the one
                that sent it first
    varint      number of this packet for this document and receiver, from 1
    varint      number of the receiver's last packet that the sender has merged
    byte        1: complete, not only what has changed

A packet whose number is not higher than the last one merged is passed over.

### 'F'

    u32         checksum of the file
    u32         checksum of the receiver's version that the sender had last, 0: none
    byte        1: the contents follow, 0: the receiver has them
    byte        1: text, that is, the file begins with "%gus"
    varint      size
    bytes

The checksum is the CRC-32 of the contents, 1 if that is 0. In a text CR does not
count and is not sent; DOS writes it again.

### 'R'

The header lines of the file as texts, without `%rev`, then an empty one. Then the
records that the receiver may not have as they are, then a byte 0:

    'S' varint id, varint their id (0: not known), u32 seen, varint length, text
    'D' varint id, varint their id, u32 seen
    'A' varint id, varint their id, u32 sum, u32 their sum

The text is the line of the record (grf.md) without its id. `seen` is the checksum
of the receiver's text that the sender has merged last, 0 if none. The checksum of
a record is the CRC-32 of its line without tabs at the end, 1 if that is 0. 'D': the
record was deleted. 'A': both have the same; it tells the receiver the sender's id
and is repeated until the sender knows that a packet with it was merged.

For a record that comes, with the state below: it is unchanged here if its
checksum is `mine` or `seen`, and unchanged there if the checksum of what comes is
`theirs`. Both machines make new records with the same ids; the state has the pairs.
Fields that hold ids (`after` of Plan, `series` of Cal) are translated; an id whose
record is gone is left out.

If the receiver has a file of that name but no state for it, the two are taken
for the same if at least half of the records that come stand in it with the same
id and text. If not, the new one gets another name (`NAME-1`).

## State

`sync/XXXXXXXX.gsx` in the settings directory, one for each document and machine.
Losing it does no harm but this: the next packet is complete, and what was
changed on either side counts as changed on both.

    %gus sync 1
    %path /home/ada/gus/cards.grf
    %peer office                the other machine
    %me laptop                  our name there
    %id 08d731c5                of the document
    %out 7                      last packet written
    %in 4                       last packet merged
    %sums 69e503b7 69e503b7     of a document without records: here, there

An empty line follows, then for each record, up to a byte 0:

    varint id, varint their id, u32 mine, u32 theirs, byte

`mine` and `theirs` are the checksums of its text here and there when they last had
the same; their id is 4294967295 when the record was sent and nothing came back
yet. The byte: 0, or 1: an 'A' is due; from 2 on: it was first told in packet
number n with n mod 254 + 2 = byte. Ids go up to 65,535.
