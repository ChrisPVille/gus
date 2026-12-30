/* pr_fill.c -- fills columns and pages with laid-out lines (PR-2, PR-8,
 * PR-13).
 *
 * Lines wait in a queue until it is known in which column they go. The unit
 * that is placed is a GROUP: a line and all lines after it that are glued to
 * it (PR_F_HARD, PR_F_KEEP). A group is complete when the next line without
 * glue arrives. It goes in the current column if it fits together with its
 * footnotes, else in the next one, on the next page if there is none. If it
 * does not fit into an empty column either, "keep with next" is given up
 * inside it, and if that is not enough (a table row taller than a page) it is
 * broken where the column is full. The queue holds 12 KB of lines: a kept
 * block larger than that is output as if its lines were not kept together.
 *
 * Footnote lines follow their line in the queue. When the line is output
 * they move to the notes buffer, and from there to the foot of the column when
 * it ends. Only a note taller than a column is continued in the next one.
 */
#include "pr_int.h"
#include <string.h>

#define NOTE_SEP_LEN PR_PT(144)
#define NOTE_RULE_W 500L
#define MIN_BODY PR_PT(36)

/* ---- columns ---- */

/* Gives waiting footnote lines to the column as long as they fit in the given
 * height. */
static void take_notes(PrJob *j, PrLen room)
{
    const u8 *p;
    const PrRec *r;
    PrLen h;

    if (j->notes_split >= j->notes.tail)
        return;
    p = (const u8 *)mem_lock(j->notes.h);
    while (j->notes_split < j->notes.tail) {
        r = pr_rec_at(p, j->notes_split);
        h = r->height;
        if (j->page_notes == 0)
            h += PR_NOTE_SEP(j);
        if (j->notes_h + h > room)
            break;
        j->notes_h += h;
        j->page_notes++;
        j->notes_split = (u16)(j->notes_split + r->size);
    }
    mem_unlock(j->notes.h);
}

/* Begins column j->col of the strip. */
static void begin_column(PrJob *j)
{
    const PrLen room = j->limit - j->col_top;
    const PrRec *r;
    u8 flags;

    j->y = j->col_top;
    j->col_lines = 0;
    j->below = 0;
    j->page_notes = 0;
    j->notes_h = 0;
    j->notes_split = 0;
    take_notes(j, room - MIN_BODY);
    if (j->page_notes == 0)     /* a very low page */
        take_notes(j, room);

    /* A table that goes on gets its header rows again. */
    j->heading = 0;
    j->head.head = 0;
    if (j->q.head < j->q.tail && j->head.tail > 0 && j->head_h < room / 2) {
        r = pr_rec_at((const u8 *)mem_lock(j->q.h), j->q.head);
        flags = r->flags;
        mem_unlock(j->q.h);
        j->heading = (flags & PR_F_ROW) &&
            !(flags & (PR_F_TABLE | PR_F_HEAD));
    }
}

void pr_begin_strip(PrJob *j, PrLen y)
{
    if (y > j->top)             /* what is above has its footnotes there */
        j->limit -= j->notes_max;
    else
        j->limit = j->bottom;
    j->no_gap = y <= j->top || j->cols > 1;
    j->col = 0;
    j->col_top = j->low = y;
    j->even = j->limit;
    j->notes_max = 0;
    j->strip_over = 0;
    j->hold = j->balance ? PR_HOLD_ON : PR_HOLD_OFF;
    j->held = 0;
    j->held_to = j->q.head;
    begin_column(j);
}

int pr_open_page(PrJob *j)
{
    int err = GE_OK;

    j->out.page = j->now;
    if (!j->quiet) {
        err = pr_begin(j);
        if (err == GE_OK)
            err = j->out.drv->begin_page(&j->out, j->number);
        if (err == GE_OK)
            err = pr_draw_parts(&j->out, 0, j->number, j->total_pages);
        if (err != GE_OK)
            return err;
    }
    j->page_open = 1;
    j->page_used = j->footed = 0;
    pr_begin_strip(j, j->top);
    return GE_OK;
}

