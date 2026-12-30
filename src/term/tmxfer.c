/* tmxfer.c -- XMODEM and YMODEM. See tmxfer.h. */
#include "tmxfer.h"
#include "guscore.h"
#include <string.h>

#define SOH 1
#define STX 2
#define EOT 4
#define ACK 6
#define NAK 21
#define CAN 24
#define PAD 26

#define TRIES 10
#define ASK_MS 3000             /* "begin!" is said again */
#define START_MS 60000UL        /* the other side has not begun */
#define BLOCK_MS 10000          /* no answer, or no block */
#define BYTE_MS 1000            /* silence within a block */
#define PURGE_MS 300            /* silence after a bad one, before saying so */

enum { X_ENDED,
       S_START, S_PUT, S_ANSWER, S_EOT, S_EOT_ANSWER, S_NEXT,
       R_ASK, R_HEAD, R_BODY, R_PURGE };

static void state(Xm *x, int s)
{
    x->state = (u8)s;
    x->since = x->io.clock(x->io.ctx);
}

static u32 waited(const Xm *x)
{
    return x->io.clock(x->io.ctx) - x->since;
}

static int finish(Xm *x, int result)
{
    int r;

    if (x->f >= 0) {
        r = x->io.done(x->io.ctx, x->f, 0, 0);
        x->f = -1;
        if (result == GE_OK)
            result = r;
    }
    x->result = result;
    x->state = X_ENDED;
    return result;
}

static void put(Xm *x, u8 c)
{
    x->io.write(x->io.ctx, &c, 1);
}

void xm_cancel(Xm *x)
{
    static const u8 stop[10] = { CAN, CAN, CAN, CAN, CAN, 8, 8, 8, 8, 8 };

    if (x->state == X_ENDED)
        return;
    x->io.write(x->io.ctx, stop, sizeof stop);
    finish(x, GE_CANCEL);
}

/* An error on this side. */
static int give_up(Xm *x, int result)
{
    xm_cancel(x);
    x->result = result;
    return result;
}

void xm_start(Xm *x, int flags, const XmIo *io)
{
    memset(x, 0, sizeof *x);
    x->io = *io;
    x->flags = (u8)flags;
    x->f = -1;
    x->header = (u8)(flags & XM_YMODEM);
    x->no = (u8)(x->header ? 0 : 1);
    state(x, flags & XM_SEND ? S_START : R_ASK);
    /* The first question is asked at once. */
    if (!(flags & XM_SEND))
        x->since -= ASK_MS;
}

/* Two CAN in a row end it, one may be noise. */
static int cancelled(Xm *x, u8 c)
{
    x->cans = (u8)(c == CAN ? x->cans + 1 : 0);
    return x->cans >= 2;
}

/* ================= sending ================= */

static void close_packet(Xm *x, u16 size)
{
    u16 crc, i;
    u8 sum = 0;

    x->p[0] = (u8)(size == 1024 ? STX : SOH);
    x->p[1] = x->no;
    x->p[2] = (u8)~x->no;
    if (x->sums) {
        for (i = 0; i < size; i++)
            sum = (u8)(sum + x->p[3 + i]);
        x->p[3 + size] = sum;
        x->len = (u16)(size + 4);
    } else {
        crc = gus_crc16(0, x->p + 3, size);
        gus_put16(x->p + 3 + size, crc);
        x->len = (u16)(size + 5);
    }
    x->pos = 0;
    x->tries = 0;
    state(x, S_PUT);
}

/* The time is written in base 8. */
static void put_octal(char *s, u32 v)
{
    int shift = 30;

    while (shift > 0 && (v >> shift) == 0)
        shift -= 3;
    for (; shift >= 0; shift -= 3)
        *s++ = (char)('0' + ((v >> shift) & 7));
    *s = 0;
}

