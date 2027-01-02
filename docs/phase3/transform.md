# The transform (SY-9): design

This is the design for requirement SY-9 of `docs/spec.md`: "Transform for all
three types, with a randomised convergence fuzzer and a conformance suite of
recorded sessions". It is written so that a coding agent can build it without
making design decisions. Where a decision belongs to the owner, section 10
lists it with a recommendation, and the text before it says which answer the
rest of the document assumes.

Section 9 says in which order it is built. Section 11 says which rules were checked with a
throwaway model and which are argued on paper only.

Words used:

| Word | Meaning |
|---|---|
| Operation | One encoded change of a document, as `doc_apply()` takes it |
| Bare, full | The two forms of an operation (DR-11). Bare says what to do. Full also records what it destroys |
| Batch | The operations one client sends in one OP message, in their order |
| Earlier, later | The place of two operations in the server's order. The server's order is the only order there is |
| Replica | One copy of a document: the server's, or one client's |
| In flight | The one batch a client has sent and not yet had acknowledged |
| Buffer | The operations a client has made since, not yet sent |
| Refuse | The server does not accept a batch. Its author's replica takes it back |

---

## 1. What is transformed, and the property that is required

### 1.1 The property

Let `a` and `b` be two operations made on the same state `S`, and let `a` be
the earlier. The transform gives `a'` and `b'`. It must hold that

    S, then b, then a'   is the same state as   S, then a, then b'

This is the property usually called TP1. It is the only one required.

The second property of the literature (TP2) is **not** required and must not be
assumed. TP2 is needed when three operations can be transformed against each
other in different orders at different replicas. That cannot happen here:

- The server gives every batch one place in one order.
- The server transforms a new batch only against the batches that are already
  in that order after the new batch's base revision, in that order.
- A client transforms a batch from the server only against its own
  unacknowledged operations, which are all later in the order.

So every transform has exactly two sides, and the later side is known. Packets
keep this true by naming one of the two machines the keeper of the order
(section 8).

The states compared are whole documents: text, attributes, comments with their
ranges, properties, cells, names, records. "The same state" means the checksum
of section 6.3 is equal.

### 1.2 The transform works on bare operations

The transform never reads a model and never needs the old values an operation
destroys. It takes bare operations and gives bare operations. Each replica
completes a transformed operation against its own model just before it applies
it (`DocType.complete`), so the full form in each journal is exact for that
replica, and undo and history keep working as they do today.

This needs one change to the existing operations: Calc has no bare form today
(section 1.6).

### 1.3 The interface

Each document type gets one function, reached through a new member of `DocType`:

```c
/* What a transform tells its caller. */
typedef struct DocXf {
    /* Receives the operations that a and b become, in their order. */
    int (*emit)(void *ctx, int side, const u8 *op, u16 n, u8 flags);
    /* Told of every change that lost against another: section 4. May be NULL. */
    void (*note)(void *ctx, int what, int loser, const u8 *key, u16 klen,
                 const u8 *value, u16 vlen);
    /* Text only: the flags (TXC_*) of comment id, or -1 if it is not known. */
    int (*kind_of)(void *ctx, u16 id);
    void *ctx;
    u8 *work;
    u16 room;               /* the bytes of work: 2 * (an + bn) + 512, but at
                             * most 2 * DOC_OP_MAX */
    u8 only_b;              /* nobody wants what a becomes: it need not be made,
                             * and may be emitted all the same */
} DocXf;

#define DOC_XF_A 0
#define DOC_XF_B 1
/* a and b are bare and were made on the same state. a is the earlier.
 * aflags, bflags: DOC_JOIN, DOC_DERIVED of each.
 * GE_OK, or DOC_XF_REFUSE: the two do not go together and the later one's
 * batch has to be refused; or an error (GE_FORMAT, or GE_TOOBIG if it needs
 * more than `room` bytes of work). */
typedef int (*DocTransform)(const u8 *a, u16 an, u8 aflags,
                            const u8 *b, u16 bn, u8 bflags, DocXf *x);
```

- One side can become no operation, one, or several. That is why the result
  goes through `emit` and not into one buffer.
- `DOC_XF_REFUSE` is a positive value. A refusal is an answer, not a failure.
- The function uses no heap and no static data. Its stack follows the house rule
  (`docs/CODING.md`): arrays of at most 300 bytes, 1,000 for a function. Section
  5.3 has the whole chain. Its working memory is `x->work`, `x->room` bytes for both
  sides together. If that is not enough it returns `GE_TOOBIG`.
- On a refusal or an error `note` may already have been called. The caller
  discards those notes.

A second new member turns a full operation into its bare form:

```c
/* Full -> bare. Text: keeps the ranges of section 1.5.4. */
int (*bare)(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen);
```

### 1.4 Lists against lists

A batch is a list of operations, each made on the state the one before it left.
Transforming a list `A` (earlier) against a list `B` (later) is done with the
pairwise function alone. `src/doc/docxf.c` holds this once for all types:

```
lists(A, B):                      for each b of B, in order:
                                      (A, b_out) = list_one(A, b)
                                      append b_out to B'
                                  result: A, B'

list_one(A, b):                   bl = [b];  A' = []
                                  for each a of A, in order:
                                      if bl is empty:    al = [a]
                                      if bl is one:      (al, bl) = pair(a, bl[0])
                                      if bl is several:  (al, bl) = one_list(a, bl)
                                      append al to A'
                                  result: A', bl

one_list(a, L):                   al = [a];  L' = []
                                  for each x of L, in order:
                                      if al is empty:    xl = [x]
                                      if al is one:      (al, xl) = pair(al[0], x)
                                      if al is several:  (al, xl) = list_one(al, x)
                                      append xl to L'
                                  result: al, L'

pair(a, b):                       the type's function: what it emits for a, for b
```

The two walks start with one operation, `b` or `a`, and it may stay one,
become none or become several:

- While it is one, each step is a pair: the type's function is called directly.
  This is the base case.
- Once it is none, the rest of the list is copied as it is.
- Only when it has become several does the one walk call the other.

The calls of `list_one` in `lists` have depth 1, and each call of one walk
from the other adds 1. The depth is limited to 4. Deeper than that returns
`DOC_XF_REFUSE`. In the model of section 11 the depth never passed 2.

The lists live in one memory block each (section 5.2): records of a length
(2 bytes), flags (1 byte) and the operation.

An operation of a list can be about something that one before it in the same
list, or in the other one, has made. What the type's function asks its caller
(`kind_of`, for text) has to be answered for those things too, not only for
what the document has (1.5.3).

### 1.5 Rich text

#### 1.5.1 The operations as they exist

From `src/text/gustext.h`. An operation is a string of components that walks
the text from position 0.

| Component | Bare | Full adds | Acts on |
|---|---|---|---|
| `TXO_RETAIN n` | yes | nothing | skips n characters |
| `TXO_INSERT attr n bytes` | yes | nothing | a run without `\n`, or exactly one `\n` |
| `TXO_DELETE n` | yes | the deleted runs (`TXO_DELETE_F`) | n characters |
| `TXO_ATTR n mask value` | yes | the old bits (`TXO_ATTR_F`) | characters that are not paragraph marks |
| `TXO_PATTR n mask value` | yes | the old bits (`TXO_PATTR_F`) | the paragraph marks of the range |
| `TXO_PROP key value` | yes | the old value | one document property |
| `TXO_CMT id value` | yes | the old value | one comment or suggestion; the value holds its range |
| `TXO_ANCHOR id from to` | yes | the old range | the range of one comment |

The first five are the walk. The last three are keyed: they do not move the
position, and their positions are those of the text after the walk.

Rules of the model that the transform must keep: the last paragraph mark is
never deleted; an insertion stands before a position below the length; an
operation has at most `TX_OP_MAX` bytes.

Paragraph properties are the attribute word of the paragraph mark, tables are
paragraphs with tabs, footnotes and fields are attributed runs (DR-12). So
these five components cover every edit, and no pair below is special for them.

Limits are not seen by the transform: 1,000 comments, 64 properties, the
length of a text. Two additions can each be valid and together be too many. The
rule is that for records (section 1.7.3): a batch whose apply gives
`GE_TOOBIG` counts as refused, and a client that cannot apply a REMOTE for this
reason resyncs (3.6). Step 8 builds it.

#### 1.5.2 The walk: every pair

Both walks are gone through together, over the same old text. `a` is the
earlier. "Stays" means the component is written to the result unchanged, and
the other side writes a `RETAIN` of the same length where the text still
exists.

| a \ b | INSERT | DELETE | ATTR | PATTR | RETAIN |
|---|---|---|---|---|---|
| **INSERT** | Both stay. At the same position **the earlier one's text stands first** (left). The later one's follows it | a stays. b retains a's text: a deletion of b is cut in two around it | a stays. b retains a's text: the new text does not get b's attributes | as ATTR | a stays |
| **DELETE** | b stays. a is cut in two around b's text | The part both delete is deleted once: both drop it. The rest of each stays | a stays. b loses the part a deletes | as ATTR | a stays. b's retain shrinks |
| **ATTR** | b stays. a retains b's text | b stays. a loses the part b deletes | Where the ranges overlap and the masks share bits, **the later one wins those bits**: the earlier one's mask loses them there. A mask that becomes 0 turns into a retain. Other bits of both stay | Both stay: ATTR changes no mark and PATTR nothing else | a stays |
| **PATTR** | as ATTR | as ATTR | Both stay | as ATTR against ATTR. The eight bits of `TXP_STYLE` are won or lost as one: if both masks have any of them, the later wins all eight | a stays |
| **RETAIN** | b stays | b stays. a's retain shrinks | b stays | b stays | Both go on |

Notes.

- **The tie.** Two insertions at one position: the earlier in the server's
  order stands to the left. There is **one exception**: if only the later one
  joins an insertion suggested in front of it (`TXA_SUG_INS`, or `TXP_SUG_INS`
  on a paragraph mark), the later one stands to the left.
  The reason: the model lets the range of a suggested insertion grow over
  joining text that is put in exactly at its end, and over no other. So it
  matters whether something stands between. The counter-example: a suggested
  insertion has the range 2 to 5. At position 5 `a` inserts a plain `N` and `b`
  a joining `J`. With `a` always to the left, `a` and then `b'` puts `J` at 6,
  away from the end: the range stays 2 to 5. But `b` and then `a'` lets the
  range grow to 2 to 6 first, and `N`, put in at 5, is then inside it: 2 to 7.
  With the exception both give `J` at 5, `N` at 6 and the range 2 to 6. Neither
  operation names the suggestion, so 1.5.4 does not help. (The other cure,
  an ANCHOR for each letter typed in suggest mode, would cost every key and keep
  typed letters from being joined.)
- **Style bits** are always set all eight at once, so the rule bit by bit wins or
  loses a style as one. The code has no special case: with a mask that has only
  some of them, "as one" would not converge.
- **Delete against delete** is not a conflict and nobody is told.
- **Text typed into a range that someone deletes** survives. It stands where the
  deleted range was.
- **New text inside a range that someone formats** keeps the attributes its
  author gave it. The same holds for a new paragraph mark inside a range that
  someone restyles.
- **A paragraph mark deleted while someone sets its properties:** the deletion
  wins. The joined paragraph has the properties of the later mark, as the model
  says.
- **Length.** A result can be longer than its input, by a few bytes for each
  place where it is cut around the other one's insertion. If it does not fit
  `TX_OP_MAX`, or half of the work that there is, it is emitted as two or more
  operations. The cut is made between components, or inside a long insertion.
  Each further piece starts with a `RETAIN` to its first place in the text as
  the pieces before it left it, and has `DOC_JOIN`. The keyed components stand
  behind all of the walk, in the last pieces.

#### 1.5.3 The keyed components

| Pair (same key) | Result |
|---|---|
| PROP against PROP, same key | The later wins. The earlier one's component is dropped |
| CMT against CMT, same id | The later wins, with its range. The earlier one's component becomes an ANCHOR with the later one's range (see below) |
| CMT against ANCHOR, same id | The later one's range wins. If the CMT is the earlier it stays, with the later one's range written into its value |
| ANCHOR against ANCHOR, same id | The later wins. **The earlier is not dropped: it stays, with the later one's range** |
| Different keys, or a keyed component against the walk | Both stay. Positions are moved as below |

Positions in `a`'s keyed components are moved through the walk of `b'`, and
those of `b` through the walk of `a'`. The moving is done with the rule the
model uses for comment ranges (`tx_cmt_map` in `txcmt.c`), not with
`tx_op_map`: text inserted at the start of a range stays outside, text inserted
at its end stays outside unless it joins a suggested insertion, a position in a
deleted stretch goes to its start, and an empty range stays where it is. For
the joining rule the transform must know whether the comment is a suggested
insertion. It asks `kind_of`. The kind of a comment never changes after it is
made. If the comment is made by the other operation itself, its flags are in
that operation's CMT value. In lists, a comment can be made by an operation
further ahead in one of them: then neither the two operations at hand nor the
document say what it is. So `kind_of` has to answer for the comments of the
document and for those that either list makes (`tx_op_cmt_flags()` looks at one
operation). The random lists of `t_txxf.c` fail if it knows the document only.

What the table does not say:

- A CMT without a value takes the comment out. If the later one does, the earlier
  one's component is dropped. If the earlier one does and the later sets a value,
  the comment is there again, with the later one's value and range. If the
  earlier one does and the later sets only the range, the comment stays out and
  the ANCHOR is dropped.
- If one operation has several components about one comment or property, what
  they come to together counts, and one component is written.
