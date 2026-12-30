/* pr_sect.c -- sections and their columns (PR-13), columns that end at the
 * same height, and the pages of destinations.
 *
 * A PR_PARA_SECTION becomes a record of its own in the queue. The layout
 * waits until that is the first one and everything before it has been output,
 * because the lines after it may have another width.
 *
 * COLUMNS OF EQUAL HEIGHT: the lines of such a strip stay in the queue until
 * they fill all its columns; then nothing can be made even on this page. If
 * the section ends before that, the least height is found at which they fit,
 * by halving; every try fills the columns with what is in the queue as
 * pr_fill.c would, one try in each step. A strip with a page or column break
 * in it is filled as it comes, and so is one whose lines need more than 28 KB.
 */
#include "pr_int.h"
#include <string.h>

#define MIN_COLUMN PR_PT(36)
#define GUTTER PR_PT(18)
#define MIN_STRIP PR_PT(36)     /* less room is left empty */
#define BAR_OFF PR_PT(18)

/* ---- body and columns ---- */

static PrLen down(PrLen v, PrLen cell)
{
    return v / cell * cell;
}

int pr_set_body(PrJob *j, const PrSection *s)
{
    const PrPage *p = j->now;
    PrLen gap = 0, w, step = 0;
    u8 cols = 1;

    j->left = p->left;
    j->right = p->width - p->right;
    j->top = p->top;
    j->bottom = p->height - p->bottom;
    if (s != NULL && s->cols > 1) {
        cols = GUS_MIN(s->cols, PR_SEC_COLS);
        gap = s->gutter > 0 ? GUS_MIN(s->gutter, PR_INCH(4)) : GUTTER;
    }
    if (j->fixed) {
        j->left = down(j->left + j->cw / 2, j->cw);
        j->right = down(j->right, j->cw);
        j->top = down(j->top + j->ch / 2, j->ch);
        j->bottom = down(j->bottom, j->ch);
        gap = down(gap + j->cw / 2, j->cw);
        gap = GUS_MAX(gap, (s != NULL && s->line > 0 ? 3 : 1) * j->cw);
    }
    w = j->right - j->left;
    if (p->left < 0 || p->right < 0 || p->top < 0 || p->bottom < 0 ||
        p->header_font >= PR_NFONTS || p->footer_font >= PR_NFONTS ||
        w < MIN_COLUMN || j->bottom - j->top < MIN_COLUMN)
        return GE_RANGE;
    for (; cols > 1; cols--) {
        step = (w - (cols - 1) * gap) / cols;
        if (j->fixed)
            step = down(step, j->cw);
        if (step >= MIN_COLUMN)
            break;
    }
    j->bar_off = GUS_MIN(BAR_OFF, j->left / 2);
    j->cols = cols;
    j->col_step = j->col_line = 0;
    if (cols > 1) {
        j->right = j->left + step;
        j->col_step = step + gap;
        j->col_line = s->line;
        j->bar_off = GUS_MIN(j->bar_off, gap / 2);
    }
    return GE_OK;
}

/* ---- sections ---- */

int pr_section_take(PrJob *j, const PrSection *s)
{
    static const PrSection plain = { NULL, 0, 0, 0, 0, 0, 0 };
    PrPage *p;

    j->sec = s != NULL ? *s : plain;
    j->next = NULL;
    if (j->sec.page == NULL)
        return GE_OK;
    if (j->copy == NULL)
        j->copy = (PrPage *)mem_palloc(3 * sizeof(PrPage));
    if (j->copy == NULL)
        return GE_NOMEM;
    for (p = j->copy; p == j->now || p == j->out.page; p++)
        ;
    *p = *j->sec.page;
    if (p->title[0] == 0)
        memcpy(p->title, j->first->title, sizeof p->title);
    if (p->date[0] == 0)
        memcpy(p->date, j->first->date, sizeof p->date);
    p->copies = j->first->copies;
    p->type = j->first->type;
    p->cpi = j->first->cpi;
    p->lpi = j->first->lpi;
    j->sec.page = NULL;
    j->next = p;
    return GE_OK;
}

