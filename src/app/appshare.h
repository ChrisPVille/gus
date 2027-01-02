/* appshare.h -- what the user is told of a document that several people change. */
#ifndef APPSHARE_H
#define APPSHARE_H

#include "doclink.h"

/* For DocHost.tell: on the last line, in the words of what he has just seen, and in
 * the messages of the home window. No box opens, since he may be typing. */
void app_told(void *ctx, Doc *d, const DocTold *t);

/* For DocHost.ask: a dialog, since he has to decide. */
int app_merge_ask(void *ctx, Doc *d, const DocAsk *a);

#endif
