/* pr_pdf.c -- PDF 1.4 driver (PR-5) with the base fonts, not embedded.
 *
 * Objects: 1 catalog, 2 page tree, 3 info, 4 resources, 5..17 fonts (those
 * in use), then three per page: page, contents, length of the contents.
 * Everything is written in one go; only the object offsets are kept, in
 * blocks of OFFS_PER_BLOCK that are allocated as the document grows.
 */
#include "pr_int.h"
#include "guscore.h"

#define OBJ_CATALOG 1
#define OBJ_PAGES 2
#define OBJ_INFO 3
#define OBJ_RES 4
#define OBJ_FONT 5
#define OBJ_FIRST (OBJ_FONT + PR_NFONTS)
#define PER_PAGE 3

#define OFFS_PER_BLOCK 512U
#define MAX_BLOCKS 64           /* 10,900 pages */

typedef struct PdfState {
    MemH offs[MAX_BLOCKS];
    u16 pages;
    u16 used;                   /* bit per font */
    u32 start;                  /* of the current content stream */
    PrLen x, y;                 /* start of the last text in this BT */
    PrLen size, rule;           /* current font size and line width */
    int font;                   /* -1: none selected on this page */
    u8 in_text;                 /* between BT and ET */
} PdfState;

void pr_pdf_drop(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    u16 i;

    if (s == NULL)
        return;
    for (i = 0; i < MAX_BLOCKS; i++) {
        mem_free(s->offs[i]);
        s->offs[i] = 0;
    }
}

/* Records where object n starts and writes its first line. */
static int begin_obj(PrOut *o, u16 n)
{
    PdfState *s = (PdfState *)o->state;
    u16 b = (u16)(n / OFFS_PER_BLOCK);
    u32 *p;

    if (b >= MAX_BLOCKS)
        return GE_TOOBIG;
    if (s->offs[b] == 0) {
        s->offs[b] = mem_calloc((u16)(OFFS_PER_BLOCK * sizeof(u32)));
        if (s->offs[b] == 0)
            return GE_NOMEM;
    }
    p = (u32 *)mem_lock(s->offs[b]);
    p[n % OFFS_PER_BLOCK] = io_wr_tell(o->w);
    mem_unlock(s->offs[b]);
    io_printf(o->w, "%u 0 obj\n", (unsigned)n);
    return io_wr_err(o->w);
}

static int pdf_begin_doc(PrOut *o)
{
    PdfState *s = (PdfState *)mem_pcalloc(sizeof(PdfState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    /* The comment with high bytes marks the file as binary. */
    io_puts(o->w, "%PDF-1.4\n%\342\343\317\323\n");
    return io_wr_err(o->w);
}

static int pdf_begin_page(PrOut *o, u16 number)
{
    PdfState *s = (PdfState *)o->state;
    u32 obj = OBJ_FIRST + (u32)s->pages * PER_PAGE;
    u16 n = (u16)obj;
    int err;

    if (obj + PER_PAGE > (u32)OFFS_PER_BLOCK * MAX_BLOCKS)
        return GE_TOOBIG;
    err = begin_obj(o, n);
    if (err != GE_OK)
        return err;
    io_printf(o->w, "<</Type/Page/Parent %d 0 R/Contents %u 0 R>>\nendobj\n",
              OBJ_PAGES, (unsigned)(n + 1));
    err = begin_obj(o, (u16)(n + 1));
    if (err != GE_OK)
        return err;
    io_printf(o->w, "<</Length %u 0 R>>\nstream\n", (unsigned)(n + 2));
    s->start = io_wr_tell(o->w);
    s->font = -1;
    s->rule = -1;
    s->in_text = 0;
    return io_wr_err(o->w);
}

static int pdf_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                    const u8 *t, u16 n)
{
    PdfState *s = (PdfState *)o->state;
    IoWr *w = o->w;
    char buf[PR_SHORT + 40];
    u16 k, len;

    if (n == 0)
        return GE_OK;
    y = o->page->height - y;
    if (!s->in_text) {
        io_write(w, "BT\n", 3);
        s->in_text = 1;
        s->x = s->y = 0;
    }
    if (font != s->font || size != s->size) {
        io_printf(w, "/F%d ", font);
        pr_put_fix(w, size);
        io_write(w, "Tf\n", 3);
        s->font = font;
        s->size = size;
        s->used |= (u16)(1U << font);
    }
    k = pr_fix(buf, x - s->x);  /* Td moves from the last start */
    buf[k++] = ' ';
    k = (u16)(k + pr_fix(buf + k, y - s->y));
    buf[k++] = ' ';
    buf[k++] = 'T';
    buf[k++] = 'd';
    s->x = x;
    s->y = y;
    len = pr_short_string(buf + k, t, n);
    k = (u16)(k + len);
    if (len == 0) {
        io_write(w, buf, k);
        pr_put_string(w, t, n);
        k = 0;
    }
    buf[k++] = 'T';
    buf[k++] = 'j';
    buf[k++] = '\n';
    io_write(w, buf, k);
    return io_wr_err(w);
}

static void end_text(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;

    if (s->in_text)
        io_write(o->w, "ET\n", 3);
    s->in_text = 0;
}

static int pdf_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                    PrLen width)
{
    PdfState *s = (PdfState *)o->state;
    PrLen h = o->page->height;

    end_text(o);
    if (width != s->rule) {
        pr_put_fix(o->w, width);
        io_write(o->w, "w\n", 2);
        s->rule = width;
    }
    pr_put_fix(o->w, x0);
    pr_put_fix(o->w, h - y0);
    io_write(o->w, "m ", 2);
    pr_put_fix(o->w, x1);
    pr_put_fix(o->w, h - y1);
    io_write(o->w, "l S\n", 4);
    return io_wr_err(o->w);
}

