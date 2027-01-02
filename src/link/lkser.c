/* lkser.c -- the serial layer: packets with a checksum and a number, acknowledged
 * and sent again. See lkser.h and docs/phase3/server.md, 1.3. */
#include "lkser.h"
#include "guscore.h"

#include <string.h>

#define FLAG 0x7E
#define ESC 0x7D
#define TURN 0x20

/* Kinds of packets; DATA is 0 to 63, the number. */
#define K_ACK 0x40
#define K_REJECT 0x80
#define K_RESET 0xC0            /* +1: the answer */

#define ST_OFF 0                /* client: not started, or dead */
#define ST_WAIT 1               /* server: nobody has called */
#define ST_CALL 2               /* client: sends RESET 0 */
#define ST_MET 3                /* server: has answered, and heard nothing yet */
#define ST_OPEN 4

#define ACK_MS 200
#define WAIT_MIN 600            /* so that no line is given up before 6 s */
#define CALL_MS 1000
#define CALL_ALL 30000UL
#define CUT_MIN 16
#define NEVER 0xFFFFFFFFUL

/* Bytes that go as two. */
static int special(u8 c)
{
    return c == FLAG || c == ESC || (c & 0x7D) == 0x11;
}

/* Milliseconds from now until t; 0 if t has passed. */
static u32 until(u32 t, u32 now)
{
    return (i32)(t - now) > 0 ? t - now : 0;
}

/* Both directions at their beginning, and nothing half sent. */
static void fresh(LkSer *s)
{
    s->qhead = s->qused = 0;
    s->cut = s->max;
    s->base = s->out = s->done = s->next = s->passes = s->clean = 0;
    s->busy = s->shared = s->opos = s->olen = 0;
    s->want = s->unacked = s->acknow = s->rejdue = s->gap = s->seen = 0;
    s->answer = 0;
}

void lks_init(LkSer *s, u32 baud, int server, u8 *q, u16 qsize)
{
    u16 full;

    memset(s, 0, sizeof *s);
    s->baud = baud = GUS_MAX(baud, 300);
    s->server = (u8)(server != 0);
    s->state = (u8)(server ? ST_WAIT : ST_OFF);
    s->q = q;
    s->qsize = qsize;
    s->max = (u16)(baud <= 2400 ? 64 : baud <= 9600 ? 128 : LKS_DATA_MAX);
    full = (u16)((s->max + 6) * 10000UL / baud);
    s->wait = (u16)GUS_MAX(3 * full + 200, WAIT_MIN);
    s->ahead = (u16)GUS_MAX(full, 60);  /* a tick of DOS is 55 ms */
    fresh(s);
}

void lks_start(LkSer *s, u32 now, u32 tag)
{
    fresh(s);
    s->tag = tag;
    s->since = now;
    s->last = now - CALL_MS;
    s->free_at = now;
    s->state = ST_CALL;
}

static int die(LkSer *s)
{
    fresh(s);
    s->state = (u8)(s->server ? ST_WAIT : ST_OFF);
    return LKS_DEAD;
}

/* ---- sending ---- */

u16 lks_send(LkSer *s, const u8 *p, u16 n)
{
    u16 at, k;

    if (s->state != ST_OPEN)
        return 0;
    n = (u16)GUS_MIN(n, s->qsize - s->qused);
    at = (u16)(s->qsize - s->qhead > s->qused ? s->qhead + s->qused
                                  : s->qused - (s->qsize - s->qhead));
    k = (u16)GUS_MIN(n, s->qsize - at);
    memcpy(s->q + at, p, k);
    memcpy(s->q, p + k, (u16)(n - k));
    s->qused = (u16)(s->qused + n);
    return n;
}

/* Bytes of the first k packets on their way. */
static u16 before(const LkSer *s, u8 k)
{
    u16 n = 0;

    while (k > 0)
        n = (u16)(n + s->plen[--k]);
    return n;
}

/* Forgets what is acknowledged, but not the packet that is just being sent: its
 * bytes are still needed. */
