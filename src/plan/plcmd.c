/* plcmd.c -- the commands of a window of Plan. */
#include "pl_int.h"
#include "gusdate.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

static RecNo here(PlWin *w)
{
    return rec_list_at(pl_list(w));
}

/* The outline, ready. */
static RecView *tree_of(PlWin *w)
{
    rec_view_finish(w->tree);
    return w->tree;
}

int pl_ready(PlWin *w)
{
    RecView *v = w->tree;
    int i = -1, ok = 1;
    u16 n = 0;

    /* The first pass is over at once if there is nothing to do. */
    for (; i < PL_VIEWS(w->show.mode); i++) {
        v = i < 0 ? w->tree : w->view[i];
        while (ok && v != NULL && rec_view_busy(v)) {
            if (n++ == 0)
                tui_progress_begin(os_path_base(doc_path(w->book->doc)),
                                   tui_str(STR_PL_READING));
            (void)rec_view_slice(v, 15);
            /* How much there is, is not known: the bar fills again. */
            ok = tui_progress_update((u16)(n * 10 % 1000)) == GE_OK;
        }
    }
    if (n > 0)
        tui_progress_end();
    return ok;
}

/* ================= choosing from a few ================= */

/* Asks for one of the lines of buf, which is cut up. -1: none. */
static int pick(u16 title, char *buf, int sel)
{
    const char *item[42];
    int n = 0;

    while (*buf && n < (int)GUS_COUNT(item)) {
        item[n++] = buf;
        while (*buf && *buf != '\n')
            buf++;
        if (*buf)
            *buf++ = 0;
    }
    return tui_pick(tui_str(title), item, n, sel);
}

static void pick_mode(PlWin *w, u16 title, u16 lines, u8 *value)
{
    char buf[120];
    int i;

    gus_strlcpy(buf, tui_str(lines), sizeof buf);
    i = pick(title, buf, *value);
    if (i < 0)
        return;
    *value = (u8)i;
    pl_show(w);
}

/* Puts a name into the lines of buf, in the order of the alphabet, if it is
 * not there. */
static void add_name(char *buf, u16 size, const char *name)
{
    u16 n = (u16)strlen(name), all = (u16)strlen(buf), k;
    char *p = buf;
    int c = 1;

    while (*p) {
        for (k = 0; p[k] != '\n'; k++)
            ;
        c = gus_strnicmp(p, name, GUS_MAX(k, n));
        if (k == n && gus_strnicmp(p, name, n) == 0)
            return;
        if (k < n && gus_strnicmp(p, name, k) == 0)
            c = -1;
        if (c > 0)
            break;
        p += k + 1;
    }
    if (all + n + 2U > size)
        return;
    memmove(p + n + 1, p, (u16)(all - (p - buf) + 1));
    memcpy(p, name, n);
    p[n] = '\n';
}

/* The values of a field met lately, as they are stored: most tasks have one of
 * a few. */
#define SEEN 32
#define SEEN_MAX 23
typedef struct Seen {
    u8 n;
    u8 text[SEEN_MAX];
} Seen;

/* Whether the value was met before; else it is from now on. */
static int met(Seen *t, const u8 *p, u16 n)
{
    if (n > SEEN_MAX)
        return 0;
    t += (p[0] * 5U + p[n - 1] + p[n / 2] * 3U + n) & (SEEN - 1);
    if (t->n == n && memcmp(t->text, p, n) == 0)
        return 1;
    t->n = (u8)n;
    memcpy(t->text, p, n);
    return 0;
}

/* Choosing one of the lists or tags in use. The dialog comes with those of the
 * first tasks; the others are looked for while it waits for a key. */
#define NAMES_MAX 1000          /* bytes of all names */
#define NAMES_FIRST 64          /* tasks looked at before it is shown, */
#define NAMES_STEP 40           /* and in a slice */
typedef struct Names {
    const RecSet *s;
    TuiDlg *d;
    int f;
    RecNo no;                   /* the last one looked at */
    u8 done;
    u16 rows;
    char buf[NAMES_MAX];        /* a line each, the first is "any" */
    Seen seen[SEEN];
} Names;

/* Adds the names of a task. The first line stays where it is. */
static void names_of(Names *t, RecNo no)
{
    char all[160], *p, *q, *rest;
    const u8 *rec, *raw;
    u16 n;
    MemH h;
    int known;

    rec = rec_lock(t->s, no, &n, &h);
    raw = rec_col(rec, rec + n, t->f, &n);
    known = n == 0 || met(t->seen, raw, n);
    mem_unlock(h);
    if (known)
        return;
    rest = strchr(t->buf, '\n') + 1;
    rec_get(t->s, no, t->f, all, sizeof all);
    for (p = all; *p; p = q) {
        for (q = p; *q && *q != ','; q++)
            ;
        if (*q)
            *q++ = 0;
        if (*p)
            add_name(rest, (u16)(NAMES_MAX - (rest - t->buf)), p);
    }
}

/* Looks at the next n tasks. Returns 1 if there are more rows than before. */
static int look_on(Names *t, u16 n)
{
    const char *p;
    u16 was = t->rows;

    for (; n > 0 && !t->done; n--) {
        t->no = rec_next(t->s, t->no);
        if (t->no == REC_NONE)
            t->done = 1;
        else
            names_of(t, t->no);
    }
    for (t->rows = 0, p = t->buf; *p; p++)
        t->rows = (u16)(t->rows + (*p == '\n'));
    return t->rows != was;
}

static void name_at(const Names *t, u16 row, char *buf, u16 size)
{
    const char *p = t->buf;
    u16 n = 0;

    for (; row > 0 && *p; p++)
        row = (u16)(row - (*p == '\n'));
    while (p[n] && p[n] != '\n' && n < size - 1) {
        buf[n] = p[n];
        n++;
    }
    buf[n] = 0;
}

