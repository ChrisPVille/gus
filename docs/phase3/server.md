# The workgroup server, the wire protocol and the remote back end: design

This is the design for steps 3 to 8 of [the Phase 3 plan](../phase3.md): the server `gusd`
(SY-11), the sync wire protocol (interface contract ICD-10, SY-12), the client's remote back
end (SY-10), logins and roles (SY-13), presence (SY-14), the checksum exchange (SY-15), what
the protocol leaves room for (SY-17, Talk), the DOS client (LT-12 to LT-14) and
administration (AD-4 to AD-6). It is written so that a coding agent can build it step by
step without making design decisions. Section 9 has the order. Where a decision belongs to
the owner, section 10 lists it with a recommendation, and the text before it says which
answer the rest assumes.

[transform.md](transform.md) is binding and built through its step 9. This document does
not change it. It lays out the messages that transform.md names and leaves to ICD-10, and it
lists what has to be added to the built code (section 4.3 and section 9).

Every number here is derived, and the derivation is shown or named, or it is marked
**estimate**. Nothing in this document was measured on a target when it was written; what a
step has measured since says so (steps L3 and L4: sections 2.1 and 1.3). Section 10.3 lists what must be
measured first.

Words used, beside those of transform.md:

| Word | Meaning |
|---|---|
| Store | The directory of `gusd` with everything it keeps, `/var/gus` unless told otherwise |
| Library | The shared folders and documents in the store (DK-13) |
| Link | One connection between one client program and the server. It carries everything |
| Frame | One unit on a link: a kind, a channel, a length and a payload |
| Message | What a frame carries. A long message travels as several frames |
| Channel | A number on a link. Channel 0 is the link itself. Every other channel is one open document or service |
| Replica number | The number the server gives one local copy of one document, so that it knows the copy again |
| Slot | The place of a replica in `DocSrv.client[]` of a document, 0 to 31 (`DOC_SRV_CLIENTS`) |
| Shelf | The directory on a client that holds its local copies of shared documents |
| Feed | The server sends a client the revisions it lacks, a few at a time, as the link takes them |
| Epoch | A number of a document at the server that grows when revisions were lost (4.5) |

---

## 1. The wire protocol (ICD-10)

### 1.1 Layers

```
  doc_link_msg() / doc_srv_msg()      DocMsg               transform.md, built
  ----------------------------------------------------------------------------
  messages                            1.4 to 1.9           src/link/lkmsg.c
  frames, and long messages in parts  1.2                  src/link/lkframe.c
  protection of a frame (None: absent) 2.4                 src/link/lksec.c
  ----------------------------------------------------------------------------
  Unix socket   |   TCP   |   serial layer (1.3)           src/os, src/link/lkser.c
                                serial line
```

- **One framing serves all three transports.** A Unix socket and TCP carry the frames as
  they are. A serial line does not carry frames: it carries the same byte stream inside
  packets of a serial layer that adds escaping, a checksum, sequence numbers and resending
  (1.3). So the serial layer wraps the stream, and nothing above it knows which transport
  it has.
- **Addresses** (`os_net_listen()`, `os_net_connect()` in `gusos.h`): `unix:PATH`,
  `tcp:ADDRESS[:PORT]` with four numbers and no names, because looking up a name would
  wait, and `tty:DEVICE:SPEED`.
- **Byte order and alignment.** Every field is read and written byte by byte. A number is
  a varint as the tree has it (`gus_vput`, `gus_vget` in `guscore.h`: seven bits a byte,
  lowest first, bit 7 set on all but the last; a `u32` takes at most 5 bytes). Every number
  is as short as it can be: a receiver refuses one with needless bytes or with more than
  32 bits, so a message has one form only. The few
  fields of a fixed width are big-endian and are read with `gus_get16` and `gus_get32`.
  No field is ever reached through a cast of a pointer. So a 68010 never faults on an odd
  address, and an 8086 and a 68010 read the same bytes.
- **Text** is a varint length and that many bytes, with no zero at the end. Below: `str`.
- **A list** is a varint length in bytes and then a `DocOps` block exactly as
  `docxf.h` has it in memory: for each entry a length (2 bytes, big-endian), flags (1 byte)
  and the entry. The receiver checks the block with `doc_ops_at()` and counts the entries.
  Sending and receiving a list is a copy on every target. Below: `list`.

### 1.2 Frames

```
frame   := kind(1 byte)  channel(varint)  length(varint)  payload(length bytes)  [tag]
```

| Field | Meaning |
|---|---|
| `kind` | Bits 0 to 6: the kind of message, 1 to 127 (1.4). Bit 7: more of this message follows in the next frame of this channel |
| `channel` | 0: the link. 1 to 15 on DOS, 1 to 31 elsewhere: one open document or service (LT-13) |
| `length` | Bytes of payload, 0 up to the frame size that HELLO settled |
| `tag` | Only when a protection was settled in HELLO (2.4): its bytes are not counted in `length` |

- **Frame size.** Each side states in HELLO the largest payload it takes: 1,024 on DOS and
  4,096 elsewhere, as the specification says. The smaller one holds for both directions.
  It is never less than 256, and it is 256 until both HELLOs have been read.
- **Long messages.** A message longer than the frame size goes as frames with bit 7 set,
  and a last one without. The parts of one message follow each other on their channel;
  frames of other channels may come between them, but only whole messages: in each
  direction of a link one long message is on its way at a time (4.2 counts one block for
  a link). The largest message is 28,672 bytes
  (derived: a REMOTE with the ops of a batch, at most `DOC_OWN_MAX` 16,384, in 64 entries;
  64 names of 33 bytes; 32 notes of 222 bytes; 3 bytes before each of these; 26,098
  together; and it must stay under the
  32 KB of one memory block). A receiver takes the block for a long message from `gusmem`
  when the first part comes, lets it grow with what has come, and gives it back when the
  message is handled. If there is no memory for it the message is lost, and the link ends
  with BYE `GE_NOMEM`. A message
  that fits one frame is handled in the link's frame buffer and costs no block.
