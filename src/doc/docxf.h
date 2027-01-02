/* docxf.h -- the transform of lists of operations (SY-9): what the co-editing
 * parts of gusdoc and their tests share. docs/phase3/transform.md, 1.4. */
#ifndef DOCXF_H
#define DOCXF_H

#include "gusdoc.h"
#include "gusmem.h"

/* A list of bare operations, each made on the state that the one before it
 * left: one block of records, each a length (2 bytes), flags (1 byte: DOC_JOIN,
 * DOC_DERIVED) and the operation. All zeros is an empty list. A list has at most
 * MEM_BLOCK_MAX bytes. */
#define DOC_OPS_HEAD 3
typedef struct DocOps {
    MemH h;                 /* may be larger than len; 0 if there is none */
    u16 len;                /* bytes used */
    u16 n;                  /* operations */
} DocOps;

/* Appends an operation of 1..DOC_OP_MAX bytes. op must not lie in the list's own
 * block. GE_RANGE, GE_NOMEM, or GE_TOOBIG if the list would become too long;
 * then it is as before. */
int doc_ops_add(DocOps *l, const u8 *op, u16 n, u8 flags);
/* The same for the bare form of a full operation; if that is empty, nothing. */
int doc_ops_bare(DocOps *l, int (*bare)(const u8 *op, u16 n, u8 *out, u16 cap,
                                        u16 *outlen),
                 const u8 *op, u16 n, u8 flags);
/* Appends a whole list. */
int doc_ops_append(DocOps *to, const DocOps *from);
void doc_ops_free(DocOps *l);       /* makes it empty */
/* The record at offset off in the locked block p of a list with len bytes:
 * returns the offset of the next one, or 0 if the record is damaged. */
u16 doc_ops_at(const u8 *p, u16 len, u16 off, const u8 **op, u16 *n, u8 *flags);

/* Lists can become longer while they are transformed. How deep lists that are
 * against each other may be nested then; deeper is refused. */
#define DOC_XF_DEPTH 4

/* Transforms list a, the earlier, against list b: both were made on the same
 * state, and become what has to be applied after the other. fn is the type's
 * function for two operations. `with` gives note, kind_of and their ctx and may
 * be NULL; its emit is not used. Its work, if it is not NULL, are `room` bytes at a
 * multiple of 4 that are taken in place of blocks while the operations are short.
 * GE_OK, or DOC_XF_REFUSE, or an error (GE_NOMEM, GE_TOOBIG, GE_FORMAT, or what
 * fn returned). Unless it is GE_OK both lists are as they were, and what note was
 * told does not count.
 * If the operation that begins an undo step comes to nothing, the next one of the
 * step that does not loses its DOC_JOIN.
 * Blocks: the new lists, a copy of the two operations at hand, and the work that
 * DocXf.room states for them; the last two only grow during a call. Under 1 KB for
 * a typed letter against another, 32 KB and the lists at the worst. At most three are locked at a time and two while
 * fn, note and kind_of run, so the caller may hold one. */
int doc_xf_lists(DocTransform fn, DocOps *a, DocOps *b, const DocXf *with);

/* The same for the server, which has no use for what a becomes: a stays as it is,
 * and only its records from offset off up to `end` count. *spare is an empty list
 * that may have a block, as b afterwards: they take turns, so that nothing is
 * allocated for one operation after the other. Unless it is GE_OK b is of no use. */
int doc_xf_over(DocTransform fn, const DocOps *a, u16 off, u16 end, DocOps *b,
                DocOps *spare, const DocXf *with);

#endif
