/* shpage.c -- a slide on paper (SH-4): set into a rectangle of the page with
 * the fonts and sizes of the style sheet, a paragraph at a time.
 *
 * First the text is measured. If it is too high for the slide, or a line of
 * code too wide, everything below the title gets smaller until it fits. */
#include "sh_int.h"
#include <string.h>

#define P_TITLE 0
#define P_MEASURE 1
#define P_DRAW 2
#define P_DONE 3

#define SHRINK 88               /* per cent of the size, each time */
#define SMALLEST 250            /* and not below 1/1000 of what it was */
#define OBJ_MIN PR_PT(110)
#define COL_GAP PR_PT(26)
#define ROW_PAD PR_PT(4)
#define NONE 0xFF

/* w * f / 1000 */
static PrLen scaled(PrLen w, u16 f)
{
    return w / 1000 * (PrLen)f + w % 1000 * (PrLen)f / 1000;
}

static const GssPrint *style_of(const ShPaper *p, const ShPara *a)
{
    return gss_print(p->sheet, tx_style_name(p->k->tx,
                                             a->attr & TXP_STYLE));
}

/* ================= lines ================= */

static int font_of(int font, u16 attr)
{
    if (attr & TXA_MONO)
        font = PR_COURIER | (font & 3);
    if (attr & TXA_BOLD)
        font |= PR_F_BOLD;
    if (attr & TXA_ITALIC)
        font |= PR_F_ITALIC;
    return font;
}

/* Where a line breaks, and its width in 1/1000 of the font size. */
static u32 find_break(const TxDoc *tx, u32 from, u32 end, int base,
                      u32 limit, u32 *stop, u32 *width)
{
    u8 buf[64];
    u32 pos = from, brk = 0, sum = 0;
    u16 n, i, attr;
    int font;

    *stop = end;
    while (pos < end) {
        n = tx_run(tx->text, pos, buf, (u16)GUS_MIN(end - pos, sizeof buf),
                   &attr);
        if (n == 0)
            break;
        font = font_of(base, attr);
        for (i = 0; i < n; i++) {
            if (buf[i] == ' ') {
                brk = pos + i + 1;
                *stop = pos + i;
                *width = sum;
            }
            sum += pr_char_width(font, buf[i]);
            if (sum > limit && buf[i] != ' ') {
                if (brk)
                    return brk;
                *width = sum;
                *stop = pos + i + (pos + i == from);
                return *stop;
            }
        }
        pos += n;
    }
    *stop = end;
    *width = sum;
    return end + 1;
}

u32 sh_paper_line(const TxDoc *tx, PrOut *o, u32 from, u32 end,
                  const GssPrint *g, PrLen size, PrLen x, PrLen y,
                  PrLen width, int align)
{
    u8 buf[64];
    u32 stop, units = 0;
    const u32 limit = (u32)GUS_MAX(width, 0L) * 1000 / (u32)size;
    const u32 next = find_break(tx, from, end, g->font, limit, &stop, &units);
    PrLen w;
    u16 n, attr;
    int font, rc = GE_OK;

    if (o == NULL)
        return next;
    w = (PrLen)(units / 1000 * (u32)size + units % 1000 * (u32)size / 1000);
    if (align == PR_ALIGN_CENTER)
        x += (width - w) / 2;
    else if (align == PR_ALIGN_RIGHT)
        x += width - w;
    for (; from < stop && rc == GE_OK; from += n) {
        n = tx_run(tx->text, from, buf, (u16)GUS_MIN(stop - from, sizeof buf),
                   &attr);
        if (n == 0)
            break;
        if (attr & TXA_SUG_DEL)
            continue;
        font = font_of(g->font, attr);
        w = pr_text_width(font, size, buf, n);
        rc = o->drv->text(o, x, y, font, size, buf, n);
        if (rc == GE_OK && (attr & (TXA_UNDER | TXA_SUG_INS)))
            rc = o->drv->rule(o, x, y + size / 9, x + w, y + size / 9,
                              size / 18);
        x += w;
    }
    return next;
}

/* Sets a paragraph from *y down, or only measures it with o NULL. */
static int set_para(ShPaper *p, PrOut *o, const ShPara *a, const GssPrint *g,
                    u16 scale, PrLen x, PrLen *y, PrLen width, int align)
{
    const PrLen size = GUS_MAX(scaled(g->size, scale), PR_PT(3));
    const PrLen lead = scaled(g->leading, scale);
    /* The ascender and a share of the room between lines. */
    const PrLen down = (lead - size) / 2 + size * 8 / 10;
    u32 pos = a->from;

    do {
        pos = sh_paper_line(p->k->tx, o, pos, a->end, g, size, x, *y + down,
                            width, align);
        *y += lead;
    } while (pos <= a->end);
    return o != NULL ? io_wr_err(o->w) : GE_OK;
}

