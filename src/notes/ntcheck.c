/* ntcheck.c -- checklists (NT-12). A paragraph that begins with "[ ] " or
 * "[x] " has a box. One with a link to a task of the user's plan,
 *
 *     [ ] Call the printer [[gus:plan.grf#17|task]]
 *
 * is in step with it: ticking the box ticks the task, and what was ticked in
 * Plan shows here when the note is shown the next time, or before it is
 * published. If both were changed it is Plan that counts. */
#include "nt_int.h"
#include "gusplan.h"
#include "gusrec.h"               /* rec_default_path */
#include "gusres.h"
#include <string.h>

#define TASKS 60                /* of a note */
#define PARAS 24                /* looked at in a slice */
#define ROOM 900                /* bytes of a paragraph that are read */

typedef struct Boxes {
    u32 id[TASKS];
    u32 at[TASKS];              /* start of its paragraph */
    u8 on[TASKS];               /* the box is ticked */
    u8 state[TASKS];
    u16 n;
} Boxes;

/* The box of the paragraph that begins at pos: 0: none, 1: empty, 2: ticked. */
static int box_at(const TxStore *t, u32 pos)
{
    char b[4];

    if (tx_read(t, pos, (u8 *)b, 4) < 4 || b[0] != '[' || b[2] != ']' ||
        b[3] != ' ')
        return 0;
    return b[1] == ' ' ? 1 : b[1] == 'x' || b[1] == 'X' ? 2 : 0;
}

/* The task a paragraph is linked to, 0: none. */
static u32 task_of(const TxStore *t, u32 pos, char *buf, AppLink *l)
{
    const u16 n = tx_read(t, pos, (u8 *)buf,
                          (u16)GUS_MIN(tx_para_end(t, pos) - pos, ROOM));
    u16 at = 0, start, k;
    i32 id;

    while ((k = app_link_find(buf, n, at, &start)) > 0) {
        if (app_link_parse(l, buf + start, k) &&
            gus_stricmp(os_path_base(l->path), tui_str(STR_PL_FILE)) == 0 &&
            gus_atoi(l->pos, &id) > 0 && id > 0)
            return (u32)id;
        at = (u16)(start + k);
    }
    return 0;
}

/* Collects the boxes with a task from *at on, in count paragraphs at most. 1:
 * there are more. */
static int collect(const TxStore *t, u32 *at, u16 count, Boxes *b)
{
    char *buf = NULL;
    AppLink *l = NULL;
    u32 id;
    int box;

    for (; count > 0 && *at < tx_len(t); count--) {
        box = box_at(t, *at);
        if (box != 0 && b->n < TASKS) {
            if (buf == NULL)
                buf = (char *)mem_palloc(ROOM);
            if (l == NULL)
                l = (AppLink *)mem_palloc(sizeof *l);
            id = buf != NULL && l != NULL ? task_of(t, *at, buf, l) : 0;
            if (id != 0) {
                b->id[b->n] = id;
                b->at[b->n] = *at;
                b->on[b->n++] = (u8)(box == 2);
            }
        }
        *at = tx_para_end(t, *at) + 1;
    }
    mem_pfree(buf);
    mem_pfree(l);
    return *at < tx_len(t);
}

/* Replaces the character in a box. */
static int set_box(Doc *d, u32 at, int on, int flags)
{
    const TxStore *t = ((const TxDoc *)doc_model(d))->text;
    const u16 attr = tx_attr(t, at + 1);
    u8 op[40];
    int rc = doc_apply(d, op, tx_op_delete(op, sizeof op, at + 1, 1), flags);

    return rc == GE_OK
        ? doc_apply(d, op, tx_op_insert(op, sizeof op, at + 1,
                                        (const u8 *)(on ? "x" : " "), 1, attr),
                    DOC_JOIN) : rc;
}

/* How many boxes are not as Plan has it. */
static int differ(const Boxes *b)
{
    int n = 0;
    u16 i;

    for (i = 0; i < b->n; i++)
        n += b->state[i] != PLAN_GONE &&
            (b->state[i] == PLAN_DONE) != (b->on[i] != 0);
    return n;
}

static int apply(Doc *d, const Boxes *b)
{
    int rc = GE_OK, flags = 0, n = 0;
    u16 i;

    doc_undo_break(d);
    for (i = 0; i < b->n && rc == GE_OK; i++)
        if (b->state[i] != PLAN_GONE &&
            (b->state[i] == PLAN_DONE) != (b->on[i] != 0)) {
            rc = set_box(d, b->at[i], b->state[i] == PLAN_DONE, flags);
            flags = DOC_JOIN;
            n++;
        }
    doc_undo_break(d);
    return rc == GE_OK ? n : rc;
}

u16 nt_boxes(const TxStore *t, u32 *at, u8 *done, u16 max)
{
    Boxes *b = (Boxes *)mem_pcalloc(sizeof *b);
    u32 pos = 0;
    u16 i, n = 0;

    if (b != NULL && app_module("plan") != NULL) {
        (void)collect(t, &pos, 0xFFFF, b);
        if (b->n > 0 && plan_states(b->id, b->state, b->n) == GE_OK)
            for (i = 0; i < b->n && n < max; i++)
                if (b->state[i] != PLAN_GONE) {
                    at[n] = b->at[i];
                    done[n++] = (u8)(b->state[i] == PLAN_DONE);
                }
    }
    mem_pfree(b);
    return n;
}

