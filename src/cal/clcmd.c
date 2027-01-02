/* clcmd.c -- the commands of a window that do more than move: changing
 * events, files, calendars. */
#include "cal_int.h"
#include "gusnotes.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define USUAL 9                 /* hour of a new event if nothing says more */
#define BUF 8192U
#define EVENT_BYTES 250         /* of an event in a file, about */

/* ================= changes ================= */

/* The calendar for new events: the first one that is shown and can be
 * written. -1: none. */
static int writable(const ClWin *w)
{
    int i;

    for (i = 0; i < cl_files(w); i++)
        if (!(w->hidden >> i & 1) && !doc_read_only(w->cal[i]->doc) &&
            !w->cal[i]->holidays)
            return i;
    return -1;
}

/* Says why something failed. */
static int did(const ClCal *c, int rc)
{
    return rc == GE_CANCEL ? rc : rec_book_did(c->book, rc);
}

/* Runs the dialog on a draft. from: the calendar the event is in, or for a new
 * one is proposed for. Returns the calendar chosen, or -1. */
static int ask(ClWin *w, RecDraft *r, int from, int may_move, int once,
               int fresh)
{
    ClEdit e;

    memset(&e, 0, sizeof e);
    e.cal = w->cal;
    e.ncal = (u8)cl_files(w);
    e.to = (u8)from;
    e.may_move = (u8)(may_move && e.ncal > 1);
    e.once = (u8)once;
    e.fresh = (u8)fresh;
    e.draft = r;
    e.map = &w->cal[from]->map;
    return cl_edit_run(&e) == IDOK ? e.to : -1;
}

/* Copies the values of a draft into a new one for another calendar. */
static int carry(const RecDraft *r, const ClMap *m, const ClCal *to,
                 RecDraft **out)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    int rc = buf != NULL ? rec_draft_new(out, to->set, REC_NONE) : GE_NOMEM;
    int i;

    for (i = 0; i < CF_COUNT && rc == GE_OK; i++) {
        (void)rec_draft_get(r, m->f[i], buf, REC_TEXT_MAX + 1);
        rc = rec_draft_set(*out, to->map.f[i], buf);
    }
    mem_pfree(buf);
    return rc;
}

/* Puts a draft of calendar `from` into calendar `to` as a new event. */
static int commit_to(ClWin *w, RecDraft *r, int from, int to, u32 *id)
{
    RecDraft *copy = NULL;
    const int f = w->cal[from]->map.f[CF_UID];
    char uid[80];
    int rc;

    if (rec_draft_get(r, f, NULL, 0) == 0) {
        cl_new_uid(uid, sizeof uid);
        (void)rec_draft_set(r, f, uid);
    }
    if (from == to)
        return rec_draft_commit(w->cal[to]->doc, r, 0, id);
    rc = carry(r, &w->cal[from]->map, w->cal[to], &copy);
    if (rc == GE_OK)
        rc = rec_draft_commit(w->cal[to]->doc, copy, 0, id);
    rec_draft_free(copy);
    return rc;
}

/* Shows an event after a change, on the date nearest to `day`. */
static void show(ClWin *w, int cal, u32 id, i32 day)
{
    RecNo no = rec_find(w->cal[cal]->set, id);

    w->gone = 0;
    if (no != REC_NONE && cl_nearest(w->cal[cal], no, day, &day))
        cl_goto_date(w, cal, id, day);
}

void cl_new(ClWin *w, int hour)
{
    cl_new_at(w, (hour < 0 ? USUAL : hour) * 60, 60);
}

void cl_new_at(ClWin *w, int from, int len)
{
    int cal = writable(w), to, rc;
    RecDraft *r;
    ClEvent e;
    u32 id;

    if (cal < 0) {
        (void)did(w->cal[0], GE_PERM);
        return;
    }
    rc = rec_draft_new(&r, w->cal[cal]->set, REC_NONE);
    if (rc == GE_OK) {
        memset(&e, 0, sizeof e);
        e.day = e.last = w->day;
        e.from = (i16)from;
        e.to = (i16)GUS_MIN(from + len, 1440);
        rc = cl_put_times(r, &w->cal[cal]->map, &e);
        to = rc == GE_OK ? ask(w, r, cal, 1, 0, 1) : -1;
        if (to >= 0) {
            rc = commit_to(w, r, cal, to, &id);
            if (rc == GE_OK)
                show(w, to, id, w->day);
        }
        rec_draft_free(r);
    }
    (void)did(w->cal[cal], rc);
}

int cl_skip_add(ClCal *c, u32 id, i32 day, int flags)
{
    RecNo no = rec_find(c->set, id);
    char *buf;
    u16 n;
    u8 mask;
    int rc;

    if (no == REC_NONE)
        return GE_NOTFOUND;
    cl_skips(c, no, day, 1, &mask);
    if (mask)
        return GE_OK;
    buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (buf == NULL)
        return GE_NOMEM;
    n = rec_get(c->set, no, c->map.f[CF_SKIP], buf, REC_TEXT_MAX + 1);
    rc = n + 12U > REC_TEXT_MAX ? GE_TOOBIG : GE_OK;
    if (rc == GE_OK) {
        if (n > 0)
            buf[n++] = ',';
        gus_date_text(buf + n, day);
        rc = rec_set(c->doc, id, c->map.f[CF_SKIP], buf, flags);
    }
    mem_pfree(buf);
    return rc;
}

