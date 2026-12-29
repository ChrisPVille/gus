/* wrpage.c -- page breaks (WR-6): the layout of a document as a job of the
 * print core, and the table of its pages, made in idle time. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define FIRST_PAGES 32          /* entries the table starts with */
#define MAX_PAGES (MEM_BLOCK_MAX / sizeof(WrPage))
/* Units of layout in one idle slice. Most cost 5,000 to 30,000 cycles on the
 * 68010, and a slice may take 160,000. */
#define SLICE_LINES 3
#define WAIT_LINES 60

/* ================= a layout ================= */

void wr_today(char *buf)
{
    GusDate d;
    u32 t = os_time();

    gus_date_from_time(t + (u32)os_tz_offset(t), &d);
    gus_fmt_date(buf, &d);
}

int wr_layout_begin(WrLayout *l, const TxDoc *tx, const GssSheet *sheet,
                    const char *date)
{
    char today[12];
    int rc;

    l->job = NULL;
    l->g = NULL;
    if (date == NULL) {
        wr_today(today);
        date = today;
    }
    rc = gss_page_setup(tx, &l->page, date);
    if (rc == GE_OK)
        rc = gss_source_new(&l->g, tx, sheet, &l->src);
    if (rc == GE_OK)
        gss_source_marked(l->g);
    return rc;
}

void wr_layout_end(WrLayout *l)
{
    pr_job_end(l->job);
    gss_source_free(l->g);
    l->job = NULL;
    l->g = NULL;
}

/* Finds the code &P from s on. */
static char *find_count(char *s)
{
    for (; *s; s++)
        if (*s == '&') {
            if (s[1] == 'P')
                return s;
            if (s[1])
                s++;
        }
    return NULL;
}

/* 1 if a part has the code &P. With a count > 0 the code is replaced as far
 * as there is room. */
static int counts(char *part, u16 count)
{
    char *p = part, rest[48];

    while ((p = find_count(p)) != NULL) {
        gus_strlcpy(rest, p + 2, sizeof rest);
        if (count == 0 || strlen(part) + 4 >= 48)
            return 1;
        p += gus_utoa(count, p);
        gus_strlcpy(p, rest, (u16)(48 - (p - part)));
    }
    return 0;
}

/* 1 if this is the text of the field for the number of pages. */
static int is_pages(const u8 *s, u16 n)
{
    return n == 5 && memcmp(s, "pages", 5) == 0;
}

/* 1 if a field of the text shows the number of pages. Looks at the whole
 * text, 70 cycles for each character. */
static int has_pages_field(const TxDoc *tx)
{
    const u32 len = tx_len(tx->text);
    u32 pos;
    u16 n, attr;
    u8 b[6];

    for (pos = 0; pos < len; pos += n) {
        n = tx_run(tx->text, pos, NULL, 0x4000, &attr);
        if (n == 0)
            break;
        if (n == 5 && (attr & TXA_FIELD) &&
            tx_read(tx->text, pos, b, 5) == 5 && is_pages(b, 5))
            return 1;
    }
    return 0;
}

int wr_layout_flags(WrLayout *l, const TxDoc *tx, const WrDoc *known)
{
    const int valid = known != NULL && wr_pages_valid(known);
    const u16 count = (u16)(valid ? known->npages : 0);
    int i, two = 0;

    for (i = 0; i < 3; i++) {
        two |= counts(l->page.header[i], count);
        two |= counts(l->page.footer[i], count);
    }
    if (!two)
        two = valid ? known->count_field : has_pages_field(tx);
    return two ? PR_JOB_TWO_PASS : 0;
}

/* ================= making the page table ================= */

struct WrMap {
    WrLayout l;
    WrDoc *d;
    MemH tab;
    u16 n, cap;
    PrSource src;               /* l.src, watched */
    u8 count_field;
    u32 of;                     /* `changes` of the document */
};
typedef struct WrMap WrMap;

/* The job reads the document through these, which notice a field with the
 * number of pages. */
static int map_rewind(void *ctx)
{
    PrSource *s = &((WrMap *)ctx)->l.src;

    return s->rewind(s->ctx);
}

static int map_next_para(void *ctx, PrPara *p)
{
    PrSource *s = &((WrMap *)ctx)->l.src;

    return s->next_para(s->ctx, p);
}

static int map_next_run(void *ctx, PrRun *r)
{
    WrMap *m = (WrMap *)ctx;
    int rc = m->l.src.next_run(m->l.src.ctx, r);

    if (rc == GE_OK && (r->flags & PR_R_FIELD) && is_pages(r->text, r->len))
        m->count_field = 1;
    return rc;
}

/* Notes where a page starts. */
static int on_line(void *ctx, u16 page, u32 para, u32 off)
{
    WrMap *m = (WrMap *)ctx;
    WrPage *p;
    u16 cap;

    if ((u16)(page - (u16)m->l.page.first_page) < m->n)
        return 0;
    if (m->n == m->cap) {
        cap = (u16)GUS_MIN((u32)m->cap * 2, MAX_PAGES);
        if (cap == m->cap ||
            mem_resize(m->tab, (u16)(cap * sizeof(WrPage))) != GE_OK)
            return 1;
        m->cap = cap;
    }
    p = (WrPage *)mem_lock(m->tab) + m->n;
    p->para = para;
    p->off = off;
    mem_unlock(m->tab);
    m->n++;
    return 0;
}

