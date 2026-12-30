/* gsssheet.c -- style sheets in memory: the built-in defaults of
 * docs/formats/gss.md and the lookup of styles by name. */
#include "gss_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define D_KEEP 1
#define D_NOWIDOW 2
#define D_ROW 4
#define D_HEAD 8

/* A line of the table of defaults; measures in points. */
typedef struct Def {
    char name[8];
    u8 font, align, flags, marker, level;
    i8 size, lead, before, after, left, right, first;
    u8 screen, indent;
} Def;

#define HELV_B (PR_HELV + PR_F_BOLD)

/* In the order of the TXS_* numbers.
 * CONTRACT NOTE: gss.md gives no spacing for tr and th. Inside a table row
 * the space of `p` (0 above, 6 below) would push the text against the upper
 * rule, so rows have 2 points on either side. */
static const Def defs[TXS_USER] = {
    { "p", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_NONE, 1,
      11, 13, 0, 6, 0, 0, 0, 0, 0 },
    { "h1", HELV_B, PR_ALIGN_LEFT, D_KEEP, GSS_M_NONE, 1,
      18, 22, 18, 9, 0, 0, 0, GSS_S_BOLD | GSS_S_UPPER, 0 },
    { "h2", HELV_B, PR_ALIGN_LEFT, D_KEEP, GSS_M_NONE, 1,
      14, 17, 14, 6, 0, 0, 0, GSS_S_BOLD, 0 },
    { "h3", HELV_B, PR_ALIGN_LEFT, D_KEEP, GSS_M_NONE, 1,
      12, 15, 12, 4, 0, 0, 0, GSS_S_BOLD | GSS_S_UNDER, 0 },
    { "h4", HELV_B + PR_F_ITALIC, PR_ALIGN_LEFT, D_KEEP, GSS_M_NONE, 1,
      11, 13, 10, 3, 0, 0, 0, GSS_S_UNDER, 0 },
    { "li", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_BULLET, 1,
      11, 13, 0, 2, 18, 0, -12, 0, 2 },
    { "li2", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_DASH, 2,
      11, 13, 0, 2, 36, 0, -12, 0, 4 },
    { "li3", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_BULLET, 3,
      11, 13, 0, 2, 54, 0, -12, 0, 6 },
    { "ol", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_NUMBER, 1,
      11, 13, 0, 2, 18, 0, -18, 0, 2 },
    { "ol2", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_ALPHA, 2,
      11, 13, 0, 2, 36, 0, -18, 0, 4 },
    { "ol3", PR_TIMES, PR_ALIGN_LEFT, 0, GSS_M_NUMBER, 3,
      11, 13, 0, 2, 54, 0, -18, 0, 6 },
    { "quote", PR_TIMES + PR_F_ITALIC, PR_ALIGN_LEFT, 0, GSS_M_NONE, 1,
      11, 13, 0, 6, 24, 24, 0, 0, 4 },
    { "code", PR_COURIER, PR_ALIGN_LEFT, D_NOWIDOW, GSS_M_NONE, 1,
      9, 11, 0, 0, 12, 0, 0, GSS_S_DIM, 0 },
    { "caption", PR_HELV, PR_ALIGN_CENTER, 0, GSS_M_NONE, 1,
      9, 11, 0, 9, 0, 0, 0, GSS_S_CENTER | GSS_S_DIM, 0 },
    { "title", HELV_B, PR_ALIGN_CENTER, 0, GSS_M_NONE, 1,
      24, 28, 0, 18, 0, 0, 0, GSS_S_BOLD | GSS_S_CENTER | GSS_S_UPPER, 0 },
    { "tr", PR_TIMES, PR_ALIGN_LEFT, D_ROW, GSS_M_NONE, 1,
      10, 12, 2, 2, 0, 0, 0, GSS_S_ROW, 0 },
    { "th", PR_TIMES + PR_F_BOLD, PR_ALIGN_LEFT, D_ROW | D_HEAD, GSS_M_NONE,
      1, 10, 12, 2, 2, 0, 0, 0, GSS_S_ROW | GSS_S_BOLD, 0 }
};

int gss_builtin(const char *name)
{
    int i;

    for (i = 0; i < TXS_USER; i++)
        if (strcmp(defs[i].name, name) == 0)
            return i;
    return -1;
}

void gss_marker_screen(GssStyle *d)
{
    GssScreen *c = &d->screen;

    c->flags &= (u8)~(GSS_S_NUMBER | GSS_S_ALPHA);
    c->prefix[0] = '\0';
    switch (d->print.marker) {
    case GSS_M_BULLET:
        strcpy(c->prefix, "* ");
        break;
    case GSS_M_DASH:
        strcpy(c->prefix, "- ");
        break;
    case GSS_M_NUMBER:
        c->flags |= GSS_S_NUMBER;
        break;
    case GSS_M_ALPHA:
        c->flags |= GSS_S_ALPHA;
        break;
    }
}