/* The next event after `no` that replaces a date of event `id`. */
static RecNo next_part(const ClCal *c, RecNo no, u32 id)
{
    i32 v;

    while ((no = cl_next_part(c, no)) != REC_NONE)
        if (rec_get_num(c->set, no, c->map.f[CF_SERIES], &v) && (u32)v == id)
            break;
    return no;
}

int cl_delete_all(ClCal *c, u32 id)
{
    int rc = rec_delete(c->doc, id, 0);
    RecNo no;

    while (rc == GE_OK && (no = next_part(c, REC_NONE, id)) != REC_NONE)
        rc = rec_delete(c->doc, rec_id(c->set, no), DOC_JOIN);
    return rc;
}

/* The series begins `by` days later: so do the dates left out and what
 * takes the place of some. */
static int shift(ClCal *c, u32 id, i32 by)
{
    RecNo no = rec_find(c->set, id);
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1), *p;
    int f = c->map.f[CF_INSTEAD], rc = GE_OK;
    char next;
    i32 day;

    if (buf == NULL)
        return GE_NOMEM;
    if (rec_get(c->set, no, c->map.f[CF_SKIP], buf, REC_TEXT_MAX + 1) > 0) {
        for (p = buf; strlen(p) >= 10; p += 10 + (p[10] != 0))
            if (gus_date_read(p, &day) == 10) {
                next = p[10];
                gus_date_text(p, day + by);
                p[10] = next;
            }
        rc = rec_set(c->doc, id, c->map.f[CF_SKIP], buf, DOC_JOIN);
    }
    mem_pfree(buf);
    for (no = REC_NONE; rc == GE_OK &&
         (no = next_part(c, no, id)) != REC_NONE; )
        if (rec_get_num(c->set, no, f, &day))
            rc = rec_set_num(c->doc, rec_id(c->set, no), f, day + by,
                             DOC_JOIN);
    return rc;
}

/* Asks whether one date is meant or all. 0: cancelled, 1: one, 2: all, 3: this
 * and the later ones. */
static int one_or_all(u16 title, i32 day)
{
    const char *item[3];
    char head[40], one[60], all[60], later[60], date[30];

    cl_long_date(day, date, sizeof date);
    gus_strlcpy(head, tui_str(title), sizeof head);
    gus_fmt(one, sizeof one, tui_str(STR_CL_ONLY_THIS), date);
    gus_strlcpy(all, tui_str(STR_CL_ALL_DATES), sizeof all);
    item[0] = one;
    gus_strlcpy(later, tui_str(STR_CL_LATER_DATES), sizeof later);
    item[1] = all;
    item[2] = later;
    return tui_pick(head, item, 3, 0) + 1;
}

/* The rule of a series that ends before `day`, and in *rest that of the dates
 * from there on. Returns how many dates come before: 0: it begins there. */
static u16 divide(const GusRep *all, i32 start, i32 day, GusRep *first,
                  GusRep *rest)
{
    GusRepIt it;
    i32 at;
    u16 n = 0;
    int rc;

    gus_rep_begin(&it, all, start, start);
    while ((rc = gus_rep_next(&it, &at)) != 0 && (rc < 0 || at < day))
        if (rc > 0 && ++n > 0 && all->count == 0)
            break;                      /* only a count needs them all */
    *first = *rest = *all;
    first->count = 0;
    first->until = day - 1;
    if (all->count > 0)
        rest->count = (u16)(all->count > n ? all->count - n : 1);
    return n;
}

/* Leaves only the dates before `day` in a list of dates, or those from it on.
 */
static void keep_dates(char *list, i32 day, int later)
{
    char *p = list, *to = list;
    i32 at;

    for (; strlen(p) >= 10; p += 10 + (p[10] != 0)) {
        if (gus_date_read(p, &at) != 10 || (at >= day) != (later != 0))
            continue;
        if (to > list)
            *to++ = ',';
        memmove(to, p, 10);
        to += 10;
    }
    *to = 0;
}

/* Ends a series before `day`: its rule, and the dates left out after it. */
static int end_before(ClCal *c, u32 id, const GusRep *first, i32 day,
                      int flags)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    int rc = GE_NOMEM;

    if (buf != NULL) {
        (void)gus_rep_text(first, buf, REC_TEXT_MAX + 1);
        rc = rec_set(c->doc, id, c->map.f[CF_REPEAT], buf, flags);
    }
    if (rc == GE_OK &&
        rec_get(c->set, rec_find(c->set, id), c->map.f[CF_SKIP], buf,
                REC_TEXT_MAX + 1) > 0) {
        keep_dates(buf, day, 0);
        rc = rec_set(c->doc, id, c->map.f[CF_SKIP], buf, DOC_JOIN);
    }
    mem_pfree(buf);
    return rc;
}

