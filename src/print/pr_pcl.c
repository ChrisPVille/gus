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
 *
 * Areas and lines that are not horizontal or vertical are drawn with
 * HP-GL/2, which every PCL 5 printer has. Its picture frame is the logical
 * page, in units of 1/1016 inch from the lower left corner.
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
    { 25, 419528L, 595276L, { 1704, 1416 } },   /* A5 */
    /* envelopes, as they lie in the printer: upright */
    { 90, 311811L, 623622L, { 1704, 1416 } },   /* DL */
    { 91, 459213L, 649134L, { 1704, 1416 } },   /* C5 */
    { 81, 297000L, 684000L, { 1800, 1440 } },   /* No. 10 */
    { 80, 279000L, 540000L, { 1800, 1440 } }    /* Monarch */
};
#define SAME_PAPER 3000L        /* millipoints: still this paper */

typedef struct PclState {
    PrLen y, size;              /* current baseline and font */
    int font;                   /* -1: none */
    PrLen left;                 /* of the logical page, millipoints */
    u8 framed;                  /* the picture frame is set on this page */
    u8 landscape;               /* of the page before, and its paper */
    const Paper *paper;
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
    o->x = NULL;
    s->paper = a;
    s->landscape = (u8)(p->landscape != 0);
    s->left = (a != NULL ? a : papers)->left[s->landscape] * 10L;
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
    const PrPage *p = o->page;
    const Paper *a = find_paper(p);

    (void)number;
    s->font = -1;
    s->y = -1;
    s->framed = 0;
    if (a == s->paper && (p->landscape != 0) == s->landscape)
        return GE_OK;
    /* A section with its own paper. The page before has been printed: these
     * commands would do that. */
    s->paper = a;
    s->landscape = (u8)(p->landscape != 0);
    s->left = (a != NULL ? a : papers)->left[s->landscape] * 10L;
    io_puts(o->w, ESC "&l");
    if (a != NULL)
        io_printf(o->w, "%ua", (unsigned)a->code);
    io_printf(o->w, "%uo0e0L", (unsigned)s->landscape);
    return io_wr_err(o->w);
}

/* The set whose characters the printer gets: Windows Latin 1, which has the
 * bullet and the quotes, or the one of the setting. */
static int pcl_set(void)
{
    return pr_charset >= PR_CS_LATIN1 && pr_charset <= PR_CS_850
        ? pr_charset : PR_CS_WIN;
}

/* Symbol set, spacing, height or pitch, style, weight and typeface. */
static void select_font(PrOut *o, int font, PrLen size)
{
    static const u16 face[] = { 16901U, 16602U, 4099, 16686U };
    PclState *s = (PclState *)o->state;
    IoWr *w = o->w;
    int family = font & ~3;

    if (s->font < 0 || (s->font == PR_SYMBOL) != (font == PR_SYMBOL))
        io_puts(w, font == PR_SYMBOL ? ESC "(19M"
                   : pcl_set() == PR_CS_LATIN1 ? ESC "(0N"
                   : pcl_set() == PR_CS_437 ? ESC "(10U"
                   : pcl_set() == PR_CS_850 ? ESC "(12U" : ESC "(19U");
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
    return c >= 32 && c < 127;
}

static void put_text(IoWr *w, const u8 *t, u16 n)
{
    u16 k;

    for (; n > 0; t += k, n = (u16)(n - k)) {
        for (k = 0; k < n && is_plain(t[k]); k++)
            ;
        io_write(w, t, k);
        if (k < n) {
            io_putc(w, pr_char_in(pcl_set(), t[k]));
            k++;
        }
    }
}

static int pcl_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                    const u8 *t, u16 n)
{
    const PclState *s = (const PclState *)o->state;
    int kern;
    i32 d;
    u16 k;

    if (n == 0)
        return GE_OK;
    if (font != s->font || size != s->size)
        select_font(o, font, size);
    move_to(o, x, y);
    if (!(o->page->type & PR_TYPE_KERN)) {
        put_text(o->w, t, n);
        return io_wr_err(o->w);
    }
    for (; n > 0; t += k, n = (u16)(n - k)) {
        k = pr_kern_next(font, t, n, &kern);
        put_text(o->w, t, k);
        if (kern == 0)
            continue;
        /* A place with a sign is one relative to the present one. */
        d = deci(pr_scale((u32)(kern < 0 ? -kern : kern), size));
        if (d > 0)
            io_printf(o->w, ESC "&a%c%ldH", kern < 0 ? '-' : '+', (long)d);
    }
    return io_wr_err(o->w);
}

/* Begins HP-GL/2: black pen, line width in mm. */
static void plot_on(PrOut *o, PrLen width)
{
    PclState *s = (PclState *)o->state;
    char buf[17];
    IoWr *w = o->w;

    if (!s->framed) {
        s->framed = 1;
        s->y = -1;              /* the next text needs its line again */
        IO_PUT_CODE(w, ESC "&a0h0V" ESC "*c0t");
        io_put_i32(w, deci(o->page->width - s->left));
        io_putc(w, 'x');
        io_put_i32(w, deci(o->page->height));
        IO_PUT_CODE(w, "Y" ESC "%0BINSP1");
    } else {
        io_puts(w, ESC "%0BSP1");
    }
    /* 1/1000 pt are 0.353 thousandths of a mm. */
    io_puts(w, "PW");
    io_write(w, buf, pr_fix(buf, GUS_MAX(width * 353 / 1000, 10L)));
}

static void plot_off(PrOut *o)
{
    io_puts(o->w, ";" ESC "%0A");
}

/* A place: 72,000 millipoints are 1016 units. */
static void plot_at(PrOut *o, PrLen x, PrLen y)
{
    const PclState *s = (const PclState *)o->state;

    io_put_i32(o->w, GUS_MAX((x - s->left) * 127 + 4500, 0L) / 9000);
    io_putc(o->w, ',');
    io_put_i32(o->w, GUS_MAX((o->page->height - y) * 127 + 4500, 0L) / 9000);
}

/* FT10 is a shade in per cent. Nothing is filled with white. */
static int pcl_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    int i;

    plot_on(o, width);
    io_puts(o->w, "PU");
    plot_at(o, xy[0], xy[1]);
    io_puts(o->w, "PM0PD");
    for (i = 1; i < n; i++) {
        if (i > 1)
            io_putc(o->w, ',');
        plot_at(o, xy[2 * i], xy[2 * i + 1]);
    }
    io_puts(o->w, "PM2");
    if (grey > 0)
        io_printf(o->w, "FT10,%dFP", grey);
    if (width > 0)
        io_puts(o->w, "EP");
    plot_off(o);
    return io_wr_err(o->w);
}

/* A filled rectangle, or a line that is not straight up or across. */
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
        plot_on(o, width);
        io_puts(o->w, "PU");
        plot_at(o, x0, y0);
        io_puts(o->w, "PD");
        plot_at(o, x1, y1);
        plot_off(o);
        return io_wr_err(o->w);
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
    pcl_end_page, pcl_end_doc, pcl_area
};
