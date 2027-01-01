/* plquick.c -- a task in one line, and adding tasks from other modules
 * (PL-9). */
#include "pl_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

/* ================= the line ================= */

/* Takes a word that says something about the task. Returns 0 if it does not:
 * then it belongs to the title. */
static int take_word(PlQuick *q, const char *w, i32 today)
{
    const char *v = w + 1;

    switch (*w) {
    case '#':
        if (!gus_isalpha((u8)*v) && (u8)*v < 0xC0)
            return 0;                   /* "#3" */
        if (q->tags[0])
            gus_strlcat(q->tags, ",", sizeof q->tags);
        gus_strlcat(q->tags, v, sizeof q->tags);
        return 1;
    case '@':
        if (*v == 0 || q->list[0])
            return 0;
        gus_strlcpy(q->list, v, sizeof q->list);
        return 1;
    case '/':
        if (pl_day_typed(v, today, &q->due))
            return 1;
        if (*v && strchr(v, '/') == NULL)       /* not "/usr/bin" */
            gus_strlcpy(q->odd, w, sizeof q->odd);
        return 0;
    case '!':
        if (*v == 0 || gus_stricmp(v, "high") == 0)
            q->prio = PLAN_HIGH;
        else if (gus_stricmp(v, "low") == 0)
            q->prio = PLAN_LOW;
        else
            return 0;
        return 1;
    }
    return 0;
}

void pl_quick(PlQuick *q, const char *text, i32 today)
{
    char word[PL_NAME];
    u16 n, k = 0;

    memset(q, 0, sizeof *q);
    q->due = PLAN_NO_DATE;
    while (*text) {
        while (gus_isspace((u8)*text))
            text++;
        for (n = 0; text[n] && !gus_isspace((u8)text[n]); n++)
            ;
        if (n == 0)
            break;
        if (n < sizeof word) {
            memcpy(word, text, n);
            word[n] = 0;
            if (take_word(q, word, today)) {
                text += n;
                continue;
            }
        }
        if (k > 0 && k + 1U < sizeof q->title)
            q->title[k++] = ' ';
        n = (u16)GUS_MIN(n, sizeof q->title - 1 - k);
        memcpy(q->title + k, text, n);
        k = (u16)(k + n);
        q->title[k] = 0;
        while (*text && !gus_isspace((u8)*text))
            text++;
    }
    if (q->due != PLAN_NO_DATE)
        q->odd[0] = 0;
}

/* ================= adding ================= */

static int put(RecDraft *r, const PlMap *m, int f, const char *text)
{
    return text != NULL && *text ? rec_draft_set(r, m->f[f], text) : GE_OK;
}

int pl_add(Doc *d, RecView *tree, const PlMap *m, const PlanTask *t,
           int where, u32 near_id, u32 *id)
{
    static const char *const prio[] = { "normal", "high", "low" };
    const RecSet *s = rec_of(d);
    char buf[80];
    RecDraft *r;
    i32 pos, step;
    int rc, flags = 0, level = 0, k;
    u16 row = rec_view_count(tree), near_row;
    RecNo no = where == PL_LAST ? REC_NONE : pl_find(s, near_id);

    rec_view_finish(tree);
    row = rec_view_count(tree);
    buf[0] = 0;
    if (no != REC_NONE) {
        near_row = rec_view_row(tree, no);
        row = pl_branch_end(tree, m, near_row);
        level = pl_level(s, m, no) + (where == PL_UNDER);
        rec_get(s, no, m->f[PF_LIST], buf, sizeof buf);
    }
    rc = pl_room(d, tree, m, row, 1, &pos, &step, &flags);
    if (rc != GE_OK)
        return rc;
    rc = rec_draft_new(&r, s, REC_NONE);
    if (rc != GE_OK)
        return rc;
    /* A subtask is in the list of its task. */
    rc = put(r, m, PF_LIST, t->list != NULL && *t->list && level == 0
             ? t->list : buf);
    if (rc == GE_OK)
        rc = put(r, m, PF_TITLE, t->title);
    if (rc == GE_OK)
        rc = put(r, m, PF_NOTE, t->note);
    if (rc == GE_OK)
        rc = put(r, m, PF_SOURCE, t->source);
    if (rc == GE_OK)
        rc = put(r, m, PF_TAGS, t->tags);
    if (rc == GE_OK)
        rc = put(r, m, PF_STATUS, "todo");
    if (rc == GE_OK)
        rc = put(r, m, PF_PRIO, prio[t->prio < 3 ? t->prio : 0]);
    gus_fmt(buf, sizeof buf, "%010ld", (long)pos);
    if (rc == GE_OK)
        rc = put(r, m, PF_POS, buf);
    for (k = 0; k < 2 && rc == GE_OK; k++) {
        buf[0] = 0;
        if (k == 0 && level > 0)
            gus_fmt(buf, sizeof buf, "%d", level);
        if (k == 1 && t->due != PLAN_NO_DATE)
            rec_num_text(REC_T_DATE, "", t->due, buf, sizeof buf);
        rc = put(r, m, k == 0 ? PF_LEVEL : PF_DUE, buf);
    }
    if (rc == GE_OK)
        rc = pl_tidy(r, m, s, REC_NONE);
    if (rc == GE_OK)
        rc = rec_draft_commit(d, r, flags, id);
    rec_draft_free(r);
    return rc;
}

