/* pldone.c -- a task is done, or to be done again; repeating tasks; the time
 * spent on a task (PL-13). */
#include "pl_int.h"
#include "gusres.h"
#include <string.h>

/* What a run of operations on tasks needs. */
typedef struct Work {
    Doc *d;
    const PlMap *m;
    int flags;                  /* of the next operation */
    int rc;                     /* the first error */
} Work;

static void set(Work *w, u32 id, int f, const char *text)
{
    if (w->rc != GE_OK)
        return;
    w->rc = rec_set(w->d, id, w->m->f[f], text, w->flags);
    w->flags = DOC_JOIN;
}

static void set_num(Work *w, u32 id, int f, i32 v)
{
    if (w->rc != GE_OK)
        return;
    w->rc = rec_set_num(w->d, id, w->m->f[f], v, w->flags);
    w->flags = DOC_JOIN;
}

/* ================= the time log ================= */

int pl_log_next(const char **p, i32 *day, i32 *minutes, char *what, u16 size)
{
    const char *s = *p, *end;
    char date[12];
    u16 n;

    while (*s) {
        end = strchr(s, '\n');
        n = (u16)(end != NULL ? (u16)(end - s) : strlen(s));
        *p = end != NULL ? end + 1 : s + n;
        gus_strlcpy(date, s, 11);
        if (n > 11 && s[10] == ' ' &&
            rec_num_parse(REC_T_DATE, "", date, day) &&
            gus_atoi(s + 11, minutes) > 0) {
            for (s += 11, n = (u16)(n - 11); n > 0 && *s != ' '; s++)
                n--;
            if (n > 0) {
                s++;
                n--;
            }
            n = (u16)GUS_MIN(n, size - 1);
            memcpy(what, s, n);
            what[n] = 0;
            return 1;
        }
        s = *p;                         /* a line of another kind */
    }
    return 0;
}

i32 pl_log_total(const char *log)
{
    char what[4];
    i32 day, min, all = 0;

    while (pl_log_next(&log, &day, &min, what, sizeof what))
        all += min;
    return all;
}

int pl_log_add(Doc *d, const PlMap *m, u32 id, i32 day, i32 minutes,
               const char *what, int flags)
{
    const RecSet *s = rec_of(d);
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char line[120], date[12];
    int rc = GE_TOOBIG;
    u16 n;

    if (text == NULL)
        return GE_NOMEM;
    n = rec_get(s, pl_find(s, id), m->f[PF_LOG], text, REC_TEXT_MAX + 1);
    rec_num_text(REC_T_DATE, "", day, date, sizeof date);
    gus_fmt(line, sizeof line, "%s%s %ld%s%s", n > 0 ? "\n" : "", date,
            (long)minutes, *what ? " " : "", what);
    if (n + strlen(line) <= REC_TEXT_MAX) {
        gus_strlcat(text, line, REC_TEXT_MAX + 1);
        rc = rec_set(d, id, m->f[PF_LOG], text, flags);
    }
    mem_pfree(text);
    return rc;
}

int pl_minutes_typed(const char *s, i32 *minutes)
{
    i32 a, b = 0;
    int n = gus_isdigit((u8)*s) ? gus_atoi(s, &a) : 0;

    if (n == 0 || a > 60000L)
        return 0;
    s += n;
    if (*s == ':' && gus_isdigit((u8)s[1])) {
        s++;
        s += gus_atoi(s, &b);
        a *= 60;
        if (b > 59)
            return 0;
    } else if (*s == 'h' || *s == 'H') {
        s++;
        a *= 60;
    } else if (*s == 'm' || *s == 'M') {
        s++;
    }
    *minutes = a + b;
    return *s == 0 && *minutes > 0;
}

/* Stops the clock of a task, if it runs. */
static i32 stop(Work *w, u32 id)
{
    const RecSet *s = rec_of(w->d);
    i32 since, now = pl_minute();

    if (!rec_get_num(s, pl_find(s, id), w->m->f[PF_SINCE], &since))
        return 0;
    now = GUS_MAX(now - since, 1);
    if (w->rc == GE_OK) {
        w->rc = pl_log_add(w->d, w->m, id, since / 1440, now, "", w->flags);
        w->flags = DOC_JOIN;
    }
    set(w, id, PF_SINCE, "");
    return now;
}

