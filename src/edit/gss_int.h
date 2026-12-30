/* gss_int.h -- private declarations shared by the style sheet files.
 *
 *   gsssheet.c  the built-in defaults, styles by name
 *   gssload.c   the .gss reader and the search for a document's sheet
 *   gsssrc.c    a document as a PrSource, page setup
 */
#ifndef GSS_INT_H
#define GSS_INT_H

#include "gusstyle.h"

typedef struct GssStyle {
    GssPrint print;
    GssScreen screen;
    char name[TXS_NAME_MAX];
    u8 level;                   /* of a list style, 1 .. GSS_LEVELS */
    u8 defined;                 /* 0: only remembers what gss_screen gave for
                                 * a style the sheet does not define */
} GssStyle;

#define GSS_LEVELS 9

struct GssSheet {
    GssSheet *self;             /* to remember unknown styles in a sheet that
                                 * is const for the caller */
    GssStyle builtin[TXS_USER];
    GssStyle *user[TXS_MAX - TXS_USER];
    u16 nuser;
    char *base;                 /* text of gss_set_defaults, or NULL */
    u8 more;                    /* base is that of gss_set_more, and has not
                                 * been read yet */
    u8 plain;                   /* it holds the defaults and nothing else */
    GssScreen unknown;          /* when no more names can be remembered */
};

/* Fills d with the defaults of built-in style number id. */
void gss_default(GssStyle *d, int id);
/* Number of the built-in style with this name, or -1. */
int gss_builtin(const char *name);
/* The style with this name, or NULL. */
GssStyle *gss_find(const GssSheet *s, const char *name);
/* The style whose print settings a paragraph style uses: itself if it is
 * defined, else p. */
const GssStyle *gss_resolve(const GssSheet *s, const char *name);
/* Appends a style that is not in the sheet yet, with nothing but its name
 * set. NULL if there is no room or no memory. */
GssStyle *gss_add(GssSheet *s, const char *name);
/* Reads what gss_set_more() left for later. GE_NOMEM: it still waits. */
int gss_read_more(GssSheet *s);
/* Back to the built-in defaults. */
void gss_reset(GssSheet *s);
/* Sets how list items begin on the screen to match the printed marker. */
void gss_marker_screen(GssStyle *d);

#endif
