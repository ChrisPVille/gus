/* pr_pdf.c -- PDF 1.4 driver (PR-5) with the base fonts, not embedded.
 *
 * Objects: 1 catalog, 2 page tree, 3 info, 4 resources, 5..17 fonts (those
 * in use), then three per page: page, contents, length of the contents; then
 * destinations and outline (pr_pdfx.c) if there are any. Everything is written
 * in one go; only the object offsets are kept, in blocks of OFFS_PER_BLOCK
 * that are allocated as the document grows.
 *
 * Contents go through pr_zip.c unless pr_compress is 0 or there is no memory
 * for it.
 */
#include "pr_int.h"
#include "guscore.h"
#include "guschar.h"
#include <string.h>

#define OBJ_CATALOG 1
#define OBJ_PAGES 2
#define OBJ_INFO 3
#define OBJ_RES 4
#define OBJ_FONT 5
#define OBJ_FIRST (OBJ_FONT + PR_NFONTS)
#define PER_PAGE 3

#define OFFS_PER_BLOCK 512U
#define MAX_BLOCKS 64           /* 10,900 pages */

#define STRING_MAX 240U         /* characters in one piece; four times that
                                 * fits into PR_ZIP_ROOM */
#define ONE_SLICE 24            /* objects or entries at the end */

/* What pdf_end_doc does next. */
#define E_PAGES 0
#define E_KIDS 1
#define E_FONTS 2
#define E_EXTRA 3
#define E_CATALOG 4
#define E_XREF 5
#define E_TRAILER 6

typedef struct PdfState {
    MemH offs[MAX_BLOCKS];
    u16 pages;
    u16 used;                   /* bit per font */
    u32 start;                  /* of the current content stream */
    IoWr *to;                   /* contents: the file, or zip->in */
    PrZip *zip;                 /* NULL: not compressed */
    PrLen x, y;                 /* start of the last text in this BT */
    PrLen each;                 /* added to spaces */
    PrLen size, rule;           /* current font size and line width */
    PrLen width, height;        /* of the first page */
    int font;                   /* -1: none selected on this page */
    u8 open;                    /* between begin_page and end_page */
    u8 in_text;                 /* between BT and ET */
    u8 ending;                  /* E_* */
    u16 at;                     /* what comes next in it */
    u16 count;                  /* objects in all */
    u32 xref;
    PrPdfX x_;                  /* marks */
} PdfState;

static void pdf_drop(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    u16 i;

    if (s == NULL)
        return;
    for (i = 0; i < MAX_BLOCKS; i++) {
        mem_free(s->offs[i]);
        s->offs[i] = 0;
    }
    mem_pfree(s->zip);
    s->zip = NULL;
    pr_pdfx_free(&s->x_);
}

int pr_pdf_obj(PrOut *o, u16 n)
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

u16 pr_pdf_page_obj(u16 page)
{
    return (u16)(OBJ_FIRST + page * PER_PAGE);
}

static int pdf_mark(PrOut *o, const PrMark *m)
{
    PdfState *s = (PdfState *)o->state;

    /* Not on a page that is left out. */
    return s != NULL && s->open
        ? pr_pdfx_mark(&s->x_, m, s->pages, o->page->height) : GE_OK;
}

static int pdf_spread(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                      const u8 *t, u16 n, PrLen each);
static const PrDriverX pdf_x = { pdf_drop, pdf_mark, NULL, pdf_spread };