int pl_clock_toggle(Doc *d, const PlMap *m, u32 id, i32 *minutes)
{
    const RecSet *s = rec_of(d);
    Work w;

    w.d = d;
    w.m = m;
    w.flags = 0;
    w.rc = GE_OK;
    *minutes = stop(&w, id);
    if (*minutes == 0) {
        *minutes = -1;
        set_num(&w, id, PF_SINCE, pl_minute());
        if (pl_status(s, m, pl_find(s, id)) != PL_DOING)
            set_num(&w, id, PF_STATUS, PL_DOING);
    }
    return w.rc;
}

/* A field of CSV: always in quotes. */
static void csv_text(IoWr *w, const char *s)
{
    io_putc(w, '"');
    for (; *s; s++) {
        if (*s == '"')
            io_putc(w, '"');
        io_putc(w, (u8)*s);
    }
    io_putc(w, '"');
}

int pl_log_write(Doc *d, IoWr *w, int crlf)
{
    const RecSet *s = rec_of(d);
    char *log = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char title[PL_TITLE], list[PL_NAME], what[100], date[12];
    const char *p, *nl = crlf ? "\r\n" : "\n";
    RecView *v;
    PlMap m;
    i32 day, min;
    u16 row;
    RecNo no;
    int rc = GE_NOMEM;

    if (log != NULL)
        rc = rec_view_new(&v, rec_of(d), NULL);
    if (rc != GE_OK) {
        mem_pfree(log);
        return rc;
    }
    rec_view_finish(v);
    pl_map(&m, s);
    io_puts(w, tui_str(STR_PL_LOG_HEAD));
    io_puts(w, nl);
    for (row = 0; row < rec_view_count(v); row++) {
        no = rec_view_at(v, row);
        if (rec_get(s, no, m.f[PF_LOG], log, REC_TEXT_MAX + 1) == 0)
            continue;
        rec_get(s, no, m.f[PF_TITLE], title, sizeof title);
        rec_get(s, no, m.f[PF_LIST], list, sizeof list);
        for (p = log; pl_log_next(&p, &day, &min, what, sizeof what); ) {
            rec_num_text(REC_T_DATE, "", day, date, sizeof date);
            io_printf(w, "%s,", date);
            csv_text(w, list);
            io_putc(w, ',');
            csv_text(w, title);
            io_printf(w, ",%ld,", (long)min);
            csv_text(w, what);
            io_puts(w, nl);
        }
    }
    rec_view_free(v);
    mem_pfree(log);
    return io_wr_err(w);
}

/* ================= done ================= */

/* Moves the dates of a task that it has. */
static void shift(Work *w, u32 id, i32 days)
{
    const RecSet *s = rec_of(w->d);
    RecNo no = pl_find(s, id);
    i32 v;

    if ((v = pl_date(s, w->m, no, PF_START)) != PLAN_NO_DATE)
        set_num(w, id, PF_START, v + days);
    if ((v = pl_date(s, w->m, no, PF_DUE)) != PLAN_NO_DATE)
        set_num(w, id, PF_DUE, v + days);
    if ((v = pl_date(s, w->m, no, PF_REMIND)) != PLAN_NO_DATE)
        set_num(w, id, PF_REMIND, v + days * 1440);
}

/* When a repeating task is due again; 0: it does not repeat (any more).
 * *base is the date it had. Dates that are over are left out. */