static void release(LkSer *s)
{
    u8 i;

    while (s->done > 0 && !(s->busy && s->ctl < 64 && s->idx == 0)) {
        s->qhead = (u16)(s->qsize - s->qhead > s->plen[0]
                             ? s->qhead + s->plen[0]
                             : s->plen[0] - (s->qsize - s->qhead));
        s->qused = (u16)(s->qused - s->plen[0]);
        for (i = 1; i < s->out; i++) {
            s->plen[i - 1] = s->plen[i];
            s->at[i - 1] = s->at[i];
        }
        s->base = (u8)((s->base + 1) & 63);
        s->out--;
        s->done--;
        s->idx--;
        if (s->next > 0)
            s->next--;
        s->passes = (u8)(s->next > 0);
        if (++s->clean >= 16) {
            s->clean = 0;
            s->cut = (u16)GUS_MIN(2 * s->cut, s->max);
        }
    }
}

/* Sends again from the first packet that is not acknowledged. New packets are made
 * smaller: on a bad line a long one has no chance. */
static void go_back(LkSer *s)
{
    s->next = s->done;
    if (s->next == 0 && s->busy && s->ctl < 64 && s->idx == 0)
        s->next = 1;                    /* it is being sent just now */
    s->clean = 0;
    s->cut = (u16)GUS_MAX(s->cut / 2, CUT_MIN);
}

/* Milliseconds until there is a packet to send. */
static u32 due(const LkSer *s, u32 now)
{
    if (s->state == ST_CALL || s->state == ST_MET)
        return s->answer ? 0 : until(s->last + CALL_MS, now);
    if (s->state != ST_OPEN)
        return NEVER;
    if (s->rejdue || s->acknow || s->unacked >= 2 || s->next < s->out ||
        (s->out < LKS_WINDOW && s->qused > before(s, s->out)))
        return 0;
    return s->unacked ? until(s->first + ACK_MS, now) : NEVER;
}

/* Begins a packet if there is one to send and the line has not enough to do. */
static int begin(LkSer *s, u32 now)
{
    u16 k, n;
    u8 head[6];

    if (until(s->free_at, now) > s->ahead || due(s, now) != 0)
        return 0;
    s->dlen = s->from = 0;
    s->ack = s->want;
    if (s->state != ST_OPEN) {
        s->ctl = (u8)(K_RESET | s->server);
        s->ack = 0;
        s->dlen = 4;
        s->last = now;
        s->answer = 0;
    } else if (!s->rejdue && (s->next < s->out ||
               (s->out < LKS_WINDOW && s->qused > before(s, s->out)))) {
        s->idx = s->next++;
        n = before(s, s->idx);
        if (s->idx == s->out) {
            s->plen[s->out++] = (u16)GUS_MIN(s->cut, s->qused - n);
        } else {
            s->again++;
        }
        s->ctl = (u8)((s->base + s->idx) & 63);
        s->dlen = s->plen[s->idx];
        s->from = (u16)(s->qsize - s->qhead > n ? s->qhead + n
                                                : n - (s->qsize - s->qhead));
    } else {
        s->ctl = (u8)(s->rejdue ? K_REJECT : K_ACK);
        s->rejdue = 0;
    }
    if (s->state == ST_OPEN)
        s->unacked = s->acknow = 0;

    head[0] = s->ctl;
    head[1] = s->ack;
    gus_put32(head + 2, s->tag);
    if (s->state != ST_OPEN) {
        s->crc = gus_crc16(0xFFFF, head, 6);
    } else {
        k = (u16)GUS_MIN(s->dlen, s->qsize - s->from);
        s->crc = gus_crc16(0xFFFF, head, 2);
        s->crc = gus_crc16(s->crc, s->q + s->from, k);
        s->crc = gus_crc16(s->crc, s->q, (u16)(s->dlen - k));
    }
    s->crc = (u16)~s->crc;
    s->pos = s->wire = 0;
    s->busy = 1;
    /* The last byte of the packet before begins this one, if nothing came
     * between them on the line. */
    if (!s->shared || until(s->free_at, now) == 0) {
        s->o[s->olen++] = FLAG;
        s->wire++;
    }
    return 1;
}

