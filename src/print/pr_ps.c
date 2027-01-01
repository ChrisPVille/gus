/* pr_ps.c -- PostScript Level 1 driver (PR-4), conforming to the DSC.
 *
 * The procedures of the prolog, with their operands:
 *   size font F    select font number `font`, loading it on first use
 *   y Y            set the baseline
 *   (text) x T     show text at x on the baseline
 *   [(text) k ...] x K    the same, moved by k after a piece: kerning
 *   (text) x e J   the same with e added to every space; for K: e W before it
 *   x0 y0 x1 y1 w R    draw a rule
 *   x y N, x y V       corners of an area
 *   w g A              fill it with grey g, and draw its edge if w > 0
 *   w h P          the medium of the page, if it is not the present one
 *   BE EE          before and after an EPS file, as in Adobe's Technical Note
 *                  5002, section "Guidelines for Importing EPS Files"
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
    PrLen each;                 /* added to spaces, see W */
    u8 open;                    /* between begin_page and end_page */
    PrLen width, height;        /* medium of the first page, in points */
    u8 landscape;               /* and its orientation */
    u8 mixed;                   /* there was a page with others */
} PsState;

static void put_int(IoWr *w, PrLen v)
{
    io_put_i32(w, v);
    io_putc(w, ' ');
}

/* A line of the header: the title without anything but plain text. */
static void put_title(IoWr *w, const char *s)
{
    IO_PUT_CODE(w, "%%Title: ");
    for (; *s != 0; s++)
        io_putc(w, pr_char_in(PR_CS_ASCII, (u8)*s));
    io_putc(w, '\n');
}

/* The glyphs of the characters from 128 on: EN is StandardEncoding with these
 * in the upper half, and two in the lower. Fonts in old printers have no euro:
 * L puts an E there. */
static const char PR_CODE pro_names[] =
    "EN 128[/Euro/.notdef/quotesinglbase/florin/quotedblbase/ellipsis\n"
    "/dagger/daggerdbl/circumflex/perthousand/Scaron/guilsinglleft/OE\n"
    "/.notdef/Zcaron/.notdef/.notdef/quoteleft/quoteright/quotedblleft\n"
    "/quotedblright/bullet/endash/emdash/tilde/trademark/scaron\n"
    "/guilsinglright/oe/.notdef/zcaron/Ydieresis\n";
static const char PR_CODE pro_signs[] =
    "/space/exclamdown/cent/sterling/currency/yen/brokenbar/section\n"
    "/dieresis/copyright/ordfeminine/guillemotleft/logicalnot/hyphen\n"
    "/registered/macron/degree/plusminus/twosuperior/threesuperior/acute\n"
    "/mu/paragraph/periodcentered/cedilla/onesuperior/ordmasculine\n"
    "/guillemotright/onequarter/onehalf/threequarters/questiondown\n";
static const char PR_CODE pro_letters[] =
    "/Agrave/Aacute/Acircumflex/Atilde/Adieresis/Aring/AE/Ccedilla/Egrave\n"
    "/Eacute/Ecircumflex/Edieresis/Igrave/Iacute/Icircumflex/Idieresis/Eth\n"
    "/Ntilde/Ograve/Oacute/Ocircumflex/Otilde/Odieresis/multiply/Oslash\n"
    "/Ugrave/Uacute/Ucircumflex/Udieresis/Yacute/Thorn/germandbls\n";
static const char PR_CODE pro_small[] =
    "/agrave/aacute/acircumflex/atilde/adieresis/aring/ae/ccedilla/egrave\n"
    "/eacute/ecircumflex/edieresis/igrave/iacute/icircumflex/idieresis/eth\n"
    "/ntilde/ograve/oacute/ocircumflex/otilde/odieresis/divide/oslash\n"
    "/ugrave/uacute/ucircumflex/udieresis/yacute/thorn/ydieresis\n"
    "]putinterval\n";

/* The procedures of the header. On DOS they lie in the code segment, which only
 * the functions of this file read. */
static const char PR_CODE pro_font[] =
    "/L{dup FN exch get findfont 1 index 12 ne{\n"
    "dup/CharStrings known{dup/CharStrings get/Euro known not\n"
    "{EN 128/E put}if}if\n"
    "dup length dict begin{1 index/FID ne{def}{pop pop}ifelse}forall\n"
    "/Encoding EN def currentdict end\n"
    "1 index 10 string cvs cvn exch definefont}if\n"
    "FT 3 1 roll put}bind def\n";
static const char PR_CODE pro_text[] =
    "/F{dup FT exch get null eq{dup L}if\n"
    "FT exch get exch scalefont setfont}bind def\n"
    "/Y{/cy exch def}bind def\n"
    "/T{cy moveto show}bind def\n"
    "/ex 0 def/W{/ex exch def}bind def\n"
    "/J{/ex exch def cy moveto ex 0 32 4 -1 roll widthshow}bind def\n"
    "/K{cy moveto{dup type/stringtype eq{ex 0 32 4 -1 roll widthshow}\n"
    "{0 rmoveto}ifelse}forall}bind def\n";
