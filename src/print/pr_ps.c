/* pr_ps.c -- PostScript Level 1 driver (PR-4), conforming to the DSC.
 *
 * The procedures of the prolog, with their operands:
 *   size font F    select font number `font`, loading it on first use
 *   y Y            set the baseline
 *   (text) x T     show text at x on the baseline
 *   x0 y0 x1 y1 w R    draw a rule
 *   x y N, x y V       corners of an area
 *   w g A              fill it with grey g, and draw its edge if w > 0
 * Every page runs between save and restore and sets all it needs, so pages
 * can be printed in any order.
 */
#include "pr_int.h"
#include "guscore.h"

typedef struct PsState {
    PrLen y, size;              /* current baseline and font; y < 0: none */
    int font;
    u16 pages;
    u16 used;                   /* bit per font */
} PsState;

static void put_int(IoWr *w, PrLen v)
{
    io_put_i32(w, v);
    io_putc(w, ' ');
}

/* A line of the header: the title without anything but plain text. */
static void put_title(IoWr *w, const char *s)
{
    io_puts(w, "%%Title: ");
    for (; *s != 0; s++)
        io_putc(w, (u8)*s >= 32 && (u8)*s < 127 ? *s : ' ');
    io_putc(w, '\n');
}

static void put_prolog(IoWr *w)
{
    int i;

    io_puts(w, "%%BeginProlog\n%%BeginResource: procset GUS-print 1.0 0\n"
            "/FN [");
    for (i = 0; i < PR_NFONTS; i++) {
        io_puts(w, i % 4 == 0 ? "\n/" : " /");
        io_puts(w, pr_fonts[i].name);
    }
    io_puts(w, "] def\n/FT ");
    io_put_i32(w, PR_NFONTS);
    io_puts(w, " array def\n"
            "/EN StandardEncoding 256 array copy def\n"
            "EN 39/quotesingle put EN 96/grave put EN 149/bullet put\n");
    io_puts(w,
            "/L{dup FN exch get findfont 1 index 12 ne{\n"
            "dup length dict begin{1 index/FID ne{def}{pop pop}ifelse}forall\n"
            "/Encoding EN def currentdict end\n"
            "1 index 10 string cvs cvn exch definefont}if\n"
            "FT 3 1 roll put}bind def\n");
    io_puts(w,
            "/F{dup FT exch get null eq{dup L}if\n"
            "FT exch get exch scalefont setfont}bind def\n"
            "/Y{/cy exch def}bind def\n"
            "/T{cy moveto show}bind def\n"
            "/R{setlinewidth moveto lineto stroke}bind def\n"
            "/N{newpath moveto}bind def /V{lineto}bind def\n"
            "/A{closepath gsave setgray fill grestore dup 0 gt\n"
            "{setlinewidth stroke}{pop newpath}ifelse}bind def\n"
            "%%EndResource\n%%EndProlog\n");
}

/* Size of the medium: a landscape page is printed turned on it. */
static PrLen medium_w(const PrPage *p)
{
    return ((p->landscape ? p->height : p->width) + 500) / 1000;
}

static PrLen medium_h(const PrPage *p)
{
    return ((p->landscape ? p->width : p->height) + 500) / 1000;
}

