/* cldlg.c -- the dialogs: an event, how it repeats, the calendars. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WORDS 100

int cl_typed(int type, const char *text, i32 *v)
{
    char buf[24];
    RecField f;

    memset(&f, 0, sizeof f);
    f.name = f.label = f.args = "";
    f.type = (u8)type;
    return rec_check(&f, text, cl_today(), buf, sizeof buf) == GE_OK &&
        buf[0] != 0 && rec_num_parse(type, "", buf, v);
}

/* ================= an event ================= */

/* Rows of the list of rules. */
enum { R_NONE, R_DAILY, R_WEEKDAYS, R_WEEKLY, R_WEEKLY2, R_MONTHLY, R_YEARLY,
       R_OTHER, R_ROWS };

/* Reminders offered: minutes before the start; for all-day events before the
 * day begins. */
static const i32 timed[] = {
    CL_SILENT, 0, 5, 10, 15, 30, 60, 120, 1440, 2880, 10080
};
static const i32 whole[] = {
    CL_SILENT, -540, 360, 900, 2340, 9540
};

typedef struct Edit {
    ClEdit *e;
    TuiDlg *d;
    ClEvent ev;                 /* the days and times shown, if valid */
    GusRep rep;
    char *note;                 /* its text, NULL: not looked at */
    i32 other;                  /* a reminder that is not in the list */
    u8 odd;                     /* a rule that Cal does not know is kept */
    u8 allday;
    u8 filling;                 /* the fields are being set from here */
    char *people;               /* as note */
    char organizer[120];
    char zone[CL_ZONE_MAX];
} Edit;

/* The days and times a draft has. */
static void draft_times(const ClEdit *e, ClEvent *ev)
{
    char a[20], b[20];

    (void)rec_draft_get(e->draft, e->map->f[CF_START], a, sizeof a);
    (void)rec_draft_get(e->draft, e->map->f[CF_END], b, sizeof b);
    if (!cl_read_times(a, b, ev)) {
        ev->day = ev->last = cl_today();
        ev->from = CL_ALLDAY;
        ev->to = 1440;
    }
}

static const i32 *reminders(const Edit *x, u16 *n)
{
    *n = (u16)(x->allday ? GUS_COUNT(whole) : GUS_COUNT(timed));
    return x->allday ? whole : timed;
}

static void remind_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Edit *x = (const Edit *)ctx;
    u16 n;
    const i32 *list = reminders(x, &n);

    cl_remind_words(row < n ? list[row] : x->other, x->allday, buf, size);
}

static i32 remind_get(const Edit *x)
{
    u16 n, row = tui_dlg_get_sel(x->d, ID_CL_REMIND);
    const i32 *list = reminders(x, &n);

    return row < n ? list[row] : x->other;
}

static void remind_set(Edit *x, i32 v)
{
    u16 n, row;
    const i32 *list = reminders(x, &n);

    for (row = 0; row < n && list[row] != v; row++)
        ;
    if (row == n)
        x->other = v;
    tui_dlg_list(x->d, ID_CL_REMIND, (u16)(row == n ? n + 1 : n), remind_row,
                 x);
    tui_dlg_set_sel(x->d, ID_CL_REMIND, row);
}

static void cal_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Edit *x = (const Edit *)ctx;

    gus_fmt(buf, size, "%s %s", x->e->cal[row]->mark, x->e->cal[row]->title);
}

/* ---- rules ---- */

static void simple_rule(GusRep *r, int row)
{
    int i;

    (void)gus_rep_parse("FREQ=DAILY", r);
    r->week = (u8)tui_week_begin();
    if (row == R_DAILY)
        return;
    r->freq = row == R_MONTHLY ? GUS_REP_MONTHLY : row == R_YEARLY
        ? GUS_REP_YEARLY : GUS_REP_WEEKLY;
    r->every = (u16)(row == R_WEEKLY2 ? 2 : 1);
    if (row == R_WEEKDAYS)
        for (i = 1; i <= 5; i++)
            r->days[i] = GUS_REP_EACH;
}

/* The row that says what a rule is. */
static int rule_row(const GusRep *r)
{
    char text[160], other[40];
    GusRep s;
    int i;

    if (r->freq == GUS_REP_NONE)
        return R_NONE;
    (void)gus_rep_text(r, text, sizeof text);
    for (i = R_DAILY; i < R_OTHER; i++) {
        simple_rule(&s, i);
        s.week = r->week;
        (void)gus_rep_text(&s, other, sizeof other);
        if (strcmp(text, other) == 0)
            return i;
    }
    return R_OTHER;
}