int pl_own_path(char *buf, u16 size)
{
    return rec_default_path(buf, size, tui_str(STR_PL_FILE));
}

int plan_add(const PlanTask *t, u32 *id)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    RecView *tree = NULL;
    RecBook *b;
    PlMap m;
    Doc *d;
    u32 own;
    int rc = app_module_use(&plan_module);

    if (id == NULL)
        id = &own;
    if (t->title == NULL || *t->title == 0)
        return GE_RANGE;
    if (rc == GE_OK)
        rc = pl_own_path(path, sizeof path);
    if (rc != GE_OK)
        return rc;
    b = rec_book_find(path);
    if (b != NULL) {
        d = b->doc;
    } else {
        rc = rec_doc_open(&d, &pl_type, path, DOC_CREATE, &info);
        if (rc != GE_OK)
            return rc;
    }
    if (doc_read_only(d)) {
        rc = b == NULL && info.locked_by_other ? GE_LOCKED : GE_PERM;
    } else {
        pl_map(&m, rec_of(d));
        rc = rec_view_new(&tree, rec_of(d), NULL);
        if (rc == GE_OK)
            rc = pl_add(d, tree, &m, t, PL_LAST, 0, id);
        rec_view_free(tree);
    }
    if (b == NULL) {
        if (rc == GE_OK)
            rc = rec_doc_save(d, 0);
        if (rc == GE_OK && t->due != PLAN_NO_DATE)
            pl_watch_tell(rec_of(d));
        if (rc == GE_OK)
            doc_close(d);
        else
            doc_discard(d);
    }
    return rc;
}

int pl_ask(PlQuick *q, const char *text, u16 title)
{
    char buf[202];
    const char *topic;
    TuiDlg *d;
    int id = IDOK;

    if (text != NULL) {
        gus_strlcpy(buf, text, sizeof buf);
    } else {
        d = tui_dlg_create(DLG_PL_QUICK, NULL, NULL);
        if (d == NULL) {
            tui_error(tui_str(STR_PL_CANNOT_ADD), GE_NOMEM);
            return 0;
        }
        tui_dlg_title(d, tui_str(title));
        topic = tui_help_context("plan.quick");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        tui_dlg_get_text(d, ID_PL_QUICK, buf, sizeof buf);
        tui_dlg_free(d);
    }
    if (id != IDOK)
        return 0;
    pl_quick(q, buf, pl_today());
    if (q->title[0] == 0 && buf[0])
        scr_bell();
    return q->title[0] != 0;
}

/* The quick task: from anywhere, into the user's own plan. */
int pl_capture(const char *text)
{
    PlQuick *q = (PlQuick *)mem_palloc(sizeof *q);
    PlanTask t;
    int rc = GE_NOMEM;

    if (q != NULL && !pl_ask(q, text, STR_PL_NEW_TASK)) {
        mem_pfree(q);
        return GE_CANCEL;
    }
    if (q != NULL) {
        memset(&t, 0, sizeof t);
        t.title = q->title;
        t.list = q->list;
        t.tags = q->tags;
        t.due = q->due;
        t.prio = q->prio;
        rc = plan_add(&t, NULL);
    }
    if (rc == GE_OK && q->odd[0])
        tui_status_msgf(tui_str(STR_PL_NO_DATE), q->odd);
    else if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_PL_ADDED), q->title);
    else
        tui_error(tui_str(STR_PL_CANNOT_ADD), rc);
    mem_pfree(q);
    return rc;
}

/* ================= tasks that are due ================= */

static void each_due(const RecSet *s, i32 from, i32 to, PlanDueFn fn,
                     void *ctx)
{
    char title[PL_TITLE];
    PlMap m;
    RecNo no;
    i32 due;

    pl_map(&m, s);
    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        due = pl_date(s, &m, no, PF_DUE);
        if (due == PLAN_NO_DATE || due < from || due > to ||
            pl_status(s, &m, no) == PL_DONE)
            continue;
        rec_get(s, no, m.f[PF_TITLE], title, sizeof title);
        fn(ctx, rec_id(s, no), title, due);
    }
}

int plan_each_due(i32 from, i32 to, PlanDueFn fn, void *ctx)
{
    char path[GUS_PATH_MAX];
    RecBook *b;
    Doc *d;
    int rc = pl_own_path(path, sizeof path);

    if (rc != GE_OK)
        return rc;
    b = rec_book_find(path);
    if (b != NULL) {
        each_due(b->set, from, to, fn, ctx);
        return GE_OK;
    }
    rc = rec_doc_open(&d, &pl_type, path, DOC_READONLY, NULL);
    if (rc == GE_OK) {
        each_due(rec_of(d), from, to, fn, ctx);
        doc_close(d);
    }
    return rc == GE_NOTFOUND ? GE_OK : rc;
}