int nt_check_slice(Notes *n)
{
    static Boxes *b;
    static const Doc *of;
    const char *path;
    DocLockInfo lock;
    int todo;

    if (n->doc == NULL) {
        n->check = 0;
        return 0;
    }
    if (n->check_at == 0 || b == NULL || of != n->doc) {
        n->check_at = 0;
        mem_pfree(b);
        b = (Boxes *)mem_pcalloc(sizeof *b);
        of = n->doc;
    }
    if (b != NULL && collect(n->tx->text, &n->check_at, PARAS, b))
        return 1;
    n->check = 0;
    todo = b != NULL && b->n > 0 && app_module("plan") != NULL &&
        plan_states(b->id, b->state, b->n) == GE_OK ? differ(b) : 0;
    path = doc_path(n->doc);
    /* A note that somebody else changes is left alone. */
    if (todo > 0 && !n->write &&
        !(doc_lock_query(path, &lock) == GE_OK && !lock.stale)) {
        (void)nt_show(n, 1);
        n->check = 0;
    }
    if (todo > 0 && n->doc != NULL && n->write)
        (void)apply(n->doc, b);
    mem_pfree(b);
    b = NULL;
    of = NULL;
    return 0;
}

/* ================= commands ================= */

/* The paragraph with the cursor, when it can be changed; 0 after a message. */
static int here(Notes *n, u32 *at)
{
    if (!nt_need_write(n))
        return 0;
    if (n->focus != NT_EDIT) {
        tui_status_msg(tui_str(STR_NT_NO_BOX));
        return 0;
    }
    *at = tx_para_start(n->tx->text, ed_pos(n->v));
    return 1;
}

static int put_text(Doc *d, u32 at, const char *s, int flags)
{
    u8 op[APP_LINK_MAX + 40];
    const u16 n = tx_op_insert(op, sizeof op, at, (const u8 *)s,
                               (u16)strlen(s), 0);

    return n ? doc_apply(d, op, n, flags) : GE_TOOBIG;
}

int nt_tick(Notes *n)
{
    char *buf;
    AppLink *l;
    u32 at, id = 0;
    int box, rc = GE_OK, on;

    if (!here(n, &at))
        return GE_NOTFOUND;
    box = box_at(n->tx->text, at);
    doc_undo_break(n->doc);
    if (box == 0) {
        rc = put_text(n->doc, at, "[ ] ", 0);
    } else {
        on = box == 1;
        buf = (char *)mem_palloc(ROOM);
        l = (AppLink *)mem_palloc(sizeof *l);
        if (buf != NULL && l != NULL)
            id = task_of(n->tx->text, at, buf, l);
        mem_pfree(buf);
        mem_pfree(l);
        if (id != 0) {
            rc = plan_set_done(id, on);
            if (rc == GE_NOTFOUND) {
                rc = GE_OK;             /* the task was deleted */
            } else if (rc < 0) {
                nt_error(STR_NT_NO_TASK, "", rc);
                return rc;
            } else {
                on = rc == PLAN_DONE;   /* not if it repeats */
                rc = GE_OK;
            }
        }
        if (rc == GE_OK && on != (box == 2))
            rc = set_box(n->doc, at, on, 0);
    }
    doc_undo_break(n->doc);
    return rc;
}

int nt_make_task(Notes *n)
{
    char title[120], pos[12], link[APP_LINK_MAX + 1], from[GUS_PATH_MAX];
    char own[GUS_PATH_MAX], source[APP_LINK_MAX], label[NT_TITLE];
    char *buf;
    AppLink *l;
    PlanTask t;
    u32 at, id = 0;
    u16 k;
    int box, rc;

    if (app_module("plan") == NULL || !here(n, &at))
        return GE_NOTFOUND;
    box = box_at(n->tx->text, at);
    buf = (char *)mem_palloc(ROOM);
    l = (AppLink *)mem_palloc(sizeof *l);
    if (buf != NULL && l != NULL)
        id = task_of(n->tx->text, at, buf, l);
    mem_pfree(buf);
    mem_pfree(l);
    if (id != 0) {
        tui_status_msg(tui_str(STR_NT_IS_TASK));
        return GE_EXISTS;
    }
    if (box)
        at += 4;
    k = tx_read(n->tx->text, at, (u8 *)title,
                (u16)GUS_MIN(tx_para_end(n->tx->text, at) - at,
                             sizeof title - 1));
    title[k] = 0;
    gus_strlcpy(from, doc_path(n->doc), sizeof from);
    nt_str(&n->book, n->id, NT_S_TITLE, label, sizeof label);
    memset(&t, 0, sizeof t);
    t.title = title;
    t.due = PLAN_NO_DATE;
    if (app_link_make(source, sizeof source, from, NULL, label, NULL) == GE_OK)
        t.source = source;
    rc = plan_add(&t, &id);
    if (rc == GE_OK)
        rc = rec_default_path(own, sizeof own, tui_str(STR_PL_FILE));
    if (rc == GE_OK) {
        gus_utoa(id, pos);
        link[0] = ' ';
        rc = app_link_make(link + 1, APP_LINK_MAX, own, pos,
                           tui_str(STR_NT_TASK_LINK), from);
    }
    if (rc == GE_OK) {
        doc_undo_break(n->doc);
        rc = put_text(n->doc, tx_para_end(n->tx->text, at), link, 0);
        if (rc == GE_OK && !box)
            rc = put_text(n->doc, at, "[ ] ", DOC_JOIN);
        doc_undo_break(n->doc);
    }
    if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_NT_TASK_MADE), title);
    else
        nt_error(STR_NT_NO_TASK, "", rc);
    return rc;
}
