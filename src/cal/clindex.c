/* clindex.c -- open calendars, and what is where in them. See cal_int.h.
 *
 * What the index needs of a record is taken in one walk along its first
 * columns. Dates of one month follow each other in a file that is in order:
 * the month read last is remembered. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define SINCE 25567L            /* 1900-01-01 before 1970 */
#define SHORT_MAX 65534U
#define COUNTED 60              /* dates counted to find the last one */
#define STEP 14                 /* records of a slice: 15 ms on the 68010, */
#define SHORT_MS 20             /* and one longer than this looks at the
                                 * clock, which costs as much as two */
#define RULE_TEXT 200

ClCal *cl_cals;

static int create(void **m)
{
    return rec_type_create(m, tui_str(STR_CL_SCHEMA));
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CL_SCHEMA));
}

const DocType cl_type = { "cal", "grf", create, load, REC_TYPE_REST };

static const char *const names[CF_COUNT] = {
    "start", "end", "repeat", "skip", "remind", "private", "series",
    "instead", "title", "place", "uid", "note"
};

void cl_map(ClMap *m, const RecSet *s)
{
    int i;

    memset(m, CF_COUNT, sizeof *m);
    m->last = 0;
    m->plain = 1;
    /* A file always has them all: opening it adds what is missing. */
    for (i = 0; i < CF_COUNT; i++) {
        m->f[i] = (u8)rec_field(s, names[i]);
        m->at[m->f[i]] = (u8)i;
        if (i < CL_INDEXED && m->f[i] > m->last)
            m->last = m->f[i];
        if (i < CL_INDEXED && m->f[i] != i)
            m->plain = 0;
    }
}

u16 cl_short(i32 day)
{
    day += SINCE;
    return (u16)(day < 0 ? 0 : day > (i32)SHORT_MAX ? SHORT_MAX : (u16)day);
}

/* ================= reading ================= */

static int two(const u8 *p)
{
    u8 a = (u8)(p[0] - '0'), b = (u8)(p[1] - '0');

    return a > 9 || b > 9 ? -1 : a * 10 + b;
}

/* The date at p, 10 bytes; 0 if there is none. */
static int read_day(const u8 *p, i32 *day)
{
    static char month[8];               /* "2026-12-" */
    static i32 base;                    /* the day before its first */
    static u8 days;
    char buf[12];
    i32 first;
    int d;

    if (memcmp(p, month, 8) != 0) {
        memcpy(buf, p, 8);
        memcpy(buf + 8, "01", 3);
        if (gus_date_read(buf, &first) != 10)
            return 0;
        memcpy(month, p, 8);
        base = first - 1;
        days = (u8)(gus_date_add_months(first, 1) - first);
    }
    d = two(p + 8);
    *day = base + d;
    return d > 0 && d <= (int)days;
}

/* A stamp of n bytes: *min is -1 without a time. */
static int read_stamp(const u8 *p, u16 n, i32 *day, i16 *min)
{
    int h, m;

    *min = CL_ALLDAY;
    if ((n != 10 && n != 16) || !read_day(p, day))
        return 0;
    if (n == 10)
        return 1;
    h = two(p + 11);
    m = two(p + 14);
    *min = (i16)(h * 60 + m);
    return h >= 0 && h < 24 && m >= 0 && m < 60;
}

/* Days and minutes from the texts of start and end. An end that makes no
 * sense is that of an event without a length; one at midnight belongs to the
 * day before. */
static int read_times(const u8 *s, u16 ns, const u8 *t, u16 nt, ClEvent *e)
{
    if (!read_stamp(s, ns, &e->day, &e->from))
        return 0;
    if (nt == 0 || !read_stamp(t, nt, &e->last, &e->to)) {
        e->last = e->day;
        e->to = e->from;
    }
    if (e->from < 0) {
        e->to = 1440;
        e->last = GUS_MAX(e->last, e->day);
        return 1;
    }
    if (e->to < 0)
        e->to = 1440;
    if (e->last < e->day || (e->last == e->day && e->to < e->from)) {
        e->last = e->day;
        e->to = e->from;
    }
    if (e->to == 0 && e->last > e->day) {
        e->last--;
        e->to = 1440;
    }
    return 1;
}

