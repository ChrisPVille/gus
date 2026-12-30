/* gusterm.h -- Term, the terminal program (LT-11), for the rest of the
 * session. */
#ifndef GUSTERM_H
#define GUSTERM_H

#include "gusapp.h"

/* For the module table. open(NULL) shows the list of connections; open(name)
 * makes the one of that name. */
extern const GusModule term_module;

/* CD-12: dials a telephone number through the modem of the connection that is
 * marked as one, for the user to speak: when the modem has dialled he lifts the
 * receiver, and Enter has the modem let go of the line. Digits, + * # and ,
 * (a pause) are sent, all else in `number` is taken for decoration. Shows what
 * the modem says and all errors. Returns GE_OK if it dialled, else GE_CANCEL.
 * GE_BUSY: Term is connected to something else (the user was told). Also the
 * command term.call with the number as its argument. */
int term_dial(const char *number);

#endif