/* What replaces dates of a series from `day` on goes to series `to`, or away
 * if that is 0. */
static int move_parts(ClCal *c, u32 id, i32 day, u32 to)
{
    RecNo no = REC_NONE;
    char buf[12];
    int rc = GE_OK;
    i32 at;

    gus_utoa(to, buf);
    while (rc == GE_OK && (no = next_part(c, no, id)) != REC_NONE) {
        if (!rec_get_num(c->set, no, c->map.f[CF_INSTEAD], &at) || at < day)
            continue;
        rc = to != 0 ? rec_set(c->doc, rec_id(c->set, no),
                               c->map.f[CF_SERIES], buf, DOC_JOIN)
            : rec_delete(c->doc, rec_id(c->set, no), DOC_JOIN);
    }
    return rc;
}

int cl_delete_later(ClCal *c, u32 id, i32 day)
{
    const RecNo no = rec_find(c->set, id);
    GusRep all, first, rest;
    ClEvent e;
    int rc;

    if (no == REC_NONE)
        return GE_NOTFOUND;
    if (!cl_event(c, no, &e) || !cl_rule(c, no, &all) ||
        divide(&all, e.day, day, &first, &rest) == 0)
        return cl_delete_all(c, id);
    rc = end_before(c, id, &first, day, 0);
    return rc == GE_OK ? move_parts(c, id, day, 0) : rc;
}

/* The draft of what a series is from `day` on. */
static int later_draft(ClCal *c, RecNo no, i32 day, const GusRep *rest,
                       RecDraft **r)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    ClEvent e;
    int rc = buf != NULL ? rec_draft_new(r, c->set, no) : GE_NOMEM;

    if (rc == GE_OK) {
        rec_draft_as_new(*r);
        (void)cl_event(c, no, &e);
        e.last += day - e.day;
        e.day = day;
        rc = cl_put_times(*r, &c->map, &e);
        (void)rec_draft_set(*r, c->map.f[CF_UID], "");
        (void)gus_rep_text(rest, buf, REC_TEXT_MAX + 1);
        if (rc == GE_OK)
            rc = rec_draft_set(*r, c->map.f[CF_REPEAT], buf);
        (void)rec_draft_get(*r, c->map.f[CF_SKIP], buf, REC_TEXT_MAX + 1);
        keep_dates(buf, day, 1);
        if (rc == GE_OK)
            rc = rec_draft_set(*r, c->map.f[CF_SKIP], buf);
    }
    mem_pfree(buf);
    return rc;
}

/* One date of a repeating event becomes an event of its own. */
static int edit_one(ClWin *w, int cal, RecNo no, i32 day)
{
    ClCal *c = w->cal[cal];
    u32 id = rec_id(c->set, no), part;
    RecDraft *r;
    char buf[12];
    ClEvent e;
    int rc = rec_draft_new(&r, c->set, no);

    if (rc != GE_OK)
        return rc;
    rec_draft_as_new(r);
    (void)cl_event(c, no, &e);
    e.last += day - e.day;
    e.day = day;
    rc = cl_put_times(r, &c->map, &e);
    (void)rec_draft_set(r, c->map.f[CF_REPEAT], "");
    (void)rec_draft_set(r, c->map.f[CF_SKIP], "");
    (void)rec_draft_set(r, c->map.f[CF_UID], "");
    gus_utoa(id, buf);
    if (rc == GE_OK)
        rc = rec_draft_set(r, c->map.f[CF_SERIES], buf);
    gus_date_text(buf, day);
    if (rc == GE_OK)
        rc = rec_draft_set(r, c->map.f[CF_INSTEAD], buf);
    if (rc == GE_OK && ask(w, r, cal, 0, 1, 0) >= 0) {
        rc = rec_draft_commit(c->doc, r, 0, &part);
        if (rc == GE_OK)
            rc = cl_skip_add(c, id, day, DOC_JOIN);
        if (rc == GE_OK)
            show(w, cal, part, day);
    }
    rec_draft_free(r);
    return rc;
}

/* Edits an event as a whole. */
static int edit_all(ClWin *w, int cal, RecNo no, i32 day)
{
    ClCal *c = w->cal[cal];
    u32 id = rec_id(c->set, no), other;
    RecDraft *r;
    ClEvent e, now;
    int rc = rec_draft_new(&r, c->set, no), to;

    if (rc != GE_OK)
        return rc;
    (void)cl_event(c, no, &e);
    /* Those that replace dates of it have its number: it has to stay. */
    to = ask(w, r, cal, e.series == 0 &&
             next_part(c, REC_NONE, id) == REC_NONE, e.series != 0, 0);
    if (to >= 0 && to != cal) {
        rc = commit_to(w, r, cal, to, &other);
        if (rc == GE_OK)
            rc = rec_delete(c->doc, id, 0);
        if (rc == GE_OK)
            show(w, to, other, day);
    } else if (to >= 0) {
        rc = rec_draft_commit(c->doc, r, 0, NULL);
        no = rec_find(c->set, id);
        if (rc == GE_OK && no != REC_NONE && cl_event(c, no, &now)) {
            if (e.rule && now.rule && now.day != e.day)
                rc = shift(c, id, now.day - e.day);
            show(w, cal, id, now.rule ? day : now.day);
        }
    }
    rec_draft_free(r);
    return rc;
}

