/* pr_pdfx.c -- links, destinations and the outline of a PDF file (PR-19).
 *
 * The links of a page are kept until its page object is written; they name
 * their destinations (/d12), which the dictionary /Dests of the catalog
 * resolves. So a link may come before its destination. Destinations and
 * headings are kept to the end: 4 bytes for each number up to the highest
 * one, and 12 bytes and the text for each heading. What finds no memory or no
 * room any more (some 1,500 links on a page, 2,700 headings) is left out. */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

typedef struct Link {
    PrLen x0, y0, x1, y1;       /* as PDF has them */
    u32 dest;
} Link;

typedef struct Dest {
    u16 page;                   /* + 1, 0: not defined */
    u16 y;                      /* points from the foot */
} Dest;

/* Headings are numbered from 1; 0 is none, or the outline itself. */
typedef struct Head {
    u16 page, y;
    u16 parent, prev;
    u16 text;                   /* offset */
    u8 len, level;
} Head;

#define BYTES_MAX 32000U

void pr_pdfx_free(PrPdfX *x)
{
    mem_free(x->link.h);
    mem_free(x->dest.h);
    mem_free(x->head.h);
    mem_free(x->text.h);
    memset(x, 0, sizeof *x);
}

/* Makes room for n entries of the size; 0 if there is none. */
static int room(PrArray *a, u16 n, u16 size)
{
    return pr_grow(&a->h, &a->have, n, (u16)(BYTES_MAX / size), size) ==
        GE_OK;
}

static u16 points(PrLen y)
{
    return (u16)(GUS_MAX(y, 0L) / 1000);
}

static void add_head(PrPdfX *x, const PrMark *m, u16 page, u16 y)
{
    Head *h;
    u8 *t;
    u8 level = (u8)GUS_MIN(m->id, (u16)(x->level + 1));
    u16 i, n = m->len;

    if (n == 0 || !room(&x->head, (u16)(x->head.n + 1), sizeof(Head)) ||
        !room(&x->text, (u16)(x->text.n + n), 1))
        return;
    t = (u8 *)mem_lock(x->text.h) + x->text.n;
    for (i = 0; i < n; i++)
        t[i] = m->text[i];
    mem_unlock(x->text.h);
    h = (Head *)mem_lock(x->head.h) + x->head.n;
    h->page = page;
    h->y = y;
    h->level = level;
    h->len = (u8)n;
    h->text = x->text.n;
    h->parent = x->last[level - 1];
    h->prev = x->last[level];
    mem_unlock(x->head.h);
    x->text.n = (u16)(x->text.n + n);
    x->head.n++;
    x->last[level] = x->head.n;
    for (i = (u16)(level + 1); i <= PR_LEVELS; i++)
        x->last[i] = 0;
    x->level = level;
}

int pr_pdfx_mark(PrPdfX *x, const PrMark *m, u16 page, PrLen height)
{
    Link *l;
    Dest *d;
    /* A little above, so that the line is seen in full. */
    const u16 y = (u16)(points(height - m->y0) + 2);

    switch (m->kind) {
    case PR_M_LINK:
        if (!room(&x->link, (u16)(x->link.n + 1), sizeof(Link)))
            break;
        l = (Link *)mem_lock(x->link.h) + x->link.n++;
        l->x0 = m->x0;
        l->y0 = height - m->y1;
        l->x1 = m->x1;
        l->y1 = height - m->y0;
        l->dest = m->id;
        mem_unlock(x->link.h);
        break;
    case PR_M_DEST:
        if (!room(&x->dest, (u16)(m->id + 1), sizeof(Dest)))
            break;
        d = (Dest *)mem_lock(x->dest.h) + m->id;
        if (d->page == 0) {
            d->page = (u16)(page + 1);
            d->y = y;
        }
        mem_unlock(x->dest.h);
        x->dest.n = GUS_MAX(x->dest.n, (u16)(m->id + 1));
        break;
    default:
        add_head(x, m, page, y);
        break;
    }
    return GE_OK;
}

int pr_pdfx_links(PrOut *o, PrPdfX *x, u16 most)
{
    const Link *l;

    if (x->link.n == 0)
        return GE_OK;
    if (x->linked == 0)
        IO_PUT_CODE(o->w, "/Annots[\n");
    l = (const Link *)mem_lock(x->link.h) + x->linked;
    for (; x->linked < x->link.n && most > 0; x->linked++, l++, most--) {
        IO_PUT_CODE(o->w, "<</Type/Annot/Subtype/Link/Border[0 0 0]/Rect[");
        pr_put_fix(o->w, l->x0);
        pr_put_fix(o->w, l->y0);
        pr_put_fix(o->w, l->x1);
        pr_put_fix(o->w, l->y1);
        io_printf(o->w, "]/Dest/d%lu>>\n", (unsigned long)l->dest);
    }
    mem_unlock(x->link.h);
    if (x->linked < x->link.n)
        return GE_BUSY;
    io_putc(o->w, ']');
    x->link.n = x->linked = 0;
    return io_wr_err(o->w);
}