/* An empty page, so that the next one gets a number of the right kind. */
static int empty_page(PrJob *j)
{
    int err = GE_OK;

    if (!j->quiet) {
        err = pr_begin(j);
        if (err == GE_OK)
            err = j->out.drv->begin_page(&j->out, j->number);
        while (err == GE_OK || err == GE_BUSY) {
            err = j->out.drv->end_page(&j->out);
            if (err == GE_OK)
                break;
        }
    }
    j->pages++;
    j->number++;
    return err;
}

static int same_paper(const PrPage *a, const PrPage *b)
{
    return b == NULL || (a->width == b->width && a->height == b->height &&
                         a->landscape == b->landscape);
}

int pr_section_begin(PrJob *j)
{
    const PrSection *s = &j->sec;
    PrLen y;
    int err;

    if (j->page_open && !j->strip_over) {
        pr_end_column(j, s->start == PR_SEC_HERE &&
                      same_paper(j->out.page, j->next) ? PR_END_STRIP
                                                       : PR_END_PAGE);
        return GE_OK;
    }
    if (!j->page_open && j->notes.tail > 0)     /* a long footnote goes on */
        return pr_open_page(j);
    if (!j->page_open &&
        ((s->start == PR_SEC_ODD && !(j->number & 1)) ||
         (s->start == PR_SEC_EVEN && (j->number & 1)))) {
        err = empty_page(j);
        if (err != GE_OK)
            return err;
    }
    if (j->next != NULL) {
        if (j->pages == 0 && !j->page_open)
            j->number = (u16)j->next->first_page;
        j->now = j->next;
    }
    if (s->restart) {
        j->renumber = j->page_open;     /* the page keeps its number */
        if (!j->page_open)
            j->number = (u16)j->now->first_page;
    }
    err = pr_set_body(j, s);
    if (err != GE_OK)
        return err;
    j->balance = s->balance && j->cols > 1;
    j->q.cap = j->balance ? PR_QUEUE_HOLD : PR_QUEUE_CAP;
    j->q.head = (u16)(j->q.head + sizeof(PrRec));
    j->waiting = 0;
    j->check = 1;
    if (!j->page_open) {
        j->out.page = j->now;
        return GE_OK;
    }
    /* It goes on below. What is owed to the last paragraph comes before the
     * first one of a single column, and before all of several. */
    y = j->low;
    if (j->cols > 1)
        y += j->sec_after;
    else
        j->after = j->sec_after;
    if (j->limit - j->notes_max - y < MIN_STRIP) {
        pr_end_column(j, PR_END_PAGE);
        return GE_OK;
    }
    pr_begin_strip(j, y);
    return GE_OK;
}

/* ---- columns of equal height ---- */

/* The table header of a strip that is being tried. */
typedef struct Head {
    PrLen h;
    u8 in;                      /* the last row was one of it */
} Head;

/* As track_head() in pr_fill.c. */
static void see_row(Head *t, const PrRec *r)
{
    const u8 is = (r->flags & (PR_F_ROW | PR_F_HEAD)) ==
        (PR_F_ROW | PR_F_HEAD);

    if (!(r->flags & PR_F_ROW) || (r->flags & PR_F_TABLE) || (is && !t->in))
        t->h = 0;
    t->in = is;
    if (is)
        t->h += r->up + r->height;
}