static void repeat_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = tui_str(STR_CL_REPEATS);
    u16 n = 0;

    (void)ctx;
    for (; row > 0 && *s; s++)
        row = (u16)(row - (*s == '\n'));
    for (; s[n] && s[n] != '\n' && n + 1U < size; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

/* Shows the rule in the list and in words. */
static void show_rule(Edit *x)
{
    char buf[WORDS];
    int row = x->odd ? R_OTHER : rule_row(&x->rep);

    tui_dlg_set_sel(x->d, ID_CL_REPEAT, (u16)row);
    if (x->odd)
        gus_strlcpy(buf, tui_str(STR_CL_ODD_RULE), sizeof buf);
    else if (row == R_OTHER)
        cl_rule_words(&x->rep, x->ev.day, buf, sizeof buf);
    else
        buf[0] = 0;
    tui_dlg_set_text(x->d, ID_CL_WORDS, buf);
}

/* ---- days and times ---- */

static void show_times(Edit *x, int start, int end)
{
    char buf[12];
    i32 last = x->ev.last;
    int to = x->ev.to;

    x->filling = 1;
    if (!x->allday && to == 1440) {
        to = 0;
        last++;
    }
    if (start) {
        gus_date_text(buf, x->ev.day);
        tui_dlg_set_text(x->d, ID_CL_START, buf);
        cl_time(x->ev.from, buf);
        tui_dlg_set_text(x->d, ID_CL_START_T, x->allday ? "" : buf);
    }
    if (end) {
        gus_date_text(buf, last);
        tui_dlg_set_text(x->d, ID_CL_END, buf);
        cl_time(to, buf);
        tui_dlg_set_text(x->d, ID_CL_END_T, x->allday ? "" : buf);
    }
    x->filling = 0;
}

static int read_field(const Edit *x, int id, int type, i32 *v)
{
    char buf[16];

    tui_dlg_get_text(x->d, id, buf, sizeof buf);
    return cl_typed(type, buf, v);
}

/* The start was changed: the end moves with it. */
static void follow(Edit *x)
{
    i32 day, min = 0, len, end;

    if (x->filling || !read_field(x, ID_CL_START, REC_T_DATE, &day) ||
        (!x->allday && !read_field(x, ID_CL_START_T, REC_T_TIME, &min)))
        return;
    if (x->allday) {
        x->ev.last += day - x->ev.day;
        x->ev.day = day;
    } else {
        len = (x->ev.last - x->ev.day) * 1440 + x->ev.to - x->ev.from;
        end = day * 1440 + min + len;
        x->ev.day = day;
        x->ev.from = (i16)min;
        /* Days before 1970 have negative minutes. */
        x->ev.last = (end >= 0 ? end : end - 1439) / 1440;
        x->ev.to = (i16)(end - x->ev.last * 1440);
        if (x->ev.to == 0 && x->ev.last > day) {
            x->ev.last--;
            x->ev.to = 1440;
        }
    }
    show_times(x, 0, 1);
}

/* The end was changed: it counts if it is valid. */
static void take_end(Edit *x)
{
    i32 day, min = 0;

    if (x->filling || !read_field(x, ID_CL_END, REC_T_DATE, &day) ||
        (!x->allday && !read_field(x, ID_CL_END_T, REC_T_TIME, &min)) ||
        day < x->ev.day || (!x->allday && day == x->ev.day &&
                            min < x->ev.from))
        return;
    x->ev.last = day;
    if (!x->allday)
        x->ev.to = (i16)min;
    if (!x->allday && min == 0 && day > x->ev.day) {
        x->ev.last--;
        x->ev.to = 1440;
    }
}

static void set_allday(Edit *x, int on)
{
    i32 v = remind_get(x);

    x->allday = (u8)on;
    if (!on && x->ev.from < 0) {
        x->ev.from = 540;
        x->ev.to = 600;
    }
    tui_dlg_enable(x->d, ID_CL_START_T, !on);
    tui_dlg_enable(x->d, ID_CL_END_T, !on);
    show_times(x, 1, 1);
    remind_set(x, v == CL_SILENT ? v : on ? 360L : 15L);
}

static int bad(Edit *x, u16 text, int id)
{
    tui_msgbox(tui_str(STR_CL_EVENT), tui_str(text), TUI_MB_OK);
    tui_dlg_focus(x->d, id);
    return 1;
}

/* Reads the fields into x->ev. Returns 1 after a message. */
static int check_times(Edit *x)
{
    i32 day, last, from = 0, to = 0;

    if (!read_field(x, ID_CL_START, REC_T_DATE, &day))
        return bad(x, STR_CL_BAD_DATE, ID_CL_START);
    if (!x->allday && !read_field(x, ID_CL_START_T, REC_T_TIME, &from))
        return bad(x, STR_CL_BAD_TIME, ID_CL_START_T);
    if (!read_field(x, ID_CL_END, REC_T_DATE, &last))
        return bad(x, STR_CL_BAD_DATE, ID_CL_END);
    if (!x->allday && !read_field(x, ID_CL_END_T, REC_T_TIME, &to))
        return bad(x, STR_CL_BAD_TIME, ID_CL_END_T);
    if (last < day || (last == day && to < from))
        return bad(x, STR_CL_BAD_END, last < day ? ID_CL_END : ID_CL_END_T);
    x->ev.day = day;
    x->ev.last = last;
    x->ev.from = (i16)(x->allday ? CL_ALLDAY : (int)from);
    x->ev.to = (i16)(x->allday ? 1440 : (int)to);
    return 0;
}

/* Those who are invited see by the number that it is not the same any more. An
 * event that came from another organizer keeps his number, or his next change
 * would seem to be older than ours. */
static int next_seq(Edit *x)
{
    const u8 *f = x->e->map->f;
    char buf[16];
    ClEvent old;
    i32 seq = 0;

    if (rec_draft_get(x->e->draft, f[CF_PEOPLE], NULL, 0) == 0)
        return GE_OK;
    draft_times(x->e, &old);
    if (old.day == x->ev.day && old.last == x->ev.last &&
        old.from == x->ev.from && old.to == x->ev.to)
        return GE_OK;
    if (rec_draft_get(x->e->draft, f[CF_STAMP], NULL, 0) > 0 &&
        !cl_is_me(x->organizer))
        return GE_OK;
    (void)rec_draft_get(x->e->draft, f[CF_SEQ], buf, sizeof buf);
    (void)rec_num_parse(REC_T_INT, "", buf, &seq);
    gus_itoa(seq + 1, buf);
    return rec_draft_set(x->e->draft, f[CF_SEQ], buf);
}

/* Puts all values into the draft. */
static int store(Edit *x)
{
    RecDraft *r = x->e->draft;
    const u8 *f = x->e->map->f;
    char buf[160];
    i32 remind = remind_get(x);
    int rc = next_seq(x);

    if (rc == GE_OK)
        rc = cl_put_times(r, x->e->map, &x->ev);
    if (rc == GE_OK)
        rc = rec_draft_set(r, f[CF_ZONE], x->allday ? "" : x->zone);
    if (rc == GE_OK && x->people != NULL)
        rc = rec_draft_set(r, f[CF_PEOPLE], x->people);
    if (rc == GE_OK && x->people != NULL)
        rc = rec_draft_set(r, f[CF_ORGANIZER], x->organizer);
    tui_dlg_get_text(x->d, ID_CL_TITLE, buf, sizeof buf);
    if (rc == GE_OK)
        rc = rec_draft_set(r, f[CF_TITLE], buf);
    tui_dlg_get_text(x->d, ID_CL_PLACE, buf, sizeof buf);
    if (rc == GE_OK)
        rc = rec_draft_set(r, f[CF_PLACE], buf);
    if (rc == GE_OK && !x->odd) {
        (void)gus_rep_text(&x->rep, buf, sizeof buf);
        rc = rec_draft_set(r, f[CF_REPEAT], buf);
    }
    buf[0] = 0;
    if (remind != CL_SILENT)
        gus_itoa(remind, buf);
    if (rc == GE_OK)
        rc = rec_draft_set(r, f[CF_REMIND], buf);
    if (rc == GE_OK)
        rc = rec_draft_set(r, f[CF_PRIVATE],
                           tui_dlg_get_check(x->d, ID_CL_PRIVATE) ? "1" : "");
    if (rc == GE_OK && x->note != NULL)
        rc = rec_draft_set(r, f[CF_NOTE], x->note);
    if (x->e->may_move)
        x->e->to = (u8)tui_dlg_get_sel(x->d, ID_CL_CAL);
    return rc;
}

static void edit_note(Edit *x)
{
    char head[40];

    if (x->note == NULL) {
        x->note = (char *)mem_palloc(REC_TEXT_MAX + 1);
        if (x->note == NULL) {
            tui_error(tui_str(STR_CL_EVENT), GE_NOMEM);
            return;
        }
        (void)rec_draft_get(x->e->draft, x->e->map->f[CF_NOTE], x->note,
                            REC_TEXT_MAX + 1);
    }
    gus_strlcpy(head, tui_str(STR_CL_NOTES), sizeof head);
    (void)rec_memo_edit(head, x->note, REC_TEXT_MAX + 1);
}

static void edit_people(Edit *x)
{
    if (x->people == NULL) {
        x->people = (char *)mem_palloc(REC_TEXT_MAX + 1);
        if (x->people == NULL) {
            tui_error(tui_str(STR_CL_EVENT), GE_NOMEM);
            return;
        }
        (void)rec_draft_get(x->e->draft, x->e->map->f[CF_PEOPLE], x->people,
                            REC_TEXT_MAX + 1);
        (void)rec_draft_get(x->e->draft, x->e->map->f[CF_ORGANIZER],
                            x->organizer, sizeof x->organizer);
    }
    (void)cl_people_run(x->people, x->organizer, sizeof x->organizer);
}

static void show_zone(const Edit *x)
{
    char name[CL_ZONE_MAX], buf[CL_ZONE_MAX + 40];

    buf[0] = 0;
    cl_zone_name(x->zone, name, sizeof name);
    if (name[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_CL_IN_ZONE), name);
    tui_dlg_set_text(x->d, ID_CL_ZONE_T, buf);
}

/* A date from the month window. */
static void pick_date(Edit *x, int id)
{
    char buf[12];
    i32 day = id == ID_CL_START ? x->ev.day : x->ev.last;

    if (!tui_date_pick(NULL, &day))
        return;
    gus_date_text(buf, day);
    tui_dlg_set_text(x->d, id, buf);
    if (id == ID_CL_START)
        follow(x);
    else
        take_end(x);
}

static void fill(Edit *x)
{
    const ClEdit *e = x->e;
    const u8 *f = e->map->f;
    char buf[160];
    i32 remind = CL_SILENT;

    (void)rec_draft_get(e->draft, f[CF_TITLE], buf, sizeof buf);
    tui_dlg_set_text(x->d, ID_CL_TITLE, buf);
    (void)rec_draft_get(e->draft, f[CF_PLACE], buf, sizeof buf);
    tui_dlg_set_text(x->d, ID_CL_PLACE, buf);
    if (rec_draft_get(e->draft, f[CF_REPEAT], buf, sizeof buf) > 0)
        x->odd = (u8)(gus_rep_parse(buf, &x->rep) != GE_OK);
    (void)rec_draft_get(e->draft, f[CF_REMIND], buf, sizeof buf);
    if (!rec_num_parse(REC_T_INT, "", buf, &remind))
        remind = CL_SILENT;
    tui_dlg_set_check(x->d, ID_CL_PRIVATE,
                      rec_draft_get(e->draft, f[CF_PRIVATE], buf,
                                    sizeof buf) > 0);
    tui_dlg_set_check(x->d, ID_CL_ALLDAY, x->allday);
    tui_dlg_enable(x->d, ID_CL_START_T, !x->allday);
    tui_dlg_enable(x->d, ID_CL_END_T, !x->allday);
    tui_dlg_list(x->d, ID_CL_REPEAT, R_ROWS, repeat_row, x);
    tui_dlg_enable(x->d, ID_CL_REPEAT, !e->once);
    tui_dlg_enable(x->d, ID_CL_RULE, !e->once);
    tui_dlg_list(x->d, ID_CL_CAL, e->ncal, cal_row, x);
    tui_dlg_set_sel(x->d, ID_CL_CAL, e->to);
    tui_dlg_enable(x->d, ID_CL_CAL, e->may_move);
    remind_set(x, remind);
    show_times(x, 1, 1);
    show_rule(x);
    (void)rec_draft_get(e->draft, f[CF_ZONE], x->zone, sizeof x->zone);
    show_zone(x);
}

/* Asks for a rule that is not in the list; then the list shows what it is, or
 * what it was. */
static void ask_rule(Edit *x)
{
    if (cl_repeat_run(&x->rep, x->ev.day) == IDOK)
        x->odd = 0;
    show_rule(x);
}

static void changed(Edit *x, int id)
{
    int row;

    switch (id) {
    case ID_CL_ALLDAY:
        set_allday(x, tui_dlg_get_check(x->d, ID_CL_ALLDAY));
        break;
    case ID_CL_START:
    case ID_CL_START_T:
        follow(x);
        break;
    case ID_CL_END:
    case ID_CL_END_T:
        take_end(x);
        break;
    case ID_CL_REPEAT:
        row = (int)tui_dlg_get_sel(x->d, ID_CL_REPEAT);
        if (row == R_OTHER) {
            ask_rule(x);
            break;
        }
        x->odd = 0;
        if (row == R_NONE)
            x->rep.freq = GUS_REP_NONE;
        else
            simple_rule(&x->rep, row);
        tui_dlg_set_text(x->d, ID_CL_WORDS, "");
        break;
    }
}

static int pressed(Edit *x, int id)
{
    int rc;

    switch (id) {
    case ID_CL_START_B:
        pick_date(x, ID_CL_START);
        return 1;
    case ID_CL_END_B:
        pick_date(x, ID_CL_END);
        return 1;
    case ID_CL_NOTE:
        edit_note(x);
        return 1;
    case ID_CL_PEOPLE:
        edit_people(x);
        return 1;
#ifdef GUS_FULL
    case ID_CL_ZONE:
        if (cl_zone_run(x->zone, sizeof x->zone) == IDOK)
            show_zone(x);
        return 1;
#endif
    case ID_CL_RULE:
        ask_rule(x);
        return 1;
    case IDOK:
        if (check_times(x))
            return 1;
        rc = store(x);
        if (rc == GE_OK)
            return 0;
        tui_error(tui_str(STR_CL_EVENT), rc);
        return 1;
    }
    return 0;
}

static int edit_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Edit *x = (Edit *)ctx;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        fill(x);
    } else if (msg == TUI_DM_CHANGE) {
        changed(x, id);
    } else if (msg == TUI_DM_BUTTON) {
        return pressed(x, id);
    }
    return 0;
}

