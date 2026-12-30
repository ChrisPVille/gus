/* clfree.c -- working hours and holidays (CL-14), and the next time that is
 * free.
 *
 * Holidays are the all-day events of calendars that are marked as such. Cal
 * does not change those by accident; the user makes one from a list of rules,
 * fixed dates and the n-th weekday of a month, and may edit it. What moves with
 * Easter no rule of iCalendar can say: such days are entered by hand. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define AHEAD 366               /* days looked through */
#define PIECE 14                /* at a time */
#define SLICE_MS 40

void cl_work_hours(i16 *from, i16 *to)
{
    char buf[20], *dash;
    i32 a, b;

    gus_strlcpy(buf, app_setting("cal.hours", ""), sizeof buf);
    dash = strchr(buf, '-');
    if (dash != NULL)
        *dash++ = 0;
    if (dash == NULL || !cl_typed(REC_T_TIME, buf, &a) ||
        !cl_typed(REC_T_TIME, dash, &b) || a >= b) {
        a = 9 * 60;
        b = 17 * 60;
    }
    *from = (i16)a;
    *to = (i16)b;
}

int cl_work_day(i32 day)
{
    return strchr(app_setting("cal.workdays", "12345"),
                  '0' + gus_date_wday(day)) != NULL;
}

/* Whether a day among those gathered has an all-day event of a calendar of
 * holidays. */
static int is_holiday(const ClGather *g, int off)
{
    u16 i;

    if (off < 0 || off >= (int)g->days)
        return 0;
    for (i = g->head[off]; i != CL_NONE; i = g->item[i].next)
        if ((g->item[i].flags & CLI_ALL) && g->cal[g->item[i].cal]->holidays)
            return 1;
    return 0;
}

int cl_holiday(const ClWin *w, int off)
{
    return !w->g.busy && is_holiday(&w->g, off);
}

#ifdef GUS_FULL
/* ================= the next free time ================= */

/* A time of len minutes on a day, from `from` to `to`; -1: none. */
static int gap(const ClGather *g, int off, int from, int to, int len)
{
    const ClItem *t;
    u16 i;

    for (i = g->head[off]; i != CL_NONE; i = t->next) {
        t = &g->item[i];
        if ((t->flags & CLI_ALL) || t->from == t->to)
            continue;
        if ((int)t->from - from >= len)
            break;
        from = GUS_MAX(from, (int)t->to);
    }
    return to - from >= len ? from : -1;
}

int cl_free_find(ClCal *const *cal, int ncal, int hidden, int len, i32 *day,
                 int *from)
{
    ClGather *g = (ClGather *)mem_pcalloc(sizeof *g);
    int off, k, at, rc = GE_NOTFOUND;
    i16 a, b;

    if (g == NULL)
        return GE_NOMEM;
    cl_work_hours(&a, &b);
    *from = (*from + 14) / 15 * 15;
    for (k = 0; k < AHEAD && rc == GE_NOTFOUND; k += PIECE) {
        cl_gather_begin(g, cal, ncal, hidden, *day + k, PIECE);
        while (cl_gather_slice(g, SLICE_MS))
            if (tui_progress_update((u16)((long)k * 1000 / AHEAD)) != GE_OK) {
                rc = GE_CANCEL;
                break;
            }
        for (off = 0; off < PIECE && rc == GE_NOTFOUND; off++) {
            if (!cl_work_day(*day + k + off) || is_holiday(g, off))
                continue;
            at = gap(g, off, k + off == 0 ? GUS_MAX((int)a, *from) : (int)a,
                     b, len);
            if (at >= 0) {
                *day += k + off;
                *from = at;
                rc = GE_OK;
            }
        }
    }
    cl_gather_free(g);
    mem_pfree(g);
    return rc;
}

void cl_free_run(ClWin *w)
{
    static char text[6] = "60";
    char title[40], label[40];
    i32 day = GUS_MAX(w->day, w->today), len;
    u32 now;
    int from = 0, rc;

    gus_strlcpy(title, tui_str(STR_CL_FREE), sizeof title);
    gus_strlcpy(label, tui_str(STR_CL_FREE_LEN), sizeof label);
    if (tui_prompt(title, label, text, sizeof text) != IDOK)
        return;
    if (gus_atoi(text, &len) != (int)strlen(text) || len < 1 || len > 1440) {
        tui_msgbox(title, tui_str(STR_CL_BAD_LEN), TUI_MB_OK);
        gus_strlcpy(text, "60", sizeof text);
        return;
    }
    if (day == w->today) {
        now = os_time();
        now = (now + (u32)os_tz_offset(now)) / 60;
        from = (int)(cl_from_system((i32)now) % 1440);
    }
    tui_progress_begin(title, tui_str(STR_CL_FREE_LOOK));
    rc = cl_free_find(w->cal, w->ncal, w->hidden, (int)len, &day, &from);
    tui_progress_end();
    if (rc == GE_OK) {
        cl_go(w, day);
        cl_new_at(w, from, (int)len);
    } else if (rc == GE_NOTFOUND) {
        tui_msgbox(title, tui_str(STR_CL_NO_FREE), TUI_MB_OK);
    } else if (rc != GE_CANCEL) {
        tui_error(title, rc);
    }
}

