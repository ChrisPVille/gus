/* plstate.c -- the state of tasks for other modules: the checklists of Notes
 * (NT-12). */
#include "pl_int.h"
#include "gusres.h"
#include <string.h>

typedef struct Own {            /* the user's own plan */
    RecBook *b;                 /* open in a window, or NULL */
    Doc *d;
} Own;

static int own_open(Own *o, int write)
{
    char path[GUS_PATH_MAX];
    DocOpenInfo info;
    int rc = app_module_use(&plan_module);

    o->b = NULL;
    o->d = NULL;
    if (rc == GE_OK)
        rc = pl_own_path(path, sizeof path);
    if (rc != GE_OK)
        return rc;
    o->b = rec_book_find(path);
    if (o->b != NULL) {
        o->d = o->b->doc;
        return write && doc_read_only(o->d) ? GE_PERM : GE_OK;
    }
    rc = rec_doc_open(&o->d, &pl_type, path, write ? 0 : DOC_READONLY, &info);
    if (rc == GE_OK && write && doc_read_only(o->d)) {
        doc_close(o->d);
        rc = info.locked_by_other ? GE_LOCKED : GE_PERM;
    }
    return rc;
}

static int state_of(Doc *d, u32 id)
{
    const RecSet *s = rec_of(d);
    PlMap m;
    RecNo no;

    pl_map(&m, s);
    no = pl_find(s, id);
    return no == REC_NONE ? PLAN_GONE
        : pl_status(s, &m, no) == PL_DONE ? PLAN_DONE : PLAN_TODO;
}

int plan_states(const u32 *id, u8 *state, u16 n)
{
    Own o;
    u16 i;
    int rc = own_open(&o, 0);

    if (rc != GE_OK)
        return rc;
    for (i = 0; i < n; i++)
        state[i] = (u8)state_of(o.d, id[i]);
    if (o.b == NULL)
        doc_close(o.d);
    return GE_OK;
}

int plan_set_done(u32 id, int done)
{
    RecView *tree = NULL;
    PlDone r;
    PlMap m;
    Own o;
    int rc = own_open(&o, 1), now;

    if (rc != GE_OK)
        return rc;
    now = state_of(o.d, id);
    if (now == PLAN_GONE) {
        rc = GE_NOTFOUND;
    } else if ((now == PLAN_DONE) != (done != 0)) {
        pl_map(&m, rec_of(o.d));
        rc = rec_view_new(&tree, rec_of(o.d), NULL);
        doc_undo_break(o.d);
        if (rc == GE_OK)
            rc = pl_done(o.d, tree, &m, id, 0, &r);
        rec_view_free(tree);
        if (rc == GE_OK)
            now = state_of(o.d, id);
        if (rc == GE_OK && o.b == NULL)
            rc = rec_doc_save(o.d, 0);
        if (rc == GE_OK && o.b == NULL)
            pl_watch_tell(rec_of(o.d));
    }
    if (o.b == NULL) {
        if (rc == GE_OK)
            doc_close(o.d);
        else
            doc_discard(o.d);
    }
    return rc == GE_OK ? now : rc;
}