int cl_edit_run(ClEdit *e)
{
    const char *topic;
    Edit *x = (Edit *)mem_pcalloc(sizeof *x);
    TuiDlg *d = x != NULL ? tui_dlg_create(DLG_CL_EVENT, edit_proc, x) : NULL;
    int id = IDCANCEL;

    if (d == NULL) {
        tui_error(tui_str(STR_CL_EVENT), GE_NOMEM);
    } else {
        x->e = e;
        draft_times(e, &x->ev);
        x->allday = (u8)(x->ev.from < 0);
        if (e->fresh)
            tui_dlg_title(d, tui_str(STR_CL_NEW_EVENT));
        topic = tui_help_context("cal.edit");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        tui_dlg_free(d);
        mem_pfree(x->note);
        mem_pfree(x->people);
    }
    mem_pfree(x);
    return id;
}

/* ================= how it repeats ================= */

/* Rows of the list of days of a month. */
enum { M_DAY, M_NTH, M_LAST_WDAY, M_LAST, M_KEEP, M_ROWS };

typedef struct Rule {
    TuiDlg *d;
    GusRep *rep;                /* the result */
    GusRep old;
    i32 start;
    int day, wday, nth, month;  /* of the start */
    u8 keep;                    /* days of a month that only the text of the
                                 * rule can say: they can be kept */
} Rule;

