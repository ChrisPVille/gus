/* txtxt.c -- plain text files. */
#include "tx_fmt.h"

#define PIECE 256U

/* What reading needs. */
typedef struct Text {
    TxBld b;
    u8 piece[PIECE];        /* of a line */
} Text;

static int blank(u8 c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

/* Every line is a paragraph. */
static int load_lines(Text *t, IoRd *r)
{
    u16 n;
    int rc, open = 0;

    while (t->b.rc == GE_OK && (rc = tx_line_read(r, t->piece, PIECE, &n)) >= 0) {
        tx_bld_text(&t->b, t->piece, n, 0);
        open = rc == 0;
        if (!open)
            tx_bld_mark(&t->b, 0);
    }
    if (open)
        tx_bld_mark(&t->b, 0);
    return io_rd_err(r);
}

/* Lines run on until a blank one. Blanks around the ends of lines go; a
 * piece of a very long line is a line of its own for that purpose, except
 * that no space comes between it and the next. */
static int load_flowing(Text *t, IoRd *r)
{
    u16 i, n, m;
    int rc, open = 0;       /* the paragraph has text */
    int inside = 0;         /* this piece continues a line */
    int gap = 0;            /* a space is due before the next text */

    while (t->b.rc == GE_OK && (rc = tx_line_read(r, t->piece, PIECE, &n)) >= 0) {
        for (i = 0; i < n && blank(t->piece[i]); i++)
            ;
        for (m = n; m > i && blank(t->piece[m - 1]); m--)
            ;
        if (m > i) {
            if (open && (gap || !inside || i > 0))
                tx_bld_text(&t->b, (const u8 *)" ", 1, 0);
            tx_bld_text(&t->b, t->piece + i, (u16)(m - i), 0);
            open = 1;
            gap = m < n;
        } else if (rc == 1 && !inside) {
            if (open)
                tx_bld_mark(&t->b, 0);
            open = 0;
        } else {
            gap = 1;
        }
        inside = rc == 0;
    }
    if (open)
        tx_bld_mark(&t->b, 0);
    return io_rd_err(r);
}

int tx_txt_load(TxDoc **out, IoRd *r, int reflow)
{
    Text *t = (Text *)mem_palloc(sizeof *t);
    int rc;

    *out = NULL;
    if (t == NULL)
        return GE_NOMEM;
    rc = tx_bld_begin(&t->b);
    if (rc == GE_OK) {
        io_rd_import(r);
        rc = reflow ? load_flowing(t, r) : load_lines(t, r);
        rc = tx_bld_end(&t->b, rc, out);
    }
    mem_pfree(t);
    return rc;
}

/* Writes the characters [from, to), none of them a mark. */
static void put_range(const TxStore *t, IoWr *w, u32 from, u32 to)
{
    u8 piece[128];
    u16 n;

    while (from < to) {
        n = tx_read(t, from, piece, (u16)GUS_MIN(to - from, sizeof piece));
        io_write(w, piece, n);
        from += n;
    }
}

static void save_wrapped(const TxStore *t, IoWr *w, u16 width, int crlf)
{
    u32 pos = 0, next, end;
    u16 cells;

    while (pos < tx_len(t) && io_wr_err(w) == GE_OK) {
        next = tx_wrap_line(t, pos, width, width, &cells);
        end = next;
        if (tx_char(t, end - 1) == '\n')
            end--;
        while (end > pos && blank(tx_char(t, end - 1)))
            end--;
        put_range(t, w, pos, end);
        tx_put_eol(w, crlf);
        pos = next;
    }
}

static void save_lines(const TxStore *t, IoWr *w, int crlf)
{
    TxWalk k;
    const u8 *q;

    tx_walk_begin(&k, t);
    while (tx_walk_fill(&k) && io_wr_err(w) == GE_OK) {
        q = tx_scan_byte(k.p, k.p + k.n, '\n');
        tx_put(w, k.p, (u16)(q - k.p));
        tx_walk_take(&k, (u16)(q - k.p));
        if (k.n > 0) {
            tx_put_eol(w, crlf);
            tx_walk_take(&k, 1);
        }
    }
    tx_walk_drop(&k);
}

int tx_txt_save(const TxDoc *d, IoWr *w, int width, int crlf)
{
    io_wr_export(w);
    if (width > 0)
        save_wrapped(d->text, w, (u16)width, crlf);
    else
        save_lines(d->text, w, crlf);
    return io_flush(w);
}