static int pdf_begin_doc(PrOut *o)
{
    PdfState *s = (PdfState *)mem_pcalloc(sizeof(PdfState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    o->x = &pdf_x;
    s->width = o->page->width;
    s->height = o->page->height;
    s->to = o->w;
    if (pr_compress) {
        s->zip = pr_zip_new(o->w);
        if (s->zip != NULL)
            s->to = &s->zip->in;
    }
    /* The comment with high bytes marks the file as binary. */
    IO_PUT_CODE(o->w, "%PDF-1.4\n%\342\343\317\323\n");
    return io_wr_err(o->w);
}

/* Passes on what an operation has written. */
static int done(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;

    return s->zip != NULL ? pr_zip_feed(s->zip) : io_wr_err(o->w);
}

static int pdf_begin_page(PrOut *o, u16 number)
{
    PdfState *s = (PdfState *)o->state;
    u32 obj = OBJ_FIRST + (u32)s->pages * PER_PAGE;
    u16 n = (u16)obj;
    int err;

    (void)number;
    if (obj + PER_PAGE + s->x_.head.n + 2 > (u32)OFFS_PER_BLOCK * MAX_BLOCKS)
        return GE_TOOBIG;
    err = pr_pdf_obj(o, (u16)(n + 1));
    if (err != GE_OK)
        return err;
    io_printf(o->w, "<</Length %u 0 R%s>>\nstream\n", (unsigned)(n + 2),
              s->zip != NULL ? "/Filter/FlateDecode" : "");
    s->start = io_wr_tell(o->w);
    if (s->zip != NULL)
        pr_zip_begin(s->zip);
    s->font = -1;
    s->rule = -1;
    s->in_text = 0;
    s->each = 0;
    s->open = 1;
    return io_wr_err(o->w);
}

/* ---- text ---- */

static void end_text(PdfState *s)
{
    if (s->in_text)
        io_write(s->to, "ET\n", 3);
    s->in_text = 0;
}

/* Writes strings with numbers between them, for a TJ array. */
static int put_strings(PrOut *o, int font, const u8 *t, u16 n)
{
    PdfState *s = (PdfState *)o->state;
    char buf[PR_SHORT + 16];
    u16 i, k;
    int kern = 0, err = GE_OK;

    io_putc(s->to, '[');
    for (; n > 0 && err == GE_OK; t += i, n = (u16)(n - i)) {
        i = GUS_MIN(n, STRING_MAX);
        if (o->page->type & PR_TYPE_KERN)
            i = pr_kern_next(font, t, i, &kern);
        k = pr_short_string(buf, t, i);
        if (k == 0)
            pr_put_string(s->to, t, i);
        if (kern != 0)          /* it moves back by them */
            k = (u16)(k + gus_itoa(-kern, buf + k));
        io_write(s->to, buf, k);
        err = done(o);
    }
    io_write(s->to, "]TJ\n", 4);
    return err;
}

static int draw(PrOut *o, PrLen x, PrLen y, int font, PrLen size, const u8 *t,
                u16 n, PrLen each)
{
    PdfState *s = (PdfState *)o->state;
    IoWr *w = s->to;
    char buf[PR_SHORT + 48];
    u16 k = 0, len;
    int kern;

    if (n == 0 || !s->open)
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
    if (each != s->each) {
        pr_put_fix(w, each);
        io_write(w, "Tw\n", 3);
        s->each = each;
    }
    k = pr_fix(buf, x - s->x);  /* Td moves from the last start */
    buf[k++] = ' ';
    k = (u16)(k + pr_fix(buf + k, y - s->y));
    buf[k++] = ' ';
    buf[k++] = 'T';
    buf[k++] = 'd';
    s->x = x;
    s->y = y;
    if (n > STRING_MAX || ((o->page->type & PR_TYPE_KERN) &&
                           pr_kern_next(font, t, n, &kern) < n)) {
        io_write(w, buf, k);
        return put_strings(o, font, t, n);
    }
    len = pr_short_string(buf + k, t, n);
    k = (u16)(k + len);
    if (len == 0) {
        io_write(w, buf, k);
        k = 0;
        pr_put_string(w, t, n);
    }
    buf[k++] = 'T';
    buf[k++] = 'j';
    buf[k++] = '\n';
    io_write(w, buf, k);
    return done(o);
}

static int pdf_spread(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                      const u8 *t, u16 n, PrLen each)
{
    u8 *own;
    int err;

    /* Text that did not come through a paragraph may still have tags. */
    if (memchr(t, '{', n) == NULL || (own = (u8 *)mem_palloc(n)) == NULL)
        return draw(o, x, y, font, size, t, n, each);
    memcpy(own, t, n);
    pr_letters(o, own, n);
    err = draw(o, x, y, font, size, own, n, each);
    mem_pfree(own);
    return err;
}

static int pdf_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                    const u8 *t, u16 n)
{
    return pdf_spread(o, x, y, font, size, t, n, 0);
}

/* ---- lines and areas ---- */

static void set_width(PdfState *s, PrLen width)
{
    if (width == s->rule)
        return;
    pr_put_fix(s->to, width);
    io_write(s->to, "w\n", 2);
    s->rule = width;
}

static int pdf_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                    PrLen width)
{
    PdfState *s = (PdfState *)o->state;
    PrLen h = o->page->height;

    end_text(s);
    set_width(s, width);
    pr_put_fix(s->to, x0);
    pr_put_fix(s->to, h - y0);
    io_write(s->to, "m ", 2);
    pr_put_fix(s->to, x1);
    pr_put_fix(s->to, h - y1);
    io_write(s->to, "l S\n", 4);
    return done(o);
}

