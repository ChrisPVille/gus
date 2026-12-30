/* clindex.c -- open calendars, and what is where in them. See cal_int.h.
 *
 * What the index needs of a record is taken in one walk along its first
 * columns. Dates of one month follow each other in a file that is in order:
 * the month read last is remembered. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define STEP 14                 /* records of a slice: 15 ms on the 68010 */
#define STEP_MS 15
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
    "instead", "title", "place", "uid", "note", "zone", "people",
    "organizer", "seq", "stamp"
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
            if (base == 0 || base > CL_SHORT_MAX - 40)
                month[0] = 0;           /* before 1900 or far away */
        }
        return d;
    }
    if (a > 3 || b > 9)
        return 0;
    d = (u16)(a * 10 + b);
    return (u16)(d == 0 || d > days ? 0 : base + d);
}

/* Minutes from "hh:mm", -1 if that is not there. */
static int minutes(const u8 *p)
{
    const u8 a = (u8)(p[0] - '0'), b = (u8)(p[1] - '0'),
        d = (u8)(p[3] - '0'), f = (u8)(p[4] - '0');
    const u16 h = (u16)(a * 10 + b);

    if (a > 2 || b > 9 || h > 23 || p[2] != ':' || d > 5 || f > 9)
        return -1;
    return (int)(h * 60 + d * 10 + f);
}

/* read_times() for the usual: the first two columns are start and end on the
 * same day, both with a time. 0: it is something else. */
static int quick_times(const u8 *p, u16 n, ClEvent *e)
{
    u16 day;
    int from, to;

    if (n < 34 || p[10] != ' ' || p[16] != '\t' || p[27] != ' ' ||
        p[33] != '\t' || memcmp(p, p + 17, 10) != 0)
        return 0;
    day = short_day(p);
    from = minutes(p + 11);
    to = minutes(p + 28);
    if (day == 0 || from < 0 || to < from)
        return 0;
    e->day = e->last = cl_long(day);
    e->from = (i16)from;
    e->to = (i16)to;
    return 1;
}

