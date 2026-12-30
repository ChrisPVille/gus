/* gusshow.h -- Show, slides and presentations (SH-1 to SH-8, SH-13).
 *
 * A deck is a text of the document service (gustext.h, docs/formats/gs.md):
 * paragraphs of the styles `slide...` begin the slides. This header has the
 * entry for the module table and the seam for what a slide can hold besides
 * text: objects, such as charts.
 */
#ifndef GUSSHOW_H
#define GUSSHOW_H

#include "gusapp.h"
#include "gusprint.h"

/* For the module table in src/main/main.c. */
extern const GusModule show_module;

/* ================= drawing in cells =================
 * A slide on a screen, or on a printer of fixed pitch, is a canvas of
 * character cells. What a cell means is said by SHL_* bits; the theme of the
 * deck turns them into colours. */
typedef struct ShCanvas {
    u8 cols, rows;
    u8 *ch;                     /* cols * rows characters, SG_* too */
    u8 *look;                   /* SHL_* of each */
    u8 *was;                    /* both as last shown; NULL: unknown */
    u8 shown;                   /* 0: `was` counts for nothing */
    u8 old[32];                 /* bits of the rows still to be shown,
                                 * whatever `was` says */
    u8 next;                    /* the rows before it are as on the screen */
} ShCanvas;

#define SHL_BOLD 0x01
#define SHL_ITALIC 0x02
#define SHL_UNDER 0x04
#define SHL_MONO 0x08
#define SHL_DIM 0x10            /* page numbers, placeholders */
#define SHL_TITLE 0x20          /* in the colour of titles */
#define SHL_MARK 0x40           /* bullets, rules, frames */
#define SHL_SOLID 0x80          /* the whole cell: block letters, bars */

/* Both leave out what is outside the canvas. */
void sh_put(ShCanvas *c, int x, int y, u8 ch, u8 look);
void sh_putn(ShCanvas *c, int x, int y, const u8 *s, int n, u8 look);

/* ================= objects =================
 * A paragraph of style `object` is a place for something that another module
 * draws: "TYPE key=value ...", for instance
 *
 *     @object chart file=sales.gc range=B2:E9 kind=bar
 *
 * Show gives it all the room the text of the slide leaves, keeps the text of
 * the paragraph as it is, and knows nothing about it but the first word. A
 * module that can draw a TYPE registers it; without one, or if drawing fails,
 * the slide shows a frame with the text in it. Linking (SH-9) is up to the
 * module: it reads the file each time it draws, or keeps what it made. */
typedef struct ShObject {
    const char *args;           /* the text behind the type */
    const char *deck;           /* path of the deck, "" if it has none:
                                 * relative names in args start there */
} ShObject;

typedef struct ShObjType {
    const char *name;           /* the TYPE, "chart" */
    /* Draws into w x h cells from (x, y). They are blank. Runs while the
     * user waits for a slide: L2, 2.4 million cycles. */
    int (*cells)(const ShObject *ob, ShCanvas *c, int x, int y, int w,
                 int h);
    /* Prints into a rectangle of the page through o->drv->text() and
     * rule(). */
    int (*print)(const ShObject *ob, PrOut *o, PrLen x, PrLen y, PrLen w,
                 PrLen h);
    /* Forgets what it has kept of files; NULL: it keeps nothing. For the
     * command Refresh Links. */
    void (*refresh)(void);
    /* As text of several lines, for linear mode: GE_OK, or an error; NULL:
     * then the text of the paragraph is told. size is at least 400. */
    int (*text)(const ShObject *ob, char *buf, u16 size);
} ShObjType;

#define SH_OBJ_TYPES 4
/* Registers a type; t must stay. A module does this in its init(). Modules are
 * initialised when they are first used: whoever adds a type also adds it to
 * the list of owners in shdeck.c, by which Show uses the module when it comes
 * to an object of the type. GE_TOOBIG if there are too many, GE_EXISTS for a second one of the
 * name. */
int show_object_type(const ShObjType *t);

#endif