/* A whole number of n bytes. */
static int number(const u8 *p, u16 n, i32 *v)
{
    char buf[14];

    if (n == 0 || n >= sizeof buf)
        return 0;
    memcpy(buf, p, n);
    buf[n] = 0;
    return gus_atoi(buf, v) == (int)n;
}

/* Reads an event; rule, if not NULL, gets the text of its rule. */
static int read_event(const ClCal *c, RecNo no, ClEvent *e, char *rule)
{
    const u8 *val[CL_INDEXED], *p, *q, *end;
    u16 n[CL_INDEXED], len;
    int col, k, ok;
    MemH h;
    i32 v;

    memset(n, 0, sizeof n);
    p = rec_lock(c->set, no, &len, &h);
    end = p + len;
    for (col = 0; col <= c->map.last && p < end; col++, p++) {
        for (q = p; p < end && *p != '\t'; p++)
            ;
        k = c->map.at[col];
        if (k < CL_INDEXED) {
            val[k] = q;
            n[k] = (u16)(p - q);
        }
    }
    ok = n[CF_START] != 0 &&
        read_times(val[CF_START], n[CF_START], val[CF_END], n[CF_END], e);
    e->rule = n[CF_REPEAT] != 0;
    e->skips = n[CF_SKIP] != 0;
    e->secret = n[CF_PRIVATE] != 0;
    e->remind = CL_SILENT;
    e->series = 0;
    if (n[CF_REMIND] != 0 && !number(val[CF_REMIND], n[CF_REMIND],
                                     &e->remind))
        e->remind = CL_SILENT;
    if (number(val[CF_SERIES], n[CF_SERIES], &v) && v > 0)
        e->series = (u32)v;
    if (rule != NULL) {
        k = (int)GUS_MIN(n[CF_REPEAT], RULE_TEXT - 1);
        if (k > 0)
            memcpy(rule, val[CF_REPEAT], (u16)k);
        rule[k] = 0;
    }
    mem_unlock(h);
    return ok;
}

int cl_event(const ClCal *c, RecNo no, ClEvent *e)
{
    return rec_id(c->set, no) != 0 && read_event(c, no, e, NULL);
}

int cl_times(const ClCal *c, RecNo no, ClEvent *e)
{
    const u8 *rec, *s, *t;
    u16 len, ns, nt;
    MemH h;
    int ok;

    if (rec_id(c->set, no) == 0)
        return 0;
    rec = rec_lock(c->set, no, &len, &h);
    s = rec_col(rec, rec + len, (int)c->map.f[CF_START], &ns);
    t = rec_col(rec, rec + len, (int)c->map.f[CF_END], &nt);
    ok = read_times(s, ns, t, nt, e);
    mem_unlock(h);
    return ok;
}

int cl_read_times(const char *start, const char *end, ClEvent *e)
{
    return read_times((const u8 *)start, (u16)strlen(start),
                      (const u8 *)end, (u16)strlen(end), e);
}

static void stamp(i32 day, int min, char *buf, u16 size)
{
    char d[12];

    if (min == 1440) {
        day++;
        min = 0;
    }
    gus_date_text(d, day);
    if (min < 0)
        gus_strlcpy(buf, d, size);
    else
        gus_fmt(buf, size, "%s %02d:%02d", d, min / 60, min % 60);
}

int cl_put_times(RecDraft *r, const ClMap *m, const ClEvent *e)
{
    char buf[20];
    int rc;

    stamp(e->day, e->from, buf, sizeof buf);
    rc = rec_draft_set(r, m->f[CF_START], buf);
    buf[0] = 0;
    if (e->last > e->day || (e->from >= 0 && e->to != e->from))
        stamp(e->last, e->from < 0 ? -1 : e->to, buf, sizeof buf);
    return rc == GE_OK ? rec_draft_set(r, m->f[CF_END], buf) : rc;
}