/* Name, length and date of the next file; an empty name after the last. */
static int make_header(Xm *x)
{
    u16 n;

    memset(x->p + 3, 0, 128);
    x->f = x->io.next(x->io.ctx, x->name, sizeof x->name, &x->size, &x->mtime);
    x->at = 0;
    if (x->f == GE_EOF) {
        x->last_file = 1;
        x->f = -1;
    } else if (x->f < 0) {
        return x->f;
    } else {
        n = gus_strlcpy((char *)x->p + 3, x->name, 64);
        n = (u16)(GUS_MIN(n, 63) + 1);
        n = (u16)(n + gus_fmt((char *)x->p + 3 + n, 40, "%lu ",
                              (unsigned long)x->size));
        put_octal((char *)x->p + 3 + n, x->mtime);
    }
    x->no = 0;
    x->data = 0;
    x->header = 1;
    close_packet(x, 128);
    return GE_OK;
}

static int make_block(Xm *x)
{
    const u32 left = x->size - x->at;
    const int big = (x->flags & (XM_YMODEM | XM_1K)) && !x->sums;
    u16 size = (u16)(big && left > 896 ? 1024 : 128);
    i16 n;

    n = os_read(x->f, x->p + 3, size);
    if (n < 0)
        return n;
    if (n == 0) {
        x->tries = 0;
        state(x, S_EOT);
        return GE_OK;
    }
    if (n <= 128)
        size = 128;
    memset(x->p + 3 + n, PAD, (u16)(size - n));
    x->data = (u16)n;
    x->header = 0;
    close_packet(x, size);
    return GE_OK;
}

static int send_begin(Xm *x, u8 c)
{
    int r;

    if (c != 'C' && c != 'G' && c != NAK)
        return GE_OK;
    x->sums = (u8)(c == NAK && !(x->flags & XM_YMODEM));
    if (x->flags & XM_YMODEM)
        return x->f >= 0 ? make_block(x) : make_header(x);
    x->f = x->io.next(x->io.ctx, x->name, sizeof x->name, &x->size, &x->mtime);
    if (x->f < 0) {
        r = x->f;
        x->f = -1;
        return r;
    }
    return make_block(x);
}

/* The block has arrived. */
static int send_on(Xm *x)
{
    x->at += x->data;
    x->no++;
    if (!x->header)
        return make_block(x);
    if (x->last_file)
        return finish(x, GE_OK);
    state(x, S_START);                  /* it says 'C' once more */
    return GE_OK;
}

static int again(Xm *x, int s)
{
    /* The end is always asked for twice (take_eot). */
    if (s == S_PUT)
        x->errors++;
    if (++x->tries >= TRIES)
        return give_up(x, GE_IO);
    x->pos = 0;
    state(x, s);
    return GE_OK;
}

static int send_answer(Xm *x, u8 c)
{
    int r;

    if (x->state == S_START)
        return send_begin(x, c);
    if (x->state == S_ANSWER) {
        if (c == ACK)
            return send_on(x);
        /* Block 0: a 'C' that was on its way before it does not count. */
        return c == NAK ? again(x, S_PUT) : GE_OK;
    }
    if (c == NAK)
        return again(x, S_EOT);
    if (c != ACK)
        return GE_OK;
    r = x->io.done(x->io.ctx, x->f, 1, 0);
    x->f = -1;
    if (r != GE_OK)
        return r;
    x->files++;
    if (!(x->flags & XM_YMODEM))
        return finish(x, GE_OK);
    state(x, S_START);
    return GE_OK;
}

static int send_step(Xm *x)
{
    i16 n;
    int r;
    u8 c;

    if (x->state == S_PUT) {
        n = x->io.write(x->io.ctx, x->p + x->pos, (u16)(x->len - x->pos));
        if (n < 0)
            return n;
        if (n > 0)
            x->since = x->io.clock(x->io.ctx);
        x->pos = (u16)(x->pos + n);
        if (x->pos == x->len)
            state(x, S_ANSWER);
        else if (waited(x) > START_MS)
            return GE_IO;               /* held back for ever */
    } else if (x->state == S_EOT) {
        put(x, EOT);
        state(x, S_EOT_ANSWER);
    }
    while (x->state != X_ENDED && x->state != S_PUT && x->state != S_EOT &&
           (n = x->io.read(x->io.ctx, &c, 1)) != 0) {
        if (n < 0)
            return n;
        if (cancelled(x, c))
            return finish(x, GE_CANCEL);
        r = send_answer(x, c);
        if (r != GE_OK)
            return r;
    }
    if (x->state == S_START && waited(x) > START_MS)
        return GE_IO;
    if ((x->state == S_ANSWER || x->state == S_EOT_ANSWER) &&
        waited(x) > BLOCK_MS)
        return again(x, x->state == S_ANSWER ? S_PUT : S_EOT);
    return GE_OK;
}

