/* gusnotes.h -- Notes: notebooks of small rich-text pages with links, tags
 * and an outliner (NT-1 to NT-5, NT-10).
 *
 * A NOTEBOOK is a directory below <data>/notes, a NOTE a .gw file in it like
 * any document of Write: gusdoc gives it a journal, undo, recovery and a
 * lock, and Write can open it. Its title is its first paragraph that is not
 * empty; its tags are the property "tags", separated by blanks; a pinned
 * note has the property "pin". Links are written [[title]] and, to anything
 * else, [[gus:PATH#POSITION|LABEL]] (gusapp.h). In a link to a note POSITION is
 * a heading in it, or "par 12".
 *
 * Three kinds of notebooks have a meaning (docs/formats/notes.md): "template"
 * has the templates, one a note, and "daysYYYY" the journal pages of a year.
 * Meeting notes go to the notebook "meetings".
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

/* What the {names} in a template are replaced by; NULL: nothing. A paragraph
 * with {people} or {agenda} is there once for each line of them. {title},
 * {user} and, without `date`, {date} are filled in anyway. */
typedef struct NotesFill {
    const char *date, *time, *place, *people, *agenda, *link;
} NotesFill;
/* Bytes of a title with the NUL. */
#define NOTES_TITLE 64
/* Opens the note with this title in the notebook that belongs to a template, or
 * makes it from the template first (NT-7, CL-15). tmpl: "meeting". */
int notes_page(const char *title, const char *tmpl, const NotesFill *fill);
/* Opens the journal page of a day, or makes it (NT-6). */
int notes_journal(i32 day);
/* Its file; GE_NOTFOUND: there is none for this day yet. For Desk. */
int notes_journal_path(i32 day, char *path, u16 size);

#endif