/* ================= making holidays ================= */

/* Line i of a text; 0: there are not so many. */
static int line(const char *s, int i, char *buf, u16 size)
{
    u16 n = 0;

    for (; i > 0 && *s; s++)
        i -= *s == '\n';
    if (*s == 0)
        return 0;
    for (; s[n] && s[n] != '\n' && n + 1U < size; n++)
        buf[n] = s[n];
    buf[n] = 0;
    return 1;
}

/* "07-04 Name" or "11.4.4 Name": the fourth Thursday of November; week 5 is the
 * last one. Gives the first date in 2020 and the rule. */
static int read_rule(const char *s, i32 *day, char *rule, u16 size)
{
    static const char days[] = "SUMOTUWETHFRSA";
    i32 v[3];
    int i, n = 0;

    for (i = 0; i < 3; i++) {
        n = gus_atoi(s, &v[i]);
        if (n == 0)
            return 0;
        s += n;
        if (*s != (i == 0 && s[0] == '-' ? '-' : '.'))
            break;
        if (i < 2 && *s == '-') {
            if (gus_atoi(s + 1, &v[1]) == 0 || v[0] < 1 || v[0] > 12 ||
                v[1] < 1 || v[1] > 31)
                return 0;
            *day = gus_days_from_civil(2020, (int)v[0], (int)v[1]);
            gus_strlcpy(rule, "FREQ=YEARLY", size);
            return 1;
        }
        s++;
    }
    if (i != 2 || v[0] < 1 || v[0] > 12 || v[1] < 1 || v[1] > 5 || v[2] < 0 ||
        v[2] > 6)
        return 0;
    n = v[1] == 5 ? -1 : (int)v[1];
    *day = gus_date_nth(2020, (int)v[0], (int)v[2], n);
    gus_fmt(rule, size, "FREQ=YEARLY;BYMONTH=%d;BYDAY=%d%c%c", (int)v[0], n,
            days[2 * v[2]], days[2 * v[2] + 1]);
    return 1;
}

int cl_holidays_make(ClCal *c, const char *rules)
{
    char buf[80], rule[60], date[12];
    const char *name;
    RecDraft *r;
    i32 day;
    int i, rc = rec_prop_set(c->doc, "holidays", "1", 0);

    for (i = 0; rc == GE_OK && line(rules, i, buf, sizeof buf); i++) {
        name = strchr(buf, ' ');
        if (name == NULL || !read_rule(buf, &day, rule, sizeof rule))
            continue;
        rc = rec_draft_new(&r, c->set, REC_NONE);
        if (rc != GE_OK)
            break;
        gus_date_text(date, day);
        rc = rec_draft_set(r, c->map.f[CF_START], date);
        if (rc == GE_OK)
            rc = rec_draft_set(r, c->map.f[CF_REPEAT], rule);
        if (rc == GE_OK)
            rc = rec_draft_set(r, c->map.f[CF_TITLE], name + 1);
        if (rc == GE_OK)
            rc = rec_draft_commit(c->doc, r, DOC_JOIN, NULL);
        rec_draft_free(r);
    }
    return rc;
}

#define SETS 4

void cl_holidays_run(ClWin *w)
{
    static const u16 rules[SETS] = {
        STR_CL_H_US, STR_CL_H_UK, STR_CL_H_DE, STR_CL_H_OWN
    };
    static const char *const file[SETS] = {
        "hol-us.grf", "hol-uk.grf", "hol-de.grf", "holidays.grf"
    };
    const char *item[SETS];
    char name[SETS][40], title[40], path[GUS_PATH_MAX], *text;
    OsStat st;
    ClCal *c;
    int i, rc;

    for (i = 0; i < SETS; i++) {
        (void)line(tui_str(STR_CL_H_SETS), i, name[i], sizeof name[i]);
        item[i] = name[i];
    }
    gus_strlcpy(title, tui_str(STR_CL_ADD_HOLIDAYS), sizeof title);
    i = tui_pick(title, item, SETS, 0);
    if (i < 0)
        return;
    if (rec_default_path(path, sizeof path, file[i]) != GE_OK ||
        os_stat(path, &st) == GE_OK) {
        tui_msgbox(title, tui_str(STR_CL_HAVE_HOLIDAYS), TUI_MB_OK);
        return;
    }
    if (cl_add_cal(w, path) != GE_OK)
        return;
    c = w->cal[w->ncal - 1];
    text = (char *)mem_palloc(1200);
    rc = text != NULL ? GE_OK : GE_NOMEM;
    if (rc == GE_OK) {
        gus_strlcpy(text, tui_str(rules[i]), 1200);
        rc = cl_holidays_make(c, text);
    }
    name[i][27] = 0;
    if (rc == GE_OK)
        rc = rec_prop_set(c->doc, "title", name[i], DOC_JOIN);
    if (rec_book_did(c->book, rc) == GE_OK)
        rc = rec_book_did(c->book, doc_save(c->doc));
    mem_pfree(text);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_CL_HOLIDAYS_MADE), os_path_base(path));
}
#endif
