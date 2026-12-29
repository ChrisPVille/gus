/* gusnotes.h -- Notes: notebooks of small rich-text pages with links, tags
 * and an outliner (NT-1 to NT-5, NT-10).
 *
 * A NOTEBOOK is a directory below <data>/notes, a NOTE a .gw file in it like
 * any document of Write: gusdoc gives it a journal, undo, recovery and a
 * lock, and Write can open it. Its title is its first paragraph that is not
 * empty; its tags are the property "tags", separated by blanks; a pinned
 * note has the property "pin". Links are written [[title]].
 */
#ifndef GUSNOTES_H
#define GUSNOTES_H

#include "gusapp.h"

/* For the module table. open(NULL) shows the window of the notes, open(path)
 * selects the note with this path in it. */
extern const GusModule notes_module;

/* Adds a note to the notebook in use without showing anything: for other
 * modules (a mail kept as a note, say). text may have several lines; title
 * NULL or "": its first line. tags may be NULL. path (may be NULL) receives
 * its file. */
int notes_add(const char *title, const char *text, const char *tags,
              char *path, u16 size);

#endif
