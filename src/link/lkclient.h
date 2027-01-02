/* lkclient.h -- a client's link to a workgroup server (docs/phase3/server.md, 1.2, 1.5,
 * 2.6, 5.1): connecting, HELLO, the login by account, and messages both ways. Nothing
 * here waits: whoever has it calls lk_cl_next() when something may have come. What the
 * messages of a document mean is docrem.c's affair.
 *
 * Login with a name and a password (2.1) comes with its dialog, step L12: what it needs
 * from here are the payloads of both HELLOs, which are to be kept until AUTH 4 has been
 * checked, and the steps 1 to 4 in lkclient.c, auth(). */
#ifndef LKCLIENT_H
#define LKCLIENT_H

#include "guslink.h"
#include "gusos.h"

#define LK_CL_HELLO 0           /* HELLO is on its way */
#define LK_CL_LOGIN 1           /* the login is */
#define LK_CL_UP 2
#define LK_CL_OVER 3            /* rc says why */

#define LK_CL_WAIT 30000UL      /* ms that HELLO and the login may take */
#ifdef GUS_DOS
#define LK_CL_QUEUE 16384U      /* bytes that may wait to go out */
#else
#define LK_CL_QUEUE 65536UL
#endif

#define LK_CL_NAME 32           /* of a server, with NUL */

typedef struct LkPiece {        /* of what goes out; the bytes follow */
    struct LkPiece *next;
    u16 n, at;
} LkPiece;

typedef struct LkClient {
    OsNet net;
    u8 state;
    u8 held;                    /* raw was given out and is not done with */
    i16 rc;                     /* OVER: GE_EOF for a line that broke */
    u8 *in;                     /* what came and was not looked at */
    u16 nin, at;
    LkReader rd;
    LkRaw raw;
    LkPiece *first, *last;
    u32 queued;
    u16 frame;
    u32 since;                  /* os_ticks() at the beginning */
    u8 flags;                   /* LK_AUTH_* */
    u8 store[8];                /* of HELLO */
    char name[LK_CL_NAME];
    char user[LK_USER_MAX + 1];
    char text[48];              /* of BYE, in words for the user; or "" */
} LkClient;

/* Connects and says HELLO. An error of os_net_connect(), or GE_NOMEM. */
int lk_cl_open(LkClient **out, const char *addr);
/* Ends it; well: with a BYE, if the line still takes it. */
void lk_cl_close(LkClient *c, int well);
/* Looks at what has come. 1: *m is the next message of a channel or, on channel 0, one
 * that is not about the link itself; it stays until lk_cl_done(), and until then the
 * same is given again. 0: nothing more now. Less than 0: the link is over, c->rc. */
int lk_cl_next(LkClient *c, LkRaw *m);
void lk_cl_done(LkClient *c);
/* Puts a message into the queue, and as much of it as is possible on the line. An error
 * means that the link is over. */
int lk_cl_send(LkClient *c, LkMsg *m);
/* Goes on with what waits. */
void lk_cl_flush(LkClient *c);
/* The bytes of pieces are announced for a window so large. */
#define LK_CL_WINDOW(c) (4UL * (c)->frame)

#endif