/* Edits a series from one of its dates on: it ends before that, and another
 * begins there. */
static int edit_later(ClWin *w, int cal, RecNo no, i32 day)
{
    ClCal *c = w->cal[cal];
    const u32 id = rec_id(c->set, no);
    RecDraft *r = NULL;
    GusRep all, first, rest;
    ClEvent e, now;
    u32 other = 0;
    int rc;

    if (!cl_event(c, no, &e) || !cl_rule(c, no, &all) ||
        divide(&all, e.day, day, &first, &rest) == 0)
        return edit_all(w, cal, no, day);
    rc = later_draft(c, no, day, &rest, &r);
    if (rc == GE_OK && ask(w, r, cal, 0, 0, 0) >= 0) {
        rc = commit_to(w, r, cal, cal, &other);
        if (rc == GE_OK)
            rc = end_before(c, id, &first, day, DOC_JOIN);
        if (rc == GE_OK)
            rc = move_parts(c, id, day, other);
        no = rec_find(c->set, other);
        if (rc == GE_OK && no != REC_NONE && cl_event(c, no, &now)) {
            if (now.rule && now.day != day)
                rc = shift(c, other, now.day - day);
            show(w, cal, other, now.day);
        }
    }
    rec_draft_free(r);
    return rc;
}

/* What the commands on an event need. Returns 0 if there is none, or its
 * calendar cannot be written. */
static int take(ClWin *w, ClItem *t)
{
    const ClItem *p = cl_chosen(w);

    if (p == NULL) {
        if (w->g.n == 0 || w->view != CL_MONTH)
            scr_bell();
        return 0;
    }
    *t = *p;
    if (w->cal[t->cal]->link) {
        tui_status_msgf(tui_str(STR_CL_LINKED), w->cal[t->cal]->title);
        scr_bell();
        return 0;
    }
    if (w->cal[t->cal]->holidays) {
        char key[12];

        tui_key_label(CMD_CAL_CALENDARS, KC_CAL, key, sizeof key);
        tui_status_msgf(tui_str(STR_CL_HOLIDAY_RO), key, w->cal[t->cal]->title);
        scr_bell();
        return 0;
    }
    if (doc_read_only(w->cal[t->cal]->doc)) {
        (void)did(w->cal[t->cal], GE_PERM);
        return 0;
    }
    return 1;
}

/* The day on which the user sees a date begin. */
static i32 shown_day(const ClWin *w, const ClItem *t)
{
    ClEvent e;

    if (!cl_times(w->cal[t->cal], t->no, &e))
        return t->day;
    (void)cl_here(w->cal[t->cal], t->no, &e, t->day);
    return e.day;
}

static void edit(ClWin *w)
{
    const ClItem *p = cl_marked(w);
    ClItem t;
    int what = 2;

    if (p != NULL && w->cal[p->cal]->link) {
        cl_link_open(w, p);
        return;
    }
    if (!take(w, &t))
        return;
    if (t.flags & CLI_REP)
        what = one_or_all(STR_CL_EDIT_TITLE, shown_day(w, &t));
    if (what > 0)
        (void)did(w->cal[t.cal], what == 1
                  ? edit_one(w, t.cal, t.no, t.day)
                  : what == 3 ? edit_later(w, t.cal, t.no, t.day)
                  : edit_all(w, t.cal, t.no, t.day));
}

/* Enter: opens the day, or the event, or begins one in an empty hour. */
static void open_it(ClWin *w)
{
    cl_finish(w);
    if (w->view == CL_MONTH || (w->view == CL_WEEK && w->pick < 0))
        cl_view(w, CL_DAY);
    else if (w->view == CL_DAY && cl_marked(w) == NULL)
        cl_new(w, w->cur < w->nrows ? (int)w->row[w->cur].hour : -1);
    else
        edit(w);
}

static void remove_event(ClWin *w)
{
    char name[50];
    ClItem t;
    ClCal *c;
    int what = 2, rc;

    if (!take(w, &t))
        return;
    c = w->cal[t.cal];
    if (t.flags & CLI_REP)
        what = one_or_all(STR_CL_DELETE_TITLE, shown_day(w, &t));
    if (what == 0)
        return;
    if (cl_get(c, t.no, CF_TITLE, name, sizeof name) == 0)
        gus_strlcpy(name, tui_str(STR_CL_NO_TITLE), sizeof name);
    doc_undo_break(c->doc);
    rc = what == 1 ? cl_skip_add(c, rec_id(c->set, t.no), t.day, 0)
        : what == 3 ? cl_delete_later(c, rec_id(c->set, t.no), t.day)
        : cl_delete_all(c, rec_id(c->set, t.no));
    if (did(c, rc) != GE_OK)
        return;
    w->gone = t.day;
    app_undo_msgf(tui_str(STR_CL_DELETED), name);
}