- **Unknown kinds.** A frame of a kind the receiver does not know, or does not know from
  this side or on such a channel (0, or a document's), is passed over, and
  answered with ERROR `GE_UNSUPPORTED` if it came to the server on channel 0 and is of the
  kinds 16 to 31 or 72 to 79: these are for requests, and the first byte of their payload is
  the request number. Nothing else that is unknown is answered. A
  payload may be longer than the receiver expects: the rest is passed over. That is how a
  later minor version adds fields and kinds.
- **A frame that cannot be right** (a channel that is not open, a length over the frame
  size, a list that `doc_ops_at()` refuses, a message over 28,672 bytes, a field that
  goes past the end, a value or a name outside what the tables and limits allow) ends the link:
  the receiver sends BYE `GE_FORMAT` and closes. (A channel is open until both sides have
  sent CLOSE: 1.6.) `doc_link_msg()` and `doc_srv_msg()`
  returning an error do the same, as `doclink.h` asks.
- **Damage.** A frame has no checksum of its own. TCP and the serial layer have theirs,
  and a Unix socket does not change bytes. So the frames guarantee only that whatever
  comes is refused, passed over or read as a valid message, without harm to the
  receiver: a byte changed inside a text or a number is not seen here. A changed
  operation shows at the next CHECK. Only a protection (2.4) finds every change.

### 1.3 The serial layer

Used on a serial line at 300 to 115,200 bits a second, 8 data bits, no parity. Both
directions are the same. Built by step L4 (`src/link/lkser.h`, `t_lkser`); what the step
changed is listed at the end of this section, and the figures here were measured with
the test's model of a line (`t_lkser measure`).

```
packet  := 7E  body  7E                    one 7E may end a packet and begin the next
body    := control(1)  ack(1)  data(0 to 256)  crc(2)          before escaping
escape  := the bytes 7E, 7D, 11, 13, 91 and 93 of a body are sent as 7D and the byte
           with bit 5 turned round (exclusive-or 20 hex)
crc     := CRC-16 as gus_crc16() (CCITT-FALSE), over control, ack and data, all its bits
           turned round (exclusive-or FFFF hex), big-endian
```

The bytes 11, 13, 91 and 93 that come without 7D before them are the line's own XON and
XOFF: the receiver passes over them. 7D before any byte but the six makes the packet a
damaged one. On a line of 7 bits, or with a parity bit in the byte, no packet is right, so
no link comes up.

| `control` | Kind | Meaning |
|---|---|---|
| `00nnnnnn` | DATA | `data` is the next bytes of the stream. `nnnnnn` is the number of this packet, counted modulo 64 |
| `01000000` | ACK | No data |
| `10000000` | REJECT | No data: send again from packet `ack` on. Sent once for each gap |
| `1100000r` | RESET | `r` 0: a new stream begins, answer me. `r` 1: the answer. Both sides then count from 0. `ack` is 0, and `data` is the number of the stream, 4 bytes big-endian: the client chooses another one for each start, the answer repeats it |

Except in a RESET `ack` is the number of the next packet that the sender of this packet
expects.

| Rule | Value | Why |
|---|---|---|
| Data in one packet | at most 64 bytes up to 2,400 bits a second, 128 up to 9,600, 256 above | A lost packet costs at most about 0.15 s of line to send again (128 + 6 bytes at 960 bytes a second) |
| On a bad line | Each time packets are sent again, the most for new packets is halved, down to 16 bytes. After 16 packets acknowledged without that it is doubled | With 1 byte in 100 damaged three of four full packets arrive damaged, and the line would be given up after 2 KB or less |
| Handing out | The layer gives the line a new packet only when the line has less than one full packet, or 60 ms, still to send. It works that out from the speed | An acknowledgement must not wait behind a whole window; the times below count on it |
| Window | 4 packets not yet acknowledged | 4 x 136 bytes fit the 1 KB that `os_ser_open()` has on DOS |
| Acknowledging | With the next DATA packet. Without one: after the second packet received, or 200 ms after the first | Half of the traffic of typing is acknowledged for nothing |
| Sending again | All packets not acknowledged, when the last byte of the oldest left longer ago than three times the time of a full packet plus 200 ms, and at least 600 ms (0.62 s at 9,600), or at once on REJECT | The least time: a program that is busy for some seconds must not lose its links on a fast line. Go back, no buffer for packets out of turn: the DOS client has no room for one |
| A packet with a wrong CRC, or out of turn | Dropped. REJECT is sent if none was sent for this gap, and again when the packets behind the gap come a second time without it | |
| A packet that was there already | Dropped and acknowledged at once | The acknowledgement was lost |
| The line counts as dead | The same packet sent 10 times with no acknowledgement; or the line has taken no byte for 10 times the time of sending again | Measured with a message of 20 bytes: 81 s at 300 bits a second, 12 s at 2,400, 6.5 s at 9,600, 6.0 s at 115,200 |
| Start | The client sends RESET 0 once a second, at most 30 times. The server answers each with RESET 1, and the client that one with an ACK at once. The server repeats RESET 1 once a second until it has heard something else than a RESET; before that it sends nothing and tells nobody | |
| The number of the stream | One number is one stream and never begins a second time. A RESET 0 with the number that the server has is the same call again. With another number it means that the other side began anew: the link above is told "down", then "up". A RESET 1 with another number than the client's is ignored while it calls, and ends the link when one is up | RESETs are sent more than once, and a line that has stopped gives them out late, together with data of the stream before |
| Flow control of the line | RTS and CTS where the cable has them (`OS_SER_RTS`). That is so if CTS is on when the line is opened: without the wire it is off. XON and XOFF are never sent as data, so a line that uses them works too | |

The cost is 5 bytes a packet, 6 when it stands alone, and about one byte in 43 for
escapes in data that is not text (6 of 256 values). Measured, for a message that goes
alone:

| Message | 7 bytes | 19 | 28 | 33 | 48 | 60 | 128 |
|---|---:|---:|---:|---:|---:|---:|---:|
| More on the line, 10 bytes of any value and the rest letters | 6.3 | 6.3 | 6.3 | 6.3 | 6.3 | 6.3 | 6.3 |
| The same, all bytes of any value | 6.3 | 6.5 | 6.8 | 6.9 | 7.2 | 7.5 | 9.1 |

An ACK alone has 6.1. What a line of 9,600 bits a second (960 bytes a second) carries of a
stream with bytes of any value, the mean of ten lines:

| Damaged | One way | Both ways at once, each | |
|---|---:|---:|---|
| Nothing | 890 bytes a second | 890 | 6.3 % more on the line than in the stream |
| 1 byte in 10,000 | 860 | 800 | |
| 1 in 1,000 | 680 | 540 | |
| 1 in 100 | 290 | 240 | The line is sometimes given up: 2 of 10 within 50 KB one way, 6 of 10 both ways. With packets that stay at 128 bytes: all, after 2 KB or less |

**What the check sees.** Every damage of one or two neighbouring bytes inside a packet,
as long as it does not make or destroy a 7E, a 7D or a flow control byte; of everything
else all but one in 65,536. In 1,500,000 random streams on very bad lines 44 of 5.4 million
damaged packets passed. At 9,600 with one byte in 10,000 damaged, a packet is damaged about
every 10 s of full traffic, so one passes in a week of it at the most; on a line that is in
order, practically never. That is enough under the messages, because what matters is checked a
second time: a first copy and an upload by their CRC-32, and the text of a document by
CHECK, which also finds an OP that reached the server changed, since the client has the
right one in its copy. Two more bytes for a CRC-32 in each packet would cost a typed letter
8 %, and are not worth it.

**What step L4 changed** in the first form of this section, and why:

- The CRC is turned round. Without that the check does not see a zero byte added behind a
  packet, which is what a disturbance on a serial line looks like, nor a last byte lost that
  was zero (one packet in 256).
- The number of the stream in RESET, and the server's silence until it has heard the client.
  Without them the second of two RESET 0 began the server's stream anew while the client's
  went on, and data was lost without a word.
- Smaller packets on a bad line, REJECT for a second loss, and handing out by the speed of
  the line, all within what the packets allow.

`os_ser_*` has one line at a time, for Term. While a link uses the line, Term cannot open
another one on DOS. That is stated in the message Term gives; more than one line is not
built now.

### 1.4 The kinds of messages

"C" is sent by the client, "S" by the server. A request on channel 0 that is answered
carries a request number `q` (1 byte, 1 to 255, chosen by the client, used again only
after the answer).

| Kind | Name | By | Channel | Purpose |
|---:|---|---|---|---|
| 1 | HELLO | C, S | 0 | Versions, sizes, what each side can do (1.5) |
| 2 | AUTH | C, S | 0 | The login (2.1) |
| 3 | SECURE | C, S | 0 | Reserved for the key exchange of step 5a (2.4) |
| 4 | PING | C, S | 0 | "Are you there", with one byte that PONG repeats |
| 5 | PONG | C, S | 0 | The answer |
| 6 | BYE | C, S | 0 | The link ends: a `GE_` code and a text |
| 7 | ERROR | S | 0 | Request `q` failed: a `GE_` code and a text |
| 8 | DONE | S | 0 | Request `q` is done: a number, its meaning by the request |
| 9 | WINDOW | C, S | any | The receiver of a first copy or an upload takes so many bytes more (1.8) |
| 10 | NOTIFY | S | 0 | Reserved: mentions, invitations, messages (section 7) |
| 16 | LIST | C | 0 | The entries of a folder (3.4) |
| 17 | ENTRY | S | 0 | Some of them. DONE says that it was the last |
| 18 | MAKE | C | 0 | A new folder, or a place for a document that will be sent |
| 19 | MOVE | C | 0 | Another name or folder |
| 20 | TRASH | C | 0 | Into the trash, out of it, or gone for good |
| 21 | ROLES-ASK | C | 0 | Who has which role on an entry |
| 22 | ROLES | S | 0 | The answer |
| 23 | ROLES-SET | C | 0 | Give or take a role |
| 24 | NAMES-ASK | C | 0 | The users and groups, for the share dialog |
| 25 | NAMES | S | 0 | The answer |
| 26 | PASSWORD | C | 0 | A new password, as its stored form (2.3) |
| 27 | ADMIN | C | 0 | Status, pause, go on, stop: the server's own tools (4.8) |
| 28 | TEXT | S | 0 | Lines of text in answer to ADMIN |
| 32 | OPEN | C | new | Attach to a document (1.6) |
| 33 | OPENED | S | it | The answer |
| 34 | CLOSE | C, S | it | The channel ends |
| 35 | SNAP | S | it | A piece of the first copy |
| 36 | SNAP-END | S | it | It is complete: revision, length, CRC-32 |
| 37 | PUT | C | it | A piece of a document that is shared for the first time |
| 38 | PUT-END | C | it | It is complete |
| 39 | PROGRESS | S | it | The server is at work for this channel: done, of |
| 48 | OP | C | it | `DOC_M_OP` |
| 49 | CATCHUP | C | it | `DOC_M_CATCHUP` |
| 50 | ACK | S | it | `DOC_M_ACK` |
| 51 | REMOTE | S | it | `DOC_M_REMOTE` |
| 52 | NAK | S | it | `DOC_M_NAK` |
| 53 | STALE | S | it | `DOC_M_STALE` |
| 54 | JOINED | S | it | `DOC_M_JOINED` |
| 55 | CHECK | S | it | `DOC_M_CHECK` (SY-15) |
| 56 | GRANT-ASK | C | it | More identifiers of a kind (transform.md 1.8) |
| 57 | GRANT | S | it | A range of identifiers |
| 58 | PRESENCE | C, S | it | A cursor and a selection (SY-14) |
| 59 | WHO | S | it | A colleague came or went |
| 60 | VERSION | C, S | it | A named version (transform.md 2.4) |
| 61 | ROLE | S | it | The role of this client on the document has changed |
| 64 to 71 | | | | Reserved: append logs (Talk, activity), section 7 |
| 72 to 79 | | | | Reserved: messages and notifications, section 7 |
| 96 to 127 | | | | Never given out: experiments |

The payloads that no other section lays out. A code is 1 byte everywhere: a positive
`GE_` code, or 0.

| Kind | Payload |
|---|---|
| PING, PONG | 1 byte |
| BYE | code, text (str) |
| ERROR | `q`, code, text (str) |
| DONE | `q`, number (varint) |
| WINDOW | bytes (varint) |
| CLOSE | From the client: nothing. From the server: code |
| SNAP, PUT | the bytes of the piece, all of the payload |
| SNAP-END | revision (varint), length (varint), CRC-32 (4 bytes) |
| PUT-END | length (varint), CRC-32 (4 bytes) |
| PROGRESS | done (varint), of (varint) |
| PASSWORD | `q`, salt (8 bytes), `n` (varint), `SK` and `VK` (16 bytes each), covered as 2.3 says, check (16 bytes) |
| ADMIN | `q`, what (1 byte: 1 status, 2 pause, 3 go on, 4 stop), argument (str, empty for these) |
| TEXT | `q`, text (str): some lines. DONE `q` follows the last TEXT |
| NOTIFY | Not laid out yet: section 7 |

ENTRY, ROLES, NAMES and the operations of a list go on to the end of the payload or of
the list: a later minor version cannot add a field behind them. In a REMOTE whatever
follows the notes is the first revision, so a later field has to come after that one.

### 1.5 HELLO, versions and limits

The client sends HELLO first. Nothing else is accepted before both HELLOs, and after them
nothing but AUTH, SECURE, PING, PONG and BYE before the login is complete.

| Field of the client's HELLO | Form | Meaning |
|---|---|---|
| mark | 3 bytes `47 55 53` | "GUS": this is the protocol |
| newest, oldest | 2 bytes, 1 byte | The newest version it speaks, as major and minor, and the oldest major. Now `1 0` and `1` |
| frame size | varint | 1,024 on DOS, 4,096 elsewhere |
| message size | varint | 28,672; never less than the frame size |
| formula code | varint | `FM_CODE_VERSION`, the value of `fm_code_version()` as a constant (transform.md 1.6.2, point 4). It says which program this is, not what is installed: a DOS machine without MATH.OVL and CALC.OVL sends it, too |
| edition | 1 byte | Bit 0 Full. Bit 1 merges operations after being away (a Lite client without `docsync` has 0, 6.4) |
| line speed | varint | Bits a second divided by 100, or 0 if not known (a socket) |
| protections | 1 byte count, then 1 byte each | What it can do, best first. `0`, None, is always among them |
| exchanges | 1 byte count, then 1 byte each | Key exchanges it can do. `0`, none, always |
| logins | 1 byte count, then 1 byte each | `1`: the login of 2.1. `2`: by account (2.6), named only on a `unix:` link |
| program | str | Its version, for the log: "0.3.0" |
| machine | str | Its host name, for the log and for "who has this open" |

| Field of the server's HELLO | Form | Meaning |
|---|---|---|
| mark | 3 bytes | As above |
| version | 2 bytes | The version that holds: the newest that both speak |
| frame size, message size | varint, varint | What holds: the smaller of both |
| formula code | varint | The server's |
| protection, exchange, login | 1 byte each | What holds: its choice among what the client named |
| ping | 1 byte | Seconds of silence after which the client sends PING. 0: never (1.9) |
| pace | varint | The least time between two batches of one document that it asks of this client, in ms: 100 or more (4.9) |
| store | 8 bytes | A number made once for this store. A client keeps it with its copies, and knows by it that a server of the same name is another store |
| time | varint | Its clock, seconds since 1970 |
| name | str | What it calls itself, for the screen |

- **Versions.** If no major version is common, the server sends BYE `GE_VERSION` with a
  text that names its versions, and the client shows it. A minor version only adds kinds
  and fields at the end of payloads (1.2), so the two minors need not be equal.
- **Formula code.** If the two numbers differ, the client attaches workbooks read-only
  (transform.md, question 8). The server refuses an OP on a workbook from such a link with
  NAK `GE_VERSION` all the same.

| Limit | Value | Source |
|---|---|---|
| Frame payload | 1,024 DOS, 4,096 elsewhere; at least 256 | specification |
| Message | 28,672 bytes | 1.2 |
| Channels of one link | 15 DOS, 31 elsewhere | a table of 16 or 32 entries with channel 0 |
| Links to one server | 16; a setting up to 64 | estimate of what 4 MB hold, 4.2 |
| Replicas of one document | 32 | `DOC_SRV_CLIENTS` |
| Name of a user or group | 1 to 16 bytes, no space, colon, comma, slash or control character | `DocNote.who` has 17; the comma separates names in `groups` (2.5) |
| Password | at most 64 bytes | |
| Rounds of stretching (`n`) | 1 to 1,024 | 2.1 |
| Name of a folder or document | 1 to 63 bytes, none of `/ \ :` and no control character | |
| Folders below each other | 8 | |
| Request numbers open at a time | 4 | |

### 1.6 Opening a document: one link carries them all (LT-13)

A client has one link to one server. Every shared document it has open is a channel on
it. The client picks a free channel number and sends OPEN on it.

| Field of OPEN | Form | Meaning |
|---|---|---|
| document | varint | Its number in the library (4.4) |
| replica | 4 bytes | The replica number of the local copy, 0 if there is none yet |
| epoch | varint | That of the local copy, 0 if none |
| revision | varint | The server's revision that the local copy has (`DocLink.srv_rev`) |
| batch | varint | The sequence number of the last batch it sent (`DocLink.seq`) |
| flags | 1 byte | Bit 0: I have no copy, send one. Bit 1: I have a part of one, as named below. Bit 2: I will send the document (first sharing). Bit 3: I only want to read |
| window | varint | Bytes of first copy it takes before it says WINDOW again |
| copy revision, CRC, offset | varint, 4 bytes, varint | Only with bit 1: the first copy I have a part of, and how many bytes of it |

| Field of OPENED | Form | Meaning |
|---|---|---|
| status | 1 byte | 0, or a positive `GE_` code: the channel is closed again. `GE_PERM`, `GE_NOTFOUND`, `GE_NOMEM` (the server is at its cap, 4.2), `GE_TOOBIG` (32 replicas), `GE_BUSY` (paused for a backup) |
| role | 1 byte | 1 viewer, 2 commenter, 3 editor, 4 owner |
| slot, mark | 1 byte, 1 byte | The slot, and the letter that colleagues see for this client (5.5) |
| replica | 4 bytes | The replica number, new if OPEN had 0 |
| epoch | varint | The document's, now |
| revision | varint | The server's, now |
| batch | varint | The last sequence number it took from this replica |
| what follows | 1 byte | 0: nothing; send CATCHUP. 1: a first copy follows. 2: your copy holds revisions that were lost here (4.5): put it aside, a first copy follows. 3: send the document (PUT). 4: your copy is not known any more: as 2 |
| size, copy revision, CRC, offset | varint, varint, 4 bytes, varint | With 1, 2 and 4: the length of the first copy, the revision it is, its CRC-32, and the offset it begins at (not 0 if a part could be taken up again) |

Before OPENED the server sends PROGRESS on the channel, once a second, while it reads the
document into memory (4.1; done is of 1,000 then) or saves it for the first copy (1.8; bytes).
The client keeps waiting: OPENED still comes.

After OPENED with 0 the server sends a WHO for everyone attached (5.5) and a GRANT for
each kind of identifier (1.7). The client attaches (`doc_link_open()` with the revision
and the batch number) and sends CATCHUP. The server feeds it the revisions it lacks and
ends with JOINED. From OPENED to the CATCHUP the server sends this channel no REMOTE; the
feed brings them (4.7).

CLOSE from the client ends the channel: `doc_srv_leave()`. CLOSE from the server has a
`GE_` code: the document was deleted, the role was taken away, or the server cannot serve
it any more (a full disk). The client goes on with its local copy, detached.

**CLOSE and what crosses it.** Each CLOSE is answered by a CLOSE; that of the server then
has the code 0. A side that has sent its own takes the other's as the answer, also when the
two have crossed, and does not answer it. The channel counts as open until both have passed:
what the other side had sent before it saw the CLOSE still comes, is passed over, and does
not end the link. Only then can the client use the number again. An OPENED with a status
that is not 0 closes the channel by itself, without a CLOSE.

### 1.7 The messages of a document

These carry `DocMsg` of `doclink.h`. `DocMsg.who` does not travel as text: the server
sends the slot, and the client finds the name in what WHO told it (`""` if it has none).

| Kind | Payload, in order | `DocMsg` |
|---|---|---|
| OP | revision (varint), batch (varint), operations (list), names (list) | `rev`, `seq`, `ops`, `names` |
| CATCHUP | revision, batch, form (1 byte), most (varint) | `rev`, `seq`, `most` (if more revisions than that have to come: STALE instead; 0: all). Form 0: each revision, as built. 1 and 2: for the merge of transform.md 8.3 and 8.4, section 5.4 |
| ACK | batch, revision | `seq`, `rev` |
| REMOTE | revision, slot of the author (1 byte; 255: nobody, his slot was given to somebody else, 4.4), batch (0 if not the receiver's own), operations (list), names (list), notes (list), and only in answer to CATCHUP form 1 or 2: first revision (varint) | `rev`, `who`, `seq`, `ops`, `names`, `notes` |
| NAK | batch, revision, why (1 byte, a positive `GE_` code or 255 for `DOC_XF_REFUSE`), slot of the colleague (255: none) | `seq`, `rev`, `why`, `who` |
| STALE | revision, batch, why (1 byte: 0, or a positive `GE_` code; `GE_NOTFOUND`: the revisions are not there any more, the document is needed anew) | `rev`, `seq`, `why` |
| JOINED | revision, batch | `rev`, `seq` |
| CHECK | revision, sum (4 bytes) | `rev`, `sum` |
| GRANT-ASK | kind (str), how many (varint) | |
| GRANT | kind (str), first (varint), how many (varint) | |
| VERSION | From the client: label (str). From the server: revision, slot of who asked, time, label | |
| ROLE | role (1 byte) | |

- The kinds of identifiers are the words the types use: `cmt` for a text; `rec` for a
  record set; `sheet`, `name` and the prefixes of numbered keys (`note`, `chart`, `cond`
  and so on, as `ca_grant()` takes them) for a workbook. The sizes of grants are those of
  transform.md 1.8. How the server keeps count is in 4.3.
- VERSION: the server writes the NAME entry at the revision it has then and sends
  VERSION to everyone attached, the asker included; each writes the same NAME at that
  revision. A viewer or commenter who asks gets ROLE with its role as the answer, and no
  version.

**Sizes, measured** (`t_lkframe`, with what Write and Calc send). A typed character in a text of up to 16,383 characters is a bare
operation of 7 bytes: RETAIN (1) and the position (2), INSERT (1), the attributes (1), the
length (1), the character (1). With revisions and batch numbers below 16,384 (2 bytes
each):

| Message | Bytes | Made of |
|---|---:|---|
| OP with one typed character | 19 | 3 for the frame, 2 revision, 2 batch, 1 + 3 + 7 the list, 1 an empty list of names |
| ACK | 7 | 3, 2, 2 |
| REMOTE with it | 20 | 3, 2 revision, 1 slot, 1 batch, 11 the list, 1 names, 1 notes |
| The same three in a long session (revision over 16,383, position over 16,383) | 21, 8, 22 | one byte more for each such number |
| Each further character typed into the same batch | 1 | it joins the operation |
| OP with a number entered into a cell | 28 | the bare CELLS is 16: kind, sheet, 2 code version, 3 place, 1 tag, 8 the number |
| OP with a label of 12 characters | 33 | the bare CELLS is 21 |
| OP with a short formula | 32, 41 | `=SUM(B1:B8)`, `=ROUND(B7*1.19,2)` |
| OP with one field of a record, 12 characters | 29, derived | the bare `s` is 17 |
| A REMOTE is always one byte longer than its OP | | |
| PRESENCE in a text, from the client and to a colleague (9, 10 from position 16,384 on) | 8, 9 | 3, 1 slot (to a colleague), 1 state, 1 count, 2 position, 1 length of the selection |
| PING, PONG | 4 | 3, 1 |
| On a serial line each of these | 6.3 more, measured | one packet (1.3) |

The specification's "about 12 bytes" for a batch with one character becomes 19.

**A REMOTE that is too long.** A batch can name up to 256 words, and lists can grow in the
transform, so a REMOTE can come to more than a message holds. The server then leaves out the
notes. If it is too long without them, the server refuses the batch with NAK `GE_TOOBIG`
before it applies anything (4.3, A10). `lk_remote_fits()` of `guslink.h` answers both.

**Rates, derived.** A client sends a batch of one document at most every 100 ms, and only
when the one before is acknowledged (transform.md 3.3).

| One user | Batches a second | From the client | To the client | To each colleague in the document |
|---|---:|---:|---:|---:|
| Types 5 characters a second | 5 | 95 bytes a second | 35 | 100 |
| Types 8 characters a second | 8 | 152 | 56 | 160 |
| Types 12 characters a second (nobody does for long) | 10 | 192 | 70 | 202 |
| Enters a number into a cell every 2 seconds | 0.5 | 14 | 4 | 15 |
| Moves the cursor and changes nothing | at most 2 | 16 | 0 | 18 |
| Does nothing | 0 | 0 | 0 | 0; on TCP and serial a PING of 4 bytes every 30 s |

So a typing user sends 95 to 190 bytes a second and gets 35 to 70 back, and each
colleague in the same document gets 100 to 200. This replaces the architect's estimate of
50 to 150 bytes a second for a typing user. On a serial line add 6 bytes for each batch:
125 to 250 out. A client in a document where four others type 5 characters a second each
gets 400 bytes a second, 420 on a serial line when the server fills its packets: 44 % of a
line of 9,600 bits a second (960 bytes a second).

**A join**, with a local copy that is up to date and four colleagues in the document:
OPEN 18, OPENED 18, four WHO of 22 (with names as Piet Hein), a GRANT of 10, CATCHUP 9,
JOINED 7, four PRESENCE of 9: 186 bytes. The start of a link: the two HELLOs 38 and 37, the
login 79: 154 bytes. A first
copy costs the length of the document, 4 bytes for each piece, and on a serial line 6 for
each packet (1.8).

The unit test of step L2, `t_lkframe`, pins these sizes, and the bytes of an example of
every kind.

### 1.8 First copy, catch-up and upload in pieces

**The first copy** is the document file as the server saved it last, at a revision that
OPENED names. It is sent as SNAP frames, each with the next bytes of the file and nothing
else, and SNAP-END with the revision, the length and the CRC-32 (`gus_crc32`) of the file.

| Rule | Value |
|---|---|
| A piece | At most the frame size; on a link that stated its speed, at most a quarter of what the line carries in a second (240 bytes at 9,600). So a key typed into another document waits behind at most one piece, a quarter of a second |
| Window | The server sends pieces only while the client's window has room. OPEN gives the first window, WINDOW adds to it when the client has written pieces to its disk. Default: 4 frames |
| Other traffic goes first | The server takes the next piece from the file only when nothing else waits for this link (4.7) |
| The file cannot change under the copy | The server holds the saved file open. A later save makes a new file and gives it the name; the open one stays as it is until the copy ends (Unix) |
| Too old a save | If the document has moved more than 256 revisions since its last save, the server saves it first, in steps (4.4), and sends PROGRESS meanwhile |
| Progress | The client knows the length from OPENED and counts the bytes: "Fetching: 42 of 118 KB" |
| Interrupting | Esc: the client sends CLOSE. It keeps the part under a temporary name, and the revision, CRC and length in the link file (5.1) |
| Taking it up again | OPEN with bit 1. If the server's saved file is still that revision with that CRC, it goes on at the offset. If not, it starts at 0 with the new one. OPENED says which |
| A link that breaks | As an interruption: the part is kept |
| After SNAP-END | The client checks length and CRC, gives the file its name, opens it as any document, attaches at the copy's revision and sends CATCHUP |

A first copy of 100 KB at 9,600 bits a second is 427 pieces and 109,232 bytes on the
line: 113 s. At 38,400: 27 s. With the serial layer as built, which carries 890 bytes a
second of a file at 9,600 and 3,430 at 38,400 (1.3): 117 s and 30 s.

**The catch-up** is REMOTE messages, one for each revision, fed a few at a time (4.7). The
client knows the server's revision from OPENED and its own, so the progress is "Joining:
120 of 450 changes". It cannot be left half-way in the sense of being undone: every
REMOTE that was applied is in the journal. Stopping it is going offline (5.6), and coming
back takes it up where it was.

**An upload** (a document shared for the first time, 5.3) is the first copy the other way
round: OPEN with bit 2, OPENED with "send the document", right after it a WINDOW with the
first window, PUT frames (and further WINDOWs), PUT-END
with length and CRC, and a second OPENED on the same channel that attaches the client at
revision 0. Interrupted, it starts again from the beginning: the server keeps no part.

### 1.9 Keep-alive, and how each side notices that the other is gone

| Transport | How a dead link is seen |
|---|---|
| Unix socket | The system says so at once (a read gives end of file). The server's HELLO has ping 0: no PING is ever sent, and a link at rest costs nothing at all |
| TCP | The server's HELLO has ping 30. A side that has received nothing for 30 s sends PING; after 30 s more without any frame the link is dead. So a dead link is seen after 60 s at the latest, and a link at rest costs 4 bytes each way every 30 s |
| Serial | The same, and the serial layer itself gives up after 10 sendings of one packet (1.3), so a cable that is pulled while typing is seen within about 6 s at 9,600 (the time at other speeds: 1.3; where it would be longer, PING is first) |

When a link is dead the server calls `doc_srv_leave()` for each of its channels and keeps
the slots, the batch numbers and the unused grants of its replicas (4.3). The client
calls `doc_link_down()` for each attached document and goes on offline (5.6).

BYE says why a link is closed on purpose: the user left, the server stops (`GE_CANCEL`
with the text "The server was stopped"), the login failed.

### 1.10 Flow control, and a client that falls behind

Each link has a queue of frames at the server that the transport has not taken yet.

| | Value |
|---|---|
| High mark | What the line carries in 2 s if it stated its speed (1,920 bytes at 9,600), else 16 KB |
| Low mark | A quarter of the high mark |

1. A REMOTE, ACK, CHECK or PRESENCE for a channel is put into the queue only while the
   queue is below the high mark and the channel is not being fed.
2. Otherwise the channel is **behind**: the message is dropped, and the server remembers
   for the channel the last revision that did go into the queue. Nothing is lost by the
   drop: the server can send every revision again from its journal.
3. When the queue is below the low mark, the server **feeds** the channel: the revisions
   after the remembered one, as REMOTE messages in order, as many as fit below the high
   mark, and the next ones when the queue has drained again (4.7). A revision that was
   this client's own batch comes as a REMOTE with its batch number, which the client
   takes as the acknowledgement (`doc_link_msg()` does so already). When the feed reaches
   the server's revision the channel is live again.
4. The notes that a dropped REMOTE had for this client (transform.md, section 4) are kept
   for the channel, at most 32, and put into the fed REMOTE of the same revision.
5. NAK is never dropped and never waits. STALE in answer to an OP waits until the feed
   has reached the server's revision, and is sent then: only then does sending the batch
   once more help.
6. PRESENCE that is dropped is gone; the next one replaces it.
7. So the client sees one stream of revisions without a gap, only later. Its own typing
   never waits: the batch in flight stays in flight, and what it types is buffered as
   transform.md 3.2 says, up to `DOC_OWN_MAX`.

A PC on 9,600 bits a second follows four colleagues who type 5 characters a second with
44 % of its line (1.7). If all four type 8 a second it needs 672 of 960 bytes a second.
In a burst above that, and always on a line of 2,400, it falls behind and is fed. From
step L14 on a channel that is more than 2,000 revisions behind is fed the merged form
(5.4), which is far shorter. Co-editing is meant for 9,600 and more; 2,400 serves the
library and a quiet document.

From the client to the server there is nothing to control: one batch of each document is
in flight, and an upload has a window.

---

## 2. Login, protection of the link, users

### 2.1 Login by challenge and response (TCP and serial links)

No public key is used. The password never crosses the link, in no form from which it
could be used to log in by somebody who only listens. What the server stores is not
enough to log in either.

The one building block is BLAKE2s (RFC 7693) with an output of 16 bytes, written `B(m)`,
and with a key `B(k; m)`. It is made of additions, rotations and exclusive-or on 32-bit
words, as the specification asks of what runs on these machines, and it needs no table
beside 8 constants and a table of 160 small numbers. Its core is the quarter round of
ChaCha, which is among the candidates of step 5a: they can share code.

```
stretched   P  = S(n)   where S(0) = B(salt; name ":" password)
                              S(i) = B(S(i-1); salt)
client key  CK = B(P; "GUS client")
stored key  SK = B(CK)
server key  VK = B(P; "GUS server")
```

| Step | Kind | Payload | What happens |
|---|---|---|---|
| 1 | AUTH, C | `1`, name (str), client's number `Nc` (8 random bytes) | |
| 2 | AUTH, S | `2`, salt (8 bytes), `n` (varint), server's number `Ns` (8 random bytes) | For a name it does not know the server sends a salt made from the name and a secret of the store, so that names cannot be found out |
| 3 | AUTH, C | `3`, proof (16 bytes) | `T` is: name (str), `Nc`, `Ns`, and the payloads of both HELLOs, the client's first, each as a str. proof = `CK` exclusive-or `B(SK; T)` |
| 4 | AUTH, S | `4`, proof of the server (16 bytes), flags (1 byte) | The server works out `CK` = proof exclusive-or `B(SK; T)` and checks that `B(CK)` is `SK`. Its own proof is `B(VK; "S" flags T)`, so nobody can change the flags on the way. Flags bit 0: the password must be changed now. Bit 1: this user administers the server |
| or | BYE | `GE_PERM`, "The name or the password is not right" | After a wait of 2 s, in which the server serves the others. Every failure closes the link, and is a line in the log. The client connects again for the next try |

- The client checks the server's proof. A false server that has not read the user file
  cannot make it.
- `T` holds both HELLOs. If somebody in the middle changed what the two sides offered
  (to strike out a protection), the proofs do not fit. Each has its length in front.
  Without it he could move the border between them: he adds a server's HELLO of his own
  to the end of the client's, where the server passes over it (1.2), and puts it
  before the real one on the way back. All bytes together would be the same at both sides.
- A challenge is good for one answer, right or wrong. `Ns` is new for each.
- `n` is 1 to 1,024. A false server could else ask for none, or keep a client at work for
  hours. An AUTH or PASSWORD with more is a frame that cannot be right (1.2) and ends the
  link.
- The server does the same work for a name it does not know as for one it knows, so the
  time does not tell, either. A user who is closed is refused with the same text. The
  one difference left: a user whose password was set while `stretch` had another value
  shows that `n`, and a name that is not known always today's.
- `n` is the number of rounds of stretching, stored with the user. Default 16, a setting
  of the server for new passwords. It is paid by the client only, once for each login:
  34 runs of the compression function for the stretching and 11 more, 13 if the HELLOs
  are so long that `T` needs a third block. The server needs 9 runs: 7, and 2 for the
  salt of a name it does not know, which it works out for every name. Each side needs one
  more for its random number.

Measured in step L3 (`tests/bench/b_auth.c`; the CMMC-68 in the simulator, the PC in
emu2, which counts instructions only). The cycles of an 8088 are worked out from a trace of
one run in emu2 with the cycle tables of the processor and 4 cycles for each byte on the
bus, and for the rest by the same number of cycles for each instruction (20.4). So they are
an **estimate** still, from real code:

| Cost of one login | 68010 at 8 MHz | PC, instructions | 8088 at 4.77 MHz, estimate |
|---|---:|---:|---:|
| One run of the compression function, 64 bytes | 40,000 cycles, 5 ms | 13,200 | 268,000 cycles, 56 ms |
| Client: the stretching, `n` 16 | 1.46 million cycles, 0.18 s | 464,000 | 9.5 million cycles, 2.0 s |
| Client: all | 2.44 million cycles, 0.31 s | 643,000 | 13.1 million cycles, 2.7 s |
| Server: the challenge (AUTH 2) | 562,000 cycles, 70 ms | | |
| Server: the proof (AUTH 4) | 333,000 cycles, 42 ms | | |
| Server: all | 895,000 cycles, 112 ms | | |
| Of these: random bytes from the system, once at each side | 395,000 cycles, 49 ms | 2,750 | |

What that means:

- On the CMMC-68 nobody notices the login. At the server it is two pieces of work, 70 and
  42 ms, in which the loop serves nobody: no more than one forced write (10.1, question 1).
  Most of the first is the system's generator, not the hash. If logins of many at once
  ever matter, the server can draw a key once at its start and make each `Ns` from
  it and a count.
- On an 8088 the user waits 2 to 3 s, so the login dialog shows its progress
  (5.7). `lk_stretch()` does as many rounds as it is asked to, 0.12 s each on that PC, and
  says how many are left: the dialog calls it round by round, shows them and looks for Esc.
- 16 rounds stay the default. Twice as many cost the 8088 2 s more and a guesser with a word
  list a factor of 2, about as much as one more bit in the password.

**Random bytes** come from `os_random()` (`gusos.h`), and go through the hash (`lk_fresh()`):

| Target | Source | How good |
|---|---|---|
| Unix host | `/dev/urandom` | Cannot be guessed |
| CMMC-68 | `/dev/urandom` of NetBSD | The same, given its seed: there is no generator in hardware, and the kernel takes no samples from disks and terminals any more (it cost 320 ms once a minute; `g2-report.md`). What it starts from are 512 bytes of the machine that built the image, and a file on the disk root that is replaced at each boot and at shutdown. So two machines that run copies of one image with a copied disk may give the same bytes until their seeds have parted. The secure element would be a source of its own |
| DOS | None. The time of day, the clock ticks, the timer chip read again and again, the last 16 keys | New at each call, but to be guessed by who knows the time |

On DOS that is enough for what a client needs: `Nc` and the salt of a new password must not
come twice, and neither is a secret. What must not be guessed (`Ns`, the secret of the
store) is made by the server only, which DOS does not have. **A key exchange of step 5a in
software on a PC would need secret random numbers, and this source is not good enough for
that**: it would have to collect the times of keys first.

What the login protects against, and what not:

| Threat | Protected? |
|---|---|
| A listener wants the password or to log in | Yes, but he can try passwords from a word list against what he heard, at 40 runs a try (34, 2 for `CK`, 1 for `SK`, 3 for the proof). Stretching makes that slower, not impossible. Only a key exchange with public keys (step 5a) ends it |
| A listener wants to read or change the documents | No. That is the protection of 2.4, which is None by default |
| A false server | Yes, unless it has a copy of the user file |
| A stolen user file | Nobody can log in with it alone. Together with one login overheard he can: he then has `CK`. And passwords can be tried against it |
| Somebody takes over a link after the login | No, with protection None |

### 2.2 A password remembered

The login dialog (5.2) can keep the login for a server. What is kept is `P`, not the
password, with the salt and `n` it was made with (`LkKept`, 26 bytes), in the settings
directory, in a file only the user can read (`servers` beside the other settings; DOS has no
such protection, and the dialog says so there). `P` logs in to this server under this name
and nowhere else. If the server's AUTH names another salt or `n`, the password was changed
since: the client sends no proof but asks for the password in the same login, and
says why.

### 2.3 Setting a password

**Deferred (owner, 2027-01-02; decisions.md, "No account changes over a link"):** no
password is changed over a link in Phase 3, the Unix socket included. `gusd` answers PASSWORD
with ERROR `GE_UNSUPPORTED` and changes nothing, and no client has a dialog for it. The coding
of the message and the functions of `lkauth.c` stay in the tree with their tests, unused.
What is said below under "By the user" and about the flag is the design for the later phase;
until then only "By the administrator" holds, and the flag "must be changed" has no effect.

- **By the administrator**, on the server's machine: `gusd user add NAME` and
  `gusd passwd NAME` ask for the password twice on the terminal without showing it, work
  out salt, `SK` and `VK`, and have the user file changed (2.5). `gusd user add` sets the
  flag "must be changed".
- **By the user**, over the link: the client asks for the old and the new password. It
  checks the old one itself: the `CK` made from it must be that of the login (or the `P`
  that of the session), else a slip would go unnoticed. It makes a new salt and sends
  PASSWORD:

```
salt, n                          as they are
SK'  = SK exclusive-or B(CK; "GUS change" "S" salt Nc Ns)
VK'  = VK exclusive-or B(CK; "GUS change" "V" salt Nc Ns)
check = B(CK; "GUS change" "C" salt Nc Ns n SK' VK')        n as 2 bytes, big-endian
```

  `CK`, `Nc` and `Ns` are those of the login that this link made; `SK` and `VK` those of the
  new password. Each has a pad of its own, and each new salt has new ones: two things
  covered with the same pad would show a listener how they differ, and with that he could
  try new passwords. So a listener who does not know the old password cannot read the new
  stored form. The server works out the check first. If it does not fit, it changes
  nothing and answers ERROR `GE_PERM`; else it answers DONE and writes the file. What is not
  prevented without a protection of the link (2.4): somebody in the middle can send an
  earlier PASSWORD of the same link again.
- With the flag "must be changed" the client opens this dialog right after the login, and
  the server accepts nothing else before.

### 2.4 The place for a key exchange and for protecting each message

Step 5a decides which exchange and which protection. Until then None is the only one
built, and it must cost nothing. The seam:

- **Negotiation.** HELLO names what each side can do; the server picks (1.5). Numbers:
  protection 0 None, 1 to 15 integrity only, 16 to 31 privacy and integrity; exchange 0
  none, 1 a key from the login (`B(CK; "GUS key" Nc Ns)`, what the plan calls "without
  public keys"), 2 the secure element, 3 and up in software. Step 5a gives out the numbers
  it needs. A server can be set to refuse a link without a protection (`protect` in
  `gusd.conf`, default `none`).
- **The exchange.** SECURE frames carry what the exchange needs, as a step number
  (1 byte) and bytes that only the exchange understands. An exchange with public keys
  runs between the HELLOs and the login, so that the login is already protected. Exchange
  1 needs no SECURE frame: the key is there when the login is.
- **Where it begins.** With the first frame after the last AUTH, in each direction.
  With an exchange before the login: with the first frame after the last SECURE.
- **What is protected.** Each frame by itself, below the framing and above the transport:

```c
/* src/link/lksec.h */
typedef struct LkSec {
    u8 id;                  /* as in HELLO; there is no LkSec for 0 */
    u8 tag;                 /* bytes behind the payload of each frame */
    u16 state;              /* bytes of state for each direction */
    int (*begin)(void *st, const u8 *key, u16 klen, int from_server);
    /* head: kind, channel, length as sent (at most 7 bytes). body is changed in
     * its place; tag gets `tag` bytes. */
    void (*seal)(void *st, const u8 *head, u16 hn, u8 *body, u16 n, u8 *tag);
    /* GE_OK, or GE_CORRUPT: the link is closed. */
    int (*open)(void *st, const u8 *head, u16 hn, u8 *body, u16 n, const u8 *tag);
} LkSec;
```

  The head stays readable, since the receiver needs the length, and is covered by the
  tag. The state counts the frames of its direction, so no number for that travels and a
  frame that is repeated, left out or moved does not pass.
- **None costs nothing.** The link has a pointer to an `LkSec`, which is NULL. The codec
  tests it once for a frame. No tag, no state, no code is loaded. On DOS the protections
  are overlay sections of their own that are never loaded with None.
- **The serial layer is below it.** Its CRC is against noise, not against people.
- Step L15 builds the seam with a protection for tests only (it turns every byte round
  and adds a CRC-16 as the tag: number 15, never offered outside a test build), so that
  the measurements of step 5a have a place to plug into.

### 2.5 What the server stores about users (AD-4)

| Kept | Where | Form |
|---|---|---|
| Name (1 to 16 bytes), full name (up to 48, no colon), salt, `n`, `SK`, `VK`, flags: administrator, must change, closed | `users` in the store | One line of text for each user, fields with colons, bytes as hex. Mode 600. Below |
| The secret of the store for 2.1, 16 bytes | `users` | Made with the store. Whoever can read it can find out names and nothing else |
| Groups | `groups` | One line each: the name, a colon, the names of its users with commas. The group `all` is everybody and is not in the file |
| What each user has open, and when he was seen last | memory; the log | |
| The unused grants, the batch numbers and the epochs of his replicas | with each document (4.4) | |

Nothing else. No password, no `P`, no `CK`. Both files are written as a new file that
then takes the name.

**Who writes them (steps L5 and L16).** Never two at once, or one change is lost:

- `gusd` holds the exclusive lock of `gusd.pid` (`os_open_locked()`) from its start to its
  end, and it alone writes `users` and `groups` while it runs. It changes them in memory,
  writes the file, and answers DONE only then. If the writing fails it takes the change back in
  memory and answers ERROR.
- A command of 4.8 that changes them tries the same lock. If it gets it, no server runs:
  the command reads the file, changes and writes it, and lets go. If not, it sends the change
  to the server over the Unix socket, as an ADMIN request that step L16 adds to 1.4 (the
  words of the command, and for a password the stored form). The server takes it only from
  an administrator, and only over the Unix socket of its machine: never over `tcp:` or `tty:`,
  whatever the login (owner, 2027-01-02). If there is a lock but nobody answers on the socket, another command is at
  work: it tries again for 5 s, then says so.
- The signal HUP still has both files read again, for a store that was restored by hand.
- As built in step L5: `gusd passwd NAME` writes the file under the lock when no server runs;
  when one runs it says so and ends. The ADMIN request for it is step L16's.

```
%gus users 1
secret 5f1c09aa3e77b2d04410c2d9e8a0b713
ann:Ann Miller:1011121314151617:16:ac767d06...:7bcda750...:a
piet:Piet:9a0c5e1f00d2b377:16:31f0...:88ce...:mc
%end 2 8a21f00c
```

The lines are in the order of the names (by bytes), so no name is there twice. The flags are
`a` administrator, `m` must change, `c` closed, or `-`. The last line has the number of users
and the CRC-32 of all before it. `lk_users_read()` goes through the whole file before it
takes anything: a file that is cut off, damaged or changed by hand is refused with the
number of the line, and the server goes on with the users it has. It is changed
with the commands of 4.8, not with an editor.

### 2.6 On the server's own machine: by account

The owner's decision (decisions.md, "Answers on co-editing and the server"): who runs GUS
under his own account on the machine of `gusd` is who the system says he is, and types no
password.

| Step | Kind | Payload | What happens |
|---|---|---|---|
| | HELLO, C | logins `2` and `1` | On a `unix:` link only. `1` alone if the line in `servers` names another user than the account |
| | HELLO, S | login `2` or `1` | The server asks the system for the uid at the other end of the socket and for the name of that uid. It chooses `2` if the link is `unix:`, the client named it, and the name is a user of the store who is not closed (`lk_login_pick()`). Else `1` |
| 1 | AUTH, C | `5` | "By account". No name: the server does not take the client's word |
| 2 | AUTH, S | `6`, name (str), flags (1 byte) | He is in, under this name. Only bit 1 of the flags is used (administrator): he has typed no password that he would have to change |
| or | BYE | `GE_PERM` | AUTH `5` on a link that is not `unix:`, where `2` was not settled, or when the user was closed in between |

- **The account is not a user of the store** (or its name is none by 1.5): login `1` holds,
  and the dialog asks for name and password as on any link. So a guest at a terminal can still
  log in as a user he has the password of, and so can an administrator from his own account.
- **Nobody is trusted beyond his name.** root and the account that runs `gusd` are
  users only if the store has users of these names, and administrators only if these have the
  flag. (Whoever is root can change the store's files all the same.)
- **Changing the password** on such a link (deferred like 2.3, owner, 2027-01-02): there is no `CK`. `CK`, `Nc` and `Ns` count as
  zeros, so the same functions serve, but nothing is hidden and the check is only against
  damage. That is enough: a Unix socket does not leave the machine. No old
  password is asked, as the user may not have one he knows.
- An exchange that takes its key from the login (2.4, exchange 1) cannot be used here; it
  is not needed either.

---

## 3. Roles (SY-13)

### 3.1 The four roles

| Role | May |
|---|---|
| Viewer | Open, read, follow the changes, be seen as present |
| Commenter | And: comments and replies; suggestions in a text; notes on cells |
| Editor | And: every operation; named versions; add documents to a folder |
| Owner | And: share (give and take roles), rename, move, put into the trash |

A role is given to a user or a group, on a folder or on a document. What holds for a user
on a document is the highest of: what the document gives him or a group of his, and what
each folder above it gives. So a role on a folder reaches everything below it, and a
document can give more than its folder but not less. Whoever makes a document or folder
is its owner. An administrator is owner of everything.

### 3.2 Where roles are checked, and at what cost

| Operation | Checked | Cost |
|---|---|---|
| OPEN | The role is worked out once: the lists of the document and of at most 8 folders, each at most 32 lines (4.4). Kept with the channel | At most 288 comparisons of names, once; estimate 30,000 cycles |
| Every OP | `DocSrvHost.may` is called for each operation of the batch, after the transform and before anything is applied (`docserv.c`, built). Owner and editor: it returns at once. Commenter: the type is asked whether the operation is one a commenter may make (4.3, `DocCo.needs`), which is one walk over the operation. Viewer: `GE_PERM` at once | Editor: one comparison for each operation. Commenter: about 600 cycles for each component (estimate) |
| CATCHUP, first copy | The role of the channel, at least viewer | one comparison |
| LIST, MAKE, MOVE, TRASH, ROLES-ASK, ROLES-SET, VERSION | Worked out for the entry when the request comes | as OPEN |
| A role is changed (ROLES-SET, or a group in `groups`) | The server works out the role of every open channel of the entries below anew, sends ROLE where it changed, and CLOSE `GE_PERM` where nothing is left | as OPEN, for each such channel |

Every refusal is a line in the log with who, what and on which entry (the specification's
"refusals in the server's log").

### 3.3 What a refused operation does at the client

- **The client does not try.** A document attached as viewer refuses every change of the
  user at once, as a read-only document does today. As commenter it refuses what
  `DocCo.needs` says an editor must make ("You can comment on this document, not change
  it"). For that the link gets a role (4.3, `doc_link_role()`).
- **If a batch is refused all the same** (the role was taken away while the batch was on
  its way): the server answers NAK with `GE_PERM`. The client does what transform.md 3.6
  builds: it takes back everything after the last clean point, catches up, and tells the
  user through `app_told()`: "YOUR LAST 2 CHANGES WERE DROPPED by the server:"
  and the reason. The ROLE message that follows makes the document refuse further changes.
- Nothing of this opens a box (transform.md, owner's answer to question 1).

### 3.4 The library on the wire

Every folder and document has a number that the server gives once and never again (a
`u32`; 1 is the top folder, 2 the list "shared with me", 3 the trash).

| Request | Payload | Answer |
|---|---|---|
| LIST | `q`, folder, first entry to send (varint) | ENTRY frames with `q`; DONE `q` with the count when all are sent |
| ENTRY | `q`, then for each entry: number, flags (1 byte: bit 0 folder, bit 1 someone has it open now, bit 2 it is in the trash), role of the asker, type (str, the name of the `DocType`; "" for a folder), name (str), size in KB, time of the last change, who changed it (str) | |
| MAKE | `q`, folder, flags (bit 0: a folder), type (str), name (str) | DONE `q` with the new number. For a document the client then sends OPEN with bit 2 |
| MOVE | `q`, entry, new folder, new name (str) | DONE or ERROR (`GE_EXISTS`, `GE_PERM`) |
| TRASH | `q`, entry, what (1 byte: 1 into the trash, 2 back, 3 gone for good) | DONE or ERROR |
| ROLES-ASK | `q`, entry | ROLES `q`: for each line a flag (bit 0 a group, bit 1 it comes from a folder above), role, name |
| ROLES-SET | `q`, entry, flag (group), role (0 takes it away), name | DONE or ERROR |
| NAMES-ASK | `q` | NAMES `q`: for each a flag (group), name, full name |

A folder with more entries than fit is sent in several ENTRY frames; the client asks for
a folder again from an entry on only if the link broke. An entry is at most 255 bytes.

---

## 4. The server `gusd`

### 4.1 One process, one event loop

`gusd` is one program of its own (`src/gusd`, a separate package), with one thread and
no child processes. It links the document service, the three document types, the memory
layer, the OS layer and `src/link`. It was not to link the kit, the editors or the print
core. As built (L5) the linker takes the kit and its strings along, because the files of the
three types call them (10.3): on the CMMC-68 the program has 1,137 KB of text.

```
for ever:
  1. wait           os_net_wait() on the listening addresses and on every link, until
                    something can be read, a queue can be written, or the next timer
                    is due. With no timer it waits without an end: a server at rest
                    makes no system call.
  2. read           from each link that has something: what is there, at most one
                    frame buffer. Handle its complete messages, at most 8 for a link
                    in one turn, so that no client keeps the others waiting.
  3. keep           for each document that a batch changed in this turn: write the
                    journal entries to the file, one write() (not forced, 4.5).
  4. send           for each link with a queue that is due (4.9, "gather"): write what
                    the transport takes.
  5. timers         one piece of one job: feed a channel that is behind (4.7), force
                    one journal (4.5), one step of a save (4.4), one CHECK (below),
                    unload a document nobody has used (4.2), a PING or a dead link
                    (1.9), the trash.
```

- **Acknowledged means written.** Step 3 comes before step 4, so no ACK and no REMOTE
  leaves before the journal entries of its revision were handed to the system. If that write
  fails, the messages that this turn made for the document are taken out of the queues again,
  its channels get CLOSE with the code, and it is not served any more.
- **Nobody waits for ever.** A link that has not logged in after 2 minutes gets BYE
  `GE_CANCEL`. A link for which more than 128 KB wait is ended (the marks of 1.10 are L8's).
- **A channel begins with CATCHUP.** After OPENED it gets its first copy and nothing else, and
  an OP before CATCHUP is a frame that cannot be right.
- **Nothing long in one piece.** A job of step 5 takes at most about 20 ms (160,000
  cycles) and then lets the loop turn. Saving goes by the steps the types have (DR-18).
  What takes longer is measured in 4.9. (As built: a step is 0.1 to 0.25 s on the CMMC-68.)
- **Loading in steps** (built after L7). OPEN for a document that is not in memory leaves the
  channel waiting; `gd_docs_load()`, called only from the top of the loop, loads one
  such document after the other (`doc_srv_load()`). Reading the file, the journal and the
  replay call the function of `doc_progress_set()` often, and after 0.2 s that function runs a whole
  turn of the loop, without loading, for everybody else: batches, saves, CHECKs, other links.
  The document service has one set of buffers, so `doc_apart(1)` puts a second set (about 13 KB,
  while something is loaded) in its place for that turn. The three types must keep nothing in
  static variables from one read of a file to the next (`t_xfapart`). Who waits for a
  document gets PROGRESS each second. A link may end, a channel be closed and the signal TERM come
  in such a turn.
- **CHECK (SY-15).** `doc_srv_check()` is called for a document that has had a batch
  since its last CHECK when it has been quiet for 2 s, or when 60 s have passed since
  the last one. If a checksum of this document took more than 100 ms the last time, the
  second rule becomes 5 minutes. A checksum goes over the whole model. For a text that is
  0.1 s for 1,000 characters on the CMMC-68, so it is made in steps (A9,
  `doc_srv_check_some()`), and begins anew when a batch comes between two. So a long text
  is checked when it is quiet for 2 s and for as long as its checksum takes (10 s for
  100 KB), and not at all while people type without such a pause. After loading there is no CHECK
  before the first batch.
- **Time** comes from `os_ticks()` and `os_time()` only, so that the rigs hold the clock
  (section 8).
  `os_net_wait()` may end before its time: at a signal, and on the CMMC-68 up to 0.1 s
  early, because its kernel (`TC_TICK=5`) counts time that passed before the call. So the
  loop looks at `os_ticks()` for what is due and waits again.

### 4.2 Memory

The specification gives the server 4 MB of a CMMC-68 with 64 MB. `gusd` takes a budget
at its start (`memory` in `gusd.conf`, default 3,072 KB) and gives it to `mem_init()`.

| For each document in memory | Bytes | Source |
|---|---:|---|
| The model | about the size of the file for a text; a workbook or record set as in a session | dosmem.md: a byte of plain text costs about a byte |
| Buffers of the document service (`DocBufs`) | 12,852 | dosmem.md, the DOS figure; to be read from the host build |
| `DocSrv`: 256 past revisions of 18 bytes, 32 slots of 42 bytes, 1,024 bytes of work, the table of styles, the rest | about 8,300 | measured, transform.md 5.2 |
| The last batches in bare form (`DocSrv.mem`) | up to 20,480: 16,384 in use, and a quarter more so that it is not moved with every batch | `DOC_SRV_MEM` |
| Who is in the journal (`DocSrv.authors`) | 7 and the name for each | `docserv.c` |
| What gusd adds: slots with their grants and marks, notes kept for channels that are behind | about 2,000, estimate | |
| **Together, beside the model** | **about 44 KB** | |

| For each link | Bytes |
|---|---:|
| Frame buffer for reading | the frame size: 1,024 or 4,096 |
| Queue for sending | grows in pieces of 4 KB up to the high mark and one message: at most 16 KB + 28 KB, usually one piece |
| A long message being put together | up to 28,672, only while one comes |
| The link, its channels (16 bytes each), the login | about 700, estimate |
| **Together at rest** | **about 6 to 9 KB** |

So 3 MB hold 16 links (150 KB) and, for example, 30 documents of 50 KB each (2.8 MB).

**The cap** is the budget, not a count. A document is loaded when its first client
opens it and stays 60 s after its last one has left. When an OPEN needs memory that is
not there:

1. The documents that nobody has open are saved and unloaded, the one longest unused
   first, until there is room.
2. If there is still no room, every document in memory has a client. The OPEN is refused
   with `GE_NOMEM`. The client says "The server mill has no room for another document
   now. You work on your copy" and tries again with its next reconnection round (5.6).
   Nothing is taken from a client that is attached.

A document that does not fit the budget at all gets the same answer, and a line in the
log.

As built in L7: 64 KB, or an eighth of the budget if that is less, are kept free for the
batches of those who are at work. If loading a document leaves less, it counts as no room; if
the free memory falls to half of that later, documents that nobody has open are unloaded
before their 60 s are over. Documents that grow while they are open can still use up the
rest. Then a batch gets NAK `GE_NOMEM`, as any batch that cannot be applied.

### 4.3 How it uses the document service

A shared document at the server is a `Doc` opened with `doc_open()` from its file in the
store, served through `DocSrv` of `docserv.c`. `gusd` is the `DocSrvHost`: its `send`
turns a `DocMsg` into a frame for the channel of that slot, and its `may` is the role
(3.2). An OP or CATCHUP frame becomes a `DocMsg` for `doc_srv_msg()`.

The built code was made for tests in one process. These additions are needed. Each is
small, each belongs to a step of section 9, and none changes a rule of transform.md.

| # | Addition | Where | Why |
|---|---|---|---|
| A1 | `int doc_srv_resume(DocSrv **out, Doc *d, const DocSrvHost *host, void *ctx, u32 from_rev, u32 from_off, const DocSrvSlot *slot, int nslots)` | `docserv.c` | Built in L7. After a restart or a reload. It reads the journal from `from_off`, where revision `from_rev` begins (`.gx`, 4.4): the server's revision is that of the last SERVER `7`, or of the last `4` if none follows; `past[]` is filled for the revisions it passes; each slot gets the last batch number and revision that a SERVER `7` shows for it, or else what `slot[]` says. A batch that ends without its `7` (the power failed in it) is not there any more: `doc_open()` has cut it off, as for a client (`gj.md`). `GE_FORMAT`: this journal cannot be gone on with. A slot has `since`, the revision at which it was given: batches of before are those of its former owner. Beside it: `doc_srv_places()` (the places for `.gx`), `doc_srv_forget()`, `doc_srv_slot()`, `doc_srv_oldest()`, `doc_srv_off()`, `doc_srv_end()`, `doc_srv_filed()` (which revision the file is), `doc_srv_saving()`. `doc_srv_open()` stays for a document that is shared for the first time |
| A2 | `int doc_srv_feed(DocSrv *s, int c, u32 *rev, u32 *off, u16 room)` | `docserv.c` | Sends slot `c` the revisions after `*rev` as REMOTE, while their bytes stay under `room`; moves `*rev` on. It reads `past[]` while it reaches, and else the journal from `*off` on, entry after entry, so it is not bound to 256 revisions. `GE_EOF`: the server's revision is reached. `GE_NOTFOUND`: the journal does not have that revision. The CATCHUP of `doc_srv_msg()` stays for the tests |
| A3 | `void doc_journal_mode(Doc *d, int mode)` and `int doc_journal_write(Doc *d)` | `gusdoc.c`, `docjrnl.c` | Mode 1: `doc_tick()` neither writes nor forces the journal by itself; gusd calls `doc_journal_write()` in step 3 of the loop and `doc_flush()` by its own timer (4.5) |
| A4 | `void doc_link_pace(Doc *d, u16 ms)` | `doclink.c` | The time between two batches, in place of the constant `DOC_SEND_MS`: 100 by default, what the server's HELLO asks, and 2,000 while nobody else is in the document (4.9) |
| A5 | `void doc_link_role(Doc *d, int role)`; `int (*needs)(void *model, const u8 *op, u16 n)` in `DocCo` | `doclink.c`, `gusdoc.c`, the three types | `needs` gives the least role that may make this bare operation: 2 (commenter) or 3 (editor). Text: 2 if it only sets comments and their ranges, inserts text with `TXA_SUG_INS`, marks text `TXA_SUG_DEL`, or deletes text that the model shows as a suggested insertion of the same author. Workbook: 2 for a PROP whose key is a note. Record set: always 3. With role 1 or 2 on the link, `doc_apply()` refuses a local operation that needs more with `GE_PERM`. `doc_link_open()` must take a document whose user may only read: its journal is written, but nothing local is applied |
| A6 | In `DocCo`: `const DocGrantKind *kinds` (name, how many at a time); `int (*grant)(void *model, const char *kind, u32 first, u32 n)`; `u32 (*grant_left)(void *model, const char *kind)`; `u32 (*grant_top)(void *model, const char *kind)` | the three types | One way to the grants that `rec_grant()`, `tx_cmt_grant()` and `ca_grant()` have each in their own form. `grant_top`: the first number of this kind that the model has never used; the server starts its count there when a document is shared for the first time |
| A7 | `int doc_srv_name(DocSrv *s, int c, const char *label)`; `int doc_link_named(Doc *d, u32 rev, const char *label, const char *who)` | `docserv.c`, `doclink.c` | The NAME entry of a named version (transform.md 2.4), on both sides |
| A8 | `void doc_remote_set(const DocRemote *r)` with `opened(Doc *)`, `closing(Doc *)`, `saved(Doc *)` | `gusdoc.c` | The remote back end hooks in here (5.1). NULL, as in every program without the link code: nothing is called |
| A9 | A checksum in steps: in `DocCo` `int (*sum_some)(void *model, u32 *at, u32 *sum, u16 most)`, and `int doc_srv_check_some(DocSrv *s)` | `txdoc.c`, `docserv.c` | Built for texts, at the server: 1.2 s for 10 KB and 10 s for 100 KB on the CMMC-68. The value is the same as in one piece. Workbooks and record sets are still summed in one piece, and so is every document in a session when a CHECK comes (10.3) |
| A10 | In `DocSrvHost`: `int (*fits)(void *ctx, u16 ops, u16 names, u16 notes)`, lengths in bytes | `docserv.c`, by step L5 | `gusd` answers with `lk_remote_fits()` and the smallest message size of the links in the document. `batch()` asks after the transform and before `take_in()`, with the transformed batch and the names that came with it: `GE_TOOBIG` refuses the batch. `tell_all()` asks before the answers go out: 0 leaves out the notes, for all. Applying can still make operations longer (`DocCo.whole`, `DocCo.cut`), so `take_in()` asks once more with what was applied, before the ACK, and takes a batch back that does not fit, as it does after an error. NULL: everything fits |

For the merge after being away the server needs more; that is 5.4.

**Grants at the server.** For each document and kind the server keeps the first number
never given out (`next`), and for each slot up to four ranges it holds. A GRANT-ASK is
answered from `next`. At OPEN the ranges of the slot are sent again as they are; the
client leaves out what its journal shows as used (transform.md 1.8, built for records).
A slot that is given up (4.4) loses its ranges, and their numbers are not given out
again.

### 4.4 The store on disk

```
/var/gus/
  gusd.conf          settings (4.8)
  store              `%gus store 1`, then `number` and 8 bytes as hex, `next` and the next
                     entry number
  users, groups      2.5
  sock               the Unix socket
  gusd.pid
  log                the log, text; at 1 MB it becomes log.1 and a new one begins
  index              `%gus index 1`, then one line for each entry: number, path below lib/.
                     Can be made again from the tree
  lib/               the library: folders as directories, documents as files, under
    Team/            the names the users see
      .folder        the folder's number and its roles
      The Mill.gw    the document as saved last: an ordinary GUS file
      .The Mill.gw.gj    its journal (os_path_sidecar), version 4
      .The Mill.gw.gs    its recovery snapshot, if there is one
      .The Mill.gw.gm    what the server knows about it, below
      .The Mill.gw.gx    where revisions are in the journal, below
  trash/             entries put into the trash, each under its number and name
  mail/              section 7: one directory for each user
  talk/              section 7: one log for each channel
```

- **Backup is a copy.** Every document is a plain file of its type under its own name,
  with its journal beside it, as in a user's directory. A copy of `lib/` made while the
  server is paused (4.8) can be opened by any GUS, on any machine, without a server.
- **The document file is the snapshot of the specification.** It is saved (`doc_save_begin()`,
  in steps, a step in each turn of the loop that has nothing to read, or after 0.25 s without
  one) when the document has been quiet for 30 s with unsaved revisions, after every 200 batches
  (the specification's starting value was 1,000; 4.9 has the reason), before a first copy if it is
  more than 256 revisions old (1.8), when it is unloaded, and when the server is stopped. The journal's POINT and
  SNAPSHOT entries say which state the file is, as for any document (`gj.md`). If the
  journal cannot take them (a full disk), the new file does not get the name: the journal would
  not know it.
- **A save that is overtaken.** A step of a save takes back what came after the save point and
  applies it again afterwards, for at most 8 operations that cannot be joined. When two people
  type in two places a long text gets more than that before it is written. Then the save is given up
  and begun anew after 10 s or later, when there may be a pause. Only when somebody waits for the
  file, or 1,000 batches are not in it, is the rest written in one piece while all
  others wait.
- **The journal is the history of record** (transform.md 2.4). It is not made smaller
  while the document is shared. It grows by 64 bytes for a batch of one typed character
  (derived from `gj.md`: each entry has 15 bytes beside its payload; a revision is a
  SERVER `1` of 19, the operation of 23, a SERVER `7` of 22). An hour of five users who
  type 5 characters a second is 90,000 batches: 5.5 MB. Open question 5.
- **`.gm`**, text, written as a new file that takes the name, forced to disk:

```
%gus shared 1
id 70012
type write
epoch 3
fork 3 41250                    epoch 3 began because the revisions after 41250 were lost
open 1                          it is in memory; 0 after it was unloaded in order
saved 41800 1827364             the file is revision 41800; that point in the journal
names 1828010                   from here on the journal has every name (of a style) that is used
next cmt 412                    the first comment id never given out
role u ann 4                    user ann is owner
role g sales 2                  the group sales may comment
slot 0 9f3a22c1 ann PC-ANN 1211 41790 1767312000 380
                                slot, replica number, user, machine, last batch, its
                                revision, last seen, the revision at which it was given
grant 0 cmt 380 32              slot 0 holds the comment ids 380 to 411
```

  It is written when a document is shared, when roles change, when a slot or a grant is
  given, when the file is saved, and when the document is unloaded. Not for a batch: the
  batch numbers of the slots are in the journal (SERVER `7`), and A1 reads them from the `saved`
  point on; what slots had before that is in the `slot` lines. `doc_open()` begins at that point,
  too: what is before it is not read at all. If nothing in the journal fits to
  `saved` or `names`, the whole journal is read, as before. The journal is forced before `.gm` is written, so
  `.gm` never knows more than the journal, and the directory is forced after the new file has
  the name. What a client is told in OPENED (replica, epoch) is on the disk before. `next`,
  `role` and `grant` are not written yet (L9, L11); a line with an unknown word is passed over.
- **`.gx`**: 8 bytes for every 64th revision, the offset of its SERVER `1` in the
  journal (4 bytes) and the revision (4 bytes), both big-endian, appended. The first entry is
  revision 0: where the server's numbers begin in the journal. With it A2
  finds any revision after at most 63 others, as does the CATCHUP of somebody who was away for longer
  than the table of 256 revisions in memory. It is forced to disk before `.gm` is written. If it is missing, too
  short or wrong it is made again by reading the journal once.
- **Slots.** A replica keeps its slot for good, attached or not. When all 32 are taken
  and a new replica comes, the slot that has not been seen for the longest time and is
  not attached is given up. Its replica gets "your copy is not known any more" at its
  next OPEN (1.6) and puts its copy aside.
- **`.folder`**: `%gus folder 1`, `id`, and `role` lines as above. At most 32 `role`
  lines for an entry.
- **The trash** is emptied of what has been there for 30 days (the specification's
  starting value; `trash` in `gusd.conf`).

### 4.5 Crash, power cut, and what the server promises

| What happens | What is lost at the server |
|---|---|
| `gusd` is stopped (the signal TERM, `gusd stop`) | Nothing. Every link gets BYE, every journal is written and forced, documents are saved while that takes under 10 s in all (the rest have their journals), `open 0` is written |
| `gusd` crashes or is killed; the machine goes on | Nothing that was acknowledged: the entries were written before the ACK left (4.1) |
| The power fails, or the kernel stops | The revisions of the last `sync` seconds: those whose journal entries were written and not yet forced to disk |

**Less eager than a session.** A session forces its journal at the first pause of half a
second and after 5 s at the latest (`gj.md`). `gusd` forces the journal of a changed
document `sync` seconds after its first change that is not forced (default 5), and never
because of a pause. It forces one journal in a turn of the loop, so with more than five
documents being changed at once the time grows to one second for each.

The reason is typing-position.md: one such sync takes 51 to 139 ms on the CMMC-68 and
serves no key of any user meanwhile. With five users in one document there are pauses
all the time, and a server that forced at each would stall all four sessions several
times a second. One sync every 5 s is 1 to 3 % of the time. The sessions on the same
machine force their own journals besides, as today.

**What that leaves.** A user's own typing is as safe as standalone: it is in his
session's journal by that session's rules. What a power cut at the server can lose is
the server's record of the last 5 s, for everybody.

**After a start that follows no orderly stop** (`open 1` in `.gm` when the document is
loaded): the journal is replayed as for any document (the batches since the last
save: about 200, and 1,000 at most), a batch that is there in part is cut off, and the document begins a
new **epoch**: the number in `.gm` grows by one, and a `fork` line records the revision
it begins at. At most 8 `fork` lines are kept. So a client that was away while the server
crashed more than 8 times puts its copy aside although nothing may have been lost.
If the journal cannot be gone on with (it was replaced, as by a copy from a backup, or its
entries of before are damaged), the document begins anew: revision 0, a new epoch, and no slot
is kept, so that every copy of before is "not known any more".

**Memory is missing in the middle of a save.** A step of a save that cannot apply again what it
took back must not take those operations back for good, as a session does: they were
acknowledged. `gusd` gives the document up (`doc_srv_lost()`): its channels get CLOSE with
`GE_NOMEM`, nothing more is written from that model, and the next OPEN loads it from the
file and the journal, which have everything.

**What clients do when the server is back.** Each client reconnects by itself (5.6) and
sends OPEN with its epoch and revision.

| The client's copy | The server answers | The client |
|---|---|---|
| Same epoch; or an older epoch and a revision not above the `fork` revision of any later epoch | "send CATCHUP" | Catches up, sends what it has unacknowledged. The batch number makes a batch that was taken before the crash safe to send again (`batch()` in `docserv.c` answers with the old ACK) |
| An older epoch than the oldest `fork` line kept, or a revision above a later `fork` revision: it has seen revisions that the server lost | "your copy holds revisions that were lost here" | Puts its copy aside as `NAME-1` in the user's documents, an ordinary document with everything the user had, and fetches the document anew. It says so: "The server lost the last seconds before it stopped. Your copy is kept as The Mill-1" |

**What the client's side does** (`docrem.c`; `linkbot` has the same in `keep_back()` and
`free_take()`):

1. It keeps `replica` and `epoch` of each OPENED in the link file, forced to disk before the
   CATCHUP goes out. With a later revision and an older epoch in the file a good copy would
   count as lost. If the file cannot be written no CATCHUP goes out: the channel is closed,
   and OPEN tried again after 30 s.
2. In OPEN it sends both, and the revision and the batch number of the link (`srv_rev`, `seq`),
   which `doc_link_resume()` finds in the journal. For a copy that is `LOST` by itself (a CHECK
   differed, STALE, no journal): the same replica, and bit 0 "send one".
3. While a channel waits for OPENED it takes PROGRESS, as often as it comes: a box for who opens
   the document ("The server prepares The Mill: 40%"), the last line for who works on already.
4. OPENED with 0: `doc_link_up()`. What was under way is sent again with its old batch number.
5. OPENED with 1, 2 or 4 while there is a copy: the channel stays open and the first copy comes
   on it, into the file of a part (`.gwt`). The user works on in the old copy meanwhile, and
   the last line says how far it is. Nothing of this is in the link file, which is that of the
   old copy. If the line breaks the part is removed and all of this begins again. When it is
   whole and its CRC is right, in this order: the old copy is saved as an ordinary document
   beside the user's documents, with all he did, also what was never acknowledged; its
   journal is removed; the part gets its name; the link file is written, with the line `part`;
   the document is opened, and attached at that revision. A power failure after the first of
   these steps and before the last leaves a file without a journal: it is put aside once more,
   and nothing is lost.
6. It says why, with the name of the copy: 2 "The server lost its last seconds", 4 "The server does
   not know this copy any more". After 4 nothing is put aside if the epoch is the same, the
   server's revision is not below that of the copy, and no work of the user waits in it: then the
   server has everything.
7. CLOSE with a code, or OPENED with a status: he is told once, goes on detached, and hears it
   when the server serves the document again. OPEN is tried after 30 s, but after `GE_PERM`
   and `GE_NOTFOUND` only with the next connection.
8. A REMOTE with slot 255 is by nobody that can be named (1.7).

The specification says: "Clients keep acknowledged batches until a CHECK confirms them
on disk, and resend them after a restart." This is **not built**, and is a departure
(section 10.2). An acknowledged batch cannot be sent again as it was: the server had
transformed it against batches that are lost as well, and that their authors would send
again in another order. And every client that saw the lost revisions holds the work of
the others inside its own copy, so two clients would each send a third one's words. The
rule above loses nothing that anyone typed, and asks a user to look at two copies after
a power cut, for at most the last 5 s.

On a CMMC-68 that runs the server and the four sessions, a power cut stops them all.
Each session comes back with its own journal, which has the same 5 s or less; the PC is
the client that can be ahead.

**G3: "stopping the server leaves every client working on its local copy."** A client
never needs the server to take a key (5.6). This is the vignette of section 8.5.

### 4.6 A client that was in the middle of something

| When the link broke or the server stopped | What happens at the return |
|---|---|
| A batch in flight, not acknowledged | Sent again after JOINED, as built (`joined()` in `doclink.c`) |
| A batch in flight that the server had taken | OPENED names its number as the last one taken; the feed brings its revision as a REMOTE with the batch number: the client takes that as the ACK |
| A first copy | Taken up at its offset, or begun anew (1.8) |
| An upload | Begun anew |
| A request on channel 0 | The client shows its error ("The server did not answer"); the user repeats it |

### 4.7 Feeding

Each channel of a link is in one of three states at the server:

| State | REMOTE, ACK, CHECK and PRESENCE for it are | It leaves the state |
|---|---|---|
| Quiet: from OPENED to the first CATCHUP | dropped | with CATCHUP: fed from the revision it names |
| Fed: the server sends it revisions from the journal | dropped: the feed brings them | when `doc_srv_feed()` (A2) gives `GE_EOF` and JOINED is sent if a CATCHUP began it: live |
| Live | put into the queue | when the queue is over the high mark (1.10): fed from the last revision that went in |

- One call of A2 for a channel in a turn of the loop, with `room` what is left below the
  high mark, and only when the queue of its link is below the low mark.
- A CATCHUP from a client that is being fed starts the feed anew at the revision it
  names (a resync, transform.md 3.6).
- `GE_NOTFOUND` from A2 (the journal was damaged or replaced): STALE with batch 0. The
  client fetches the document anew and, if it has work the server lacks, puts its copy
  aside first.
- Bulk (SNAP) is not in the queue. It is taken from the file a piece at a time when the
  queue of the link is empty and the window has room (1.8).

### 4.8 Setting up, starting, stopping, status, export, restore

**Settings (AD-4)**, `gusd.conf` in the store, lines of a word and a value:

| Word | Default | Meaning |
|---|---|---|
| `name` | the host name | What clients show |
| `listen` | `unix:/var/gus/sock` | May come several times. Also `tcp:ADDRESS:PORT` (port 4870 unless given; the number is a choice, not a registered one) and `tty:DEVICE:SPEED` for a serial line that `gusd` opens itself. ADDRESS is four numbers, not a name (1.1) |
| `memory` | 3072 | KB for documents and links (4.2) |
| `links` | 16 | Links at a time |
| `sync` | 5 | Seconds (4.5) |
| `pace` | 100 | ms between two batches of a client (4.9) |
| `gather` | 0 | ms that a queue waits to be sent (4.9) |
| `nice` | 0 | The priority it gives itself at the start (4.9) |
| `stretch` | 16 | `n` for new passwords (2.1), at most 1,024 |
| `protect` | none | The least protection of a link (2.4) |
| `trash` | 30 | Days |

**Commands.** All are the program `gusd` with a first word. Built in step L5: `init`, `run` and
`passwd` (without a running server); ADMIN itself only stops the server. The others are L16's. Those marked "asks" connect
to the running server over its Unix socket and send ADMIN. The server takes the account
behind the link from the system (`os_net_peer()`). It allows ADMIN without a password to
root and to the account it runs under itself, and to a user who is logged in (by account,
2.6, or by name and password) and whom the store names as an administrator (2.5). Root and
the server's account get this right to administer only: they are not thereby a user of the
store and open no documents. There is no second socket: this one is open to every account
of the machine (mode 0666, in a directory that all may search), because the users' sessions
come over it, too. ADMIN is refused on `tcp:` and `tty:` links, whoever has logged in there
(owner, 2027-01-02). The other files of the store keep their own modes. The script of NetBSD
stops the server with a signal and needs no link.

| Command | Does |
|---|---|
| `gusd init [-d STORE]` | Makes an empty store: the tree of 4.4, a new store number, the user `admin` with a password it asks for |
| `gusd run [-d STORE] [-f]` | The server. Without `-f` it goes into the background and writes `gusd.pid` |
| `gusd stop` | Asks it to stop, and waits until it has |
| `gusd status` | Asks (AD-5), below |
| `gusd user add NAME`, `user close NAME`, `user list`, `passwd NAME`, `group add GROUP NAME`, `group remove GROUP NAME` | Change `users` and `groups`: through the server if one runs (asks), else in the files under the lock (2.5) |
| `gusd export ENTRY FILE`, `gusd export --all DIR` | AD-6, below |
| `gusd restore FILE [ENTRY]`, `gusd restore --all DIR` | AD-6, below |
| `gusd check` | With the server stopped: every journal (`doc_check`, AD-3), every `.gm`, `.gx` and the index; makes `.gx` and the index again if needed |

- **NetBSD.** A script `/etc/rc.d/gusd` in the form of `rc.subr`, with `gusd=YES` in
  `/etc/rc.conf`; it runs `gusd run` as the user `gus`, who owns the store. Stop is the
  signal TERM, reading the settings and users again is HUP. The package installs the
  script, the program and an empty store; a site without the package has no daemon, no
  socket and no settings, as the specification asks.
- **A Unix host.** `gusd run -f -d STORE` in the foreground, for a service manager and
  for the rigs. The rigs always give `-d` a directory below the build directory; a
  `gusd` started without `-d` by a test is a fault of the test.

**Status (AD-5).** `gusd status` prints what TEXT brings:

```
gusd 0.3.0 "mill"   up 3 days 4:12   store /var/gus   memory 1,240 of 3,072 KB
Links (5 of 16)
  ann      unix           2 documents   since 09:12   queue 0
  bertram  unix           1 document    since 09:40   queue 0
  piet     tty /dev/tty03 9600   1 document   since 10:02   queue 1,204   BEHIND 1
Documents in memory (3)
  Team/Reports/The Mill       write   rev 41,812   118 KB   3 attached   saved 2 min ago
  Team/Budget 2027            calc    rev  2,210    74 KB   2 attached   saved 14 s ago
  Team/Minutes/January        write   rev    310    12 KB   0 attached   unloads in 41 s
Since the start: 182,340 batches, 12 refused, 0 checksums wrong, 1 client put a copy aside
```

The same table is in Desk for an administrator (DK-19 is a stretch item of the
specification; this is the command only).

**Export and restore (AD-6).**

| | How |
|---|---|
| Export one document | The server saves it and copies file and journal to the place named. Clients notice nothing |
| Export the whole store | ADMIN pause: the server forces every journal, saves every document in memory, and from then on takes no batch: an OP waits unanswered, the clients go on typing and show "Sending". OPEN gets `GE_BUSY`. The command copies the store with its progress on the terminal, then ADMIN go on. A pause ends by itself after 10 minutes |
| Restore one document | The file becomes the document's content as a new revision: the server loads it beside the document and applies `doc_restore()`, which makes ordinary operations (transform.md 2.4). Attached clients get them as a REMOTE by "admin". Nothing of the history goes |
| Restore the whole store | With the server stopped. The command copies the tree back and gives every document a new epoch with a `fork` line at the revision it has. Clients that were ahead of the backup put their copies aside (4.5) |

### 4.9 The processor: a budget for a CMMC-68 with four sessions

The costs of changing a document are measured (transform.md 5.1, `tests/bench/b_xf.c`, after
the server's side was made faster); those of processes and of the line are the
port's figures or estimates, made before there was a gusd. Step L10 measures the whole. A first
figure with the real one (L5, `make test-link-cmmc`): a batch of one word with two people in
the text costs the server about 400,000 cycles, with its system calls and forced writes, where
the tables below give about 195,000.

**Loading a document.** Measured on the simulated CMMC-68 with one document
of each type of about 6 KB, and texts of 10 and 100 KB. Three people work in each for 6 s
or for 76 s, then gusd is killed. A client asks for a first copy, and another one sends a PING
every 0.25 s. "Before" is L7: the whole journal was read, the file saved
after 1,000 batches, everything in one piece. "Opened" is the time to OPENED, "others" the longest wait
for a PONG; both with the work of the two clients on the same processor. The sessions are random and
were made once for each version, so the batches are those of "now"; those of "before" were as long.

| After a crash | Batches | Before: opened / others | Now: opened / others |
|---|---:|---:|---:|
| Text, 6 KB | 40 | 3.7 / 3.7 s | 4.0 / 0.6 s |
| Workbook | 40 | 3.0 / 3.2 s | 3.1 / 0.5 s |
| Record set | 68 | 3.1 / 3.0 s | 3.4 / 0.8 s |
| Text, 10 KB | 58 | 3.6 / 3.6 s | 3.9 / 1.0 s |
| Text, 100 KB | 58 | 6.4 / 10.9 s | 8.9 / 1.0 s |
| Text, 6 KB | 835 | 36 / 36 s | 7.1 / 0.8 s |
| Workbook | 754 | 50 / 50 s | 15.3 / 0.7 s |
| Record set | 776 | 21 / 21 s | 8.1 / 1.1 s |
| Text, 10 KB | 773 | 37 / 37 s | 13.3 / 0.8 s |
| Text, 100 KB | 815 | 36 / 36 s | 10.1 / 0.9 s |

| After an orderly stop | Before: opened | Now: opened |
|---|---:|---:|
| The three documents, 40 to 68 batches | 1.6 to 1.9 s | 1.0 to 1.2 s |
| The same, 754 to 835 batches | 2.9 to 8.1 s | 1.1 to 2.5 s |
| Text, 10 KB, after 58 / 773 batches | 2.2 / 7.6 s | 1.4 / 2.7 s |
| Text, 100 KB, after 58 / 815 batches | 4.9 / 9.2 s | 5.1 / 5.4 s |

- **The time after a crash is that of the batches that are not in the file.** After 76 s these were
  15 (the long text) to 176. So saving after 200 does not bring a reload after a crash down to
  the 1 to 3 s of an orderly stop. It brings it from 20 to 50 s to 7 to 15 s, more if a burst has
  put the save off (4.4), and nobody else waits for it.
- **The loop itself** was away for 0.25 to 0.75 s at most ("others waited" in gusd's log); the PONG also
  waits for the two clients' own work. What is left over 0.5 s is a large operation (a paste of
  1,400 bytes takes 0.3 to 0.45 s to apply) and forcing `.gm` to the disk.
- **Steps cost time.** With few batches a load takes about a tenth longer than in one piece, and
  that of 100 KB, whose file is read in pieces of 1 KB, 2.5 s longer.

**What a save costs** on the CMMC-68, with two people typing: beginning it (the save point, forced)
0.11 to 0.14 s; steps of 0.1 to 0.3 s; forcing and renaming 0.2 to 0.6 s; `.gm` afterwards, forced,
0.4 to 0.7 s, once 0.8 s.

| | Work in all | From the first step to the last | Longest time the loop is held |
|---|---:|---:|---:|
| Text, 10 KB | about 1.2 s | 2 to 4 s | 0.6 to 0.8 s |
| Text, 100 KB | about 10 s | 7 to 15 s | 0.4 s |

How often: with two people who send 4 batches a second together, by calculation every
50 s, in place of every 4 minutes. That is 2 to 3 % of the processor for 10 KB and up to 20 % for
100 KB, in steps. In the simulation, where the two and the server share the processor, they
sent 1.3 batches a second, which makes a save every 2.5 minutes.

| Cost | Cycles | Source |
|---|---:|---|
| A process gets the processor from another | 50,000 | specification; half of a pipe round trip of 99,421 (profiles.md) |
| A system call that moves a few bytes (read, write on a socket or file) | 6,000 | estimate: a null call is 2,803 |
| A frame put together or taken apart | 1,000 | estimate |
| Write handles a typed character | 160,000 | typing-position.md: 19 to 20 ms |
| The same in an attached document, more | 36,000 | measured |
| A batch of one letter made and given to the line | 84,000 | measured |
| The server takes it: role, full form, applied, journal with the write of step 3, remembered, answers made | 74,000 | measured: 98,000 without the benchmark's two copies |
| Each batch that its sender had not seen | 50,000 | measured |
| A client takes a letter of somebody else, with one of his own under way / with none | 194,000 / 92,000 | measured |
| A client takes his ACK | 15,000 | measured |
| Painting the change, if it is on the screen | 16,000 | estimate |

**The server, for one batch of one typed character, with N clients in the document and
k batches of others since its base:**

| Part | Cycles | For N = 5, k = 1 |
|---|---|---:|
| Gets the processor | 50,000 for a turn | 50,000 |
| Reads and takes apart | 7,000 | 7,000 |
| Takes the batch | 74,000 | 74,000 |
| Transforms | 50,000 x k | 50,000 |
| ACK and N - 1 REMOTE put together and written | 7,000 x N | 35,000 |
| **Together** | **131,000 + 50,000 k + 7,000 N** | **216,000, 27 ms** |

Before the server's side was made faster the same was 424,000. The estimate that stood here was 124,000.

**The whole machine, for one key typed into a document that four local sessions and a PC
have open, while the others type, too:**

| Who | Work | Cycles |
|---|---|---:|
| The author's session | The key, 196,000; the batch made and written, 91,000; gets the processor for the ACK and takes it, 72,000 | 359,000 |
| The server | as above | 216,000 |
| Each of the three other sessions | Gets the processor, reads, transforms against its own, applies, paints | 267,000; three: 801,000 |
| **Together** | | **1,376,000, 172 ms** |

When the others only read, each costs 165,000, and the key 1,020,000 in all.

**How many people can type into one document.** Five characters a second each, without a
pause; everybody's session and the server on one CMMC-68. A batch costs all of them together
294,000 + 50,000 k + 7,000 N + 267,000 for each other person. At 100 ms each key is a batch of
its own (5 a second); at 500 ms two or three letters go together (2 a second), for the price of
one. k is taken as half a batch of each other person at 100 ms and a fifth at 500 ms. The
kernel's 8.5 % at rest come on top.

| People who type | Every 100 ms | Every 500 ms | What the machine has room for | A colleague sees a letter after |
|---|---:|---:|---|---|
| 1 (attached, nobody else there) | 31 % | 20 % | | |
| 2 | 100 % | 54 % | a batch every 0.22 s from each | at 100 ms: 0.2 to 0.4 s, the machine is full; at 500 ms: 0.4 s, at most 0.7 |
| 3 | 205 % | 102 % | every 0.6 s from each | about 1 s, at either setting |
| 4 | 348 % | 164 % | every 1.4 s from each | about 2 s, at either setting |

In plain words: **with the server on the same CMMC-68, two people can type into one document at
the same time.** At 100 ms they take all of the machine, at 500 ms a little over half of it. A third
fills it at 500 ms, too: that works for a while, with a delay of about a second, and leaves nothing
for anybody else. Before the server was made faster two people took 123 % and 62 %, and three
248 % and 116 %. The delays are worked out and not measured: 69 ms of work from the sender
to the reader, the time the letter waits to be sent (half of the interval), and the
queue for the processor.

**With the sessions elsewhere** (PCs, or a server of its own) only the server's part counts: 4
people take 58 % at 100 ms and 5 take 83 %; at 500 ms 8 take 51 % and 10 take 72 %.

**In a document of one's own** the same four users cost: standalone 3.2 million cycles a
second, 40 %; each attached with a batch for every key 9.9 million, 124 %; with A4, a batch every 2 s,
4.5 million, 57 %. So A4 is not a refinement on this machine but a condition.

What follows from this, and what the design does about it:

1. **Four users typing at the same moment into one document are more than the machine
   has, with the server on it.** Typing itself does not wait: a key is
   handled and echoed by its own session, and the link is served after it. What grows is
   the time until colleagues see a change, and every session's share of the processor.
   The four-user typing figures of gate G2 will be worse while four co-edit. By how much
   is to be measured in step L10, before anything else is built on it. The specification
   names the way out: the server on a machine of its own, or fewer writers at a time.
   Most of it is no longer the server but the other sessions: what they can still
   save is listed in transform.md 5.1 (by estimate two people then take 89 % and 49 %, three 183 % and 93 %).
2. **The system gives way by itself.** A client sends its next batch only after the ACK.
   A busy server answers later, so batches hold more keys, and there are fewer of them.
3. **A4: alone means lazy.** While WHO has told a client of nobody else in the document,
   it sends a batch every 2 s in place of every 100 ms. Typed characters join into one
   operation meanwhile. A document that is shared but used by one person then costs the
   machine almost nothing, which is the common case in an office.
4. **`pace`.** The server's HELLO can ask every client for more than 100 ms between
   batches. For a server on a CMMC-68 that also has sessions these figures ask for 500 ms as
   soon as a second person types.
5. **`gather`.** The server can hold each link's queue for some milliseconds before it
   writes it, so that a session is woken once for several REMOTE. The ACK waits with it,
   since a client must get the revisions in order.
6. **`nice`.** The server can run at a lower priority than the sessions, so that a key's
   echo is never held up by it.

Items 4 to 6 default to off. Step L10 measures each and proposes the values for a CMMC-68
that serves terminals.

The other risk of typing-position.md, the syncs, is met by 4.5: the server adds one sync
every 5 s while documents change.

---

## 5. The client

### 5.1 The remote back end, and where the copies are

The remote back end is `src/doc/docrem.c` with `src/link`. It is one more part of the
document service: modules go on calling `doc_open()`, `doc_apply()`, `doc_save()` and
`doc_close()` and know nothing of it. It hooks in through A8 (4.3).

**A shared document on a client is always a local file.** The client works on its local
copy with its local journal, as the specification's sync model says, and the link only
brings it up to date. So everything that works on a file works on a shared document, and
nothing needs the server to be there.

| What | Where | Remark |
|---|---|---|
| The shelf | `shared/SERVER/` in the user's data directory (`os_dir_data()`); on DOS `SHARED\SERVER\`, the server's name cut to 8 letters | One directory for each server the user has used |
| A local copy | In the shelf, named by the document's number as 8 hex digits and the type's extension: `000111AC.gw` | The names of the library can be 63 bytes long and are not names DOS can hold. The user never sees these names: Desk and the dialogs show the library's (5.8) |
| Its journal, recovery snapshot, lock | Beside it, as for any document (`gj.md`) | Version 4 |
| Its **link file** | Beside it: Unix `.000111AC.gw.gk`, DOS `000111AC.GWK` (a new kind of `os_path_sidecar()`) | Below |
| The list of the shelf | `library.grl` in the shelf | What the client knew of the library when it was last connected: for each entry its number, folder, name, type, role, time. The Shared Library window shows it while offline |
| A first copy that is not complete | `000111AC.gwt` | With its revision, CRC and length in the link file |

The link file, text:

```
%gus link 1
server mill 5f1c09aa3e77b2d0        name, and the store's number from HELLO
id 70012
replica 9f3a22c1
epoch 3
role 3
name Team/Reports/The Mill
grant cmt 380 32                    as the server gave it; used numbers are left out
part 41800 8a21f00c 50176           a first copy in part: revision, CRC, bytes there
```

The server's revision and the batch number are not in it: they are in the journal
(SERVER entries), and transform.md 3.5 reads them from there.

**A file with a link file is a shared document.** `doc_open()` calls `opened()` of A8
for every document. The remote back end looks for the link file:

| Case | What the remote back end does |
|---|---|
| No link file | Nothing. This costs one look for a file at each opening, and nothing after |
| A link file, a link to that server is up | Attaches: below |
| A link file, no link | Tries to make the link in the background (5.2). The document is open and can be changed at once; its link is in the state detached |

**Attaching**, with the document already on the screen:

1. Rebuild the link from the journal: `doc_link_resume()` of transform.md's step 10
   (5.4).
2. Give the model its grants from the link file (A6).
3. OPEN on a free channel. On OPENED: `doc_link_role()`, `doc_link_pace()`, then by
   "what follows" (1.6): send CATCHUP through `doc_link_ask()`; or put the copy aside and
   fetch; or close.
4. From then on frames of the channel go to `doc_link_msg()`, and `DocHost.send` makes
   frames. `DocHost.tell` is `app_told()`.

`doc_close()` calls `closing()`: CLOSE on the channel, the link file is written. The
local copy stays. `doc_save()` saves the local copy, as transform.md 2.4 says, and means
nothing to the server.

**How the session's loop gets the frames.**

| Target | How |
|---|---|
| Unix | The link's descriptor is added with `os_wake_add()`, so `os_tty_read()` returns when a frame comes. An idle function of the application (`lk_idle()`) reads what is there and handles complete messages, but at most 8 in one call, and none while a key waits. A session with no link makes no call at all for this |
| DOS | `lk_idle()` is called through `tui_idle_in()` in each turn of the loop while a link is up. It fetches what the serial interrupt has put into its buffer (or asks the TCP helper, 6.2) |
| Both | `doc_link_msg()` can answer `GE_BUSY` (an editor is in the middle of a step). The message stays in the frame buffer and is given again at the next call; nothing more is read from the link until it is taken |

**As built in L6** (`docrem.c`, `lkclient.c`, `src/app/appremote.c`), where it differs or
was left open:

- **A8** is `DocRemote { opened(d); closing(d, drop) }`, given with `doc_remote_set()`.
  There is no `saved()`: nothing needs it. `drop` says that the user gave his changes up.
  `doc_share()` is what modules and the last line ask; `doc_state()` is one byte that
  changes whenever the word can.
- **The link file** has `server`, `id`, `replica`, `epoch`, `role`, `name` and `part`. Its
  lines are told apart by their first letters. `name` is not written yet (it comes with LIST,
  L11 and L12), nor `grant` (L9). Until then a window's title is the file's, `00000007.gw`.
  The line `part` stays until the journal with the first clean point is on the disk.
- **The first copy** lies in `000111AC.gwt` (`.grf`: `.grt`). The link file is written anew
  after each 32 KB that were synced, and when the copy is given up.
- **Closing** waits up to 2 s for the last changes to arrive, saves the copy, and writes the
  clean point behind the last version in the journal. The user is not asked. A user who keeps
  no history has the smallest journal there can be for a shared copy: without one, nobody
  knows what revision it is.
- **Resuming.** A document that is opened is attached with `doc_link_resume()`: what its journal
  has after the last clean point goes to the server, by the merge of transform.md 8.3, whether the
  session or the machine stopped or he just worked without a link. One whose journal says nothing
  of the server is its first copy if the link file has the line `part`, and lost if not (4.5).
- **The merge asks and tells** through `DocRemHost`: `app_merge_ask()` and `app_told()`. What it
  tells is not wiped off the line by "The server is back". A merge that was not done (no
  memory, a full disk) is tried again after 30 s; one that the user put off with Esc, with the
  next connection. His version then is `NAME-1` in the user's documents, not on the shelf.
- **The idle function** is `app_remote_idle()`, called from the one of the application. It is
  left at once while `doc_rem_on` is 0.
- **Opening, provisional until L12**: `gus unix:SOCKET#NUMBER.EXT`, with the number as in the
  store's `index`. The copy is then in the list of recent documents and opens from there.

### 5.2 Servers and the login

A client knows its servers from the file `servers` in the settings directory: one line
for each with a name, an address (`unix:/var/gus/sock`, `tcp:10.0.0.2`, `tty:COM1:9600`),
the user's name there, and `P` with its salt and `n` if it is kept (2.2). Settings has a page "Servers" to add,
change and remove them. On a CMMC-68 where the package of the server is installed, the
first line is there from the start: the Unix socket of the machine.

As built in L6 a line is `NAME<tab>ADDRESS<tab>USER<tab>NUMBER`, NUMBER the store's in 16 hex
digits; GUS adds it at the first connection. NAME is also the directory on the shelf:
letters, digits and `-`, everything else `_`, with a figure behind it if another store has the
name. Another store at a known address is refused. L12 adds `P`; `server_write()` then has to
keep it when only the address changes, which it does not do yet.

A link is made when the user opens the Shared Library, opens a document from the shelf,
or shares a document. It is never made at the start of the program: a user who touches
nothing shared pays nothing. One link serves all windows of the session (LT-13).

```
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                  +------------- Log in to mill -------------+                  |
|                  |                                          |                  |
|                  |  Name:      ann_____________             |                  |
|                  |  Password:  ********________             |                  |
|                  |                                          |                  |
|                  |  [X] Keep the login on this machine      |                  |
|                  |                                          |                  |
|                  |          <<  OK  >>    < Cancel >        |                  |
|                  +------------------------------------------+                  |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
| Tab Next  Enter OK  Esc Cancel  PF2 Help                                       |
```

- On the server's own machine there is no dialog, if the account is a user of the store
  (2.6).
- The dialog comes once for a server and session, and not at all if the login is kept.
  `P` stays in the memory of the session until it ends, so that a reconnection (5.6)
  never asks. If the password was changed since (2.2) it does ask.
- Working out `P` can take some seconds on a PC (2.1). The dialog then shows its
  progress in place (5.7).
- "The name or the password is not right" is shown in the dialog, which stays open. The
  server has closed the link; the next OK connects again.
- The dialog Change Password (old, new, new again), which was to follow at once with the flag
  "must be changed", is deferred (2.3, owner, 2027-01-02). The flag changes nothing.

### 5.3 Opening, sharing, leaving

**Opening a shared document** from the Shared Library (5.8) or from the list of recent
documents:

1. If the shelf has a copy: open it as any file. It is on the screen at once, as it was
   left, with whatever was done offline. Attaching follows (5.1).
2. If not: the first copy (1.8), with its progress box. Then as 1.

**Sharing a document** that is an ordinary file, with File, Share:

1. The dialog asks for the folder in the library and the name (the file's title, or its
   name without the extension).
2. The document is saved. MAKE gives it a number. The file is sent (1.8, "upload"), with
   a progress box.
3. **The file moves into the shelf.** It is no longer at its old place: one document,
   one place. The window stays open, now attached, and its title shows the library's
   name. The list of recent documents follows. (Assumed answer to open question 6.)
4. The Share dialog (5.8) opens, so that the user says who may do what.

A record set is tidied before (transform.md 3.5: one line for each key of the header);
the server does that through `DocCo.tidy` in `doc_srv_open()`, built.

**Taking a copy out of the library.** File, Save As on a shared document writes an
ordinary file at the place the user names, without a link file. The window goes on with
the shared document.

**Leaving.** Closing the window closes the channel. The copy stays in the shelf for
offline work. Desk can remove copies from the shelf ("Forget Copy" in the Shared Library,
for entries that have one and are not open); a copy with work the server does not have
is not removed without a question.

### 5.4 Away and back (SY-16): what is needed from transform.md's steps 10 to 12

The merge is transform.md section 8, being built as its steps 10 and 11. This design
gives it the link and the messages, and needs the following from it.

| Needed | From | For |
|---|---|---|
| `int doc_link_resume(Doc *d, const DocHost *host, void *ctx)`: attaches a document from its journal alone, as transform.md 3.5 says: `own` rebuilt, `srv_rev` and `seq` found, the state detached if there is work after the last clean point | step 10 | 5.1, attaching after the program was closed or crashed |
| A way to ask whether detached work is there and how much: `u32 doc_link_away(Doc *d)` gives the operations journaled since SERVER `5` | step 10 | Which form of CATCHUP to send; the warning at 5,000 operations or 30 days of the specification |
| The client's merge as a function that is driven by messages: it sends CATCHUP with form 1 (text) or 2 (grid, record set) through `DocHost.send`, takes the answers through `doc_link_msg()`, and sends its own work as ordinary OP batches | step 10 | 8.3 and 8.4 of transform.md over a real link |
| The server's part as functions beside `doc_srv_msg()`: for form 1, the operations `C` made by the map from the batches after the client's revision, given out as REMOTE messages that name a range of revisions; for form 2, the decision "send the document anew", and the operations of `C` that change structure | step 10 | The same |
| Progress and stopping: the merge calls `DocProgress` with a new `DOC_P_MERGE`, and says at which moments it can be stopped | step 10 | 5.7 |
| The memory it takes at the server for one merge (the map is up to 30 KB) | step 10 | gusd merges for one channel at a time; the others wait and get PROGRESS |
| The counts for the summary: own changes sent, changes of others, notes | step 10 | The box of 5.7 |
| Nothing for the wire from packets. A document that has a link file is not put into a packet: Desk says "The Mill is shared through mill" | step 11 | The server keeps its order; a second keeper would be a second order |
| Measured cycles for a batch at the server and at a client, and the cost of a checksum | step 12 | 4.9, 4.1 |
| The overlay placement of step 12 with a document attached to a test server: `make smoke-dos` loads no section for a key | step 12 | 6.1 |

The wire for it is laid out already (1.7): CATCHUP has the form; a REMOTE in answer to
form 1 or 2 has a first revision, so that it stands for the revisions from there to its
own; JOINED ends it. With form 2 the server may answer with STALE and batch 0 in place of
operations: the client then takes back its work (transform.md 8.4, step 1), fetches the
document as a first copy on the same channel, and applies its work again.

Until step 10 is built, a client that comes back does what `doclink.c` does today: it
catches up revision by revision with its unacknowledged work carried over each, which is
right but slow for long absences, and a copy with more unsent work than `DOC_OWN_MAX` is
`LOST`: it is put aside and fetched anew.

A client that has nothing unacknowledged needs no merge however long it was away: the
feed brings the revisions (4.7). From step L14 on, a text that is more than 2,000
revisions behind asks for form 1 all the same, and a workbook or record set whose
catch-up would be longer than the file is fetched anew; both are shorter.

### 5.5 Presence and colleagues' cursors (SY-14)

Everything here works on a VT100 with no colour, in 80 columns and 24 lines, and costs
no line of the screen.

**The mark.** Everyone in a document has one capital letter or digit there. The server gives it
at OPEN: the first letter of the user's name if nobody in the document has it, else the
next free letter of the alphabet, and after Z the digits 0 to 9: 36 marks for at most 32
replicas. WHO tells it to the others.

| WHO | Payload |
|---|---|
| Came, or is there already | `1`, slot, mark, role, name (str), full name (str) |
| Went | `0`, slot |

**PRESENCE** from a client: state (1 byte: bit 0 the selection runs backwards, bit 1 the
user has not touched a key for 5 minutes), a count, and that many varints whose meaning
belongs to the type. The server adds the slot in front and passes it on; it does not
read it.

| Type | The numbers |
|---|---|
| Text | Position of the cursor, length of the selection |
| Workbook | Sheet, row, column, rows and columns of the selection |
| Record set | Id of the record, number of the field |

- A client sends PRESENCE when its cursor has moved and it has sent no batch for half a
  second, and at most twice a second. While a user types, nothing is sent for the cursor:
  the colleagues take it from the REMOTE (the end of the last insertion or deletion, the
  cell written, the record changed).
- A colleague's position is kept as a position in the own model and moved through every
  operation that is applied, with the rule for comment ranges (`tx_cmt_map`; for a
  workbook `ca_st_shift`). It can be off by what is on its way, for less than a second.
  It is a hint, and nothing is computed from it.
- Marks are painted with the idle work, never for a key, and at most twice a second for
  each colleague.

**In Write**, a colleague's cursor is the character at its place underlined and bold,
and the colleague's mark stands in the left border of the window on that line. A
colleague's selection is underlined. (The user's own selection is reversed, as today.)
Two colleagues on one line: the border shows the first, bold; the cursors are both in
the text. The last line names who is there.

```
|  File  Edit  View  Format  Tools  Window  Help                                 |
|+----------------------------- The Mill (on mill) -----------------------------+|
||                            THE MILL AT ALDERMOOR                             ^|
||ITS HISTORY                                                                   :|
|BThe mill was built in 1742 by the river, and it has been in use ever since.   #|
||Its wheel turns slowly, as the miller likes it, and the flour is sold in the  :|
||villages around.                                                              :|
|K* Wheat from the farms                                                        :|
||  - mostly in autumn                                                          :|
||* Barley                                                                      :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              v|
|+------------------------------------------------------------------------------+|
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text        BK+1  INS Shared  |
```

Here Bertram (B) is in the third line and Karen (K) at the first bullet. "BK+1" says
that B, K and one more are in the document; the field has 6 columns and shows four marks
or three and a count.

**In Calc**, a colleague's cell has the mark in its first column, bold, and the cell is
underlined; a selected range is underlined. A cell that is full to its first column
shows the mark in place of its first character while the colleague is there.

```
|  File  Edit  Sheet  Format  Data  Tools  Window  Help                          |
|+--------------------------------- budget.gc ----------------------------------+|
||C2  1310                                                                      ^|
||          A         B         C         D         E         F         G       #|
||    1 Item           Plan    Actual                                           :|
||    2 Wheat          1250      1310                                           :|
||    3 Barley          400 K     380                                           :|
||    4 Rye       B     120                                                     :|
||    5                                                                         :|
||    6                                                                         :|
||    7                                                                         :|
||    8                                                                         :|
||    9                                                                         :|
||   10                                                                         :|
||   11                                                                         :|
||   12                                                                         :|
||   13                                                                         :|
||   14                                                                         :|
||   15                                                                         :|
||   16                                                                         :|
||   17                                                                         :|
||   18                                                                         v|
|+------------------------------------------------------------------------------+|
| PF2 Help  C2                               Sheet1    BK    READY  Shared       |
```

**In the record modules** (Cards, Plan, Cal's lists), the list is one column narrower
while anyone else is attached, and that column shows the mark of a colleague whose
cursor is on the record. In a form the field a colleague is in has the mark in front of
its label. Cal's month and week views show no cursors, only the last line.

```
|  File  Edit  Contact  View  Tools  Window  Help                                |
|----------------------------------- team.grf -----------------------------------|
|All contacts                                                                   ^|
|Last name        Company          Phone        | Last name    Babbage          :|
| Babbage, Charles Difference Engi> 020 7946 000| First name   Charles          :|
|BHopper, Grace    Navy             555 0100    | Company      Difference       :|
| Lovelace, Ada                     020 7946 000|              Engines          :|
| Naur Press       Naur Press       555 0199    | Job title    Director         :|
|KTuring, Alan     Bletchley Park   555 0123    | Phone        020 7946 0001    :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               :|
|                                               |                               v|
| Enter Edit  Ctrl+N New  Esc 8 Delete  Ctrl+F Find    5 of 5    BK    Shared    |
```

**As built in L13** (`docpres.c`, `apppeers.c`, `apppeople.c`; `edpeer.c`, `capeer.c`,
`recpeer.c`, `clpeer.c`; `txplace.c`, `caplace.c`, `recplace.c`; in the server `gdpres.c`),
where it says more than the text above or something else:

- The server tells of somebody when his channel goes live (CATCHUP), not at OPEN, and tells
  him after OPENED of those who are live. It keeps no cursor: who hears that somebody has
  come sends his own again. A PRESENCE is not passed to a link for which more than 480
  bytes wait (the low mark of 1.10), and a client sends none while anything waits.
- A colleague's place is there twice: `at`, the truth, and `shown`, what is painted. Both
  go through every operation; only the idle work, after 250 ms without a key, makes
  `shown` equal to `at`. A place that comes is moved over what the user has done and the
  server does not have (`fly` and `buf`).
- **A key moves no places.** It notes its operation (400 bytes of them: `DocPres.late`), and
  the first idle pass after it moves the places; so does whatever needs them earlier: a
  full buffer, a PRESENCE, a WHO, an operation of others, People. Until then
  `doc_peers_now()` says that nobody is there, and what the key paints has no marks. The user
  sees this: a mark on cells that a key paints again goes out, and is back a quarter of a
  second after the last key. Marks on other lines stay.
- **A mark is painted in slices**, one row of the window in each, and only cells that differ
  between the old and the new place. Somebody who leaves is taken away in one.
- When no key, click, operation or message came since the last pass, a flag says so and the
  pass ends there.
- Painting does not wait until the queue to the server is empty; only sending does.
- PRESENCE has no revision. If changes of others came within a second of sending one, the
  place may be off at the colleagues; it is sent once more when they have been quiet for
  a second.
- In a record set the number of the field counts from 1, and 0 says: in the list.
- A Write window that fills the screen has no left border: the letter stands in the column
  of the scroll bar at the right, over the bar.
- In the last line of Write the marks share the field with the letters of the formatting
  (from its fourth cell on, or behind them), in Calc they end the field of the sum.
  A field of their own would push others out at 80 columns. "BK+1" above is for more
  than four people; three show as "BKP".
- On a place with several the mark is the first, in the look `TR_PRESENCE_AT` (bold).
- People: in Calc, which has no View menu, it is in Sheet. The last line has the hint of
  every dialog. Somebody away for five minutes has ", away" behind his place.
- Notes and Show use the editor and have no marks: their windows do not ask it for them.
- Plan shows the marks, but cannot be attached yet. That is a step of its own, and needs: the
  members for co-editing in `pl_type` (`src/plan/plkeys.c`), which `cd_type` gets from
  `REC_TYPE_REST` (`gusrec.h`): the transform, the bare form, the checksum and the `DocCo`;
  a check whether the rules for record sets are enough for what Plan makes of records (the
  order on a board, tasks with parts); the type in the server; and the tests that Cards has,
  `t_xffuzz` among them.

What it costs, measured with `b_edit` on the CMMC-68's simulator, medians of five runs. A
typed key in a document where colleagues are runs 1,750 to 1,850 cycles more in the program
than the same key without them (1.2 to 1.5 %): its operation is noted, and the painting asks
whether marks are to be drawn. The whole key, with the system in it, differs by more than
that between two builds, in both directions: with three colleagues elsewhere 151,500 against
142,700 at the end of a line and 191,200 against 190,800 within one; with two of them in the
paragraph 143,500 against 148,800 and 176,400 against 175,600. Where nobody is it is 200
cycles. A colleague's cursor that comes takes 220,000 cycles of idle work in 4 slices, the
largest 94,000 (12 ms), and 23 bytes to the terminal; with 40 characters selected 285,000,
the largest 115,000; with 400 characters 363,000 in 5 slices, the largest 134,000 (17 ms).
Each row that changes is a slice, one more finds that there is none left, and one sets the
letters in the border. A pass in which nothing has changed runs 1,200 cycles of it.

**Who is here.** View, People (`view.people`) lists them, and Enter goes to where the
chosen one is. Follow mode (SY-18) is not part of Phase 3.

```
|  File  Edit  View  Format  Tools  Window  Help                                 |
|+----------------------------- The Mill (on mill) -----------------------------+|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||         +-------------------- In This Document --------------------+         :|
||         |                                                          |         :|
||         |  B  bertram   Bertram Miller   may change   paragraph 3  |         :|
||         |  K  karen     Karen Hopper     may change   paragraph 6  |         :|
||         |  P  piet      Piet on PC-PIET  may read     page 4       |         :|
||         |                                                          |         :|
||         |      <<  Go To  >>    < Close >                          |         :|
||         +----------------------------------------------------------+         :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
|+------------------------------------------------------------------------------+|
| Arrows Choose  Enter Go To  Esc Close                                          |
```

### 5.6 The last line while attached, offline and reconnecting

The field at the right end that says `Saved` or `Changed` today says this for a shared
document (saving the local copy goes on by itself, as today, and is not the user's
concern there):

| Word | Meaning | `DocLink.state` |
|---|---|---|
| `Shared` | Everything the user did is at the server | `SYNCED`, nothing in flight or buffered |
| `Sending` | Something is on its way. Shown only when it has been so for 2 s | `WAITING`, or a buffer |
| `Joining` | Catching up, resync or merge | `RESYNC` |
| `OFFLINE`, bold | No link. The user works on his copy | `DETACHED` |
| `Reading` | The user's role is viewer | |
| `COPY`, bold | This copy is not tied to the server any more (`LOST`): see the message | `LOST` |

```
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text        BK+1  INS Shared  |
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text        B     INS Sending |
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text              INS OFFLINE |
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text              INS Joining |
| PF2 Help  Pg   1 Par   3 Ln  1 Col 12       Body Text        BK    INS Reading |
| Joining: 120 of 450 changes                                       INS Joining  |
| THE SERVER mill DOES NOT ANSWER. You work on your copy; it is kept.            |
| The server mill is back. 14 of your changes were sent, 3 of others came.       |
```

- **When the link goes**, every attached document goes to detached, and the last line
  says so once, in the manner of transform.md's section 4 (capitals for what happened,
  until a key, at least 2 s). No box. The user goes on typing; every key is handled as
  standalone.
- **Reconnecting** is tried after 2, 4, 8, 16 and 30 s, and then every 30 s, each time
  with up to 3 s more by chance, so that five clients do not all come at the same tick.
  On a Unix socket a try is one system call. The login is by account (2.6) or made with the `P` of the
  session. Then each document sends OPEN again (4.5, 4.6).
- **When it is back**, the last line says so, with the counts once the catch-up is over.
  After a long absence the summary box of 5.7 comes in its place.
- **Going offline on purpose**: File, Work Offline (`link.offline`) closes the link and
  stops the tries; the same command brings it back. It is what Esc in a progress box of
  a catch-up does.
- **A copy that is lost** (a checksum differed; the server does not know the replica;
  the server lost revisions): the copy is put aside as an ordinary document `NAME-1`
  beside the user's documents and stays open in its window under that name, marked
  `COPY`. The shared document is fetched anew and opens in a second window. Nothing is
  thrown away. The message names both.

As built: a lost copy is put aside by itself, as soon as the new one is there as a whole (4.5), and
not if nothing can be in it that the server does not have. Then the window closes
and the document comes anew, which one message says. Record files stay `COPY` where they are,
since their Save As opens a dialog. A `gusd` that was stopped or killed and started again knows
its replicas, so nobody gets another copy for that; only who has seen revisions that a power
failure took from the server does.

### 5.7 Every moment that can take long, and its progress

The rule is the owner's (decisions.md, "Progress for anything that can take long"):
`tui_progress_begin()`, which shows its box after 0.3 s if more than a second is left.

| Moment | What is shown | Esc |
|---|---|---|
| Working out the login on a slow machine | "Logging in to mill ..." with the rounds done of `n` | Stops the login |
| Making the link on a serial line (up to 30 s of RESET) | "Calling mill on COM1 ..." with a moving mark | Stops the try |
| The Shared Library reads a long folder | "Reading Team ...: 120 entries" with a count | Stops; what came is shown |
| First copy | "Fetching The Mill from mill ...", KB of KB, percent | Stops; the part is kept (1.8) |
| The server has to save or load first | The same box, fed by PROGRESS | Stops |
| Catch-up when a document is opened | "Joining The Mill: 120 of 450 changes" | Stops: the document stays offline |
| Catch-up, resync and sending again after a reconnection, while the user works | No box: the last line, "Joining: 120 of 450 changes". A box would take the keys of somebody who is typing (assumed answer to open question 7) | `link.offline` |
| Resync after a refusal | Built (transform.md 3.6, `DOC_P_RESYNC`): a box if it takes long | Not offered: it cannot be stopped |
| Merge after being away | "Bringing The Mill up to date ..." by `DOC_P_MERGE` (5.4), then the summary | Where step 10 says it can be stopped |
| Sharing a document (upload) | "Sending The Mill to mill ...", KB of KB | Stops; nothing is shared |
| Putting a copy aside and fetching anew | The first copy's box, with the message first | Stops the fetching, not the putting aside |
| Export of the store, on the server's terminal | A line of text with percent | Ctrl+C: the pause ends |

```
|  File  Edit  View  Format  Tools  Window  Help                                 |
|+----------------------------- The Mill (on mill) -----------------------------+|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||              +---------------- Shared Library ----------------+              :|
||              |                                                |              :|
||              |  Fetching The Mill from mill ...               |              :|
||              |  ################:::::::::::::::::::::::  42%  |              :|
||              |  49 of 118 KB                                  |              :|
||              |                                                |              :|
||              |                 Esc stops                      |              :|
||              +------------------------------------------------+              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
|+------------------------------------------------------------------------------+|
| PF2 Help  PF1 Menu                                                             |
```

```
|  File  Edit  View  Format  Tools  Window  Help                                 |
|+----------------------------- The Mill (on mill) -----------------------------+|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||             +---------------- Back in The Mill ----------------+             :|
||             |                                                  |             :|
||             |  You were away from mill for 2 days.             |             :|
||             |                                                  |             :|
||             |  Your changes sent:                 212          |             :|
||             |  Changes of others that came:       1,840        |             :|
||             |  Of yours not kept (see Conflicts):   3          |             :|
||             |                                                  |             :|
||             |           <<  OK  >>    < Conflicts... >         |             :|
||             +--------------------------------------------------+             :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
||                                                                              :|
|+------------------------------------------------------------------------------+|
| PF2 Help  PF1 Menu                                                             |
```

Each step of section 9 that adds one of these adds a test that the box or the line comes
when the operation is made slow. For that `gusd` has a setting that only a test build
reads, `slow MS`: it waits so long before each piece, fed revision and answer.

### 5.8 The Shared Library in Desk and in the file dialogs (DK-13, DK-14)

Desk's home window gets a button `[ Shared ]` beside `[ Files ]`, and the File Manager
a command Shared Library (`desk.shared`). It is a window like the File Manager with one
list.

```
|  File  View  Tools  Window  Help                                               |
|----------------------------- Shared Library: mill -----------------------------|
| Team / Reports                                                                 |
| Name                            Type   You may   Changed     By          Open  |
| ..                              <DIR>                                          |
| Minutes                         <DIR>  change    2027-01-02  bertram           |
| Budget 2027                     Calc   change    2027-01-02  karen       BK    |
| The Mill                        Write  own       2027-01-02  ann         B     |
| Price list                      Write  read      2026-12-19  karen             |
| Team addresses                  Cards  comment   2026-12-30  bertram           |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
| 5 entries                                     mill: connected as ann           |
| Enter Open  Esc 5 Copy Here  Esc 6 Move  Esc 7 Folder  Esc 8 Trash  Tab Mine   |
```

- The top level lists the servers of the user, then "Shared with me" and the folders of
  the server. "Open" shows the marks of those who have the document open now.
- Offline the window shows the list of the shelf (5.1): the entries that have a local
  copy can be opened, the others are shown dim with "not on this machine". The line at
  the bottom says "mill: offline".
- Tab changes to "Mine": only the entries that have a copy in the shelf.
- New folder, rename, move, trash and the trash's own view are commands of the window
  for those whose role allows them. "Copy Here" shares a file chosen in a file dialog.
- **File dialogs.** The Open dialog of every module lists an entry `Shared/` at the top
  of the user's home directory and of every drive on DOS. Entering it shows the servers
  and then the library, with the library's names, filtered to the types the module
  opens. Choosing a document there opens it as in 5.3. The Save As dialog offers
  `Shared/` too: saving into it is sharing (5.3).

**The Share dialog** (`file.share` on a shared document; DK-14):

```
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
|          +------------------------- Share --------------------------+          |
|          |                                                          |          |
|          |  The Mill            in Team / Reports on mill           |          |
|          |                                                          |          |
|          |  + People and groups ---------------------------------+  |          |
|          |  | ann (Ann Example)                 owns             |  |          |
|          |  | bertram (Bertram Miller)          may change       |  |          |
|          |  | [sales]                           may comment      |  |          |
|          |  | [all]  from the folder Team       may read         |  |          |
|          |  |                                                    |  |          |
|          |  +----------------------------------------------------+  |          |
|          |                                                          |          |
|          |  < Add... >  < Role >  < Take Away >      <<  Close  >>  |          |
|          +----------------------------------------------------------+          |
|                                                                                |
|                                                                                |
|                                                                                |
|                                                                                |
| Tab Next  Enter Close  Esc Cancel  PF2 Help                                    |
```

"Add..." lists the users and groups (NAMES); "Role" turns the chosen line through may
read, may comment, may change, owns. A line that comes from a folder is changed at the
folder. Only an owner can change anything here; others see the list.

### 5.9 Commands and keys

No key of the key maps is taken or changed. Every new command is in a menu and in the
command palette (`PF4`, `Alt+F10`), so `tools/keycheck.py` has nothing new to compare but
the marked letters of the menus, which it checks as for every menu.

| Command | Menu | Where |
|---|---|---|
| `file.share` Share... | File, below Save As; marked letter `h` | Write, Calc, Cards, Cal, Plan, Notes, Show |
| `desk.shared` Shared Library | Desk: File; and Window in every module | everywhere |
| `view.people` People | View | shared documents |
| `tools.conflicts` Conflicts... | Tools | shared documents: the list of `doc_link_note()`, which transform.md left to be built |
| `link.offline` Work Offline (a mark when it is on) | File | everywhere |
| `link.login` Log In... (`link.password` Change Password... is deferred, 2.3) | Desk: Tools | Desk |

Where a letter is taken in a module's menu the implementer takes the next free letter of
the word, and `keycheck.py` must pass.

---

## 6. DOS (LT-12 to LT-14)

### 6.1 Where the client's code lives: overlays or a helper program

By the method of [dosmem.md](dosmem.md): what counts is the memory free with an empty
document open in Write. 292 KB are free in emu2 and 264 are needed, so the margin is
28 KB. Nothing below is measured: the code does not exist. Sizes of code are guesses
from files of similar content, as in transform.md 5.4.

| Part | Code, guess | Runs |
|---|---:|---|
| Frames and messages (`lkframe`, `lkmsg`) | 4 KB | for every frame |
| Serial layer (`lkser`) | 3.7 KB, measured | for every packet |
| Remote back end (`docrem`): channels, attaching, first copy | 5 KB | partly for every frame |
| Login and BLAKE2s (`lkauth`, with `os_rnd_dos`) | 7.9 KB, built: the compression function alone has 4.0 | once for a link |
| Library window, Share and login dialogs, People, Conflicts | 12 KB | when the user asks |
| Painting marks | 1 KB in the editors' sections | idle work |

| Conventional memory taken, in bytes | A: all in overlay sections of GUS.EXE | B: transport, frames and login in a helper that stays resident |
|---|---:|---:|
| Resident in GUS.EXE: the calls into the new sections, the hook of A8 | 1,000 | 1,000 |
| Resident helper: serial layer, frames, login, its buffers, its stack and program prefix | 0 | about 15,500 |
| Overlay area, if it is to hold the link's sections together with Calc's (below) | 0, or 7,000 | 0, or 4,000 |
| Heap while a link is up: frame buffer 1,024, queue 2,048, serial buffer 1,024, link and channels 500 (of these the serial layer has 450; the queue is also its store of what is not acknowledged) | 4,600 | 500 (the rest is in the helper) |
| Heap for one attached document in steady use (transform.md 5.2: 2 KB quiet, up to 15 KB) | about 8,000 | about 8,000 |
| **With a link and one document** | **13,600, or 20,600** | **25,000, or 29,000** |
| **With no link in use** | **1,000** | **16,500 if the helper is loaded** |

**Decision: A for the protocol and the serial line.** The helper costs about 11 KB more
and is there also when nobody is linked. In overlays the code costs nothing until it is
used. Sections, in `tools/mk/ovl.mk`:

| Section | Files | Hot (`ovl.hot`)? |
|---|---|---|
| `lk_h` | what `lk_idle()` runs for a frame: the reading part of `lkframe`, `lkser`, `lkmsg`, `docrem` | yes: it runs in idle time |
| `lk` | the rest of them: making a link, OPEN, first copy, upload | no |
| `lkauth` | login, BLAKE2s | no |
| `lksec_N` | each protection of step 5a, one section each | no; never loaded with None |
| `dkshared`, `appshared` | the windows and dialogs | no |

The overlay area is 82,944 bytes because typing in Calc needs 67,632 at once
(dosmem.md). A REMOTE for a workbook needs `lk_h` (about 5 KB), `doclink_h` (2.3 KB),
`docxf` (2.8 KB) and `caxf` with `cabare` (12.9 KB) beside them: about 91 KB. So with
the area as it is, a REMOTE that arrives while the user types in Calc loads sections, and
the next key loads Calc's again. Write has no such problem (a key in Write loads
nothing, and its sections are small). Step L17 counts the loads in a session of two
users in one workbook and sets the area; 7 KB more is the guess, which the margin holds.
The rule "a key loads no section" stays and is checked with a document attached.

**The budget.** With a serial link and one shared document the PC of the budget sentence
has 188 less about 21 KB: 167 KB for documents, above the 160 of the sentence
(estimate). `make room-dos` gets a second figure: free memory with a document attached
to a test server.

### 6.2 Serial first, then mTCP

**Serial** needs nothing new from outside: `os_ser_dos.c` and its interrupt part exist
(636 bytes resident, counted already), and the serial layer is 1.3. Step L17.

`os_ser_open()` keeps an eighth of its buffer for what goes out, so of 1,024 bytes 896 are
for what comes in. Up to 9,600 bits a second a whole window fits (4 x 136 bytes). Above, it
has 4 x 262 = 1,048 bytes, which run over if the program does not fetch them in time: nothing is
lost for good, but it is sent again. Above 9,600 the link therefore needs RTS and CTS, or
a buffer of 1,536 bytes (512 more in the table of 6.1). Step L17 decides by measurement.

**mTCP** is not in the tree, and there is no network here. So this section separates
what is known from what is not. "Known" is from the mTCP manual that the specification
cites and from memory of its source; none of it was checked against the source now.

| Known, to be checked against the source | |
|---|---|
| Language | C++, built with Open Watcom, for 16-bit DOS |
| Form | A library that each program links, and configures at compile time by a header of its own (which protocols, how many sockets, how many and how large buffers) |
| How it runs | The packet driver's interrupt only puts frames into buffers. All of TCP/IP runs in the foreground when the program calls the library's polling, which it must do often. It hooks the timer tick and Ctrl+Break |
| Settings | A text file named by the environment variable `MTCPCFG`: address, mask, gateway, the packet driver's interrupt |
| Needs | A packet driver for the card, loaded before |
| Licence | GNU GPL version 3, as the specification says. GUS is GPL-3.0-only, so linking it or shipping it beside GUS raises no question |

| Must be found out, in this order | |
|---|---|
| 1 | Its memory model, and whether its objects link with GUS's large model and the overlay manager (dosmem.md section 7, point 6) |
| 2 | The size of ARP, IP, TCP and the packet interface alone, with one socket and the fewest buffers that keep a link of 19 bytes a key alive: `tools/dosmem.py` on a trial build. The guess is 25 KB of code and 15 KB of buffers |
| 3 | Whether it needs the C++ runtime's heap after its start |
| 4 | Whether its polling can be called from another program's context through an interrupt (for the helper below) |
| 5 | Whether names are needed (DNS is more code); numbers only is the first step |

**Decision: mTCP runs as a helper program of its own, `GUSTCP.EXE`, resident, loaded
before GUS by those who use TCP.** The reasons:

- The stack must be polled all the time while a link is up, so in overlays it would sit
  in the overlay area for good: it saves nothing over being resident.
- C++, its runtime and its memory model stay out of GUS.EXE. Question 1 above then
  decides nothing.
- Who links by a serial line, or not at all, pays nothing.

GUS reaches it through a software interrupt that the helper takes (the first free one
of 60 to 66 hex, found by the text `GUSTCP` in front of the handler, as packet drivers
are found):

| AH | Call | |
|---:|---|---|
| 0 | Version | Is it there |
| 1 | Open | DS:SI address and port as text. Does not wait |
| 2 | State | Connecting, open, closed by the other side, error |
| 3 | Send | ES:DI bytes, CX how many; AX how many it took |
| 4 | Receive | ES:DI room, CX how much; AX how many came |
| 5 | Close | |
| 6 | Poll | Gives the helper time: it runs mTCP's polling on a stack of its own. `lk_idle()` calls it in each turn while a link is up |
| 7 | Unload | |

`os_net_dos.c` turns `os_net_*` (section 9, step L1) into these calls for `tcp:` and
into `os_ser_*` for `tty:`. One socket is all it needs (LT-13).

**The budget with TCP.** The helper is about 42 KB by the guess above. The PC of the
sentence then has 188 less 14 (client, without the larger area) less 42: about 132 KB
for documents, under the 160 of the sentence. The specification's own table gave the
network 52 KB. Open question 4.

**What the owner must fetch**, since nothing here reaches a network. Put under `.tools/`,
never into the tree:

| What | For |
|---|---|
| The mTCP source archive of the version the specification cites (2025-01-10), from its author's site | Steps 1 to 5 above; `GUSTCP.EXE` |
| A packet driver for the network card that the second emulator shows (NE2000: `NE2000.COM` of the Crynwr collection) | Running it |
| The second DOS emulator (8.4), and a DOS for it to start if it brings none (FreeDOS: kernel, `COMMAND.COM`, `MEM`) | Every DOS test of the link |
| The sizes of MS-DOS 5 or 6 and the utilities from `MEM /C` on a real PC | Still open from dosmem.md |

### 6.3 Stack

The DOS stack has 6,144 bytes. transform.md 5.3 measured 922 to 1,166 bytes for a
message at a client, which leaves about 1,190 above the deepest use seen. So:

- `lk_idle()` runs from the event loop, where little is on the stack, and gives a message
  to `doc_link_msg()` from there, never from inside a dialog's own loop beyond what the
  loop already has.
- The three functions above `doc_link_msg()` (`lk_idle`, the frame reader, the message
  reader with its `DocMsg` of about 50 bytes) take at most 250 bytes together. No buffer
  is on the stack: the frame buffer and long messages are blocks.
- BLAKE2s needs 128 bytes of working words; they are in the block of the login (`LkLogin`,
  344 bytes), not on the stack. The login does not run inside a message.
- Step L17 measures the deepest stack in a session of two users under the second
  emulator and in the unit tests under emu2, as transform.md's step 8 did.

### 6.4 What Lite leaves out

| Lite has | Lite leaves out |
|---|---|
| Login, one link by serial line or TCP | The server itself (SY-23, a stretch item) |
| The Shared Library: browse, open, first copy, share a document, the Share dialog | New folders, moving, the trash's view: done from a Full client |
| Co-editing in Write, Cards, Cal, Plan, Notes; in Calc only when the owner answers transform.md's question 12 with one formula code for both editions, else workbooks read-only | |
| Marks of colleagues, the last line, People | |
| Work offline, catch-up, sending again | The merge of operations after long detached work (transform.md 5.2 and 8.6): the copy is put aside and the document fetched anew. HELLO says so (1.5, edition bit 1) |
| The line for a conflict, and the messages of the home window | The Conflicts window |
| Smaller bounds: undo list 2 KB, unsent work 2 KB (transform.md 5.2) | History of a shared document (History is Full only today) |
| Protection None; others as sections if step 5a says a PC can bear them | Talk (LT-16, Phase 4) |

---

## 7. Room for messages, notifications, shared record stores and Talk (SY-17)

Their design comes with step 7 of the plan. The protocol and the store leave this room,
and nothing here is built before.

| For | Room |
|---|---|
| Shared record stores: shared calendars, address books, task lists | Nothing new. They are record-set documents in the library with roles, opened on a channel like any document. The transform for records is built. Question 6 of transform.md (packets of records by field) is answered for them by the server |
| A user's messages and notifications | A record set for each user in `mail/NAME/`, owned by that user and opened on a channel like a document. NOTIFY (kind 10) on channel 0 only says that something new is in it, with a kind (mention, assignment, invitation, reply, message), the sender, the entry it is about and a line of text for the last line and the home window. Kinds 72 to 79 are kept for requests about messages (send to a user, mark read) |
| Talk and activity views | The specification's type "append log". A channel opened with OPEN on an entry of the type `talk`. Kinds 64 to 71: APPEND (a line), APPENDED (its number, time and author, to everyone on the channel), LOG (lines before a number, for the history). The store keeps each as plain text in `talk/`, as TA-1 asks |
| Presence of users as such (TA-2, CD-10) | WHO and PRESENCE on channel 0, which carries none today |
| Links to documents checked against the reader's role (TA-7, PO-19) | The entry numbers of 3.4, and the role worked out at OPEN |
| Hooks and the server's search index | Not in the protocol. Files of the store |

A server of this version answers OPEN on an entry of a type it does not serve with
`GE_UNSUPPORTED`, and passes over kinds 64 to 79 (1.2).

---

## 8. Testing

### 8.1 Pieces, on all three targets

| Test | Checks |
|---|---|
| `t_lkframe` | Every kind: a message is made, its bytes are those of a table in the test (the sizes of 1.7 among them), and read back. Long messages in parts with frames of other channels between. 100,000 random and damaged byte strings on the host (300 on the targets): the reader never reads outside its buffer and ends with an error or a message |
| `t_lkser` | The serial layer against itself over a line in memory that drops, damages, adds, repeats and reorders bytes, stops and dies by a seed: everything arrives once and in order; a dead line is seen; RESET in the middle; every single byte damaged, lost or added |
| `t_lkauth` | BLAKE2s against the vectors of RFC 7693. A login against vectors made by a model outside the tree. A wrong password, a changed HELLO, changed flags, a false server, PASSWORD with each of its bytes changed, the login by account |
| `t_docrem` | The remote back end against a server that the test plays message by message, over a line in memory and with a clock of its own (L6): the shelf and its files, every state of a link, a first copy in pieces that is given up, cut off, spoiled and taken up again, and a power failure before each step that writes, with and without what was not synced |
| `t_remlost` | The same server, started again with a new epoch, set back, or without knowledge of this replica: the new copy beside the old one, its line cut, its bytes spoiled, its channel closed, the old one closed by the user; a power failure before each step until it is in its place; a checksum that differs; PROGRESS before OPENED; colleagues and their cursors |

### 8.2 gusd and many clients on the host

- **`linkbot`** (`tests/link/linkbot.c`, host and CMMC-68): a program that holds N
  clients without a screen. Each is a real document with a real `DocLink` and the real
  remote back end, over its own link to a real `gusd` on a Unix socket. It makes changes
  with the generators of the fuzzer (`tests/unit/t_xf.h`), by a seed.
- **The rig holds the clock.** (Built in L5: `G2_NET` in the shim, `Clock.run_net()` and `Service`
  in `vpty.py`. Time passes only when every program has looked at its sockets and found nothing
  since the others last did something.) `gusd` and `linkbot` run under `tools/rig/vpty.py` with
  the shim of gate G2: their time passes only as the rig lets it, and a wait ends when
  its time is over or something came. `vpty.py` gets a class for a program without a
  terminal (`Service`), and the shim's `poll` has to end a wait when a socket can be
  read without moving the clock past that moment. An hour of five users then takes as
  long as the programs compute, which is minutes on the host.
- **`make test-link`** (host, about a minute): for each type, sessions of 2 to 5 clients
  with the checks of transform.md 6.3 (all checksums equal at quiet moments and at the
  end, no operation ever invalid, refusals agree), and with the link's own events by the
  seed: a client is cut off and comes back; a client is throttled to 960 bytes a second
  by a proxy of the rig and falls behind; `gusd` gets TERM and is started again; `gusd`
  is killed; the power fails at the server (`G2_DIE` at a write of a journal) and the
  clients that were ahead put their copies aside; a role is taken away in the middle.
  Built in L7 (`tests/link/link.py`): `keep` (TERM, kill and kill in the middle, and a start
  again, while three clients edit), `power` (`tests/link/disk.py` has a list of every write,
  sync and rename below the store, from the shim's `G2_DISK`, and makes the disk as it was after
  each of them: with nothing of what was not forced, with some of it, and with a second cut while
  the server recovers), `room` (the disk is full at each write, for one write or ten: `G2_FULL`),
  `cap`, `unload`, `behind`, `foreign` (a journal that is not the one of `.gm`), `point` (a kill
  between a save's entry in the journal and its file) and `many` (more than 32 replicas). Since the
  loading in steps also `loads` (gusd is killed or stopped 20 times at ever later moments of
  loading, on a slow disk, while another document is being edited; then `.gm` with wrong places)
  and `burst` (the power fails at places around the save after 200 batches of a long text, while three
  people go on, and again while it is read back). `G2_SLOW` makes each access to the store take its
  time. Not simulated: an error of a sync. `t_xfgo` restarts the server's
  side in the middle of random sessions, without a link. The throttled client is L8's.
- **Recorded sessions over the wire.** (Built in L5 without `step` or a test build: `linkbot play`
  gives the server one message at a time and waits for a PONG after each, which has the same
  effect. 53 of the 77 sessions are played; the others need record sets of the tests, a limit
  or a role that gusd does not have.) The design was: `gusd` in a test build has `step`: it takes one
  batch from its links only when ADMIN says so. With it `linkbot` replays the sessions
  of `tests/data/xf/` (transform.md section 7) through real frames: `s` sends, `d` lets
  the server take one, `r` lets a client read one message, and the checksums after `q`
  are those in the files.
- **Real sessions.** `tools/rig/smoke.py` gets a part `smoke-link`: `gusd` with a store
  below the build directory, two sessions of `gus` on ptys; one shares a text, the other
  opens it from the Shared Library, both type, the screens show each other's text and
  marks, the server is stopped and started, and golden screens are taken of the states
  of section 5. (Built in L6 as `make smoke-link`, `tests/link/pairs.py`: 11 legs by now, with a line
  between that can be held, cut and slowed down. Sharing and marks come with L12 and L13.
  `make smoke-link-cmmc` has gusd and two sessions in NetBSD.)

### 8.3 On the simulated CMMC-68

`gusd` and four sessions on one machine, as gate G2's four users (`tests/gate/g2users.py`
and its helpers, which type for the lines the port has no driver for yet). Measured, by
the method of BUILD.md "Four users typing" (many runs, the mean and its error):

| Figure | Compared with |
|---|---|
| Cycles of `gusd` for a batch, with 1 to 4 clients in the document | The table of 4.9 |
| The four-user typing figures with all four in one document; in four documents; in four documents that are not shared | Gate G2's figures of the same build (`g2cmp.py`) |
| The same with `pace` 300, `gather` 60 and `nice` 4, one at a time | The line above |
| The time from a key to its appearing on a colleague's terminal, median and 95th percentile | Nothing yet: it is reported |
| The longest time the server did not serve a link (a load, a checksum, a sync) | 4.1 |
| Private memory of `gusd` with the gate's document | 4 MB |

### 8.4 DOS: the second emulator

emu2 runs DOS programs without a machine: it has no serial port and no network card. It
stays for the unit tests and the smokes. The link needs a second emulator, which the
owner has decided (decisions.md). What it must offer:

| Must | Why |
|---|---|
| Run without a window, started and ended by a script | The rigs |
| 640 KB of conventional memory, settable lower; an 8086 or 286 processor, or a switch for it | The budget of dosmem.md |
| A serial port tied to a pty or a socket of the host | The serial link; YMODEM and "Two machines" of alpha1's open decision 7 |
| A network card for which a packet driver exists, tied to a socket of the host without administrator rights and without leaving the machine | mTCP against a `gusd` on the host |
| Keys from a script and the text screen readable by a script | Driving GUS as `smoke.py` does |
| A directory or an image of the host as its disk | Installing the build |
| Not required: exact timing | Speed on a PC is not judged by the gates |

| Candidate | Serial | Network | Scripted keys and screen | Remark, from memory |
|---|---|---|---|---|
| DOSBox-X | to a pty, a socket or a null modem | NE2000, through slirp or pcap | Weak: keys by its own commands, the screen only as pictures | The one the plan names. Its own DOS, so no DOS to fetch |
| QEMU (`qemu-system-i386`) with FreeDOS | to a pty or socket (`-serial`) | NE2000 on the ISA bus, to a socket or the user-mode stack | Good: a text screen on a terminal (`-display curses`), keys through its monitor | A 386 and up, so no 8086 and not the speed of a PC; needs a DOS image. It happens to be installed on the build host of this document; that must not be assumed |
| 86Box, PCem | to a pty or socket in newer versions | NE2000 and others | Weak: made for windows | Exact machines with their ROMs, which have to be fetched too |
| dosemu2 | to a pty | a packet driver of its own | Good on a terminal | Runs the code on the host's processor: no 8086, and needs kernel features |

Which one is the owner's choice when step L17 starts; QEMU with FreeDOS is the
recommendation for the rig (open question 8), and the regression comparison against emu2
on the existing smokes comes first, as the plan says.

The PC's link in the rigs: to a `gusd` on the host by the emulator's serial port on a
pty, and by its network card on a socket of the host. To the simulated CMMC-68 the
serial way needs a line that no terminal has: the simulator has five (the monitor's and
four of two cards), and NetBSD drives one card so far. The CMMC-68 simulator also has
an Ethernet card on a UDP port of the host (`-ethnet`); whether the second emulator's
card can be tied to that, and whether the port's NetBSD has the driver and TCP/IP up, has
to be found out (10.3).

### 8.5 The G3 rehearsal and the gate

**The hour.** The rig types for five users by a seed: bursts of 2 to 8 characters a
second with pauses, moves, deletions, formatting, a comment now and then; in Write for
the gate, and a shorter leg each for a workbook and a card file. Every user types words
that carry his number and a count (`u3w00412`), so that every word can be found again.

| Leg | Machines | Length |
|---|---|---|
| Rehearsal 1 (step L10) | Host: `gusd`, four sessions of `gus` on ptys, one `linkbot` client in place of the PC | 10 minutes of the rig's clock, then the hour |
| Rehearsal 2 (step L10) | Simulated CMMC-68: `gusd` and four sessions; the fifth is a `linkbot` client on the same machine | 5 minutes; the hour if the simulator runs it in a night (its speed for a full processor is to be measured) |
| The gate (step L20) | Simulated CMMC-68: `gusd` and four sessions. The PC: GUS.EXE in the second emulator, on the link that 8.4 finds | An hour |

**What "without divergence" is measured by.** All of these must hold:

1. Every CHECK of the hour agreed: no client reports `DOC_L_DIVERGED`, and the server's
   count "checksums wrong" is 0. At least one CHECK was compared by each client every 5
   minutes (the rig makes a quiet moment of 3 s every minute, so that they can be).
2. At the end the rig stops typing and waits until every client shows `Shared`. Then the
   checksum of the type (`DocType.checksum`, the number of SY-15) of each client's local
   copy and of the server's document are one number. A new command prints it: `gus sum
   FILE`.
3. A second witness that does not use that code: each copy exported as plain text is the
   same bytes.
4. Nothing was lost on the way to agreeing: every word the rig typed and did not itself
   delete is in the text exactly once.
5. No client was `LOST`, put a copy aside or fetched anew, except in the power-cut leg.
6. Reported beside it, without a limit: refusals (none is expected in a text), notes,
   times a client was behind, the figures of 8.3.

**Stopping the server.** Vignettes inside the hour:

| At | What | Must hold |
|---|---|---|
| Minute 20 | `gusd stop`; two minutes later `gusd run` | Within 5 s every client shows `OFFLINE` and its message. All five go on typing for the two minutes and every key is echoed. After the start all reconnect by themselves within 40 s and show `Shared` again. Checks 2 to 5 at the end |
| Minute 35 | One client's link is cut for five minutes (the PC's cable) | It types on; on return its work and the others' are merged; the summary comes (from step L14 on) |
| Minute 50 | `gusd` is killed, and started after 30 s | As minute 20: nothing acknowledged is lost |
| A leg of its own, not in the hour | The power fails at the server's machine while five type | After the start every copy is either attached again or put aside with its message; no copy is without the words its user typed; the server's document is one of its own earlier states |

---

## 9. Order of implementation

Each step is one agent's work, host first, ends with tests that pass, and says what the
targets run. "L" is for link, to keep these apart from the steps of transform.md ("T").

| # | Step | Files | Tests | Needs | Targets |
|---|---|---|---|---|---|
| L1 | Sockets in the OS layer: `os_net_listen`, `os_net_accept`, `os_net_connect`, `os_net_read`, `os_net_write` (none waits), `os_net_close`, `os_net_wait` (several at once, with a time), `os_net_fd` for `os_wake_add`, `os_net_peer` (the account at the other end of a `unix:` link). Addresses `unix:`, `tcp:`, `tty:` (the last through `os_ser_*`) | `src/os/gusos.h`, `os_net_unix.c`; DOS: a stub that gives `GE_UNSUPPORTED` | `t_osnet`: two ends in one process, a full queue, a closed end | | host, CMMC-68 |
| L2 | Frames and messages (1.2, 1.4 to 1.7, 3.4) as functions on buffers, no I/O: `src/link/guslink.h`, `lkframe.c`, `lkmsg.c` | `src/link` | `t_lkframe` | | all three |
| L3 | BLAKE2s and the login as functions on buffers; the user file read and written | `src/link/lkauth.c`, `lkuser.c` | `t_lkauth` | | all three |
| L4 | The serial layer | `src/link/lkser.c` | `t_lkser` | | all three |
| L5 | `gusd`, first form: the loop (4.1), links, HELLO, login, one flat library made by `gusd init`, OPEN and CLOSE, a document loaded and served with `doc_srv_open()`, the messages of 1.7 passed to and from `doc_srv_msg()`, A3, A10, stop on TERM. Both logins (2.1, 2.6); every failed login closes the link; the lock for the server's whole run (2.5). The client's side keeps the payloads of both HELLOs until it has checked AUTH 4 `linkbot` and the rig's `Service` | `src/gusd`, `tests/link`, `tools/rig/vpty.py`, `tests/gate/g2shim.c` | `make test-link`, the sessions without restarts | L1, L2, L3 | host; CMMC-68 compiles and runs one session |
| L6 | The remote back end: A8, the shelf, link files, the link in the session's loop, attaching, first copy with progress and taking up again, the last line (5.6), reconnecting. Two sessions co-edit a text | `src/doc/docrem.c`, `src/app`, `src/link/lkclient.c` | `t_docrem`, `smoke-link`, golden screens | L2, L3, L5 | host; CMMC-68 smoke; DOS compiles, overlay placement |
| L7 | What the server keeps: A1, `.gm`, `.gx`, slots, saves (4.4), the cap and unloading (4.2), epochs and the answers of 4.5; the client puts a copy aside | `src/gusd`, `docserv.c`, `docrem.c` | `test-link` with TERM, kill and power cut; `t_doclink` grows for A1 | L5 | host, CMMC-68 |
| L8 | Feeding and flow control: A2, the queue's marks, the three states (4.7), pieces and windows by line speed, PING, notes kept for a channel that is behind | `src/gusd`, `docserv.c` | `test-link` with the throttled client; a first copy of 100 KB at 960 bytes a second while another channel types | L7 | host, CMMC-68 |
| L9 | Grants over the link: A6, GRANT and GRANT-ASK, the server's count, the link file | three types, `src/gusd`, `docrem.c` | `test-link` for all three types; comments, records and sheets made by several at once | L5 | all three for A6 |
| L10 | **The first rehearsals and the measurements** (8.3, 8.5): A4, `pace`, `gather`, `nice`; the table of 4.9 replaced by measured figures in this document; a recommendation for the settings | `tests/gate/g3*.py`, this file | rehearsals 1 and 2 | L6 to L9; T12 for the cost of a batch | host, simulated CMMC-68 |
| L11 | The library and roles at the server: folders, the messages of 3.4, upload, roles worked out and checked (3.2), A5, ROLE, the log | `src/gusd`, three types | `test-link`: every request by every role; a role taken away with a batch on its way | L7 | host, CMMC-68; A5 all three |
| L12 | The library at the client: the Shared Library window, `Shared/` in the file dialogs, sharing a document, the Share and login dialogs (the password dialog is deferred, 2.3), Settings "Servers" | `src/desk`, `src/app`, `src/tui` | unit tests of the windows, golden screens, `smoke-link` grows | L6, L11 | all three |
| L13 | Presence: WHO, PRESENCE, marks in Write, Calc and the record modules, People | `src/edit`, `src/calc`, `src/rec`, `docrem.c` | golden screens on a VT100; `b_edit` shows that a key costs what it did | L6 | all three |
| L14 | Away and back: `doc_link_resume()` used, CATCHUP forms 1 and 2 and their answers, the summary, the Conflicts window, A7 | `docrem.c`, `src/gusd`, `src/app` | `test-link`: a client away for 500 operations against 500; a crash at each stage | T10 | host; 50 against 50 on the targets |
| L15 | TCP and serial at the server and at the Unix client: `tcp:` and `tty:` addresses, the serial layer under a link, timeouts of 1.9; the seam of 2.4 with the test protection | `os_net_unix.c`, `src/gusd`, `lksec.c` | `test-link` over TCP on the loopback address and over a pty pair with noise; a link that dies silently | L4, L8 | host, CMMC-68 |
| L16 | Administration: the commands of 4.8, those on users and groups through the running server or under the lock (2.5), pause, export, restore, `gusd check`, the `rc.d` script, status | `src/gusd` | a test for each command; a store copied while paused opens standalone | L11 | host, CMMC-68 |
| L17 | The second DOS emulator in the rigs, compared with emu2 on the smokes; the DOS client by serial line: sections, the overlay area, `make room-dos` with a document attached, the stack; above 9,600 bits a second RTS and CTS or a serial buffer of 1,536 bytes, whichever the measurement favours (6.2) | `tools/rig`, `tools/mk/ovl.mk`, `os_net_dos.c` | the DOS part of `smoke-link` over a serial line to a `gusd` on the host | L6, L15; the emulator fetched | DOS |
| L18 | mTCP: the five questions of 6.2, `GUSTCP.EXE`, `os_net_dos.c` for `tcp:` | `tools/`, `src/os`, a directory for the helper | the same smoke over the emulated network card | L17; mTCP and a packet driver fetched | DOS |
| L19 | Messages, shared stores, Talk (section 7), after their own design | | | L11 | |
| L20 | Gate G3 (8.5), release 0.3.0-alpha1 | `tests/gate` | the gate | all; T10 to T12 | three targets |

In parallel: L1, L2, L3 and L4 from the start. After L5: L6, L7 and L9. After L6: L13.
After L7: L8 and L11. L12 after L6 and L11. L15 and L16 beside L12 to L14. L17 as soon as
L6 and L15 are done and the emulator is there. Step 5a of the plan plugs into L15's seam
and changes nothing else.

What each needs from transform.md's steps 10 to 12:

| Step here | Needs |
|---|---|
| L5 to L9, L11 to L13, L15 to L18 | Nothing |
| L10 | T12's benchmark for the cost of a batch, if it is there; else L10 measures it itself |
| L14 | T10: 5.4 lists it |
| L20 | T10 (the vignette of minute 35), T12 (overlay placement, recorded sessions); T11 only in that packets refuse a shared document |

The additions A1 to A8 and A10 of 4.3 touch files that transform.md's steps built. Each is made
by the step named here, as an addition, with a test in `t_doclink.c` or the type's test,
and `make fuzz` must pass after A1, A2, A4 and A5.

---

## 10. For the owner

### 10.1 Open questions, each with a recommendation

| # | Question | Recommendation |
|---|---|---|
| 1 | A power cut at the server can lose its last 5 s for everybody; a client that saw them keeps its copy aside and the user compares (4.5). The specification wanted clients to send acknowledged batches again | Accept. Sending again cannot be made right with transformed batches. The other way is a forced write for every batch, 51 to 139 ms each in which no key of anybody is served. `sync` is a setting for who wants 1 s |
| 2 | Four users typing at once into one document fill the CMMC-68's processor by the estimate of 4.9, with the server on the same machine | Measure in step L10 before deciding anything. Then choose among: `pace`, `gather` and `nice` as the measurement proposes; the gate's typists typing as people do (bursts and pauses); the server on a second machine for offices that co-edit heavily. Gate G3 asks for no divergence, not for a response time; the figures are reported as gate G2 reports full speed |
| 3 | Does a user at a terminal of the server's own machine type a password for `gusd`, or does the server trust the system account on its Unix socket? | **Answered (owner, 2027-01-02):** the system's account counts, no password. Built as 2.6 says |
| 4 | With TCP the DOS client and the mTCP helper leave about 132 KB for documents on the PC of the budget sentence, not 160 (estimate, 6.2). By serial line it is 167 | Say the sentence for two machines: 160 KB linked by serial line or not at all, 120 KB linked by TCP. Decide after step L18 has the real size |
| 5 | The server's journal of a shared document is never made smaller in Phase 3 and grows by 64 bytes for a one-key batch: 5.5 MB for the gate's hour, and for an office perhaps 1 MB a day for a busy document (estimate) | Accept for Phase 3 and show the sizes in `gusd status`. Thinning is SY-19, outside this phase; when it comes, the old journal is set aside as a file and the feed and the map read across both |
| 6 | Sharing a document moves the file from its place into the shelf (5.3) | Move. A copy left behind would be edited by mistake. Save As gives a copy to who wants one |
| 7 | A catch-up after a reconnection shows its progress in the last line and not in a box, because the user may be typing (5.7) | Accept: it is progress shown, and a box would take his keys. At opening, where the user waits anyway, it is a box |
| 8 | Which second DOS emulator | QEMU with FreeDOS for the rigs: it can be driven and read by a script. DOSBox-X beside it by hand if a machine closer to a PC is wanted |
| 9 | The login is built on BLAKE2s now, before step 5a has measured anything | Accept. The login is always on and cannot wait for 5a; the function is of the kind 5a looks at, shares its core with ChaCha, and HELLO has a number for another login if 5a finds a reason |
| - | A user changes his password from a client (2.3, 5.2) | **Deferred (owner, 2027-01-02)** to a later phase, with every other change of users, groups or administrators over TCP or a serial line. At the server's machine: `gusd passwd` |
| 10 | A viewer or commenter attaches like an editor and is refused locally (A5); a workbook's note is the only thing a commenter may add in Calc, and nothing in a record set | Accept for Phase 3 |
| 11 | The TCP port 4870 | Any free number serves; it is a setting |
| 12 | A PC on a serial line reaches `gusd` on a line that `gusd` opens itself (`listen tty:`). A PC that logs in through a terminal line and then starts a link is not built | Accept. That would be a relay program; it can come later without a change to the protocol |
| 13 | PRESENCE does not say of which revision its place is, so a place that crosses changes of others is off until it is sent again, a second after they are quiet (5.5) | Accept in this version of the protocol. With the next change of the protocol PRESENCE gets the revision, as the head of a batch has it, and the second one goes |

### 10.2 Departures from the wording of the specification

| The specification says | This design |
|---|---|
| "A batch holding one typed character is about 12 bytes, an estimate" | 19 bytes as OP, 7 for its ACK, 20 for each colleague (1.7) |
| "All integers are variable-length" | All but six fields of fixed width: the CRCs, the checksum of CHECK, the replica number, the store's number, and the salts, numbers and proofs of the login |
| "On a serial line ... a framing layer adds sequence numbers, a CRC-16 and retransmission" | So built, as a layer under the same frames, with escaping (1.3) |
| "Clients keep acknowledged batches until a CHECK confirms them on disk, and resend them after a restart" | Not built. Epochs and a copy put aside (4.5). Question 1 |
| "The journal is appended at once and forced to disk every second" | The server writes at once and forces after 5 s (the local back end departs the same way already, `gj.md`) |
| "Divergence found by CHECK: the client discards its copy, reloads the snapshot and reapplies its pending batch" | The copy is not discarded but put aside as a document, and the shared one fetched anew (5.6); `doclink.c` as built goes to `LOST` there, and also when the same batch could not be applied two times running with nothing of the client's own pending (it would be asked for again without end) |
| "A snapshot is written when idle, at close and every 1,000 batches" | When quiet for 30 s, at close, after 200 batches and before a first copy if the save is more than 256 revisions old (4.4) |
| "PRESENCE: cursor, selection and viewport" | Cursor and selection. The viewport belongs to follow mode (SY-18), which is outside Phase 3; the message can take more numbers |
| "OPEN, CLOSE: attach to a document or service channel, stating the last revision held" | And the replica number, the epoch and the last batch number |
| "Link privacy: an optional stream cipher, chosen in Phase 0" | The seam only (2.4); step 5a chooses, as decided on 2027-01-01 |
| "Public-key handshakes ... are excluded" | Room is left for one (SECURE), as decisions.md "Securing the link" says |
| "Backup: the server pauses, and its store is copied as plain files" | So built; one document is exported without a pause (4.8) |
| "The client ... composes further edits meanwhile" | Recorded already (decisions.md, "No general compose") |
| The budget table of GUS-NU: "Packet driver and network buffers ... 52 KB" | About 42 KB for the TCP helper by a guess, none for a serial link (6.2) |
| DK-19, the server administration panel, a stretch item | The command `gusd status` only |

### 10.3 What could not be settled, and what must be measured first

| What | When | Why it matters |
|---|---|---|
| The cost of a batch at the server and at a receiving session, and the four-user figures with `gusd` running | L10 | 4.9 is put together from parts. It decides question 2 |
| A system call that moves a few bytes on a Unix socket, and a write to a journal that is not forced | L10 | 6,000 cycles is a guess that the whole table of 4.9 leans on |
| A checksum of a document of 100 KB on the 68010 and on a PC, at the server and in a session | Measured on the CMMC-68: 1.2 s for 10 KB of text, 10 s for 100 KB. At the server it is made in steps (A9, 4.1). The session: L10; DOS in L17 | The session's `check()` must not run between two keys. It can use the same steps (`DocCo.sum_some`), which begin anew when something changes |
| Replaying 1,000 batches at the server | Done after L7 (4.9): the journal is read from the `saved` point of `.gm`, the file is saved after 200 batches, and the others are served meanwhile | It took 21 to 50 s, and the loop served nobody. Now 7 to 15 s in the same test for who waits, and about 1 s at most for the others |
| A journal that is damaged in the middle | L11 | `doc_open()`'s quick look takes an operation's entry for granted when it only counts. A wrong byte in an operation long before the last save is found only by the history, an export or a restore. L11, which restores documents from journals, should look at every CRC first and say where the damage is |
| The speed of the CMMC-68 simulator with a full processor | L10 | Whether the gate's hour runs in a night |
| Overlay loads for a REMOTE in Calc; the deepest stack with a link | L17 | The overlay area and the budget (6.1, 6.3) |
| Everything about mTCP | L18, after the owner has fetched it | 6.2 |
| How the PC of the gate reaches the simulated CMMC-68: by Ethernet between the two emulators, or by a serial line that no terminal has | before L20 | 8.4. It needs the port's network driver, or a third serial card, or one terminal user fewer |
| The driver for the second serial card of the NetBSD port | the port | Four real terminal lines; without it two of the gate's four users are typed for by helpers, which take 16 % of the processor (typing-position.md) |
| Whether the shim of gate G2 can hold the clock of a program that waits on sockets. Found in L1: yes, `os_net_wait()` is `poll()`, which the shim holds. But a program that stands there sees what comes over a socket only when the rig lets it go on, and a wait for room to write (`OS_NET_WRITE`) passes in the time of the host | L5: settled, yes | 8.2. With `G2_NET` the shim ends a wait when a socket has something, at the time of all other programs |
| The sizes of the server's program and of its private memory on the CMMC-68 | L5: 1,137 KB of text, 119 KB of data; 700 KB resident with one document and two links. To be made smaller: the kit's strings and dialogs that the types' files pull in | The 4 MB of the specification |

### 10.4 What was checked

Nothing in this document was run on a target. The figures of the serial layer in 1.3 are from
step L4's model of a line. Checked with a throwaway model outside the
repository: the growth of the journal in 4.4. The sizes of the messages in 1.7 were
measured when step L2 was built (`t_lkframe`; the bytes are the same on all targets). Read in the code and relied on: `doclink.h`, `doclink.c`
(`doc_link_msg`, `joined`, `check`), `docserv.c` (all of it), `docxf.h`, the journal
format `gj.md`, `gusos.h`. Everything else is argued on paper, and each estimate is
marked where it stands.