/* The next byte of the packet's body. */
static u8 body(LkSer *s)
{
    const u16 i = s->pos++;
    u8 c;

    if (i == 0)
        return s->ctl;
    if (i == 1)
        return s->ack;
    if (i - 2 < s->dlen) {
        if (s->ctl >= K_RESET)
            return (u8)(s->tag >> (8 * (5 - i)));
        c = s->q[s->from++];
        if (s->from == s->qsize)
            s->from = 0;
        return c;
    }
    return (u8)(i - 2 == s->dlen ? s->crc >> 8 : s->crc);
}

/* The packet is made: when will its last byte have left? */
static void end(LkSer *s, u32 now)
{
    const u32 bits = s->wire * 10000UL + s->rest;

    s->free_at = now + until(s->free_at, now) + bits / s->baud;
    s->rest = bits % s->baud;
    s->busy = 0;
    s->shared = 1;
    if (s->ctl < 64) {
        s->at[s->idx] = s->free_at;
        if (s->idx == 0)
            s->passes++;
        release(s);
    }
}

u16 lks_out(LkSer *s, u32 now, const u8 **p)
{
    u8 c;

    if (s->opos == s->olen) {
        s->opos = s->olen = 0;
        s->moved = now;
        while (s->olen + 2 <= (int)sizeof s->o && (s->busy || begin(s, now))) {
            if (s->pos == s->dlen + 4) {
                s->o[s->olen++] = FLAG;
                s->wire++;
                end(s, now);
                continue;
            }
            c = body(s);
            if (special(c)) {
                s->o[s->olen++] = ESC;
                s->wire++;
                c ^= TURN;
            }
            s->o[s->olen++] = c;
            s->wire++;
        }
    }
    *p = s->o + s->opos;
    return (u16)(s->olen - s->opos);
}

void lks_took(LkSer *s, u32 now, u16 n)
{
    if (n > 0) {
        s->opos = (u8)(s->opos + n);
        s->moved = now;
    }
}

/* ---- receiving ---- */

/* A packet is missing: d is how far ahead the one is that came instead, 0 for a
 * damaged one. Asks for it once, and once more when the other side has sent
 * everything again and it is missing again. */
static void missing(LkSer *s, u8 d)
{
    if (!s->gap || (d > 0 && d <= s->seen))
        s->rejdue = 1;
    if (!s->gap || d > 0)
        s->seen = d;
    s->gap = 1;
}

static int reset(LkSer *s, u32 now)
{
    const u32 tag = gus_get32(s->r + 2);
    int was;

    if ((s->r[0] & 1) == s->server)
        return 0;                       /* the line gives back what we send */
    if (s->server) {
        if (s->tagged && tag == s->tag) {
            /* Called again before our answer was there. One tag is one stream:
             * it never begins a second time. */
            if (s->state == ST_MET)
                s->answer = 1;
            return 0;
        }
        was = s->state == ST_OPEN;
        fresh(s);
        s->tag = tag;
        s->tagged = s->answer = 1;
        s->since = s->last = s->free_at = now;
        s->state = ST_MET;
        return was ? LKS_DOWN : 0;
    }
    if (tag != s->tag)
        return s->state == ST_OPEN ? die(s) : 0;
    if (s->state == ST_CALL) {
        fresh(s);
        s->state = ST_OPEN;
        s->acknow = 1;
        return LKS_UP;
    }
    s->acknow = (u8)(s->state == ST_OPEN);      /* it has not heard us yet */
    return 0;
}