int cl_rule(const ClCal *c, RecNo no, GusRep *r)
{
    char text[RULE_TEXT];
    ClEvent e;

    r->freq = GUS_REP_NONE;
    return rec_id(c->set, no) != 0 && read_event(c, no, &e, text) &&
        e.rule && gus_rep_parse(text, r) == GE_OK;
}

u16 cl_get(const ClCal *c, RecNo no, int f, char *buf, u16 size)
{
    u16 n = rec_get(c->set, no, (int)c->map.f[f], buf, size);

    for (; *buf; buf++)
        if (*buf == '\n' || *buf == '\t')
            *buf = ' ';
    return n;
}

void cl_skips(const ClCal *c, RecNo no, i32 first, int n, u8 *mask)
{
    const u8 *p, *end;
    u16 len, k;
    MemH h;
    i32 day;

    memset(mask, 0, (u16)((n + 7) / 8));
    p = rec_lock(c->set, no, &len, &h);
    p = rec_col(p, p + len, (int)c->map.f[CF_SKIP], &k);
    for (end = p + k; end - p >= 10; p++) {
        if (read_day(p, &day) && day >= first && day - first < n)
            mask[(int)(day - first) >> 3] |=
                (u8)(1 << ((int)(day - first) & 7));
        while (p < end && *p != ',')
            p++;
    }
    mem_unlock(h);
}

int cl_nearest(const ClCal *c, RecNo no, i32 from, i32 *day)
{
    GusRepIt it;
    ClEvent e;
    GusRep r;
    i32 d;
    u8 left_out;
    int rc, found = 0, last;

    if (!cl_event(c, no, &e))
        return 0;
    *day = e.day;
    if (!e.rule || !cl_rule(c, no, &r))
        return 1;
    /* At first only those from `from` on, then all for the last. */
    for (last = 0; last < 2; last++) {
        gus_rep_begin(&it, &r, e.day, last ? e.day
                      : from - (e.last - e.day));
        while ((rc = gus_rep_next(&it, &d)) != 0) {
            if (rc < 0)
                continue;
            if (last && d >= from)
                break;
            left_out = 0;
            if (e.skips)
                cl_skips(c, no, d, 1, &left_out);
            if (left_out)
                continue;
            *day = d;
            found = 1;
            if (!last)
                return 1;
        }
    }
    return found;
}

/* ================= the list of rules ================= */

void cl_rule_at(const ClCal *c, u16 i, ClRule *r)
{
    const MemH h = c->rule[i / CL_RULES];

    *r = ((const ClRule *)mem_lock(h))[i % CL_RULES];
    mem_unlock(h);
}

static void rule_put(ClCal *c, u16 i, const ClRule *r)
{
    const MemH h = c->rule[i / CL_RULES];

    ((ClRule *)mem_lock(h))[i % CL_RULES] = *r;
    mem_unlock(h);
}

/* Adds a rule. 0: there is no room. */
static int rule_add(ClCal *c, const ClRule *r)
{
    MemH *h;

    if (c->nrules >= CL_RULES * CL_RBLOCKS)
        return 0;
    h = &c->rule[c->nrules / CL_RULES];
    if (*h == 0)
        *h = mem_alloc((u16)(CL_RULES * sizeof(ClRule)));
    if (*h == 0)
        return 0;
    rule_put(c, c->nrules++, r);
    return 1;
}

static void rule_drop(ClCal *c, RecNo no)
{
    ClRule r;
    u16 i;

    for (i = 0; i < c->nrules; i++) {
        cl_rule_at(c, i, &r);
        if (r.no != no)
            continue;
        if (i != --c->nrules) {
            cl_rule_at(c, c->nrules, &r);
            rule_put(c, i, &r);
        }
        return;
    }
}

/* A rule with a count gets the last date instead, if it is soon found. */
static void count_out(GusRep *r, i32 start)
{
    GusRepIt it;
    i32 d, last = start;
    int i, rc = 1;

    if (r->count == 0 || r->count > COUNTED)
        return;
    gus_rep_begin(&it, r, start, start);
    for (i = 0; i < 2 * COUNTED && rc != 0; i++) {
        rc = gus_rep_next(&it, &d);
        if (rc > 0)
            last = d;
    }
    if (rc == 0) {
        r->count = 0;
        r->until = last;
    }
}