/* ================= receiving ================= */

static u32 octal(const char *s)
{
    u32 v = 0;

    for (; *s >= '0' && *s <= '7'; s++)
        v = v * 8 + (u32)(*s - '0');
    return v;
}

static int take_header(Xm *x)
{
    const char *name = (const char *)x->p + 3, *s;
    i32 v = 0;

    x->p[3 + 127] = 0;
    if (*name == 0) {
        put(x, ACK);
        return finish(x, GE_OK);
    }
    /* No directories of the other side: what follows the last separator. */
    s = os_path_base(name);
    gus_strlcpy(x->name, s, sizeof x->name);
    s = name + strlen(name) + 1;
    if (s < (const char *)x->p + 3 + 127)
        s += gus_atoi(s, &v);
    else
        s = "";
    x->size = (u32)GUS_MAX(v, 0);
    x->mtime = *s == ' ' ? octal(s + 1) : 0;
    x->at = 0;
    x->f = x->io.create(x->io.ctx, x->name, x->size);
    if (x->f < 0)
        return x->f;
    put(x, ACK);
    x->header = 0;
    x->no = 1;
    x->tries = 0;
    x->eots = 0;
    state(x, R_ASK);
    x->since -= ASK_MS;
    return GE_OK;
}

static int take_block(Xm *x, u16 size)
{
    u16 n = size;
    i16 r;

    if (x->f < 0) {                     /* XMODEM: the first one */
        x->f = x->io.create(x->io.ctx, "", 0);
        if (x->f < 0)
            return x->f;
    }
    if (x->size > 0 && n > x->size - x->at)
        n = (u16)(x->size - x->at);
    r = n > 0 ? os_write(x->f, x->p + 3, n) : 0;
    if (r < 0)
        return r;
    x->at += n;
    x->no++;
    x->tries = 0;
    put(x, ACK);
    state(x, R_HEAD);
    return GE_OK;
}

static int bad_block(Xm *x)
{
    x->errors++;
    if (++x->tries >= TRIES)
        return give_up(x, GE_IO);
    state(x, R_PURGE);
    return GE_OK;
}

static int whole_block(Xm *x)
{
    const u16 size = (u16)(x->p[0] == STX ? 1024 : 128);
    u8 sum = 0;
    u16 i;

    if ((x->p[1] ^ x->p[2]) != 0xFF)
        return bad_block(x);
    if (x->sums) {
        for (i = 0; i < size; i++)
            sum = (u8)(sum + x->p[3 + i]);
        if (sum != x->p[3 + size])
            return bad_block(x);
    } else if (gus_crc16(0, x->p + 3, size) != gus_get16(x->p + 3 + size)) {
        return bad_block(x);
    }
    if (x->header && x->p[1] == 0)
        return take_header(x);
    if (x->p[1] == (u8)(x->no - 1)) {
        put(x, ACK);                    /* it did not hear the last one */
        /* Block 0 again: it also waits for the 'C'. */
        if (x->no == 1 && x->at == 0 && (x->flags & XM_YMODEM)) {
            state(x, R_ASK);
            x->since -= ASK_MS;
        } else {
            state(x, R_HEAD);
        }
        return GE_OK;
    }
    if (x->p[1] != x->no)
        return give_up(x, GE_FORMAT);
    return take_block(x, size);
}