static void name_row(void *ctx, u16 row, char *buf, u16 size)
{
    name_at((const Names *)ctx, row, buf, size);
}

static void more_names(Names *t, u16 n)
{
    if (!look_on(t, n))
        return;
    tui_dlg_list_more(t->d, ID_PICK_LIST, t->rows);
    tui_dlg_refresh(t->d, ID_PICK_LIST);
}

static int names_idle(void *ctx)
{
    Names *t = (Names *)ctx;

    if (t->done)
        return 0;
    more_names(t, NAMES_STEP);
    return 1;
}

/* Who moves about in the list counts rows: all of them must be there. */
static int names_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Names *t = (Names *)ctx;

    (void)d;
    if (msg == TUI_DM_CHANGE && id == ID_PICK_LIST && !t->done)
        more_names(t, REC_NONE);
    return 0;
}

static void pick_name(PlWin *w, u16 title, int f, char *name)
{
    Names *t = (Names *)mem_pcalloc(sizeof *t);
    TuiDlg *d = t != NULL ? tui_dlg_create(DLG_PICK, names_proc, t) : NULL;
    const int wide = PL_NAME + 2, high = GUS_MIN(10, scr_rows() - 9);
    u16 row;

    if (d == NULL) {
        (void)rec_book_did(w->book, GE_NOMEM);
        mem_pfree(t);
        return;
    }
    t->s = w->book->set;
    t->d = d;
    t->f = w->map.f[f];
    t->no = REC_NONE;
    gus_strlcpy(t->buf, tui_str(STR_PL_ANY), NAMES_MAX / 2);
    gus_strlcat(t->buf, "\n", NAMES_MAX);
    (void)look_on(t, NAMES_FIRST);
    tui_dlg_title(d, tui_str(title));
    tui_dlg_size(d, wide + 6, high + 5);
    tui_dlg_place(d, ID_PICK_LIST, 2, 1, wide, high);
    tui_dlg_place(d, IDOK, 2 + (wide - 22) / 2, high + 2, 10, 1);
    tui_dlg_place(d, IDCANCEL, 14 + (wide - 22) / 2, high + 2, 10, 1);
    tui_dlg_list(d, ID_PICK_LIST, t->rows, name_row, t);
    d->idle = names_idle;
    if (tui_dlg_run(d) == IDOK) {
        row = tui_dlg_get_sel(d, ID_PICK_LIST);
        name[0] = 0;
        if (row > 0)
            name_at(t, row, name, PL_NAME);
        tui_dlg_free(d);
        pl_show(w);
    } else {
        tui_dlg_free(d);
    }
    mem_pfree(t);
}

/* ================= tasks ================= */

static int new_task(PlWin *w, const char *text, int sub)
{
    PlQuick *q;
    RecNo no = here(w);
    u32 near_id = rec_id(w->book->set, no), id = 0;
    PlanTask t;
    int rc = GE_NOMEM, where = PL_LAST;

    rec_make_room(w->book->set);
    q = (PlQuick *)mem_palloc(sizeof *q);
    if (q != NULL && !pl_ask(q, text, sub ? STR_PL_NEW_SUB
                             : STR_PL_NEW_TASK)) {
        mem_pfree(q);
        return GE_CANCEL;
    }
    if (sub)
        where = PL_UNDER;
    else if (w->show.mode == PL_OUTLINE || w->show.mode == PL_CHART)
        where = PL_AFTER;
    if (q != NULL) {
        memset(&t, 0, sizeof t);
        t.title = q->title;
        /* It belongs to what is shown. */
        t.list = q->list[0] ? q->list : w->show.list;
        t.tags = q->tags[0] ? q->tags : w->show.tag;
        t.due = q->due;
        t.prio = q->prio;
        rc = pl_add(w->book->doc, w->tree, &w->map, &t, where, near_id, &id);
        if (rc == GE_OK && !sub && w->show.mode == PL_BOARD &&
            w->col != PL_TODO && w->col != PL_DONE)
            rc = rec_set_num(w->book->doc, id, w->map.f[PF_STATUS], w->col,
                             DOC_JOIN);
    }
    if (rec_book_did(w->book, rc) == GE_OK) {
        pl_seek(w, id);
        if (q->odd[0])
            tui_status_msgf(tui_str(STR_PL_NO_DATE), q->odd);
    }
    mem_pfree(q);
    return rc;
}

/* What happened when a task was done: it may have left the list at once. */
static void say_done(const PlWin *w, u32 id, const PlDone *r)
{
    char day[12], title[32];

    if (r->what == 1)
        return;                         /* it is to be done again */
    title[0] = 0;
    rec_get(w->book->set, pl_find(w->book->set, id), w->map.f[PF_TITLE], title,
            sizeof title);
    if (r->what == 2) {
        gus_date_text(day, r->next);
        app_undo_msgf(tui_str(STR_PL_AGAIN), title, day);
    } else if (r->others > 0) {
        app_undo_msgf(tui_str(STR_PL_DONE_ALL), title, (unsigned)r->others);
    } else {
        app_undo_msgf(tui_str(STR_PL_DONE_ONE), title);
    }
}

static void toggle_done(PlWin *w, RecNo no, int flags)
{
    PlDone r;
    const u32 id = rec_id(w->book->set, no);
    int rc = pl_done(w->book->doc, w->tree, &w->map, id, flags, &r);

    if (rec_book_did(w->book, rc) == GE_OK)
        say_done(w, id, &r);
}