/* ================= tables ================= */

static u8 row[256];

static u16 read_row(const ShPaper *p, const ShPara *a)
{
    return tx_read(p->k->tx->text, a->from, row,
                   (u16)GUS_MIN(a->end - a->from, sizeof row));
}

/* Length of the cell at `at` of a row of n bytes. */
static u16 cell_len(u16 at, u16 n)
{
    u16 k = at;

    while (k < n && row[k] != '\t')
        k++;
    return (u16)(k - at);
}

static int is_number(const u8 *s, u16 n)
{
    int digits = 0;

    for (; n > 0; n--, s++)
        if (gus_isdigit(*s))
            digits = 1;
        else if (*s >= 128 || strchr(" .,+-%$()", *s) == NULL)
            return 0;
    return digits;
}

/* Widths of the columns of the table that starts at pos; those that are
 * wider than their share give way. */
static void columns(ShPaper *p, u32 pos, u32 to, PrLen width)
{
    ShPara a;
    const GssPrint *g;
    PrLen all = 0, size;
    u16 n, at, len, i;

    memset(p->colw, 0, sizeof p->colw);
    p->ncols = 0;
    while (sh_para(p->k, &pos, to, &a) &&
           (a.kind == SK_TR || a.kind == SK_TH)) {
        g = style_of(p, &a);
        size = scaled(g->size, p->scale);
        n = read_row(p, &a);
        for (at = i = 0; at <= n && i < PR_MAX_COLS; i++) {
            len = cell_len(at, n);
            p->colw[i] = GUS_MAX(p->colw[i], pr_text_width(g->font, size,
                                                           row + at, len));
            at = (u16)(at + len + 1);
        }
        p->ncols = (u8)GUS_MAX(p->ncols, i);
    }
    for (i = 0; i < p->ncols; i++)
        all += p->colw[i] + COL_GAP;
    if (all > width)
        for (i = 0; i < p->ncols; i++)
            p->colw[i] = GUS_MAX(p->colw[i] - (all - width) / p->ncols,
                                 PR_PT(6));
}

static int put_row(ShPaper *p, PrOut *o, const ShPara *a, PrLen x, PrLen *y)
{
    const GssPrint *g = style_of(p, a);
    const PrLen size = scaled(g->size, p->scale), left = x;
    const PrLen lead = scaled(g->leading, p->scale) +
                       scaled(ROW_PAD * 2, p->scale);
    u16 n, at, len, k, i;
    PrLen w, base = *y + lead / 2 + size * 3 / 10;
    int rc = GE_OK;

    *y += lead;
    if (o == NULL)
        return GE_OK;
    n = read_row(p, a);
    for (at = i = 0; at <= n && i < p->ncols && rc == GE_OK; i++) {
        len = k = cell_len(at, n);
        while (k > 0 && (w = pr_text_width(g->font, size, row + at, k)) >
                        p->colw[i])
            k--;
        if (k > 0)
            rc = o->drv->text(o, is_number(row + at, len) ?
                              x + p->colw[i] - w : x, base, g->font, size,
                              row + at, k);
        x += p->colw[i] + COL_GAP;
        at = (u16)(at + len + 1);
    }
    if (rc == GE_OK)
        rc = o->drv->rule(o, left, *y, x - COL_GAP, *y,
                          a->kind == SK_TH ? 1000L : 300L);
    return rc;
}

/* ================= objects ================= */

static int put_object(ShPaper *p, PrOut *o, const ShPara *a, PrLen x,
                      PrLen y, PrLen w, PrLen h)
{
    char *buf = mem_palloc(SH_OBJ_TEXT);
    ShObject ob;
    const ShObjType *t;
    PrLen tw, size = scaled(PR_PT(14), p->base);
    u16 n;
    int rc;

    if (buf == NULL)
        return GE_NOMEM;
    ob.deck = p->deck;
    t = sh_object(p->k->tx, a, buf, SH_OBJ_TEXT, &ob);
    if (t != NULL && t->print != NULL &&
        t->print(&ob, o, x, y, w, h) == GE_OK) {
        mem_pfree(buf);
        return GE_OK;
    }
    rc = o->drv->rule(o, x, y, x + w, y, 500L);
    if (rc == GE_OK)
        rc = o->drv->rule(o, x, y + h, x + w, y + h, 500L);
    if (rc == GE_OK)
        rc = o->drv->rule(o, x, y, x, y + h, 500L);
    if (rc == GE_OK)
        rc = o->drv->rule(o, x + w, y, x + w, y + h, 500L);
    n = tx_read(p->k->tx->text, a->from, (u8 *)buf,
                (u16)GUS_MIN(a->end - a->from, SH_OBJ_TEXT));
    while (n > 0 && (tw = pr_text_width(PR_HELV, size, (const u8 *)buf, n)) >
                    w)
        n--;
    if (rc == GE_OK && n > 0)
        rc = o->drv->text(o, x + (w - tw) / 2, y + h / 2, PR_HELV, size,
                          (const u8 *)buf, n);
    mem_pfree(buf);
    return rc;
}