static const u16 freq_id[] = {
    ID_CL_DAILY, ID_CL_WEEKLY, ID_CL_MONTHLY, ID_CL_YEARLY
};
static const u16 wday_id[] = {
    ID_CL_D0, ID_CL_D1, ID_CL_D2, ID_CL_D3, ID_CL_D4, ID_CL_D5, ID_CL_D6
};

static int freq_of(const Rule *x)
{
    int id = tui_dlg_get_radio(x->d, ID_CL_DAILY), i;

    for (i = 0; i < 3 && (int)freq_id[i] != id; i++)
        ;
    return i + GUS_REP_DAILY;
}

/* The days of the month as row `row` says. */
static void month_rule(const Rule *x, int row, GusRep *r)
{
    memset(r->days, 0, sizeof r->days);
    r->mdays = r->mdays_back = 0;
    r->months = 0;
    r->pos = 0;
    switch (row) {
    case M_NTH:
        r->days[x->wday] = GUS_REP_NTH(x->nth);
        break;
    case M_LAST_WDAY:
        r->days[x->wday] = GUS_REP_LAST(1);
        break;
    case M_LAST:
        r->mdays_back = 2;
        break;
    case M_KEEP:
        memcpy(r->days, x->old.days, sizeof r->days);
        r->mdays = x->old.mdays;
        r->mdays_back = x->old.mdays_back;
        r->pos = x->old.pos;
        r->months = x->old.months;
        return;
    }
    if (r->freq == GUS_REP_YEARLY && row != M_DAY)
        r->months = (u16)(1U << x->month);
}

