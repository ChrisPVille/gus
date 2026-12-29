/* pr_pcl.c -- PCL 5 driver (PR-9) for printers of the LaserJet class.
 *
 * Fonts are the scalable ones in the printer. The layout uses the widths of
 * the PostScript base fonts, so the typefaces with the same widths are asked
 * for: Times New Roman, Arial and Courier, which every PCL 5e printer (since
 * the LaserJet 4) has. A printer without them takes others (CG Times,
 * Univers). Lines are broken here and every piece of text gets its own
 * position, so then words are a little wider or narrower than their place,
 * but the differences do not add up along a line.
 *
 * Positions are in decipoints (1/720 inch) from the left end of the logical
 * page, which begins a little to the right of the edge of the paper, and from
 * its top. The output has no line ends and is the same on all machines.
 */
#include "pr_int.h"
#include "guscore.h"

#define ESC "\033"

/* A paper: the code of ESC & l # A, its size, and where the logical page
 * begins, in tenths of a decipoint, portrait and landscape. */
typedef struct Paper {
    u8 code;
    PrLen width, height;
    u16 left[2];
} Paper;

static const Paper papers[] = {
    { 26, 595276L, 841890L, { 1704, 1416 } },   /* A4 */
    { 2, 612000L, 792000L, { 1800, 1440 } },    /* letter */
    { 3, 612000L, 1008000L, { 1800, 1440 } },   /* legal */
    { 25, 419528L, 595276L, { 1704, 1416 } }    /* A5 */
};
#define SAME_PAPER 3000L        /* millipoints: still this paper */

typedef struct PclState {
    PrLen y, size;              /* current baseline and font */
    int font;                   /* -1: none */
    PrLen left;                 /* of the logical page, millipoints */
} PclState;

/* v / 1000 to the nearest hundredth: a printer reads no more digits. */
static void put_size(IoWr *w, PrLen v)
{
    char buf[17];

    io_write(w, buf, pr_fix(buf, (v + 5) / 10 * 10));
}

/* Millipoints in decipoints; never negative, since a sign would make the
 * value one relative to the position now. */
static i32 deci(PrLen v)
{
    return v > 0 ? (i32)((v + 50) / 100) : 0;
}

static const Paper *find_paper(const PrPage *p)
{
    PrLen w = p->landscape ? p->height : p->width;
    PrLen h = p->landscape ? p->width : p->height;
    PrLen dw, dh;
    u16 i;

    for (i = 0; i < GUS_COUNT(papers); i++) {
        dw = w - papers[i].width;
        dh = h - papers[i].height;
        if (dw > -SAME_PAPER && dw < SAME_PAPER && dh > -SAME_PAPER && dh < SAME_PAPER)
            return &papers[i];
    }
    return NULL;
}

static int pcl_begin_doc(PrOut *o)
{
    const PrPage *p = o->page;
    const Paper *a = find_paper(p);
    PclState *s = (PclState *)mem_pcalloc(sizeof(PclState));
    IoWr *w = o->w;

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    s->left = (a != NULL ? a : papers)->left[p->landscape ? 1 : 0] * 10L;
    io_puts(w, ESC "E" ESC "&l");
    if (p->copies > 1)
        io_printf(w, "%ux", (unsigned)p->copies);
    /* Paper of another size is what the printer has in its tray. */
    if (a != NULL)
        io_printf(w, "%ua", (unsigned)a->code);
    /* Orientation, top margin 0, no skipping of the bottom lines. */
    io_printf(w, "%uo0e0L", (unsigned)(p->landscape != 0));
    return io_wr_err(w);
}

static int pcl_begin_page(PrOut *o, u16 number)
{
    PclState *s = (PclState *)o->state;

    (void)number;
    s->font = -1;
    s->y = -1;
    return GE_OK;
}

/* Symbol set (Windows Latin 1: it has the bullet at 0x95), spacing, height
 * or pitch, style, weight and typeface. */
static void select_font(PrOut *o, int font, PrLen size)
{
    static const u16 face[] = { 16901U, 16602U, 4099, 16686U };
    PclState *s = (PclState *)o->state;
    IoWr *w = o->w;
    int family = font & ~3;

    if (s->font < 0 || (s->font == PR_SYMBOL) != (font == PR_SYMBOL))
        io_puts(w, font == PR_SYMBOL ? ESC "(19M" : ESC "(19U");
    if (family == PR_COURIER) {
        /* Its size is given by the characters in an inch: 0.6 em each. */
        io_puts(w, ESC "(s0p");
        put_size(w, 120000000L / GUS_MAX(size, 1000L));
        io_putc(w, 'h');
    } else {
        io_puts(w, ESC "(s1p");
        put_size(w, size);
        io_putc(w, 'v');
    }
    io_printf(w, "%ds%db%uT",
              font != PR_SYMBOL && (font & PR_F_ITALIC) ? 1 : 0,
              font != PR_SYMBOL && (font & PR_F_BOLD) ? 3 : 0,
              (unsigned)face[font >> 2]);
    s->font = font;
    s->size = size;
}

/* Moves to a place; y only if it is another one. */
static void move_to(PrOut *o, PrLen x, PrLen y)
{
    PclState *s = (PclState *)o->state;
    IoWr *w = o->w;

    io_write(w, ESC "&a", 3);
    io_put_i32(w, deci(x - s->left));
    if (y != s->y) {
        io_putc(w, 'h');
        io_put_i32(w, deci(y));
        io_putc(w, 'V');
        s->y = y;
    } else {
        io_putc(w, 'H');
    }
}

static int is_plain(u8 c)
{
    return (c >= 32 && c < 127) || c == PR_BULLET;
}

static int pcl_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                    const u8 *t, u16 n)
{
    const PclState *s = (const PclState *)o->state;
    u16 k;

    if (n == 0)
        return GE_OK;
    if (font != s->font || size != s->size)
        select_font(o, font, size);
    move_to(o, x, y);
    while (n > 0) {
        for (k = 0; k < n && is_plain(t[k]); k++)
            ;
        io_write(o->w, t, k);
        if (k < n) {
            io_putc(o->w, ' ');
            k++;
        }
        t += k;
        n = (u16)(n - k);
    }
    return io_wr_err(o->w);
}

/* A filled rectangle. The layout has horizontal and vertical rules only;
 * others are left out. */
static int pcl_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                    PrLen width)
{
    PrLen left = GUS_MIN(x0, x1), top = GUS_MIN(y0, y1);
    PrLen w = x0 + x1 - 2 * left, h = y0 + y1 - 2 * top;

    if (h == 0) {
        h = width;
        top -= width / 2;
    } else if (w == 0) {
        w = width;
        left -= width / 2;
    } else {
        return GE_OK;
    }
    move_to(o, left, top);
    io_puts(o->w, ESC "*c");
    io_put_i32(o->w, GUS_MAX(deci(w), 1L));
    io_putc(o->w, 'h');
    io_put_i32(o->w, GUS_MAX(deci(h), 1L));
    io_puts(o->w, "v0P");
    return io_wr_err(o->w);
}

static int pcl_end_page(PrOut *o)
{
    io_putc(o->w, '\f');
    return io_wr_err(o->w);
}

static int pcl_end_doc(PrOut *o, u16 pages)
{
    (void)pages;
    io_puts(o->w, ESC "E");
    return io_flush(o->w);
}

const PrDriver pr_drv_pcl = {
    "pcl", 0, pcl_begin_doc, pcl_begin_page, pcl_text, pcl_rule,
    pcl_end_page, pcl_end_doc
};
