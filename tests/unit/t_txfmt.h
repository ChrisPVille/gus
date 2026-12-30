/* t_txfmt.h -- shared by the tests of the file formats: documents from and
 * to strings, and a readable form of a document's contents. */
#ifndef T_TXFMT_H
#define T_TXFMT_H

#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gusio.h"
#include "gustext.h"
#include "gtest.h"

#define F_BUF 20000

static u8 f_out[F_BUF];     /* what was saved last */
static u16 f_len;
static char f_dump[6000];
static u32 f_seed = 1;

/* A number from 0 to n - 1 (n <= 32767). */
static u16 f_rnd(u16 n)
{
    f_seed = f_seed * 1103515245UL + 12345;
    return (u16)(((u16)(f_seed >> 16) & 0x7FFF) % n);
}

/* The document as text: for each paragraph its style's name, the other
 * paragraph bits in hex if there are any, a colon and the characters, with
 * <hex> where their attributes change. A tab shows as "~t". */
/* A '!' where a note or field begins directly behind another. */
static const char *f_show(const TxDoc *d)
{
    char *q = f_dump, *stop = f_dump + sizeof f_dump - 40;
    u32 pos, end;
    u16 a, was;
    u8 c;

    for (pos = 0; pos < tx_len(d->text) && q < stop; pos = end + 1) {
        end = tx_para_end(d->text, pos);
        a = tx_attr(d->text, end);
        q += gus_fmt(q, 20, "%s", tx_style_name(d, a & TXP_STYLE));
        if (a & ~TXP_STYLE)
            q += gus_fmt(q, 10, "/%x", (unsigned)(a & ~TXP_STYLE));
        *q++ = ':';
        for (was = 0; pos < end && q < stop; pos++) {
            a = tx_attr(d->text, pos);
            if (a & (was << 3) & TXA_FIRST)
                *q++ = '!';
            a &= (u16)~TXA_FIRST;
            if (a != was)
                q += gus_fmt(q, 10, "<%x>", (unsigned)a);
            was = a;
            c = tx_char(d->text, pos);
            if (c == '\t')
                *q++ = '~';
            *q++ = (char)(c == '\t' ? 't' : c);
        }
        *q++ = '\n';
    }
    *q = '\0';
    return f_dump;
}

static int f_ok(const TxDoc *d)
{
    return tx_check(d->text) == GE_OK && mem_locks() == 0;
}

/* Loaders and savers under one shape: x is reflow, width or nothing. */
typedef int (*FLoad)(TxDoc **d, IoRd *r, int x);
typedef int (*FSave)(const TxDoc *d, IoWr *w, int x, int crlf);

static int f_load(FLoad load, TxDoc **d, const void *s, u16 n, int x)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)s, n);
    return load(d, &r, x);
}

static int f_save(FSave save, const TxDoc *d, int x, int crlf)
{
    IoWr w;
    int rc;

    io_wr_mem(&w, f_out, F_BUF - 1);
    rc = save(d, &w, x, crlf);
    f_len = w.len;
    f_out[f_len] = 0;
    return rc;
}

#endif