/* ================= the paragraphs ================= */

/* What stands before a list item. */
static int put_marker(ShPaper *p, PrOut *o, const ShPara *a,
                      const GssPrint *g, PrLen x, PrLen y)
{
    const PrLen size = scaled(g->size, p->scale);
    const int level = SK_LEVEL(a->kind);
    char buf[12];
    u16 n, no;
    int i;

    for (i = level + 1; i < 3; i++)
        p->num[i] = 0;
    no = ++p->num[level];
    if (o == NULL || g->marker == GSS_M_NONE)
        return GE_OK;
    if (g->marker == GSS_M_BULLET)
        n = gus_fmt(buf, sizeof buf, "\225");
    else if (g->marker == GSS_M_DASH)
        n = gus_fmt(buf, sizeof buf, "-");
    else if (g->marker == GSS_M_ALPHA && no <= 26)
        n = gus_fmt(buf, sizeof buf, "%c.", 'a' + no - 1);
    else
        n = gus_fmt(buf, sizeof buf, "%u.", (unsigned)no);
    return o->drv->text(o, x + scaled(g->indent_left + g->indent_first,
                                      p->scale),
                        y + (scaled(g->leading, p->scale) - size) / 2 +
                        size * 8 / 10, g->font & ~3, size,
                        (const u8 *)buf, n);
}

/* 1 if a line of code is wider than the text. */
static int too_wide(const ShPaper *p, const ShPara *a, const GssPrint *g,
                    PrLen width)
{
    const u32 n = GUS_MIN(a->end - a->from, 1000);

    return (PrLen)n * pr_char_width(g->font, 'x') / 1000 *
           (scaled(g->size, p->scale) / 10) / 100 > width / 1000;
}

/* Sets or measures the paragraph a; p->at follows. */
static int one_para(ShPaper *p, PrOut *o, const ShPara *a)
{
    const GssPrint *g = style_of(p, a);
    const u8 what = (u8)(a->kind & SK_WHAT);
    const PrLen left = scaled(g->indent_left, p->scale);
    const PrLen x = p->bx + (p->col ? p->w - p->bw : 0);
    PrLen y = p->by + p->at;
    int rc = GE_OK, align = g->align;

    /* What does not fit at the smallest size is left out. */
    if (o != NULL && p->at >= p->bh)
        return GE_OK;
    if (what != SK_LI && what != SK_OL)
        memset(p->num, 0, sizeof p->num);
    if (what == SK_TR || what == SK_TH) {
        if (p->first)
            columns(p, a->from, p->col || !p->split ? p->s.to : p->split,
                    p->bw);
        rc = put_row(p, o, a, x, &y);
        p->first = 0;
    } else {
        p->first = 1;
        if (what == SK_OBJECT) {
            if (o == NULL)
                p->objects++;
            else
                rc = put_object(p, o, a, x, y, p->bw,
                                GUS_MIN(p->left, p->bh - p->at));
            y += o == NULL ? 0 : p->left;
        } else {
            if (p->at > 0)
                y += scaled(g->space_before, p->scale);
            if (what == SK_LI || what == SK_OL)
                rc = put_marker(p, o, a, g, x, y);
            if (p->s.layout == SL_TITLE)
                align = PR_ALIGN_CENTER;
            else if (p->s.layout == SL_QUOTE && what == SK_P)
                align = PR_ALIGN_RIGHT;
            if (what == SK_CODE && too_wide(p, a, g, p->bw))
                p->wide = 1;
            if (rc == GE_OK)
                rc = set_para(p, o, a, g, p->scale, x + left, &y,
                              p->bw - left -
                              scaled(g->indent_right, p->scale), align);
        }
        y += scaled(g->space_after, p->scale);
    }
    p->at = y - p->by;
    return rc;
}

/* Makes the next paragraph the first one of the text or of the second
 * column. */
static void restart(ShPaper *p, int col)
{
    p->col = (u8)col;
    p->at = 0;
    p->first = 1;
    memset(p->num, 0, sizeof p->num);
    if (col == 0) {
        p->pos = p->s.body;
        p->objects = 0;
        p->wide = 0;
    }
}