static const char PR_CODE pro_lines[] =
    "/R{setlinewidth moveto lineto stroke}bind def\n"
    "/N{newpath moveto}bind def /V{lineto}bind def\n"
    "/A{closepath gsave setgray fill grestore dup 0 gt\n"
    "{setlinewidth stroke}{pop newpath}ifelse}bind def\n";
static const char PR_CODE pro_media[] =
    "/P{/setpagedevice where{pop 2 copy currentpagedevice/PageSize get\n"
    "aload pop 3 -1 roll eq 3 1 roll eq and{pop pop}{2 array astore\n"
    "1 dict dup/PageSize 4 -1 roll put setpagedevice}ifelse}\n"
    "{pop pop}ifelse}bind def\n";
static const char PR_CODE pro_eps[] =
    "/BE{/GusSave save def/GusDicts countdictstack def\n"
    "/GusOps count 1 sub def userdict begin/showpage{}def\n"
    "0 setgray 0 setlinecap 1 setlinewidth 0 setlinejoin\n"
    "10 setmiterlimit[]0 setdash newpath\n"
    "/languagelevel where{pop languagelevel 1 ne\n"
    "{false setstrokeadjust false setoverprint}if}if}bind def\n";
static const char PR_CODE pro_end[] =
    "/EE{count GusOps sub{pop}repeat\n"
    "countdictstack GusDicts sub{end}repeat GusSave restore}bind def\n"
    "%%EndResource\n%%EndProlog\n";

/* The comments before it, and the setup. */
static const char PR_CODE hd_maker[] =
    "%%Creator: " PR_MAKER "\n%%LanguageLevel: 1\n"
    "%%DocumentData: Clean7Bit\n%%BoundingBox: 0 0 ";
static const char PR_CODE hd_end[] =
    "\n%%Pages: (atend)\n%%PageOrder: Ascend\n"
    "%%DocumentNeededResources: (atend)\n"
    "%%DocumentSuppliedResources: procset GUS-print 1.0 0\n"
    "%%EndComments\n"
    "%%BeginProlog\n%%BeginResource: procset GUS-print 1.0 0\n";

/* The prologue lies in the code segment of this overlay section (PR_CODE).
 * On DOS it must be read by index from the function that names the array:
 * a pointer to it carries the segment the linker gave the section, which is
 * not where the overlay manager loaded it, and the output was machine code. */
#define put_code(w, s) PR_PUT_CODE(w, s)

/* An EPS file has a dictionary of its own, to leave that of the document it goes
 * into as it is. */