static int take_eot(Xm *x)
{
    int r;

    if (x->eots++ == 0) {
        /* It may have been noise. Who means it says it again. */
        put(x, NAK);
        state(x, R_HEAD);
        return GE_OK;
    }
    put(x, ACK);
    if (x->f < 0 && !(x->flags & XM_YMODEM)) {
        x->f = x->io.create(x->io.ctx, "", 0);  /* an empty file */
        if (x->f < 0)
            return x->f;
    }
    if (x->size > 0 && x->at < x->size)
        return finish(x, GE_FORMAT);    /* that was not all */
    r = x->io.done(x->io.ctx, x->f, 1, x->mtime);
    x->f = -1;
    if (r != GE_OK)
        return give_up(x, r);
    x->files++;
    if (!(x->flags & XM_YMODEM))
        return finish(x, GE_OK);
    x->header = 1;
    x->no = 0;
    x->tries = 0;
    state(x, R_ASK);
    x->since -= ASK_MS;
    return GE_OK;
}

/* The first byte of something. */
static int receive_first(Xm *x, u8 c)
{
    if (cancelled(x, c))
        return finish(x, GE_CANCEL);
    if (c == SOH || c == STX) {
        x->p[0] = c;
        x->pos = 1;
        x->len = (u16)((c == STX ? 1024 : 128) + (x->sums ? 4 : 5));
        state(x, R_BODY);
    } else if (c == EOT) {
        /* YMODEM, before the name of the next file: our ACK got lost. */
        if (x->header) {
            put(x, ACK);
            state(x, R_ASK);
            x->since -= ASK_MS;
            return GE_OK;
        }
        return take_eot(x);
    }
    return GE_OK;
}

static int receive_step(Xm *x)
{
    u8 junk[32], c;
    i16 n;
    int r;

    for (;;) {
        if (x->state == R_BODY) {
            n = x->io.read(x->io.ctx, x->p + x->pos, (u16)(x->len - x->pos));
            if (n > 0) {
                x->since = x->io.clock(x->io.ctx);
                x->pos = (u16)(x->pos + n);
                if (x->pos < x->len)
                    continue;
                r = whole_block(x);
            } else {
                r = n < 0 ? n : waited(x) > BYTE_MS ? bad_block(x) : GE_OK;
            }
        } else if (x->state == R_PURGE) {
            n = x->io.read(x->io.ctx, junk, sizeof junk);
            if (n > 0)
                x->since = x->io.clock(x->io.ctx);
            r = n < 0 ? n : GE_OK;
            if (n == 0 && waited(x) > PURGE_MS) {
                /* Before the first block it is the question that repeats. */
                if (x->at == 0 && x->tries < TRIES &&
                    (x->header || x->f < 0)) {
                    state(x, R_ASK);
                    x->since -= ASK_MS;
                } else {
                    put(x, NAK);
                    state(x, R_HEAD);
                }
            }
        } else {
            n = x->io.read(x->io.ctx, &c, 1);
            r = n < 0 ? n : n > 0 ? receive_first(x, c) : GE_OK;
        }
        if (r != GE_OK || x->state == X_ENDED)
            return r;
        if (n == 0)
            break;
    }
    if (x->state == R_ASK && waited(x) >= ASK_MS) {
        if (++x->tries > START_MS / ASK_MS)
            return give_up(x, GE_IO);
        /* A sender that knows only sums does not answer to 'C'. */
        x->sums = (u8)(!(x->flags & XM_YMODEM) && x->tries > 4);
        put(x, (u8)(x->sums ? NAK : 'C'));
        state(x, R_ASK);
    } else if (x->state == R_HEAD && waited(x) > BLOCK_MS) {
        return bad_block(x);
    }
    return GE_OK;
}

int xm_step(Xm *x)
{
    int r;

    if (x->state == X_ENDED)
        return x->result;
    r = x->flags & XM_SEND ? send_step(x) : receive_step(x);
    if (r != GE_OK && x->state != X_ENDED)
        give_up(x, r);
    return x->state == X_ENDED ? x->result : GE_BUSY;
}