/* Refuses a form without a title, or with dates the wrong way round. */
static int check(void *ctx, RecDraft *r)
{
    const PlWin *w = (const PlWin *)ctx;
    char a[12], b[12];
    u16 msg = 0;

    if (rec_draft_get(r, w->map.f[PF_TITLE], a, sizeof a) == 0)
        msg = STR_PL_NO_TITLE;
    else if (rec_draft_get(r, w->map.f[PF_START], a, sizeof a) > 0 &&
             rec_draft_get(r, w->map.f[PF_DUE], b, sizeof b) > 0 &&
             strcmp(a, b) > 0)
        msg = STR_PL_BAD_SPAN;
    if (msg != 0)
        tui_msgbox(tui_str(STR_PL_TASK), tui_str(msg), TUI_MB_OK);
    return msg == 0;
}

void pl_edit(PlWin *w, RecNo no)
{
    static const u8 fields[] = {
        PF_TITLE, PF_STATUS, PF_PRIO, PF_START, PF_DUE, PF_LIST, PF_TAGS,
        PF_REPEAT, PF_EVERY, PF_UNTIL, PF_REMIND, PF_SOURCE, PF_NOTE
    };
    const RecSet *s = w->book->set;
    u8 show[GUS_COUNT(fields)];
    char was[12], now[12];
    u32 id = rec_id(s, no);
    RecDraft *r;
    RecForm f;
    u32 rev = doc_revision(w->book->doc);
    int rc, ok = 0, done = 0;
    u16 i;

    if (no == REC_NONE)
        return;
    if (doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return;
    }
    rc = rec_draft_new(&r, s, no);
    if (rc != GE_OK) {
        (void)rec_book_did(w->book, rc);
        return;
    }
    for (i = 0; i < GUS_COUNT(fields); i++)
        show[i] = w->map.f[fields[i]];
    memset(&f, 0, sizeof f);
    f.title = tui_str(STR_PL_TASK);
    f.topic = "plan.edit";
    f.fields = show;
    f.nfields = (u8)GUS_COUNT(fields);
    f.first = show[0];
    f.ctx = w;
    f.check = check;
    f.doc = w->book->doc;
    if (rec_form_run(&f, r) == IDOK) {
        ok = 1;
        /* Being done is more than a status. */
        rec_get(s, no, w->map.f[PF_STATUS], was, sizeof was);
        rec_draft_get(r, w->map.f[PF_STATUS], now, sizeof now);
        done = (strcmp(was, "done") == 0) != (strcmp(now, "done") == 0);
        if (done)
            rc = rec_draft_set(r, w->map.f[PF_STATUS], was);
        if (rc == GE_OK)
            rc = pl_tidy(r, &w->map, s, no);
        if (rc == GE_OK)
            rc = rec_draft_commit(w->book->doc, r, 0, NULL);
    }
    rec_draft_free(r);
    if (rec_book_did(w->book, rc) != GE_OK || !ok)
        return;
    if (done)
        toggle_done(w, no,
                    doc_revision(w->book->doc) != rev ? DOC_JOIN : 0);
    pl_seek(w, id);
}

static void edit_notes(PlWin *w, RecNo no)
{
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    int rc = GE_OK, f = w->map.f[PF_NOTE];

    if (text == NULL) {
        rc = GE_NOMEM;
    } else {
        rec_get(w->book->set, no, f, text, REC_TEXT_MAX + 1);
        if (rec_memo_edit(rec_field_info(w->book->set, f)->label, text,
                          REC_TEXT_MAX + 1) == IDOK)
            rc = rec_set(w->book->doc, rec_id(w->book->set, no), f, text, 0);
    }
    mem_pfree(text);
    (void)rec_book_did(w->book, rc);
}

static void delete_task(PlWin *w, RecNo no)
{
    char name[60];
    u16 gone;
    int rc;

    rec_get(w->book->set, no, w->map.f[PF_TITLE], name, sizeof name);
    rc = pl_delete(w->book->doc, w->tree, &w->map, rec_id(w->book->set, no),
                   &gone);
    if (rec_book_did(w->book, rc) != GE_OK)
        return;
    if (gone > 1)
        app_undo_msgf(tui_str(STR_PL_DELETED_N), name, (unsigned)(gone - 1));
    else
        app_undo_msgf(tui_str(STR_PL_DELETED), name);
}

static int put_day(RecDraft *r, const PlWin *w, int f, i32 day)
{
    char buf[12];

    gus_date_text(buf, day);
    return rec_draft_set(r, w->map.f[f], buf);
}

/* Moves a task by some days; one without dates becomes due on `day`. */
static void move_days(PlWin *w, RecNo no, i32 days, i32 day)
{
    const RecSet *s = w->book->set;
    i32 start = pl_date(s, &w->map, no, PF_START);
    i32 due = pl_date(s, &w->map, no, PF_DUE);
    RecDraft *r;
    int rc = rec_draft_new(&r, s, no);

    if (rc != GE_OK) {
        (void)rec_book_did(w->book, rc);
        return;
    }
    if (start != PLAN_NO_DATE)
        rc = put_day(r, w, PF_START, start + days);
    if (rc == GE_OK && due != PLAN_NO_DATE)
        rc = put_day(r, w, PF_DUE, due + days);
    if (rc == GE_OK && start == PLAN_NO_DATE && due == PLAN_NO_DATE)
        rc = put_day(r, w, PF_DUE, day);
    if (rc == GE_OK)
        rc = pl_tidy(r, &w->map, s, no);
    if (rc == GE_OK)
        rc = rec_draft_commit(w->book->doc, r, 0, NULL);
    rec_draft_free(r);
    (void)rec_book_did(w->book, rc);
}