/* Whether the lines held fit into columns of height h. */
static int try_fill(PrJob *j, PrLen h)
{
    const PrLen full = j->limit - j->col_top;
    const u8 *q = (const u8 *)mem_lock(j->q.h);
    const PrRec *r = NULL, *f;
    PrLen y = j->y - j->col_top, notes = j->notes_h, gh, gn;
    Head head, seen;
    u16 off = j->q.head, o, n, lines = 0;
    u8 col = 0, below = j->below, b;
    int ok = 1;

    head.h = j->head_h;
    head.in = j->head_row;
    while (off < j->q.tail && ok) {
        f = pr_rec_at(q, off);
        if (f->kind == PR_REC_SECTION)
            break;
        gh = gn = 0;
        n = 0;
        b = below;
        seen = head;
        for (o = off; o < j->q.tail; o = (u16)(o + r->size)) {
            r = pr_rec_at(q, o);
            if (r->kind == PR_REC_NOTE) {
                gn += r->height;
                continue;
            }
            if (r->kind == PR_REC_SECTION ||
                (n > 0 && !(r->flags & (PR_F_HARD | PR_F_KEEP))))
                break;
            gh += pr_advance(r, lines + n == 0 && y == 0, b);
            b = r->flags & PR_F_DOWN;
            see_row(&seen, r);
            n++;
        }
        if (gn > 0 && notes == 0)
            gn += PR_NOTE_SEP(j);
        if (y + gh <= h && y + gh + notes + gn <= full) {
            y += gh;
            notes += gn;
            below = b;
            head = seen;
            lines = (u16)(lines + n);
            off = o;
        } else if (lines == 0 || ++col == j->cols) {
            ok = 0;
        } else {
            y = notes = 0;
            lines = 0;
            below = 0;
            if ((f->flags & PR_F_ROW) &&
                !(f->flags & (PR_F_TABLE | PR_F_HEAD)) && head.h < full / 2)
                y = head.h;
        }
    }
    mem_unlock(j->q.h);
    return ok;
}

/* Looks at the records that have come since the last time. */
static void look(PrJob *j)
{
    const PrLen room = (j->limit - j->col_top) * j->cols;
    const u8 *q = (const u8 *)mem_lock(j->q.h);
    const PrRec *r;

    for (; j->held_to < j->q.tail && j->hold == PR_HOLD_ON;
         j->held_to = (u16)(j->held_to + r->size)) {
        r = pr_rec_at(q, j->held_to);
        if (r->kind == PR_REC_SECTION)
            break;
        j->held += r->height;
        if (r->kind == PR_REC_BREAK || r->kind == PR_REC_COLUMN ||
            (j->held_to > j->q.head &&
             (r->flags & (PR_F_FORCE | PR_F_COLUMN))) ||
            j->held > room)
            j->hold = PR_HOLD_OFF;
    }
    mem_unlock(j->q.h);
}

int pr_hold_step(PrJob *j)
{
    const PrLen full = j->limit - j->col_top;
    PrLen h;

    if (j->hold == PR_HOLD_ON) {
        look(j);
        if (j->hold == PR_HOLD_OFF)
            return GE_OK;
        if (!j->flush && !j->waiting) {
            j->check = 0;       /* until there are more */
            return GE_OK;
        }
        if (!try_fill(j, full)) {
            j->hold = PR_HOLD_OFF;
            return GE_OK;
        }
        j->hold = PR_HOLD_FIT;
        j->fit_hi = full;
        j->fit_lo = 0;
        return GE_OK;
    }
    /* No lower than the average, and nearly there with that. */
    h = j->fit_lo == 0 ? j->held / j->cols : (j->fit_lo + j->fit_hi) / 2;
    h = GUS_MAX(h, PR_PT(1));
    if (h < j->fit_hi && try_fill(j, h))
        j->fit_hi = h;
    else
        j->fit_lo = GUS_MIN(h, j->fit_hi);
    if (j->fit_hi - j->fit_lo <= PR_PT(1)) {
        j->even = j->col_top + j->fit_hi;
        j->hold = PR_HOLD_OFF;
    }
    return GE_OK;
}

/* ---- destinations ---- */

u16 pr_dest_page(const PrJob *j, u16 dest)
{
    u16 v;

    if (dest >= j->dests_size)
        return 0;
    v = ((const u16 *)mem_lock(j->dests))[dest];
    mem_unlock(j->dests);
    return v;
}

int pr_dest_here(PrJob *j, u16 dest)
{
    u16 *p;
    int err;

    if (dest > PR_DEST_MAX)
        return GE_OK;
    err = pr_grow(&j->dests, &j->dests_size, (u16)(dest + 1),
                  PR_DEST_MAX + 1, sizeof(u16));
    if (err != GE_OK)
        return err;
    p = (u16 *)mem_lock(j->dests) + dest;
    if (*p == 0)                /* the first one counts */
        *p = (u16)(j->number + 1);
    mem_unlock(j->dests);
    return GE_OK;
}