/* A copy on the same date, without what ties the event to others. */
static void duplicate(ClWin *w)
{
    static const u8 drop[] = { CF_SKIP, CF_SERIES, CF_INSTEAD, CF_UID };
    RecDraft *r;
    ClItem t;
    ClEvent e;
    ClCal *c;
    u32 id;
    int rc, to;
    u16 i;

    if (!take(w, &t))
        return;
    c = w->cal[t.cal];
    rc = rec_draft_new(&r, c->set, t.no);
    if (rc == GE_OK) {
        rec_draft_as_new(r);
        for (i = 0; i < sizeof drop; i++)
            (void)rec_draft_set(r, c->map.f[drop[i]], "");
        (void)cl_event(c, t.no, &e);
        e.last += t.day - e.day;
        e.day = t.day;
        rc = cl_put_times(r, &c->map, &e);
        to = rc == GE_OK ? ask(w, r, t.cal, 1, 0, 1) : -1;
        if (to >= 0) {
            rc = commit_to(w, r, t.cal, to, &id);
            if (rc == GE_OK)
                show(w, to, id, t.day);
        }
        rec_draft_free(r);
    }
    (void)did(c, rc);
}

static void notes(ClWin *w)
{
    char *text, head[40];
    ClItem t;
    ClCal *c;
    int rc = GE_OK;

    if (!take(w, &t))
        return;
    c = w->cal[t.cal];
    text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (text == NULL) {
        rc = GE_NOMEM;
    } else {
        rec_get(c->set, t.no, c->map.f[CF_NOTE], text, REC_TEXT_MAX + 1);
        gus_strlcpy(head, tui_str(STR_CL_NOTES), sizeof head);
        if (rec_memo_edit(head, text, REC_TEXT_MAX + 1) == IDOK)
            rc = rec_set(c->doc, rec_id(c->set, t.no), c->map.f[CF_NOTE],
                         text, 0);
    }
    mem_pfree(text);
    (void)did(c, rc);
}

/* ================= going somewhere ================= */

static void go_to(ClWin *w, const TuiArg *arg)
{
    i32 day = w->day;

    if (arg != NULL && arg->str != NULL) {
        if (!cl_typed(REC_T_DATE, arg->str, &day)) {
            tui_msgbox(tui_str(STR_CL_TITLE), tui_str(STR_CL_BAD_DATE),
                       TUI_MB_OK);
            return;
        }
    } else if (!tui_date_pick(NULL, &day)) {
        return;
    }
    cl_go(w, day);
}

#ifdef GUS_FULL
/* Where an event is, for a link: "17@2026-12-29". */
static void copy_link(ClWin *w)
{
    const ClItem *t = cl_chosen(w);
    char pos[24], date[12], title[APP_LABEL_MAX];
    const ClCal *c;

    if (t == NULL)
        return;
    c = w->cal[t->cal];
    if (c->link) {
        tui_status_msgf(tui_str(STR_CL_LINKED), c->title);
        return;
    }
    gus_date_text(date, t->day);
    gus_fmt(pos, sizeof pos, "%lu@%s", (unsigned long)rec_id(c->set, t->no),
            date);
    (void)cl_get(c, t->no, CF_TITLE, title, sizeof title);
    (void)app_link_copy(doc_path(c->doc), pos, title);
}

/* The page of Notes on a meeting (CL-15): made from the template "meeting" with
 * what the event says, or the one there is. */
static void meeting(ClWin *w)
{
    const ClItem *t = cl_chosen(w);
    char date[12], hours[40], title[60], place[80], pos[24], head[NOTES_TITLE];
    char link[APP_LINK_MAX], *text, *people;
    NotesFill f;
    const ClCal *c;
    ClEvent e;
    int rc = GE_NOMEM, i;
    u16 n;

    if (t == NULL)
        return;
    c = w->cal[t->cal];
    text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    people = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (text != NULL && people != NULL && cl_times(c, t->no, &e)) {
        gus_date_text(date, t->day);
        gus_fmt(pos, sizeof pos, "%lu@%s",
                (unsigned long)rec_id(c->set, t->no), date);
        (void)cl_here(c, t->no, &e, t->day);
        gus_date_text(date, e.day);
        cl_when(&e, e.day, hours, sizeof hours);
        /* The template has the date on its own. */
        n = (u16)strlen(date);
        if (strncmp(hours, date, n) == 0) {
            while (hours[n] == ' ')
                n++;
            memmove(hours, hours + n, strlen(hours + n) + 1);
        }
        if (cl_get(c, t->no, CF_TITLE, title, sizeof title) == 0)
            gus_strlcpy(title, tui_str(STR_CL_NO_TITLE), sizeof title);
        (void)cl_get(c, t->no, CF_PLACE, place, sizeof place);
        title[NOTES_TITLE - 14] = 0;
        gus_fmt(head, sizeof head, "%s, %s", title, date);
        /* One a line, without what they answered. */
        (void)rec_get(c->set, t->no, c->map.f[CF_PEOPLE], text,
                      REC_TEXT_MAX + 1);
        people[0] = 0;
        for (i = 0, n = 0; cl_person(text, i, NULL, people + n + (i > 0),
                                     (u16)(REC_TEXT_MAX - n)); i++) {
            if (i > 0)
                people[n] = '\n';
            n = (u16)strlen(people);
        }
        (void)rec_get(c->set, t->no, c->map.f[CF_NOTE], text,
                      REC_TEXT_MAX + 1);
        link[0] = 0;
        if (!c->link)
            (void)app_link_make(link, sizeof link, doc_path(c->doc), pos,
                                title, NULL);
        memset(&f, 0, sizeof f);
        f.date = date;
        f.time = hours;
        f.place = place;
        f.people = people;
        f.agenda = text;
        f.link = link;
        rc = notes_page(head, "meeting", &f);
    }
    mem_pfree(text);
    mem_pfree(people);
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_CL_NOTES), rc);
}
#endif