static void map_free(WrDoc *d)
{
    WrMap *m = d->map;

    if (m == NULL)
        return;
    wr_layout_end(&m->l);
    mem_free(m->tab);
    mem_pfree(m);
    d->map = NULL;
}

static int map_begin(WrDoc *d)
{
    WrMap *m = (WrMap *)mem_pcalloc(sizeof *m);
    int rc;

    if (m == NULL)
        return GE_NOMEM;
    d->map = m;
    m->d = d;
    m->of = d->changes;
    m->cap = FIRST_PAGES;
    m->src.ctx = m;
    m->src.rewind = map_rewind;
    m->src.next_para = map_next_para;
    m->src.next_run = map_next_run;
    m->tab = mem_alloc(FIRST_PAGES * sizeof(WrPage));
    rc = m->tab != 0 ? wr_layout_begin(&m->l, d->tx, d->sheet, NULL)
                     : GE_NOMEM;
    if (rc == GE_OK)
        rc = pr_map_begin(&m->l.job, &m->src, &m->l.page, on_line, m);
    if (rc != GE_OK)
        map_free(d);
    return rc;
}

/* The table is complete and becomes that of the document. */
static void map_done(WrDoc *d)
{
    WrMap *m = d->map;

    mem_free(d->pages);
    d->pages = m->tab;
    d->npages = m->n;
    d->first_page = m->l.page.first_page;
    d->pages_of = m->of;
    d->count_field = m->count_field;
    m->tab = 0;
    map_free(d);
    wr_status_due(d);
}

/* Goes on for some lines: GE_BUSY, GE_OK when the table is complete, or an
 * error, after which it waits for the next change of the document. */
static int map_step(WrDoc *d, u16 lines)
{
    int rc = GE_OK;

    if (d->map != NULL && d->map->of != d->changes)
        map_free(d);
    if (d->map == NULL)
        rc = map_begin(d);
    if (rc == GE_OK)
        rc = pr_job_step(d->map->l.job, lines);
    if (rc == GE_BUSY)
        return rc;
    if (rc == GE_OK) {
        map_done(d);
    } else {
        map_free(d);
        d->map_failed = 1;
    }
    return rc;
}

int wr_pages_valid(const WrDoc *d)
{
    return d->pages != 0 && d->pages_of == d->changes;
}

int wr_pages_slice(WrDoc *d)
{
    if (wr_pages_valid(d) || d->map_failed)
        return 0;
    return map_step(d, SLICE_LINES) == GE_BUSY;
}

int wr_pages_wait(WrDoc *d)
{
    int rc = GE_BUSY;
    u32 done, all;

    if (wr_pages_valid(d))
        return GE_OK;
    tui_progress_begin(tui_str(STR_WR_PAGES_TITLE), tui_str(STR_WR_PAGES));
    all = tx_para_count(d->tx->text) / 1000 + 1;
    while (rc == GE_BUSY) {
        rc = map_step(d, WAIT_LINES);
        if (rc != GE_BUSY)
            break;
        done = 0;
        if (d->map->n > 0) {
            done = ((WrPage *)mem_lock(d->map->tab))[d->map->n - 1].para;
            mem_unlock(d->map->tab);
        }
        if (tui_progress_update((u16)GUS_MIN(done / all, 1000)) != GE_OK)
            rc = GE_CANCEL;
    }
    tui_progress_end();
    return rc;
}

void wr_pages_free(WrDoc *d)
{
    map_free(d);
    mem_free(d->pages);
    d->pages = 0;
    d->npages = 0;
}

/* ================= using it ================= */

u16 wr_page_at(const WrDoc *d, u32 para, u32 off)
{
    const WrPage *t;
    u16 lo = 0, hi = d->npages, mid;

    if (d->pages == 0 || hi == 0)
        return 0;
    t = (const WrPage *)mem_lock(d->pages);
    while (hi - lo > 1) {       /* page lo starts here or before */
        mid = (u16)((lo + hi) >> 1);
        if (t[mid].para < para || (t[mid].para == para && t[mid].off <= off))
            lo = mid;
        else
            hi = mid;
    }
    mem_unlock(d->pages);
    return (u16)(d->first_page + lo);
}

int wr_page_start(const WrDoc *d, u16 no, u32 *pos)
{
    const TxStore *t = d->tx->text;
    u16 i = (u16)(no - (u16)d->first_page);
    WrPage p;
    u32 start;

    if (d->pages == 0 || no < (u16)d->first_page || i >= d->npages)
        return GE_RANGE;
    p = ((const WrPage *)mem_lock(d->pages))[i];
    mem_unlock(d->pages);
    start = tx_para_pos(t, p.para);
    *pos = GUS_MIN(start + p.off, tx_para_end(t, start));
    return GE_OK;
}
