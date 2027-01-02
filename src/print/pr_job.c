/* pr_job.c -- the print job: byte queues, output of what a record holds, and
 * the order in which the parts of the print core run (PR-2, PR-8).
 *
 * step_once() does one unit of work, at most one line laid out or output.
 */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

/* ---- byte queues ---- */

static int buf_init(PrBuf *b, u16 size, u16 cap)
{
    b->h = mem_alloc(size);
    b->size = size;
    b->cap = cap;
    b->head = b->tail = 0;
    return b->h != 0 ? GE_OK : GE_NOMEM;
}

void pr_buf_slide(PrJob *j, PrBuf *b)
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
        j->held_to = (u16)(j->held_to - d);
    }
}

int pr_buf_room(PrJob *j, PrBuf *b, u16 n)
{
    u16 need, size;

    if (b->size - b->tail >= n)
        return GE_OK;
    pr_buf_slide(j, b);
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

int pr_buf_copy(PrJob *j, PrBuf *to, u16 off, u16 size)
{
    int err = GE_OK;

    if (to->h == 0)
        err = buf_init(to, 512, to->cap);
    if (err == GE_OK)
        err = pr_buf_room(j, to, size);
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
    return j->number;
}

static u16 op_bytes(const PrOp *op)
{
    u16 n = PR_PAD4(op->len);

    switch (op->kind) {
    case PR_OP_WORD:
        return (u16)(n + PR_OP_WORD_SIZE);
    case PR_OP_RULE:
    case PR_OP_UP:
    case PR_OP_LINK:
    case PR_OP_SPREAD:
        return (u16)(n + PR_OP_RULE_SIZE);
    default:
        return (u16)(n + PR_OP_TEXT_SIZE);
    }
}

#define FINE_OPS 9              /* one more than are drawn in a short step */

/* What is no text: op at y, dx further to the right. */
static int draw_other(PrJob *j, const PrOp *op, PrLen dx, PrLen y)
{
    const u8 *more = (const u8 *)op + PR_OP_TEXT_SIZE;
    PrOut *o = &j->out;
    PrDrawOp d;
    PrEpsAt at;
    char num[12];

    switch (op->kind) {
    case PR_OP_PAGE:
        return o->drv->text(o, op->x + dx, y + op->y, op->font, op->size,
                            (const u8 *)num, (u16)gus_utoa(j->number, num));
    case PR_OP_DRAW:
        memcpy(&d, more, sizeof d);
        return d.fn(d.ctx, d.arg, o, op->x + dx, y, d.w, d.h);
    case PR_OP_EPS:
        memcpy(&at, more, sizeof at);
        at.x += dx;
        at.y = y;
        return pr_eps_begin(o, (const char *)more + sizeof at, &at, &j->eps);
    case PR_OP_SPREAD:
        return o->x->spread(o, op->x + dx, y + op->y, op->font, op->size,
                            (const u8 *)op + PR_OP_RULE_SIZE, op->len,
                            op->x1);
    case PR_OP_LINK:
        return pr_mark_link(o, (u16)op->size, op->x + dx, y + op->y,
                            op->x1 + dx, y + op->y1);
    case PR_OP_HEAD:
        return pr_mark_head(o, op->font, y, more, op->len);
    default:
        return o->drv->rule(o, op->x + dx, y + op->y, op->x1 + dx,
                            y + op->y1, op->size);
    }
}

/* Draws at most `most` operations of r, 0: all, from j->drawn on. */
static int draw(PrJob *j, const PrRec *r, PrLen y, int up, int most)
{
    const PrLen dx = j->col * j->col_step;
    const u8 *p = (const u8 *)(r + 1), *end = (const u8 *)r + r->size;
    const u8 *from = p + j->drawn;
    const PrOp *op, *t = NULL;
    int err = GE_OK;

    if (j->quiet)
        return GE_OK;
    for (; p < end && err == GE_OK; p += op_bytes(op)) {
        op = (const PrOp *)(const void *)p;
        if (p < from) {                 /* done in the step before */
            if (op->kind == PR_OP_TEXT)
                t = op;
            continue;
        }
        if (most > 0 && most-- == 1 && p > from) {
            j->drawn = (u16)(p - (const u8 *)(r + 1));
            return GE_BUSY;
        }
        if (op->kind == PR_OP_TEXT) {
            t = op;
            err = j->out.drv->text(&j->out, op->x + dx, y + op->y, op->font,
                                   op->size, p + PR_OP_TEXT_SIZE, op->len);
        } else if (op->kind == PR_OP_WORD && t != NULL) {
            err = j->out.drv->text(&j->out, op->x + dx, y + t->y, t->font,
                                   t->size, p + PR_OP_WORD_SIZE, op->len);
        } else if (op->kind != PR_OP_UP || up) {
            err = draw_other(j, op, dx, y);
        }
    }
    j->drawn = 0;
    return err;
}

int pr_draw_rec(PrJob *j, const PrRec *r, PrLen y, int up)
{
    return draw(j, r, y, up, 0);
}

int pr_draw_part(PrJob *j, const PrRec *r, PrLen y, int up)
{
    return draw(j, r, y, up, j->fine ? FINE_OPS : 0);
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
    const PrLen cw = pr_cell_w(p);
    const PrLen size = fixed ? cw / 6 * 10 : foot ? p->footer_size
                                                  : p->header_size;
    const PrLen y = foot ? p->height - p->footer_y : p->header_y;
    PrLen left = p->left, right = p->width - p->right, x, w;
    char buf[200];
    u16 n;
    int i, err = GE_OK;

    if (fixed) {
        left = (left + cw / 2) / cw * cw;
        right = right / cw * cw;
    }
    for (i = 0; i < 3 && err == GE_OK; i++) {
        n = expand(p, no, pages, part[i], buf);
        if (n == 0)
            continue;
        pr_letters(o, (u8 *)buf, n);
        w = pr_text_width(font, size, (const u8 *)buf, n);
        x = i == 0 ? left : i == 1 ? left + (right - left - w) / 2
            : right - w;
        if (fixed)
            x = x / cw * cw;
        err = o->drv->text(o, GUS_MAX(x, 0L), y, font, size,
                           (const u8 *)buf, n);
    }
    return err;
}

/* ---- the job ---- */

int pr_begin(PrJob *j)
{
    int err;

    if (j->begun)
        return GE_OK;
    j->begun = 1;
    err = j->out.drv->begin_doc(&j->out);
    j->marks = j->out.x != NULL && j->out.x->mark != NULL;
    j->spread = j->out.x != NULL && j->out.x->spread != NULL;
    return err;
}

static int start_pass(PrJob *j)
{
    j->pass++;
    j->quiet = j->fn != NULL || ((j->flags & PR_JOB_TWO_PASS) && j->pass == 1);
    j->para_no = 0xFFFFFFFFUL;          /* the first one becomes 0 */
    j->pages = 0;
    j->number = (u16)j->first->first_page;
    j->note_no = 0;
    j->after = 0;
    j->flush = j->in_table = j->keep_prev = j->split = 0;
    j->head_row = 0;
    j->head.head = j->head.tail = 0;
    j->balance = 0;
    j->q.cap = PR_QUEUE_CAP;
    j->out.page = j->now = j->first;
    return pr_set_body(j, NULL);
}

/* All lines have been output. */
static int finish(PrJob *j)
{
    int err;

    if (j->page_open) {
        pr_end_column(j, PR_END_PAGE);
        return GE_BUSY;
    }
    if (j->pages == 0 || j->notes.tail > 0) {
        err = pr_open_page(j);
        return err == GE_OK ? GE_BUSY : err;
    }
    if (j->quiet && j->fn == NULL) {
        j->total_pages = j->pages;
        err = j->src.rewind(j->src.ctx);
        if (err == GE_OK)
            err = start_pass(j);
        return err == GE_OK ? GE_BUSY : err;
    }
    if (j->quiet)
        return GE_OK;
    return j->out.drv->end_doc(&j->out, j->pages);
}

/* One more step of a picture. */
static int eps_step(PrJob *j)
{
    int err = pr_eps_step(&j->out, j->eps);

    if (err == GE_BUSY)
        return GE_OK;
    pr_eps_free(j->eps);
    j->eps = NULL;
    return err;
}

/* Lays out what comes next, or pulls the next paragraph. */
static int lay_out(PrJob *j)
{
    int err;

    if (j->pulling)
        return pr_para_pull(j);
    if (j->noting || j->active) {
        err = j->noting ? pr_note_line(j) : pr_para_line(j);
        if (err != GE_TOOBIG)
            return err;
        if (j->hold != PR_HOLD_OFF) {   /* they cannot be made even */
            j->hold = PR_HOLD_OFF;
            j->check = 1;
            return GE_OK;
        }
        return pr_squeeze(j, j->noting ? j->last_rec : j->q.tail);
    }
    err = pr_para_next(j);
    if (err == GE_EOF) {
        j->flush = j->check = 1;
        return GE_OK;
    }
    return err == GE_BUSY ? GE_OK : err;
}

/* One unit of work; *cost is the number of lines it counts for. Returns
 * GE_BUSY while there is more. */
static int step_once(PrJob *j, u16 *cost)
{
    int err;

    *cost = 1;
    if (!j->quiet && !j->begun &&       /* on the paper of a first section */
        (j->flush || (j->active && j->para.kind != PR_PARA_SECTION))) {
        err = pr_begin(j);
    } else if (j->eps != NULL) {
        err = eps_step(j);
    } else if (j->ending) {
        err = pr_ending_step(j);
    } else if (j->heading) {
        err = pr_heading_step(j);
    } else if (j->emit_left > 0) {
        err = j->page_open ? pr_emit_line(j) : pr_open_page(j);
    } else if (j->check) {
        if (j->hold == PR_HOLD_OFF && j->page_open)
            *cost = 0;
        err = pr_decide(j);
    } else if (!j->flush) {
        err = j->waiting ? GE_INTERNAL : lay_out(j);
    } else {
        return finish(j);
    }
    return err == GE_OK ? GE_BUSY : err;
}

int pr_job_step(PrJob *j, u16 max_lines)
{
    u16 cost;

    while (j->err == GE_BUSY && max_lines > 0) {
        j->fine = max_lines == 1;
        j->err = step_once(j, &cost);
        max_lines = (u16)(max_lines - (j->fine ? 1 : cost));
    }
    return j->err;
}

static int job_new(PrJob **out, const PrSource *src, const PrPage *page,
                   const PrDriver *drv, int flags)
{
    PrJob *j = (PrJob *)mem_pcalloc(sizeof(PrJob));
    int err;

    *out = NULL;
    if (j == NULL)
        return GE_NOMEM;
    if (pr_without_more && drv == &pr_drv_pdf) {
        mem_pfree(j);
        return GE_UNSUPPORTED;
    }
    j->src = *src;
    j->out.drv = drv;
    j->out.sliced = 1;
    j->out.page = j->first = j->now = page;
    j->fixed = drv != NULL ? drv->fixed_pitch : 0;
    j->type = j->fixed ? page->type & (u8)~PR_TYPE_KERN : page->type;
    j->kern = j->type & PR_TYPE_KERN;
    j->cw = pr_cell_w(page);
    j->ch = pr_cell_h(page);
    j->flags = (u8)flags;
    j->out.plain = (u8)((flags & PR_JOB_PLAIN) != 0);
    j->err = GE_BUSY;
    j->head.cap = PR_HEAD_CAP;
    err = pr_set_body(j, NULL);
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
    return start_pass(*out);
}

int pr_map_begin(PrJob **out, const PrSource *src, const PrPage *page,
                 PrLineFn fn, void *ctx)
{
    int err = job_new(out, src, page, NULL, 0);

    if (err != GE_OK)
        return err;
    (*out)->fn = fn;
    (*out)->fn_ctx = ctx;
    return start_pass(*out);
}

u16 pr_job_pages(const PrJob *j)
{
    return j->pages;
}

int pr_job_pass(const PrJob *j)
{
    return j->pass;
}

int pr_job_column(const PrJob *j)
{
    return j->col;
}

void pr_out_free(PrOut *o)
{
    if (o->x != NULL && o->x->drop != NULL)
        o->x->drop(o);
    mem_pfree(o->state);
    pr_letters_end(o);
    o->state = NULL;
    o->x = NULL;
}

void pr_job_end(PrJob *j)
{
    if (j == NULL)
        return;
    pr_eps_free(j->eps);
    pr_out_free(&j->out);
    if (j->hy_open == 1)
        pr_hyph_close();
    mem_free(j->text);
    mem_free(j->runs);
    mem_free(j->q.h);
    mem_free(j->notes.h);
    mem_free(j->head.h);
    mem_free(j->dests);
    mem_pfree(j->copy);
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
