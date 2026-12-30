/* guscards.h -- Cards, the address book (CD-1 to CD-8, CD-11), for the rest
 * of the session. A book is a record file (gusrec.h) with the schema
 * "cards"; the user's own is ~/gus/cards.grf. A link to a contact has its id as
 * the position (gusapp.h): [[gus:cards.grf#17]]. */
#ifndef GUSCARDS_H
#define GUSCARDS_H

#include "gusapp.h"

/* For the module table. open(NULL) shows the user's own book. A .grf file
 * with another schema is passed on to the module of that name. */
extern const GusModule cards_module;

/* Shows the user's own book with the highlight on contact `id`, 0: where it
 * is. Also the command cards.open, with the id as a number. GE_NOTFOUND: there
 * is no such contact (the book is shown). */
int cards_show(u32 id);

/* Lets the user choose a contact of his own book: he types a part of
 * anything in it, and picks from the list. Returns 1 with a text in buf:
 *
 *   CARDS_REF      "17 Ada Lovelace": the id and the name, as reference
 *                  fields of record files hold it (the `pick` of a RecForm)
 *   CARDS_NAME     "Ada Lovelace"
 *   CARDS_EMAIL    "Ada Lovelace <ada@example.org>"; only contacts with an
 *                  address are offered
 *   CARDS_ADDRESS  name, company and postal address, lines ended by '\n'
 *
 * 0: cancelled, or a message was shown. */
#define CARDS_REF 0
#define CARDS_NAME 1
#define CARDS_EMAIL 2
#define CARDS_ADDRESS 3
int cards_pick(int what, char *buf, u16 size);

/* The own book is asked, and those of others that the settings cards.book1 to
 * cards.book4 name (CD-2); CARDS_REF offers only the own one, whose ids it
 * gives. A group (CD-5) gives its name, and for CARDS_EMAIL all its people,
 * separated by ", ", as many as fit. */

/* The same, but fn gets each person of a group, one at a time. Returns how many
 * there were. Not CARDS_REF. */
typedef void (*CardsFn)(void *ctx, const char *text);
int cards_pick_each(int what, CardsFn fn, void *ctx);

/* The user himself: the contact he has marked with "This Is Me". Returns 0 if
 * he has not. */
int cards_me(int what, char *buf, u16 size);

#endif