/* A packet of n bytes with a right checksum is in r. */
static int packet(LkSer *s, u32 now, u16 n)
{
    const u8 ctl = s->r[0];
    int ev = 0;
    u8 d;

    if ((ctl & 0xFE) == K_RESET)
        return n == 8 ? reset(s, now) : 0;
    if (s->state < ST_MET || (ctl < 64 ? n < 5
                              : n != 4 || (ctl != K_ACK && ctl != K_REJECT)))
        return 0;
    if (s->state == ST_MET) {
        s->state = ST_OPEN;
        ev = LKS_UP;
    }

    d = (u8)((s->r[1] - s->base) & 63);
    if (d <= s->out) {
        if (d > s->done)
            s->done = d;
        release(s);
        if (ctl == K_REJECT && s->out > s->done && s->passes < LKS_TRIES)
            go_back(s);
    }
    if (ctl >= 64)
        return ev;

    d = (u8)((ctl - s->want) & 63);
    if (d == 0) {
        s->want = (u8)((s->want + 1) & 63);
        s->gap = s->rejdue = 0;
        if (s->unacked++ == 0)
            s->first = now;
        s->data = s->r + 2;
        s->len = (u16)(n - 4);
        ev |= LKS_DATA;
    } else if (d < LKS_WINDOW) {
        missing(s, d);
    } else if (d >= 64 - LKS_WINDOW) {
        s->acknow = 1;                  /* our acknowledgement was lost */
    }
    return ev;
}

int lks_in(LkSer *s, u32 now, const u8 *p, u16 n, u16 *used)
{
    u16 i, k;
    u8 c, ok;
    int ev;

    for (i = 0; i < n; i++) {
        c = p[i];
        if (c == FLAG) {
            k = s->rn;
            ok = (u8)!(s->esc | s->spoilt);
            s->rn = 0;
            s->esc = s->spoilt = 0;
            if (k < 4)
                continue;               /* nothing, or noise between packets */
            if (!ok || gus_get16(s->r + k - 2) !=
                           (u16)~gus_crc16(0xFFFF, s->r, (u16)(k - 2))) {
                s->bad++;
                if (s->state == ST_OPEN)
                    missing(s, 0);
            } else if ((ev = packet(s, now, k)) != 0) {
                *used = (u16)(i + 1);
                return ev;
            }
        } else if (c == ESC) {
            s->spoilt |= s->esc;
            s->esc = 1;
        } else if (!special(c)) {       /* else XON or XOFF of the line itself */
            if (s->esc) {
                c ^= TURN;
                s->esc = 0;
                if (!special(c))
                    s->spoilt = 1;
            }
            if (s->rn < sizeof s->r)
                s->r[s->rn++] = c;
            else
                s->spoilt = 1;
        }
    }
    *used = n;
    return 0;
}

/* ---- time ---- */

/* When the first packet will have waited too long; NEVER if it is not waiting. */
static u32 overdue(const LkSer *s, u32 now)
{
    if (s->state != ST_OPEN || s->next == 0 ||
        (s->busy && s->ctl < 64 && s->idx == 0))
        return NEVER;
    return until(s->at[0] + s->wait, now);
}

int lks_tick(LkSer *s, u32 now)
{
    if (until(s->free_at, now) == 0)
        s->free_at = now;               /* else it lies ahead after 25 days */
    if (s->state == ST_CALL && now - s->since >= CALL_ALL)
        return die(s);
    if (s->state == ST_MET && now - s->since >= CALL_ALL)
        (void)die(s);                   /* nobody above knows of it */
    if (s->state != ST_OPEN)
        return 0;
    if (s->opos < s->olen && now - s->moved >= (u32)LKS_TRIES * s->wait)
        return die(s);                  /* the line takes nothing any more */
    if (overdue(s, now) == 0) {
        if (s->passes >= LKS_TRIES)
            return die(s);
        go_back(s);
    }
    return 0;
}

u32 lks_next(const LkSer *s, u32 now)
{
    u32 t = NEVER, k;

    if (s->opos < s->olen) {
        if (s->state == ST_OPEN)
            t = until(s->moved + (u32)LKS_TRIES * s->wait, now);
    } else if (s->busy) {
        t = 0;
    } else if ((t = due(s, now)) != NEVER) {
        k = until(s->free_at, now);
        if (k > s->ahead && t < k - s->ahead)
            t = k - s->ahead;
    }
    k = overdue(s, now);
    t = GUS_MIN(t, k);
    if (s->state == ST_CALL || s->state == ST_MET) {
        k = until(s->since + CALL_ALL, now);
        t = GUS_MIN(t, k);
    }
    return t;
}
