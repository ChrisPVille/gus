/* pr_mark.c -- what a driver may have besides text and lines: destinations,
 * links and headings (PR-19), pictures (PR-17). The frame that stands for a
 * picture; the table of drivers. */
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"
#include <string.h>

u8 pr_compress = 1;

const PrDriver *pr_driver(const char *name)
{
    static const PrDriver *const all[] = {
        &pr_drv_ps, &pr_drv_pdf, &pr_drv_pcl, &pr_drv_text, &pr_drv_fx,
        &pr_drv_lq
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(all); i++)
        if (gus_stricmp(all[i]->name, name) == 0)
            return all[i];
    return NULL;
}

/* ---- marks ---- */

static int mark(PrOut *o, PrMark *m)
{
    return o->x != NULL && o->x->mark != NULL ? o->x->mark(o, m) : GE_OK;
}

int pr_mark_dest(PrOut *o, u16 dest, PrLen x, PrLen y)
{
    PrMark m;

    if (dest == 0 || dest > PR_DEST_MAX)
        return GE_OK;
    memset(&m, 0, sizeof m);
    m.kind = PR_M_DEST;
    m.id = dest;
    m.x0 = x;
    m.y0 = y;
    return mark(o, &m);
}

int pr_mark_link(PrOut *o, u16 dest, PrLen x0, PrLen y0, PrLen x1, PrLen y1)
{
    PrMark m;

    if (dest == 0 || dest > PR_DEST_MAX)
        return GE_OK;
    memset(&m, 0, sizeof m);
    m.kind = PR_M_LINK;
    m.id = dest;
    m.x0 = x0;
    m.y0 = y0;
    m.x1 = x1;
    m.y1 = y1;
    return mark(o, &m);
}

int pr_mark_head(PrOut *o, int level, PrLen y, const u8 *text, u16 n)
{
    PrMark m;

    if (level < 1)
        return GE_OK;
    memset(&m, 0, sizeof m);
    m.kind = PR_M_HEAD;
    m.id = (u16)GUS_MIN(level, PR_LEVELS);
    m.y0 = y;
    m.text = text;
    m.len = GUS_MIN(n, PR_HEAD_MAX);
    return mark(o, &m);
}

/* ---- pictures ---- */

/* A frame with the name of the file in the middle. */
static int frame(PrOut *o, const char *path, PrLen x, PrLen y, PrLen w,
                 PrLen h)
{
    const PrDriver *d = o->drv;
    const char *name = os_path_base(path);
    const PrLen cw = pr_cell_w(o->page), ch = pr_cell_h(o->page);
    PrLen size = PR_PT(9), base, x1 = x + w, y1 = y + h, tw;
    u16 n = (u16)strlen(name);
    int font = PR_HELV, rc;

    if (d->fixed_pitch) {       /* the frame takes the cells at the edges */
        font = PR_COURIER;
        size = cw / 6 * 10;
        x1 -= cw;
        y += ch / 2;
        y1 = y + (h / ch - 1) * ch;
    }
    while (n > 0 && pr_text_width(font, size, (const u8 *)name, n) >
           w - 2 * cw)
        n--;
    tw = pr_text_width(font, size, (const u8 *)name, n);
    base = y + (y1 - y) / 2 + size / 3;
    tw = x + (w - tw) / 2;
    if (d->fixed_pitch) {
        base = y + (h / ch - 1) / 2 * ch;
        tw = x + (tw - x) / cw * cw;
    }
    rc = d->rule(o, x, y, x1, y, 500L);
    if (rc == GE_OK && n > 0 && (!d->fixed_pitch || h / ch > 2))
        rc = d->text(o, tw, base, font, size, (const u8 *)name, n);
    if (rc == GE_OK && y1 > y)
        rc = d->rule(o, x, y1, x1, y1, 500L);
    if (d->fixed_pitch) {       /* beside the rows between them */
        y += ch / 2;
        y1 -= ch / 2;
    }
    if (rc == GE_OK && y < y1)
        rc = d->rule(o, x, y, x, y1, 500L);
    if (rc == GE_OK && y < y1)
        rc = d->rule(o, x1, y, x1, y1, 500L);
    return rc;
}

int pr_eps_begin(PrOut *o, const char *path, const PrEpsAt *at,
                 PrEpsCopy **copy)
{
    int rc;

    *copy = NULL;
    if (o->x != NULL && o->x->eps != NULL && at->box.x1 > at->box.x0) {
        rc = o->x->eps(o, path, at, copy);
        if (rc == GE_OK)
            return rc;
        if (io_wr_err(o->w) != GE_OK)
            return io_wr_err(o->w);
    }
    return frame(o, path, at->x, at->y, at->w, at->h);
}

int pr_put_eps(PrOut *o, const char *path, PrLen x, PrLen y, PrLen w,
               PrLen h)
{
    PrEpsCopy *copy;
    PrEpsAt at;
    int rc = GE_NOTFOUND;

    at.x = x;
    at.y = y;
    at.w = w;
    at.h = h;
    if (o->x != NULL && o->x->eps != NULL)
        rc = pr_eps_info(path, &at.box);
    if (rc != GE_OK)
        return frame(o, path, x, y, w, h);
    rc = pr_eps_begin(o, path, &at, &copy);
    while (rc == GE_OK && copy != NULL) {
        rc = pr_eps_step(o, copy);
        if (rc == GE_BUSY) {
            rc = GE_OK;
        } else {
            pr_eps_free(copy);
            copy = NULL;
        }
    }
    pr_eps_free(copy);
    return rc;
}