static void month_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Rule *x = (const Rule *)ctx;
    char words[80];
    const char *on;
    GusRep r;
    u16 n;

    if (row == M_DAY) {
        gus_fmt(buf, size, tui_str(STR_CL_SAME_DAY), x->day);
        return;
    }
    r = x->old;
    r.freq = GUS_REP_MONTHLY;
    r.every = 1;
    r.count = 0;
    r.until = GUS_DAY_NONE;
    month_rule(x, (int)row, &r);
    r.months = 0;
    cl_rule_words(&r, x->start, words, sizeof words);
    /* Only what follows "every month on". */
    n = (u16)strlen(tui_str(STR_CL_ON));
    on = gus_strstr(words, tui_str(STR_CL_ON), 0);
    gus_strlcpy(buf, on != NULL ? on + n + 1 : words, size);
}

/* Shows what goes with the period chosen. */
static void enable(const Rule *x)
{
    int f = freq_of(x), end = tui_dlg_get_radio(x->d, ID_CL_NEVER);
    u16 i;

    for (i = 0; i < GUS_COUNT(wday_id); i++)
        tui_dlg_enable(x->d, wday_id[i], f == GUS_REP_WEEKLY);
    tui_dlg_enable(x->d, ID_CL_MDAY, f >= GUS_REP_MONTHLY);
    tui_dlg_enable(x->d, ID_CL_UNTIL_D, end == ID_CL_UNTIL);
    tui_dlg_enable(x->d, ID_CL_TIMES_N, end == ID_CL_TIMES);
}