static void find(ClWin *w, const TuiArg *arg)
{
    char title[40];
    int cal;
    u32 id;
    i32 day;

    gus_strlcpy(title, tui_str(STR_CL_FIND), sizeof title);
    if (cl_find_run(title, arg != NULL && arg->str != NULL ? arg->str : "",
                    w->cal, w->ncal, w->hidden, &cal, &id, &day))
        cl_goto_date(w, cal, id, day);
}

/* ================= files ================= */

int cl_format(const char *ext)
{
    return gus_stricmp(ext, "ics") == 0 ? CL_F_ICS
        : gus_stricmp(ext, "csv") == 0 ? CL_F_CSV
#ifdef GUS_FULL
        : rec_print_driver(ext) != NULL ? CL_F_PAGES
#endif
        : CL_F_NONE;
}

int cl_import_file(ClCal *c, OsFile f, int fmt, int ui, ClImport *res)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    RecStepFn step = ui ? app_tell_step : (RecStepFn)0;
    IoRd r;
    int rc;

    memset(res, 0, sizeof *res);
    if (buf == NULL)
        return GE_NOMEM;
    io_rd_file(&r, f, buf, BUF);
    io_tags = 0;
    if (ui)
        app_tell_begin(tui_str(STR_CL_IMPORT), tui_str(STR_CL_IMPORTING),
                       app_open_size(f));
    while (cl_index_slice(c, 250))
        if (ui && tui_progress_update(0) != GE_OK) {
            app_tell_end();
            mem_pfree(buf);
            return GE_CANCEL;
        }
    doc_undo_break(c->doc);
    rc = fmt == CL_F_CSV
        ? rec_csv_read(c->doc, &r, &res->added, &res->odd, step, &r)
        : cl_ical_read(c, &r, res, step, &r);
    if (ui)
        app_tell_end();
    mem_pfree(buf);
    return rc;
}

int cl_export_file(ClCal *c, OsFile f, int fmt)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    RecView *v;
    IoWr w;
    int rc;

    if (buf == NULL)
        return GE_NOMEM;
    io_wr_file(&w, f, buf, BUF);
    w.tell = app_tell;
    if (fmt == CL_F_ICS) {
        rc = cl_ical_write(c, &w);
    } else {
        rc = rec_view_new(&v, c->set, NULL);
        if (rc == GE_OK) {
            rec_view_finish(v);
            rc = rec_csv_write(v, &w, os_names_83());
            rec_view_free(v);
        }
    }
    if (rc == GE_OK)
        rc = io_flush(&w);
    mem_pfree(buf);
    return rc;
}

/* Lets the user choose one of the calendars, beginning at one of them; -1:
 * cancelled. */
static int choose_cal(const ClWin *w, u16 title, int writing, int first)
{
    const char *item[CL_CALS];
    char name[CL_CALS][32], head[40];
    u8 which[CL_CALS];
    int i, n = 0, at = 0;

    for (i = 0; i < cl_files(w); i++) {
        if (writing && (doc_read_only(w->cal[i]->doc) ||
                        w->cal[i]->holidays))
            continue;
        gus_fmt(name[n], sizeof name[n], "%s %s", w->cal[i]->mark,
                w->cal[i]->title);
        item[n] = name[n];
        if (i == first)
            at = n;
        which[n++] = (u8)i;
    }
    if (n == 0) {
        (void)did(w->cal[0], GE_PERM);
        return -1;
    }
    gus_strlcpy(head, tui_str(title), sizeof head);
    i = n == 1 ? 0 : tui_pick(head, item, n, at);
    return i < 0 ? -1 : (int)which[i];
}

/* The calendar that an answer or a new version of an event belongs to. */
static int home_of(const ClWin *w, const char *path)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int i = 0;

    if (buf != NULL && f >= 0) {
        io_rd_file(&r, f, buf, BUF);
        i = cl_ical_home(w->cal, cl_files(w), &r);
    }
    if (f >= 0)
        os_close(f);
    mem_pfree(buf);
    return i;
}

