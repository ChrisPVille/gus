/* pr_job.c -- the print job: fills pages with laid-out lines (PR-2, PR-8).
 *
 * Lines wait in a queue until it is known on which page they go. The unit
 * that is placed is a GROUP: a line and all lines after it that are glued to
 * it (PR_F_HARD, PR_F_KEEP). A group is complete when the next line without
 * glue arrives. It goes on the current page if it fits together with its
 * footnotes, else on the next one. If it does not fit on an empty page
 * either, "keep with next" is given up inside it, and if that is not enough
 * (a table row taller than a page) it is broken where the page is full.
 * The queue holds 12 KB of lines: a kept block larger than that is output
 * as if its lines were not kept together.
 *
 * Footnote lines follow their line in the queue. When the line is output
 * they move to the notes buffer, and from there to the foot of the page when
 * it ends. Only a note taller than a page is continued on the next one.
 *
 * step_once() does one unit of work, at most one line laid out or output.
 */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

#define NOTE_SEP PR_PT(10)      /* between body and footnotes */
#define NOTE_SEP_LEN PR_PT(144)
#define NOTE_RULE_W 500L
#define MIN_BODY PR_PT(36)

static const PrRec *rec_at(const u8 *q, u16 off)
{
    return (const PrRec *)(const void *)(q + off);
}

/* ---- byte queues ---- */

static int buf_init(PrBuf *b, u16 size, u16 cap)
{
    b->h = mem_alloc(size);
    b->size = size;
    b->cap = cap;
    b->head = b->tail = 0;
    return b->h != 0 ? GE_OK : GE_NOMEM;
}

/* Moves the contents of a queue to its start. */
static void buf_slide(PrJob *j, PrBuf *b)
{
    u16 d = b->head;
    u8 *p;

    if (d == 0)
        return;
    if (b->tail > d) {
        p = (u8 *)mem_lock(b->h);
        memmove(p, p + d, (u16)(b->tail - d));
        mem_unlock(b->h);
    }
    b->tail = (u16)(b->tail - d);
    b->head = 0;
    if (b == &j->q) {
        j->rec_at = (u16)(j->rec_at - d);
        j->last_rec = (u16)(j->last_rec - d);
        j->sq_end = (u16)(j->sq_end - d);
    }
}

int pr_buf_room(PrJob *j, PrBuf *b, u16 n)
{
    u16 need, size;

    if (b->size - b->tail >= n)
        return GE_OK;
    buf_slide(j, b);
    if (b->size - b->tail >= n)
        return GE_OK;
    need = (u16)(b->tail + n);
    if (need > b->cap || need < n)
        return GE_TOOBIG;
    size = b->size;
    while (size < need)
        size = (u16)(size * 2);
    size = GUS_MIN(size, b->cap);
    if (mem_resize(b->h, size) != GE_OK)
        return GE_TOOBIG;
    b->size = size;
    return GE_OK;
}

/* Appends size bytes at offset off of the queue to another buffer. */
static int buf_copy(PrJob *j, PrBuf *to, u16 off, u16 size)
{
    int err = pr_buf_room(j, to, size);

    if (err != GE_OK)
        return err;
    memcpy((u8 *)mem_lock(to->h) + to->tail,
           (const u8 *)mem_lock(j->q.h) + off, size);
    mem_unlock(j->q.h);
    mem_unlock(to->h);
    to->tail = (u16)(to->tail + size);
    return GE_OK;
}

/* ---- output ---- */

u16 pr_page_no(const PrJob *j)
{
    return (u16)(j->pages + j->out.page->first_page);
}

static int draw_rule(PrJob *j, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen w)
{
    if (j->quiet)
        return GE_OK;
    return j->out.drv->rule(&j->out, x0, y0, x1, y1, w);
}

