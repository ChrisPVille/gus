/* clfind.c -- finding an event by a part of its title, place or notes, for
 * the window and for other modules. What is still to come is listed first,
 * the next one at the top, and then what has passed, the latest first. */
#include "cal_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define SLICE_MS 12
#define SHOW_MS 700             /* between repaints of a list that grows */
#define HITS 200U

typedef struct Hit {
    i32 day;
    RecNo no;
    u8 cal;
} Hit;

typedef struct Find {
    TuiDlg *d;
    ClCal *const *cal;
    const char *text;           /* to begin with */
    u8 ncal, hidden;
    u8 busy, news;
    u8 c;
    RecNo no;                   /* looked at last */
    i32 today;
    u32 shown_at;
    u16 n;
    Hit *hit;                   /* HITS of them, in their order */
    char find[32];
} Find;

/* Whether day a is to be listed before b. */
static int before(const Find *x, i32 a, i32 b)
{
    if ((a >= x->today) != (b >= x->today))
        return a >= x->today;
    return a >= x->today ? a < b : a > b;
}

static void add(Find *x, RecNo no, i32 day)
{
    u16 lo = 0, hi = x->n, mid;

    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        if (before(x, day, x->hit[mid].day))
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    if (lo >= HITS)
        return;
    if (x->n < HITS)
        x->n++;
    memmove(x->hit + lo + 1, x->hit + lo,
            (u16)((x->n - 1 - lo) * sizeof(Hit)));
    x->hit[lo].day = day;
    x->hit[lo].no = no;
    x->hit[lo].cal = x->c;
    x->news = 1;
}

static int matches(const Find *x, const ClCal *c, RecNo no)
{
    u8 where[3];

    where[0] = c->map.f[CF_TITLE];
    where[1] = c->map.f[CF_PLACE];
    where[2] = c->map.f[CF_NOTE];
    return x->find[0] == 0 ||
        rec_contains(c->set, no, where, sizeof where, x->find);
}

static void show(Find *x)
{
    u16 sel = tui_dlg_get_sel(x->d, ID_CL_FIND_LIST);

    x->news = 0;
    x->shown_at = os_ticks();
    tui_dlg_list_from(x->d, ID_CL_FIND_LIST, x->n, 0);
    if (sel > 0 && sel < x->n)
        tui_dlg_set_sel(x->d, ID_CL_FIND_LIST, sel);
}

/* Goes on looking. */
static int find_idle(void *ctx)
{
    Find *x = (Find *)ctx;
    const u32 from = os_ticks();
    const ClCal *c;
    i32 day;

    while (x->busy && os_ticks() - from < SLICE_MS) {
        if (x->c >= x->ncal) {
            x->busy = 0;
            break;
        }
        c = x->cal[x->c];
        x->no = x->hidden >> x->c & 1 ? (RecNo)REC_NONE
            : rec_next(c->set, x->no);
        if (x->no == REC_NONE)
            x->c++;
        else if (matches(x, c, x->no) && cl_nearest(c, x->no, x->today, &day))
            add(x, x->no, day);
    }
    if (x->news && (!x->busy || os_ticks() - x->shown_at >= SHOW_MS))
        show(x);
    return x->busy;
}

static void begin(Find *x)
{
    tui_dlg_get_text(x->d, ID_CL_FIND_TEXT, x->find, sizeof x->find);
    x->n = 0;
    x->c = 0;
    x->no = REC_NONE;
    x->busy = x->news = 1;
    x->shown_at = os_ticks();
}

