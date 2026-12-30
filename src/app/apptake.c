/* apptake.c -- printing what the user goes on changing (PR-14): the paragraphs
 * of a source go to a temporary file, and the queue (appprint.c) prints them
 * from there. That takes a fraction of the time that printing does, and little
 * memory; a sheet, a calendar or a list has no copy of its own as a document
 * of Write has.
 *
 * The file, private to the user, holds for each paragraph
 *     'P', the PrPara as it is in memory; or 'S': the same as the one before
 *     'R', a RunHead and the text, for each run
 * then 'E', and what the drawings of the source did, one after the other: 'D'
 * with a DrawHead and text or corners for each call of the driver, and 'E'.
 * It is read by the program that wrote it, hence no portable format. */
#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "tui_dlg.h"
#include "app_int.h"
#include "appprint.h"
#include "gusres.h"
#include <string.h>

#define BUF 2048U               /* for the file */
#define RUN 512U                /* longest text of a run */
#define DRAWINGS 40             /* more: such a job is printed at once */
#define LOOK 32                 /* paragraphs between two looks at the keys */
#define CORNERS 68              /* of an area: 2 numbers each */

typedef struct RunHead {
    u16 len, flags, link;
} RunHead;

enum { D_TEXT, D_RULE, D_AREA };

typedef struct DrawHead {
    u8 what;                    /* D_* */
    u8 n;                       /* length of the text, or corners */
    i16 font;                   /* or the grey of an area */
    PrLen at[5];                /* x, y and size, or x0, y0, x1, y1; the last:
                                 * thickness of a line */
} DrawHead;

typedef struct Drawing {
    int (*draw)(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
                PrLen h);
    void *ctx;
    u16 arg;
    PrLen w, h;
    u32 at;                     /* of its first call in the file */
} Drawing;

typedef struct Taken {
    OsFile f;
    char path[GUS_PATH_MAX];
    IoRd r;
    IoWr w;
    PrPage page;
    PrPara para;                /* the one written or read last */
    u16 n;                      /* drawings */
    Drawing d[DRAWINGS];
    PrLen xy[2 * CORNERS];
    u8 buf[BUF];
    u8 text[RUN];
    u8 word[256];               /* of a drawing */
} Taken;

/* ================= taking ================= */

/* o->user is the file. */
static int put_call(PrOut *o, int what, int n, int font,
                    const PrLen *at, const void *more, u16 size)
{
    Taken *t = (Taken *)o->user;
    DrawHead h;

    memset(&h, 0, sizeof h);
    h.what = (u8)what;
    h.n = (u8)n;
    h.font = (i16)font;
    memcpy(h.at, at, sizeof h.at);
    io_putc(&t->w, 'D');
    io_write(&t->w, &h, sizeof h);
    if (size > 0)
        io_write(&t->w, more, size);
    return io_wr_err(&t->w);
}

static int take_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                     const u8 *s, u16 n)
{
    PrLen at[5];

    at[0] = x;
    at[1] = y;
    at[2] = size;
    at[3] = at[4] = 0;
    n = GUS_MIN(n, 255);
    return put_call(o, D_TEXT, n, font, at, s, n);
}

static int take_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1,
                     PrLen w)
{
    PrLen at[5];

    at[0] = x0;
    at[1] = y0;
    at[2] = x1;
    at[3] = y1;
    at[4] = w;
    return put_call(o, D_RULE, 0, 0, at, NULL, 0);
}

static int take_area(PrOut *o, const PrLen *xy, int n, int grey, PrLen w)
{
    PrLen at[5];

    if (n > CORNERS)
        return GE_TOOBIG;
    memset(at, 0, sizeof at);
    at[4] = w;
    return put_call(o, D_AREA, n, grey, at, xy,
                    (u16)((u16)n * 2 * sizeof xy[0]));
}

/* Runs the drawings of the source with drivers that write down the calls. */
static int take_drawings(Taken *t, const AppPrint *p)
{
    PrDriver drv;
    PrOut o;
    Drawing *d;
    int rc = GE_OK;

    memset(&drv, 0, sizeof drv);
    drv.name = p->drv->name;
    drv.fixed_pitch = p->drv->fixed_pitch;
    drv.text = take_text;
    drv.rule = take_rule;
    drv.area = p->drv->area != NULL ? take_area : NULL;
    memset(&o, 0, sizeof o);
    o.drv = &drv;
    o.page = p->page;
    o.user = t;
    for (d = t->d; d < t->d + t->n && rc == GE_OK; d++) {
        d->at = io_wr_tell(&t->w);
        rc = d->draw(d->ctx, d->arg, &o, 0, 0, d->w, d->h);
        io_putc(&t->w, 'E');
    }
    return rc;
}