PrLen pr_advance(const PrRec *r, int top, int below)
{
    return (top ? 0 : r->gap) + (below ? 0 : r->up) + r->height;
}

/* Whether the next line is the first in a column where the space above it is
 * left out. */
static int at_top(const PrJob *j)
{
    return j->no_gap && j->col_lines == 0 && j->y == j->col_top;
}

int pr_heading_step(PrJob *j)
{
    const PrRec *r = pr_rec_at((const u8 *)mem_lock(j->head.h),
                               j->head.head);
    PrLen up = j->below ? 0 : r->up;
    int err = pr_draw_rec(j, r, j->y + up, !j->below);

    j->y += up + r->height;
    j->below = (r->flags & PR_F_DOWN) != 0;
    j->head.head = (u16)(j->head.head + r->size);
    mem_unlock(j->head.h);
    if (j->head.head >= j->head.tail)
        j->heading = 0;
    return err;
}

void pr_end_column(PrJob *j, int how)
{
    j->ending = (u8)how;
    j->note_rule = j->page_notes > 0;
    j->notes_y = j->limit - j->notes_h;
}

/* The lines between the columns of the strip, as long as the longest one. */
static int column_lines(PrJob *j)
{
    const PrLen gap = j->col_step - (j->right - j->left);
    PrLen x = j->right + gap / 2;
    int err = GE_OK;
    u8 i;

    if (j->col_line <= 0 || j->quiet || j->low <= j->col_top)
        return GE_OK;
    if (j->fixed)
        x = x / j->cw * j->cw;
    for (i = 0; i < j->col && err == GE_OK; i++, x += j->col_step)
        err = j->out.drv->rule(&j->out, x, j->col_top, x, j->low,
                               j->col_line);
    return err;
}

/* The footer, and then what the driver has to do. */
static int close_page(PrJob *j)
{
    int err = GE_OK;

    if (!j->quiet && !j->footed) {
        j->footed = 1;
        err = pr_draw_parts(&j->out, 1, j->number, j->total_pages);
    }
    if (!j->quiet && err == GE_OK) {
        err = j->out.drv->end_page(&j->out);
        if (err == GE_BUSY)
            return GE_OK;
    }
    j->ending = 0;
    j->page_open = 0;
    j->strip_over = 0;
    j->col = 0;
    j->pages++;
    j->number++;
    if (j->renumber)
        j->number = (u16)j->now->first_page;
    j->renumber = 0;
    return err;
}

/* The column is complete: the next one, the next page or the next section. */
static int next_column(PrJob *j)
{
    const u8 how = j->ending;
    int err;

    if (j->strip_over || j->footed)
        return close_page(j);
    pr_buf_slide(j, &j->notes);
    j->low = GUS_MAX(j->low, j->y);
    j->notes_max = GUS_MAX(j->notes_max, j->notes_h);
    if (j->col + 1 < j->cols && (how == PR_END_COLUMN || j->notes.tail > 0)) {
        j->ending = 0;
        j->col++;
        begin_column(j);
        if (how != PR_END_COLUMN) {     /* only for the rest of a footnote */
            j->heading = 0;
            pr_end_column(j, how);
        }
        return GE_OK;
    }
    err = column_lines(j);
    if (err != GE_OK)
        return err;
    j->strip_over = 1;
    if (how == PR_END_STRIP && j->notes.tail == 0) {
        j->ending = 0;
        return GE_OK;
    }
    return close_page(j);
}

int pr_ending_step(PrJob *j)
{
    const PrRec *r;
    const PrLen y = j->notes_y, sep = PR_NOTE_SEP(j);
    const PrLen x = j->left + j->col * j->col_step;
    int err;

    if (j->note_rule) {
        j->note_rule = 0;
        j->notes_y += sep;
        if (j->quiet)
            return GE_OK;
        return j->out.drv->rule(&j->out, x, y + sep / 2,
                                x + GUS_MIN(NOTE_SEP_LEN, j->right - j->left),
                                y + sep / 2, NOTE_RULE_W);
    }
    if (j->page_notes > 0) {
        r = pr_rec_at((const u8 *)mem_lock(j->notes.h), j->notes.head);
        err = pr_draw_rec(j, r, y, 1);
        j->notes_y += r->height;
        j->notes.head = (u16)(j->notes.head + r->size);
        mem_unlock(j->notes.h);
        j->page_notes--;
        return err;
    }
    return next_column(j);
}