- A reply has no range of its own. Nothing is added for it under 1.5.4.
- CMT against CMT: if the two texts differ, `note` is told `TX_LOST_CMT`, with
  the id (2 bytes, `gus_get16`) and the earlier one's text. Not for a suggestion,
  whose text nobody has written, and not if one of the two removes the comment.
  A CMT that only resolves a comment holds its text as well. The transform cannot
  tell that from a new text, so whoever shows the note should leave it out if
  the value is the text that the comment had before (the full form in the
  loser's journal has it).

#### 1.5.4 Ranges that deletions touch: a change to the bare form

A range that is moved by the model alone does not converge. One replica deletes
a stretch with a range end inside it and then meets an insertion at that place;
the other meets the insertion first. The end lands before the new text on one
and behind it on the other. The model of section 11 shows this in about 8 of 100
random pairs.

The full form already has the cure, for undo: "a full deletion that touches an
end of a comment's range is followed by a `TXO_ANCHOR_F` for it". The rule for
co-editing is:

1. **The bare form that goes on the wire keeps these components**, as
   `TXO_ANCHOR id from to`. `DocType.bare` must not strip them.
2. **Touching is inclusive.** A deletion of the positions `s` to `e - 1`
   touches a range if `s <= from <= e` or `s <= to <= e`. With "inside only"
   the model still fails in 5 of 100 pairs. The implementer must check
   `tx_cmts_mark` and `mark_ends` in `txcmt.c` against this and widen them if
   they are narrower. *Checked:* both are inclusive, with one exception that
   has to stay for a document that is not shared: when the last characters of a
   suggested insertion are taken back, its end is not recorded, so that typing
   and Backspace stay cheap and can be joined. `tx_doc_share(d, 1)` turns the
   exception off. It has to be called when a document is attached, before the
   first operation that goes to others.
3. **After a transform the rule must hold again.** If `b` sets the range of a
   comment (CMT or ANCHOR) and `a` does not name that comment, then `a'` gets
   an ANCHOR for it when a deletion of `a'` touches the range `b` set. The
   value is `b`'s range moved through the walk of `a'`. The same the other way
   round. This is why the earlier ANCHOR of a pair is kept and given the later
   one's range: dropping it loses the rule for the next pair. The model found
   this: without it two clients diverged in 11 of 100 sessions.

Where a range is set by both sides the value is the same on both sides after
the transform, so nothing depends on the order any more.

#### 1.5.5 Style numbers are local; the wire carries names

Operations hold style numbers, and the numbers of styles that are not built in
depend on the order in which a session met them (`gj.md`, "Words"). Two clients
can give one number to two names. The numbers are therefore not part of the
shared state:

- A batch on the wire is preceded by the names of the styles above `TXS_USER`
  that it uses, as the journal does with WORD entries.
- The receiver gives each name a number of its own (`tx_style_id(d, name, 1)`)
  and writes its numbers into the operation before it completes and applies it.
  The style number is the low byte of an attribute word and is below 96, so
  it fits the first byte of the varint and the rewrite does not change a
  length. Confirmed: `gus_vput` writes the low seven bits first, and bit 7 of a
  style number is never set. `tx_op_styles()` serves both directions.
- The transform copies masks and values and never reads a style number, so it
  can run on operations of either numbering. The server keeps its own.
- The checksum uses names (section 6.3).

### 1.6 Grid (Calc)

#### 1.6.1 The operations as they exist

From `src/calc/caop.c`. Every operation is made in full today: it carries what
was there before ("before") and what it makes ("after"), and its inverse is the
same bytes with `CO_REV` set.

| Kind | Says | Notes |
|---|---|---|
| `CO_CELLS` | sheet, formula code version, then cells: row, column, after, before | A cell is value, look and compiled formula code |
| `CO_SHIFT` | sheet, rows or columns, insert or delete, at, n | What is deleted, or pushed off the sheet, must be empty: `apply_shift` fails otherwise. It adjusts the formulas of the whole workbook itself |
| `CO_SHEET` | number, after and before: place and name | Place 255: the sheet is not there. A sheet that goes must be empty. Names are unique |
| `CO_NAME` | number, after and before: defined, text, range | |
| `CO_COLS` | sheet, then columns: after and before of width and look | |
| `CO_PERM` | sheet, first row, columns c0 to c1, n, n row numbers | A sort |
| `CO_PROP` | sheet or 255, key, after and before | Notes, rules, charts, hidden rows and print settings are properties with keys like `note1`, `cond2`, `chart7`, `hide3` |

One command of the user is often several operations in one undo step. Deleting
rows (`shift()` in `caedit.c`) is: CELLS that empty the rows; COLS for deleted
columns; CELLS that rewrite formulas which the shift could not bring back;
the SHIFT; then NAME and PROP operations that move names, print ranges,
charts, rules, notes and hidden rows. The operations after the SHIFT are
called **fix-ups** below.

#### 1.6.2 Changes to the operations that must come first

1. **A bare form.** `CO_BARE` (0x40) in the first byte: CELLS, SHEET, NAME,
   COLS and PROP then hold only "after", and looks are numbered without those
   of "before". `op_complete` reads the model and
   writes the full form, as it does for text. A bare operation never has
   `CO_REV`: what goes back is turned round when it is made bare.
   A replica where the cells had long contents can need more than
   `DOC_OP_MAX` bytes, or 40 looks, for the full form: `GE_TOOBIG`. Step 8 has to
   cut such a CELLS or COLS in two before it applies it (3.3). SHIFT and PERM hold nothing of
   the model and are their own bare form. Editors may go on building full
   operations; `DocType.bare` drops "before".
2. **`DOC_DERIVED`**, a new flag of `doc_apply()` (0x04) and of a journal entry
   (bit 4) and of an operation in a batch. Calc sets it on every fix-up. A
   fix-up loses every tie against an operation that is not one (below).
3. **Whole steps.** A new member `u8 whole_steps` of `DocType`, 1 for Calc and
   for record sets: a batch never ends inside an undo step. Text has 0.
   Not derived are the cells and names that `ca_move()` changes: moving cells
   says nothing else about where they were, and a helper that lost against the
   second of two moves would leave formulas that point to neither place.
4. **Formula code.** CELLS holds compiled code, which is "private to this
   version of the library". So: the HELLO of ICD-10 carries `fm_code_version()`
   and a client whose number differs from the server's opens Calc documents
   read-only. And the code must be the same bytes on all three targets; a unit
   test must prove that (step 6 of section 9). If it is not, the wire form of a
   cell carries the formula's text instead, and this document's cost figures
   for Calc no longer hold.

   Found (step 6): the code is the same bytes on the host, on DOS and on
   CMMC-68, whatever the size of an int, the order of bytes or the FPU
   (`t_code_bytes` in `tests/unit/t_calc_ops.c`) **within one edition**. The
   Lite edition has another version of the code, because it has fewer
   functions: the numbers of the second table of functions (`fmmore.c`) are
   places in that table. By the rule above a Lite client therefore opens every
   workbook of a Full server read-only. What differs, what it costs to change
   and what becomes unreadable then is in 1.6.4; the decision is the owner's
   (section 10, question 12).

#### 1.6.3 Every pair

`a` is the earlier, `b` the later. "Refuse" means the function returns
`DOC_XF_REFUSE`: the batch of `b` is not accepted (section 3.6). "Later wins"
means `a` loses that part and `b` stays; nothing else is needed, because the
later one's value is then the last written on every replica.

| Pair | Result |
|---|---|
| CELLS, CELLS | For a cell both write: later wins, `a` drops that cell; a fix-up loses against one that is not. Noted (section 4) unless both write the same. Other cells stay. Refuse if only one of the two cells belongs to an array formula, or they belong to arrays of different sizes, and neither is a fix-up: an array with a hole would be left |
| CELLS with a formula that is not compiled yet (`CE_SOURCE`) against SHIFT, SHEET, NAME, or a PERM that moves it | Refuse: what it refers to is not known. Editors compile first, so this is rare |
| CELLS, SHIFT on the cells' sheet | Rows or columns of the cells are moved as `ca_st_shift` moves them. Formula code in the operation is adjusted with `fm_code_adjust`, the very function `apply_shift` runs on the cells of a workbook. A cell in a deleted row or column, or pushed off the sheet, is dropped and noted. **The SHIFT gets a CELLS in front of it that empties those cells** on the replica that already has them. A cell that was itself an emptying needs none. The same CELLS writes each formula anew that the opposite shift would not bring back (a reference that dies), as it will be after that: otherwise the inverse of the SHIFT is not exact on that replica. Refuse if the SHIFT cuts an array formula that the CELLS writes (1.6.4) |
| CELLS on another sheet, SHIFT | Only the formula code is adjusted |
| CELLS, SHEET that deletes the cells' sheet | The cells are dropped and noted. The SHEET gets an emptying CELLS in front. Code on other sheets is adjusted with `FM_ADJ_DELSHEET`, and the SHEET gets a CELLS in front that writes those formulas, too: unlike a SHIFT, a SHEET does not change formulas itself |
| CELLS, SHEET otherwise | Both stay |
| CELLS, PERM, cell inside the sorted rows and columns | The cell's row becomes the row its old row went to. Its code stays as it is, as in `ca_st_permute`. Refuse if the cell is of an array formula, or if a reference would leave the sheet; the sort commands refuse both, too |
| CELLS, NAME or COLS or PROP | Both stay |
| SHIFT, SHIFT on one sheet | Refuse |
| SHIFT, SHIFT on two sheets | Both stay |
| SHIFT, SHEET: the same sheet goes | Refuse |
| SHIFT, NAME with a range on that sheet | The NAME's range is adjusted with `fm_range_adjust`; gone: the name becomes undefined. **The SHIFT gets that adjusted NAME behind it** if it differs, so the replica that had the old NAME gets the new one |
| SHIFT of columns, COLS on that sheet | Column numbers are moved. A column that is deleted is dropped; the SHIFT gets a COLS in front that resets it |
| SHIFT of rows, COLS | Both stay |
| SHIFT of rows on any sheet, PERM | Refuse (below) |
| SHIFT of columns on that sheet, PERM | If the shifted columns lie wholly in front of c0 to c1, the PERM's columns are moved. If they lie wholly behind: both stay. Otherwise refuse |
| SHIFT of columns on another sheet, PERM | Both stay |
| SHIFT, PROP of that sheet whose key holds addresses | Refuse. This holds for a fix-up PROP of another batch too. The fix-ups of a SHIFT are in its own batch and never meet it in a transform |
| SHIFT, PROP of another sheet that names cells by a sheet: its key holds addresses, is not that of a note or a chart, and the value has a `!` | Refuse, on whatever sheet the SHIFT is, a fix-up too. The value holds the name of a sheet and the transform knows only numbers, so it cannot tell whether that sheet is meant |
| SHIFT, other PROP | Both stay |
| SHEET, SHEET | Refuse |
| SHEET, PROP that names cells by a sheet (as above), on any sheet but one that goes | Refuse, a fix-up too. This holds for a new sheet as well: a bare SHEET has a place and a name, which does not say whether the sheet was there before |
| SHEET that deletes, COLS or PROP on that sheet | The other one is dropped; a PROP is noted. The SHEET gets an operation in front that resets the column or removes the property. Refuse for a PROP with the key "" (a line of the file that was not understood): there may be several, and none can be named |
| SHEET that deletes, NAME with a range on that sheet | The NAME is not dropped but says "not defined", and so does a NAME behind the SHEET. Dropped, it would leave the name as it was before on one replica, where it may have been on another sheet, and without its text, which formulas show |
| SHEET that deletes, PERM on that sheet | The PERM is dropped and noted. The SHEET stays as it is |
| NAME, NAME, same number | Later wins. A fix-up loses against one that is not |
| COLS, COLS | For a column both set: later wins. Not noted |
| PERM, PERM on one sheet, rows and columns overlapping | Refuse |
| PERM, PROP of that sheet whose key holds addresses | Refuse |
| PROP, PROP, same sheet and key | Later wins. A fix-up loses against one that is not. Noted if neither is a fix-up |
| Any other pair | Both stay |

Helpers, that is the operations a SHIFT or a SHEET gets in front or behind, are
`DOC_DERIVED`. One in front takes over the `DOC_JOIN` of its operation, which
then has `DOC_JOIN` itself.

Why a sort and rows in or out never go together, not even far apart or on two
sheets, as an earlier version of this table had it: relative references keep
their distance in a sort, but what a shift does to a reference depends on the row
that it points to. The smallest example: B8 has `=B4` (four rows up). One user sorts
rows 5 to 8 so that row 8 comes to row 5; the other inserts a row at 3. The
sort first: the formula is in B5 and points to B1, the shift makes that B6,
still pointing to B1. The shift first: the formula is in B9 and points to B5; the
sort takes it to B6, and it points to B2. With `=Two!B4` the same happens when the
row is inserted on the sheet Two. To let both through, the PERM would have to
carry the rows of all shifts it has met and adjust formulas by them: a
second adjustment in `ca_st_permute`. Columns do not have the problem.

"A key that holds addresses" is decided by one new function
`ca_prop_addressed(key)`. It is true for every key of a sheet except a list of
keys that are known to hold none; the list is in 1.6.4. An unknown key
counts as holding addresses.

Why fix-ups lose ties: a fix-up is the editor's old value moved to new rows.
If it won against a colleague's real change of the same name or property, that
change would be lost without a word.

Why refusals and not more transforms: a row or sheet change comes with
fix-ups computed from one replica's view, for properties whose values are
texts in six private formats. Moving those texts inside a transform would mean
a second copy of that code without a model. A refusal costs the loser one
command, which is taken back with a message (section 4).

#### 1.6.4 What the code says

Settled by reading and by the random pairs of `t_caxf.c` (step 7).

- **Array formulas.** Each cell of an array tells its place: the first has the
  size (`OP_MATRIX`), the others how far they are from it (`OP_PART`), and no
  adjustment touches these numbers. So an array that moves as a whole stays
  right, and so does one that is deleted as a whole. A SHIFT refuses a CELLS only if
  it would cut an array that the CELLS writes: at its first row or column,
  behind the last one it deletes, or where an insertion pushes cells off the
  sheet. That is the editor's own rule (`ca_array_cut`), decided from the cells of the
  operation alone. A PERM refuses a cell of an array inside the sorted range, as
  `ca_permute` does.
- **`ca_st_permute` does not change formula code.** It copies the bytes: the
  references keep their distances.
- **Property keys without addresses**: `header`, `footer`, `page`, `lines`,
  `protect`, `link`, `freeze`, `calc`, `history`. With addresses: `print`,
  `titles`, `filter`, and the numbered ones `chart`, `note`, `valid`, `cond`,
  `sift`, `group`, `cross`, `whatif`, `query`, `hide` and `fold`.
- **Formula code is the same bytes on all targets, within one edition**: 1.6.2,
  point 4.
- **One CELLS may write a cell twice.** The last time counts, and a helper must not
  bring back an earlier one. The random pairs found that.

What converges and is still not good:

- A formula, rule or tool that points to cells which a colleague moves (cut and
  paste) at the same moment points to the old place. A move is a CELLS with
  fix-ups; there is no operation that says "moved".
- A formula with a name that a colleague defines at the same moment stays
  `#NAME?` until it is entered again.
- Two users who define the same new name at the same moment get two numbers
  with one text. Formulas find the lower one. Step 8 can do better: 3.4.

The refusal for rules and tools that name cells of another sheet: without it the
replicas converge, but the rule looks at the old address, or at a sheet that is
not called so any more. It is refused more often than needed:

- A cross table, a what-if table and a query always write the sheet, even their
  own.
- Fix-ups count, since a fix-up knows only the change of its own step. So in a
  workbook with a rule on One that names Two, a row put into Two and a row put
  into a third sheet at the same moment are refused, which are let through
  otherwise.
- An undo that brings such a rule back is a PROP like any other. A colleague's
  new row on any sheet since makes it impossible (2.2).

Notes and charts
are left out: the cells of a chart are on its own sheet, and a `!` in a note or a
title is text.

**Formula code of the Lite edition (question 12).** What is now:

| Functions | Table | Number in Full | Number in Lite |
|---|---|---|---|
| The first 126 | `builtin[]` in `src/form/fmfunc.c`, no `#if` | 0 to 125 | the same |
| `IF` | `fm_if_def` | `FN_IF` | the same |
| ACOSH to SLOPE, 55 functions | `more[]` in `src/form/fmmore.c`, within `#ifdef GUS_FULL` | 126 to 180 | none |
| SUBTOTAL | `more[]`, outside of the `#ifdef` | 181 | **126** |
| SUMIFS to YEARFRAC, 8 functions | `more[]`, within `#ifdef GUS_FULL` | 182 to 189 | none |
| SPARK | `src/calc/cafunc.c`, which is in `FULLONLY` of `tools/mk/full.mk`; `ca_func_add()` | 190 | none |

- So one number differs, that of SUBTOTAL, because the number is
  `MORE_FIRST` plus the place in a table that is shorter in Lite. The other 64
  functions have no number in Lite: their name is compiled as `OP_BADFUNC`.
- `fm_code_version()` is a checksum of `CODE_VERSION` and all names in the
  tables: 50825 in Full, 35997 in Lite. Both are the same in 0.2.0-alpha1,
  0.2.0-alpha2 and now. Even with one number for SUBTOTAL the versions would
  differ.

What one version for both costs. Recommended: Lite keeps the whole rows of
`more[]`, and those it does not have give `#NAME?` in place of a call.

- On DOS 63 rows of 17 bytes, 1,071 bytes, in the overlay section of `fmmore`,
  nothing resident; and a row for SPARK in a file that Lite has. The names
  are needed in any case: a Lite replica that gets `OP_FUNC 127` from a colleague
  has to show and save `ADDRESS(...)`. The counts and flags are needed to
  compile such a formula as Full does.
- Small changes in `fmmore.c` (a function "not in this edition"), in
  `fmeval.c` (the error) and in the list of functions in the help, which must
  not offer them.
- The numbers and the checksum of Full stay as they are. Those of Lite become
  those of Full: 50825.
- Only `MORE_FIRST` 181 for Lite would cost nothing and is not enough: the code
  would still have functions that Lite can neither name nor save.
- It also repairs something: code of Lite with `OP_BADFUNC` for ADDRESS would stay
  `#NAME?` on a Full replica. With the rows it is `OP_FUNC 127` on both.

What becomes unreadable, if Lite changes from 35997 to 50825:

| What | After the change |
|---|---|
| A saved `.gc` of Lite 0.2.0 | Nothing is lost. `%code` is another, so its compiled groups are not used and the formulas are compiled from their text (`gc.md`; 61,000 to 140,000 cycles each on the CMMC-68), once, until the next save. The same happens today whenever Full opens a file of Lite, or Lite one of Full |
| The journal of Lite 0.2.0, work that was not saved when the program or the machine stopped | Lost for the document: each CELLS has the version, also one without a formula, and `apply` gives `GE_VERSION`. The replay stops at the first one. The workbook opens as it was saved, with what came before that entry, and the journal is kept aside under another name, with the message for that |
| A save of Lite 0.2.0 that was interrupted between its two stages (DR-18) | The same: the file as it was before that save |
| Earlier versions (History, only in Full) across entries that Lite 0.2.0 wrote | Cannot be shown. Full cannot show them today either |
| Undo | Not affected: it does not reach back past the opening of the document |
| Files and journals of Full 0.2.0, on the host and on CMMC-68 | Nothing changes |
| Texts, slides, record files and notes of both editions | Nothing changes: they hold no compiled formulas |

So what is lost is unsaved work of a workbook on DOS, if the program stopped
without saving under 0.2.0 and a later version is installed before the workbook
was opened again. The release notes of 0.2.0-alpha2 asked for the same care
("save and close all documents before upgrading"). If that is not good
enough, `apply` can take version 35997 and read number 126 as 181: a
walk through the code of each cell in `caop` and, in the journal, no other change.
A guess: 100 to 200 bytes of overlay code.

The change has to be made before the first release that shares workbooks: after
that the versions are on the wire.

### 1.7 Record set

#### 1.7.1 The operations as they exist

From `src/rec/rec_int.h` and `recop.c`. Small letters are bare.

| Kind | Says |
|---|---|
| `A id bytes` | Adds a record with this id |
| `D id [bytes]` | Deletes it. The full form has what it deletes |
| `B id bytes` | Adds many records with the ids from `id` up, one line each |
| `C id bytes` | Deletes those again. Only the inverse of `B` makes it. In the bare form only the number of lines counts; completing it puts in what the records hold now, which a colleague may have changed since. Otherwise taking back a `C` (3.6) would bring back old values |
| `s id field new`, `S id field old new` | Sets one column of a record |
| `p key new`, `P key old new` | Sets a header line |
| `f i new`, `F i old new` | Sets the definition of field i. Old empty: the field is added at the end. New empty: the last field is removed, which only the inverse of an addition does |

All of them are keyed. None holds a position. The wire form of `S`, `P`, `F`
is the small letter; of `D` it is the id alone.

#### 1.7.2 Every pair

| Pair | Result |
|---|---|
| A or B, A or B with an id in common | Refuse. New ids come from grants (section 1.8), so this happens only when two users both take back that they deleted the same record: each undo is an `A` with the old id |
| D, D same id | Both become nothing. Not noted |
| D or C, S of a record it deletes | The S is dropped, in either order: delete beats update. Noted with the lost value |
| S, S same id and field | Later wins. Noted unless both set the same |
| C, D of a record in C's range | In either order the D is dropped. The C leaves that record out: it becomes a C for the records before it and a C for those behind it, in one undo step, or only one of them, or nothing |
| C, C with records in common | Each leaves out the records of the other, in the same way |
| F, F | Refuse |
| F that removes the last field, S of that field | Refuse |
| P, P same key | Later wins. Noted unless both set the same |
| Any other pair | Both stay |

Three rows were corrected in step 4; without the first two, `t_recxf.c`
fails:

- "C the earlier: the D is dropped" said nothing about the C, and does not
  converge if the C stays. Smallest example: records 1 and 2; a = `C 1` of both,
  b = `D 1`. The replica that has done b cannot apply a: record 1 is not there.
- C against C was not in the table, so that both would have stayed. Smallest
  example: one record, both sides `C 1`.

- "D the earlier" was refused, since a `C` could not leave a record out. With
  the same division of the C that pair converges, too. So the undo of an
  import is not refused because a colleague has deleted one of its records a
  moment before.

#### 1.7.3 What the transform cannot see

- **Limits.** Two changes can fit one by one and not together: a record over
  7,800 bytes, 8,000 records, the header. Every replica gets the same
  `GE_TOOBIG` from the second one. The server has to treat an operation of a
  batch that it cannot apply as a refusal of the batch, and a client that
  cannot apply a REMOTE for this reason has to resync (3.6).
- **Two header lines with the same key.** No operation makes them, but a file
  edited by hand can have them. An operation changes the first one. Example:
  `%note x` twice; a removes `note`, b sets it to `y`. After b and a' there is
  `y` and the second `x`, after a and b' only `y`. No transform can repair
  that. A file has to have one line for each key before it is attached (3.5).

#### 1.7.4 What `note` is told

| `what` (`gusrec.h`) | When | Key | Value |
|---|---|---|---|
| `REC_LOST_FIELD` | S against a later S of the same field | Id and number of the field, two varints | What the loser had set, as stored |
| `REC_LOST_RECORD` | S against a deletion | The same | The same |
| `REC_LOST_PROP` | P against a later P of the same key | The key | The same |

The note has the id of a deleted record and not its name. The loser's own
replica still has the record until the deletion is applied to it, so a client
has to look up what to call it ("The card Ada Lovelace") before that.

### 1.8 Identifiers: no two replicas may make the same one

Several operations name a new thing by a number the editor picks: a record id
(`s->next`), a comment id (`tx_cmt_new_id`), a sheet number, a name number, and
the number in a property key such as `note4`. Two clients pick the same number
at the same time as a matter of course: both take the next one. A transform
cannot repair that by renumbering, because the loser's replica, its later
operations and fields that hold ids would all have to follow.

The rule: **the transform never renumbers. While a document is attached to a
server, new identifiers are taken from a grant.**

- The server hands a client ranges of unused numbers for a document, by kind:
  record ids (1,024 at a time), comment ids (32), name numbers (4), numbered
  property keys (8 for each key prefix in use), sheet numbers (1, on request).
- A client asks for more when half of a grant is used. It may use what it holds
  while it is detached.
- The server remembers the unused grant of each login for each document and
  hands the same one out at the next OPEN, so numbers are not lost with every
  session. Comment ids are 16 bits; this matters there.
- A bulk addition (`B`) needs ids in one piece: the client asks for that many.
- With no number left, the command that needs one fails with a message
  ("No more new records can be added until this copy has been connected").
- The allocation functions named above take a number from the grant when the
  document has one, and do what they do today otherwise.
- Calc: `ca_grant()` and what is with it in `ca_int.h`. Each number is given out
  once, also when the command is cancelled or taken back; the numbers of
  properties must be free on all sheets.
- Text (built): `tx_cmt_grant_only()`, `tx_cmt_grant()` and `tx_cmt_grant_left()`. With no
  number left a comment or suggestion fails with `GE_NOIDS`. The number of a void
  suggestion is not used again while the document is shared: somebody may be
  changing it.
- Record sets (built): `rec_grant_only()`, `rec_grant()` and `rec_grant_left()`
  in `gusrec.h`; up to four ranges; `GE_NOIDS` when they are used up. One import
  (`RecBulk`) takes all its ids from the largest range and never from two,
  since Cal and Plan count on ids without gaps. Whoever hands a range in again after a
  restart leaves out what the journal shows as used, also by records that
  were deleted since.
- The message that carries grants belongs to ICD-10. Packets carry grants from
  the keeper to the other machine (section 8).

---

## 2. How the transform goes together with what exists

### 2.1 The journal

Each replica journals what it applies, in the order it applies it, in full
form, as today. Operations of others are journaled as they were applied here,
that is, after the transform, with their author. The journal format gets
version 4 (`docs/formats/gj.md`, built in step 8). It is written only for a document
that is or was attached; every other journal stays version 3:

| Addition | Form |
|---|---|
| Entry flag bit 4, DERIVED | The operation is a fix-up |
| Entry flag bit 5, REMOTE | The operation came from the server |
| Kind 8, SERVER | Payload: a byte, then varints. `1 rev`: the operations that follow, up to the next SERVER entry, are the server's revision `rev`. `2 seq rev`: the server gave the batch with this sequence number this revision. `3 seq`: the own operations since the last `3` or `2` were sent as this batch. `4 rev`: a clean point: the state here is exactly the server's revision `rev`. `5`: detached from here on. `6 rev`: the operations that follow take back what came after the clean point of revision `rev` (3.6). `7 client seq rev`, in the server's journal only and behind the operations of a revision: it is complete, and was this batch of this client |

The flags of `doc_apply()` are not those of the journal: in memory
`DOC_DERIVED` is 0x04, while on disk 0x04 is REDO and DERIVED is 0x10.
`doc_apply()` translates it, as it does with the others.

The local revision (`doc_revision()`, operations applied ever) stays what it
is. The server's revision is kept beside it.

A **clean point** is a moment at which the client has nothing unacknowledged.
It is written with the acknowledgement that empties the list, when the buffer
is empty too. The client remembers the journal offset of the last one. A REMOTE that
comes while nothing is unacknowledged is one, too, without an entry: a reader of
the journal sees it from the entries before.

### 2.2 Undo and redo

Standalone, undo reads the journal back and applies inverses (`gj.md`, "Undo").
That is only right while nobody else's operation lies between. Under
co-editing undo is kept in memory instead, for an attached document only:

- **The undo list** is one memory block of entries in the order they happened:
  `U`, the bare operation that takes back one of my operations, made with
  `DocType.invert` and `DocType.bare` when my operation was applied; and `R`,
  an operation of someone else as it was applied here. Entries of one undo
  step carry the JOIN flag as in the journal.
- **A remote operation** is appended as `R`. That is all that happens when it
  arrives: no transform on arrival.
- **Undo** takes the last `U` step. It carries it over every `R` above it, one
  after the other, with the ordinary transform: the `U` is the earlier side,
  the `R` the later, so that **the colleague's change wins every tie and is
  never removed**. The `R` entries are replaced by what the transform gives for
  them: they now stand as if my operation had never been made, which is what
  the `U` entries below them need. The `U` that arrives at the top is applied
  through `doc_apply()` like any local operation, flagged UNDO in the journal,
  and sent to the server like any other. Because it is an ordinary operation,
  convergence does not depend on undo at all.
- An undo that comes out empty (the colleague's change has overwritten all of
  mine) does nothing and says "Nothing of this change is left to take back".
  An undo for which the transform returns `DOC_XF_REFUSE` cannot be done; the
  step is dropped with "This can no longer be taken back". The steps below it
  would have to be carried over it, which is what was refused, so the whole list
  goes with it.
- **Redo** is a second list of the same kind: an undo puts the inverse of what
  it applied there, a remote operation is appended to it as `R` while it is not
  empty, a new operation of mine empties it.
- **The bound.** The list has 8 KB on DOS and 32 KB elsewhere. When it is full
  the oldest entries go. So under co-editing undo reaches less far back than
  standalone, and less far the busier the colleagues are. The Undo command
  says "Nothing more to take back" as it does today.
- When the transform drops the first operation of a `U` step, the first one
  that is left is applied without JOIN; else it would attach to the step
  before it.
- A resync (section 3.6) and a merge after detached work (section 8) empty
  both lists.
- **An operation with NOUNDO** of the user himself stands in the list as one of
  somebody else: undo goes past it and leaves it alone.
- **An editor that takes back what it has begun** (`doc_cancel()`) takes the step
  out of the buffer and out of the undo list if it was not sent yet, so nobody hears
  of it, and it cannot be done again.
- **Void suggestions.** A suggestion whose text is all gone stays in the model,
  void, and an undo brings it back by text and an ANCHOR. A file does not keep
  void suggestions, so a replica that was loaded from a snapshot does not know
  it. Therefore an undo or redo that sets the range of a void suggestion sends it
  whole, as a CMT with its value, in place of the ANCHOR. That alone is not enough
  (found by the fuzzer, seed `write 200844 2 213`): a claim on a suggestion can be
  on its way while somebody deletes its text, and then an ordinary ANCHOR revives
  it, without an undo. So the server does the same with every batch before it
  passes it on. An ANCHOR for a suggestion that the server itself does not know,
  because it was started from a file, is refused.
- **Ends of paragraphs.** The fuzzer also found (`write 803869187 3 290`) that the end
  of a paragraph can be left suggested with no suggestion around it, when one
  user settles a suggestion while another one goes on with it. `.gw` lost that
  mark. The flags `xi` and `xd` of a paragraph line now keep it (`docs/formats/gw.md`).
- The argument that the list stays exact: carrying `U` over `R` is one TP1
  square. Its two paths are "my operation undone, then R as transformed" and
  "R, then my undo as transformed". The second is what the document did. So
  the entries left in the list describe the document as it is.

A document that is not attached keeps the journal's undo unchanged.

### 2.3 Comment anchors (SY-7)

The model moves ranges when it applies an operation, as today. The transform
adds sections 1.5.3 and 1.5.4. Nothing else changes: a comment whose text is
all deleted stays, empty, at that place, on every replica alike.

Notes of Calc cells are properties and follow section 1.6.

### 2.4 History, authorship, named versions

- **History and authorship on a client** read its own journal, which has every
  operation with its author. `tx_blame_op` is fed operations "as applied" with
  who made them; remote entries are exactly that. Nothing changes.
- **The server's journal is the history of record.** A client's journal is a
  cache of it: it may have been thinned, and after a merge of detached work it
  holds the colleagues' changes of that time as one entry by "others"
  (section 8.3).
- **Thinning** joins neighbouring operations of one author (`DocType.join`).
  It does not join an own operation with one of somebody else, nor across a
  SERVER entry, and the journal of a document that is being served is not thinned:
  the server reads old batches from it.
- **A named version** under co-editing is a revision of the server with a
  label. The client sends the wish; the server writes the NAME entry at the
  revision it has then and tells all clients, which write the same NAME into
  their journals at that revision. The message belongs to ICD-10.
- **Restoring a version** is `doc_restore()`: a run of ordinary operations made
  by `DocMorph`. They are transformed and sent like any others. What colleagues
  change while the restore is on its way survives by the ordinary rules.
- **Saving** an attached document writes the local copy. It means nothing to
  the server.

---

## 3. The client: one batch in flight

### 3.1 Is compose needed?

No general compose of two operations is built. The code has none today
(`tx_op_join` joins typing only), and the three places that seem to need one
are served otherwise:

| Place | What is done instead |
|---|---|
| The buffer while a batch is in flight | A list of operations. The last one grows through `DocType.join` while typing goes on. The transform goes through the list |
| Detached work on a text | One operation for all of it is made from a map of what changed and the document itself (section 8.2) |
| Detached work on a grid or record set | The own operations are taken back, the colleagues' applied, and the own ones applied again, transformed only against the few operations that change structure (section 8.4) |

The specification says the client "composes further edits meanwhile". This is
a deliberate deviation with the same effect on the wire. It goes into
`docs/phase0/decisions.md` as a record with step 1.

### 3.2 State of one attached document

`src/doc/doclink.h`, a struct `DocLink` that the document owns (built; the code is in
`doclink.c`, and what no key needs in `docsync.c`; the server is `docserv.c`):

| Member | Meaning |
|---|---|
| `state` | `SYNCED`, `WAITING`, `DETACHED`, `RESYNC`, or `LOST`: the document has to be fetched anew |
| `srv_rev` | The server's revision that this replica has applied |
| `seq` | Sequence number of the last batch sent |
| `own` | Two lists (`DocOps` of `src/doc/docxf.h`), a memory block each: the operations in flight, and the buffer. Each operation as length, flags, bare operation |
| `last_full` | The full form of the last operation of the buffer, while it can still be joined to |
| `clean_off`, `clean_rev` | The last clean point: journal offset and the server's revision |
| `rest_off` | Not 0: from here on the journal has own operations that are not in `own` |
| `merge` | What a merge (8.3) needs, while there is one |
| `work` | 1 KB for the transform, which stays |
| `undo`, `redo` | The lists of section 2.2 |
| `sent_at` | `os_ticks()` of the last send |

Limits: the two lists of `own` have together at most 4 KB on DOS and 16 KB
elsewhere, and at most 64 operations. An operation that does not fit is in the journal
only, like all that follow (`rest_off`). When what is in memory has been acknowledged the
next part is read from there. A batch of somebody else that comes before that cannot be
carried over what is not in memory: then the client merges (8.3). This keeps the blocks
bounded whatever the link does.

### 3.3 Events

**Attach.** Before the first operation that goes to others, and before a replica
applies the first one from others:

1. Text: call `tx_doc_share(d, 1)`. From then on a full operation names every
   range that its deletions touch, and only then is its bare form fit for the
   wire (1.5.4). The same after each load of the model while attached, such as
   a reload from the snapshot: the flag is not in the file. Operations that were
   journaled before that do not go to others as they are; work done before the
   document was shared goes as the snapshot.
2. Calc: the workbook must be made, or `ca_func_add()` called, before anything
   calls `fm_code_version()` for the HELLO of ICD-10. It adds SPARK, and the
   version is worked out once, at the first call (1.6.2, point 4; question 12).
3. Text: give `DocXf` a `kind_of` that looks in the document first, then in both
   lists with `tx_op_cmt_flags()` (1.4, 1.5.3): a comment can be made by an
   operation of a list that this replica has not applied yet.

**A local operation was applied** (a listener, origin LOCAL, UNDO or REDO; the
operation comes in full form).

1. If the buffer is not empty, `last_full` is set and the type has `join`: try
   to join. Fix-ups are not joined. If that works, replace the last buffer operation by the bare form
   of the joined one and stop.
2. Otherwise append its bare form, with its JOIN and DERIVED flags. Keep the
   full form as `last_full`.
3. Unless it is an undo or redo, append its inverse to the undo list as `U`
   and empty the redo list.
4. If `state` is `SYNCED` and 100 ms have passed since `sent_at`, send. This is done
   from the tick (`doc_link_tick()`), never in the key itself.

**Send** (from 4, from the tick, and after an acknowledgement; only when
nothing is in flight and the buffer is not empty).

1. Everything in the buffer goes in flight. If the type has `whole_steps` and
   the last undo step is still open (the next operation could join it), the step
   is closed. (It would have stayed behind; but nothing of an editor is open when
   the tick comes, and a step that waits for the next key could wait for ever.)
2. Add 1 to `seq`. Write SERVER `3 seq` to the journal. Send OP with
   `srv_rev`, `seq`, the style names the operations use, and the operations
   with their flags.
3. `last_full` is cleared. `state` is `WAITING`.

**ACK(seq, rev) arrives.** `srv_rev = rev`. Drop the operations in flight.
Write SERVER `2 seq rev`, and `4 rev` if the buffer is empty. `state` is
`SYNCED`. Send if there is something to send.

**REMOTE(rev, author, operations, notes) arrives.** Write SERVER `1 rev`. For
each operation `x`, in order:

1. `x` is the earlier side. Transform it against the operations in flight,
   then against the buffer, with `lists()`. Both are replaced by what they
   become. `last_full` is cleared: a transformed operation is not joined to.
2. If the transform refuses: the own batch is lost. Go to resync (3.6).
3. Give `x` the local style numbers. Apply what `x` has become with
   `doc_apply()`, origin `DOC_FROM_REMOTE`, flag `DOC_NOUNDO`: it is completed
   against this model and journaled with the author and the REMOTE flag. The
   listeners move cursors and selections as they do for any operation. A note
   about a deleted record has only its id, so look up its name before this
   (1.7.4). If `x` does not fit (`GE_TOOBIG`, 1.7.3), resync (3.6).
   Not so if it is `complete()` that says `GE_TOOBIG` of a bare CELLS or COLS of
   Calc: then only its full form is too long, because here the cells hold more
   than they did where it was made (1.6.2, point 1). Cut it in two between
   two cells, complete and apply the halves one after the other, the second
   with `DOC_JOIN`, and cut again if needed. The operation as it is counts for the
   lists and the wire.
4. Append it to the undo list as `R`, and to the redo list if that is not
   empty. An empty list takes none: it always begins with an own step.

Then `srv_rev = rev`. Show the notes (section 4).

**NAK(seq, reason) arrives.** Resync (3.6) and tell the user why.

**STALE arrives** (3.4, point 2). To an OP on a live line: send the batch once more.
It has been carried over everything that came meanwhile, so it is no longer behind.
To a CATCHUP with a limit: merge (8.3), which asks without one. If the server's journal does
not go back that far either (reason `GE_NOTFOUND`): the client's version is written beside
the document as `NAME-1`, if it holds anything of his own, and the document is to be
fetched anew.

**CHECK(rev, sum) arrives** (SY-15). The client compares if it has just this
revision and nothing unacknowledged; else it lets it pass, and the next one will
do. If the sums differ: `LOST`, and the snapshot is loaded into a new document.

**The link is lost.** `state` is `DETACHED`. Write SERVER `5`. `own` stays as
it is and grows up to its limit; the rest is only journaled. **It is there again:** ask for
the batches since `srv_rev`, at most 256 (`DOC_NEAR`). If they are few, for what is in `own`,
they are taken one by one as in any second of work. Otherwise section 8.3.

### 3.4 The server

For OP(base, seq, operations) from client `c` on a document at revision `n`:

1. If `seq` is not above the last one accepted from `c`: answer with the ACK it
   got then. (A batch resent after a break.)
2. If `n - base` is above 256 batches: answer STALE, to an OP. A CATCHUP says itself how many
   it wants to have at most; without a limit it gets all that the journal has. The client merges as
   after detached work (section 8.3). This bounds the server's work for one
   batch.
3. The batch is the later side. Transform it with `lists()` against each batch
   from `base + 1` to `n`, in order. Nobody at the server needs what the earlier side
   becomes, so this is `doc_xf_over()` in `docxf.c`, which gives the same for the later
   side and makes nothing of the other (`DocXf.only_b`). Long operations go through
   `lists()` itself: what would be too big for the client is refused here, too. The server keeps the bare operations of
   the last batches in memory (16 KB for a document) and reads older ones from
   its journal through `DocType.bare`. What it keeps and sends on is the bare
   form of what it has applied, not of what it was sent: the two differ where an
   operation was cut in two or a suggestion is told whole.
4. If the transform refuses, or an operation is not allowed by the author's
   role (SY-13), or an operation fails to apply: answer NAK. Nothing was
   changed: operations are applied only after all of them were transformed and
   checked (`tx_op_validate` and the like), and if one fails to apply all the
   same, those before it are taken back with their inverses. `GE_TOOBIG`
   (1.7.3) is such a failure: the whole batch counts as refused. But a bare
   CELLS or COLS whose full form is too long is cut in two, as in 3.3.
   Calc: a NAME whose text another number already has, or a sheet with the name of
   another one, is refused (`GE_EXISTS`). Two users have defined the same new name at
   the same moment, each with a number of a grant, which the transform cannot see
   (1.6.4). Only the server looks.
5. Apply each operation (completed against the server's model), journal the
   batch as revision `n + 1` with author and time.
6. ACK to `c`; REMOTE to every other client of the document, with the
   operations as transformed and the notes that concern that client.

A batch that fails half way, and is taken back, leaves entries in the server's journal
between a SERVER `1` and a `6`; only what a `7` ends is a revision.

**The server's own restart.** `doc_srv_open()` reads from its journal which client sent
which batch, so a batch that comes once more after that is known. Two things are required of
`gusd`: the journal of a document that it serves is never made smaller, and it is forced to
disk before an ACK goes out. If the server loses a revision that a client has, that client is
ahead of it and nothing here repairs that.

### 3.5 A client that starts again with operations unacknowledged

After a crash, or when GUS is closed while detached, `own` is gone but the journal has
everything. The document opens as any document does, and the model is as it was. An
incomplete revision or merge at the end of the journal is cut off first (`gj.md`).

`doc_link_resume()` then finds the last clean point and the last revision, and sets
`rest_off` to the first own operation after that point. Nothing more is worked out. When the
line is there the client always goes through the merge of 8.3, if it has anything of its own:
that reads the operations from the journal in any case, and a second way to rebuild `own`
would only be one more that can be wrong. Without own work it is an ordinary CATCHUP.

**What was in flight.** The JOINED of the server has the number of the last batch that it took
from this client, and the revisions of his that the client has not seen come marked as his.
With the SENT entry the journal says which operations these are; they are left out of `O`.

**A SENT entry that is lost** (the batch went out, the power failed before the journal was on
disk): the server has a batch of which the journal does not know how much it held. If nothing
was done after the new start, all that is there was in it. Otherwise nobody can tell, and his
version is kept as a copy, as if the merge were impossible (8.3, "What cannot be merged"). To
force each batch to disk before it is sent would cost 100 ms on the 68010 each time. It is
done only where a part of the buffer is sent.

**Grants** (1.8). One that is handed in again after a restart leaves out the identifiers that
were used: after the grant call `doc_link_granted()`, which reads the own operations in the
journal, so records deleted since count, too. What a shortened history no longer has is not
found. After that a new grant is due.

When a record set is attached for the first time, header lines with a key that
an earlier line has are taken out, as an ordinary change before the first
revision; the first line of each key stays, the one that is read and changed
(1.7.3).

### 3.6 Resync: taking back what was refused

Used for a NAK, for a refusal found while transforming a REMOTE, and never for
a failed CHECK (that is a reload of the snapshot, as the specification says).

1. `state` is `RESYNC`. Keys are not held back: the taking back is done in one go,
   with a box that shows the progress when it takes long, and what the user
   types from then on is a new buffer that is sent when the catch-up is there.
2. Apply the inverses of the journal entries after `clean_off`, last first,
   through `DocType.invert` and `apply`, journaled with NOUNDO. These inverses
   are exact: each entry is the full form that this replica completed. The
   model is now the server's revision `clean_rev`.
3. Empty `own`, the undo list and the redo list. `srv_rev = clean_rev`. Write
   SERVER `4`: another refusal before the catch-up is over starts from here.
4. Ask for the batches after `clean_rev` and apply them as any REMOTE.
5. `state` is `SYNCED`. Tell the user what was taken back (section 4): only now,
   when he sees what stands there instead.

If step 2 cannot read the journal that far (it was made smaller): reload the
snapshot from the server.

What is lost is the refused batch and whatever the user did after it, at most
a second or two of work on a link in good order. An option that avoids the
question to the server (keeping the server's batches since the clean point in
4 KB) is left for later.

---

## 4. Where the transform alone gives a poor result

The transform calls `note()` for every change that lost. A client whose change was
not acknowledged yet finds the loss by itself when it transforms the REMOTE. If
the change was acknowledged before, only the server sees it, and sends the
note with the REMOTE that carries the winning batch. So nobody is told twice. In a
catch-up there are none. The client shows a line and keeps the note in a list for the
document ("Conflicts", at most 32, oldest go), each with the lost value so that it can
be put back by hand. Built: the line (`app_told()` in `src/app/appshare.c`, the words in
`src/res/desk.grc`) and the list (`doc_link_note()`). Not built: the window that shows
the list, the server's conflict log, and the line for an open cell.

| Case | Rule | What the loser is told |
|---|---|---|
| Two users write one Calc cell | The later in the server's order wins | "B7: NAME's entry replaced yours (was: 1,250)" |
| A user types into a cell's edit line while another writes the cell | Nothing is lost yet: the edit line is not an operation. The cell shows the colleague's value behind the line | In the status line while the line is open: "NAME has changed this cell. Enter replaces it" |
| One deletes a row or column, another writes into it | The deletion wins. The written cells are dropped | "Row 7 was deleted by NAME. Your entry in B7 was not kept (was: 1,250)" |
| One deletes a sheet, another changes it | The deletion wins | "Sheet Costs was deleted by NAME. 3 of your changes were not kept" |
| Two row, column, sheet or sort commands on one sheet at the same moment; a sort on any sheet and rows in or out on any; a rule, a cross table, what-if table or query that names cells of another sheet, and rows, columns or a sheet changed anywhere; parts of one array formula changed in two ways; a note, rule, chart or hidden-row change on a sheet whose rows or columns change at the same moment | The later is refused and taken back (section 3.6) | "NAME changed the rows of this sheet at the same moment. Your last 2 changes were taken back. Please make them again" |
| One deletes a record, another changes it | Delete beats update (specification) | "The card Ada Lovelace was deleted by NAME. Your change of Phone was not kept (was: 555 0100)" |
| Two change one field of one record | The later wins | "Phone of Ada Lovelace: NAME's entry replaced yours (was: 555 0100)" |
| Two change the fields of a record set at the same moment | The later is refused | "NAME changed the fields at the same moment. Your change was taken back" |
| Two set one document property, one name, one sheet property | The later wins | "Print range: NAME's setting replaced yours" |
| Two write the text of one comment | The later wins, with its range | "Your text of a comment was replaced by NAME's (was: see page 4)" |
| Two set one column's width | The later wins | Nothing |
| Two format the same text differently | The later wins, bit by bit | Nothing |
| One deletes text another types into | The typed text stays, at the place of the deletion | Nothing |
| Both delete the same text | It is deleted once | Nothing |
| One deletes text with a comment on it | The comment stays, empty, at that place (as today) | Nothing |
| One adds a table column (a tab in every row) while another adds a row | The new row is one cell short. The model allows rows of unequal length | Nothing. Open question 7 |
| A sort while another edits a cell in the sorted rows | The cell's new value goes with its row to where the sort put it. The row is not sorted again | Nothing |
| My undo after a colleague changed the same thing | The colleague's change stays (section 2.2) | "Nothing of this change is left to take back", if so |

The undo of a deletion that beat an update brings back what the deleter saw:
the record or row without the colleague's lost change. The colleague has the
lost value in the conflict list.

All these texts are in `src/res/desk.grc`. They follow the owner's answer in section
10: in capitals what happened to the user ("B7 WAS OVERWRITTEN by NAME (yours was:
1,250)"), bold and in the colours of an error, until a key, but for 2 seconds at
least. When one batch has overwritten several things, the line says how many, and
each is among the messages of the home window.

---

## 5. Memory and speed

### 5.1 Speed

Measured on 2027-01-02 with `tests/bench/b_xf.c` after the server's side was made
faster, on the simulated CMMC-68 (68010, 8 MHz, NetBSD): clients and a server in one
process, documents of 2,400 characters, 200 cells or 50 records, 100 changes of each
kind. The middle one of three runs, which differ by less than 10 of 100. The server's
figures include a copy of each message for each client (11,500 to 13,200 cycles for a
small one), but no line and no protocol.

These are the means in thousands of cycles; 8 are a millisecond. In brackets what it was
before (commit 0e46287), where it is another figure now.

| Two changes at one moment: mine against theirs | My change, alone | Attached | Sending it | Server: nothing unseen | Server: theirs unseen | Client: theirs, mine under way | My ACK |
|---|---:|---:|---:|---:|---:|---:|---:|
| Typed letter, typed letter | 37 | 73 | 84 | 98 (232) | 148 (355) | 194 | 15 (21) |
| Typed letter, paragraph of 600 characters | 37 | 77 | 79 | | 160 (411) | 1,006 (1,088) | 13 (19) |
| Paragraph, typed letter | 415 (502) | 437 (530) | 121 | 608 (1,179) | 646 (1,284) | 222 | 12 (20) |
| Cell, cell | 63 | 90 | 24 | 130 (160) | 149 (261) | 174 | 15 (22) |
| Formula, row put in above it | | 136 | 22 | | 209 (318) | 1,972 | 16 (23) |
| Row put in, cell | 1,923 | 1,938 | 23 | 1,869 | 960 (1,069) | 183 | 15 (20) |
| Field of a record, field | 144 | 108 | 23 | 165 (208) | 182 (290) | 167 | 15 (23) |

With nothing of one's own under way a letter of somebody else costs 92, a paragraph
838 (931), a cell 87, a row 898, a field 79.

A row put in costs the server 1,869 in one pair and 960 in the other because the
benchmark leaves one more formula in the workbook with each turn of the first
pair: 90 on average, and 40 in the second. It is about 20,000 cycles for each formula of the
workbook, with or without co-editing.

| The server, one batch, when all change something at the same moment | 2 clients | 3 | 5 | Worst |
|---|---:|---:|---:|---:|
| Typed letter | 124 (297) | 167 (398) | 261 (634) | 922 (2,024) |
| Cell | 138 (204) | 171 (298) | 228 (502) | 863 (1,473) |
| Field | 174 (250) | 189 (313) | 246 (472) | 939 (1,798) |

| Others | Thousands of cycles |
|---|---:|
| Coming back after 100 batches of a letter: the server, from its memory | 4,164 (10,679) |
| The same, from the journal | 11,012 (17,135) |
| The client, which takes them over one change of his own | 18,974 (20,105) |
| Undo of a letter, nothing above it | 143 |
| 10 operations of others above it | 926 |
| 50 operations of others above it | 3,794 |

**Where it went, and where it goes now.** Thousands of cycles for one batch at the server,
counted around each function by a private copy of the simulator, before / now. (A
counted run differs from the ones above by a few of 100.) No batch ever waited for a
sync, and the checksum is worked out only for a CHECK.

| | Letter | Letter, one unseen | Paragraph | Cell | Field |
|---|---:|---:|---:|---:|---:|
| Copies of the messages (benchmark) | 26.5 / 24.6 | 24.9 / 22.5 | 30.7 / 27.5 | 22.3 / 22.2 | 27.6 / 26.5 |
| Journal: file | 7.9 / 9.0 | 9.3 / 7.3 | 140 / 148 | 6.4 / 16.1 | 14.3 / 9.7 |
| Journal: making entries, CRC | 23.0 / 15.0 | 22.6 / 13.7 | 129 / 83.3 | 25.6 / 15.9 | 24.8 / 14.8 |
| Authors | 10.3 / 0 | 9.4 / 0 | 9.0 / 0 | 6.7 / 0 | 7.1 / 0 |
| Transform |  | 99.9 / 38.1 |  |  |  |
| Past batch fetched |  | 12.8 / 0 |  |  |  |
| Names of styles | 83.0 / 5.4 | 79.9 / 11.9 | 156 / 8.8 | 1.0 / 0.4 | 1.0 / 0.3 |
| Change applied to the model | 14.5 / 14.4 | 20.8 / 20.4 | 152 / 154 | 23.7 / 24.0 | 62.0 / 62.6 |
| Full form, bare form, inverse | 35.2 / 7.5 | 33.6 / 6.8 | 155 / 43.6 | 31.3 / 28.0 | 33.3 / 29.6 |
| Operations copied | 12.3 / 8.3 | 11.4 / 9.1 | 56.1 / 80.4 | 12.0 / 7.2 | 12.0 / 8.8 |
| Memory | 13.5 / 3.1 | 16.0 / 3.1 | 341 / 49.1 | 13.5 / 2.8 | 14.6 / 2.6 |
| The rest | 12.4 / 12.9 | 12.6 / 11.6 | 13.8 / 21.4 | 11.4 / 12.1 | 11.8 / 12.2 |
| **Together** | 238 / 100 | 353 / 144 | 1183 / 616 | 154 / 129 | 208 / 167 |

| | Letter, 5 clients | Cell, 5 | Field, 5 | Row put in | 100 batches after a break, from memory |
|---|---:|---:|---:|---:|---:|
| Copies of the messages (benchmark) | 100 / 95.8 | 75.4 / 69.0 | 81.7 / 87.2 | 23.1 / 20.8 | 2707 / 3203 |
| Journal: file | 9.5 / 9.2 | 12.0 / 11.2 | 10.8 / 11.8 | 9.3 / 6.3 |  |
| Journal: making entries, CRC | 23.8 / 14.5 | 26.3 / 15.6 | 25.0 / 15.5 | 26.0 / 13.4 |  |
| Authors | 10.1 / 0 | 6.5 / 0 | 8.4 / 0 | 5.2 / 0 |  |
| Transform | 246 / 78.7 | 172 / 55.4 | 156 / 45.1 |  |  |
| Past batch fetched | 40.4 / 0 | 42.4 / 0 | 40.3 / 0 |  | 893 / 456 |
| Names of styles | 86.6 / 10.2 | 1.3 / 0.3 | 1.2 / 0.3 | 1.0 / 0.3 | 6341 / 597 |
| Change applied to the model | 19.1 / 19.6 | 24.5 / 24.7 | 37.0 / 36.1 | 1779 / 1800 |  |
| Full form, bare form, inverse | 35.8 / 7.3 | 31.6 / 29.0 | 31.5 / 27.0 | 6.2 / 3.5 |  |
| Operations copied | 12.9 / 9.2 | 15.2 / 7.3 | 13.6 / 7.1 | 12.1 / 7.6 |  |
| Memory | 29.3 / 3.1 | 73.6 / 3.1 | 46.4 / 3.0 | 13.4 / 2.6 | 343 / 270 |
| The rest | 17.1 / 12.7 | 17.1 / 11.7 | 17.2 / 12.4 | 11.4 / 11.6 | 133 / 96.5 |
| **Together** | 630 / 260 | 498 / 227 | 468 / 246 | 1887 / 1866 | 10418 / 4623 |

The same for the client's side, which was left as it is but for what the document service
does for both:

| | Letter, attached | Sending it | A letter of somebody else, own under way | The same, nothing under way | ACK |
|---|---:|---:|---:|---:|---:|
| Copies of the messages (benchmark) |  | 13.5 / 13.8 |  |  |  |
| Journal: file | 0.9 / 1.0 | 2.7 / 2.9 | 0.8 / 0.9 | 1.1 / 0.6 | 1.8 / 2.1 |
| Journal: making entries, CRC | 7.1 / 3.8 | 8.2 / 6.0 | 14.9 / 9.8 | 16.0 / 9.5 | 16.3 / 9.4 |
| Authors |  |  | 10.9 / 9.5 | 11.4 / 10.6 |  |
| Transform |  |  | 101 / 99.3 | 0.7 / 1.0 |  |
| Names of styles |  | 60.2 / 59.3 | 21.3 / 22.6 | 20.4 / 22.0 |  |
| Change applied to the model | 14.9 / 13.7 |  | 20.8 / 19.8 | 21.1 / 18.9 |  |
| Full form, bare form, inverse | 26.8 / 28.3 |  | 7.7 / 7.6 | 6.8 / 6.9 |  |
| Operations copied |  |  | 12.1 / 13.4 | 12.6 / 13.9 |  |
| Memory | 2.9 / 2.9 | 1.4 / 1.5 | 4.2 / 4.1 | 4.1 / 5.9 | 1.6 / 1.7 |
| The rest | 22.6 / 23.3 | 1.5 / 1.4 | 6.5 / 7.7 | 6.8 / 6.7 | 2.0 / 2.0 |
| **Together** | 75.3 / 72.9 | 87.4 / 84.9 | 200 / 195 | 101 / 95.9 | 21.8 / 15.2 |

What was cut, in the order of its weight:

- **Names of styles.** Sending looked at 256 bits, one after the other, for a table of styles
  in which a typed letter has none (40,000). The type now looks an operation through
  once (`DocCo.look`) and the server calls for names, whole suggestions and ranges only
  where there are some.
- **What the other side becomes**, in the transform: see 3.4. The work and the lists of
  one batch keep their blocks for the next one.
- **The bare form** was made from the full one again, where nothing had been added to it.
- **The memory of past batches** was moved down by one batch each time (up to 16 KB);
  it is now cut only when a quarter more than it holds is full. Past batches are read where
  they lie and found without a walk.
- **The journal**: an entry is made in the buffer and not beside it, and the CRC takes 57
  cycles a byte where it took 147, with a table of the same size. For a long
  operation the inverse was made before it was performed, only to see whether there is
  room for it; now there is simply room for the longest.
- **Authors**: the journal is read once for a document and not once for each who joins. With
  a long journal that was minutes: 20,000 cycles an entry.

**What is left, and why:**

- The document itself: inserting, the journal entry, the full form for it. The entries
  SERVER `1` and `7` around a batch are the format, and say after a crash what was whole.
- The `write()` before the ACK (server.md 4.5). The benchmark has none; gusd does one in each
  turn of its loop, 6,000 cycles by estimate. Without it a crash of gusd would lose
  batches that were acknowledged. It was not touched.
- 20,000 cycles for a row in each formula: every one is read to see whether it refers below the
  row.
- A sorted view of the records finds the new place of a changed field: 40,000, as it does
  alone.
- Reading the operation twice when it is completed and applied: 5,000 for a letter, 30,000
  for a paragraph. The second look protects the model from a bad operation.
- From the journal a past batch costs 72,000, most of it for the system: a seek and a read
  of a block for each. It happens only to batches beyond the 16 KB, so for pasted text.

What that means:

- **A key.** The budget is 200,000 cycles. Being attached adds 36,000 to a typed letter
  and 27,000 to a cell, a fifth and an eighth of it, where under 2,000 had
  been expected. Sending is not in the key but in the tick: 84,000 for a text, 11 ms, at
  most ten times a second.
- **A batch of somebody else** is one slice of idle work: 11 to 24 ms for a
  letter, a cell or a field. A pasted paragraph or a row put in takes 0.10 to 0.25 s, and a
  key that comes in that time waits for it. A row put in costs that much without
  co-editing, too.
- **The server on a CMMC-68.** With three people who type, it orders at most 48 batches
  a second if it has the whole machine of 8 million cycles a second, with five people 31
  (cells: 47 and 35); before, 20 and 12. What that means beside sessions on the same
  machine, with the processes and the line, is worked out in [server.md](server.md) 4.9: two
  people who type without a pause fill it at `DOC_SEND_MS` = 100, and use 54 % of it at 500:
  see question 13. Nothing fails when it is full: a client has one batch under way and what
  is typed meanwhile joins into the next, so the delay grows and not the queue.
- **Undo** costs 72,000 for each operation of others above it, not 4,000. 50 take 0.47 s.
- **Coming back** after 100 batches takes 0.5 s at the server and 2.4 s at the client; after
  256, the most there are, about 6 s at the client. That is more than the 3 s after which
  GUS shows a progress box. `doc_link_msg()` takes one batch at a time, so who gives it the
  messages can show one.

**The client** then got the same (three runs of `b_xf` before and after, thousand cycles): names are
looked for only in operations that can hold one (`DocCo.look`), the transform has a piece of work
that stays (1 KB for each attached document), and the client remembers up to 32 authors, where a
sixth person made each batch read the whole journal.

| Text, a letter | Before | Now |
|---|---:|---:|
| Sending it | 89 | 32 |
| One of somebody else, own one under way | 195 | 168 |
| The same, nothing under way | 94 | 77 |
| 100 batches after an absence | 18,830 | 15,440 |

Cells and fields gain 11 to 15 for a batch with an own one under way, and nothing else.

On DOS the same program counts instructions, with a private copy of emu2 that gives their
number at a port (the header of `b_xf.c`). It has the overlays of GUS.EXE. All replicas and the
server are in one program there, so Calc and Cards load sections that a real client would
not; the figures of a text have none of that. Counted before the server's side was made faster, and not
again since (the client's own code is the same):

| A text, thousands of instructions | |
|---|---:|
| Typed letter, alone / attached | 4.4 / 8.3 |
| Sending it | 10.2 |
| A letter of somebody else, own one under way / nothing under way | 27.0 / 14.8 |
| A paragraph of somebody else, own letter under way | 54.3 |
| The ACK | 2.2 |
| 100 batches after a break | 2,330 |
| Undo with 0 / 10 / 50 operations above it | 16 / 113 / 468 |

### 5.2 Memory for one attached document

| Block | DOS | Elsewhere | When |
|---|---|---|---|
| `own`: in flight and buffer, two blocks | together 512 bytes, grows to 4 KB | grows to 16 KB | always |
| Undo list and redo list together | 1 KB, grows to 8 KB | grows to 32 KB | always |
| `last_full` | the size of the last operation, at most 512 bytes; a longer one is not kept and not joined to | the same | while typing |
| One call of `doc_xf_lists()` | two blocks: a copy of the two operations at hand, and `room` bytes of work (section 1.3). Beside them the new lists, until they take the place of the old ones. A typed letter against another: under 1 KB in all (696 bytes measured on the host). Two operations of 8 KB: 16 KB and 16 KB, and the new lists | the same | during a REMOTE or an undo |
| The conflict list | 32 notes of at most 80 bytes: 2.5 KB, in one block taken when the first note comes | the same | after a conflict |

Measured with `b_xf` (5.1), bytes:

| | CMMC-68 | DOS |
|---|---:|---:|
| Attached, at rest: text / workbook / records | 776 / 796 / 776 | 772 / 792 / 772 |
| The same after 100 changes of one's own (DOS: 20) | 3,224 / 3,408 / 2,260 | 1,220 / 1,652 / 1,376 |
| The server of a document, at rest | 8,324 to 8,344 | (not in the program) |
| For a moment, a typed letter attached | 1,636 | 560 |
| A batch of somebody else: letter / cell / field, own one under way | 1,852 / 984 / 752 | 708 / 984 / 736 |
| A paragraph of 600 characters, own letter under way | 33,960 | 11,700 |
| A paragraph, nothing under way | 27,232 | 13,260 |
| The server: a letter / a paragraph | 2,144 / 21,320 | |
| 100 batches after a break: server / client | 12,488 / 1,664 | |
| Undo of a letter | 8,204 | 8,204 |

So a document costs a DOS machine about 2 KB while it is quiet, at most
15 KB in steady use, and for a moment up to 32 KB more and the new lists. All of it is gusmem
blocks of at most 32 KB. No block grows without a bound, and each bound has a
stated behaviour when it is reached: the document stalls (own), old undo steps
go (undo), old notes go (conflicts).

The merge after detached work needs more, once: section 8.5.

A Lite build can save by smaller bounds (undo list 2 KB, `own` 2 KB) and by
leaving out the merge of operations after detached work, which then falls back
to today's rule of whole files (section 8.6). The transform itself cannot be
left out of a client that co-edits.

### 5.3 Stack

The pairwise functions follow the house rule (300 bytes for an array, 1,000 for a
function) and call nothing that recurses. `lists()` recurses to depth 4 at
most. Scratch is the caller's `work`.

The DOS stack has 6,144 bytes, and the deepest use seen is 3,792
([dosmem.md](dosmem.md)). Worked out from the compiled code for DOS (bytes pushed
and reserved at each call; not measured in a run):

| From | Deepest chain | Bytes |
|---|---|---|
| `tx_op_transform()` | moving the range of a comment, down to the reading of a number | 664 |
| `doc_xf_lists()` over it, lists not nested | | 884 |
| The same at depth 4 | three more frames of 54 | about 1,050 |
| `tx_map_op()`, `tx_map_write()` (8.2) | no recursion and no arrays; each on its own, not inside a transform | about 400, and what `emit` needs |
| `tx_op_complete()`, `tx_op_apply()` of what came out | after the transform, not inside it | 524, 500 |

What the overlay manager keeps for a call from one section into another is not
in these figures. Step 8 calls this from the event loop, when a message has
arrived, where little is on the stack. Even on top of the deepest use seen it
would come to about 4,850, which leaves 1,300. A buffer for the message must not
be on the stack.

Measured in step 8, in the DOS build under emu2, over 300 random sessions of each
type, with the overlay manager at work and the listeners of the test only: a
message at a client 922 bytes (text), 838 (records), 1,166 (Calc); undo or redo 922,
598, 858; sending 424. On top of the deepest use seen that is 4,958, which leaves
about 1,190.

Measured in step 10 in the same way (`t_docsync`, `t_told` under emu2): a merge 1,316 bytes, 1,030
with the progress box on the screen, the question of 8.4 808 and the frames of the merge below
it. On top of the deepest use seen 1,316 come to 5,108, which leaves about 1,036.

### 5.4 Code and overlays on DOS

Sizes are guesses from files of similar content.

| File | Holds | Size, guess | Section in `tools/mk/ovl.mk` |
|---|---|---|---|
| `src/text/txxf.c` | Text transform, `tx_op_bare` | 4 KB | With `txop`: a REMOTE for a text arrives while the editor's sections are loaded |
| `src/calc/caxf.c`, `cabare.c` | Grid transform, checksum, grants; the bare forms | 12.9 KB, measured | One section of their own. With `caop` they made every opened workbook push other sections out of the area: 52 to 54 loads for the Calc part of `make smoke-dos` and not 50 |
| `src/rec/recxf.c` | Record transform | 3.2 KB, measured | A section of its own: `recop` is loaded for each change in Plan and Cards, attached or not |
| `src/doc/docxf.c` | `lists()` | 2.8 KB, measured | A section of its own |
| `src/doc/doclink.c` | `DocLink`, the events of 3.3, the undo list | 8 KB, measured | Two sections: what runs for a typed key and in the tick (2.3 KB) is `doclink_h` in `tools/mk/ovl.hot` |
| `src/doc/docsync.c` | Resync (3.6) | 3.9 KB, measured | A section of its own; never needed for a key |
| `src/doc/docmerge.c` | Restart (3.5), the merge (8) | 15.3 KB, measured | A section of its own; loaded when a line comes back or a document goes on after a new start |
| `src/doc/docserv.c` | The server's side (3.4) | | Not in the DOS program; its tests include it |
| `src/text/txmap.c` | The map of changes (8.2) | 5 KB (built) | With `txblame`, whose pieces it shares, and `txsugv`. No longer with `txjoin`, which is loaded while a document is edited |

None of it is resident but the gates and what `gusdoc.c` has for it: step 8 took about
1 KB (199.0 to 200.0 KB).

**What a key loads.** `tests/unit/t_linkovl.c` (step 12) has the objects and sections of
GUS.EXE. It types into an attached document in its window, with ticks, sending, ACKs and
batches of somebody else, and counts the loads on DOS. After 24 keys to warm up, in the next 24:

| | Before step 12 | Now |
|---|---:|---:|
| Write: keys; keys and batches in turn | 0; 0 | 0; 0 |
| Calc: keys (every fourth is Enter) | 78 | 0 |
| Calc: keys and batches in turn | 111 | 0 |
| Calc: formulas (attached / in a document of one's own) | | 60 / 60 |
| Cards: moving; 24 batches of a field | 0; 216 | 0; 0 (116 until an operation on records got a section, dosfit.md, eighth pass) |

An Enter in Calc needed cold functions of seven sections. Those that this path calls now
stand in `tools/mk/ovl.hot`: `docxf_h`, `gusdoc_h`, `docjrnl_h` and `docsync_h` lie in one
section with `doclink_h`, which has the ACK, too; `cabare_h` is a section of its own, so
that a workbook that is not attached does not load it. The resident part went from 200,482
to 200,466 bytes. The test fails if a key loads anything again. Formulas bring the help for
functions, attached or not.
 The server
(`gusd`) is not built for DOS (SY-23 is a stretch item).

---

## 6. The fuzzer

### 6.1 The model

`tests/unit/t_xffuzz.c` with helpers in `tests/unit/t_xf.h`, one program for
all three types, run once for each.

- **One server, N clients** (2 to 5), all in one process, each a real model of
  the type and a real `DocLink`. There is no transport: a message is a record
  in a queue. The server and the clients run the code of `docxf.c` unchanged.
- **The server's order** is the order in which the server takes batches from
  its one queue.
- **Random delays.** Each step picks a client and one thing to do: make an
  operation (39 of 100), undo (6), redo (4), send (15), let the server take one
  batch (15), let the client receive one message (20), save, lose the line, come
  back, or start anew from a snapshot (1). A message to a client
  waits in that client's queue until a receive step picks it. So any interleaving
  that the protocol allows can come up. One message in 30 comes twice, one batch
  in 60 is refused for the role, and in half of the sessions the server remembers
  only 1 to 20 batches and little in memory, so that STALE and the journal are used.
- **Grants** are given out by the test server as the real one will: each
  client gets ranges of its own.
- **The end.** After the steps everything is delivered until all queues are
  empty and no client has anything unacknowledged.

### 6.2 The generator

It makes only operations that are valid on the client's model as it is at that
moment. It reads the model to do so. It builds them with the builders the
editors use (`tx_op_add_*`, the functions of `caedit.c`, `rec_set` and the
like) wherever those exist, so that what is tested is what editors make.

| Type | What it makes |
|---|---|
| Text | One to three places in one operation. Insertions of 1 to 40 bytes, of one paragraph mark, with random attributes. Deletions of 1 to 20 characters, never the last mark. ATTR and PATTR over 1 to 30 characters with random masks; styles from a set of 6 names, 2 of them not built in. Property changes over 4 keys. Comments added on random ranges with ids from the grant, changed, resolved, removed. Suggested insertions and deletions through `tx_sug_*`. 1 in 50 operations is long (2 KB of text; a deletion of half the document) |
| Grid | CELLS of 1 to 6 cells on 2 sheets of 24 rows and 8 columns used, values and formulas from a list of 12 with relative, absolute and cross-sheet references and names. Row and column insertions and deletions through `ca_shift()`, so that the emptying and the fix-ups come as the editor makes them. Sorts through `ca_permute()`. Names defined and undefined. Column widths. Notes and one rule. Sheets added, renamed, deleted |
| Record set | Records added through a draft, fields set, records deleted, a bulk addition of 5 and its undo, header lines set, a field added, over at most 30 records of 6 fields |

### 6.3 What is checked

At the end of every session, and every 16 steps at a moment made quiet for it
(everything delivered):

1. **All replicas are equal**: the checksum of the server's model and of every
   client's are the same number. The checksum is a new member of `DocType`,
   `u32 (*checksum)(void *model)`. It must not depend on anything replicas may
   differ in:

   | Type | Covers | Leaves out, because replicas may differ |
   |---|---|---|
   | Text | Every character and attribute word as `tx_checksum` does, but a paragraph mark's style number replaced by the CRC-16 of the style's name; every comment and suggestion by id with its range, flags, author, time and text; every property | The order of properties (summed, not chained); style numbers; `rev`; suggestions that are void, which a file does not keep; the range of a reply, which has none of its own |
   | Grid | Every cell by sheet, row and column with value, look as text, and formula as code; names; column settings; properties; the order and names of sheets | Calculated values; look numbers; the order of properties |
   | Record set | Every record by id with its bytes, summed; header lines, summed; field definitions in their order; the lines nobody understands | The place of a record in the file, and of a header line; `rev`, `next`; empty columns at the end of a record. A file edited by hand can have those. Setting a field drops them, and taking that back (3.6) does not bring them back |

2. **No operation was ever invalid.** Every `doc_apply()` in the session
   returned `GE_OK`, on the server and on each client. A transform that gives
   an operation the model refuses fails the session at that step.
3. **Inverses still hold.** On one client chosen by the seed, after the end:
   undo everything its undo list holds, then check that each undo applied; then
   deliver, and check that all replicas are equal again.
4. **Anchors are inside the text.** For every comment on every replica,
   `from <= to <= length - 1` (`length` for a suggestion about marks).
   `tx_check()` passes on every text. The corresponding internal checks of the
   grid and the record set, where they exist, pass.
5. **Refusals agree.** A batch the server refused was also given up by its
   client, and no other batch was.
6. **Undo leaves the work of others alone.** What others have written is counted
   before and after each undo.
7. **Nothing is lost without a word.** With `t_xffuzz away ...` clients lose the line for up to 500
   operations, crash at any moment (the journal cut at a random byte after what was forced to
   disk, SENT entries lost in one crash of four), start again and merge; the server starts
   again, too. Of each merge the steps that went in and those that did not must add up to what
   the client had, and `t_docsync.c` writes marks that can be found again: a mark that is missing
   at the end must have been told to the one who wrote it. `make fuzz` gives half of its
   processes to these sessions.
8. **The checksum sees every change.** For one batch in four the whole model of the
   server is looked at before and after: if it changed, so did the checksum.

A session must not depend on the clock, or the same seed gives another one: notes of
Calc are signed with the minute, and two first documents made on both sides of a
full minute differed, once in thousands of sessions.

What the sessions cannot see: whether the user's own operations that are still in the
buffer are the later side, as they have to be. With the sides swapped there all
replicas still agree, only the wrong user wins. `t_doclink.c` checks it by hand.

A separate pairwise test (`t_txxf.c`, `t_caxf.c`, `t_recxf.c`) checks the
property of section 1.1 directly on two random operations on one random state,
a hundred thousand times on the host. It finds a wrong rule faster and with a
smaller example than a session does.

### 6.4 Seeds

- The generator is `xorshift32` written out in the test (no library `rand`),
  so that one seed gives one session on all three targets.
- A session is a function of four numbers: type, seed, clients, steps.
  A failure prints them as the line to run: `t_xffuzz write 8812 3 60`.
- On a failure the test tries shorter ones: the same seed
  with half the steps, again and again, and keeps the shortest that still
  fails.
- `make xf-record RUN="write 8812 3 60" NAME=fuzz-x FOR="what it shows"` writes that session
  down as a recorded one (section 7). One of a failure that was fixed is added to
  `tests/data/xf/` and so becomes part of the conformance suite.

### 6.5 How long

| Run | Sessions for each type | Time |
|---|---|---|
| `make test` on the host | 2,000 sessions of 60 steps, 3 clients, fixed seeds, with the sanitizers | about 10 s |
| `make fuzz` on the host (`FUZZ=` another number, or `30m` for half an hour; `SEED=`, `TYPES=`) | 200,000 sessions, 2 to 5 clients, 40 to 400 steps, seeds from a start number given on the command line (default: the day) | about 20 minutes; run before every merge that touches a transform, a type's `apply` or `docxf.c` |
| `make fuzz LONG=1` | 5 million sessions, without the sanitizers | a night; before a release |
| `make test-dos`, `make test-cmmc` | 40 sessions of 30 steps, 3 clients, the first 40 seeds of the host run | under 10 s of 8 MHz |

The reduced run on the two targets ends by comparing one number, the CRC-32
over the final checksums of its 40 sessions, with a constant in the test. The
host run prints that number for the same 40 seeds. So the three targets are
shown to compute the same documents, not only each to agree with itself.

---

## 7. The conformance suite

### 7.1 The file form of a recorded session

`tests/data/xf/NAME.gxs`, text, one event a line. This is what it became in step 12; the
complete list is at the head of `tools/xfsess.py`, which checks, shows and packs the files.
C is a client, 1 to 5.

```
%gus session 1
# What the session is for
type write                  write, calc, or records (the record file of t_rec.h)
clients 3
b 0 02000141                everybody's document begins with this operation
w 1 9 Quote                 style 9 is called Quote at client 1 (0: at everybody)
grant 1 cmt 100 131         client 1 may use comment ids 100 to 131
number 1 cmt 100            his editor takes the next one: 100 (0: none is left)
left 1 cmt 31               so many are not used
limit 4 200                 the server remembers 4 batches, 200 bytes of them in memory
o 1 0 02000141              client 1 applies this bare operation (hex); 0: flags
+ 0342                      ... the operation goes on (a line has at most 64 bytes of it)
c 1                         client 1's editor takes back the step that it has begun
s 1                         client 1 sends what it has
d                           the server takes one batch from its queue
> taken 1 1                 ... what came of the event before: client 1's is revision 1
d 2 role                    the next of client 2, refused for his role; `again`: the last once more
r 2                         client 2 receives its next message; `again`: the last once more
u 1                         client 1 undoes one step
y 1                         client 1 redoes one step
v 2                         client 2's line breaks, with all that is on it
m 2                         it is there again
a 2                         client 2 gets a copy of the server's document
f 1 as                      client 1 saves, under another name
q                           everything is delivered until nothing is left
= 5f0a99c1                  the checksum of every replica is this now
n 2 3                       client 2 has had 3 notes so far
x 1 1                       client 1 was told once so far that something was taken back
z                           everybody begins anew, with the same first operations
```

- Every session starts from the empty document of its type and its `b` lines.
- Operations are the bare bytes that the client's editor made, in the client's own
  style numbering.
- `>` says what the event before led to: taken, refused and why, stale, had before, joined
  again, nothing to undo, and what each client was told, a note with the checksum of its
  texts. An event without it led to nothing of that kind.
- A cell names the version of the formula code. DOS has another one (1.6.4), so the
  player puts in that of its program. Formulas in sessions may only use functions that
  have the same number in both; the checksum shows if one does not.
- Anything the replay does not expect is a failure: an operation that does not apply, a `d`
  with an empty queue, another result, a checksum that differs.

### 7.2 How the three targets replay it

Target tests have no access to `tests/data`. So a host tool,
`tools/xfsess.py`, turns all `.gxs` files into one generated C file of
`static const` byte tables (each at most 32 KB, a session that is longer is
refused by the tool), and `tests/unit/t_xfconf.c` is compiled with it and
replays every session on the real code. The same program runs on the host,
under the DOS emulator and on the CMMC-68 emulator. The checksums in the files
are those the host computed when the session was recorded; the two targets
must arrive at the same ones.

The tables have their numbers with the high byte first. `make` makes them anew when a file
changes. The player is `tests/unit/t_xfses.h`. The programs of the host that record are not
part of any build for a target: `tests/unit/xfrec.c` runs `t_xffuzz.c` or a hand-written
session and writes down what the clients and the server were asked to do.

### 7.3 What the suite holds

77 sessions, 53,891 bytes in the tables and 107,578 in the files. The smallest has 48 bytes
in its table; the longest are `limit-record` (8,137, two fields that only together are too long) and
`fuzz-mark` (6,315).

- One session for each row of the tables in sections 1.5 to 1.7: two clients, the two
  operations, both orders of arrival, and then each undoes his own.
- Undo after the changes of others, for each type; an undo that cannot be had.
- Refusals: by the transform, when it is applied (a name given twice, a record too long), for
  the role, twice in a row. Stale, catching up, a line that breaks, a message that comes twice.
- Grants that are used up, for each type; saving; a step that the editor takes back.
- What the fuzzer and step 8 found: a suggestion revived (`sug-revived`, `fuzz-claim`), a
  paragraph mark without a suggestion (`sug-mark`, `fuzz-mark`), offsets after saving (`saved`).
- Seven more random sessions of up to five clients.

Not there: a restart with a batch unacknowledged (3.5), which comes with step 10.

Those written by hand are short scripts in `tests/unit/xfhand.h`, each with the document that
everybody must have at the end; `make xf-hand NAMES="..."` checks that and writes the files.
A changed file in a later commit is a change of behaviour and must be explained in that commit.

These faults, put in for a trial, each made `t_xfconf` fail: the later of two insertions
first; no exception for an insertion that joins; the earlier wins a field of a record or a
cell; a fix-up that does not lose; the client takes his buffer for the earlier side; a server
that takes two waiting batches the other way round, or puts a batch before the one it
follows; a loser who is not told; a wrong number of steps taken back; a checksum without
comments, properties, widths, names or header lines; and each of the three repairs of step 8
named above taken out.

---

## 8. Detached work and packets (SY-8, SY-16)

### 8.1 One procedure for both

A client that was cut off and comes back (SY-16), a client that stalled (3.2)
or got STALE (3.4), a client that starts again (3.5), and a machine that
exchanges packets (SY-8) all have the same task. There is a base: the last
state both sides had. One side has made the operations `O` since, the other
the operations `C`. `C` is the earlier in the order. Wanted are `C` as it
applies after `O`, for this replica, and `O` as it applies after `C`, for the
other.

Done pair by pair this costs the product of the two lengths. The
specification names the risk and the starting limit (a warning at 5,000
operations or 30 days). 5,000 against 5,000 is 25 million transforms, hours on
a 68010. So each type gets a way to make the two lists short first.

### 8.2 Text: one operation from a map of changes

`src/text/txmap.c`, built in step 9: `tx_map_new`, `tx_map_op`, `tx_map_write`,
`tx_map_free` in `gustext.h`. It shares the piece list of `txblame.c`
(`TxPieces` in `tx_int.h`).

- **The map** is a list of pieces of the text as it is now. A piece is either
  kept from the base (`n` characters from position `from` of the base) or new
  (`n` characters that the base did not have). A kept piece also has two masks:
  the character attribute bits and the paragraph attribute bits that some
  operation set on it. Pieces that are alike and follow each other are made
  one. 12 bytes a piece, at most 2,048 pieces: 24 KB. (16 bytes, as
  first written here, would have been 32,768, more than the largest block.)
- **Feeding.** `tx_map_op(map, op, n)` is called with every operation of `O`,
  in order, from the journal; bare or full. An insertion makes or lengthens a
  new piece. A deletion shortens or removes pieces. ATTR and PATTR split kept
  pieces at their ends and set mask bits. Beside the pieces the map keeps the
  property keys set (at most 64) and the ids of comments (at most 1,000), and
  with each id whether an operation set the comment itself (CMT) or only its
  range (ANCHOR). All of the map has at most 30 KB.
- **The document must have been shared all the time** (`tx_doc_share`), also
  while detached, so that every operation names the ranges that its deletions
  touch (1.5.4).
- **Writing.** When all of `O` is fed, one pass over the pieces and the
  document as it is now gives the operation for all of `O`, in bare form: a
  RETAIN for a kept piece with empty masks; an ATTR or PATTR for a kept piece
  with mask bits, with the value read from the document; a DELETE for the gap
  between one kept piece and the next, behind the new text that stands there;
  an INSERT for a new piece, with text and attributes read from the document.
  Then a PROP for each key with its value now, and for the comments in the
  order of their ids:

  | Comment | Written |
  |---|---|
  | An operation set it, and it is there | CMT with its value and range now |
  | An operation set it, and it is gone | Its removal |
  | Operations set only its range | ANCHOR with its range now |
  | No operation named it, but one of its ends is at a place where text of the base has gone | ANCHOR with its range now |
  | No operation named it, it is a suggested insertion, and its end is at new text | ANCHOR with its range now |
  | A reply of which only the range was set | Nothing |

- **Cutting.** The result is given out as operations of at most `TX_OP_MAX`
  bytes, cut between components, or within a long deletion, insertion or change
  of attributes. Each further one starts with a RETAIN to its first place as
  the ones before left the text, and is to get `DOC_JOIN`. **The full form
  has to fit as well**, on whatever replica completes the operation. So what
  completing adds is counted at its worst: 4 bytes for a deleted character, up to
  4 for one whose attributes change, the old value of a comment or property. 2 KB
  are left free for the ranges a deletion records. 40 KB of text typed while
  detached are six operations; 40 KB deleted are 27.
- **Limits of the model.** An operation that takes out a property and adds
  another counts as if nothing were taken out (`tx_props_prepare`), and so do
  comments. If the base may have had too many for that, the removals come first,
  in operations of their own.
- **The operations of one map belong together.** A deletion in one of the first
  does not name the ranges it touches: the last one sets them. Until all
  are applied, the ranges of comments may differ between replicas.
- **Too many pieces, keys or ids** (`GE_TOOBIG`): the operations are not
  merged. The document falls back to the rule of whole files (8.6). The map is
  then in the middle of an operation. It gives the same error for every
  further call and can only be freed. The same after `GE_NOMEM`; whoever
  has found memory begins again with a new map. An operation that is not valid
  for the text leaves the map as it was.

The server makes `C` the same way from its journal and its document: the map
is fed the batches after the client's revision. So the two sides are a handful
of operations each, and `lists()` over them is a few dozen transforms of
operations of up to 8 KB: some millions of cycles.

The map must give the same result as applying the operations one by one.
`t_txmap.c` checks that on random documents, and that what it writes goes
through `lists()` against a colleague's operations.

Corrected in step 9, each with the smallest example. Comment 3 has the range 2
to 5.

1. *A CMT for every comment that was "set, moved or removed".* `O` deletes one
   character at 5, so it has an ANCHOR for comment 3. `C` is a new text for
   comment 3. With a CMT in `O` the colleague's text is overwritten by someone
   who never touched the comment; if `C` removes the comment, it comes back.
   Hence the ANCHOR.
2. *Ranges that no operation names.* Let 3 be a suggested insertion. `O` types a
   joining `J` at 5, which makes the range 2 to 6, and then a plain `N` at 5,
   in front of it: 2 to 7. The one operation inserts `N` and then `J` at 5. `N`
   does not join, so `J` is no longer at the end, and the range stays 2 to 5.
   Hence the last but one row of the table.
3. *The same at a deletion.* `O` inserts `x` at 5 and then deletes the character
   at 6. That deletion does not touch the range. The one operation deletes the
   character at 5 of the base and does, so by point 1 of 1.5.4 it has to name
   it. This is a matter of form: 48 runs of 20,000 merges without it did not
   diverge, since a range that no deletion has touched keeps its first and last
   character.
4. *Operations of at most `DOC_OP_MAX` bytes.* 9,000 characters deleted are a
   component of 3 bytes, and no replica can complete it: `GE_TOOBIG`.
5. *One operation for all.* 64 properties; `O` removes one and then sets a
   new one. Both in one operation are `GE_TOOBIG`.

### 8.3 Coming back to a server (SY-16)

Built in `src/doc/docmerge.c`, the same for all types. It serves a client that was away for
long, one that starts again (3.5), one that had more to send than goes into memory (3.2), and
one whose detached work the server refuses. A client that was away for a moment does not need
it (3.3).

The batches that come are put into the spool file (`gj.md`) while work goes on. When JOINED
says that all are there, three steps are done in one go:

1. **Look.** The own operations since the clean point are read from the journal and carried
   over what the others did, each at the place where it was made, as 3.3 would have done. The
   model and the journal are not changed. What is refused is found here. A box shows the
   progress if it takes long (`DOC_P_MERGE`), and Esc stops it.
2. **Ask**, if something does not go together: see 8.4. (Up to 4 refused steps after an ordinary
   catch-up do not get here: they are undone as in 3.6, and told.)
3. **Join.** SERVER `8`, forced to disk. Take back everything since the clean point, apply the
   batches of the others as the server has them, each with its author, then `O` as it is now.
   SERVER `9`, forced to disk. This part has a box of its own and cannot be stopped.

Then `O` goes to the server in ordinary batches, and the last line says how many changes of
his are in, how many of the others, and how many are not. The undo and redo lists are empty.

**Why take back and apply, for text, too.** The first design applied for a text only what `C` had
become. But then the journal of the client would hold the others' work as one operation by
"others", not as the server's revisions, so its history and authors would differ from
everybody else's, and the next clean point could not be found in it. Taking back costs as much
as the work done since the clean point.

**How `O` is made short.** Own operations at the end of the journal, behind the last revision of
somebody else, are written by the map (8.2) if there are more than 16. What the map writes are
several operations that belong together (`DOC_JOIN`): they stay one step and go as one batch.
If they are too long for one, they go in several, and the document counts as settled only after
the last one. An operation and the one that takes it back exactly (an undo, or a command that
the editor gave up) are both left out.

`C` is not made short: the server sends its batches one by one. So the time grows with both
lists, `C` by batches and `O` by what the map leaves. Letting the server join them would save
time after days of absence, and lose who did what.

**What cannot be merged.** If a list is longer than can be held, the operations do not fit
together, or a SENT entry is lost, the rule for whole files applies: his version is kept as
`NAME-1` beside the document, which becomes the server's. He is not asked, as there is nothing to choose, but told how many changes
are only there and where it is.

**Esc, no memory, a full disk.** All is as before: the document is detached, his work is in it and
in the journal, the spool file is gone, and the last line says that it was put off. The next
`doc_link_up()` begins again.

**A crash** in steps 1 and 2 finds the journal without an `8`; in step 3 the `8` without its `9` is cut
off. In both cases the document is as it was before, and the merge begins again. The spool file
needs no care: it holds nothing that the server does not have.

### 8.4 What does not go together

For the grid and the record set nearly all operations write a keyed value, and the later writer
wins, so most of `O` stays as it is. The first design compared values and looked only at the
operations of `C` that change structure. The same lists as for a text do it in one way for all
types; the notes of section 4 say what was overwritten.

A refusal in step 1 (my detached row change against a colleague's) drops the undo step it belongs
to, and those later operations of `O` that need it. Which these are the type says
(`DocCo.needs`):

| Type | What goes with a lost operation |
|---|---|
| Text | Everything after it |
| Grid | CELLS lost: later CELLS with a cell in common, and a sort of that sheet. Cells or a name lost: every later insertion or deletion of rows and columns, on any sheet, as the formula that is there again can mean them, and no repair was written down for it. A property lost: the same property. Anything that changes structure: what follows on that sheet |
| Record set | A lost field: later fields, values set in it, and records added with text in it |

The user is asked with the count: "12 changes of yours on sheet Costs cannot be put together
with what others have changed meanwhile. Keep your version as COSTS-1.gc, or drop them?"
Enter keeps the copy; Esc puts the merge off. In both other cases the rest of his work goes in.

### 8.5 Memory of a merge

| What | DOS | Remark |
|---|---|---|
| `O`, in lists of 4 KB, at most 16 KB for one undo step | about the size of his work since the clean point, as it is sent | While the merge runs. If it is not to be had, the merge is put off |
| The map | up to 30 KB; under 1 KB for a few changes | Freed before the transforms start. 36 KB for the moment in which its list grows from 1,024 pieces to 2,048 |
| The operation being written from it | 8 KB | Less gives more and shorter operations |
| Two operations and their two results | 32 KB | While `lists()` runs |
| `C` | On disk, one batch at a time | `sync/XXXXXXXX.gso` in the settings directory, at most 1 MB |

So a merge needs up to about 40 KB at a time beside the document, and much less after
a short time alone. If that cannot be
had, the document stays detached and the user is told to close something.

### 8.6 Packets (SY-8)

Today a packet carries records or whole files (`docs/formats/gsp.md`). Merging
operations needs an order, and two machines have none. So:

- **One machine keeps the order.** For each document of a pair, the machine
  that gave the document its id (the one that sent it first) is the keeper. It
  plays the server. The other plays a client. This is written into the state
  file (`%keeper me` or `%keeper them`) and needs no choice by the user.
- **A new kind of document in a packet, `'O'`.** A reader of today refuses a
  packet with a kind it does not know, as `gsp.md` says it must. `gsp.md` gets
  the layout in step 11. Its content:

  | From the client machine | From the keeper |
  |---|---|
  | The keeper's revision it has merged last | Its revision now |
  | Its batches that the keeper has not acknowledged, each with a sequence number. A batch is the work between two exports, written by the map (text) or as the operations themselves (grid) | The highest sequence number it has merged |
  | | What the client machine lacks, as items in order: an operation list made by the map, then "your batches up to k are in", then a further list, and so on |
  | | Grants of identifiers (1.8) |
  | Style names; for Calc the formula code version | The same |

- **The keeper merges** a packet by putting all its own operations since the
  client's base first and the client's batches after them. It makes `C` with
  its map at that moment, transforms, applies the client's batches, and
  **stores `C` as it was** in its spool file for that peer: the next packet to
  the client must carry exactly that list, and the document will have moved
  on. Operations the keeper makes after the merge are a further list, made
  when the next packet is written or the next one merged.
- **The client machine merges** a keeper's packet as a client handles REMOTE
  and ACK: each list is the earlier side against its unacknowledged batches
  and its work since the last export.
- **Exporting twice** before an answer comes is allowed: the second packet
  carries both batches, and the keeper passes over the one it has.
- **Record files stay with kind `'R'`** and today's merge by record, which
  already gives each machine ids of its own and translates them. Moving them
  to `'O'` would give merging by field; open question 6.
- **Falling back.** The whole-file rule of today (kind `'F'`: the merging
  machine's file stays, the other is put beside it as `NAME-1.EXT`) is used
  when the map overflows, when the state file is lost, when the formula code
  versions differ, and in a Lite build without `docsync.c`. Nothing is lost by
  it; the user merges by hand.

---

## 9. Order of implementation

Each step is one agent's work, ends with tests that pass on the host, and says
what the targets run. Steps 2, 4 and 6 can go in parallel after step 1; 3, 5
and 7 after their even neighbours.

| # | Step | Files | Tests | Targets |
|---|---|---|---|---|
| 1 | `DocXf`, `DocTransform`, `bare`, `checksum`, `whole_steps` in `gusdoc.h`; `DOC_DERIVED`; `lists()` with its depth limit, over a toy type of the test (a register and a counter). The decision record for "no compose" | `src/doc/gusdoc.h`, `src/doc/docxf.c`, `docs/phase0/decisions.md` | `t_docxf.c`: lists of 0, 1, many; a side that becomes several; refusal passed up; depth limit | all three |
| 2 | Text: `tx_op_bare` keeping the ranges of 1.5.4 (check and widen `mark_ends`); the walk of 1.5.2; splitting at `TX_OP_MAX` | `src/text/txxf.c`, `txcmt.c` | `t_txxf.c`: each cell of the table by hand; pairwise property on random pairs (100,000 host, 300 targets) | all three |
| 3 | Text: keyed components, range moving with `kind_of`, the rule of 1.5.4 point 3; the text checksum by style names; style names on the way in and out | `txxf.c`, `txdoc.c` | `t_txxf.c` grows: comments, suggestions, properties, two numberings of styles | all three |
| 4 | Records: grants in `recset.c` (`rec_grant`), the transform | `src/rec/recxf.c`, `recset.c` | `t_recxf.c`: table by hand, random pairs | all three |
| 5 | Records: checksum; notes with lost values | `recxf.c` | as above | all three |
| 6 | Calc: the bare form and `op_complete`; `DOC_DERIVED` on fix-ups in `caedit.c`; a test that formula code is the same bytes on the three targets | `src/calc/cabare.c`, `caop.c`, `caedit.c` | `t_calc_ops.c` grows; all Calc tests still pass | all three |
| 7 | Calc: `ca_prop_addressed`; the transform; checksum; grants for sheets, names, numbered keys | `src/calc/caxf.c` | `t_caxf.c`: table by hand; random pairs of editor-made steps | all three |
| 8 | `DocLink`: the events of 3.3, the server's side of 3.4 as a function the test calls, the undo and redo lists, journal version 4, resync (built) | `doclink.c`, `docsync.c`, `docserv.c`, `docxf.c`, `docjrnl.c`, `src/app/appshare.c`, `docs/formats/gj.md` | `t_doclink.c`, `t_linkpow.c` (power failures), `t_told.c`, `t_xffuzz.c` with the checks of 6.3, text first, then records, then grid; `make fuzz` | host; reduced run on both targets |
| 9 | The map of changes | `src/text/txmap.c` | `t_txmap.c`: random operations against one-by-one application; overflow | all three |
| 10 | **Built.** Restart (3.5), the merge of 8.3 and 8.4, spool files | `src/doc/docmerge.c` | `t_docsync.c`: a client detached for 500 operations against a server with 500; a crash at each stage | host; 50 against 50 on targets |
| 11 | Packets of kind `'O'`; keeper; grants in packets; fall-back | `src/sync/`, `docs/formats/gsp.md` | `t_sync.c` grows: two machines, both edit, packets cross, twice exported | all three |
| 12 | **Built.** Recorded sessions: `tools/xfsess.py`, `t_xfconf.c`, the first sessions of 7.3; the benchmark `tests/bench/b_xf.c` (three clients and a server in one process, cycles for each batch); overlay placement and `make smoke-dos`, `t_linkovl.c` | `tools/`, `tests/`, `tools/mk/ovl.mk`, `ovl.hot` | the suite; the figures of 5.1 replaced by measured ones in this file | all three |

Steps 1 to 7 touch no running feature: a document that is not attached never
calls a transform. Step 6 changes Calc's operations and is the one with a risk
for what exists; it must keep every Calc test and the journals of 0.2.0
readable (a full operation without `CO_BARE` is what it was).

The transport, logins, presence and `gusd` itself (SY-10 to SY-15) are not
part of this plan. Step 8 gives them the two functions they call: "a message
came for this document" and "the server got this batch".

---

## 10. Open questions for the owner

| # | Question | Recommendation |
|---|---|---|
| 1 | Two row, column, sheet or sort commands on one sheet at the same moment: refuse the later (as designed), or transform them all? | Refuse. Transforming them needs a second copy, without a model, of the code that moves notes, rules, charts and hidden rows. The cost of refusing is one repeated command in a rare case. Revisit if G3 testers meet it often |
| 2 | Identifiers from grants, so that adding a sheet or a name while detached can fail when the grant is used up? | Yes. The other way is renumbering inside the transform, which touches every later operation and every field that holds an id. Make the grants generous (1,024 record ids) |
| 3 | Undo under co-editing reaches back 8 KB of history on DOS and 32 KB elsewhere, less than standalone | Accept. It is bounded memory, and it is what makes "never removes a colleague's work" cheap. The bound can be a setting |
| 4 | A refused batch takes with it what the user did in the second or two after it | Accept for Phase 3. The finer way (take back only the refused step) is possible later with the same journal |
| 5 | Detached work on a workbook whose rows a colleague changed meanwhile: drop my row change and my later changes on that sheet (as designed), or keep the whole workbook beside the shared one as `NAME-1`? | Ask the user at merge time, with the count: "12 of your changes on sheet Costs cannot be merged. Keep your copy as Costs-1, or drop them?" Default: keep the copy |
| 6 | Record files in packets: stay with today's merge by record, or move to operations and merge by field? | Stay for Phase 3. It works and is tested. Move when shared record stores (SY-17) are built, which need the transform anyway |
| 7 | A table in a text where one user adds a column while another adds a row ends with one short row | Accept; the model allows it and the user sees it. A repair pass after a remote operation is possible later |
| 8 | Calc clients whose formula code version differs from the server's open workbooks read-only | Accept. The other way is formula text on the wire and a compile on every replica for every remote cell: slow on the 68010 |
| 9 | Replicas may hold properties, and records without a sort, in different order, so two clients' saved files of one document can differ in the order of header lines or records | Accept, and have views of a shared record set always order by id where nothing else decides. Say so in `grf.md` |
| 10 | Messages of section 4: the loser is told in the status line and the lost value is kept in a list of 32 | Accept; the wording is the owner's |
| 11 | The server refuses to transform a batch that is more than 256 batches behind and makes the client merge instead | Accept. It keeps a server on a CMMC-68 from doing one slow client's work while four others wait. The number is a starting value |
| 12 | The Lite edition compiles formulas to another version of the code than Full (1.6.2, point 4). With the rule of question 8 a Lite client can only read the workbooks of a Full server. Leave it so, or give the functions fixed numbers and both editions one version, with unknown functions evaluated as `#NAME?` in Lite? | Fixed numbers, before the first release with shared workbooks. Lite gets the rows of all functions, about 1,100 bytes of overlay code, and nothing changes for Full. Unsaved work on a workbook that Lite 0.2.0 left in a journal after a crash is not recovered by the new version (the saved file is read as ever). Details in 1.6.4. Otherwise DOS machines cannot take part in Calc |
| 13 | A client sends at most every 100 ms (`DOC_SEND_MS`). A server on a CMMC-68 beside two sessions that type has room for about 9 batches a second (server.md 4.9), and one who types without a pause makes up to 5 | Let the server say how often: 100 ms on a fast one, 300 to 500 ms on a CMMC-68 with more than two people in a document. The letters in between join into one batch, which costs hardly more than one letter; others see them half a second later |

### Owner's answers (2027-01-01)

- **Question 1, refusing clashing row, column, sheet and sort commands: agreed.** The message is notable but not modal. It may take over the last line, in bold or capitals, and it speaks of what the user experienced: that their change was overwritten, or not carried out, because of a colleague's. No dialog.
- **Question 2, identifiers from grants: agreed.**
- **No general compose (section 3.1): agreed**, though it departs from the wording of the specification.
- **Question 3, the shorter undo while co-editing: agreed.**
- Questions 4 to 13 are not answered yet. The recommendations stand until they are.

---

## 11. What was checked, and what is argued on paper

Checked with throwaway models in Python (not in the repository). A model is
not the C code; it shows that the rules converge, not that an implementation
will.

| Rule | How | Result |
|---|---|---|
| The walk of 1.5.2 with its tie rule and the later-wins rule for attribute bits | 300,000 random pairs on random small texts; the property of 1.1 | No failure |
| Ranges: 1.5.4 | The same pairs with three ranges moved by the model's own rules (`widen`, `moved`) | No failure with the three points. Without point 1: 7.7 of 100 pairs fail. With "inside only" for point 2: 5 of 100 |
| The client and server of section 3 with lists, 2 to 5 clients, random delays | 20,000 sessions, 160,000 batches | No failure after point 3 of 1.5.4 was added; 11 of 100 sessions failed before. That point came from this run |
| The undo list of 2.2 | The same sessions with undo as 1 step in 10 | No failure: every undo applied, all replicas equal |
| Grid: CELLS, row SHIFT as the editor makes it (emptying, SHIFT, NAME fix-ups), NAME; the emptying in front, the adjusted NAME behind, fix-ups losing ties; `lists()` | 250,000 random pairs of steps on one sheet of 10 rows | No failure. Without the emptying: an invalid shift. Without the NAME behind: 4.5 of 100 fail. The run also found that an emptying must not get an emptying of its own: the lists never ended |

Checked with the C code:

| Rule | How | Result |
|---|---|---|
| Records: 1.7.2 | `t_recxf.c`: each cell by hand; 100,000 random pairs of operations and 20,000 pairs of lists on random sets of up to 20 records, whole models and checksums compared | Three rows were changed (1.7.2), and a `C` had to record what it deletes (1.7.1). Since then no failure |
| Grid, the C code: all of 1.6.3 with steps as the editor makes them (one to three on each side, steps taken back among them), several sheets, formulas across them, arrays, names, rules, charts, hidden rows | `tests/unit/t_caxf.c`: 100,000 random pairs on each run on the host, 300 on each target; once 3,000,000 more with six other seeds, half of them on a grid of 9 rows and 5 columns, and 1,000,000 after the refusal of rules that name another sheet. Checksums after both orders, the inverses of all that was applied, and recalculated values of every eighth pair | No failure is left. 17 of 100 pairs are refused, which says more about the generator than about people: every rule it makes names the sheet Two. It was 9 before rules and tools that name another sheet were refused. For those a second check: a what-if table still looks at the cells it was made for. Found and repaired: the cell written twice (1.6.4). Found by reading before: sorts against rows, names on a sheet that goes, formulas a SHEET does not adjust |
| The map of 8.2 | `t_txmap.c`: 20,000 random sequences of 1 to 400 operations against one-by-one application, whole models and checksums compared; 20,000 merges of what it writes through `lists()` | Five points were corrected (8.2). Since then no failure |
| Client, server, undo, resync, journal (sections 2 and 3) | `t_xffuzz.c`, `make fuzz`, 35 minutes for each type on the host after the last repair | No failure is left: text 258,026 sessions with 22 million changes, records 393,172 with 34 million, Calc 757,787 with 65 million. Once in 300,000 sessions of Calc an edit left a part of an array without its array: a fault of the editor that 0.2.0 has, too, repaired |
| Restart and merge (3.5, 8.3, 8.4) | `t_docsync.c`; `t_xffuzz away`; 20 deliberate faults in `docmerge.c` and beside it, each found by a test | @@FUZZ@@ |

Argued on paper only:

- The joining rule for suggested insertions in range moving, and `kind_of`.
- Splitting a result at `TX_OP_MAX`.
- Packets.

Commands of Calc that have no number left to give (1.8): the message is tested for
new sheets, charts, names, cross tables and what-if tables; for notes and rules
only the error that leads to it.
Not tested: a query and the sheet that a link to a file adds (`calink.c`), and
names that come back with an earlier version (`cahist.c`).

Not settled here, and named where they come up: formula code of the Lite
edition (1.6.4, question 12); the ICD-10 messages for grants, notes, NAK,
STALE, named versions and a catch-up made by the map, which this design needs
but does not lay out.
