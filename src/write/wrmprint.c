/* wrmprint.c -- printing a mail merge (WR-26): the texts are made one after
 * the other while the pages are written, so that a thousand letters need no
 * more memory than one. Labels are small pages, several on a sheet. */
#include "wr_int.h"
#include "gusrec.h"             /* envelopes */
#include <string.h>

typedef struct WrMergeJob {
    TxDoc *form;                /* a copy, its suggestions accepted */
    WrSource *s;
    GssSheet *sheet;
    WrMergeOut how;
    PrPage page;                /* of a letter, a label or an envelope */
    PrPage paper;               /* what labels are printed on */
    PrSection sect;             /* page numbers begin again */
    PrSource src;
    PrJob *job;
    /* the text at hand */
    u16 row;
    TxDoc *tx;                  /* NULL: none */
    WrLayout l;
    struct WrDraws *draws;      /* the charts of all texts */
    u8 started;                 /* its section was given */
    /* labels */
    const PrDriver *drv;
    u16 label;                  /* number on the sheet */
    u16 sheets;
    PrLen dx, dy;
} WrMergeJob;

/* ================= the texts as one ================= */

static void drop_text(WrMergeJob *m)
{
    m->l.draws = NULL;          /* it stays */
    wr_layout_end(&m->l);
    memset(&m->l, 0, sizeof m->l);
    if (m->tx != NULL)
        tx_doc_free(m->tx);
    m->tx = NULL;
}

static int src_rewind(void *ctx)
{
    WrMergeJob *m = (WrMergeJob *)ctx;

    drop_text(m);
    m->row = 0;
    return GE_OK;
}

/* Makes the text for the next record. GE_EOF: there is none. */
static int next_text(WrMergeJob *m)
{
    int rc;

    if (m->row >= m->s->rows)
        return GE_EOF;
    rc = wr_merge_one(&m->tx, m->form, m->s, m->row);
    if (rc != GE_OK)
        return rc;
    m->row++;
    m->started = 0;
    rc = wr_layout_begin(&m->l, m->tx, m->sheet, NULL);
    if (m->draws == NULL) {
        m->draws = m->l.draws;
    } else {
        wr_draws_free(m->l.draws);
        m->l.draws = m->draws;
    }
    if (rc != GE_OK)
        drop_text(m);
    return rc;
}

static int src_next_para(void *ctx, PrPara *p)
{
    WrMergeJob *m = (WrMergeJob *)ctx;
    int rc;

    for (;;) {
        if (m->tx == NULL) {
            rc = next_text(m);
            if (rc != GE_OK)
                return rc;
        }
        if (!m->started) {
            m->started = 1;
            memset(p, 0, sizeof *p);
            p->kind = PR_PARA_SECTION;
            p->section = &m->sect;
            return GE_OK;
        }
        rc = m->l.src.next_para(m->l.src.ctx, p);
        if (rc != GE_EOF)
            return rc;
        drop_text(m);
    }
}

static int src_next_run(void *ctx, PrRun *r)
{
    WrMergeJob *m = (WrMergeJob *)ctx;

    return m->started && m->tx != NULL
        ? m->l.src.next_run(m->l.src.ctx, r) : GE_EOF;
}

/* ================= labels: several pages on a sheet =================
 * A driver between the job and the real one. A job runs in steps, others
 * between them: `now` is set for each step. */

static WrMergeJob *now;

/* The real driver sees the sheet as the page. */
#define WITH_SHEET(o, call) \
    do { const PrPage *own = (o)->page; int rc_; \
        (o)->page = &now->paper; rc_ = call; (o)->page = own; \
        return rc_; } while (0)

static int up_begin_doc(PrOut *o)
{
    WITH_SHEET(o, now->drv->begin_doc(o));
}

static int up_begin_page(PrOut *o, u16 number)
{
    const u16 per = (u16)(now->how.across * now->how.down);
    const u16 at = (u16)(now->label % per);

    (void)number;
    now->dx = now->page.width * (at % now->how.across);
    now->dy = now->page.height * (at / now->how.across);
    if (at != 0)
        return GE_OK;
    now->sheets++;
    WITH_SHEET(o, now->drv->begin_page(o, now->sheets));
}

static int up_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                   const u8 *s, u16 n)
{
    WITH_SHEET(o, now->drv->text(o, x + now->dx, y + now->dy, font, size, s,
                                 n));
}

static int up_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    WITH_SHEET(o, now->drv->rule(o, x0 + now->dx, y0 + now->dy,
                                 x1 + now->dx, y1 + now->dy, w));
}

static int up_end_page(PrOut *o)
{
    const u16 per = (u16)(now->how.across * now->how.down);

    if ((now->label + 1) % per != 0) {
        now->label++;
        return GE_OK;
    }
    /* A driver may need several calls for this. */
    {
        const PrPage *own = o->page;
        int rc;

        o->page = &now->paper;
        rc = now->drv->end_page(o);
        o->page = own;
        if (rc == GE_OK)
            now->label++;
        return rc;
    }
}