/* ================= the index ================= */

static ClPage *page_of(ClCal *c, RecNo no)
{
    MemH *h = &c->page[no >> CL_PAGE_BITS];
    ClPage *p;
    u16 i;

    if (*h == 0) {
        *h = mem_alloc(sizeof(ClPage));
        if (*h == 0)
            return NULL;
        p = (ClPage *)mem_lock(*h);
        memset(p, 0, sizeof *p);
        for (i = 0; i < CL_PAGE; i++)
            p->first[i] = SHORT_MAX;
        return p;
    }
    return (ClPage *)mem_lock(*h);
}

u8 cl_flags(const ClCal *c, RecNo no)
{
    MemH h = c->page[no >> CL_PAGE_BITS];
    u8 f;

    if (h == 0)
        return 0;
    f = ((const ClPage *)mem_lock(h))->flag[no & (CL_PAGE - 1)];
    mem_unlock(h);
    return f;
}

/* The date at p as cl_short(); 0 if it is not valid. Most have the month of
 * the one before. */
static u16 short_day(const u8 *p)
{
    static u8 month[8];
    static u16 base, days;              /* the day before its first */
    u8 a = (u8)(p[8] - '0'), b = (u8)(p[9] - '0');
    u16 d;
    i32 day;

    if (p[6] != month[6] || p[5] != month[5] || p[3] != month[3] ||
        p[2] != month[2] || p[1] != month[1] || p[0] != month[0] ||
        p[4] != '-' || p[7] != '-') {
        d = 0;
        if (read_day(p, &day)) {
            d = cl_short(day);
            day = gus_date_month(day);
            base = cl_short(day - 1);
            days = (u16)(cl_short(gus_date_add_months(day, 1) - 1) - base);
            memcpy(month, p, 8);
            if (base == 0 || base > SHORT_MAX - 40)
                month[0] = 0;           /* before 1900 or far away */
        }
        return d;
    }
    if (a > 3 || b > 9)
        return 0;
    d = (u16)(a * 10 + b);
    return (u16)(d == 0 || d > days ? 0 : base + d);
}

/* What the index needs of a plain event: no rule, nothing left out, no odd
 * times. Returns 0 if it is not one: then read_event() has to look. */
static int quick(const u8 *p, u16 n, u16 *first, u16 *last, u8 *flag)
{
    const u8 *const end = p + n;
    int timed;

    if (n < 24)
        return 0;
    *first = short_day(p);
    timed = p[10] == ' ';
    if (*first == 0 || (!timed && p[10] != '\t') || (timed && p[16] != '\t'))
        return 0;
    p += timed ? 17 : 11;
    if (*p == '\t') {
        *last = *first;
    } else {
        if (end - p < 20)
            return 0;
        *last = short_day(p);
        if (*last < *first || p[10] != (timed ? ' ' : '\t'))
            return 0;
        /* Midnight belongs to the day before. */
        if (timed && p[11] == '0' && p[12] == '0')
            return 0;
        p += timed ? 16 : 10;
        if (*p != '\t')
            return 0;
    }
    /* repeat, skip, remind */
    if (end - p < 6 || p[1] != '\t' || p[2] != '\t')
        return 0;
    p += 3;
    *flag = 0;
    if (*p != '\t') {
        if (*p == '-')
            p++;
        for (n = 0; (u8)(*p - '0') <= 9; p++)   /* a tab or line end stops */
            n++;
        if (n == 0 || n > 6)
            return 0;
        *flag = CLX_REMIND;
    }
    if (*p != '\t')
        return 0;
    /* private, series */
    if (*++p == '1')
        p++;
    return end - p > 2 && p[0] == '\t' && p[1] == '\t';
}

