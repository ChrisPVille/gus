/* gusdesk.h -- Desk: the home window, launcher, file manager, settings, and
 * the built-in viewer for all files (DK-1 to DK-6). */
#ifndef GUSDESK_H
#define GUSDESK_H

#include "gusapp.h"

/* For the module table. open(NULL) of Desk shows the home window, a
 * directory opens in the file manager. */
extern const GusModule desk_module;
extern const GusModule archive_module; /* opens .tar and .tgz (dkpack.c) */
extern const GusModule view_module;
extern const GusModule index_module; /* gus index (dkindex.c) */

/* ---- sections of the home window ---- */
#define DESK_HOME_TODAY 0       /* events of the day (Cal) */
#define DESK_HOME_TASKS 1       /* tasks due (Plan) */
/* These two are filled from what Cal and Plan gave to app_agenda_set(), so
 * that they are there before those are used; a provider takes their place. */
#define DESK_HOME_MAIL 2        /* unread mail (Mail) */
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

/* Shows a version of a document beside the file as it was saved last (DK-11):
 * for the list of versions of a module. version as for doc_hist_get();
 * negative: asks for it. */
int desk_compare_version(const char *path, int version);
/* Shows who changed a document, or those of a directory, and when (DK-15). */
int desk_activity(const char *path);
/* Begins a search for documents that link to a place in the one at path, such
 * as "17" for a record; NULL: anywhere in it. With the search index, if there
 * is one. Goes on with find_next() and find_end() of gusfind.h. */
struct Find;
int desk_find_links(struct Find **out, const char *path, const char *pos,
                    const char *const *roots, int n);

#endif
