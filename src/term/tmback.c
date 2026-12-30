/* tmback.c -- the lines that have scrolled off Term's screen. A line is kept
 * as: length of the whole (2 bytes), number of characters, runs of (count,
 * mono, color), characters. */
#include "term_int.h"
#include <string.h>

void tm_back_init(TmBack *b)
{
    memset(b, 0, sizeof *b);
    b->most = (u8)(os_names_83() ? 16 : TM_BLOCKS);
}

void tm_back_free(TmBack *b)
{
    int i;

    for (i = 0; i < TM_BLOCKS; i++)
        mem_free(b->h[i]);
    tm_back_init(b);
}

static void drop_first(TmBack *b)
{
    b->total = (u16)(b->total - b->lines[b->first]);
    b->lines[b->first] = 0;
    b->first = (u8)((b->first + 1) % b->most);
    b->n--;
}

/* A block for the next line. 0: there is none. */
static MemH new_block(TmBack *b)
{
    int i = (b->first + b->n) % b->most;

    if (b->n == b->most) {
        i = b->first;                   /* its memory is used again */
        drop_first(b);
    } else if (b->h[i] == 0) {
        b->h[i] = mem_alloc(TM_BLOCK);
        if (b->h[i] == 0 && b->n > 1) {
            b->h[i] = b->h[b->first];
            b->h[b->first] = 0;
            drop_first(b);
            /* The ring goes on behind the last one: that is i. */
        }
        if (b->h[i] == 0)
            return 0;
    }
    b->lines[i] = 0;
    b->used = 0;
    b->n++;
    return b->h[i];
}

static int plain(const ScrCell *c)
{
    return c->ch == ' ' && c->mono == 0 && (c->color & 0x70) == 0;
}

void tm_back_add(TmBack *b, const ScrCell *row, u16 cols)
{
    u16 n = cols, i, k, need, runs = 0;
    MemH h;
    u8 *p;

    while (n > 0 && plain(row + n - 1))
        n--;
    for (i = 0; i < n; i++)
        if (i == 0 || row[i].mono != row[i - 1].mono ||
            row[i].color != row[i - 1].color)
            runs++;
    need = (u16)(3 + 3 * runs + n);
    if (b->n == 0 || b->used + need > TM_BLOCK) {
        h = new_block(b);
        if (h == 0)
            return;
    } else {
        h = b->h[(b->first + b->n - 1) % b->most];
    }
    p = (u8 *)mem_lock(h) + b->used;
    gus_put16(p, need);
    p[2] = (u8)n;
    p += 3;
    for (i = 0; i < n; i = k) {
        for (k = i; k < n && row[k].mono == row[i].mono &&
             row[k].color == row[i].color; k++)
            ;
        *p++ = (u8)(k - i);
        *p++ = row[i].mono;
        *p++ = row[i].color;
    }
    for (i = 0; i < n; i++)
        *p++ = row[i].ch;
    mem_unlock(h);
    b->used = (u16)(b->used + need);
    b->lines[(b->first + b->n - 1) % b->most]++;
    b->total++;
}

void tm_back_get(const TmBack *b, u16 i, ScrCell *out, u16 cols)
{
    int k = b->first;
    const u8 *p, *text;
    u16 n, x = 0, left = 0;

    for (; i >= b->lines[k]; k = (k + 1) % b->most)
        i = (u16)(i - b->lines[k]);
    p = (const u8 *)mem_lock(b->h[k]);
    for (; i > 0; i--)
        p += gus_get16(p);
    n = p[2];
    p += 3;
    for (text = p, x = 0; x < n; text += 3)
        x = (u16)(x + text[0]);
    for (x = 0; x < cols; x++, out++) {
        if (x < n) {
            if (left == 0) {
                left = p[0];
                p += 3;
            }
            left--;
            out->ch = text[x];
            out->mono = p[-2];
            out->color = p[-1];
        } else {
            out->ch = ' ';
            out->mono = 0;
            out->color = 0x07;
        }
    }
    mem_unlock(b->h[k]);
}