/* Date, time, title and place. */
static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Find *x = (const Find *)ctx;
    const Hit *h = &x->hit[row];
    const ClCal *c = x->cal[h->cal];
    char at[6];
    ClEvent e;
    u16 n;

    buf[0] = 0;
    if (row >= x->n || size < 24 || !cl_times(c, h->no, &e))
        return;
    (void)cl_here(c, h->no, &e, h->day);
    gus_date_text(buf, e.day);
    at[0] = 0;
    if (e.from >= 0)
        cl_time(e.from, at);
    n = gus_fmt(buf + 10, (u16)(size - 10), " %5s %s ", at,
                x->ncal > 1 ? c->mark : "");
    n = (u16)(n + 10);
    if (n >= size)
        return;
    n = (u16)(n + cl_get(c, h->no, CF_TITLE, buf + n, (u16)(size - n)));
    if (n + 4U < size &&
        cl_get(c, h->no, CF_PLACE, buf + n + 2, (u16)(size - n - 2)) > 0) {
        buf[n] = ',';
        buf[n + 1] = ' ';
    }
}

static int find_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Find *x = (Find *)ctx;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        tui_dlg_list(d, ID_CL_FIND_LIST, 0, row_text, x);
        tui_dlg_set_text(d, ID_CL_FIND_TEXT, x->text);
        begin(x);
    }
    if (msg == TUI_DM_CHANGE && id == ID_CL_FIND_TEXT)
        begin(x);
    if (msg == TUI_DM_BUTTON && id == IDOK) {
        /* Enter soon after the text means the first of all there are. */
        while (x->busy)
            (void)find_idle(x);
        if (x->n == 0) {
            scr_bell();
            return 1;
        }
    }
    return 0;
}

int cl_find_run(const char *title, const char *text, ClCal *const *cal,
                int ncal, int hidden, int *which, u32 *id, i32 *day)
{
    Find *x = (Find *)mem_pcalloc(sizeof *x);
    Hit *hit = (Hit *)mem_palloc((u16)((HITS + 1) * sizeof(Hit)));
    TuiDlg *d = NULL;
    u16 row;
    int ok = 0;

    if (x != NULL && hit != NULL) {
        x->cal = cal;
        x->ncal = (u8)ncal;
        x->hidden = (u8)hidden;
        x->hit = hit;
        x->text = text;
        x->today = tui_today();
        d = tui_dlg_create(DLG_CL_FIND, find_proc, x);
    }
    if (d == NULL) {
        tui_error(title, GE_NOMEM);
    } else {
        tui_dlg_title(d, title);
        tui_dlg_link(d, ID_CL_FIND_LIST);
        d->idle = find_idle;
        ok = tui_dlg_run(d) == IDOK;
        row = tui_dlg_get_sel(d, ID_CL_FIND_LIST);
        tui_dlg_free(d);
        ok = ok && row < x->n;
        if (ok) {
            *which = hit[row].cal;
            *id = rec_id(cal[hit[row].cal]->set, hit[row].no);
            *day = hit[row].day;
        }
    }
    mem_pfree(hit);
    mem_pfree(x);
    return ok;
}

int cal_pick(const char *title, CalChoice *out)
{
    ClCal *cal[CL_CALS];
    char head[40], name[80];
    int n, i, which = 0, ok = 0;
    const ClCal *c;
    ClEvent e;
    RecNo no;

    if (app_module_use(&cal_module) != GE_OK)
        return 0;
    gus_strlcpy(head, title != NULL ? title : tui_str(STR_CL_PICK),
                sizeof head);
    if (cl_own_cals(cal, &n, 1) == GE_OK)
        ok = cl_find_run(head, "", cal, n, cl_hidden_get(cal, n), &which,
                         &out->id, &out->day);
    if (ok) {
        c = cal[which];
        no = rec_find(c->set, out->id);
        ok = no != REC_NONE && cl_times(c, no, &e);
        if (ok) {
            (void)cl_get(c, no, CF_TITLE, name, sizeof name);
            gus_fmt(out->ref, sizeof out->ref, "%lu %s",
                    (unsigned long)out->id, name);
            gus_strlcpy(out->file, os_path_base(doc_path(c->doc)),
                        sizeof out->file);
            (void)cl_here(c, no, &e, out->day);
            out->day = e.day;
            out->last = e.last;
            out->from = e.from;
            out->to = e.to;
        }
    }
    for (i = 0; i < n; i++)
        cl_cal_release(cal[i]);
    return ok;
}