static void choose_due(PlWin *w, RecNo no)
{
    const RecSet *s = w->book->set;
    i32 due = pl_date(s, &w->map, no, PF_DUE), day = due;
    i32 start = pl_date(s, &w->map, no, PF_START);
    RecDraft *r;
    int rc;

    if (due == PLAN_NO_DATE)
        day = GUS_DAY_NONE;
    if (!tui_date_pick(tui_str(STR_PL_DUE), &day))
        return;
    if (due != PLAN_NO_DATE && start != PLAN_NO_DATE) {
        move_days(w, no, day - due, day);   /* it takes as long as before */
        return;
    }
    rc = rec_draft_new(&r, s, no);
    if (rc == GE_OK) {
        rc = put_day(r, w, PF_DUE, day);
        if (rc == GE_OK && start != PLAN_NO_DATE && start > day)
            rc = put_day(r, w, PF_START, day);
        if (rc == GE_OK)
            rc = pl_tidy(r, &w->map, s, no);
        if (rc == GE_OK)
            rc = rec_draft_commit(w->book->doc, r, 0, NULL);
        rec_draft_free(r);
    }
    (void)rec_book_did(w->book, rc);
}

/* Ctrl and an arrow: the outline, the column of the board, or the dates. */
static void move(PlWin *w, RecNo no, u16 cmd)
{
    int how = cmd == CMD_PLAN_UP ? PL_UP : cmd == CMD_PLAN_DOWN ? PL_DOWN
        : cmd == CMD_PLAN_LEFT ? PL_OUT : PL_IN;
    int mode = w->show.mode, rc, to;
    u32 id = rec_id(w->book->set, no);

    if (mode == PL_LIST || (mode == PL_BOARD && how <= PL_DOWN)) {
        tui_status_msg(tui_str(STR_PL_NOT_SORTED));
        return;
    }
    if (mode == PL_CHART && how >= PL_IN) {
        to = how == PL_IN ? (int)w->scale.unit : -(int)w->scale.unit;
        move_days(w, no, to, w->show.today);
        return;
    }
    if (mode == PL_BOARD) {
        to = pl_status(w->book->set, &w->map, no) + (how == PL_IN ? 1 : -1);
        if (to < 0 || to > PL_DONE) {
            tui_status_msg(tui_str(STR_PL_NOWHERE));
            return;
        }
        if (to == PL_DONE) {
            toggle_done(w, no, 0);
        } else {
            rc = rec_set_num(w->book->doc, id, w->map.f[PF_STATUS], to, 0);
            if (rc == GE_OK && to == PL_WAITING && how == PL_OUT)
                rc = rec_set(w->book->doc, id, w->map.f[PF_DONE], "",
                             DOC_JOIN);
            (void)rec_book_did(w->book, rc);
        }
        pl_seek(w, id);                 /* the highlight goes with it */
        return;
    }
    rc = pl_move(w->book->doc, w->tree, &w->map, id, how, w->view[0]);
    if (rc == GE_NOTFOUND)
        tui_status_msg(tui_str(STR_PL_NOWHERE));
    else
        (void)rec_book_did(w->book, rc);
}

static void go_source(PlWin *w, RecNo no)
{
    char path[APP_LINK_MAX];
#ifdef GUS_FULL
    AppLink *l;
#endif
    OsStat st;
    const u16 n = rec_get(w->book->set, no, w->map.f[PF_SOURCE], path,
                          sizeof path);

    if (n == 0) {
        tui_status_msg(tui_str(STR_PL_NO_SOURCE));
        return;
    }
#ifdef GUS_FULL
    l = (AppLink *)mem_palloc(sizeof *l);
    if (l != NULL && app_link_parse(l, path, (u16)strlen(path))) {
        (void)app_link_go(l, doc_path(w->book->doc));
        mem_pfree(l);
        return;
    }
    mem_pfree(l);
#endif
    if (os_stat(path, &st) != GE_OK)
        tui_msgbox(tui_str(STR_PL_TASK), path, TUI_MB_OK);
    else
        (void)app_open(path);
}

#ifdef GUS_FULL
/* The position of a task in a link is its id. */
static void copy_link(const PlWin *w, RecNo no)
{
    char id[12], title[APP_LABEL_MAX];

    gus_utoa(rec_id(w->book->set, no), id);
    rec_get(w->book->set, no, w->map.f[PF_TITLE], title, sizeof title);
    (void)app_link_copy(doc_path(w->book->doc), id, title);
}
#endif

/* ================= time ================= */

static void clock(PlWin *w, RecNo no)
{
    i32 min;
    int rc = pl_clock_toggle(w->book->doc, &w->map, rec_id(w->book->set, no),
                             &min);

    if (rec_book_did(w->book, rc) != GE_OK)
        return;
    if (min < 0)
        tui_status_msg(tui_str(STR_PL_CLOCK_ON));
    else
        tui_status_msgf(tui_str(STR_PL_CLOCK_OFF), (long)(min / 60),
                        (long)(min % 60));
    w->due = 1;
}

/* Keeps the dialog until time and date can be read. */
static int log_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    i32 *v = (i32 *)ctx;
    char buf[20];

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_PL_LOG_TIME, buf, sizeof buf);
    if (!pl_minutes_typed(buf, &v[0])) {
        tui_msgbox(tui_str(STR_PL_TASK), tui_str(STR_PL_BAD_TIME), TUI_MB_OK);
        tui_dlg_focus(d, ID_PL_LOG_TIME);
        return 1;
    }
    tui_dlg_get_text(d, ID_PL_LOG_DATE, buf, sizeof buf);
    if (!pl_day_typed(buf, pl_today(), &v[1])) {
        scr_bell();
        tui_dlg_focus(d, ID_PL_LOG_DATE);
        return 1;
    }
    return 0;
}