static i32 again(const RecSet *s, const PlMap *m, RecNo no, i32 today,
                 i32 *base)
{
    i32 rule, every = 1, until, anchor, next;

    if (!rec_get_num(s, no, m->f[PF_REPEAT], &rule))
        return 0;
    (void)rec_get_num(s, no, m->f[PF_EVERY], &every);
    every = GUS_MIN(GUS_MAX(every, 1), 1000);
    *base = pl_date(s, m, no, PF_DUE);
    if (*base == PLAN_NO_DATE)
        *base = pl_date(s, m, no, PF_START);
    if (*base == PLAN_NO_DATE)
        *base = today;
    anchor = pl_date(s, m, no, PF_ANCHOR);
    if (anchor == PLAN_NO_DATE || anchor > *base)
        anchor = *base;
    next = pl_next((int)rule, (int)every, anchor, GUS_MAX(*base, today - 1));
    until = pl_date(s, m, no, PF_UNTIL);
    return until != PLAN_NO_DATE && next > until ? 0 : next;
}

int pl_done(Doc *d, RecView *tree, const PlMap *m, u32 id, int flags,
            PlDone *r)
{
    const RecSet *s = rec_of(d);
    RecNo no = pl_find(s, id);
    i32 today = pl_today(), base = 0, next;
    u16 row, end, was;
    u32 sub;
    Work w;

    memset(r, 0, sizeof *r);
    if (no == REC_NONE)
        return GE_NOTFOUND;
    w.d = d;
    w.m = m;
    w.flags = flags;
    w.rc = GE_OK;
    if (pl_status(s, m, no) == PL_DONE) {
        set_num(&w, id, PF_STATUS, PL_TODO);
        set(&w, id, PF_DONE, "");
        r->what = 1;
        return w.rc;
    }
    rec_view_finish(tree);
    row = rec_view_row(tree, no);
    end = pl_branch_end(tree, m, row);
    next = again(s, m, no, today, &base);
    (void)stop(&w, id);
    set_num(&w, id, PF_DONE, today);
    if (next != 0) {
        r->what = 2;
        r->next = next;
        if (pl_date(s, m, no, PF_ANCHOR) == PLAN_NO_DATE)
            set_num(&w, id, PF_ANCHOR, base);
        shift(&w, id, next - base);
        if (pl_date(s, m, no, PF_DUE) == PLAN_NO_DATE &&
            pl_date(s, m, no, PF_START) == PLAN_NO_DATE)
            set_num(&w, id, PF_DUE, next);
        set_num(&w, id, PF_STATUS, PL_TODO);
    } else {
        set_num(&w, id, PF_STATUS, PL_DONE);
    }
    /* None of this changes the order of the outline. */
    for (row++; row < end && w.rc == GE_OK; row++) {
        no = rec_view_at(tree, row);
        sub = rec_id(s, no);
        was = (u16)(pl_status(s, m, no) == PL_DONE);
        (void)stop(&w, sub);
        if (next != 0) {
            shift(&w, sub, next - base);
            set(&w, sub, PF_DONE, "");
            set_num(&w, sub, PF_STATUS, PL_TODO);
        } else if (!was) {
            set_num(&w, sub, PF_DONE, today);
            set_num(&w, sub, PF_STATUS, PL_DONE);
            r->others++;
        }
    }
    return w.rc;
}

int pl_tidy(RecDraft *r, const PlMap *m, const RecSet *s, RecNo no)
{
    char now[PL_NAME], was[12], *p;
    int f = PF_DUE, rc;

    /* rec_tags() finds the names of the lists, too. */
    rec_draft_get(r, m->f[PF_LIST], now, sizeof now);
    for (p = now; *p; p++)
        if (*p == ',')
            *p = ' ';
    rc = rec_draft_set(r, m->f[PF_LIST], now);
    if (rc != GE_OK)
        return rc;

    rec_draft_get(r, m->f[PF_REPEAT], now, sizeof now);
    if (now[0] == 0)
        return rec_draft_set(r, m->f[PF_ANCHOR], "");
    if (rec_draft_get(r, m->f[PF_DUE], now, sizeof now) == 0) {
        f = PF_START;
        rec_draft_get(r, m->f[PF_START], now, sizeof now);
    }
    rec_get(s, no, m->f[f], was, sizeof was);
    if (no != REC_NONE && strcmp(now, was) == 0 &&
        rec_draft_get(r, m->f[PF_ANCHOR], NULL, 0) > 0)
        return GE_OK;
    return rec_draft_set(r, m->f[PF_ANCHOR], now);
}