static void put_prolog(IoWr *w, int eps)
{
    int i;

    put_code(w, hd_end);
    if (eps)
        IO_PUT_CODE(w, "40 dict begin\n");
    io_puts(w, "/FN [");
    for (i = 0; i < PR_NFONTS; i++) {
        io_puts(w, i % 4 == 0 ? "\n/" : " /");
        io_puts(w, pr_fonts[i].name);
    }
    IO_PUT_CODE(w, "] def\n/FT ");
    io_put_i32(w, PR_NFONTS);
    IO_PUT_CODE(w, " array def\n"
            "/EN StandardEncoding 256 array copy def\n"
            "EN 39/quotesingle put EN 96/grave put\n");
    put_code(w, pro_names);
    put_code(w, pro_signs);
    put_code(w, pro_letters);
    put_code(w, pro_small);
    put_code(w, pro_font);
    put_code(w, pro_text);
    put_code(w, pro_lines);
    put_code(w, pro_media);
    put_code(w, pro_eps);
    put_code(w, pro_end);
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

static int ps_spread(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *t, u16 n, PrLen each);

/* No picture on a page that is left out. */
static int ps_eps(PrOut *o, const char *path, const PrEpsAt *at,
                  PrEpsCopy **copy)
{
    return ((PsState *)o->state)->open ? pr_eps_ps(o, path, at, copy) : GE_OK;
}

static const PrDriverX ps_x = { NULL, NULL, ps_eps, ps_spread };

static int ps_begin_doc(PrOut *o)
{
    const PrPage *p = o->page;
    const int eps = o->eps;
    IoWr *w = o->w;
    PsState *s = (PsState *)mem_pcalloc(sizeof(PsState));

    if (s == NULL)
        return GE_NOMEM;
    o->state = s;
    o->x = &ps_x;
    s->width = medium_w(p);
    s->height = medium_h(p);
    s->landscape = p->landscape != 0;
    io_puts(w, eps ? "%!PS-Adobe-3.0 EPSF-3.0\n" : "%!PS-Adobe-3.0\n");
    put_title(w, p->title);
    put_code(w, hd_maker);
    put_int(w, medium_w(p));
    io_put_i32(w, medium_h(p));
    if (!eps) {
        IO_PUT_CODE(w, "\n%%DocumentMedia: Plain ");
        put_int(w, medium_w(p));
        put_int(w, medium_h(p));
        IO_PUT_CODE(w, "0 () ()\n%%Orientation: ");
        io_puts(w, p->landscape ? "Landscape" : "Portrait");
    }
    put_prolog(w, eps);
    if (eps)
        return io_wr_err(w);
    IO_PUT_CODE(w, "%%BeginSetup\n"
            "/setpagedevice where{pop 1 dict dup/PageSize[");
    put_int(w, medium_w(p));
    put_int(w, medium_h(p));
    IO_PUT_CODE(w, "]put setpagedevice}if\n");
    if (p->copies > 1)
        io_printf(w, "/#copies %u def\n", (unsigned)p->copies);
    IO_PUT_CODE(w, "%%EndSetup\n");
    return io_wr_err(w);
}

static int ps_begin_page(PrOut *o, u16 number)
{
    PsState *s = (PsState *)o->state;
    const PrLen w = medium_w(o->page), h = medium_h(o->page);

    s->pages++;
    s->font = -1;
    s->y = -1;
    s->each = 0;
    s->open = 1;
    io_printf(o->w, "%%%%Page: %u %u\n", (unsigned)number,
              (unsigned)s->pages);
    if (w != s->width || h != s->height ||
        (o->page->landscape != 0) != s->landscape)
        s->mixed = 1;
    if (s->mixed) {
        IO_PUT_CODE(o->w, "%%PageBoundingBox: 0 0 ");
        put_int(o->w, w);
        put_int(o->w, h);
        IO_PUT_CODE(o->w, "\n%%PageOrientation: ");
        io_puts(o->w, o->page->landscape ? "Landscape" : "Portrait");
        IO_PUT_CODE(o->w, "\n%%BeginPageSetup\n");
        put_int(o->w, w);
        put_int(o->w, h);
        IO_PUT_CODE(o->w, "P\n%%EndPageSetup\n");
    }
    IO_PUT_CODE(o->w, "/pgsave save def\n");
    if (o->page->landscape) {
        IO_PUT_CODE(o->w, "90 rotate 0 ");
        pr_put_fix(o->w, -o->page->height);
        IO_PUT_CODE(o->w, "translate\n");
    }
    return io_wr_err(o->w);
}

/* Writes "[(T)-0.77(o)]". */
static void put_kerned(IoWr *w, int font, PrLen size, const u8 *t, u16 n)
{
    char buf[PR_SHORT + 24];
    u16 i, k;
    int kern;

    io_putc(w, '[');
    for (; n > 0; t += i, n = (u16)(n - i)) {
        i = pr_kern_next(font, t, n, &kern);
        k = pr_short_string(buf, t, i);
        if (k == 0)
            pr_put_string(w, t, i);
        if (kern < 0)
            k = (u16)(k + pr_fix(buf + k, -pr_scale((u32)-kern, size)));
        else if (kern > 0)
            k = (u16)(k + pr_fix(buf + k, pr_scale((u32)kern, size)));
        io_write(w, buf, k);
    }
    io_putc(w, ']');
}

static int ps_spread(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *t, u16 n, PrLen each)
{
    PsState *s = (PsState *)o->state;
    IoWr *w = o->w;
    char buf[PR_SHORT + 32], op = each != 0 ? 'J' : 'T';
    int kern;
    u16 k;

    if (n == 0 || !s->open)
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
    k = 0;
    if ((o->page->type & PR_TYPE_KERN) &&
        pr_kern_next(font, t, n, &kern) < n) {
        op = 'K';
        if (each != s->each) {
            pr_put_fix(w, each);
            io_write(w, "W\n", 2);
        }
        put_kerned(w, font, size, t, n);
    } else {
        k = pr_short_string(buf, t, n);
        if (k == 0)
            pr_put_string(w, t, n);
    }
    k = (u16)(k + pr_fix(buf + k, x));
    buf[k++] = ' ';
    if (op == 'J') {
        k = (u16)(k + pr_fix(buf + k, each));
        buf[k++] = ' ';
    }
    if (op != 'T')
        s->each = each;
    buf[k++] = op;
    buf[k++] = '\n';
    io_write(w, buf, k);
    return io_wr_err(w);
}

static int ps_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                   const u8 *t, u16 n)
{
    return ps_spread(o, x, y, font, size, t, n, 0);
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
    ((PsState *)o->state)->open = 0;
    IO_PUT_CODE(o->w, "pgsave restore showpage\n");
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
    if (o->eps)
        io_puts(w, "end\n");
    io_puts(w, "%%EOF\n");
    return io_flush(w);
}

const PrDriver pr_drv_ps = {
    "ps", 0, ps_begin_doc, ps_begin_page, ps_text, ps_rule, ps_end_page,
    ps_end_doc, ps_area
};