void gss_default(GssStyle *d, int id)
{
    const Def *f = &defs[id];
    GssPrint *p = &d->print;

    memset(d, 0, sizeof *d);
    strcpy(d->name, f->name);
    d->defined = 1;
    d->level = f->level;
    p->font = f->font;
    p->align = f->align;
    p->keep_next = (f->flags & D_KEEP) != 0;
    p->widow_ctl = (f->flags & D_NOWIDOW) == 0;
    p->marker = f->marker;
    p->row = (f->flags & D_ROW) != 0;
    p->header_row = (f->flags & D_HEAD) != 0;
    p->size = PR_PT(f->size);
    p->leading = PR_PT(f->lead);
    p->space_before = PR_PT(f->before);
    p->space_after = PR_PT(f->after);
    p->indent_left = PR_PT(f->left);
    p->indent_right = PR_PT(f->right);
    p->indent_first = PR_PT(f->first);
    d->screen.flags = f->screen;
    d->screen.indent = f->indent;
    gss_marker_screen(d);
}

void gss_reset(GssSheet *s)
{
    int i;

    while (s->nuser > 0)
        mem_pfree(s->user[--s->nuser]);
    for (i = 0; i < TXS_USER; i++)
        gss_default(&s->builtin[i], i);
}

/* CONTRACT NOTE: the comment on gss_new speaks of the styles of a document,
 * but there is no document to pass. Its own styles are "unknown" until a
 * sheet defines them, and gss_screen remembers the names it is asked for. */
int gss_new(GssSheet **out)
{
    GssSheet *s = (GssSheet *)mem_pcalloc(sizeof(GssSheet));

    *out = s;
    if (s == NULL)
        return GE_NOMEM;
    s->self = s;
    s->unknown.flags = GSS_S_DIM;
    strcpy(s->unknown.prefix, "@ ");
    gss_reset(s);
    return GE_OK;
}

void gss_free(GssSheet *s)
{
    if (s == NULL)
        return;
    while (s->nuser > 0)
        mem_pfree(s->user[--s->nuser]);
    mem_pfree(s->base);
    mem_pfree(s);
}

const char *gss_style_name(const GssSheet *s, u16 i)
{
    u16 k;

    (void)gss_read_more(s->self);
    for (k = 0; k < s->nuser; k++)
        if (s->user[k]->defined && i-- == 0)
            return s->user[k]->name;
    return NULL;
}

/* The style with this name if the sheet has it, else NULL. Without
 * gss_read_more(): what a module adds has no such styles. */
static const GssPrint *own_style(const GssSheet *s, const char *name)
{
    u16 i;

    for (i = 0; i < s->nuser; i++)
        if (s->user[i]->defined && strcmp(s->user[i]->name, name) == 0)
            return &s->user[i]->print;
    return NULL;
}

void gss_page_fonts(PrPage *page, const GssSheet *sheet)
{
    const u8 body = (u8)(sheet->builtin[TXS_P].print.font & ~3);
    const GssPrint *p = own_style(sheet, "header");

    page->header_font = p != NULL ? p->font : body;
    if (p != NULL)
        page->header_size = p->size;
    p = own_style(sheet, "footer");
    page->footer_font = p != NULL ? p->font : body;
    if (p != NULL)
        page->footer_size = p->size;
}

GssStyle *gss_find(const GssSheet *s, const char *name)
{
    int id = gss_builtin(name);
    u16 i;

    if (id >= 0)
        return &s->self->builtin[id];
    if (s->more)
        (void)gss_read_more(s->self);
    for (i = 0; i < s->nuser; i++)
        if (strcmp(s->user[i]->name, name) == 0)
            return s->user[i];
    return NULL;
}

GssStyle *gss_add(GssSheet *s, const char *name)
{
    GssStyle *d;

    s->plain = 0;
    if (s->nuser == GUS_COUNT(s->user))
        return NULL;
    d = (GssStyle *)mem_pcalloc(sizeof(GssStyle));
    if (d == NULL)
        return NULL;
    gus_strlcpy(d->name, name, sizeof d->name);
    s->user[s->nuser++] = d;
    return d;
}

const GssStyle *gss_resolve(const GssSheet *s, const char *name)
{
    const GssStyle *d = name != NULL ? gss_find(s, name) : NULL;

    return d != NULL && d->defined ? d : &s->builtin[TXS_P];
}

const GssPrint *gss_print(const GssSheet *s, const char *style)
{
    return &gss_resolve(s, style)->print;
}

/* CONTRACT NOTE: the prefix "@name " of an unknown style has room for seven
 * characters of the name; a longer one is cut. */
const GssScreen *gss_screen(const GssSheet *s, const char *style)
{
    GssStyle *d;
    char *q;

    if (style == NULL)
        return &s->unknown;
    d = gss_find(s, style);
    if (d == NULL) {
        d = gss_add(s->self, style);
        if (d == NULL)
            return &s->unknown;
        d->screen.flags = GSS_S_DIM;
        q = d->screen.prefix;
        *q++ = '@';
        gus_strlcpy(q, style, sizeof d->screen.prefix - 2);
        strcat(q, " ");
    }
    return &d->screen;
}