static void import_from(ClWin *w, const char *path)
{
    const int fmt = cl_format(os_path_ext(path));
    const int cal = choose_cal(w, STR_CL_IMPORT_TO, 1, fmt == CL_F_ICS &&
                               cl_files(w) > 1 ? home_of(w, path) : 0);
    ClImport res;
    OsFile f;
    int rc;

    if (cal < 0)
        return;
    memset(&res, 0, sizeof res);
    f = os_open(path, OS_RD);
    if (f < 0) {
        rc = (int)f;
    } else {
        rc = fmt == CL_F_ICS || fmt == CL_F_CSV
            ? cl_import_file(w->cal[cal], f, fmt, 1, &res) : GE_UNSUPPORTED;
        os_close(f);
    }
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_CL_CANNOT_IMPORT), rc);
    else if (res.answers > 0)
        app_notifyf(tui_str(STR_CL_ANSWERED), (unsigned)res.answers);
    else if (res.older > 0)
        app_notifyf(tui_str(STR_CL_IMPORTED_OLD), (unsigned)res.added,
                        (unsigned)res.changed, (unsigned)res.older);
    else if (res.odd > 0)
        app_notifyf(tui_str(fmt == CL_F_CSV ? STR_CL_IMPORTED_CSV
                                : STR_CL_IMPORTED_BUT),
                        (unsigned)(res.added + res.changed),
                        (unsigned)res.odd);
    else
        app_notifyf(tui_str(STR_CL_IMPORTED), (unsigned)res.added,
                        (unsigned)res.changed);
    app_import_tags();
}

void cl_ask_import(ClWin *w, const char *path)
{
    if (tui_msgboxf(tui_str(STR_CL_IMPORT), TUI_MB_YESNO,
                    tui_str(STR_CL_ASK_IMPORT), os_path_base(path)) == IDYES)
        import_from(w, path);
}

static void import(ClWin *w)
{
    char *const path = (char *)app_kept(KEPT_CAL_IN, GUS_PATH_MAX, tui_str(STR_CL_IMPORT));

    if (path == NULL)
        return;
    if (path[0] == 0)
        gus_strlcpy(path, app_start_dir(), GUS_PATH_MAX);
    if (tui_file_dialog(tui_str(STR_CL_IMPORT), path, GUS_PATH_MAX, "ics;csv",
                        TUI_FD_OPEN) == IDOK)
        import_from(w, path);
}

static void export(ClWin *w)
{
    char *const path = (char *)app_kept(KEPT_CAL_OUT, GUS_PATH_MAX, tui_str(STR_CL_EXPORT));
    static u8 last;
    TuiExport x;
    int cal, rc, rc2;
    OsFile f;

    if (path == NULL)
        return;
    if (path[0] == 0)
        (void)os_path_join(path, GUS_PATH_MAX, app_start_dir(),
                           tui_str(STR_CL_EXPORT_NAME));
    memset(&x, 0, sizeof x);
    x.title = STR_CL_EXPORT;
    x.types = STR_CL_X_TYPES;
    x.type = last;
    if (tui_export_dialog(&x, path, GUS_PATH_MAX) != IDOK)
        return;
    last = (u8)x.type;
#ifdef GUS_FULL
    if (cl_format(x.ext) == CL_F_PAGES) {
        cl_export_pages(w, x.ext, path);
        return;
    }
#endif
    cal = choose_cal(w, STR_CL_EXPORT, 0, 0);
    if (cal < 0)
        return;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    rc = (int)f;
    if (f >= 0) {
        app_tell_begin(tui_str(STR_CL_EXPORT), tui_str(STR_DOC_WRITING),
                       (u32)rec_count(w->cal[cal]->set) * EVENT_BYTES);
        rc = cl_export_file(w->cal[cal], f, cl_format(x.ext));
        app_tell_end();
        rc2 = os_close_sync(f);
        if (rc == GE_OK)
            rc = rc2;
        if (rc != GE_OK)
            os_remove(path);
    }
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_CL_EXPORTED), os_path_base(path));
    else if (rc != GE_CANCEL)
        tui_error(tui_str(STR_CL_CANNOT_EXPORT), rc);
}

static void save(ClWin *w)
{
    int i;

    for (i = 0; i < cl_files(w); i++)
        if (!doc_read_only(w->cal[i]->doc) &&
            rec_book_save(w->cal[i]->book) != GE_OK)
            break;
    w->due = 1;
}

/* Another window on the same calendars. */
static void new_window(const ClWin *w)
{
    int i;

    for (i = 0; i < cl_files(w); i++)
        w->cal[i]->uses++;
    (void)cl_window(w->cal, cl_files(w), w->own);
}

/* ================= commands ================= */

