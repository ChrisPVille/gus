/* wrpage.c -- page breaks (WR-6): the layout of a document as a job of the
 * print core, and the table of its pages, made in idle time.
 *
 * A COUNT AFTER CHANGES takes over what they did not touch. It begins with a
 * page that the old table has before them, and ends at the first page behind
 * them that begins where an old one did: the pages from there on only get other
 * numbers. That holds where a page that begins with a paragraph is the same
 * whatever is before it: see clean_at() and settled(). A text with sections,
 * contents, pictures, footnotes, references, fields or formulas is counted from
 * its start. A count that is broken off by a change leaves its pages to the next
 * one, if there is no table yet.
 */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define FIRST_PAGES 32          /* entries the table starts with */
#define MAX_PAGES (MEM_BLOCK_MAX / sizeof(WrPage))
/* Units of layout in one idle slice. Most cost 5,000 to 30,000 cycles on the
 * 68010, and a slice may take 160,000. */
#define SLICE_LINES 3
#define WAIT_LINES 60
#define TRIES 4                 /* pages looked at for the one to begin with */
#define KEPT 16                 /* paragraphs kept together that are followed */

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
    u8 objects;                 /* the text may have some */
    u16 begin;                  /* pages in front of the one it began with, */
    u32 first;                  /* the paragraph that one begins with, */
    u16 more;                   /* and what its number is more than the job
                                 * thinks */
    u8 started;                 /* map_start() was called */
    u16 old;                    /* next page of the old table to compare with */
    u8 joined;                  /* the table is complete: the rest was old */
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

/* ================= what an old table is good for ================= */

static const GssPrint *print_at(const WrDoc *d, u32 pos, u16 *attr)
{
    *attr = tx_para_attr(d->tx->text, pos);
    return gss_print(d->sheet, tx_style_name(d->tx, *attr & TXP_STYLE));
}

/* 1 if the pages from one on that begins with this place follow from the text
 * behind it alone: no list counts on, no table gets its header rows again, and
 * nothing in front of it was to stay on one page with it. */
static int clean_at(const WrDoc *d, u32 start, u32 off)
{
    u16 attr;
    const GssPrint *s = print_at(d, start, &attr);

    if (s->row || s->marker != GSS_M_NONE)
        return 0;
    if (off == 0) {
        if (start == 0)
            return 1;
        s = print_at(d, start - 1, &attr);
        if (s->row && s->header_row)
            return 0;
    }
    return !s->keep_next && !(attr & TXP_KEEP);
}

/* 1 if the changes, from `from` on, cannot bring what begins at start to the
 * page before: the lines that stay together there end before them. */
static int settled(const WrDoc *d, u32 start, u32 from)
{
    const GssPrint *s;
    u32 end;
    u16 attr;
    int i;

    for (i = 0; i < KEPT; i++) {
        end = tx_para_end(d->tx->text, start);
        if (end >= from)
            return 0;
        s = print_at(d, start, &attr);
        if (s->row)
            return 0;
        if (!s->keep_next && !(attr & TXP_KEEP))
            return 1;
        start = end + 1;
    }
    return 0;
}

/* The last page of tab before the changes that a count can begin with; 0: the
 * first one. */
static u16 last_good(const WrDoc *d, const WrPage *tab, u16 n)
{
    const TxStore *t = d->tx->text;
    const u32 para = tx_para_index(t, GUS_MIN(d->known.from, tx_len(t)));
    u32 start;
    u16 i, tries = 0;

    for (i = n; i > 1 && tries < TRIES; ) {
        i--;
        if (tab[i].para >= para || tab[i].off != 0)
            continue;
        tries++;
        start = tx_para_pos(t, tab[i].para);
        if (clean_at(d, start, 0) && settled(d, start, d->known.from))
            return i;
    }
    return 0;
}

/* Looks at the styles for objects, and for some that are not printed. */
static void look_at_styles(WrMap *m)
{
    const TxDoc *tx = m->d->tx;
    const int n = tx_style_count(tx);
    int id;

    for (id = TXS_USER; id < n; id++) {
        if (wr_object(tx, (u16)id) != WO_NONE || wr_toc_level(tx, (u16)id) > 0)
            m->objects = 1;
        if (wr_lay_skipped(tx, (u16)id))
            m->skips = 1;
    }
}

static void nothing_changed(WrKnown *k, u32 of)
{
    k->of = of;
    k->from = 0xFFFFFFFFUL;
    k->to = 0;
}

static void forget(WrKnown *k)
{
    mem_free(k->part);
    k->part = 0;
    k->parts = 0;
    k->plain = 0;
}

