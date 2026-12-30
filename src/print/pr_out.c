/* pr_out.c -- numbers and strings in PostScript and PDF syntax; arrays that
 * grow. */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

/* Three digits of v < 1000. Counting is faster than dividing on the 68010
 * and the 8086. */
static void digits(char *d, u16 v)
{
    char c = '0';

    while (v >= 100) {
        v = (u16)(v - 100);
        c++;
    }
    d[0] = c;
    c = '0';
    while (v >= 10) {
        v = (u16)(v - 10);
        c++;
    }
    d[1] = c;
    d[2] = (char)('0' + v);
}

u16 pr_fix(char *buf, PrLen v)
{
    char *p = buf;
    char d[3];
    u32 a = v < 0 ? (u32)0 - (u32)v : (u32)v;
    u32 q = a / 1000;
    u16 pt = (u16)GUS_MIN(q, 65535UL);
    u16 frac = (u16)((u16)a - (u16)(pt * 1000U));       /* modulo 65536 */
    u16 i = 0;

    if (v < 0)
        *p++ = '-';
    if (pt >= 1000) {
        p += gus_utoa(pt / 1000, p);
        pt %= 1000;
    } else {                    /* no leading zeros */
        i = (u16)(pt >= 100 ? 0 : pt >= 10 ? 1 : 2);
    }
    digits(d, pt);
    while (i < 3)
        *p++ = d[i++];
    if (frac != 0) {
        *p++ = '.';
        digits(p, frac);
        p += 3;
        while (p[-1] == '0')
            p--;
    }
    return (u16)(p - buf);
}

void pr_put_fix(IoWr *w, PrLen v)
{
    char buf[17];
    u16 n = pr_fix(buf, v);

    buf[n++] = ' ';
    io_write(w, buf, n);
}

/* Bytes of a string that are written as they are. */
static int is_plain(u8 c)
{
    return (u8)(c - 32) < 95 && c != '\\' && (c & 0xFE) != '(';
}

u16 pr_short_string(char *buf, const u8 *s, u16 n)
{
    const u8 *e = s + n;
    char *d = buf;
    u8 c;

    if (n > PR_SHORT)
        return 0;
    *d++ = '(';
    while (s < e) {
        c = *s++;
        if (!is_plain(c))
            return 0;
        *d++ = (char)c;
    }
    *d++ = ')';
    return (u16)(d - buf);
}

int pr_grow(MemH *h, u16 *have, u16 need, u16 cap, u16 unit)
{
    u16 size = GUS_MAX(*have, 16);
    u8 *p;
    int err;

    if (need <= *have)
        return GE_OK;
    if (need > cap)
        return GE_TOOBIG;
    while (size < need)
        size = (u16)(size * 2);
    size = GUS_MIN(size, cap);
    if (*h == 0) {
        *h = mem_alloc((u16)(size * unit));
        err = *h != 0 ? GE_OK : GE_NOMEM;
    } else {
        err = mem_resize(*h, (u16)(size * unit));
    }
    if (err != GE_OK)
        return err;
    p = (u8 *)mem_lock(*h) + (u16)(*have * unit);
    memset(p, 0, (u16)((u16)(size - *have) * unit));
    mem_unlock(*h);
    *have = size;
    return GE_OK;
}

/* Longest piece of a string on one line; the DSC allow 255 characters. */
#define PIECE 180

static void put_string(IoWr *w, const u8 *s, u16 n, int doc)
{
    u16 k, col = 0;
    u8 c;

    io_putc(w, '(');
    while (n > 0) {
        if (col >= PIECE) {
            io_write(w, "\\\n", 2);
            col = 0;
        }
        for (k = 0; k < n && k < PIECE - col && is_plain(s[k]); k++)
            ;
        if (k > 0) {
            io_write(w, s, k);
        } else {
            k = 1;
            c = doc ? pr_char_pdfdoc(*s) : *s;
            if (c == '(' || c == ')' || c == '\\') {
                io_putc(w, '\\');
                io_putc(w, c);
            } else if (is_plain(c)) {
                io_putc(w, c);
            } else if (c < 128) {
                io_putc(w, ' ');
            } else if (!doc && (c == 0x81 || c == 0x8D || c == 0x8F ||
                                c == 0x90 || c == 0x9D)) {
                io_putc(w, '?');
            } else {
                io_putc(w, '\\');
                io_putc(w, '0' + (c >> 6));
                io_putc(w, '0' + ((c >> 3) & 7));
                io_putc(w, '0' + (c & 7));
                col = (u16)(col + 3);
            }
        }
        s += k;
        n = (u16)(n - k);
        col = (u16)(col + k);
    }
    io_putc(w, ')');
}

void pr_put_string(IoWr *w, const u8 *s, u16 n)
{
    put_string(w, s, n, 0);
}

void pr_put_doc_string(IoWr *w, const u8 *s, u16 n)
{
    put_string(w, s, n, 1);
}
