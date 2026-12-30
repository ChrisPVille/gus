/* guscards.h -- Cards, the address book (CD-1 to CD-4, CD-7), for the rest
 * of the session. A book is a record file (gusrec.h) with the schema
 * "cards"; the user's own is ~/gus/cards.grf. */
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

#endif
