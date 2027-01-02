/* lkframe.c -- the frames of the wire protocol (SY-12, docs/phase3/server.md,
 * 1.2): a reader that takes bytes as they come, and messages cut into frames.
 *
 * A protection (2.4, built with step L15) has two places here, both marked: a frame
 * is complete in the buffer of the reader, its head as it came beside it; and a
 * frame is complete in the buffer that is to be sent. */
#include "guslink.h"
#include "guscore.h"
#include <string.h>

/* ================= writing ================= */

int lk_frame_head(u8 *p, int kind, int channel, u16 n)
{
    p[0] = (u8)kind;
    p[1] = (u8)channel;
    return 2 + gus_vput(p + 2, n);
}

int lk_msg_frames(LkMsg *m, int from, u16 frame, u8 *out, u16 cap, u16 *len)
{
    u16 n, left, part, full, at, h;
    u32 all;
    int rc;

    *len = 0;
    if (frame < LK_FRAME_MIN || frame > LK_FRAME_MAX)
        return GE_RANGE;
    rc = lk_msg_size(m, from, &n);
    if (rc != GE_OK)
        return rc;
    full = n == 0 ? 0 : (u16)((n - 1) / frame);     /* with more to follow */
    all = (u32)n + (u32)full * (u16)(2 + gus_vlen(frame)) +
          (u16)(2 + gus_vlen((u16)(n - full * frame)));
    if (all > cap)
        return GE_TOOBIG;
    /* The payload goes to the end of the room; each part moves to the front, behind
     * its head. What lies between the two are the heads still to come. */
    at = (u16)(all - n);
    rc = lk_msg_put(m, from, out + at, n, &left);
    if (rc != GE_OK)
        return rc;
    for (left = n;; left = (u16)(left - part)) {
        part = GUS_MIN(left, frame);
        h = (u16)lk_frame_head(out + *len,
                               m->kind | (part < left ? LK_MORE : 0),
                               m->channel, part);
        if (*len + h != at)
            memmove(out + *len + h, out + at, part);
        /* A protection seals this frame here. */
        *len = (u16)(*len + h + part);
        at = (u16)(at + part);
        if (part == left)
            return GE_OK;
    }
}

/* ================= reading ================= */

void lk_reader_init(LkReader *r, u8 *buf, u16 cap)
{
    memset(r, 0, sizeof *r);
    r->buf = buf;
    r->cap = cap;
    r->frame = LK_FRAME_MIN;
    r->message = LK_MSG_MAX;
    r->open = 1;
    if (cap < LK_FRAME_MIN)
        r->rc = GE_RANGE;
}

int lk_reader_limits(LkReader *r, u32 frame, u32 message)
{
    if (frame < LK_FRAME_MIN || frame > r->cap || frame > LK_FRAME_MAX ||
        message < frame || message > LK_MSG_MAX)
        return GE_RANGE;
    r->frame = (u16)frame;
    r->message = (u16)message;
    return GE_OK;
}

void lk_reader_open(LkReader *r, int channel, int on)
{
    const u32 bit = (u32)1 << channel;

    if (channel <= 0 || channel >= LK_CHANNELS)
        return;
    r->open = on ? r->open | bit : r->open & ~bit;
}

/* The long message is done with. */
static void drop(LkReader *r)
{
    if (r->locked)
        mem_unlock(r->whole);
    mem_free(r->whole);
    r->whole = 0;
    r->locked = 0;
    r->kind = 0;
    r->have_all = 0;
}

void lk_read_done(LkReader *r)
{
    if (r->locked)
        drop(r);
}

void lk_reader_close(LkReader *r)
{
    drop(r);
    r->rc = GE_EOF;
}

/* One more byte of the head. Each is looked at as soon as it is there, so that
 * nobody waits for the rest of something that is wrong. */
static int head_byte(LkReader *r, u8 b)
{
    r->head[r->nhead++] = b;
    switch (r->nhead) {
    case 1:
        return (b & ~LK_MORE & 0xFF) != 0 ? GE_OK : GE_FORMAT;
    case 2:
        if (b >= LK_CHANNELS)
            return GE_FORMAT;
        return (r->open >> b & 1) || (r->head[0] & ~LK_MORE & 0xFF) == LK_OPEN
                   ? GE_OK : GE_FORMAT;
    case 3:
        r->len = (u16)(b & 0x7F);
        break;
    default:
        /* No frame is so long that its length has three bytes, and a number is
         * written as short as it can be. */
        if ((b & 0x80) || b == 0)
            return GE_FORMAT;
        r->len = (u16)(r->len | (u16)b << 7);
        break;
    }
    r->ready = !(b & 0x80);
    return r->ready && r->len > r->frame ? GE_FORMAT : GE_OK;
}

/* Puts the frame behind the others of its message. Grows by what has come, not
 * by what anybody says will come. */
static int append(LkReader *r)
{
    const u32 need = (u32)r->have_all + r->len;
    u32 want = need + need / 2;

    if (need > r->message)
        return GE_FORMAT;
    want = GUS_MIN(want, r->message);
    want = GUS_MAX(want, 1);
    if (r->whole == 0) {
        r->whole = mem_alloc((u16)want);
        if (r->whole == 0)
            return GE_NOMEM;
    } else if (need > mem_size(r->whole) &&
               mem_resize(r->whole, (u16)want) != GE_OK &&
               mem_resize(r->whole, (u16)need) != GE_OK) {
        return GE_NOMEM;
    }
    if (r->len > 0) {
        memcpy((u8 *)mem_lock(r->whole) + r->have_all, r->buf, r->len);
        mem_unlock(r->whole);
    }
    r->have_all = (u16)need;
    return GE_OK;
}

/* A frame is complete. 1: with it a message is. */
static int frame_done(LkReader *r, LkRaw *m)
{
    const u8 kind = (u8)(r->head[0] & ~LK_MORE), more = r->head[0] & LK_MORE;
    int rc;

    r->nhead = r->ready = 0;
    /* A protection opens this frame here: head and payload are as they came. */
    m->kind = kind;
    m->channel = r->head[1];
    m->p = r->buf;
    m->n = r->len;
    if (r->kind == 0 && !more)
        return 1;
    if (r->kind != 0 && r->channel != m->channel)   /* one comes between */
        return more ? GE_FORMAT : 1;
    if (r->kind != 0 && r->kind != kind)
        return GE_FORMAT;
    r->kind = kind;
    r->channel = m->channel;
    rc = append(r);
    if (rc != GE_OK || more)
        return rc;
    m->p = (const u8 *)mem_lock(r->whole);
    m->n = r->have_all;
    r->locked = 1;
    return 1;
}

int lk_read(LkReader *r, const u8 *p, u16 n, u16 *used, LkRaw *m)
{
    u16 k;
    int rc;

    *used = 0;
    lk_read_done(r);
    if (r->rc != GE_OK)
        return r->rc;
    for (;;) {
        if (!r->ready) {
            if (*used == n)
                return 0;
            rc = head_byte(r, p[(*used)++]);
            r->have = 0;
        } else {
            k = GUS_MIN((u16)(r->len - r->have), (u16)(n - *used));
            if (k > 0)
                memcpy(r->buf + r->have, p + *used, k);
            r->have = (u16)(r->have + k);
            *used = (u16)(*used + k);
            if (r->have < r->len)
                return 0;
            rc = frame_done(r, m);
        }
        if (rc == 1)
            return 1;
        if (rc != GE_OK) {
            drop(r);
            r->rc = (i16)rc;
            return rc;
        }
    }
}
