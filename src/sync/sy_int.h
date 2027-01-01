/* sy_int.h -- inside src/sync. */
#ifndef SY_INT_H
#define SY_INT_H

#include "gussync.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "app_int.h"

#define SY_NAME 32              /* name of a machine with its NUL */
#define SY_LINE 8000U           /* a record as a line */
#define SY_IO 4096
#define SY_CHUNK 128            /* records of a block */
#define SY_CHUNKS 512           /* ids up to 65,535 */

/* What this machine and another had in common of a record when they last heard
 * from each other. `mine` is its id here and the place in the table. */
#define SYF_ACK 0x01            /* the other may not know this yet */
#define SYF_SEEN 0x02           /* while exporting: the record exists */
#define SYF_TAKEN 0x04          /* while importing: ids in it to be mended */
#define SY_OFFERED 0xFFFFFFFFUL
typedef struct SyRec {
    u32 theirs;                 /* its id there; 0: no such record;
                                 * SY_OFFERED: sent, no answer yet */
    u32 mine_sum, their_sum;    /* CRC-32 of its text here and there */
    u8 flags;
    u8 sent;                    /* with SYF_ACK: SY_MOD() of the packet that
                                 * told them first, 0: none yet */
    u8 pad[2];
} SyRec;
#define SY_MOD(packet) ((u8)((packet) % 254 + 2))

/* The same for a document: <config>/sync/XXXXXXXX.GSX. */
typedef struct SyState {
    char file[GUS_PATH_MAX];    /* this state; "" if it is a new one */
    char path[GUS_PATH_MAX];    /* the document */
    char peer[SY_NAME], me[SY_NAME];
    u32 id;                     /* of the document, on both machines */
    u32 out, in;                /* last packets written and merged */
    u32 mine_sum, their_sum;    /* of a document that has no records */
    u16 differ;                 /* records whose ids differ */
    MemH chunk[SY_CHUNKS];
} SyState;

SyState *sy_state_new(void);
void sy_state_free(SyState *s);
/* The state for a document and a machine: by path, or by id if path is NULL.
 * GE_NOTFOUND: they have not met; s has the names then. */
int sy_state_find(SyState *s, const char *path, u32 id, const char *peer);
int sy_state_save(SyState *s);
void sy_state_clear(SyState *s);        /* forgets the records */
void sy_get(const SyState *s, u32 mine, SyRec *r);
int sy_put(SyState *s, u32 mine, const SyRec *r);
/* The record here that has this id there, 0 if none is known. */
u32 sy_mine(const SyState *s, u32 theirs);
/* They have merged our packets up to `seen`: what these told them they know. */
void sy_confirm(SyState *s, u32 seen);

/* ---- progress ----
 * While a packet is made for the user: how far the document that is read now
 * is, nonzero stops. NULL: nobody watches, or stopping would do harm. */
extern int (*sy_tell)(u32 at);

/* ---- texts ---- */
/* CRC-32 of a record as a line without its id; empty fields at the end do not
 * count, for files may have them or not. 0 is never returned. */
u32 sy_sum(const u8 *p, u16 n);
/* The checksum of a file and its size, or the file copied to w too (NULL: not).
 * Text of GUS counts and is written without CR. *text: it is such a text. */
int sy_file_sum(const char *path, u32 *sum, u32 *size, int *text, IoWr *w);
/* Name for a copy beside path that no file has: REPORT.GW -> REPORT-1.GW. */
int sy_beside(char *buf, u16 size, const char *path);

/* ---- the packet (docs/formats/gsp.md) ---- */
#define SY_MAGIC "GUSPKT1\n"
#define SY_MAGIC_LEN 8
void sy_put_text(IoWr *w, const char *s);
int sy_get_text(IoRd *r, char *buf, u16 size);
void sy_put32(IoWr *w, u32 v);
int sy_get32(IoRd *r, u32 *v);
/* Reads the header up to the documents. */
int sy_read_head(IoRd *r, SyncIn *in);
void sy_line(IoWr *sum, u16 fmt, const char *name, unsigned n);

/* The merge of a record file (syrec.c). r stands behind the header of the
 * document. new_file: there is none here, s->path is where it goes. known: they
 * have met; if not, GE_EXISTS says that the file here is another one. */
int sy_merge_records(IoRd *r, OsFile f, SyState *s, const char *schema,
                     int new_file, int known, IoWr *sum);
/* Reads over the same. */
int sy_skip_records(IoRd *r, char *line);

#endif