/* Performs the operations of a record whose top is at y. */
static int draw_ops(PrJob *j, const u8 *p, const u8 *end, PrLen y, int up)
{
    const PrDriver *drv = j->out.drv;
    const PrOp *op;
    PrDrawOp d;
    char num[12];
    int err = GE_OK;

    while (p < end && err == GE_OK) {
        op = (const PrOp *)(const void *)p;
        switch (op->kind) {
        case PR_OP_TEXT:
            err = drv->text(&j->out, op->x, y + op->y, op->font, op->size,
                            p + PR_OP_TEXT_SIZE, op->len);
            break;
        case PR_OP_PAGE:
            err = drv->text(&j->out, op->x, y + op->y, op->font, op->size,
                            (const u8 *)num,
                            (u16)gus_utoa(pr_page_no(j), num));
            break;
        case PR_OP_DRAW:
            memcpy(&d, p + PR_OP_TEXT_SIZE, sizeof d);
            err = d.fn(d.ctx, d.arg, &j->out, op->x, y, d.w, d.h);
            break;
        default:
            if (op->kind == PR_OP_RULE || up)
                err = drv->rule(&j->out, op->x, y + op->y, op->x1,
                                y + op->y1, op->size);
            break;
        }
        p += (op->kind == PR_OP_RULE || op->kind == PR_OP_UP ?
              PR_OP_RULE_SIZE : PR_OP_TEXT_SIZE) +
            PR_PAD4(op->len);
    }
    return err;
}

/* Expands the & codes of a header part into buf (200 bytes). */
static u16 expand(const PrPage *p, u16 no, u16 pages, const char *s,
                  char *buf)
{
    char num[12];

    buf[0] = 0;
    for (; *s != 0; s++) {
        num[0] = *s;
        num[1] = 0;
        if (*s == '&' && s[1] != 0) {
            s++;
            switch (*s) {
            case 'p':
                gus_utoa(no, num);
                break;
            case 'P':
                if (pages != 0)
                    gus_utoa(pages, num);
                else
                    strcpy(num, "?");
                break;
            case 'd':
                gus_strlcat(buf, p->date, 200);
                continue;
            case 't':
                gus_strlcat(buf, p->title, 200);
                continue;
            case '&':
                break;
            default:            /* no such code: print it as it is */
                num[1] = *s;
                num[2] = 0;
                break;
            }
        }
        gus_strlcat(buf, num, 200);
    }
    return (u16)strlen(buf);
}

int pr_draw_parts(PrOut *o, int foot, u16 no, u16 pages)
{
    const PrPage *p = o->page;
    const int fixed = o->drv->fixed_pitch;
    const char (*part)[48] = (const char (*)[48])(foot ? p->footer
                                                       : p->header);
    const int font = fixed ? PR_COURIER : foot ? p->footer_font
                                               : p->header_font;
    const PrLen size = fixed ? PR_CELL_H : foot ? p->footer_size
                                                : p->header_size;
    const PrLen y = foot ? p->height - p->footer_y : p->header_y;
    PrLen left = p->left, right = p->width - p->right, x, w;
    char buf[200];
    u16 n;
    int i, err = GE_OK;

    if (fixed) {
        left = GRID_LEFT(left);
        right = GRID_RIGHT(right);
    }
    for (i = 0; i < 3 && err == GE_OK; i++) {
        n = expand(p, no, pages, part[i], buf);
        if (n == 0)
            continue;
        w = pr_text_width(font, size, (const u8 *)buf, n);
        x = i == 0 ? left : i == 1 ? left + (right - left - w) / 2
            : right - w;
        if (fixed)
            x = x / PR_CELL_W * PR_CELL_W;
        err = o->drv->text(o, GUS_MAX(x, 0L), y, font, size,
                           (const u8 *)buf, n);
    }
    return err;
}

/* ---- pages ---- */

/* Gives waiting footnote lines to the page as long as they fit in
 * the given height. */