static void log_time(PlWin *w, RecNo no)
{
    i32 v[2];                   /* minutes, day */
    TuiDlg *d = tui_dlg_create(DLG_PL_LOG, log_proc, v);
    const char *topic;
    char buf[82];
    int id;

    if (d == NULL) {
        (void)rec_book_did(w->book, GE_NOMEM);
        return;
    }
    gus_date_text(buf, pl_today());
    tui_dlg_set_text(d, ID_PL_LOG_DATE, buf);
    topic = tui_help_context("plan.time");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_PL_LOG_WHAT, buf, sizeof buf);
    tui_dlg_free(d);
    if (id == IDOK)
        (void)rec_book_did(w->book,
                           pl_log_add(w->book->doc, &w->map,
                                      rec_id(w->book->set, no), v[1], v[0],
                                      buf, 0));
}

/* ================= dependencies ================= */

typedef struct Pick {
    TuiDlg *d;
    PlWin *w;
    RecView *view;
    u32 id;                     /* the task that depends on others */
    u8 changed;
} Pick;

/* 1 if a list of ids has this one; *at and *n are where. */
static int has_id(const char *list, u32 id, u16 *at, u16 *n)
{
    const char *p = list, *end;
    u32 v;

    for (; *p; p = *end ? end + 1 : end) {
        end = strchr(p, ',');
        if (end == NULL)
            end = p + strlen(p);
        v = pl_after(p, 0);
        *at = (u16)(p - list);
        *n = (u16)(end - p);
        if (v == id)
            return 1;
    }
    return 0;
}

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Pick *p = (const Pick *)ctx;
    const RecSet *s = p->w->book->set;
    RecNo no = rec_view_at(p->view, row);
    char list[120];
    u16 at, n;

    rec_get(s, pl_find(s, p->id), p->w->map.f[PF_AFTER], list, sizeof list);
    gus_strlcpy(buf, has_id(list, rec_id(s, no), &at, &n) ? "* " : "  ",
                size);
    if (no != REC_NONE)
        (void)pl_head(s, &p->w->map, no, 1, buf + 2, (u16)(size - 2));
}

static void on_view(void *ctx, RecView *v, int what, u16 row)
{
    (void)v;
    (void)what;
    (void)row;
    ((Pick *)ctx)->changed = 1;
}

static int pick_idle(void *ctx)
{
    Pick *p = (Pick *)ctx;
    int more = rec_view_busy(p->view) && rec_view_slice(p->view, 10);

    if (p->changed && !more) {
        p->changed = 0;
        tui_dlg_list_more(p->d, ID_PL_PICK_LIST, rec_view_count(p->view));
        tui_dlg_refresh(p->d, ID_PL_PICK_LIST);
    }
    return more;
}

/* The task in this row must be done before, or need not any more. */
static void toggle(Pick *p, RecNo no)
{
    const RecSet *s = p->w->book->set;
    int f = p->w->map.f[PF_AFTER], rc;
    u32 id = rec_id(s, no);
    char list[120], name[60];
    u16 at, n;

    rec_get(s, pl_find(s, p->id), f, list, sizeof list);
    if (has_id(list, id, &at, &n)) {
        if (list[at + n] == ',')
            n++;
        else if (at > 0) {
            at--;                       /* the last one: the comma before */
            n++;
        }
        memmove(list + at, list + at + n, strlen(list + at + n) + 1);
    } else if (pl_depends(s, &p->w->map, id, p->id)) {
        rec_get(s, no, p->w->map.f[PF_TITLE], name, sizeof name);
        tui_msgboxf(tui_str(STR_PL_TASK), TUI_MB_OK, tui_str(STR_PL_CIRCLE),
                    name);
        return;
    } else {
        at = (u16)strlen(list);
        if (at + 12U > sizeof list) {
            scr_bell();
            return;
        }
        gus_fmt(list + at, (u16)(sizeof list - at), "%s%lu",
                at > 0 ? "," : "", (unsigned long)id);
    }
    rc = rec_set(p->w->book->doc, p->id, f, list, 0);
    (void)rec_book_did(p->w->book, rc);
    tui_dlg_refresh(p->d, ID_PL_PICK_LIST);
}

static int pick_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Pick *p = (Pick *)ctx;
    char text[PL_NAME];
    RecFilter f;
    RecNo no;

    if (msg == TUI_DM_INIT) {
        tui_dlg_list(d, ID_PL_PICK_LIST, rec_view_count(p->view), row_text,
                     p);
        p->changed = 1;
    } else if (msg == TUI_DM_CHANGE && id == ID_PL_PICK_FIND) {
        tui_dlg_get_text(d, ID_PL_PICK_FIND, text, sizeof text);
        memset(&f, 0, sizeof f);
        if (text[0])
            rec_filter_add(&f, REC_HAS, p->w->map.f[PF_TITLE], text);
        (void)rec_view_filter(p->view, &f);
        tui_dlg_set_sel(d, ID_PL_PICK_LIST, 0);
        p->changed = 1;
    } else if (msg == TUI_DM_ACTIVATE ||
               (msg == TUI_DM_BUTTON && id == IDOK)) {
        /* Enter may come before the row it means. */
        (void)rec_view_wait(p->view, tui_dlg_get_sel(d, ID_PL_PICK_LIST));
        no = rec_view_at(p->view, tui_dlg_get_sel(d, ID_PL_PICK_LIST));
        if (no == REC_NONE)
            scr_bell();
        else
            toggle(p, no);
        return 1;
    }
    return 0;
}

static void depends(PlWin *w, RecNo no)
{
    const char *topic;
    Pick p;
    int rc;

    memset(&p, 0, sizeof p);
    p.w = w;
    p.id = rec_id(w->book->set, no);
    rc = rec_view_new(&p.view, w->book->set, NULL);
    if (rc == GE_OK) {
        rec_view_notify(p.view, on_view, &p);
        p.d = tui_dlg_create(DLG_PL_PICK, pick_proc, &p);
        if (p.d == NULL)
            rc = GE_NOMEM;
    }
    if (rc == GE_OK) {
        p.d->idle = pick_idle;
        tui_dlg_link(p.d, ID_PL_PICK_LIST);
        topic = tui_help_context("plan.depends");
        (void)tui_dlg_run(p.d);
        tui_help_context(topic);
        tui_dlg_free(p.d);
    }
    rec_view_free(p.view);
    (void)rec_book_did(w->book, rc);
}

