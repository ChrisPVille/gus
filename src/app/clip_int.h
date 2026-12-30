/* clip_int.h -- private to the clipboard and its test.
 *
 *   appclip.c    clips in memory, forms, history
 *   appclipf.c   clips in files
 *   appcells.c   the lines of cells; converters
 */
#ifndef CLIP_INT_H
#define CLIP_INT_H

#include "appclip.h"
#include "gusmem.h"
#include "guscore.h"

#define CLIP_PIECE 2048U        /* gusmem can swap blocks of this size */
#define CLIP_PIECES 32          /* of a clip in memory */
#define CLIP_CONVS 8

typedef struct Clip {
    u32 serial;
    u32 file;                   /* number of its file, 0: none */
    u32 time;
    u32 size;                   /* bytes of all forms */
    u32 at[CLIP_FORMS], len[CLIP_FORMS];
    MemH piece[CLIP_PIECES];
    u8 forms;
    u8 loaded;                  /* in piece[], else only in the file */
    u8 saved;                   /* the file has all of it */
    u8 tmp;                     /* the file is being written: *.tmp */
    u8 seen;                    /* used by clip_look() */
    char from[8];
    char first[CLIP_FIRST];
} Clip;

typedef struct ClipConv {
    u8 from, to;
    AppClipConv fn;
} ClipConv;

#define CLIP_NEW 24
typedef struct ClipState {
    Clip c[CLIP_KEEP];
    int count;
    Clip neu;                   /* being copied */
    u8 fresh;                   /* there is one in neu */
    u8 form;                    /* index of the form being written */
    u8 open;                    /* files are used */
    u8 look;                    /* they were not looked for yet */
    u8 dirty;                   /* something is not on the disk */
    int err;                    /* the first error of app_clip_add() */
    u32 serial;                 /* the last one given */
    /* What clip 0 is offered in and was not asked for. */
    u8 offered, doing;
    u16 piece;
    u32 undo;                   /* its size before the form being written */
    AppClipRender render;
    void *ctx;
    /* Files. */
    OsFile f;                   /* being written: of neu, c[0] or c[saving-1] */
    OsFile rf;                  /* read last */
    u32 rfile;
    int saving;
    u16 next;                   /* piece to be written */
    u32 mtime;                  /* of the directory when it was read */
    u8 settled;                 /* and a change since would show in it */
    Clip in;                    /* the header being read */
    u32 found[CLIP_NEW];        /* files not in c yet */
} ClipState;

extern ClipState *clip_st;
extern ClipConv clip_convs[CLIP_CONVS];

int clip_ready(void);
int clip_index(int form);       /* of the lowest bit */
void clip_unload(Clip *c);
i16 clip_read(Clip *c, int k, u32 pos, void *buf, u16 n);
int clip_idle_work(void);

/* ---- files ---- */
/* Reads the directory if it may have changed: takes in the clips of other
 * sessions and lets those go whose files are gone. */
int clip_look(void);
/* A clip that is too long for the memory goes on in its file. */
int clip_file_spill(Clip *c);
int clip_file_add(Clip *c, const u8 *p, u16 n);
/* Completes the file that clip_file_add() wrote to, if there is one. */
int clip_file_done(Clip *c);
void clip_file_drop(Clip *c);           /* gives it up */
/* Writes a clip in memory to a file: all, or a piece (1: there is more). */
int clip_file_save(int i);
int clip_file_slice(int i);
void clip_file_stop(void);              /* ends what a slice began */
void clip_file_abort(void);             /* closes all handles */
void clip_file_shut(void);              /* the one for reading */
i16 clip_file_read(Clip *c, u32 pos, void *buf, u16 n);
void clip_file_remove(Clip *c);         /* and forgets its number */
/* Gives a clip that is only in a file a new number and its time. */
int clip_file_again(Clip *c);

/* ---- converters built in ---- */
int clip_cells_text(void);
int clip_cells_rich(void);
int clip_records_text(void);

#endif
