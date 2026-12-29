/* gusdesk.h -- Desk: the home window, launcher, file manager, settings, and
 * the built-in viewer for all files (DK-1 to DK-6). */
#ifndef GUSDESK_H
#define GUSDESK_H

#include "gusapp.h"

/* For the module table. open(NULL) of Desk shows the home window, a
 * directory opens in the file manager. */
extern const GusModule desk_module;
extern const GusModule view_module;

/* ---- sections of the home window ---- */
#define DESK_HOME_TODAY 0       /* events of the day (Cal) */
#define DESK_HOME_TASKS 1       /* tasks due (Plan) */
/* These two are filled from what Cal and Plan gave to app_agenda_set(), so
 * that they are there before those are used; a provider takes their place. */
#define DESK_HOME_MAIL 2        /* unread mail (Post) */
#define DESK_HOME_SLOTS 3

typedef struct DeskHomeProvider {
    int (*count)(void *ctx);
    /* Text of row i; only the first count() rows are asked for. */
    void (*row)(void *ctx, int i, char *buf, u16 size);
    /* Enter on row i. Reports its own errors. */
    int (*open)(void *ctx, int i);
    void *ctx;
} DeskHomeProvider;

/* Fills a section from now on (NULL: empties it). *p is not copied. */
void desk_home_provider(int slot, const DeskHomeProvider *p);
/* What a provider, the agenda or the recent list returns has changed. */
void desk_home_changed(void);

/* Opens a file read-only in a viewer window (DK-4), whatever its type. */
int desk_view(const char *path);

/* Find in Files (DK-7) in the tree of dir (NULL: where it was looked for
 * last, at first in all documents). text: the words, NULL asks for them and
 * more in a dialog. The window with what is found is Desk's. */
int desk_search(const char *dir, const char *text);

#endif