/* ---- placing lines ---- */

/* Moves the footnotes at the head of the queue to the notes buffer. */
static int move_notes(PrJob *j)
{
    const u8 *q = (const u8 *)mem_lock(j->q.h);
    const PrRec *r;
    u16 end;
    int err;

    for (end = j->q.head; end < j->q.tail; end = (u16)(end + r->size)) {
        r = pr_rec_at(q, end);
        if (r->kind != PR_REC_NOTE)
            break;
    }
    mem_unlock(j->q.h);
    if (end == j->q.head)
        return GE_OK;
    err = pr_buf_copy(j, &j->notes, j->q.head, (u16)(end - j->q.head));
    j->q.head = end;
    take_notes(j, j->limit - j->y);
    return err;
}

/* Remembers header rows for the pages to come, and forgets them when their
 * table is over. A header that is too large is not repeated. */
static void track_head(PrJob *j, const PrRec *r)
{
    int is_head = (r->flags & (PR_F_ROW | PR_F_HEAD)) ==
        (PR_F_ROW | PR_F_HEAD);

    if (!(r->flags & PR_F_ROW) || (r->flags & PR_F_TABLE) ||
        (is_head && !j->head_row)) {
        j->head.head = j->head.tail = 0;
        j->head_h = 0;
    }
    j->head_row = (u8)is_head;
    if (!is_head)
        return;
    j->head_h += r->up + r->height;
    if (pr_buf_copy(j, &j->head, j->q.head, r->size) != GE_OK) {
        j->head.tail = 0;
        j->head_h = j->bottom;          /* so large that it stays off */
    }
}

int pr_emit_line(PrJob *j)
{
    const PrRec *p = pr_rec_at((const u8 *)mem_lock(j->q.h), j->q.head);
    const PrRec r = *p;
    const PrLen h = pr_advance(&r, at_top(j), j->below);
    PrLen y = j->y + h - r.height;
    int err = GE_OK;

    if (j->drawn == 0 && j->forced && j->col_lines > 0 && j->y + h > j->limit - j->notes_h) {
        mem_unlock(j->q.h);
        pr_end_column(j, PR_END_COLUMN);
        return GE_OK;
    }
    if (r.dest != 0 && j->drawn == 0) {
        err = pr_dest_here(j, r.dest);
        if (err == GE_OK && j->marks)
            err = pr_mark_dest(&j->out, r.dest,
                               j->left + j->col * j->col_step, y);
    }
    if (err == GE_OK)
        err = pr_draw_part(j, p, y, !j->below);
    mem_unlock(j->q.h);
    if (err == GE_BUSY)
        return GE_OK;           /* the rest in the next step */
    if (err != GE_OK)
        return err;
    track_head(j, &r);
    j->y += h;
    j->col_lines++;
    j->page_used = 1;
    j->below = (r.flags & PR_F_DOWN) != 0;
    j->q.head = (u16)(j->q.head + r.size);
    j->emit_left--;
    j->check = 1;
    err = move_notes(j);
    if (err == GE_OK && j->fn != NULL &&
        j->fn(j->fn_ctx, j->number, r.para, r.off) != 0)
        err = GE_CANCEL;
    return err;
}

/* What pr_decide() finds out about the group at the head of the queue. */
typedef struct Group {
    u16 lines;
    u16 note_bytes;
    PrLen height, notes;
    u8 complete;
    u8 kept;                    /* has PR_F_KEEP glue inside */
    u8 kind, flags;             /* of the first line */
} Group;