static void take_notes(PrJob *j, PrLen limit)
{
    const u8 *p;
    const PrRec *r;
    PrLen h;

    if (j->notes_split >= j->notes.tail)
        return;
    p = (const u8 *)mem_lock(j->notes.h);
    while (j->notes_split < j->notes.tail) {
        r = rec_at(p, j->notes_split);
        h = r->height;
        if (j->page_notes == 0)
            h += j->fixed ? PR_CELL_H : NOTE_SEP;
        if (j->notes_h + h > limit)
            break;
        j->notes_h += h;
        j->page_notes++;
        j->notes_split = (u16)(j->notes_split + r->size);
    }
    mem_unlock(j->notes.h);
}

static int open_page(PrJob *j)
{
    const PrRec *r;
    int err = GE_OK;
    u8 flags;

    if (!j->quiet) {
        err = j->out.drv->begin_page(&j->out, pr_page_no(j));
        if (err == GE_OK)
            err = pr_draw_parts(&j->out, 0, pr_page_no(j), j->total_pages);
        if (err != GE_OK)
            return err;
    }
    j->page_open = 1;
    j->y = j->top;
    j->body_lines = 0;
    j->below = 0;
    j->page_notes = 0;
    j->notes_h = 0;
    j->notes_split = 0;
    take_notes(j, j->bottom - j->top - MIN_BODY);
    if (j->page_notes == 0)     /* a very low page */
        take_notes(j, j->bottom - j->top);

    /* A table that goes on gets its header rows again. */
    j->heading = 0;
    j->head.head = 0;
    if (j->q.head < j->q.tail && j->head.tail > 0 &&
        j->head_h < (j->bottom - j->top) / 2) {
        r = rec_at((const u8 *)mem_lock(j->q.h), j->q.head);
        flags = r->flags;
        mem_unlock(j->q.h);
        j->heading = (flags & PR_F_ROW) &&
            !(flags & (PR_F_TABLE | PR_F_HEAD));
    }
    return GE_OK;
}

/* Height of a line on the page after the one before it. top: it is the
 * first; below: the one before has a rule at its bottom. */
static PrLen advance(const PrRec *r, int top, int below)
{
    return (top ? 0 : r->gap) + (below ? 0 : r->up) + r->height;
}

/* Repeats one line of the table header. */
static int heading_step(PrJob *j)
{
    const u8 *p = (const u8 *)mem_lock(j->head.h);
    const PrRec *r = rec_at(p, j->head.head);
    PrLen up = j->below ? 0 : r->up;
    int err = GE_OK;

    if (!j->quiet)
        err = draw_ops(j, p + j->head.head + sizeof *r,
                       p + j->head.head + r->size, j->y + up,
                       !j->below);
    j->y += up + r->height;
    j->below = (r->flags & PR_F_DOWN) != 0;
    j->head.head = (u16)(j->head.head + r->size);
    mem_unlock(j->head.h);
    if (j->head.head >= j->head.tail)
        j->heading = 0;
    return err;
}

static void end_page(PrJob *j)
{
    j->page_ending = 1;
    j->note_rule = j->page_notes > 0;
    j->notes_y = j->bottom - j->notes_h;
}

/* Outputs the footnote rule, one footnote line, or the footer. */
static int ending_step(PrJob *j)
{
    const u8 *p;
    const PrRec *r;
    PrLen y = j->notes_y, sep = j->fixed ? PR_CELL_H : NOTE_SEP;
    PrLen len;
    int err = GE_OK;

    if (j->note_rule) {
        j->note_rule = 0;
        j->notes_y += sep;
        len = GUS_MIN(NOTE_SEP_LEN, j->right - j->left);
        return draw_rule(j, j->left, y + sep / 2, j->left + len, y + sep / 2,
                         NOTE_RULE_W);
    }
    if (j->page_notes > 0) {
        p = (const u8 *)mem_lock(j->notes.h);
        r = rec_at(p, j->notes.head);
        if (!j->quiet)
            err = draw_ops(j, p + j->notes.head + sizeof *r,
                           p + j->notes.head + r->size, y, 1);
        j->notes_y += r->height;
        j->notes.head = (u16)(j->notes.head + r->size);
        mem_unlock(j->notes.h);
        j->page_notes--;
        return err;
    }
    buf_slide(j, &j->notes);
    if (!j->quiet) {
        err = pr_draw_parts(&j->out, 1, pr_page_no(j), j->total_pages);
        if (err == GE_OK)
            err = j->out.drv->end_page(&j->out);
    }
    j->page_ending = 0;
    j->page_open = 0;
    j->pages++;
    return err;
}