/* The next paragraph of the text: 0 behind the last one. */
static int next_para(ShPaper *p, ShPara *a)
{
    while (sh_para(p->k, &p->pos, p->s.to, a)) {
        if (a->kind == SK_NOTE)
            continue;
        if (p->split && !p->col && a->from >= p->split) {
            p->used = p->at;
            restart(p, 1);
        }
        return 1;
    }
    return 0;
}

/* ================= a slide ================= */

/* Puts the title up and finds the room below it. */
static int put_title(ShPaper *p)
{
    ShPara a;
    const GssPrint *g;
    u32 pos = p->s.from;
    PrLen y = p->y;
    int rc = GE_OK, line = p->theme->rule && p->s.layout != SL_TITLE;

    p->bx = p->x;
    p->bw = p->w;
    if (p->s.titled && p->s.layout != SL_TITLE &&
        sh_para(p->k, &pos, p->s.to, &a)) {
        g = style_of(p, &a);
        rc = set_para(p, p->o, &a, g, p->base, p->x, &y, p->w, g->align);
        if (rc == GE_OK && line) {
            y += scaled(PR_PT(4), p->base);
            rc = p->o->drv->rule(p->o, p->x, y, p->x + p->w, y,
                                 scaled(PR_PT(2), p->base));
        }
        y += scaled(g->space_after, p->base);
    }
    p->by = y;
    p->bh = GUS_MAX(p->y + p->h - y, PR_PT(4));
    if (p->s.layout == SL_TWO) {
        p->split = sh_split(p->k, &p->s);
        if (p->split >= p->s.to)
            p->split = 0;
        p->bw = (p->w - scaled(PR_PT(30), p->base)) / 2;
    }
    return rc;
}

/* The title of a title slide goes in the middle, with the text below it. */
static int put_middle(ShPaper *p)
{
    ShPara a;
    const GssPrint *g;
    u32 pos = p->s.from;
    PrLen h = 0, y;
    int rc = GE_OK;

    if (!p->s.titled || !sh_para(p->k, &pos, p->s.to, &a))
        return GE_OK;
    g = style_of(p, &a);
    (void)set_para(p, NULL, &a, g, p->base, p->x, &h, p->w, 0);
    y = p->y + GUS_MAX((p->h - h - p->used) / 2, 0L);
    rc = set_para(p, p->o, &a, g, p->base, p->x, &y, p->w, PR_ALIGN_CENTER);
    p->by = y + scaled(g->space_after, p->base);
    p->bh = GUS_MAX(p->y + p->h - p->by, PR_PT(4));
    return rc;
}

/* All is measured: smaller, or go on to setting it. */
static int fit(ShPaper *p)
{
    PrLen room = p->bh;

    p->used = GUS_MAX(p->used, p->at);
    p->left = OBJ_MIN;
    if (p->s.layout == SL_TITLE)
        room = p->h / 2;
    if ((p->used + p->objects * scaled(OBJ_MIN, p->base) > room || p->wide) &&
        p->scale > (u16)((u32)p->base * SMALLEST / 1000)) {
        p->scale = (u16)((u32)p->scale * SHRINK / 100);
        p->used = 0;
        restart(p, 0);
        return GE_OK;
    }
    if (p->objects)
        p->left = GUS_MAX((room - p->used) / p->objects, PR_PT(8));
    p->phase = P_DRAW;
    if (p->s.layout == SL_TITLE) {
        restart(p, 0);
        return put_middle(p);
    }
    if (p->s.layout == SL_QUOTE && !p->objects && p->used < room) {
        p->by += (room - p->used) / 2;
        p->bh = p->used;
    }
    restart(p, 0);
    return GE_OK;
}

void sh_paper_begin(ShPaper *p, ShDeck *k, const GssSheet *sheet,
                    const char *deck, PrOut *o, const ShSlide *s, PrLen x,
                    PrLen y, PrLen w, PrLen h, PrLen design_w)
{
    memset(p, 0, sizeof *p);
    p->k = k;
    p->sheet = sheet;
    p->theme = sh_theme(k->tx);
    p->deck = deck;
    p->o = o;
    p->s = *s;
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->scale = p->base = (u16)GUS_MIN(w / (design_w / 1000), 4000L);
}

int sh_paper_step(ShPaper *p)
{
    ShPara a;
    int rc = GE_OK;

    switch (p->phase) {
    case P_TITLE:
        rc = put_title(p);
        p->phase = P_MEASURE;
        restart(p, 0);
        break;
    case P_MEASURE:
        if (next_para(p, &a))
            rc = one_para(p, NULL, &a);
        else
            rc = fit(p);
        break;
    case P_DRAW:
        if (next_para(p, &a))
            rc = one_para(p, p->o, &a);
        else
            p->phase = P_DONE;
        break;
    default:
        return GE_OK;
    }
    return rc != GE_OK ? rc : GE_BUSY;
}