/* ---- the end of the file ---- */

static void put_place(IoWr *w, u16 page, u16 y)
{
    io_printf(w, "[%u 0 R/XYZ null %u null]", (unsigned)pr_pdf_page_obj(page),
              (unsigned)y);
}

static void put_ref(IoWr *w, const char *key, u16 obj)
{
    io_printf(w, "/%s %u 0 R", key, (unsigned)obj);
}

/* Heading number i. They come from the last to the first: by then the one
 * after it and its children are known. */
static int put_head(PrOut *o, PrPdfX *x, u16 i)
{
    IoWr *w = o->w;
    Head h;
    int err;

    memcpy(&h, (const Head *)mem_lock(x->head.h) + (i - 1), sizeof h);
    mem_unlock(x->head.h);
    err = pr_pdf_obj(o, (u16)(x->root + i));
    if (err != GE_OK)
        return err;
    IO_PUT_CODE(w, "<</Title");
    pr_put_doc_string(w, (const u8 *)mem_lock(x->text.h) + h.text, h.len);
    mem_unlock(x->text.h);
    put_ref(w, "Parent", (u16)(x->root + h.parent));
    if (h.prev != 0)
        put_ref(w, "Prev", (u16)(x->root + h.prev));
    if (x->next[h.level] != 0)
        put_ref(w, "Next", (u16)(x->root + x->next[h.level]));
    if (x->next[h.level + 1] != 0) {    /* children, not shown at first */
        put_ref(w, "First", (u16)(x->root + x->next[h.level + 1]));
        put_ref(w, "Last", (u16)(x->root + x->final[h.level + 1]));
        io_printf(w, "/Count -%u", (unsigned)x->count[h.level + 1]);
    }
    io_puts(w, "/Dest");
    put_place(w, h.page, h.y);
    IO_PUT_CODE(w, ">>\nendobj\n");
    x->next[h.level] = i;
    if (x->final[h.level] == 0)
        x->final[h.level] = i;
    x->count[h.level]++;
    x->next[h.level + 1] = x->final[h.level + 1] = x->count[h.level + 1] = 0;
    return io_wr_err(w);
}

static int put_dests(PrOut *o, PrPdfX *x, u16 most)
{
    const Dest *d = (const Dest *)mem_lock(x->dest.h);

    for (; x->at < x->dest.n && most > 0; x->at++) {
        if (d[x->at].page == 0)
            continue;
        io_printf(o->w, "/d%u", (unsigned)x->at);
        put_place(o->w, (u16)(d[x->at].page - 1), d[x->at].y);
        io_putc(o->w, '\n');
        most--;
    }
    mem_unlock(x->dest.h);
    return x->at < x->dest.n ? GE_BUSY : io_wr_err(o->w);
}

int pr_pdfx_end(PrOut *o, PrPdfX *x, u16 *count, u16 most)
{
    int err = GE_OK;

    if (x->head.n > 0 && x->root == 0) {
        x->root = *count;
        x->at = x->head.n;
        *count = (u16)(*count + x->head.n + 1);
    }
    if (x->root != 0 && !x->outlined) {
        for (; x->at > 0 && most > 0 && err == GE_OK; x->at--, most--)
            err = put_head(o, x, x->at);
        if (err != GE_OK || x->at > 0)
            return err != GE_OK ? err : GE_BUSY;
        err = pr_pdf_obj(o, x->root);
        if (err != GE_OK)
            return err;
        IO_PUT_CODE(o->w, "<</Type/Outlines");
        put_ref(o->w, "First", (u16)(x->root + x->next[1]));
        put_ref(o->w, "Last", (u16)(x->root + x->final[1]));
        io_printf(o->w, "/Count %u>>\nendobj\n", (unsigned)x->count[1]);
        x->outlined = 1;
        x->at = 0;
        return GE_BUSY;
    }
    if (x->dest.n == 0)
        return io_wr_err(o->w);
    if (x->dests == 0) {
        x->dests = (*count)++;
        x->at = 0;
        err = pr_pdf_obj(o, x->dests);
        if (err != GE_OK)
            return err;
        io_puts(o->w, "<<");
    }
    err = put_dests(o, x, most);
    if (err != GE_OK)
        return err;
    IO_PUT_CODE(o->w, ">>\nendobj\n");
    return io_wr_err(o->w);
}

void pr_pdfx_catalog(PrOut *o, const PrPdfX *x)
{
    if (x->root != 0) {
        put_ref(o->w, "Outlines", x->root);
        IO_PUT_CODE(o->w, "/PageMode/UseOutlines");
    }
    if (x->dests != 0)
        put_ref(o->w, "Dests", x->dests);
}
