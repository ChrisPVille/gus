/* appremote.h -- shared documents in the session: opening one, its link in the event
 * loop, and what the user is told (docs/phase3/server.md, 5.1, 5.3, 5.6, 5.7). */
#ifndef APPREMOTE_H
#define APPREMOTE_H

#include "docrem.h"

void app_remote_start(void);
void app_remote_end(void);
/* Idle work, while doc_rem_on. */
int app_remote_idle(void);

/* Provisional, until the Shared Library window is there (step L12): a document of a
 * server on the command line, "unix:/var/gus/sock#70012.gw": an address, and the number
 * that `index` in the store has for it, with the extension of its type. Once it was
 * opened the list of recent documents has it, too. */
int app_remote_open(const char *arg);   /* 0: it is no such thing. Errors are told */

#endif