static int pdf_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    PdfState *s = (PdfState *)o->state;
    int i, err = GE_OK;

    end_text(s);
    if (width > 0)
        set_width(s, width);
    pr_put_fix(s->to, (100 - grey) * 10L);
    io_write(s->to, "g ", 2);
    for (i = 0; i < 2 * n && err == GE_OK; i += 2) {
        pr_put_fix(s->to, xy[i]);
        pr_put_fix(s->to, o->page->height - xy[i + 1]);
        io_write(s->to, i == 0 ? "m " : "l ", 2);
        if (i % 16 == 14) {
            io_putc(s->to, '\n');
            err = done(o);
        }
    }
    /* Text and rules are black. */
    io_puts(s->to, width > 0 ? "b 0 g\n" : "h f 0 g\n");
    return err != GE_OK ? err : done(o);
}

/* Ends the contents and writes their length and the page object up to its
 * links. */
static int close_page(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    const u16 n = pr_pdf_page_obj(s->pages);
    u32 len;
    int err = GE_OK;

    s->open = 0;
    end_text(s);
    if (s->zip != NULL)
        err = pr_zip_end(s->zip);
    if (err != GE_OK)
        return err;
    len = io_wr_tell(o->w) - s->start;
    io_puts(o->w, s->zip != NULL ? "\nendstream\nendobj\n"
                                 : "endstream\nendobj\n");
    err = pr_pdf_obj(o, (u16)(n + 2));
    if (err != GE_OK)
        return err;
    io_put_u32(o->w, len);
    IO_PUT_CODE(o->w, "\nendobj\n");
    err = pr_pdf_obj(o, n);
    if (err != GE_OK)
        return err;
    io_printf(o->w, "<</Type/Page/Parent %d 0 R/Contents %u 0 R", OBJ_PAGES,
              (unsigned)(n + 1));
    if (o->page->width != s->width || o->page->height != s->height) {
        IO_PUT_CODE(o->w, "/MediaBox[0 0 ");
        pr_put_fix(o->w, o->page->width);
        pr_put_fix(o->w, o->page->height);
        io_putc(o->w, ']');
    }
    return io_wr_err(o->w);
}

static int pdf_end_page(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    int err;

    if (s->open) {
        err = close_page(o);
        if (err != GE_OK || (o->sliced && s->x_.link.n > 0))
            return err != GE_OK ? err : GE_BUSY;
    }
    do {
        err = pr_pdfx_links(o, &s->x_, ONE_SLICE / 4);
    } while (err == GE_BUSY && !o->sliced);
    if (err != GE_OK)
        return err;
    IO_PUT_CODE(o->w, ">>\nendobj\n");
    s->pages++;
    return io_wr_err(o->w);
}