static void rule_fill(Rule *x)
{
    const GusRep *r = &x->old;
    const int f = r->freq == GUS_REP_NONE ? GUS_REP_WEEKLY : (int)r->freq;
    char buf[12];
    int row, w, any = 0;
    u16 i;
    GusRep t;

    tui_dlg_set_radio(x->d, freq_id[f - 1]);
    tui_dlg_set_num(x->d, ID_CL_EVERY, r->freq ? (i32)r->every : 1L);
    for (i = 0; i < 7; i++)
        any |= r->days[i] != 0;
    /* From Sunday on: in this order each finds a letter that is free. */
    for (w = 0; w < 7; w++) {
        i = (u16)((w + 7 - tui_week_begin()) % 7);
        tui_wday_name(w, buf, 4);
        tui_dlg_mark(x->d, wday_id[i], buf);
        tui_dlg_set_check(x->d, wday_id[i], f == GUS_REP_WEEKLY && any
                          ? r->days[w] != 0 : w == x->wday);
    }
    row = M_DAY;
    if (f >= GUS_REP_MONTHLY && (any || r->mdays | r->mdays_back ||
                                 r->months)) {
        t = *r;
        for (row = M_NTH; row < M_KEEP; row++) {
            month_rule(x, row, &t);
            if (t.mdays == r->mdays && t.mdays_back == r->mdays_back &&
                t.pos == r->pos && t.months == r->months &&
                memcmp(t.days, r->days, sizeof t.days) == 0)
                break;
        }
        x->keep = (u8)(row == M_KEEP);
    }
    tui_dlg_list(x->d, ID_CL_MDAY, (u16)(x->keep ? M_ROWS : M_KEEP),
                 month_row, x);
    tui_dlg_set_sel(x->d, ID_CL_MDAY, (u16)row);
    tui_dlg_set_radio(x->d, r->freq && r->until != GUS_DAY_NONE ? ID_CL_UNTIL
                      : r->count ? ID_CL_TIMES : ID_CL_NEVER);
    if (r->freq && r->until != GUS_DAY_NONE) {
        gus_date_text(buf, r->until);
        tui_dlg_set_text(x->d, ID_CL_UNTIL_D, buf);
    }
    if (r->count)
        tui_dlg_set_num(x->d, ID_CL_TIMES_N, (i32)r->count);
    enable(x);
}