/* ---- the schedule ---- */

int pl_sched_idle(PlWin *w)
{
    int rc = pl_sched_slice(w->job);
    u16 moved, circle;

    if (rc == 1)
        return 1;
    pl_sched_result(w->job, &moved, &circle);
    pl_sched_free(w->job);
    w->job = NULL;
    if (rc != GE_OK)
        tui_error(tui_str(STR_PL_CANNOT_MOVE), rc);
    else if (circle > 0)
        app_undo_msgf(tui_str(STR_PL_MOVED_BUT), (unsigned)moved,
                        (unsigned)circle);
    else
        app_undo_msgf(tui_str(STR_PL_MOVED), (unsigned)moved);
    return 1;
}

/* ================= files ================= */

static void import(PlWin *w)
{
    char *const path = (char *)app_kept(KEPT_PLAN_IN, GUS_PATH_MAX, tui_str(STR_PL_IMPORT));
    u16 added = 0, unknown = 0;
    OsFile f;
    int rc, fmt;

    if (path == NULL)
        return;
    if (path[0] == 0)
        gus_strlcpy(path, app_start_dir(), GUS_PATH_MAX);
    if (tui_file_dialog(tui_str(STR_PL_IMPORT), path, GUS_PATH_MAX, "ics;csv",
                        TUI_FD_OPEN) != IDOK)
        return;
    fmt = pl_format(os_path_ext(path));
    f = os_open(path, OS_RD);
    rc = (int)f;
    if (f >= 0) {
        rc = fmt == PL_F_CSV || fmt == PL_F_ICS
            ? pl_import(w->book->doc, f, fmt, 1, &added, &unknown)
            : GE_UNSUPPORTED;
        os_close(f);
    }
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_PL_CANNOT_IMPORT), rc);
    if (unknown > 0)
        app_notifyf(tui_str(STR_PL_IMPORTED_BUT), (unsigned)added,
                        (unsigned)unknown);
    else if (added > 0)
        app_notifyf(tui_str(STR_PL_IMPORTED), (unsigned)added);
    app_import_tags();
}

/* Closes a file just written, and removes it if that went wrong. */
static int close_file(OsFile f, const char *path, int rc)
{
    int rc2 = os_close_sync(f);

    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    return rc;
}

/* Writes what is shown. */
static void export(PlWin *w)
{
    char *const path = (char *)app_kept(KEPT_PLAN_OUT, GUS_PATH_MAX, tui_str(STR_PL_EXPORT));
    static u8 last;
    TuiExport x;
    OsFile f;
    int rc;

    if (path == NULL)
        return;
    if (path[0] == 0)
        (void)os_path_join(path, GUS_PATH_MAX, app_start_dir(),
                           tui_str(STR_PL_EXPORT_NAME));
    memset(&x, 0, sizeof x);
    x.title = STR_PL_EXPORT;
    x.types = STR_PL_X_TYPES;
    x.type = last;
    if (tui_export_dialog(&x, path, GUS_PATH_MAX) != IDOK)
        return;
    last = (u8)x.type;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    rc = (int)f;
    if (f >= 0)
        rc = close_file(f, path,
                        pl_export(w->book->doc, &w->show, f, x.ext, 1));
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_PL_EXPORTED), os_path_base(path));
    else if (rc != GE_CANCEL)
        tui_error(tui_str(STR_PL_CANNOT_EXPORT), rc);
}

/* The time log as a table, which Calc then shows (PL-13). */
static void export_log(PlWin *w)
{
    char path[GUS_PATH_MAX];
    TuiExport x;
    const GusModule *calc = app_module("calc");
    OsFile f;
    int rc;

    (void)os_path_join(path, sizeof path, app_start_dir(),
                       tui_str(STR_PL_LOG_NAME));
    memset(&x, 0, sizeof x);
    x.title = STR_PL_TIMELOG;
    x.types = STR_PL_LOG_TYPES;
    if (tui_export_dialog(&x, path, sizeof path) != IDOK)
        return;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    rc = (int)f;
    if (f >= 0)
        rc = close_file(f, path, pl_export(w->book->doc, &w->show, f, "log",
                                           1));
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_PL_CANNOT_EXPORT), rc);
    else if (rc == GE_OK && calc != NULL)
        (void)app_open_in(calc, path);
}

static void new_plan(void)
{
    char path[GUS_PATH_MAX];

    if (rec_default_path(path, sizeof path, tui_str(STR_PL_NEW_FILE)) !=
        GE_OK ||
        tui_file_dialog(tui_str(STR_PL_NEW_PLAN), path, sizeof path, "grf",
                        TUI_FD_SAVE) != IDOK)
        return;
    (void)pl_open(path);
}

/* ================= the view ================= */

static void set_mode(PlWin *w, int mode)
{
    if (mode == (int)w->show.mode)
        return;
    /* Bars look for the tasks they come after, wherever they are. */
    if (mode == PL_CHART && !pl_ready(w))
        return;
    w->show.mode = (u8)mode;
    w->finding = 0;
    pl_show(w);
}

static void show_all(PlWin *w)
{
    w->show.find[0] = w->show.list[0] = w->show.tag[0] = 0;
    w->show.scope = PL_OPEN;
    w->finding = 0;
    pl_show(w);
}