/* ---- the end ---- */

/* The page tree: one flat list. */
static int put_pages(PrOut *o)
{
    const PdfState *s = (const PdfState *)o->state;
    IoWr *w = o->w;
    int err = pr_pdf_obj(o, OBJ_PAGES);

    if (err != GE_OK)
        return err;
    io_printf(w, "<</Type/Pages/Count %u/Resources %d 0 R/MediaBox[0 0 ",
              (unsigned)s->pages, OBJ_RES);
    pr_put_fix(w, s->width);
    pr_put_fix(w, s->height);
    IO_PUT_CODE(w, "]\n/Kids[");
    return io_wr_err(w);
}

/* Some of its pages. Returns GE_BUSY while there are more. */
static int put_kids(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    u16 n;

    for (n = 0; n < ONE_SLICE && s->at < s->pages; n++, s->at++)
        io_printf(o->w, "%u 0 R%c", (unsigned)pr_pdf_page_obj(s->at),
                  s->at % 10 == 9 ? '\n' : ' ');
    if (s->at < s->pages)
        return GE_BUSY;
    IO_PUT_CODE(o->w, "]>>\nendobj\n");
    return io_wr_err(o->w);
}

/* Names the letters for tags by their codes, as the fonts do: /Lslash. */
static void put_differences(IoWr *w)
{
    /* By what ch_latin() gives; then those of Dcroat and Scedilla. */
    static const char PR_CODE accent[] = "macron|breve|ogonek|acute|circumflex|"
        "dotaccent|caron|slash|commaaccent|tilde|hungarumlaut|ring|commaaccent|"
        "|dotlessi|croat|cedilla|";
    u8 i, c, mark, printed;
    u16 s;

    IO_PUT_CODE(w, "<</BaseEncoding/WinAnsiEncoding/Differences[");
    for (i = 1; i < 32; i++) {
        c = ch_latin(pr_letter(i), &mark, &printed);
        if (c == 0)
            continue;
        io_putc(w, ' ');            /* or the number is a part of the name */
        io_put_u32(w, i);
        io_putc(w, '/');
        if (mark != CH_A_DOTLESS)
            io_putc(w, c);
        if (mark == CH_A_STROKE && (c == 'D' || c == 'd'))
            mark = CH_A_DOTLESS + 1;
        if (mark == CH_A_CEDILLA && (c == 'S' || c == 's'))
            mark = CH_A_DOTLESS + 2;
        for (s = 0; mark > 1; s++)
            mark = (u8)(mark - (accent[s] == '|'));
        for (; accent[s] != '|'; s++)
            io_putc(w, accent[s]);
    }
    IO_PUT_CODE(w, "]>>");
}

static int put_fonts(PrOut *o)
{
    const PdfState *s = (const PdfState *)o->state;
    IoWr *w = o->w;
    int i, err = pr_pdf_obj(o, OBJ_RES);

    if (err != GE_OK)
        return err;
    IO_PUT_CODE(w, "<</ProcSet[/PDF/Text]/Font<<");
    for (i = 0; i < PR_NFONTS; i++)
        if (s->used & (1U << i))
            io_printf(w, "/F%d %d 0 R", i, OBJ_FONT + i);
    IO_PUT_CODE(w, ">>>>\nendobj\n");
    for (i = 0; i < PR_NFONTS; i++) {
        if (!(s->used & (1U << i)))
            continue;
        err = pr_pdf_obj(o, (u16)(OBJ_FONT + i));
        if (err != GE_OK)
            return err;
        io_printf(w, "<</Type/Font/Subtype/Type1/BaseFont/%s%s",
                  pr_fonts[i].name, i == PR_SYMBOL ? "" : "/Encoding");
        if (i != PR_SYMBOL && pr_letter(1) != 0)
            put_differences(w);
        else if (i != PR_SYMBOL)
            IO_PUT_CODE(w, "/WinAnsiEncoding");
        IO_PUT_CODE(w, ">>\nendobj\n");
    }
    return io_wr_err(w);
}