/* ---- placing lines ---- */

/* Moves the footnotes at the head of the queue to the notes buffer. */
static int move_notes(PrJob *j)
{
    const PrRec *r;
    u16 size, end = j->q.head;
    u8 kind = PR_REC_NOTE;
    int err;

    while (end < j->q.tail) {
        r = rec_at((const u8 *)mem_lock(j->q.h), end);
        kind = r->kind;
        size = r->size;
        mem_unlock(j->q.h);
        if (kind != PR_REC_NOTE)
            break;
        end = (u16)(end + size);
    }
    size = (u16)(end - j->q.head);
    if (size == 0)
        return GE_OK;
    err = buf_copy(j, &j->notes, j->q.head, size);
    j->q.head = end;
    take_notes(j, j->bottom - j->y);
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
    if (j->head.h == 0 &&
        buf_init(&j->head, 512, PR_HEAD_CAP) != GE_OK)
        return;
    j->head_h += r->up + r->height;
    if (buf_copy(j, &j->head, j->q.head, r->size) != GE_OK) {
        j->head.tail = 0;
        j->head_h = j->bottom;          /* so large that it stays off */
    }
}

/* Outputs the line at the head of the queue. */
static int emit_line(PrJob *j)
{
    const u8 *q;
    PrRec r;
    PrLen h;
    int err = GE_OK, top = j->body_lines == 0 && j->y == j->top;

    q = (const u8 *)mem_lock(j->q.h);
    memcpy(&r, q + j->q.head, sizeof r);
    h = advance(&r, top, j->below);
    if (j->forced && j->body_lines > 0 &&
        j->y + h > j->bottom - j->notes_h) {
        mem_unlock(j->q.h);
        end_page(j);
        return GE_OK;
    }
    if (!j->quiet)
        err = draw_ops(j, q + j->q.head + sizeof r, q + j->q.head + r.size,
                       j->y + h - r.height, !j->below);
    mem_unlock(j->q.h);
    if (err != GE_OK)
        return err;
    track_head(j, &r);
    j->y += h;
    j->body_lines++;
    j->below = (r.flags & PR_F_DOWN) != 0;
    j->q.head = (u16)(j->q.head + r.size);
    j->emit_left--;
    j->check = 1;
    err = move_notes(j);
    if (err == GE_OK && j->fn != NULL &&
        j->fn(j->fn_ctx, pr_page_no(j), r.para, r.off) != 0)
        err = GE_CANCEL;
    return err;
}

/* What decide() finds out about the group at the head of the queue. */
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
    int top = j->body_lines == 0 && j->y == j->top, below = j->below;

    memset(g, 0, sizeof *g);
    for (off = j->q.head; off < j->q.tail; off = (u16)(off + r->size)) {
        r = rec_at(q, off);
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
        g->height += advance(r, top, below);
        top = 0;
        below = r->flags & PR_F_DOWN;
        g->lines++;
    }
    if (j->flush || j->squeeze)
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
    PrLen need = j->y + g->height + j->notes_h;

    if (g->notes > 0) {
        need += g->notes;
        if (j->page_notes == 0)
            need += j->fixed ? PR_CELL_H : NOTE_SEP;
        if (j->notes_split < j->notes.tail ||
            (u32)j->notes.tail + g->note_bytes > PR_NOTES_CAP)
            return 0;
    }
    return need <= j->bottom;
}