static void measure(PrJob *j, Group *g)
{
    const u8 *q = (const u8 *)mem_lock(j->q.h);
    const PrRec *r;
    u16 off;
    int top = at_top(j), below = j->below;

    memset(g, 0, sizeof *g);
    for (off = j->q.head; off < j->q.tail; off = (u16)(off + r->size)) {
        r = pr_rec_at(q, off);
        if (r->kind == PR_REC_NOTE) {
            g->notes += r->height;
            g->note_bytes = (u16)(g->note_bytes + r->size);
            continue;
        }
        if (g->lines == 0) {
            g->kind = r->kind;
            g->flags = r->flags;
        } else if (!(r->flags & (PR_F_HARD | PR_F_KEEP))) {
            g->complete = 1;
            break;
        } else if (r->flags & PR_F_KEEP) {
            g->kept = 1;
        }
        g->height += pr_advance(r, top, below);
        top = 0;
        below = r->flags & PR_F_DOWN;
        g->lines++;
    }
    if (j->flush || j->squeeze || g->kind == PR_REC_SECTION)
        g->complete = 1;
    mem_unlock(j->q.h);
}

/* Removes glue from n lines after the first of the queue, or with n == 0
 * from all up to and including the one at j->sq_end. */
static void unglue(PrJob *j, u8 glue, u16 n)
{
    u8 *q = (u8 *)mem_lock(j->q.h);
    PrRec *r;
    u16 off, lines = 0;

    for (off = j->q.head; off < j->q.tail; off = (u16)(off + r->size)) {
        r = (PrRec *)(void *)(q + off);
        if (n == 0 ? off > j->sq_end : lines >= n)
            break;
        if (r->kind != PR_REC_NOTE) {
            lines++;
            r->flags &= (u8)~glue;
        }
    }
    mem_unlock(j->q.h);
}

static int fits(const PrJob *j, const Group *g)
{
    PrLen need = j->y + g->height;

    if (j->col + 1 < j->cols && need > j->even)
        return 0;
    need += j->notes_h;
    if (g->notes > 0) {
        need += g->notes;
        if (j->page_notes == 0)
            need += PR_NOTE_SEP(j);
        if (j->notes_split < j->notes.tail ||
            (u32)j->notes.tail + g->note_bytes > PR_NOTES_CAP)
            return 0;
    }
    return need <= j->limit;
}

/* The group goes on the page that is open, or not at all if that ends. */
static void place(PrJob *j, const Group *g)
{
    if (g->kind == PR_REC_BREAK || g->kind == PR_REC_COLUMN) {
        j->q.head = (u16)(j->q.head + sizeof(PrRec));
        pr_end_column(j, g->kind == PR_REC_BREAK ? PR_END_PAGE
                                                 : PR_END_COLUMN);
        return;
    }
    j->forced = 0;
    if (!fits(j, g)) {
        if (j->col_lines > 0 || j->page_notes > 0 || j->col_top > j->top) {
            pr_end_column(j, PR_END_COLUMN);
            return;
        }
        if (j->even < j->limit) {
            j->even = j->limit;
            return;
        }
        if (g->kept) {
            unglue(j, PR_F_KEEP, g->lines);
            return;
        }
        j->forced = 1;
    }
    j->emit_left = g->lines;
}

int pr_decide(PrJob *j)
{
    Group g;

    if (j->squeeze && j->q.head >= j->sq_end) {
        j->squeeze = 0;
        return GE_OK;
    }
    if (j->page_open && j->hold != PR_HOLD_OFF)
        return pr_hold_step(j);
    measure(j, &g);
    if (g.lines == 0 || !g.complete) {
        j->check = 0;
        return GE_OK;
    }
    if (g.kind == PR_REC_SECTION)
        return pr_section_begin(j);
    if (!j->page_open)
        return pr_open_page(j);
    if ((g.flags & PR_F_FORCE) && j->page_used)
        pr_end_column(j, PR_END_PAGE);
    else if ((g.flags & PR_F_COLUMN) && j->col_lines > 0)
        pr_end_column(j, PR_END_COLUMN);
    else
        place(j, &g);
    return GE_OK;
}

int pr_squeeze(PrJob *j, u16 end)
{
    if (j->q.head >= end)
        return GE_TOOBIG;       /* a single line fills the queue */
    j->sq_end = end;
    j->squeeze = 1;
    unglue(j, PR_F_KEEP | PR_F_HARD, 0);
    j->check = 1;
    return GE_OK;
}
