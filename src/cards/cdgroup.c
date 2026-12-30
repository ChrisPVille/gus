/* cdgroup.c -- groups of contacts, which are distribution lists too (CD-5). */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

int cd_is_group(const RecSet *s, const CdMap *m, RecNo no)
{
    char kind[8];

    return rec_get(s, no, m->f[CF_KIND], kind, sizeof kind) > 0 &&
        strcmp(kind, "group") == 0;
}

/* ================= lists of ids ================= */

u16 cd_ids(const char *text, u32 *id, u16 max)
{
    u16 n = 0;
    i32 v;
    int k;

    while (*text && n < max) {
        k = gus_atoi(text, &v);
        if (k > 0 && v > 0)
            id[n++] = (u32)v;
        text += k;
        while (*text && *text != ',')
            text++;
        text += *text == ',';
    }
    return n;
}

void cd_ids_text(const u32 *id, u16 n, char *buf, u16 size)
{
    u16 i, k = 0;

    buf[0] = 0;
    for (i = 0; i < n && k + 13U < size; i++) {
        if (i > 0)
            buf[k++] = ',';
        k = (u16)(k + gus_utoa(id[i], buf + k));
    }
}

/* The ids in a group. */
static u16 members(const RecSet *s, const CdMap *m, RecNo no, u32 *id, u16 max)
{
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    u16 n = 0;

    if (text != NULL && no != REC_NONE) {
        rec_get(s, no, m->f[CF_MEMBERS], text, REC_TEXT_MAX + 1);
        n = cd_ids(text, id, max);
    }
    mem_pfree(text);
    return n;
}

static int listed(const u32 *id, u16 n, u32 want)
{
    while (n > 0)
        if (id[--n] == want)
            return 1;
    return 0;
}

u16 cd_people(const RecSet *s, const CdMap *m, u32 of, u32 *id)
{
    u32 *more = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    u16 n = 1, i, k, got;
    RecNo no;

    /* Groups are replaced by what is in them behind the end of the list; each
     * is in it once, so that one inside itself does no harm. */
    id[0] = of;
    for (i = 0; more != NULL && i < n; i++) {
        no = rec_find(s, id[i]);
        if (no == REC_NONE || !cd_is_group(s, m, no))
            continue;
        got = members(s, m, no, more, CD_MEMBERS);
        for (k = 0; k < got && n < CD_MEMBERS; k++)
            if (!listed(id, n, more[k]))
                id[n++] = more[k];
    }
    mem_pfree(more);
    for (i = k = 0; i < n; i++) {
        no = rec_find(s, id[i]);
        if (no != REC_NONE && !cd_is_group(s, m, no))
            id[k++] = id[i];
    }
    return k;
}

int cd_member_line(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
                   u16 size)
{
    u32 *id;
    u16 n, k;
    RecNo at;

    if (!cd_is_group(s, m, no) ||
        (id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32))) == NULL)
        return 0;
    n = members(s, m, no, id, CD_MEMBERS);
    for (k = 0; k < n; k++) {
        at = rec_find(s, id[k]);
        if (at != REC_NONE && i-- == 0) {
            cd_sort_name(s, m, at, buf, size);
            break;
        }
    }
    mem_pfree(id);
    return k < n;
}

/* ================= the card on the right ================= */

void cd_group_paint(CdWin *w, RecNo no, int x, int y, int width, int height)
{
    const RecSet *s = w->book->set;
    const ScrAttr a = tui_attr(TR_TEXT);
    u32 *id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    char buf[80];
    int row, y0, y1, k;
    u16 n = 0, i;
    RecNo at;

    if (id != NULL)
        n = members(s, &w->map, no, id, CD_MEMBERS);
    tw_dirty_rows(w->win, &y0, &y1);
    for (row = 0, i = 0; row < height; row++) {
        buf[0] = 0;
        if (row == 0) {
            cd_name(s, &w->map, no, buf, sizeof buf);
        } else if (row == 1) {
            gus_fmt(buf, sizeof buf, tui_str(STR_CD_GROUP_OF), (unsigned)n);
        } else if (row > 2) {
            /* A contact that was deleted is no member any more. */
            for (at = REC_NONE; i < n && at == REC_NONE; i++)
                at = rec_find(s, id[i]);
            if (at != REC_NONE)
                cd_sort_name(s, &w->map, at, buf, sizeof buf);
        }
        if (y + row < y0 || y + row >= y1)
            continue;
        k = GUS_MIN((int)strlen(buf), width);
        tw_putn(w->win, x, y + row, (const u8 *)buf, k,
                row == 1 ? tui_attr(TR_TEXT_DIM) : a);
        tw_fill(w->win, x + k, y + row, width - k, 1, ' ', a);
    }
    mem_pfree(id);
}

/* ================= the form ================= */

typedef struct Group {
    CdWin *w;
    u32 *id;                    /* CD_MEMBERS */
    u16 n;
    u32 self;
    char name[80];
} Group;

static void member_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Group *g = (const Group *)ctx;
    const RecSet *s = g->w->book->set;
    RecNo no = rec_find(s, g->id[row]);

    buf[0] = 0;
    if (no != REC_NONE)
        cd_sort_name(s, &g->w->map, no, buf, size);
}

static void show(TuiDlg *d, Group *g, u16 sel)
{
    tui_dlg_list(d, ID_CD_GRP_LIST, g->n, member_row, g);
    if (g->n > 0)
        tui_dlg_set_sel(d, ID_CD_GRP_LIST, GUS_MIN(sel, (u16)(g->n - 1)));
}

