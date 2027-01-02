/* apppeers.h -- colleagues in a shared document, between docpres.c and the windows
 * (docs/phase3/server.md, 5.5).
 *
 * Windows get TUI_EV_PEERS, with one of these as the key. What belongs to it is in
 * app_peers. A window passes over what is about another document than its own. Those
 * that answer return 1. */
#ifndef APPPEERS_H
#define APPPEERS_H

#include "docpres.h"

/* 1 to 4: DOC_PRES_HIDE, _SHOW, _LIST, _REST. */
#define PEERS_ASK DOC_PRES_ASK  /* *own gets the user's place */
#define PEERS_WHICH 9           /* d gets the document of the window */
#define PEERS_WHERE 7           /* buf gets where p is: "paragraph 3" */
#define PEERS_GO 8              /* the user goes to where p is */

typedef struct AppPeers {
    Doc *d;
    const DocPeer *p;
    DocPlace *own;
    char *buf;
    u16 size;
} AppPeers;
extern AppPeers app_peers;

/* For doc_pres_host. */
int app_peers_host(Doc *d, int what, const DocPeer *p, DocPlace *own);
/* Asks the window that the user is in, or the one under the dialog he is in. */
int app_peers_top(int what);

/* view.people and link.offline, which are about a server. run = 0: the state, TUI_CS_*. */
int app_peers_cmd(u16 cmd, int run);

#endif
