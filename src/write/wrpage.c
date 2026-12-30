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
    l->tx = tx;
    l->draws = NULL;
    l->lay = NULL;
    if (date == NULL) {
        wr_today(today);
        date = today;
    }
    rc = gss_page_setup(tx, &l->page, date);
    gss_page_fonts(&l->page, sheet);
    if (rc == GE_OK)
        rc = gss_source_new(&l->g, tx, sheet, &l->src);
#ifdef GUS_FULL
    if (rc == GE_OK)
        rc = wr_draws_new(&l->draws, tx);
#endif
    if (rc == GE_OK)
        rc = wr_lay_new(&l->lay, l);
    if (rc == GE_OK) {
        gss_source_marked(l->g);
        gss_source_hook(l->g, wr_lay_para, wr_lay_run, l);
    }
    return rc;
}

void wr_layout_end(WrLayout *l)
{
    pr_job_end(l->job);
    gss_source_free(l->g);
#ifdef GUS_FULL
    wr_draws_free(l->draws);
#endif
    wr_lay_free(l->lay);
    l->draws = NULL;
    l->lay = NULL;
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

int wr_layout_flags(WrLayout *l, const TxDoc *tx, const WrDoc *known)
{
    const int valid = known != NULL && wr_pages_valid(known);
    const u16 count = (u16)(valid ? known->npages : 0);
    int i, two = 0;

    for (i = 0; i < 3; i++) {
        two |= counts(l->page.header[i], count);
        two |= counts(l->page.footer[i], count);
    }
    (void)tx;
    /* References need the places they lead to before the job begins. */
    if (!valid || known->refs || known->count_field)
        two |= wr_lay_scan(l) > 0;
    return two ? PR_JOB_TWO_PASS : 0;
}

/* ================= making the page table ================= */

struct WrMap {
    WrLayout l;
    WrDoc *d;
    MemH tab;
    u16 n, cap;
    u16 seen;                   /* pages noted so far */
    u32 para, src_para, pos;    /* a paragraph of the text, its number as the
                                 * job counts, and where it starts */
    u8 skips;                   /* some are not given to the job */
    u32 of;                     /* `changes` of the document */
};
typedef struct WrMap WrMap;

/* The paragraph of the text that is number n of those the job has got: some
 * objects are not printed. */
static u32 text_para(WrMap *m, u32 n)
{
    const TxDoc *tx = m->l.tx;

    if (!m->skips)
        return n;
    for (;;) {
        while (m->pos < tx_len(tx->text) &&
               wr_lay_skipped(tx, tx_para_attr(tx->text, m->pos))) {
            m->pos = tx_para_end(tx->text, m->pos) + 1;
            m->para++;
        }
        if (m->src_para >= n || m->pos >= tx_len(tx->text))
            return m->para;
        m->pos = tx_para_end(tx->text, m->pos) + 1;
        m->para++;
        m->src_para++;
    }
}

/* Notes where a page starts. */
static int on_line(void *ctx, u16 page, u32 para, u32 off)
{
    WrMap *m = (WrMap *)ctx;
    WrPage *p;
    u16 cap;

    /* Numbers may begin again, and pages may be empty. */
    if (pr_job_pages(m->l.job) < m->seen)
        return 0;
    m->seen = (u16)(pr_job_pages(m->l.job) + 1);
    if (m->n == m->cap) {
        cap = (u16)GUS_MIN((u32)m->cap * 2, MAX_PAGES);
        if (cap == m->cap ||
            mem_resize(m->tab, (u16)(cap * sizeof(WrPage))) != GE_OK)
            return 1;
        m->cap = cap;
    }
    para = text_para(m, para);
    p = (WrPage *)mem_lock(m->tab) + m->n;
    p->para = para;
    p->off = off;
    p->no = page;
    p->index = (u16)(m->seen - 1);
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
    int rc, id;

    if (m == NULL)
        return GE_NOMEM;
    d->map = m;
    m->d = d;
    m->of = d->changes;
    m->cap = FIRST_PAGES;
    for (id = TXS_USER; id < TXS_MAX; id++)
        m->skips |= (u8)wr_lay_skipped(d->tx, (u16)id);
    m->tab = mem_alloc(FIRST_PAGES * sizeof(WrPage));
    rc = m->tab != 0 ? wr_layout_begin(&m->l, d->tx, d->sheet, NULL)
                     : GE_NOMEM;
    if (rc == GE_OK && d->doc != NULL)
        wr_layout_path(&m->l, doc_path(d->doc));
    else if (rc == GE_OK)
        wr_layout_path(&m->l, d->source);   /* a copy: wr_generate() */
    if (rc == GE_OK)
        rc = pr_map_begin(&m->l.job, &m->l.src, &m->l.page, on_line, m);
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
    d->entries = m->n;
    d->npages = pr_job_pages(m->l.job);
    d->first_page = m->l.page.first_page;
    d->pages_of = m->of;
    d->count_field = (u8)wr_lay_numbers(&m->l);
    d->refs = (u8)wr_lay_refs(&m->l);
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
    if (wr_wins == NULL) {              /* from the command line */
        while (rc == GE_BUSY)
            rc = map_step(d, WAIT_LINES);
        return rc;
    }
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

/* The entry for the page with a place; 0 if there is none. */
static int find_page(const WrDoc *d, u32 para, u32 off, WrPage *p)
{
    const WrPage *t;
    u16 lo = 0, hi = d->entries, mid;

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
    *p = t[lo];
    mem_unlock(d->pages);
    return 1;
}

u16 wr_page_at(const WrDoc *d, u32 para, u32 off)
{
    WrPage p;

    return (u16)(find_page(d, para, off, &p) ? p.no : 0);
}

u16 wr_page_index(const WrDoc *d, u32 para, u32 off)
{
    WrPage p;

    return (u16)(find_page(d, para, off, &p) ? p.index : 0);
}

/* The entry for the first page with this number. */
static int find_number(const WrDoc *d, u16 no, WrPage *p)
{
    const WrPage *tab;
    u16 i;

    if (d->pages == 0)
        return 0;
    tab = (const WrPage *)mem_lock(d->pages);
    for (i = 0; i < d->entries && tab[i].no != no; i++)
        ;
    if (i < d->entries)
        *p = tab[i];
    mem_unlock(d->pages);
    return i < d->entries;
}

int wr_page_numbered(const WrDoc *d, u16 no)
{
    WrPage p;

    return find_number(d, no, &p) ? (int)p.index : -1;
}

int wr_page_start(const WrDoc *d, u16 no, u32 *pos)
{
    const TxStore *t = d->tx->text;
    WrPage p;
    u32 start;

    if (!find_number(d, no, &p))
        return GE_RANGE;
    start = tx_para_pos(t, p.para);
    *pos = GUS_MIN(start + p.off, tx_para_end(t, start));
    return GE_OK;
}
