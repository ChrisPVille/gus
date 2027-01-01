/* pr_pic.c -- a drawing, a chart say, as a file of one picture (OWN-17): PDF and EPS
 * by the drivers of pages, and bitmaps in black and white from pr_bits.c.
 *
 * A bitmap of 1024 x 768 dots has 96 KB: it is made in bands of at most BAND bytes,
 * from the top, or from the foot where the file wants that, and the drawing is
 * drawn again for each.
 *
 *   bmp   Windows and OS/2, one bit, not compressed
 *   pbm   Netpbm, P4
 *   pcx   PC Paintbrush, one plane, runs of equal bytes
 *   xbm   X11, as C source */
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"
#include <string.h>

#define BAND 8192U
#define BAND_LOW 2048U          /* when memory is short */
#define OUT_BUF 2048U
#define PAPER_W PR_PT(480)      /* of a PDF and an EPS picture */
#define PAPER_H PR_PT(360)
#define MARGIN PR_PT(6)

enum { P_PDF, P_EPS, P_BMP, P_PBM, P_PCX, P_XBM };

/* These lie in the code segment on DOS: read by index only. */
static const char PR_CODE names[][4] = {
    "pdf", "eps", "bmp", "pbm",
#ifdef GUS_FULL
    "pcx", "xbm"
#endif
};

static const struct {
    u16 w, h, dot;              /* dot: see PrBits */
} PR_CODE sizes[PR_PIC_SIZES] = {
    { 320, 240, 1000 }, { 640, 480, 1000 }, { 1024, 768, 500 }
};

static int type_of(const char *name)
{
    int i, k;

    for (i = 0; i < (int)GUS_COUNT(names); i++) {
        for (k = 0; name[k] && (name[k] | 32) == names[i][k]; k++)
            ;
        if (k == 3 && name[k] == 0)
            return i;
    }
    return -1;
}

static int draw(const PrDrawing *p, PrOut *o)
{
    const PrPage *g = o->page;

    return p->draw(p->ctx, o, MARGIN, MARGIN, g->width - 2 * MARGIN,
                   g->height - 2 * MARGIN);
}

/* As the only page of a document. */
static int document(const PrDrawing *p, PrOut *o)
{
    int rc = o->drv->begin_doc(o);

    if (rc == GE_OK)
        rc = o->drv->begin_page(o, 1);
    if (rc == GE_OK)
        rc = draw(p, o);
    if (rc == GE_OK)
        rc = o->drv->end_page(o);
    if (rc == GE_OK)
        rc = o->drv->end_doc(o, 1);
    pr_out_free(o);
    return rc;
}

/* ================= the formats ================= */

static void put16(IoWr *w, u16 v)
{
    io_putc(w, v & 255);
    io_putc(w, v >> 8);
}

static void put32(IoWr *w, u32 v)
{
    put16(w, (u16)v);
    put16(w, (u16)(v >> 16));
}

static void put_zeros(IoWr *w, int n)
{
    while (n-- > 0)
        io_putc(w, 0);
}

/* Bytes of a row in a BMP file: whole groups of four. */
static u16 bmp_row(const PrBits *b)
{
    return (u16)((b->stride + 3) & ~3);
}

static void head(IoWr *w, int type, const PrBits *b)
{
    const u32 size = (u32)bmp_row(b) * b->height;

    if (type == P_PBM) {
        io_printf(w, "P4\n%u %u\n", (unsigned)b->width, (unsigned)b->height);
    } else if (type == P_BMP) {
        io_puts(w, "BM");
        put32(w, 62 + size);
        put32(w, 0);
        put32(w, 62);           /* where the rows begin */
        put32(w, 40);
        put32(w, b->width);
        put32(w, b->height);
        put16(w, 1);            /* planes */
        put16(w, 1);            /* bits */
        put32(w, 0);
        put32(w, size);
        put32(w, 2835UL * 1000 / b->dot);       /* dots in a metre */
        put32(w, 2835UL * 1000 / b->dot);
        put32(w, 2);
        put32(w, 2);
        put32(w, 0);            /* black, white */
        put32(w, 0xFFFFFFUL);
#ifdef GUS_FULL
    } else if (type == P_PCX) {
        put32(w, 0x0101050AUL); /* version 5, runs, one bit */
        put32(w, 0);
        put16(w, (u16)(b->width - 1));
        put16(w, (u16)(b->height - 1));
        put16(w, (u16)(72000U / b->dot));
        put16(w, (u16)(72000U / b->dot));
        put_zeros(w, 3);        /* black, white */
        put16(w, 0xFFFF);
        io_putc(w, 0xFF);
        put_zeros(w, 43);
        io_putc(w, 1);          /* planes */
        put16(w, (u16)((b->stride + 1) & ~1));
        put16(w, 1);
        put_zeros(w, 58);
    } else {
        io_printf(w, "#define chart_width %u\n#define chart_height %u\n"
                  "static unsigned char chart_bits[] = {",
                  (unsigned)b->width, (unsigned)b->height);
#endif
    }
}