static int rule_bad(const Rule *x, u16 text, int id)
{
    tui_msgbox(tui_str(STR_CL_REPEAT), tui_str(text), TUI_MB_OK);
    tui_dlg_focus(x->d, id);
    return 1;
}

/* Makes the rule of the controls. Returns 1 after a message. */
static int rule_take(Rule *x)
{
    GusRep r = x->old;
    char buf[16];
    i32 n;
    int end = tui_dlg_get_radio(x->d, ID_CL_NEVER), i, w, only = 1;

    r.freq = (u8)freq_of(x);
    r.week = (u8)(x->old.freq ? (int)x->old.week : tui_week_begin());
    if (!tui_dlg_get_num(x->d, ID_CL_EVERY, &n) || n < 1 || n > 999)
        return rule_bad(x, STR_CL_BAD_EVERY, ID_CL_EVERY);
    r.every = (u16)n;
    memset(r.days, 0, sizeof r.days);
    if (r.freq >= GUS_REP_MONTHLY) {
        month_rule(x, (int)tui_dlg_get_sel(x->d, ID_CL_MDAY), &r);
    } else {
        r.mdays = r.mdays_back = 0;
        r.months = 0;
        r.pos = 0;
    }
    if (r.freq == GUS_REP_WEEKLY) {
        for (i = 0; i < 7; i++) {
            w = (tui_week_begin() + i) % 7;
            if (tui_dlg_get_check(x->d, wday_id[i]))
                r.days[w] = GUS_REP_EACH;
            only &= (r.days[w] != 0) == (w == x->wday);
        }
        if (only)                       /* it follows the start, then */
            r.days[x->wday] = 0;
    }
    r.until = GUS_DAY_NONE;
    r.count = 0;
    if (end == ID_CL_UNTIL) {
        tui_dlg_get_text(x->d, ID_CL_UNTIL_D, buf, sizeof buf);
        if (!cl_typed(REC_T_DATE, buf, &r.until) || r.until < x->start)
            return rule_bad(x, STR_CL_BAD_UNTIL, ID_CL_UNTIL_D);
    } else if (end == ID_CL_TIMES) {
        if (!tui_dlg_get_num(x->d, ID_CL_TIMES_N, &n) || n < 1 || n > 9999)
            return rule_bad(x, STR_CL_BAD_TIMES, ID_CL_TIMES_N);
        r.count = (u16)n;
    }
    *x->rep = r;
    return 0;
}

static int rule_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Rule *x = (Rule *)ctx;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        rule_fill(x);
    } else if (msg == TUI_DM_CHANGE) {
        enable(x);
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        return rule_take(x);
    }
    return 0;
}

int cl_repeat_run(GusRep *r, i32 start)
{
    TuiDlg *d;
    Rule x;
    int y, id;

    memset(&x, 0, sizeof x);
    x.rep = r;
    x.old = *r;
    if (r->freq == GUS_REP_NONE) {
        (void)gus_rep_parse("FREQ=WEEKLY", &x.old);
        x.old.freq = GUS_REP_NONE;
    }
    x.start = start;
    gus_civil_from_days(start, &y, &x.month, &x.day);
    x.wday = gus_date_wday(start);
    x.nth = (x.day - 1) / 7 + 1;
    d = tui_dlg_create(DLG_CL_REPEAT, rule_proc, &x);
    if (d == NULL) {
        tui_error(tui_str(STR_CL_REPEAT), GE_NOMEM);
        return IDCANCEL;
    }
    id = tui_dlg_run(d);
    tui_dlg_free(d);
    return id;
}

/* ================= the calendars ================= */

typedef struct Cals {
    ClWin *w;
    TuiDlg *d;
    u8 changed;
} Cals;

static void cals_row(void *ctx, u16 row, char *buf, u16 size)
{
    const ClWin *w = ((const Cals *)ctx)->w;
    const ClCal *c = w->cal[row];

    gus_fmt(buf, size, "[%c] %s %-28s %s%s", w->hidden >> row & 1 ? ' ' : 'x',
            c->mark, c->title, os_path_base(doc_path(c->doc)),
            c->holidays ? tui_str(STR_CL_IS_HOLIDAYS) : "");
}

static void cals_refresh(Cals *x)
{
    u16 sel = tui_dlg_get_sel(x->d, ID_CL_CALS);

    tui_dlg_list(x->d, ID_CL_CALS, x->w->ncal, cals_row, x);
    tui_dlg_set_sel(x->d, ID_CL_CALS, sel);
}