int cl_command(ClWin *w, u16 cmd, const TuiArg *arg)
{
    ClItem t;

    switch (cmd) {
    case CMD_CAL_EDIT:
        open_it(w);
        break;
    case CMD_CAL_NEW:
        cl_finish(w);
        cl_new(w, w->view == CL_DAY && w->cur < w->nrows &&
               w->row[w->cur].hour < CL_NOHOUR
               ? (int)w->row[w->cur].hour : -1);
        break;
    case CMD_CAL_DELETE:
        remove_event(w);
        break;
    case CMD_CAL_DUPLICATE:
        duplicate(w);
        break;
    case CMD_CAL_NOTES:
        notes(w);
        break;
    case CMD_CAL_DAY:
    case CMD_CAL_WEEK:
    case CMD_CAL_MONTH:
    case CMD_CAL_AGENDA:
        cl_view(w, cmd == CMD_CAL_DAY ? CL_DAY : cmd == CMD_CAL_WEEK
                ? CL_WEEK : cmd == CMD_CAL_MONTH ? CL_MONTH : CL_AGENDA);
        break;
    case CMD_CAL_TODAY:
        w->today = cl_today();
        cl_go(w, w->today);
        break;
    case CMD_CAL_GOTO:
        go_to(w, arg);
        break;
    case CMD_CAL_FIND:
        find(w, arg);
        break;
    case CMD_CAL_NEXT:
    case CMD_CAL_PREV:
        cl_turn(w, cmd == CMD_CAL_NEXT ? 1 : -1);
        break;
    case CMD_CAL_CALENDARS:
        cl_cals_run(w);
        break;
    case CMD_CAL_IMPORT:
        import(w);
        break;
    case CMD_CAL_INVITE:
        if (take(w, &t))
            cl_invite(w, &t);
        break;
#ifdef GUS_FULL
    case CMD_CAL_MEETING:
        meeting(w);
        break;
    case CMD_CAL_JOURNAL:
        (void)notes_journal(w->day);
        break;
    case CMD_CAL_FREE:
        cl_finish(w);
        cl_free_run(w);
        break;
    case CMD_CAL_HOLIDAYS:
        cl_holidays_run(w);
        break;
    case CMD_CAL_OPTIONS:
        cl_options_run();
        break;
    case CMD_LINK_COPY:
        copy_link(w);
        break;
    case CMD_FILE_PRINT:
        cl_print_dialog(w);
        break;
#endif
    case CMD_CAL_EXPORT:
        export(w);
        break;
    case CMD_FILE_SAVE:
        save(w);
        break;
    case CMD_FILE_CLOSE:
        tui_win_close(w->win);
        break;
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
        show(w, w->last, rec_book_undo(w->cal[w->last]->book,
                                       cmd == CMD_EDIT_REDO),
             w->gone ? w->gone : w->day);
        break;
    case CMD_VIEW_NEWWINDOW:
        new_window(w);
        app_view_msg(w->cal[w->last]->doc, w->win);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

u8 cl_state(const ClWin *w, u16 cmd)
{
    const Doc *d = w->cal[w->last]->doc;
    int on = 1, i, view = -1;

    switch (cmd) {
    case CMD_CAL_DAY:
        view = CL_DAY;
        break;
    case CMD_CAL_WEEK:
        view = CL_WEEK;
        break;
    case CMD_CAL_MONTH:
        view = CL_MONTH;
        break;
    case CMD_CAL_AGENDA:
        view = CL_AGENDA;
        break;
    case CMD_CAL_NEW:
    case CMD_CAL_FREE:
    case CMD_CAL_IMPORT:
        on = writable(w) >= 0;
        break;
    case CMD_FILE_SAVE:
        for (on = i = 0; i < w->ncal; i++)
            on |= !doc_read_only(w->cal[i]->doc);
        break;
    case CMD_EDIT_UNDO:
        on = doc_can_undo(d);
        break;
    case CMD_EDIT_REDO:
        on = doc_can_redo(d);
        break;
    case CMD_CAL_HOLIDAYS:
        on = w->own;
        break;
    case CMD_CAL_EDIT:
    case CMD_CAL_DELETE:
    case CMD_CAL_DUPLICATE:
    case CMD_CAL_NOTES:
    case CMD_CAL_INVITE:
#ifdef GUS_FULL
    case CMD_CAL_MEETING:
    case CMD_CAL_JOURNAL:
    case CMD_CAL_OPTIONS:
    case CMD_LINK_COPY:
    case CMD_FILE_PRINT:
#endif
    case CMD_CAL_TODAY:
    case CMD_CAL_GOTO:
    case CMD_CAL_FIND:
    case CMD_CAL_NEXT:
    case CMD_CAL_PREV:
    case CMD_CAL_CALENDARS:
    case CMD_CAL_EXPORT:
    case CMD_FILE_CLOSE:
    case CMD_VIEW_NEWWINDOW:
    case CMD_EDIT_UP:
    case CMD_EDIT_DOWN:
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
    case CMD_EDIT_PAGEUP:
    case CMD_EDIT_PAGEDOWN:
    case CMD_EDIT_TOP:
    case CMD_EDIT_BOTTOM:
        break;
    default:
        return TUI_CS_UNKNOWN;
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) |
                (view == (int)w->view ? TUI_CS_CHECKED : 0));
}