int cl_minutes(const ClCal *c, RecNo no, i16 *from, i16 *to)
{
    ClEvent e;
    const u8 *p;
    u16 n;
    MemH h;
    int a = -1, b = -1;

    p = rec_lock(c->set, no, &n, &h);
    if (c->map.plain && n >= 34 && p[10] == ' ' && p[16] == '\t' &&
        p[27] == ' ' && p[33] == '\t') {
        a = minutes(p + 11);
        b = minutes(p + 28);
    }
    mem_unlock(h);
    if (a < 0 || b < a) {
        if (!cl_times(c, no, &e))
            return 0;
        a = e.from;
        b = e.to;
    }
    *from = (i16)a;
    *to = (i16)b;
    return 1;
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
    if (c->map.plain && quick_times(rec, len, e)) {
        mem_unlock(h);
        return 1;
    }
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

/* gus_date_text(): many have the month of the one before. */
static void date_text(char *buf, i32 day)
{
    static char month[12];
    static i32 base = GUS_DAY_NONE;     /* the day before its first */
    const i32 n = day - base;

    if (n >= 1 && n <= 28) {
        memcpy(buf, month, 8);
        buf[8] = (char)('0' + (u16)n / 10U);
        buf[9] = (char)('0' + (u16)n % 10U);
        buf[10] = 0;
        return;
    }
    gus_date_text(buf, day);
    if (strlen(buf) != 10)
        return;
    memcpy(month, buf, 8);
    base = day - (buf[8] - '0') * 10 - (buf[9] - '0');
}

/* A start or end, 17 bytes; min -1: only the date. */
static void stamp(i32 day, int min, char *buf)
{
    const u16 h = (u16)min / 60U, m = (u16)min % 60U;

    if (min == 1440) {
        stamp(day + 1, 0, buf);
        return;
    }
    date_text(buf, day);
    if (min < 0)
        return;
    buf[10] = ' ';
    buf[11] = (char)('0' + h / 10U);
    buf[12] = (char)('0' + h % 10U);
    buf[13] = ':';
    buf[14] = (char)('0' + m / 10U);
    buf[15] = (char)('0' + m % 10U);
    buf[16] = 0;
}

int cl_put_times(RecDraft *r, const ClMap *m, const ClEvent *e)
{
    char buf[20];
    int rc;

    stamp(e->day, e->from, buf);
    rc = rec_draft_set(r, m->f[CF_START], buf);
    buf[0] = 0;
    if (e->last > e->day || (e->from >= 0 && e->to != e->from))
        stamp(e->last, e->from < 0 ? -1 : e->to, buf);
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

/* ================= the index ================= */

/* What the index needs of a plain event: no rule, nothing left out, no odd
 * times. Returns 0 if it is not one: then read_event() has to look. */
static int quick(const u8 *p, u16 n, ClKey *k)
{
    const u8 *const end = p + n;
    int timed;

    if (n < 24)
        return 0;
    k->first = short_day(p);
    timed = p[10] == ' ';
    if (k->first == 0 || (!timed && p[10] != '\t') || (timed && p[16] != '\t'))
        return 0;
    p += timed ? 17 : 11;
    if (*p == '\t') {
        k->last = k->first;
    } else {
        if (end - p < 20)
            return 0;
        k->last = short_day(p);
        if (k->last < k->first || p[10] != (timed ? ' ' : '\t'))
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
    k->flag = 0;
    if (*p != '\t') {
        for (n = 0; (u8)(*p - '0') <= 9; p++)   /* a tab or line end stops */
            n++;
        if (n == 0 || n > 4)
            return 0;                   /* not a usual one: CLX_FAR */
        k->flag = CLX_REMIND;
    }
    if (*p != '\t')
        return 0;
    /* private, series */
    if (*++p == '1')
        p++;
    return end - p > 2 && p[0] == '\t' && p[1] == '\t';
}

/* The key of a record (RecKeyFn), the quick way if it goes. */
static void make_key(void *ctx, RecNo no, void *key)
{
    const ClCal *c = (const ClCal *)ctx;
    ClKey *k = (ClKey *)key;
    char text[RULE_TEXT];
    ClEvent e;
    const u8 *p;
    u16 len;
    MemH h;
    int ok = 0;

    if (c->map.plain) {
        p = rec_lock(c->set, no, &len, &h);
        ok = quick(p, len, k);
        if (ok) {
            (void)rec_col(p, p + len, (int)c->map.f[CF_ZONE], &len);
            ok = len == 0;
        }
        mem_unlock(h);
    }
    if (ok)
        return;
    memset(k, 0, sizeof *k);
    k->first = CL_NEVER;
    if (read_event(c, no, &e, text))
        cl_key_event(k, &e, text);
    if (k->first != CL_NEVER && e.from >= 0 &&
        rec_get(c->set, no, c->map.f[CF_ZONE], NULL, 0) > 0) {
        /* Elsewhere it can be two days earlier or later. That it is always
         * looked at keeps the key right whatever zone the user is in. */
        k->flag |= CLX_ZONE;
        k->rule = 0;
        k->first = (u16)(k->first > 2 ? k->first - 2 : 0);
        k->last = (u16)(k->last < CL_SHORT_MAX - 2 ? k->last + 2 : k->last);
    }
}

void cl_key(const ClCal *c, RecNo no, ClKey *k)
{
    rec_keys_get(c->keys, no, k);
}

RecNo cl_next_part(const ClCal *c, RecNo no)
{
    const ClKey *k;
    u16 n;
    MemH h;

    no = no == REC_NONE ? (RecNo)0 : (RecNo)(no + 1);
    if (!c->ready)                      /* any may be one */
        return rec_next(c->set, no == 0 ? (RecNo)REC_NONE : (RecNo)(no - 1));
    while ((k = (const ClKey *)rec_keys_lock(c->keys, no, &n, &h)) != NULL) {
        for (; n > 0 && !(k->flag & CLX_PART); n--, k++)
            no++;
        mem_unlock(h);
        if (n > 0)
            return no;
    }
    return REC_NONE;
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
    RecNo top;

    if (c->again) {
        c->again = c->ready = 0;
        cl_map(&c->map, c->set);
    }
    if (c->ready)
        return 0;
    /* It takes work and not time: the clock costs as much as two records. */
    while (rec_keys_slice(c->keys, STEP)) {
        if (ms <= STEP_MS)
            return 1;
        ms = (u16)(ms - STEP_MS);
    }
    if (rec_look_on(c->set, 0, &top) == GE_OK && c->view == NULL && c->book != NULL)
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
    rec_prop(c->set, "holidays", mark, sizeof mark);
    c->holidays = (u8)(mark[0] == '1');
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
        break;
    case 'D':
        /* Its number is not known any more. It stays in the index until it is
         * used again: whoever finds it there sees that the record is gone. */
        *log = REC_NONE;
        break;
    case 'B':
    case 'C':
        c->ready = 0;                   /* some keys have to be made yet */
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

/* Fills in what follows from c->doc, which is open. */
static int begin(ClCal **out, ClCal *c)
{
    int rc;

    c->set = rec_of(c->doc);
    c->uses = 1;
    cl_map(&c->map, c->set);
    read_names(c);
    rc = rec_keys_new(&c->keys, c->set, "cal2", sizeof(ClKey), make_key, c);
    if (rc == GE_OK)
        rc = doc_listen(c->doc, listener, c);
    c->next = cl_cals;
    cl_cals = c;
    if (rc != GE_OK)
        cl_cal_release(c);
    else
        *out = c;
    return rc;
}

int cl_cal_new(ClCal **out, const DocType *type)
{
    ClCal *c = (ClCal *)mem_pcalloc(sizeof *c);
    int rc = c != NULL ? doc_open(&c->doc, type, NULL, DOC_CREATE |
                                  DOC_READONLY | DOC_NOJOURNAL, NULL)
        : GE_NOMEM;

    *out = NULL;
    if (rc != GE_OK) {
        mem_pfree(c);
        return rc;
    }
    return begin(out, c);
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
        rc = rec_doc_open(&c->doc, &cl_type, path,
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
    rc = begin(out, c);
    if (rc != GE_OK && ui)
        tui_error(os_path_base(path), rc);
    return rc;
}

void cl_cal_release(ClCal *c)
{
    ClCal **p;

    if (c == NULL || --c->uses > 0)
        return;
    for (p = &cl_cals; *p != NULL && *p != c; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = c->next;
    if (cl_cals == NULL)
        cl_zone_forget();
    doc_unlisten(c->doc, listener, c);
    rec_view_free(c->view);
    rec_keys_free(c->keys);
    if (c->book != NULL)
        rec_book_release(c->book);
    else if (c->drop)
        doc_discard(c->doc);
    else
        doc_close(c->doc);
    mem_pfree(c);
}