/* Name and mark of a calendar. */
static void rename_cal(ClCal *c)
{
    TuiDlg *d = tui_dlg_create(DLG_CL_NAME, NULL, NULL);
    char title[28], mark[4];
    int rc;

    if (d == NULL)
        return;
    tui_dlg_set_text(d, ID_CL_NAME, c->title);
    tui_dlg_set_text(d, ID_CL_MARK, c->mark);
    if (tui_dlg_run(d) == IDOK) {
        tui_dlg_get_text(d, ID_CL_NAME, title, sizeof title);
        tui_dlg_get_text(d, ID_CL_MARK, mark, sizeof mark);
        doc_undo_break(c->doc);
        rc = strcmp(title, c->title) != 0
            ? rec_prop_set(c->doc, "title", title, 0) : GE_OK;
        if (rc == GE_OK && mark[0] != c->mark[0])
            rc = rec_prop_set(c->doc, "mark", mark, DOC_JOIN);
        (void)rec_book_did(c->book, rc);
    }
    tui_dlg_free(d);
}

/* A new file beside the user's calendars. */
static void new_cal(ClWin *w)
{
    char name[16], file[16], path[GUS_PATH_MAX];
    char title[40], label[40];
    OsStat st;
    u16 i, n = 0;
    ClCal *c;

    name[0] = 0;
    gus_strlcpy(title, tui_str(STR_CL_NEW_CAL), sizeof title);
    gus_strlcpy(label, tui_str(STR_CL_CAL_NAME), sizeof label);
    if (tui_prompt(title, label, name, sizeof name) != IDOK || name[0] == 0)
        return;
    /* A file name that all systems take. */
    for (i = 0; name[i] && n < 8; i++)
        if (gus_isalnum((u8)name[i]))
            file[n++] = (char)gus_tolower((u8)name[i]);
    file[n] = 0;
    gus_strlcat(file, ".grf", sizeof file);
    if (n == 0 || rec_default_path(path, sizeof path, file) != GE_OK ||
        os_stat(path, &st) == GE_OK) {
        tui_msgbox(title, tui_str(STR_CL_NAME_TAKEN), TUI_MB_OK);
        return;
    }
    if (cl_add_cal(w, path) != GE_OK)
        return;
    c = w->cal[w->ncal - 1];
    (void)rec_book_did(c->book, rec_prop_set(c->doc, "title", name, 0));
    (void)rec_book_did(c->book, doc_save(c->doc));
}

static int cals_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Cals *x = (Cals *)ctx;
    ClCal *c;
    u16 row;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        cals_refresh(x);
        tui_dlg_enable(d, ID_CL_CAL_NEW, x->w->own);
        return 0;
    }
    row = tui_dlg_get_sel(d, ID_CL_CALS);
    if (msg == TUI_DM_ACTIVATE ||
        (msg == TUI_DM_BUTTON && id == ID_CL_CAL_SHOW)) {
        x->w->hidden = (u8)(x->w->hidden ^ (1 << row));
        x->changed = 1;
        cals_refresh(x);
        return 1;
    }
    if (msg == TUI_DM_BUTTON && id == ID_CL_CAL_FREE) {
        c = x->w->cal[row];
        if (!c->link)
            (void)rec_book_did(c->book,
                               rec_prop_set(c->doc, "holidays",
                                            c->holidays ? "" : "1", 0));
        x->changed = 1;
        cals_refresh(x);
        return 1;
    }
    if (msg != TUI_DM_BUTTON || (id != ID_CL_CAL_NAME && id != ID_CL_CAL_NEW))
        return 0;
    if (id == ID_CL_CAL_NAME && x->w->cal[row]->link)
        return 1;                       /* its name is not the user's */
    if (id == ID_CL_CAL_NAME)
        rename_cal(x->w->cal[row]);
    else
        new_cal(x->w);
    x->changed = 1;
    cals_refresh(x);
    return 1;
}

void cl_cals_run(ClWin *w)
{
    TuiDlg *d;
    Cals x;

    memset(&x, 0, sizeof x);
    x.w = w;
    d = tui_dlg_create(DLG_CL_CALS, cals_proc, &x);
    if (d == NULL) {
        tui_error(tui_str(STR_CL_TITLE), GE_NOMEM);
        return;
    }
    (void)tui_dlg_run(d);
    tui_dlg_free(d);
    if (!x.changed)
        return;
    cl_hidden_put(w);
    w->stale = 1;
}