/* Decides where the group at the head of the queue goes. */
static int decide(PrJob *j)
{
    Group g;

    if (j->squeeze && j->q.head >= j->sq_end) {
        j->squeeze = 0;
        return GE_OK;
    }
    measure(j, &g);
    if (g.lines == 0 || !g.complete) {
        j->check = 0;
        return GE_OK;
    }
    if ((g.flags & PR_F_FORCE) && j->page_open && j->body_lines > 0) {
        end_page(j);
        return GE_OK;
    }
    if (!j->page_open)
        return open_page(j);
    if (g.kind == PR_REC_BREAK) {
        j->q.head = (u16)(j->q.head + sizeof(PrRec));
        end_page(j);
        return GE_OK;
    }
    j->forced = 0;
    if (!fits(j, &g)) {
        if (j->body_lines > 0 || j->page_notes > 0) {
            end_page(j);
            return GE_OK;
        }
        if (g.kept) {
            unglue(j, PR_F_KEEP, g.lines);
            return GE_OK;
        }
        j->forced = 1;
    }
    j->emit_left = g.lines;
    return GE_OK;
}

/* The queue is full: sends off everything before the last line, or
 * everything if that is complete. */
static int start_squeeze(PrJob *j, u16 end)
{
    if (j->q.head >= end)
        return GE_TOOBIG;       /* a single line fills the queue */
    j->sq_end = end;
    j->squeeze = 1;
    unglue(j, PR_F_KEEP | PR_F_HARD, 0);
    j->check = 1;
    return GE_OK;
}

/* ---- the job ---- */

static void start_pass(PrJob *j)
{
    j->pass++;
    j->quiet = j->fn != NULL || ((j->flags & PR_JOB_TWO_PASS) && j->pass == 1);
    j->para_no = 0xFFFFFFFFUL;          /* the first one becomes 0 */
    j->pages = 0;
    j->note_no = 0;
    j->after = 0;
    j->flush = j->in_table = j->keep_prev = j->split = 0;
    j->head_row = 0;
    j->head.head = j->head.tail = 0;
}

/* All lines have been output. */
static int finish(PrJob *j)
{
    int err;

    if (j->page_open) {
        end_page(j);
        return GE_BUSY;
    }
    if (j->pages == 0 || j->notes.tail > 0) {
        err = open_page(j);
        return err == GE_OK ? GE_BUSY : err;
    }
    if (j->quiet && j->fn == NULL) {
        j->total_pages = j->pages;
        err = j->src.rewind(j->src.ctx);
        if (err != GE_OK)
            return err;
        start_pass(j);
        return GE_BUSY;
    }
    if (j->quiet)
        return GE_OK;
    return j->out.drv->end_doc(&j->out, j->pages);
}

/* One unit of work; *cost is the number of lines it counts for. Returns
 * GE_BUSY while there is more. */
static int step_once(PrJob *j, u16 *cost)
{
    int err;

    *cost = 1;
    if (!j->quiet && !j->begun) {
        j->begun = 1;
        err = j->out.drv->begin_doc(&j->out);
    } else if (j->page_ending) {
        err = ending_step(j);
    } else if (j->heading) {
        err = heading_step(j);
    } else if (j->emit_left > 0) {
        err = j->page_open ? emit_line(j) : open_page(j);
    } else if (j->check) {
        *cost = 0;
        err = decide(j);
    } else if (j->noting) {
        err = pr_note_line(j);
        if (err == GE_TOOBIG)
            err = start_squeeze(j, j->last_rec);
    } else if (j->active) {
        err = pr_para_line(j);
        if (err == GE_TOOBIG)
            err = start_squeeze(j, j->q.tail);
    } else if (!j->flush) {
        *cost = 0;
        err = pr_para_next(j);
        if (err == GE_EOF) {
            j->flush = j->check = 1;
            err = GE_OK;
        }
    } else {
        return finish(j);
    }
    return err == GE_OK ? GE_BUSY : err;
}

int pr_job_step(PrJob *j, u16 max_lines)
{
    u16 cost;

    while (j->err == GE_BUSY && max_lines > 0) {
        j->err = step_once(j, &cost);
        max_lines = (u16)(max_lines - cost);
    }
    return j->err;
}