/* Enters a record that was not in the index yet, the quick way if it goes. */
static int quick_put(ClCal *c, RecNo no)
{
    const u16 i = no & (CL_PAGE - 1);
    u16 len, first, last;
    const u8 *p;
    ClPage *page;
    u8 flag;
    MemH h;
    int ok;

    if (!c->map.plain || rec_id(c->set, no) == 0)
        return 0;
    p = rec_lock(c->set, no, &len, &h);
    ok = quick(p, len, &first, &last, &flag);
    mem_unlock(h);
    if (!ok || (page = page_of(c, no)) == NULL)
        return 0;
    page->first[i] = first;
    page->last[i] = last;
    page->flag[i] = flag;
    mem_unlock(c->page[no >> CL_PAGE_BITS]);
    return 1;
}

/* Reads record no, or forgets it if there is none. */
static void index_put(ClCal *c, RecNo no)
{
    char text[RULE_TEXT];
    u16 i = no & (CL_PAGE - 1), first = SHORT_MAX, last = 0;
    u8 flag = 0, old = cl_flags(c, no);
    ClEvent e;
    ClRule r;
    ClPage *p;

    if (old & CLX_RULE)
        rule_drop(c, no);
    if (rec_id(c->set, no) != 0 && read_event(c, no, &e, text)) {
        first = cl_short(e.day);
        last = cl_short(e.last);
        if (e.remind != CL_SILENT)
            flag |= CLX_REMIND;
        if (e.series != 0)
            flag |= CLX_PART;
        if (e.rule && gus_rep_parse(text, &r.rep) == GE_OK) {
            r.no = no;
            r.span = (u16)GUS_MIN(e.last - e.day, 65535L);
            r.start = e.day;
            r.from = e.from;
            r.to = e.to;
            r.skips = e.skips;
            count_out(&r.rep, e.day);
            flag |= (u8)(rule_add(c, &r) ? CLX_RULE : CLX_LOOSE);
            c->loose = (u16)(c->loose + (flag & CLX_LOOSE ? 1 : 0));
            last = r.rep.until == GUS_DAY_NONE ? SHORT_MAX
                : cl_short(r.rep.until + r.span);
        }
    }
    p = page_of(c, no);
    if (p == NULL) {
        c->lost = 1;
        return;
    }
    p->first[i] = first;
    p->last[i] = last;
    p->flag[i] = flag;
    mem_unlock(c->page[no >> CL_PAGE_BITS]);
}

int cl_all(ClCal *c)
{
    RecNo top;
    int rc;

    while ((rc = rec_look_on(c->set, REC_MAX, &top)) == GE_BUSY)
        ;
    return rc;
}

int cl_index_slice(ClCal *c, u16 ms)
{
    u32 from;
    u16 n = 0;
    RecNo top;
    int rc;

    if (c->again) {
        c->again = c->ready = 0;
        c->at = c->nrules = c->loose = 0;
        cl_map(&c->map, c->set);
    }
    if (c->ready)
        return 0;
    /* Of a long file only the first records are known yet (recload.c). */
    from = ms > SHORT_MS ? os_ticks() : 0;
    rc = rec_look_on(c->set, 0, &top);
    while (c->at < top || rc == GE_BUSY) {
        if (c->at < top) {
            /* When all is read again the old rules are gone already. */
            if (!quick_put(c, c->at))
                index_put(c, c->at);
            c->at++;
        } else {
            rc = rec_look_on(c->set, STEP, &top);
        }
        if (++n > STEP) {               /* these and the lines they are in */
            n = 0;
            if (ms <= SHORT_MS || os_ticks() - from >= ms)
                return 1;
        }
    }
    if (rc == GE_OK && c->view == NULL && c->book != NULL)
        (void)rec_view_new(&c->view, c->set, NULL);     /* or without it */
    if (c->view != NULL && rec_view_busy(c->view) &&
        rec_view_slice(c->view, ms))
        return 1;
    c->ready = 1;
    return 0;
}

/* ================= calendars ================= */