static void find(PlWin *w, const TuiArg *arg)
{
    if (arg != NULL && arg->str != NULL) {
        gus_strlcpy(w->show.find, arg->str, sizeof w->show.find);
        pl_show(w);
        return;
    }
    w->finding = 1;
    pl_hint(w);
    pl_damage_head(w);
    pl_put_cursor(w);
}

/* Repaints the bars and the scale. */
static void damage_chart(PlWin *w)
{
    int n = w->scale.cells;

    tui_win_invalidate(w->win, tui_win_width(w->win) - n, 1, n, 0);
}

/* Left and right without Ctrl. */
static int sideways(PlWin *w, int right)
{
    i32 days = (i32)w->scale.unit * GUS_MAX((int)w->scale.cells / 4, 1);

    if (w->show.mode == PL_CHART) {
        w->scale.from += right ? days : -days;
        damage_chart(w);
    } else if (w->show.mode == PL_BOARD) {
        if (right ? w->col == PL_DONE : w->col == 0)
            return GE_OK;
        pl_set_col(w, right ? w->col + 1 : w->col - 1);
        w->due = 1;
        pl_put_cursor(w);
    } else {
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

static void zoom(PlWin *w, int out)
{
    i32 middle = w->scale.from + (i32)w->scale.unit * (w->scale.cells / 4);
    int i;

    for (i = 0; i < (int)GUS_COUNT(pl_units) - 1 &&
         pl_units[i] != w->scale.unit; i++)
        ;
    i += out ? 1 : -1;
    if (i < 0 || i >= (int)GUS_COUNT(pl_units))
        return;
    w->scale.unit = pl_units[i];
    w->scale.from = gus_date_week(middle - (i32)w->scale.unit *
                                  (w->scale.cells / 4), 1);
    damage_chart(w);
}

/* ================= dispatch ================= */

/* Commands on the highlighted task; the first of them change it. */
static int about_task(u16 cmd)
{
    switch (cmd) {
    case CMD_PLAN_SUB:
    case CMD_PLAN_EDIT:
    case CMD_PLAN_DONE:
    case CMD_PLAN_DUE:
    case CMD_PLAN_NOTES:
    case CMD_PLAN_DELETE:
    case CMD_PLAN_LEFT:
    case CMD_PLAN_RIGHT:
    case CMD_PLAN_UP:
    case CMD_PLAN_DOWN:
    case CMD_PLAN_AFTER:
    case CMD_PLAN_CLOCK:
    case CMD_PLAN_LOG:
        return 2;
    case CMD_PLAN_SOURCE:
    case CMD_LINK_COPY:
        return 1;
    }
    return 0;
}

static int on_task(PlWin *w, u16 cmd, const TuiArg *arg)
{
    int what = about_task(cmd);
    RecNo no;

    if (what == 0)
        return GE_UNSUPPORTED;
    /* What was typed may have found nothing yet. */
    no = w->show.find[0] ? rec_list_wait(pl_list(w)) : here(w);
    if (no != REC_NONE) {
        if (!pl_ready(w))               /* the row, not one on the way */
            return GE_OK;
        (void)rec_list_idle(pl_list(w));
        no = here(w);
    }
    /* A key that comes before the first task is on the screen cannot mean the
     * one that is highlighted then. */
    if (no == REC_NONE) {
        scr_bell();
        return GE_OK;
    }
    if (what == 2 && doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return GE_OK;
    }
    (void)tree_of(w);
    switch (cmd) {
    case CMD_PLAN_SUB:
        (void)new_task(w, arg != NULL ? arg->str : NULL, 1);
        break;
    case CMD_PLAN_EDIT:
        pl_edit(w, no);
        break;
    case CMD_PLAN_DONE:
        toggle_done(w, no, 0);
        break;
    case CMD_PLAN_DUE:
        choose_due(w, no);
        break;
    case CMD_PLAN_NOTES:
        edit_notes(w, no);
        break;
    case CMD_PLAN_DELETE:
        delete_task(w, no);
        break;
    case CMD_PLAN_AFTER:
        depends(w, no);
        break;
    case CMD_PLAN_CLOCK:
        clock(w, no);
        break;
    case CMD_PLAN_LOG:
        log_time(w, no);
        break;
    case CMD_PLAN_SOURCE:
        go_source(w, no);
        break;
#ifdef GUS_FULL
    case CMD_LINK_COPY:
        copy_link(w, no);
        break;
#endif
    default:
        move(w, no, cmd);
        break;
    }
    return GE_OK;
}

static int on_view_cmd(PlWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_PLAN_LIST:
        set_mode(w, PL_LIST);
        break;
    case CMD_PLAN_OUTLINE:
        set_mode(w, PL_OUTLINE);
        break;
    case CMD_PLAN_BOARD:
        set_mode(w, PL_BOARD);
        break;
    case CMD_PLAN_CHART:
        set_mode(w, PL_CHART);
        break;
    case CMD_PLAN_SCOPE:
        pick_mode(w, STR_PL_SHOW, STR_PL_SCOPES, &w->show.scope);
        break;
    case CMD_PLAN_SORT:
        pick_mode(w, STR_PL_SORT, STR_PL_SORTS, &w->show.sort);
        break;
    case CMD_PLAN_GROUP:
        pick_mode(w, STR_PL_GROUP, STR_PL_GROUPS, &w->show.group);
        break;
    case CMD_PLAN_LISTS:
        pick_name(w, STR_PL_PICK_LIST, PF_LIST, w->show.list);
        break;
    case CMD_PLAN_TAGS:
        pick_name(w, STR_PL_PICK_TAG, PF_TAGS, w->show.tag);
        break;
    case CMD_PLAN_ALL:
        show_all(w);
        break;
    case CMD_PLAN_FIND:
        find(w, arg);
        break;
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
        return sideways(w, cmd == CMD_EDIT_RIGHT);
    case CMD_PLAN_ZOOMIN:
    case CMD_PLAN_ZOOMOUT:
        zoom(w, cmd == CMD_PLAN_ZOOMOUT);
        break;
    case CMD_PLAN_TODAY:
        w->scale.from = gus_date_week(pl_today(), 1) -
            (w->scale.unit < 7 ? 7 : 28);
        set_mode(w, PL_CHART);
        damage_chart(w);
        break;
    case CMD_VIEW_NEWWINDOW:
        w->book->uses++;
        (void)pl_new_window(w->book, &w->show);
        app_view_msg(w->book->doc, w->win);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

static int on_file(PlWin *w, u16 cmd, const TuiArg *arg)
{
    u32 id;
    int rc;

    switch (cmd) {
    case CMD_PLAN_NEW:
    case CMD_PLAN_IMPORT:
    case CMD_PLAN_SCHEDULE:
        if (doc_read_only(w->book->doc)) {
            (void)rec_book_did(w->book, GE_PERM);
            break;
        }
        if (!pl_ready(w))
            break;
        if (cmd == CMD_PLAN_NEW) {
            (void)new_task(w, arg != NULL ? arg->str : NULL, 0);
        } else if (cmd == CMD_PLAN_IMPORT) {
            import(w);
        } else if (w->job == NULL) {
            rc = pl_sched_new(&w->job, w->book->doc, &w->map);
            (void)rec_book_did(w->book, rc);
        }
        break;
    case CMD_PLAN_EXPORT:
        if (pl_ready(w))
            export(w);
        break;
    case CMD_PLAN_TIMELOG:
        if (pl_ready(w))
            export_log(w);
        break;
    case CMD_FILE_NEW:
        new_plan();
        break;
    case CMD_FILE_SAVE:
        (void)rec_book_save(w->book);
        w->due = 1;
        break;
    case CMD_FILE_TITLE:
        if (app_doc_title_ask(w->book->doc) == GE_OK)
            rec_book_caption(w->book, w->win);
        break;
    case CMD_FILE_SAVEAS:
        (void)rec_book_save_as(w->book);
        rec_book_caption(w->book, w->win);
        w->due = 1;
        break;
    case CMD_FILE_CLOSE:
        tui_win_close(w->win);
        break;
#ifdef GUS_FULL
    case CMD_FILE_PRINT:
        if (pl_ready(w))
            pl_print_dialog(w->book->set, &w->show);
        break;
#endif
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
        id = rec_book_undo(w->book, cmd == CMD_EDIT_REDO);
        pl_seek(w, id);
        (void)rec_list_show(pl_list(w), id);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

int pl_command(PlWin *w, u16 cmd, const TuiArg *arg)
{
    int rc = on_task(w, cmd, arg);

    if (rc == GE_UNSUPPORTED)
        rc = on_view_cmd(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = on_file(w, cmd, arg);
    return rc;
}

/* A command that is in effect. */
static int checked(const PlWin *w, u16 cmd)
{
    switch (cmd) {
    case CMD_PLAN_LIST:
        return w->show.mode == PL_LIST;
    case CMD_PLAN_OUTLINE:
        return w->show.mode == PL_OUTLINE;
    case CMD_PLAN_BOARD:
        return w->show.mode == PL_BOARD;
    case CMD_PLAN_CHART:
        return w->show.mode == PL_CHART;
    case CMD_PLAN_LISTS:
        return w->show.list[0] != 0;
    case CMD_PLAN_TAGS:
        return w->show.tag[0] != 0;
    case CMD_PLAN_FIND:
        return w->show.find[0] != 0;
    }
    return 0;
}

u8 pl_state(PlWin *w, u16 cmd)
{
    const Doc *d = w->book->doc;
    int what = about_task(cmd), on = 1;

    if (what)
        on = here(w) != REC_NONE && (what == 1 || !doc_read_only(d));
    else switch (cmd) {
    case CMD_PLAN_NEW:
    case CMD_PLAN_IMPORT:
    case CMD_PLAN_SCHEDULE:
        on = !doc_read_only(d);
        break;
    case CMD_FILE_SAVE:
        on = !doc_read_only(d);
        break;
    case CMD_EDIT_UNDO:
        on = doc_can_undo(d);
        break;
    case CMD_EDIT_REDO:
        on = doc_can_redo(d);
        break;
    case CMD_PLAN_SORT:
    case CMD_PLAN_GROUP:
        on = w->show.mode == PL_LIST;
        break;
    case CMD_PLAN_ZOOMIN:
    case CMD_PLAN_ZOOMOUT:
        on = w->show.mode == PL_CHART;
        break;
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
        on = w->show.mode >= PL_BOARD;
        break;
    case CMD_PLAN_LIST:
    case CMD_PLAN_OUTLINE:
    case CMD_PLAN_BOARD:
    case CMD_PLAN_CHART:
    case CMD_PLAN_LISTS:
    case CMD_PLAN_TAGS:
    case CMD_PLAN_FIND:
    case CMD_PLAN_SCOPE:
    case CMD_PLAN_ALL:
    case CMD_PLAN_TODAY:
    case CMD_PLAN_EXPORT:
    case CMD_PLAN_TIMELOG:
    case CMD_FILE_NEW:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_TITLE:
    case CMD_FILE_CLOSE:
#ifdef GUS_FULL
    case CMD_FILE_PRINT:
#endif
    case CMD_VIEW_NEWWINDOW:
    case CMD_EDIT_UP:
    case CMD_EDIT_DOWN:
    case CMD_EDIT_PAGEUP:
    case CMD_EDIT_PAGEDOWN:
    case CMD_EDIT_TOP:
    case CMD_EDIT_BOTTOM:
        break;
    default:
        return TUI_CS_UNKNOWN;
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) |
                (checked(w, cmd) ? TUI_CS_CHECKED : 0));
}