/* Works out the body of the page. In fixed-pitch jobs it is made of whole
 * cells. */
static int set_body(PrJob *j)
{
    const PrPage *p = j->out.page;

    j->left = p->left;
    j->right = p->width - p->right;
    j->top = p->top;
    j->bottom = p->height - p->bottom;
    if (j->fixed) {
        j->left = GRID_LEFT(j->left);
        j->right = GRID_RIGHT(j->right);
        j->top = (j->top + PR_CELL_H / 2) / PR_CELL_H * PR_CELL_H;
        j->bottom = j->bottom / PR_CELL_H * PR_CELL_H;
    }
    if (p->left < 0 || p->right < 0 || p->top < 0 || p->bottom < 0 ||
        p->header_font >= PR_NFONTS || p->footer_font >= PR_NFONTS ||
        j->right - j->left < MIN_BODY || j->bottom - j->top < MIN_BODY)
        return GE_RANGE;
    return GE_OK;
}

static int job_new(PrJob **out, const PrSource *src, const PrPage *page,
                   const PrDriver *drv, int flags)
{
    PrJob *j = (PrJob *)mem_pcalloc(sizeof(PrJob));
    int err;

    *out = NULL;
    if (j == NULL)
        return GE_NOMEM;
    j->src = *src;
    j->out.drv = drv;
    j->out.page = page;
    j->fixed = drv != NULL && drv->fixed_pitch;
    j->flags = (u8)flags;
    j->err = GE_BUSY;
    err = set_body(j);
    if (err == GE_OK) {
        j->text_size = 1024;
        j->runs_size = 32;
        j->text = mem_alloc(j->text_size);
        j->runs = mem_alloc((u16)(j->runs_size * sizeof(PrRunRec)));
        if (j->text == 0 || j->runs == 0 ||
            buf_init(&j->q, 2048, PR_QUEUE_CAP) != GE_OK ||
            buf_init(&j->notes, 512, PR_NOTES_CAP) != GE_OK)
            err = GE_NOMEM;
    }
    if (err == GE_OK)
        err = j->src.rewind(j->src.ctx);
    if (err != GE_OK) {
        pr_job_end(j);
        return err;
    }
    *out = j;
    return GE_OK;
}

int pr_job_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 const PrDriver *drv, IoWr *w, void *user, int flags)
{
    int err = job_new(out, src, page, drv, flags);

    if (err != GE_OK)
        return err;
    (*out)->out.w = w;
    (*out)->out.user = user;
    start_pass(*out);
    return GE_OK;
}

int pr_map_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 PrLineFn fn, void *ctx)
{
    int err = job_new(out, src, page, NULL, 0);

    if (err != GE_OK)
        return err;
    (*out)->fn = fn;
    (*out)->fn_ctx = ctx;
    start_pass(*out);
    return GE_OK;
}

u16 pr_job_pages(const PrJob *j)
{
    return j->pages;
}

int pr_job_pass(const PrJob *j)
{
    return j->pass;
}

void pr_out_free(PrOut *o)
{
    if (o->drv == &pr_drv_pdf)
        pr_pdf_drop(o);
    mem_pfree(o->state);
    o->state = NULL;
}

void pr_job_end(PrJob *j)
{
    if (j == NULL)
        return;
    pr_out_free(&j->out);
    mem_free(j->text);
    mem_free(j->runs);
    mem_free(j->q.h);
    mem_free(j->notes.h);
    mem_free(j->head.h);
    mem_pfree(j);
}

int pr_print(const PrSource *src, const PrPage *page, const PrDriver *drv,
             IoWr *w, void *user, int flags, u16 *pages)
{
    PrJob *j;
    int err = pr_job_begin(&j, src, page, drv, w, user, flags);

    if (err != GE_OK)
        return err;
    do {
        err = pr_job_step(j, 1000);
    } while (err == GE_BUSY);
    if (pages != NULL)
        *pages = pr_job_pages(j);
    pr_job_end(j);
    return err;
}