/* Name and mark, as the file has them or else made of its name. */
static void read_names(ClCal *c)
{
    const char *base = doc_path(c->doc);
    char mark[8];
    u16 n;

    base = base != NULL ? os_path_base(base) : "";
    rec_prop(c->set, "title", c->title, sizeof c->title);
    if (c->title[0] == 0) {
        for (n = 0; base[n] && base[n] != '.' && n < sizeof c->title - 1; n++)
            c->title[n] = base[n];
        c->title[n] = 0;
    }
    rec_prop(c->set, "mark", mark, sizeof mark);
    c->mark[0] = (char)(mark[0] ? mark[0]
                        : gus_stricmp(base, tui_str(STR_CL_FILE)) == 0 ? '*'
                        : gus_tolower((u8)c->title[0]));
    c->mark[1] = 0;
}

static void listener(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    ClCal *c = (ClCal *)ctx;
    RecNo no, *log = &c->log[++c->changes % CL_LOG];
    u32 id;

    (void)d;
    (void)origin;
    *log = CL_LOG_ALL;
    switch (rec_op_kind(op, n, &id)) {
    case 'A':
    case 'S':
        no = rec_find(c->set, id);
        if (no != REC_NONE && c->ready)
            *log = no;
        if (no != REC_NONE && no < c->at)
            index_put(c, no);
        else if (no != REC_NONE && c->ready) {
            index_put(c, no);
            c->at = (u16)(no + 1);
        }
        break;
    case 'D':
        /* Its number is not known any more. It stays in the index until it is
         * used again: whoever finds it there sees that the record is gone. */
        *log = REC_NONE;
        break;
    case 'P':
        read_names(c);
        break;
    default:
        c->again = 1;
        break;
    }
}

static ClCal *find_cal(const char *path)
{
    char abs[GUS_PATH_MAX];
    ClCal *c;
    const char *p;

    if (os_path_abs(abs, sizeof abs, path) != GE_OK)
        return NULL;
    for (c = cl_cals; c != NULL; c = c->next) {
        p = doc_path(c->doc);
        if (p != NULL &&
            (os_names_83() ? gus_stricmp(p, abs) : strcmp(p, abs)) == 0)
            return c;
    }
    return NULL;
}

int cl_cal_open(ClCal **out, const char *path, int ui, int write)
{
    ClCal *c = find_cal(path);
    DocOpenInfo info;
    int rc = GE_OK;

    *out = c;
    if (c != NULL) {
        c->uses++;
        return GE_OK;
    }
    c = (ClCal *)mem_pcalloc(sizeof *c);
    if (c == NULL) {
        if (ui)
            tui_error(os_path_base(path), GE_NOMEM);
        return GE_NOMEM;
    }
    if (ui) {
        rc = rec_book_open(&c->book, &cl_type, path, 1);
        if (rc == GE_OK)
            c->doc = c->book->doc;
    } else {
        rc = doc_open(&c->doc, &cl_type, path,
                      write ? DOC_CREATE : DOC_READONLY, &info);
        if (rc == GE_OK && write && info.read_only) {
            doc_close(c->doc);
            rc = GE_LOCKED;
        }
    }
    if (rc != GE_OK) {
        mem_pfree(c);
        return rc;
    }
    c->set = rec_of(c->doc);
    c->uses = 1;
    cl_map(&c->map, c->set);
    read_names(c);
    rc = doc_listen(c->doc, listener, c);
    c->next = cl_cals;
    cl_cals = c;
    if (rc != GE_OK) {
        cl_cal_release(c);
        if (ui)
            tui_error(os_path_base(path), rc);
        return rc;
    }
    *out = c;
    return GE_OK;
}

void cl_cal_release(ClCal *c)
{
    ClCal **p;
    int i;

    if (c == NULL || --c->uses > 0)
        return;
    for (p = &cl_cals; *p != NULL && *p != c; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = c->next;
    doc_unlisten(c->doc, listener, c);
    rec_view_free(c->view);
    for (i = 0; i < (int)CL_PAGES; i++)
        mem_free(c->page[i]);
    for (i = 0; i < CL_RBLOCKS; i++)
        mem_free(c->rule[i]);
    if (c->book != NULL)
        rec_book_release(c->book);
    else if (c->drop)
        doc_discard(c->doc);
    else
        doc_close(c->doc);
    mem_pfree(c);
}