static int draw(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
                PrLen h);

static int put_para(Taken *t, const AppPrint *p, PrPara *q)
{
    Drawing *d;

    /* These have more behind pointers. No source that needs this has them. */
    if (q->kind == PR_PARA_SECTION || q->kind == PR_PARA_EPS)
        return GE_UNSUPPORTED;
    if (q->kind == PR_PARA_DRAW) {
        if (t->n == DRAWINGS)
            return GE_TOOBIG;
        d = &t->d[t->n];
        d->draw = q->draw;
        d->ctx = q->draw_ctx;
        d->arg = q->draw_arg;
        d->w = p->page->width - p->page->left - p->page->right -
            q->indent_left - q->indent_right;
        d->h = q->height;
        q->draw = draw;
        q->draw_ctx = t;
        q->draw_arg = t->n++;
    }
    if (memcmp(q, &t->para, sizeof *q) == 0) {
        io_putc(&t->w, 'S');
    } else {
        t->para = *q;
        io_putc(&t->w, 'P');
        io_write(&t->w, q, sizeof *q);
    }
    return io_wr_err(&t->w);
}

static int put_runs(Taken *t, const PrSource *s)
{
    PrRun r;
    RunHead h;
    int rc;

    for (;;) {
        memset(&r, 0, sizeof r);
        rc = s->next_run(s->ctx, &r);
        if (rc != GE_OK)
            return rc == GE_EOF ? io_wr_err(&t->w) : rc;
        if (r.len > RUN)
            return GE_TOOBIG;
        h.len = r.len;
        h.flags = r.flags;
        h.link = r.link;
        io_putc(&t->w, 'R');
        io_write(&t->w, &h, sizeof h);
        io_write(&t->w, r.text, r.len);
    }
}

static int take(Taken *t, const AppPrint *p)
{
    PrPara q;
    OsStat like;
    u16 k = 0;
    int rc = os_tmp_name(t->path, sizeof t->path);

    if (rc != GE_OK) {
        t->path[0] = 0;
        return rc;
    }
    memset(&like, 0, sizeof like);
    like.perm = 0600;
    t->f = os_create_like(t->path, &like);
    if (t->f < 0)
        return t->f;
    io_wr_file(&t->w, t->f, t->buf, BUF);
    rc = p->src.rewind(p->src.ctx);
    while (rc == GE_OK || rc == GE_BUSY) {
        memset(&q, 0, sizeof q);
        rc = p->src.next_para(p->src.ctx, &q);
        if (rc == GE_OK)
            rc = put_para(t, p, &q);
        if (rc == GE_OK && q.kind != PR_PARA_BREAK &&
            q.kind != PR_PARA_COLUMN && q.kind != PR_PARA_DRAW)
            rc = put_runs(t, &p->src);
        if ((rc == GE_OK || rc == GE_BUSY) && ++k % LOOK == 0 &&
            tui_progress_update(0) != GE_OK)
            rc = GE_CANCEL;
    }
    if (rc != GE_EOF)
        return rc;
    io_putc(&t->w, 'E');
    rc = take_drawings(t, p);
    return rc == GE_OK ? io_flush(&t->w) : rc;
}

/* ================= giving it to the job ================= */

/* Reads on at a place in the file. */
static int read_at(Taken *t, u32 at)
{
    if (os_seek(t->f, (i32)at, OS_SEEK_SET) < 0)
        return GE_IO;
    io_rd_file(&t->r, t->f, t->buf, BUF);
    t->r.offset = at;
    return GE_OK;
}

static int give_rewind(void *ctx)
{
    return read_at((Taken *)ctx, 0);
}

static int give_run(void *ctx, PrRun *r)
{
    Taken *t = (Taken *)ctx;
    RunHead h;
    int rc;

    if (io_peek(&t->r) != 'R')
        return io_rd_err(&t->r) != GE_OK ? io_rd_err(&t->r) : GE_EOF;
    (void)io_getc(&t->r);
    rc = io_read(&t->r, &h, sizeof h);
    if (rc == GE_OK)
        rc = h.len <= RUN ? io_read(&t->r, t->text, h.len) : GE_FORMAT;
    r->text = t->text;
    r->len = h.len;
    r->flags = h.flags;
    r->link = h.link;
    return rc == GE_EOF ? GE_IO : rc;
}

