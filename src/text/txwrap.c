/* txwrap.c -- breaking paragraphs into screen lines, and words. */
#include "tx_int.h"
#include "guscore.h"
#include "guschar.h"
#include <string.h>

#define AHEAD 128U          /* characters read at a time */
#define BEHIND 32U          /* the same, going backwards */

u32 tx_wrap_line(const TxStore *t, u32 from, u16 first_width, u16 width,
                 u16 *cells)
{
    u8 buf[AHEAD];
    const u8 *p, *stop;
    u32 base, brk = 0;          /* position of buf; of the last word */
    u16 i, n, k;
    u16 col = 0;                /* cells so far */
    u16 used = 0;               /* cells up to the last word's end */
    u16 brk_used = 0;           /* the same before the word at brk */
    int blank = 0;              /* the last character was a space or tab */
    u8 ch;

    *cells = 0;
    if (from >= tx_len(t))
        return tx_len(t);
    /* Start one character early to see whether a paragraph starts here. */
    i = (u16)(from > 0);
    base = from - i;
    n = tx_read(t, base, buf, AHEAD);
    if (i == 0 || buf[0] == '\n')
        width = first_width;
    if (width == 0)
        width = 1;
    for (;;) {
        if (i == n) {
            base += n;
            n = tx_read(t, base, buf, AHEAD);
            i = 0;
        }
        ch = buf[i];
        if (ch == '\n') {
            *cells = used;
            return base + i + 1;
        }
        if (ch == ' ' || ch == '\t') {
            /* Blanks never start a new line: they may hang over the edge. */
            if (col < width)
                col = (u16)(ch == '\t' ? (col | 7) + 1 : col + 1);
            blank = 1;
            i++;
            continue;
        }
        if (blank) {
            brk = base + i;
            brk_used = used;
            blank = 0;
        }
        if (col >= width) {
            if (brk == 0) {         /* a word longer than the line */
                *cells = used;
                return base + i;
            }
            *cells = brk_used;
            return brk;
        }
        /* The rest of the word, as far as it fits. */
        k = (u16)(width - col);
        k = (u16)GUS_MIN(k, n - i);
        p = buf + i;
        stop = p + k;
        do
            p++;
        while (p < stop && *p > ' ');
        k = (u16)(p - (buf + i));
        i = (u16)(i + k);
        col = (u16)(col + k);
        used = col;
    }
}

u32 tx_tag_edge(const TxStore *t, u32 pos, int right)
{
    u8 buf[2 * (CH_TAG - 2)];
    const u16 at = (u16)GUS_MIN(pos, CH_TAG - 2);
    const u16 n = tx_read(t, pos - at, buf, sizeof buf);
    u16 from, to;

    if (at == 0 || memchr(buf, '{', at) == NULL)        /* as it nearly always is */
        return pos;
    from = ch_tag_in(buf, n, at, &to);
    return pos - at + (right ? to : from);
}

/* ---- words ----
 * A word is a run of letters, digits, '_', '\'', bytes above 127 and tags of
 * characters, {u+0141}, or a run of other visible characters. Blanks and
 * paragraph marks separate. */

static int word_class(u8 ch)
{
    if (ch <= ' ')
        return 0;
    if (gus_isalnum(ch) || ch == '_' || ch == '\'' || ch >= 128)
        return 1;
    return 2;
}

static int class_at(const TxStore *t, u32 pos, u8 ch)
{
    const int k = word_class(ch);

    pos += ch == '{';
    return k == 2 && tx_tag_edge(t, pos, 0) != pos ? 1 : k;
}

u32 tx_word_start(const TxStore *t, u32 pos)
{
    u8 buf[BEHIND];
    u16 n;
    int cls = 0, k;

    if (pos >= tx_len(t))
        pos = tx_len(t) - 1;
    pos++;                          /* now one past the character to test */
    while (pos > 0) {
        n = (u16)GUS_MIN(pos, BEHIND);
        n = tx_read(t, pos - n, buf, n);
        for (; n > 0; n--, pos--) {
            k = class_at(t, pos - 1, buf[n - 1]);
            if (cls == 0)
                cls = k;
            else if (k != cls)
                return pos;
        }
    }
    return 0;
}

u32 tx_word_next(const TxStore *t, u32 pos)
{
    u8 buf[BEHIND];
    u16 i, n;
    int cls = -1, k;

    while ((n = tx_read(t, pos, buf, BEHIND)) > 0) {
        for (i = 0; i < n; i++, pos++) {
            k = class_at(t, pos, buf[i]);
            if (cls < 0)
                cls = k;
            if (k != 0 && k != cls)
                return pos;
            if (k == 0)
                cls = 0;
        }
    }
    return tx_len(t) - 1;
}