static int group_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Group *g = (Group *)ctx;
    u16 sel;
    u32 more;

    if (msg == TUI_DM_INIT) {
        tui_dlg_set_text(d, ID_CD_GRP_NAME, g->name);
        show(d, g, 0);
    }
    if (msg != TUI_DM_BUTTON)
        return 0;
    if (id == IDOK) {
        tui_dlg_get_text(d, ID_CD_GRP_NAME, g->name, sizeof g->name);
        if (g->name[0])
            return 0;
        tui_msgbox(d->title, tui_str(STR_CD_NO_GROUP_NAME), TUI_MB_OK);
        tui_dlg_focus(d, ID_CD_GRP_NAME);
        return 1;
    }
    if (id == ID_CD_GRP_ADD) {
        more = cd_pick_in(g->w->book);
        if (more != 0 && more != g->self && !listed(g->id, g->n, more) &&
            g->n < CD_MEMBERS) {
            g->id[g->n++] = more;
            show(d, g, (u16)(g->n - 1));
        }
        return 1;
    }
    if (id == ID_CD_GRP_REMOVE) {
        sel = tui_dlg_get_sel(d, ID_CD_GRP_LIST);
        if (sel < g->n) {
            memmove(g->id + sel, g->id + sel + 1,
                    (size_t)(g->n - sel - 1) * sizeof g->id[0]);
            g->n--;
            show(d, g, sel);
        }
        return 1;
    }
    return 0;
}

/* Puts what the form has into the book. */
static int keep(Group *g, RecNo no, u32 *id)
{
    const CdMap *m = &g->w->map;
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    RecDraft *r = NULL;
    int rc = text != NULL ? rec_draft_new(&r, g->w->book->set, no) : GE_NOMEM;

    if (rc == GE_OK) {
        cd_ids_text(g->id, g->n, text, REC_TEXT_MAX + 1);
        rc = rec_draft_set(r, m->f[CF_NAME], g->name);
        if (rc == GE_OK)
            rc = rec_draft_set(r, m->f[CF_KIND], "group");
        if (rc == GE_OK)
            rc = rec_draft_set(r, m->f[CF_MEMBERS], text);
        if (rc == GE_OK)
            rc = rec_draft_commit(g->w->book->doc, r, 0, id);
        rec_draft_free(r);
    }
    mem_pfree(text);
    return rc;
}

u32 cd_group_edit(CdWin *w, RecNo no)
{
    const char *topic;
    TuiDlg *d;
    Group g;
    u32 id = 0;
    int rc = GE_OK;

    memset(&g, 0, sizeof g);
    g.w = w;
    if (doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return 0;
    }
    g.id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    d = tui_dlg_create(DLG_CD_GROUP, group_proc, &g);
    if (g.id == NULL || d == NULL) {
        rc = GE_NOMEM;
    } else {
        if (no != REC_NONE) {
            g.self = rec_id(w->book->set, no);
            g.n = members(w->book->set, &w->map, no, g.id, CD_MEMBERS);
            rec_get(w->book->set, no, w->map.f[CF_NAME], g.name,
                    sizeof g.name);
        }
        topic = tui_help_context("cards.groups");
        if (tui_dlg_run(d) == IDOK)
            rc = keep(&g, no, &id);
        tui_help_context(topic);
    }
    tui_dlg_free(d);
    mem_pfree(g.id);
    return rec_book_did(w->book, rc) == GE_OK ? id : 0;
}

/* ================= a contact into a group ================= */

#define GROUPS 60

void cd_group_add(CdWin *w, RecNo no)
{
    const RecSet *s = w->book->set;
    const u32 who = rec_id(s, no);
    char (*name)[40] = (char (*)[40])mem_palloc(GROUPS * 40);
    u32 *id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    const char *item[GROUPS];
    u32 group[GROUPS];
    int n = 0, i, rc = GE_OK;
    u16 k;
    RecNo at;

    if (name == NULL || id == NULL || text == NULL) {
        rc = GE_NOMEM;
    } else if (doc_read_only(w->book->doc)) {
        rc = GE_PERM;
    } else {
        for (at = REC_NONE; n < GROUPS &&
             (at = rec_next(s, at)) != REC_NONE; )
            if (at != no && cd_is_group(s, &w->map, at)) {
                rec_get(s, at, w->map.f[CF_NAME], name[n], 40);
                item[n] = name[n];
                group[n++] = rec_id(s, at);
            }
        if (n == 0)
            tui_status_msg(tui_str(STR_CD_NO_GROUPS));
        i = n > 0 ? tui_pick(tui_str(STR_CD_GROUP), item, n, 0) : -1;
        if (i >= 0) {
            k = members(s, &w->map, rec_find(s, group[i]), id,
                        CD_MEMBERS - 1);
            if (!listed(id, k, who)) {
                id[k++] = who;
                cd_ids_text(id, k, text, REC_TEXT_MAX + 1);
                rc = rec_set(w->book->doc, group[i], w->map.f[CF_MEMBERS],
                             text, 0);
            }
            if (rc == GE_OK)
                tui_status_msgf(tui_str(STR_CD_IN_GROUP), item[i]);
        }
    }
    mem_pfree(text);
    mem_pfree(id);
    mem_pfree(name);
    (void)rec_book_did(w->book, rc);
}
