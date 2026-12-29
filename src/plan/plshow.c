/* plshow.c -- the order and the filter of each view. */
#include "pl_int.h"
#include <stddef.h>
#include <string.h>

static void by(RecSort *o, const PlMap *m, int f)
{
    int i;

    for (i = 0; i < o->n; i++)
        if (o->field[i] == m->f[f])
            return;
    if (o->n < 3)
        o->field[o->n++] = m->f[f];
}

void pl_show_sort(const PlShow *w, const PlMap *m, RecSort *o)
{
    static const u8 first[] = { PF_DUE, PF_PRIO, PF_TITLE, PF_LIST, PF_STATUS,
                                PF_START };
    static const u8 group[] = { 0, PF_LIST, PF_STATUS, PF_PRIO };

    memset(o, 0, sizeof *o);
    if (w->mode == PL_OUTLINE || w->mode == PL_CHART) {
        by(o, m, PF_POS);
        return;
    }
    if (w->mode == PL_LIST) {
        if (w->group != PL_G_NONE)
            by(o, m, group[w->group]);
        by(o, m, first[w->sort]);
    }
    /* The last field is the order of the file, the last two are the order of
     * the usual list: so the store needs to sort by one field only, which
     * takes a fraction of the time (rank_rows in recview.c). */
    by(o, m, PF_DUE);
    by(o, m, PF_POS);
}

/* Adds a range test; returns 0 without room. */
static int range(RecFilter *f, int op, int field, i32 lo, i32 hi)
{
    RecTest *t = rec_filter_add(f, op, field, NULL);

    if (t == NULL)
        return 0;
    t->lo = lo;
    t->hi = hi;
    return 1;
}

/* Of the status, by the keys: col, or if not < 0, all but that one. */
static int status_test(RecFilter *f, int col, int not)
{
    RecTest *t = rec_filter_add(f, REC_KEY8 | not,
                                (int)offsetof(PlKey, look), PL_KEYS);

    if (t == NULL)
        return 0;
    t->lo = (i32)col << PL_K_STATUS;
    t->hi = t->lo + (1 << PL_K_STATUS) - 1;
    return 1;
}

int pl_show_filter(const PlShow *w, const PlMap *m, int col, RecFilter *f)
{
    static const char *const words[] = { "", "doing", "waiting", "done" };
    RecTest *t;
    i32 due;
    int ok = 1;

    memset(f, 0, sizeof *f);
    /* An empty status means "to do": hence the tests of what it is not. The
     * word itself is compared faster than its place in the list of choices. */
    if (m->keys != NULL && w->mode == PL_BOARD)
        ok = status_test(f, col, 0);
    else if (m->keys != NULL && w->scope != PL_ALL)
        ok = status_test(f, PL_DONE, REC_NOT);
    else if (w->mode == PL_BOARD)
        ok = col == PL_TODO
            ? range(f, REC_RANGE | REC_NOT, m->f[PF_STATUS], 1, 0x7FFF)
            : rec_filter_add(f, REC_IS, m->f[PF_STATUS], words[col]) != NULL;
    else if (w->scope != PL_ALL)
        ok = rec_filter_add(f, REC_IS | REC_NOT, m->f[PF_STATUS],
                            words[PL_DONE]) != NULL;
    if (w->scope == PL_DUE_TODAY || w->scope == PL_DUE_WEEK) {
        due = w->today + (w->scope == PL_DUE_WEEK ? 7 : 0);
        if (m->keys == NULL)
            ok &= range(f, REC_RANGE, m->f[PF_DUE], -0x7FFFFFFFL, due);
        else if ((t = rec_filter_add(f, REC_KEY16, (int)offsetof(PlKey, due),
                                     PL_KEYS)) != NULL)
            t->hi = GUS_MIN(due, (i32)PL_NO_DAY - 1);
        else
            ok = 0;
    }
    if (w->list[0])
        ok &= rec_filter_add(f, REC_IS, m->f[PF_LIST], w->list) != NULL;
    if (w->tag[0])
        ok &= rec_filter_add(f, REC_TAGGED, m->f[PF_TAGS], w->tag) != NULL;
    if (w->find[0])
        ok &= rec_filter_add(f, REC_HAS, m->f[PF_TITLE], w->find) != NULL;
    return ok;
}

int pl_views_new(RecView **v, RecSet *s, const PlMap *m, const PlShow *w)
{
    RecFilter *f = (RecFilter *)mem_palloc(sizeof *f);
    RecSort o;
    int i, rc = f != NULL ? GE_OK : GE_NOMEM;

    for (i = 0; i < PL_STATES; i++)
        v[i] = NULL;
    pl_show_sort(w, m, &o);
    for (i = 0; i < PL_VIEWS(w->mode) && rc == GE_OK; i++) {
        rc = rec_view_new(&v[i], s, &o);
        if (rc == GE_OK) {
            rec_view_finish(v[i]);      /* then the next one copies it */
            if (!pl_show_filter(w, m, i, f))
                rc = GE_TOOBIG;
        }
        if (rc == GE_OK)
            rc = rec_view_filter(v[i], f);
        if (rc == GE_OK)
            rec_view_finish(v[i]);
    }
    mem_pfree(f);
    if (rc != GE_OK)
        pl_views_free(v);
    return rc;
}

void pl_views_free(RecView **v)
{
    int i;

    for (i = 0; i < PL_STATES; i++) {
        rec_view_free(v[i]);
        v[i] = NULL;
    }
}
