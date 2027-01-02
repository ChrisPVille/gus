/* lkser.h -- the serial layer of the wire protocol (docs/phase3/server.md, 1.3):
 * carries a stream of bytes over a serial line that damages, loses or stops, so that
 * it arrives once and in order, or the line is reported dead. It knows nothing of
 * what the bytes are, and has no input or output, no clock and no heap of its own:
 * the caller passes bytes and the time (milliseconds as os_ticks(), which may
 * wrap).
 *
 * The layer above meets it in three places:
 *   lks_send()               gives it bytes of the stream to send;
 *   lks_in() with LKS_DATA   gives back bytes of the stream, in s->data, s->len;
 *   LKS_UP, LKS_DOWN, LKS_DEAD  say when a stream begins and ends.
 * The line meets it in two: what came goes into lks_in(), and what lks_out() gives
 * goes to the line. One turn of a loop:
 *
 *   n = os_ser_read(buf, sizeof buf);
 *   for (at = 0; at < n; at += used) {
 *       ev = lks_in(s, now, buf + at, n - at, &used);
 *       ... act on the bits of ev, DOWN before UP before DATA ...
 *   }
 *   ev = lks_tick(s, now);
 *   while ((n = lks_out(s, now, &p)) > 0) {
 *       k = os_ser_write(p, n);
 *       lks_took(s, now, k);
 *       if (k < n) break;
 *   }
 *   wait at most lks_next(s, now) for bytes, or for room in the line
 */
#ifndef LKSER_H
#define LKSER_H

#include "gus.h"

#define LKS_WINDOW 4            /* packets on their way */
#define LKS_DATA_MAX 256        /* of the stream in one packet */
#define LKS_TRIES 10            /* sendings of a packet, then the line is dead */

/* What lks_in() and lks_tick() return: bits, to be acted on in this order. */
#define LKS_DOWN 1              /* the other side began anew: the stream is over,
                                 * what was not sent is gone; UP will follow */
#define LKS_DEAD 2              /* no answer: as DOWN, but nothing follows by
                                 * itself. A client calls lks_start() to try
                                 * again; a server waits for one */
#define LKS_UP 4                /* a new stream, both ways from its beginning */
#define LKS_DATA 8              /* s->data, s->len: valid until the next lks_in() */

typedef struct LkSer {
    const u8 *data;             /* LKS_DATA */
    u16 len;
    u32 bad;                    /* packets dropped for their checksum */
    u32 again;                  /* packets sent more than once */
    u16 wait;                   /* ms after which a packet is sent again */

    /* The rest is the layer's own. */
    u8 server, state;
    u32 baud;
    u32 tag, since, last;       /* the stream's number; its start; last RESET */
    u8 tagged, answer;
    /* Sending. The queue is a ring: first the packets on their way, then what
     * has not been sent yet. */
    u8 *q;
    u16 qsize, qhead, qused;
    u16 max, cut, ahead;        /* data in a packet: most, now; ms of line that
                                 * may be handed out in advance */
    u16 plen[LKS_WINDOW];
    u32 at[LKS_WINDOW];         /* when its last byte left */
    u8 base, out, done, next;   /* number of the first; how many; of these
                                 * acknowledged; the next one to send */
    u8 passes, clean;
    /* The packet that is being sent. */
    u8 busy, ctl, ack, idx, shared;
    u16 dlen, pos, from, crc, wire;
    u32 free_at, rest;          /* when the line has sent all it was given */
    u32 moved;                  /* when it last took something */
    u8 opos, olen;
    u8 o[64];
    /* Receiving. */
    u8 want, unacked, acknow, rejdue, gap, seen;
    u32 first;                  /* when the first one not acknowledged came */
    u8 esc, spoilt;
    u16 rn;
    u8 r[2 + LKS_DATA_MAX + 2];
} LkSer;

/* A line of this speed (300 to 115,200 bits a second). q: room for what is sent,
 * up to 32 KB, which stays the caller's and where it is; it holds the bytes until
 * they are acknowledged, and so is the link's whole queue. A server can be called
 * from now on. */
void lks_init(LkSer *s, u32 baud, int server, u8 *q, u16 qsize);
/* A client calls the server: LKS_UP or, after 30 s, LKS_DEAD follows. tag: a
 * number that this line has not seen lately, such as os_time() mixed with
 * os_ticks(); each call needs another. Anything that was going on is over. */
void lks_start(LkSer *s, u32 now, u32 tag);
/* Takes up to n bytes of the stream: as many as fit into the queue, none while
 * there is no stream. */
u16 lks_send(LkSer *s, const u8 *p, u16 n);
/* Bytes that are not acknowledged yet. */
#define lks_queued(s) ((s)->qused)
/* Bytes that came. Returns LKS_* bits, and in *used how many it has looked at:
 * it stops behind a packet that has something to tell, and wants to be called again
 * with the rest. */
int lks_in(LkSer *s, u32 now, const u8 *p, u16 n, u16 *used);
/* Time has passed: to be called in each turn. Returns 0 or LKS_DEAD. */
int lks_tick(LkSer *s, u32 now);
/* The next bytes for the line: how many, 0 if there is nothing to send now.
 * lks_took() says how many of them the line has taken; the rest is given again. */
u16 lks_out(LkSer *s, u32 now, const u8 **p);
void lks_took(LkSer *s, u32 now, u16 n);
/* Milliseconds until lks_tick() or lks_out() have something to do if nothing comes
 * in; 0xFFFFFFFF: never. What the line has not taken does not count: the caller
 * knows when it can take more. */
u32 lks_next(const LkSer *s, u32 now);

#endif