static int ps_begin_doc(PrOut *o)
{
    const PrPage *p = o->page;
    IoWr *w = o->w;
    PsState *s = (PsState *)mem_pcalloc(sizeof(PsState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    io_puts(w, "%!PS-Adobe-3.0\n");
    put_title(w, p->title);
    io_puts(w, "%%Creator: GUS\n%%LanguageLevel: 1\n"
            "%%DocumentData: Clean7Bit\n%%BoundingBox: 0 0 ");
    put_int(w, medium_w(p));
    io_put_i32(w, medium_h(p));
    io_puts(w, "\n%%DocumentMedia: Plain ");
    put_int(w, medium_w(p));
    put_int(w, medium_h(p));
    io_puts(w, "0 () ()\n%%Orientation: ");
    io_puts(w, p->landscape ? "Landscape" : "Portrait");
    io_puts(w, "\n%%Pages: (atend)\n%%PageOrder: Ascend\n"
            "%%DocumentNeededResources: (atend)\n"
            "%%DocumentSuppliedResources: procset GUS-print 1.0 0\n"
            "%%EndComments\n");
    put_prolog(w);
    io_puts(w, "%%BeginSetup\n"
            "/setpagedevice where{pop 1 dict dup/PageSize[");
    put_int(w, medium_w(p));
    put_int(w, medium_h(p));
    io_puts(w, "]put setpagedevice}if\n");
    if (p->copies > 1)
        io_printf(w, "/#copies %u def\n", (unsigned)p->copies);
    io_puts(w, "%%EndSetup\n");
    return io_wr_err(w);
}

static int ps_begin_page(PrOut *o, u16 number)
{
    PsState *s = (PsState *)o->state;

    s->pages++;
    s->font = -1;
    s->y = -1;
    io_printf(o->w, "%%%%Page: %u %u\n/pgsave save def\n", (unsigned)number,
              (unsigned)s->pages);
    if (o->page->landscape) {
        io_puts(o->w, "90 rotate 0 ");
        pr_put_fix(o->w, -o->page->height);
        io_puts(o->w, "translate\n");
    }
    return io_wr_err(o->w);
}

static int ps_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                   const u8 *t, u16 n)
{
    PsState *s = (PsState *)o->state;
    IoWr *w = o->w;
    char buf[PR_SHORT + 24];
    u16 k;

    if (n == 0)
        return GE_OK;
    if (font != s->font || size != s->size) {
        pr_put_fix(w, size);
        put_int(w, font);
        io_write(w, "F\n", 2);
        s->font = font;
        s->size = size;
        s->used |= (u16)(1U << font);
    }
    if (y != s->y) {
        pr_put_fix(w, o->page->height - y);
        io_write(w, "Y\n", 2);
        s->y = y;
    }
    k = pr_short_string(buf, t, n);
    if (k == 0)
        pr_put_string(w, t, n);
    k = (u16)(k + pr_fix(buf + k, x));
    buf[k++] = ' ';
    buf[k++] = 'T';
    buf[k++] = '\n';
    io_write(w, buf, k);
    return io_wr_err(w);
}

static int ps_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                   PrLen width)
{
    PrLen h = o->page->height;

    pr_put_fix(o->w, x0);
    pr_put_fix(o->w, h - y0);
    pr_put_fix(o->w, x1);
    pr_put_fix(o->w, h - y1);
    pr_put_fix(o->w, width);
    io_write(o->w, "R\n", 2);
    return io_wr_err(o->w);
}

static int ps_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen width)
{
    int i;

    for (i = 0; i < 2 * n; i += 2) {
        pr_put_fix(o->w, xy[i]);
        pr_put_fix(o->w, o->page->height - xy[i + 1]);
        io_write(o->w, i == 0 ? "N\n" : "V\n", 2);
    }
    pr_put_fix(o->w, width);
    pr_put_fix(o->w, (100 - grey) * 10L);
    io_write(o->w, "A\n", 2);
    return io_wr_err(o->w);
}

static int ps_end_page(PrOut *o)
{
    io_puts(o->w, "pgsave restore showpage\n");
    return io_wr_err(o->w);
}

static int ps_end_doc(PrOut *o, u16 pages)
{
    const PsState *s = (const PsState *)o->state;
    IoWr *w = o->w;
    const char *lead = "%%DocumentNeededResources: font ";
    int i;

    io_printf(w, "%%%%Trailer\n%%%%Pages: %u\n", (unsigned)pages);
    for (i = 0; i < PR_NFONTS; i++) {
        if (!(s->used & (1U << i)))
            continue;
        io_puts(w, lead);
        io_puts(w, pr_fonts[i].name);
        io_putc(w, '\n');
        lead = "%%+ font ";
    }
    io_puts(w, "%%EOF\n");
    return io_flush(w);
}

const PrDriver pr_drv_ps = {
    "ps", 0, ps_begin_doc, ps_begin_page, ps_text, ps_rule, ps_end_page,
    ps_end_doc, ps_area
};