#ifdef GUS_FULL
static void pcx_row(IoWr *w, const u8 *p, u16 n)
{
    u16 i, k;
    u8 c;

    for (i = 0; i < n; i = (u16)(i + k)) {
        c = (u8)~p[i];
        for (k = 1; i + k < n && k < 63 && p[i + k] == p[i]; k++)
            ;
        if (k > 1 || c >= 0xC0)
            io_putc(w, 0xC0 | k);
        io_putc(w, c);
    }
    if (n & 1)
        io_putc(w, 0);
}

static void xbm_row(IoWr *w, const u8 *p, u16 n, int first)
{
    static const char digit[] = "0123456789abcdef";
    u16 i;
    u8 c, r;
    int k;

    for (i = 0; i < n; i++) {
        for (c = p[i], r = 0, k = 0; k < 8; k++, c = (u8)(c >> 1))
            r = (u8)(r << 1 | (c & 1));
        io_puts(w, first && i == 0 ? "\n0x" : i % 12 == 0 ? ",\n0x" : ",0x");
        io_putc(w, digit[r >> 4]);
        io_putc(w, digit[r & 15]);
    }
}
#endif

static void put_row(IoWr *w, int type, const PrBits *b, u16 y)
{
    const u8 *p = b->bits + (u16)((u16)(y - b->y0) * b->stride);
    u16 i;

    if (type == P_PBM) {
        io_write(w, p, b->stride);
    } else if (type == P_BMP) {
        for (i = 0; i < b->stride; i++)
            io_putc(w, (u8)~p[i]);
        put_zeros(w, bmp_row(b) - b->stride);
#ifdef GUS_FULL
    } else if (type == P_PCX) {
        pcx_row(w, p, b->stride);
    } else {
        xbm_row(w, p, b->stride, y == 0);
#endif
    }
}

/* ================= bands ================= */

static int bitmap(const PrDrawing *p, IoWr *w, int type, PrOut *o,
                  PrPage *page)
{
    const int k = GUS_MAX(GUS_MIN(p->size, PR_PIC_SIZES - 1), 0);
    const int up = type == P_BMP;       /* its last row comes first */
    PrBits b;
    u16 size = BAND, most, done, i;
    int rc = GE_OK;

    b.width = sizes[k].w;
    b.height = sizes[k].h;
    b.dot = sizes[k].dot;
    b.stride = (u16)((b.width + 7) / 8);
    b.bits = (u8 *)mem_palloc(size);
    if (b.bits == NULL) {
        size = BAND_LOW;
        b.bits = (u8 *)mem_palloc(size);
    }
    if (b.bits == NULL)
        return GE_NOMEM;
    most = (u16)(size / b.stride);
    page->width = (PrLen)b.width * b.dot;
    page->height = (PrLen)b.height * b.dot;
    pr_bits_begin(o, &b);
    head(w, type, &b);
    for (done = 0; rc == GE_OK && done < b.height;
         done = (u16)(done + b.rows)) {
        b.rows = (u16)GUS_MIN(most, (u16)(b.height - done));
        b.y0 = up ? (u16)(b.height - done - b.rows) : done;
        memset(b.bits, 0, (u16)(b.rows * b.stride));
        rc = draw(p, o);
        for (i = 0; rc == GE_OK && i < b.rows; i++)
            put_row(w, type, &b, (u16)(b.y0 + (up ? b.rows - 1 - i : i)));
        if (rc == GE_OK)
            rc = io_wr_err(w);
        if (rc == GE_OK && p->progress != NULL)
            rc = p->progress((u16)((u32)(done + b.rows) * 1000 / b.height));
    }
#ifdef GUS_FULL
    if (type == P_XBM)
        io_puts(w, "};\n");
#endif
    mem_pfree(b.bits);
    return rc;
}

int pr_pic_write(const PrDrawing *p, IoWr *w)
{
    const int type = type_of(p->type);
    PrPage *page;
    PrOut o;
    int rc;

    if (type < 0 || (type == P_PDF && pr_without_more))
        return GE_UNSUPPORTED;
    page = (PrPage *)mem_pcalloc(sizeof *page);
    if (page == NULL)
        return GE_NOMEM;
    memset(&o, 0, sizeof o);
    o.page = page;
    o.w = w;
    page->width = PAPER_W;
    page->height = PAPER_H;
    gus_strlcpy(page->title, p->title, sizeof page->title);
    if (type >= P_BMP) {
        rc = bitmap(p, w, type, &o, page);
    } else {
        o.drv = type == P_PDF ? &pr_drv_pdf : &pr_drv_ps;
        o.eps = type == P_EPS;
        rc = document(p, &o);
    }
    mem_pfree(page);
    return rc == GE_OK ? io_flush(w) : rc;
}

int pr_pic_save(const PrDrawing *p, const char *path)
{
    u8 *buf = (u8 *)mem_palloc(OUT_BUF);
    OsFile f;
    IoWr w;
    int rc, rc2;

    if (buf == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(buf);
        return (int)f;
    }
    io_wr_file(&w, f, buf, OUT_BUF);
    rc = pr_pic_write(p, &w);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    mem_pfree(buf);
    return rc;
}