/* 0 if no part of the operation can be one that sets a property. To go through
 * it for that is dear; but the bytes of such a part are also in the places of
 * text, so what follows has to fit: the name and the value, with lengths. */
static int may_set(const u8 *op, u16 n)
{
    u16 i, at;

    if (memchr(op, TXO_PROP, n) == NULL && memchr(op, TXO_PROP_F, n) == NULL)
        return 0;
    for (i = 0; i + 2 < n; i++)
        if (op[i] == TXO_PROP || op[i] == TXO_PROP_F) {
            if (op[i + 1] >= 0x80)
                return 1;
            at = (u16)(i + 2 + op[i + 1]);      /* length of the value */
            if (at < n && (op[at] >= 0x80 || at + op[at] < n))
                return 1;
        }
    return 0;
}

void wr_pages_op(WrDoc *d, const u8 *op, u16 n, const WrSpan *s)
{
    WrKnown *k = &d->known;
    const u32 old = s->b - (u32)s->delta;

    if (!k->plain)
        return;
    /* A property can be about all pages. */
    if (k->of != d->changes - 1 || (may_set(op, n) &&
                                    (tx_op_kinds(op, n) & (1U << TXO_PROP)))) {
        k->plain = 0;
        return;
    }
    k->of = d->changes;
    if (!s->any)
        return;
    if (k->from > k->to) {
        k->from = s->a;
        k->to = s->b;
        return;
    }
    k->from = GUS_MIN(k->from, s->a);
    k->to = k->to > old ? k->to + (u32)s->delta : s->b;
}

/* A page of the job starts at off of the paragraph that starts at start. 1 if
 * an old page began there, and all that follows is as it was. */
static int joins(WrMap *m, u32 para, u32 off)
{
    WrDoc *d = m->d;
    const WrKnown *k = &d->known;
    const WrPage *tab;
    const u32 more = tx_para_count(d->tx->text) - k->paras;
    u32 start;
    int same;

    if (!k->plain || m->objects || d->pages == 0)
        return 0;
    start = tx_para_pos(d->tx->text, para);
    if (start <= k->to)
        return 0;
    para -= more;
    tab = (const WrPage *)mem_lock(d->pages);
    while (m->old < d->entries && (tab[m->old].para < para ||
           (tab[m->old].para == para && tab[m->old].off < off)))
        m->old++;
    same = m->old < d->entries && tab[m->old].para == para &&
        tab[m->old].off == off;
    mem_unlock(d->pages);
    return same && clean_at(d, start, off) && wr_lay_plain(&m->l);
}

/* Takes over the old pages behind the last one noted, which is old page
 * m->old. */
static int take_rest(WrMap *m)
{
    const WrDoc *d = m->d;
    const u16 n = (u16)(d->entries - m->old - 1);
    const u32 more = tx_para_count(d->tx->text) - d->known.paras;
    WrPage *to;
    const WrPage *from;
    u16 i, pages;

    if ((u32)m->n + n > MAX_PAGES ||
        (m->n + n > m->cap &&
         mem_resize(m->tab, (u16)((m->n + n) * sizeof(WrPage))) != GE_OK))
        return 0;
    m->cap = GUS_MAX(m->cap, (u16)(m->n + n));
    to = (WrPage *)mem_lock(m->tab) + m->n;
    from = (const WrPage *)mem_lock(d->pages) + m->old;
    pages = (u16)(to[-1].index - from->index);
    for (i = 0; i < n; i++) {
        to[i] = *++from;
        to[i].para += more;
        to[i].no = (u16)(to[i].no + pages);
        to[i].index = (u16)(to[i].index + pages);
    }
    mem_unlock(d->pages);
    mem_unlock(m->tab);
    m->n = (u16)(m->n + n);
    m->seen = (u16)(d->npages + pages - m->begin);
    return 1;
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
    para = m->first + text_para(m, para);
    p = (WrPage *)mem_lock(m->tab) + m->n;
    p->para = para;
    p->off = off;
    p->no = (u16)(page + m->more);
    p->index = (u16)(m->begin + m->seen - 1);
    mem_unlock(m->tab);
    m->n++;
    m->joined = (u8)(joins(m, para, off) && take_rest(m));
    return m->joined;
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

/* The pages of an old table that a new one begins with, and where the job has
 * to. */
static int take_first(WrMap *m)
{
    WrDoc *d = m->d;
    WrKnown *k = &d->known;
    const MemH h = k->part != 0 ? k->part : d->pages;
    const WrPage *old;
    u16 n;

    if (!k->plain || m->objects || h == 0)
        return GE_OK;
    old = (const WrPage *)mem_lock(h);
    n = last_good(d, old, k->part != 0 ? k->parts : d->entries);
    if (n >= m->cap) {
        m->cap = (u16)GUS_MIN((u32)n * 2, MAX_PAGES);
        if (mem_resize(m->tab, (u16)(m->cap * sizeof *old)) != GE_OK) {
            mem_unlock(h);
            return GE_NOMEM;
        }
    }
    memcpy(mem_lock(m->tab), old, (u16)(n * sizeof *old));
    mem_unlock(m->tab);
    if (n > 0) {
        m->n = m->old = n;
        m->begin = old[n].index;
        m->first = old[n].para;
        m->more = (u16)(old[n].no - (u16)m->l.page.first_page);
        gss_source_from(m->l.g, tx_para_pos(d->tx->text, m->first));
    }
    mem_unlock(h);
    return GE_OK;
}

/* A count begins in two slices, each of which takes as long as some of layout.
 * This one takes all the memory, or the preview could have it before. */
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
    m->tab = mem_alloc(FIRST_PAGES * sizeof(WrPage));
    rc = m->tab != 0 ? wr_layout_begin(&m->l, d->tx, d->sheet, NULL)
                     : GE_NOMEM;
    if (rc != GE_OK)
        return rc;
    wr_layout_path(&m->l, d->doc != NULL ? doc_path(d->doc)
                                         : d->source);  /* wr_generate() */
    return pr_map_begin(&m->l.job, &m->l.src, &m->l.page, on_line, m);
}