static int up_end_doc(PrOut *o, u16 pages)
{
    const PrPage *own = o->page;
    const u16 per = (u16)(now->how.across * now->how.down);
    int rc = GE_OK;

    (void)pages;
    o->page = &now->paper;
    if (now->label % per != 0) {
        rc = now->drv->end_page(o);
        if (rc == GE_OK)
            now->label = 0;
    }
    if (rc == GE_OK)
        rc = now->drv->end_doc(o, now->sheets);
    o->page = own;
    return rc;
}

static const PrDriver up_flow = {
    "labels", 0, up_begin_doc, up_begin_page, up_text, up_rule, up_end_page,
    up_end_doc, NULL
};
static const PrDriver up_fixed = {
    "labels", 1, up_begin_doc, up_begin_page, up_text, up_rule, up_end_page,
    up_end_doc, NULL
};

/* ================= pages ================= */

/* The margins of a label or an envelope, whose size is set. */
static void small_page(PrPage *p, PrLen side, PrLen top)
{
    p->left = side;
    p->top = top;
    p->right = p->bottom = PR_MM(5);
    p->first_page = 1;
    memset(p->header, 0, sizeof p->header);
    memset(p->footer, 0, sizeof p->footer);
}

/* What the pages of the job are. The form's own paper is the sheet that labels
 * are on. */
static void set_pages(WrMergeJob *m)
{
    PrPage *p = &m->page;

    (void)gss_page_setup(m->form, p, NULL);
    gss_page_fonts(p, m->sheet);
    if (m->how.kind == WR_MP_LABELS) {
        m->paper = *p;
        p->width /= m->how.across;
        p->height /= m->how.down;
        if (p->cpi == 0)        /* on the grid of a line printer, too */
            p->width -= p->width % 7200;
        p->height -= p->height % 12000;
        small_page(p, PR_MM(7), PR_MM(5));
        p->landscape = 0;
    } else if (m->how.kind == WR_MP_ENVELOPES) {
        (void)rec_envelope(m->how.envelope, &p->width, &p->height);
        p->landscape = 1;
        /* Where the post reads the address. */
        small_page(p, p->width * 9 / 20, p->height * 9 / 20);
    }
    m->sect.page = p;
    m->sect.start = PR_SEC_PAGE;
    m->sect.restart = 1;
}

/* ================= the job ================= */

int wr_mjob_new(void **out, const TxDoc *form, const char *path, WrSource *s,
                const WrMergeOut *how)
{
    WrMergeJob *m = (WrMergeJob *)mem_pcalloc(sizeof *m);
    int rc = GE_NOMEM;

    *out = NULL;
    if (m == NULL) {
        wr_src_close(s);
        return rc;
    }
    m->s = s;
    m->how = *how;
    m->how.across = GUS_MAX(m->how.across, 1);
    m->how.down = GUS_MAX(m->how.down, 1);
    rc = wr_viewed(&m->form, form, TXV_ACCEPTED, 0, NULL);
    if (rc == GE_OK)
        rc = wr_sheet_new(&m->sheet, &wr_kind, form, path);
    if (rc != GE_OK) {
        wr_mjob_free(m);
        return rc;
    }
    set_pages(m);
    m->src.ctx = m;
    m->src.rewind = src_rewind;
    m->src.next_para = src_next_para;
    m->src.next_run = src_next_run;
    *out = m;
    return GE_OK;
}

int wr_mjob_begin(void *job, const PrDriver *drv, IoWr *w)
{
    WrMergeJob *m = (WrMergeJob *)job;

    if (m->s->rows == 0)
        return GE_NOTFOUND;
    m->drv = drv;
    if (m->how.kind == WR_MP_LABELS)
        drv = drv->fixed_pitch ? &up_fixed : &up_flow;
    now = m;
    return pr_job_begin(&m->job, &m->src, &m->page, drv, w, NULL, 0);
}

int wr_mjob_step(void *job, u16 units)
{
    now = (WrMergeJob *)job;
    return pr_job_step(now->job, units);
}

u16 wr_mjob_pages(const void *job)
{
    const WrMergeJob *m = (const WrMergeJob *)job;

    return m->how.kind == WR_MP_LABELS ? m->sheets : pr_job_pages(m->job);
}

void wr_mjob_free(void *job)
{
    WrMergeJob *m = (WrMergeJob *)job;

    if (m == NULL)
        return;
    now = m;
    if (m->job != NULL)
        pr_job_end(m->job);
    drop_text(m);
    wr_draws_free(m->draws);
    if (m->form != NULL)
        tx_doc_free(m->form);
    gss_free(m->sheet);
    wr_src_close(m->s);
    mem_pfree(m);
    now = NULL;
}