static int give_para(void *ctx, PrPara *p)
{
    Taken *t = (Taken *)ctx;
    PrRun r;
    int c, rc = GE_OK;

    while (io_peek(&t->r) == 'R' && rc == GE_OK)    /* not asked for */
        rc = give_run(t, &r);
    if (rc != GE_OK)
        return rc;
    c = io_getc(&t->r);
    if (c == 'E')
        return GE_EOF;
    if (c == 'P')
        rc = io_read(&t->r, &t->para, sizeof t->para);
    else if (c != 'S')
        rc = GE_IO;
    *p = t->para;
    return rc == GE_EOF ? GE_IO : rc;
}

/* One call of the driver, moved to where the drawing is. */
static int give_call(Taken *t, PrOut *o, PrLen x, PrLen y)
{
    const PrDriver *const drv = o->drv;
    DrawHead h;
    int i, rc = io_read(&t->r, &h, sizeof h);

    if (rc != GE_OK)
        return rc;
    if (h.what == D_RULE)
        return drv->rule(o, x + h.at[0], y + h.at[1], x + h.at[2],
                         y + h.at[3], h.at[4]);
    if (h.what == D_TEXT) {
        rc = io_read(&t->r, t->word, h.n);
        return rc != GE_OK ? rc : drv->text(o, x + h.at[0], y + h.at[1],
                                            h.font, h.at[2], t->word, h.n);
    }
    if (h.n > CORNERS)
        return GE_FORMAT;
    rc = io_read(&t->r, t->xy, (u16)((u16)h.n * 2 * sizeof t->xy[0]));
    if (rc != GE_OK || drv->area == NULL)
        return rc;
    for (i = 0; i < h.n; i++) {
        t->xy[2 * i] += x;
        t->xy[2 * i + 1] += y;
    }
    return drv->area(o, t->xy, h.n, h.font, h.at[4]);
}

/* A drawing: PrPara.draw. The paragraphs have gone on by now; they are read
 * on from where they were. */
static int draw(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
                PrLen h)
{
    Taken *t = (Taken *)ctx;
    const u32 was = io_rd_tell(&t->r);
    int rc, rc2, c;

    (void)w;
    (void)h;
    rc = arg < t->n ? read_at(t, t->d[arg].at) : GE_RANGE;
    while (rc == GE_OK && (c = io_getc(&t->r)) != 'E')
        rc = c == 'D' ? give_call(t, o, x, y) : GE_IO;
    rc2 = read_at(t, was);
    if (rc == GE_EOF)
        rc = GE_IO;
    return rc != GE_OK ? rc : rc2;
}

/* ================= the job ================= */

static void release(void *ctx)
{
    Taken *t = (Taken *)ctx;

    if (t->f >= 0) {
        os_close(t->f);
        os_remove(t->path);
    }
    mem_pfree(t);
}

int app_print_copy(const AppPrint *p)
{
    AppPrint a = *p;
    Taken *t = (Taken *)mem_pcalloc(sizeof *t);
    int rc = GE_NOMEM;

    if (t != NULL) {
        t->f = -1;
        tui_progress_begin(tui_str(STR_PRINT_TITLE), p->name);
        t->page = *p->page;     /* it may go with the source */
        rc = take(t, p);
        tui_progress_end();
        if (rc != GE_OK)
            release(t);
    }
    if (rc == GE_OK || rc == GE_CANCEL) {
        if (p->release != NULL)
            p->release(p->ctx);
        if (rc == GE_CANCEL) {
            tui_status_msgf(tui_str(STR_PRINT_STOPPED), p->name);
            return rc;
        }
        a.page = &t->page;
        a.src.ctx = a.ctx = t;
        a.src.rewind = give_rewind;
        a.src.next_para = give_para;
        a.src.next_run = give_run;
        a.release = release;
        rc = app_print_start(&a);
        tui_idle_in(0);         /* the user has asked for it: no pause first */
        if (rc != GE_OK)
            tui_error(tui_str(STR_PRINT_TITLE), rc);
        return rc;
    }
    /* No room on the disk, or in memory: while he waits, then. That also
     * tells him what is wrong with the source. */
    a.now = 1;
    return app_print_start(&a);
}