/* This one looks for the page to begin with. */
static int map_start(WrMap *m)
{
    WrDoc *d = m->d;
    WrKnown *k = &d->known;
    int rc;

    m->started = 1;
    look_at_styles(m);
    if (k->of != d->changes)
        k->plain = 0;
    rc = take_first(m);
    if (rc == GE_OK && d->pages == 0) {
        /* Whatever it gets done is of use, if it is broken off. */
        forget(k);
        k->plain = (u8)!m->objects;
        nothing_changed(k, d->changes);
    }
    return rc;
}

/* The text has changed: the count ends here. */
static void map_drop(WrDoc *d)
{
    WrMap *m = d->map;
    WrKnown *k = &d->known;

    if (d->pages == 0 && k->plain && m->started) {
        if (wr_lay_plain(&m->l) && m->n > 1) {
            k->part = m->tab;
            k->parts = m->n;
            m->tab = 0;
        } else {
            k->plain = 0;
        }
    }
    map_free(d);
}

/* The table is complete and becomes that of the document. */
static void map_done(WrDoc *d)
{
    WrMap *m = d->map;
    WrKnown *k = &d->known;

    mem_free(d->pages);
    d->pages = m->tab;
    d->entries = m->n;
    d->npages = (u16)(m->begin + (m->joined ? m->seen
                                            : pr_job_pages(m->l.job)));
    d->first_page = m->l.page.first_page;
    d->pages_of = m->of;
    d->count_field = (u8)wr_lay_numbers(&m->l);
    d->refs = (u8)wr_lay_refs(&m->l);
    forget(k);
    k->plain = (u8)(!m->objects && wr_lay_plain(&m->l));
    k->paras = tx_para_count(d->tx->text);
    nothing_changed(k, m->of);
    m->tab = 0;
    map_free(d);
    wr_status_due(d);
}

/* Goes on for some lines: GE_BUSY, GE_OK when the table is complete, or an
 * error, after which it waits for the next change of the document. */
static int map_step(WrDoc *d, u16 lines)
{
    WrMap *m;
    int rc;

    if (d->map != NULL && d->map->of != d->changes)
        map_drop(d);
    if (d->map == NULL) {
        if (d->pages != 0 && d->known.plain && d->known.of == d->changes &&
            d->known.from > d->known.to) {
            d->pages_of = d->changes;   /* only comments have changed */
            return GE_OK;
        }
        rc = map_begin(d);
        if (rc == GE_OK)
            return GE_BUSY;     /* that was a slice */
    } else if (!d->map->started) {
        rc = map_start(d->map);
        if (rc == GE_OK)
            return GE_BUSY;
    } else {
        rc = pr_job_step(d->map->l.job, lines);
    }
    m = d->map;
    if (m != NULL && m->begin > 0 && !wr_lay_plain(&m->l)) {
        d->known.plain = 0;     /* the pages before are needed, too */
        map_free(d);
        return GE_BUSY;
    }
    if (m != NULL && m->joined)
        rc = GE_OK;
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
    forget(&d->known);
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