static int pdf_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    PdfState *s = (PdfState *)o->state;
    int i;

    end_text(o);
    if (width > 0 && width != s->rule) {
        pr_put_fix(o->w, width);
        io_write(o->w, "w\n", 2);
        s->rule = width;
    }
    pr_put_fix(o->w, (100 - grey) * 10L);
    io_write(o->w, "g ", 2);
    for (i = 0; i < 2 * n; i += 2) {
        pr_put_fix(o->w, xy[i]);
        pr_put_fix(o->w, o->page->height - xy[i + 1]);
        io_write(o->w, i == 0 ? "m " : "l ", 2);
        if (i % 16 == 14)
            io_putc(o->w, '\n');
    }
    /* Text and rules are black. */
    io_puts(o->w, width > 0 ? "b 0 g\n" : "h f 0 g\n");
    return io_wr_err(o->w);
}

static int pdf_end_page(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    u32 len;
    int err;

    end_text(o);
    len = io_wr_tell(o->w) - s->start;
    io_puts(o->w, "endstream\nendobj\n");
    err = begin_obj(o, (u16)(OBJ_FIRST + s->pages * PER_PAGE + 2));
    if (err != GE_OK)
        return err;
    io_put_u32(o->w, len);
    io_puts(o->w, "\nendobj\n");
    s->pages++;
    return io_wr_err(o->w);
}

/* The page tree: one flat list. */
static int put_pages(PrOut *o)
{
    const PdfState *s = (const PdfState *)o->state;
    IoWr *w = o->w;
    u16 i;
    int err = begin_obj(o, OBJ_PAGES);

    if (err != GE_OK)
        return err;
    io_printf(w, "<</Type/Pages/Count %u/Resources %d 0 R/MediaBox[0 0 ",
              (unsigned)s->pages, OBJ_RES);
    pr_put_fix(w, o->page->width);
    pr_put_fix(w, o->page->height);
    io_puts(w, "]\n/Kids[");
    for (i = 0; i < s->pages; i++)
        io_printf(w, "%u 0 R%c", (unsigned)(OBJ_FIRST + i * PER_PAGE),
                  i % 10 == 9 ? '\n' : ' ');
    io_puts(w, "]>>\nendobj\n");
    return io_wr_err(w);
}

static int put_fonts(PrOut *o)
{
    const PdfState *s = (const PdfState *)o->state;
    IoWr *w = o->w;
    int i, err = begin_obj(o, OBJ_RES);

    if (err != GE_OK)
        return err;
    io_puts(w, "<</ProcSet[/PDF/Text]/Font<<");
    for (i = 0; i < PR_NFONTS; i++)
        if (s->used & (1U << i))
            io_printf(w, "/F%d %d 0 R", i, OBJ_FONT + i);
    io_puts(w, ">>>>\nendobj\n");
    for (i = 0; i < PR_NFONTS; i++) {
        if (!(s->used & (1U << i)))
            continue;
        err = begin_obj(o, (u16)(OBJ_FONT + i));
        if (err != GE_OK)
            return err;
        io_printf(w, "<</Type/Font/Subtype/Type1/BaseFont/%s%s>>\nendobj\n",
                  pr_fonts[i].name,
                  i == PR_SYMBOL ? "" : "/Encoding/WinAnsiEncoding");
    }
    return io_wr_err(w);
}

/* The cross-reference table. Entries are exactly 20 bytes. */
static void put_xref(PrOut *o, u16 count)
{
    const PdfState *s = (const PdfState *)o->state;
    const u32 *p;
    u32 off;
    u16 i;

    io_printf(o->w, "xref\n0 %u\n0000000000 65535 f \n", (unsigned)count);
    for (i = 1; i < count; i++) {
        p = (const u32 *)mem_lock(s->offs[i / OFFS_PER_BLOCK]);
        off = p[i % OFFS_PER_BLOCK];
        mem_unlock(s->offs[i / OFFS_PER_BLOCK]);
        if (off != 0)
            io_printf(o->w, "%010lu 00000 n \n", (unsigned long)off);
        else                    /* a font that is not used */
            io_puts(o->w, "0000000000 65535 f \n");
    }
}

static int pdf_end_doc(PrOut *o, u16 pages)
{
    const PdfState *s = (const PdfState *)o->state;
    IoWr *w = o->w;
    const char *title = o->page->title;
    u16 count = (u16)(OBJ_FIRST + s->pages * PER_PAGE), n = 0;
    u32 xref;
    int err;

    err = put_pages(o);
    if (err == GE_OK)
        err = put_fonts(o);
    if (err == GE_OK)
        err = begin_obj(o, OBJ_CATALOG);
    if (err != GE_OK)
        return err;
    io_printf(w, "<</Type/Catalog/Pages %d 0 R>>\nendobj\n", OBJ_PAGES);
    err = begin_obj(o, OBJ_INFO);
    if (err != GE_OK)
        return err;
    io_puts(w, "<</Title");
    while (title[n] != 0)
        n++;
    pr_put_string(w, (const u8 *)title, n);
    io_puts(w, "/Producer(GUS)>>\nendobj\n");
    xref = io_wr_tell(w);
    put_xref(o, count);
    io_printf(w, "trailer\n<</Size %u/Root %d 0 R/Info %d 0 R>>\n",
              (unsigned)count, OBJ_CATALOG, OBJ_INFO);
    io_printf(w, "startxref\n%lu\n%%%%EOF\n", (unsigned long)xref);
    return io_flush(w);
}

const PrDriver pr_drv_pdf = {
    "pdf", 0, pdf_begin_doc, pdf_begin_page, pdf_text, pdf_rule,
    pdf_end_page, pdf_end_doc, pdf_area
};
