/* plchart.c -- the time chart (PL-11): a line of text for each task.
 *
 *     ####          the days of a task; a done one is lighter
 *     *             a task with one date only
 *     +-->####      it begins after another, whose end is at the corner
 *     !####         it begins before the other has ended
 *     |             today */
#include "pl_int.h"
#include "gusdate.h"
#include "gusres.h"
#include <string.h>

const u8 pl_units[4] = { 1, 2, 7, 28 };

int pl_span(const RecSet *s, const PlMap *m, RecNo no, i32 *a, i32 *b)
{
    *a = pl_date(s, m, no, PF_START);
    *b = pl_date(s, m, no, PF_DUE);
    if (*a == PLAN_NO_DATE)
        *a = *b;
    if (*b == PLAN_NO_DATE || *b < *a)
        *b = *a;
    return *a != PLAN_NO_DATE;
}

/* The cell of a day: -1 left of the chart, scale->cells right of it. */
static int cell_of(const PlScale *c, i32 day)
{
    i32 n = day - c->from;

    if (n < 0)
        return -1;
    if (n >= (i32)c->cells * c->unit)
        return c->cells;
    return (int)((u16)n / c->unit);
}

static void fill(char *buf, int cells, int a, int b, int c)
{
    for (a = GUS_MAX(a, 0); a <= b && a < cells; a++)
        buf[a] = (char)c;
}

/* The way from the last of the tasks that must end before, to `at`, where
 * this one begins. */
static void lead(const RecSet *s, const PlMap *m, RecNo no, const PlScale *c,
                 i32 start, int at, int ascii, char *buf)
{
    char list[60];
    i32 a, b, end = PLAN_NO_DATE;
    int i, from;
    u32 id;
    RecNo k;

    if (rec_get(s, no, m->f[PF_AFTER], list, sizeof list) == 0)
        return;
    for (i = 0; (id = pl_after(list, i)) != 0; i++) {
        k = pl_find(s, id);
        if (k != REC_NONE && pl_span(s, m, k, &a, &b))
            end = GUS_MAX(end, b);
    }
    if (end == PLAN_NO_DATE)
        return;
    if (end >= start) {
        if (at > 0 && at <= (int)c->cells)
            buf[at - 1] = '!';
        return;
    }
    from = cell_of(c, end);
    if (at <= 0 || from >= at - 1)
        return;                         /* no room for it */
    fill(buf, c->cells, from, at - 2, ascii ? '-' : SG_HLINE);
    if (from >= 0)
        buf[from] = (char)(ascii ? '+' : SG_LLCORNER);
    if (at <= (int)c->cells)
        buf[at - 1] = (char)(ascii ? '>' : SG_RIGHT);
}

void pl_bar(const RecSet *s, const PlMap *m, RecNo no, const PlScale *c,
            i32 today, int ascii, char *buf)
{
    int done = pl_status(s, m, no) == PL_DONE, now, from, to;
    i32 a, b;

    memset(buf, ' ', c->cells);
    buf[c->cells] = 0;
    now = cell_of(c, today);
    if (now >= 0 && now < (int)c->cells)
        buf[now] = (char)(ascii ? '|' : SG_VLINE);
    if (!pl_span(s, m, no, &a, &b))
        return;
    from = cell_of(c, a);
    to = cell_of(c, b);
    lead(s, m, no, c, a, from, ascii, buf);
    if (to < 0)
        return;
    if (a == b && !done && c->unit == 1)
        fill(buf, c->cells, from, to, ascii ? '*' : SG_DIAMOND);
    else
        fill(buf, c->cells, from, to, ascii ? (done ? '=' : '#')
             : done ? SG_LSHADE : SG_BLOCK);
}

void pl_scale(const PlScale *c, char *buf)
{
    int i, y, m, d, last, n;
    char text[12];
    i32 day = c->from;

    memset(buf, ' ', c->cells);
    buf[c->cells] = 0;
    for (i = 0, last = 0; i < (int)c->cells; i++, day += c->unit) {
        if (i < last)
            continue;
        if (c->unit <= 2) {
            /* Mondays; with two days to a cell every other one. */
            for (n = 0; n < (int)c->unit && gus_date_wday(day + n) != 1; n++)
                ;
            if (n == (int)c->unit)
                continue;
            rec_num_text(REC_T_DATE, "", day + n, text, sizeof text);
            memmove(text, text + 5, 6);
        } else {
            /* The first cell with days of a new month, or year. */
            gus_civil_from_days(day + c->unit - 1, &y, &m, &d);
            if (d > (int)c->unit || (c->unit > 7 && m != 1))
                continue;
            gus_fmt(text, sizeof text, c->unit > 7 ? "%04d" : "%04d-%02d", y,
                    m);
        }
        n = (int)strlen(text);
        if (i + n > (int)c->cells)
            break;
        memcpy(buf + i, text, (u16)n);
        last = i + n + 1;
    }
}