static const char PR_CODE maker[] =
    "/Creator(" PR_MAKER ")/Producer(" PR_MAKER ")>>\nendobj\n";

static int put_catalog(PrOut *o)
{
    const PdfState *s = (const PdfState *)o->state;
    const char *title = o->page->title;
    u16 n = 0;
    int err = pr_pdf_obj(o, OBJ_CATALOG);

    if (err != GE_OK)
        return err;
    io_printf(o->w, "<</Type/Catalog/Pages %d 0 R", OBJ_PAGES);
    pr_pdfx_catalog(o, &s->x_);
    IO_PUT_CODE(o->w, ">>\nendobj\n");
    err = pr_pdf_obj(o, OBJ_INFO);
    if (err != GE_OK)
        return err;
    IO_PUT_CODE(o->w, "<</Title");
    while (title[n] != 0)
        n++;
    pr_put_doc_string(o->w, (const u8 *)title, n);
    PR_PUT_CODE(o->w, maker);
    return io_wr_err(o->w);
}

/* Some lines of the cross-reference table. Entries are exactly 20 bytes. */
static int put_xref(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    const u32 *p;
    u32 off;
    u16 n;

    if (s->at == 0) {
        s->xref = io_wr_tell(o->w);
        io_printf(o->w, "xref\n0 %u\n0000000000 65535 f \n",
                  (unsigned)s->count);
        s->at = 1;
    }
    for (n = 0; n < ONE_SLICE && s->at < s->count; n++, s->at++) {
        p = (const u32 *)mem_lock(s->offs[s->at / OFFS_PER_BLOCK]);
        off = p[s->at % OFFS_PER_BLOCK];
        mem_unlock(s->offs[s->at / OFFS_PER_BLOCK]);
        if (off != 0)
            io_printf(o->w, "%010lu 00000 n \n", (unsigned long)off);
        else                    /* a font that is not used */
            IO_PUT_CODE(o->w, "0000000000 65535 f \n");
    }
    return s->at < s->count ? GE_BUSY : io_wr_err(o->w);
}

/* One step of the end. GE_BUSY: there is more. */
static int ending(PrOut *o)
{
    PdfState *s = (PdfState *)o->state;
    IoWr *w = o->w;
    int err;

    switch (s->ending) {
    case E_PAGES:
        err = put_pages(o);
        break;
    case E_KIDS:
        err = put_kids(o);
        break;
    case E_FONTS:
        err = put_fonts(o);
        s->count = pr_pdf_page_obj(s->pages);
        break;
    case E_EXTRA:
        err = pr_pdfx_end(o, &s->x_, &s->count, ONE_SLICE / 4);
        break;
    case E_CATALOG:
        err = put_catalog(o);
        break;
    case E_XREF:
        err = put_xref(o);
        break;
    default:
        io_printf(w, "trailer\n<</Size %u/Root %d 0 R/Info %d 0 R>>\n",
                  (unsigned)s->count, OBJ_CATALOG, OBJ_INFO);
        io_printf(w, "startxref\n%lu\n%%%%EOF\n", (unsigned long)s->xref);
        return io_flush(w);
    }
    if (err != GE_OK)
        return err;
    s->ending++;
    s->at = 0;
    return GE_BUSY;
}

static int pdf_end_doc(PrOut *o, u16 pages)
{
    int err;

    (void)pages;
    do {
        err = ending(o);
    } while (err == GE_BUSY && !o->sliced);
    return err;
}

const PrDriver pr_drv_pdf = {
    "pdf", 0, pdf_begin_doc, pdf_begin_page, pdf_text, pdf_rule,
    pdf_end_page, pdf_end_doc, pdf_area
};
