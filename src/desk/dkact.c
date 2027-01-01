/* dkact.c -- who changed what (DK-15): the save points of a document, or the
 * documents of a directory by day, from their journals (docs/formats/gj.md).
 * Nothing is recorded for this view. In a directory only documents whose journal
 * has a change are shown: that a file is there, or has a date, is nothing that
 * anyone did to it. For one document without a journal the date of its file is
 * shown, as somebody asked for it.
 *
 * CONTRACT NOTE: gusdoc.h lists versions of a document that is open, which
 * takes reading it. For a directory of them only the journals are read here,
 * with the reader of the document service (doc_int.h). */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusfind.h"
#include "doc_int.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define RECS 1000               /* rows */
#define NAMES 600               /* documents */
#define WHO 40                  /* different people */
#define ENTRIES 150             /* of a journal, read in a slice */
#define READ_MS 15              /* the same */
#define RESYNC 16384            /* bytes looked through behind damage in one */
#define SHOW_MS 250             /* between two paintings while it reads */
#define LATER 7200              /* seconds after which another program must
                                 * have written the file */

/* What a row tells. */
enum {
    A_SAVED,                    /* saves of one person on one day, or one */
    A_OPEN,                     /* changes that were not saved */
    A_FILE                      /* the date of the file is all there is */
};

typedef struct Act {
    u32 from, to;               /* first and last change */
    u16 ops, saves;
    u16 name;
    u8 who;                     /* 0xFF: not known */
    u8 what;
} Act;

typedef struct Activity {
    char root[GUS_PATH_MAX];
    u8 single;                  /* one document: a row for each save */
    u8 full, bufs;
    u8 stopped;                 /* by the user */
    u16 n;                      /* rows; the window knows of them later */
    u32 shown;                  /* when it was told, os_ticks() */
    u32 files;                  /* looked at */
    Find *find;                 /* the documents of a directory; NULL: done */
    Act *act;                   /* the latest first */
    char *name[NAMES];          /* paths below root */
    char *who[WHO];
    char (*label)[32];          /* single: the comments of the saves */
    u16 nname, nwho;
    /* the journal being read */
    Journal j;                  /* only f and size count */
    u32 pos, mtime, last;
    u8 lost;                    /* behind damage: looks for the next save */
    u8 changed;                 /* it has a row */
    u8 author[32];              /* its numbers of people, in who */
    char note[32];
    Act now;
} Activity;

static Activity *act_of(DkList *l)
{
    return (Activity *)l->ctx;
}

/* ================= rows ================= */

static i32 day_of(u32 t)
{
    return (i32)((t + (u32)os_tz_offset(t)) / 86400UL);
}

/* Tells the window of the rows: each time would be a painting for each. */
static void show(DkList *l)
{
    Activity *v = act_of(l);

    v->shown = os_ticks();
    dk_list_count(l, v->n);
    dk_list_refresh(l);
}

static void add(Activity *v, const Act *a, const char *label)
{
    u16 i, lo = 0, hi = v->n, mid;
    Act *p;

    v->changed = 1;
    if (!v->single)                     /* the same person, day and file */
        for (i = 0; i < v->n; i++) {
            p = &v->act[i];
            if (p->name == a->name && p->who == a->who &&
                p->what == a->what && day_of(p->to) == day_of(a->to)) {
                p->from = GUS_MIN(p->from, a->from);
                p->to = GUS_MAX(p->to, a->to);
                p->ops = (u16)GUS_MIN((u32)p->ops + a->ops, 0xFFFFUL);
                p->saves = (u16)(p->saves + a->saves);
                return;
            }
        }
    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        if (v->act[mid].to > a->to)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    if (v->n == RECS) {
        v->full = 1;                    /* the oldest goes */
        if (lo == RECS)
            return;
        v->n--;
    }
    memmove(v->act + lo + 1, v->act + lo,
            (u16)((v->n - lo) * sizeof *v->act));
    v->act[lo] = *a;
    if (v->label != NULL) {
        memmove(v->label + lo + 1, v->label + lo,
                (u16)((v->n - lo) * sizeof *v->label));
        gus_strlcpy(v->label[lo], label, sizeof *v->label);
    }
    v->n++;
}

/* The number of a string in a table, added if it is new; -1: no room. */
static int intern(char **tab, u16 *n, u16 max, const char *s, int look)
{
    u16 i;

    for (i = look ? 0 : *n; i < *n; i++)
        if (strcmp(tab[i], s) == 0)
            return (int)i;
    if (*n == max)
        return -1;
    tab[*n] = (char *)mem_palloc((u16)(strlen(s) + 1));
    if (tab[*n] == NULL)
        return -1;
    strcpy(tab[*n], s);
    return (int)(*n)++;
}

/* ================= reading a journal ================= */

/* The name in an AUTHOR or NAME entry; *no: its number, NULL if it has none. */
static void take_name(const JrEntry *e, u32 *no, char *buf, u16 size)
{
    const u8 *p = e->data, *end = p + e->n;
    u32 n = 0;

    if (no != NULL)
        p += gus_vget(p, end, no);
    p += gus_vget(p, end, &n);
    n = GUS_MIN(n, (u32)(end - p));
    n = GUS_MIN(n, size - 1UL);
    memcpy(buf, p, (u16)n);
    buf[n] = 0;
}

static void take_entry(Activity *v, const JrEntry *e)
{
    char name[32];
    u32 no;
    int i;

    switch (e->kind) {
    case JR_AUTHOR:
        take_name(e, &no, name, sizeof name);
        i = intern(v->who, &v->nwho, WHO, name, 1);
        if (no < sizeof v->author)
            v->author[no] = (u8)(i < 0 ? 0xFF : i);
        break;
    case JR_NAME:
        take_name(e, NULL, v->note, sizeof v->note);
        break;
    case JR_OP:
        if (v->now.ops == 0)
            v->now.from = e->time;
        if (v->now.ops < 0xFFFF)
            v->now.ops++;
        v->now.to = e->time;
        v->now.who = e->author < sizeof v->author ? v->author[e->author]
                                                  : 0xFF;
        break;
    case JR_POINT:
    case JR_SNAPSHOT:
        if (v->now.ops > 0 || v->note[0]) {
            if (v->now.ops == 0) {
                v->now.from = e->time;
                v->now.who = e->author < sizeof v->author
                    ? v->author[e->author] : 0xFF;
            }
            v->now.to = e->time;
            v->now.saves = 1;
            v->now.what = A_SAVED;
            add(v, &v->now, v->note);
        }
        v->now.ops = v->now.saves = 0;
        v->note[0] = 0;
        break;
    }
    v->last = GUS_MAX(v->last, e->time);
}

/* The end of a document: when its file was changed, if that is not what the
 * journal says. In a directory one that has no changes is forgotten. */
static void end_doc(Activity *v)
{
    Act a;

    if (!v->single && !v->changed) {
        mem_pfree(v->name[--v->nname]);
        return;
    }
    if (v->last != 0 && v->mtime <= v->last + LATER)
        return;
    memset(&a, 0, sizeof a);
    a.from = a.to = v->mtime;
    a.name = v->now.name;
    a.who = 0xFF;
    a.what = A_FILE;
    add(v, &a, "");
}

/* Opens the journal of the document at path. */
static void begin_doc(Activity *v, const char *path)
{
    const char *name = path;
    char jpath[GUS_PATH_MAX];
    u16 n = (u16)strlen(v->root);
    OsStat st;
    JrReader jr;
    JrHead h;
    i32 end;
    int i;

    if (os_stat(path, &st) != GE_OK || st.is_dir)
        return;
    if (strncmp(path, v->root, n) == 0 && path[n] != 0)
        name = path + n + (path[n] == '/');
    i = intern(v->name, &v->nname, NAMES, name, 0);
    if (i < 0) {
        v->full = 1;
        return;
    }
    memset(&v->now, 0, sizeof v->now);
    memset(v->author, 0xFF, sizeof v->author);
    v->now.name = (u16)i;
    v->now.who = 0xFF;
    v->note[0] = 0;
    v->mtime = st.mtime;
    v->last = 0;
    v->lost = v->changed = 0;
    v->j.f = -1;
    if (os_path_sidecar(jpath, sizeof jpath, path, 'j') == GE_OK)
        v->j.f = os_open(jpath, OS_RD);
    if (v->j.f >= 0) {
        end = os_seek(v->j.f, 0, OS_SEEK_END);
        v->j.size = end > 0 ? (u32)end : 0;
        if (jr_rd_open(&jr, v->j.f, 0, v->j.size) == GE_OK &&
            jr_rd_header(&jr, &h) == GE_OK) {
            v->pos = h.len;
            return;
        }
        os_close(v->j.f);
        v->j.f = -1;
    }
    end_doc(v);
}

/* Behind damage it goes on with the next save. GE_OK: there may be one. */
static int find_save(Activity *v)
{
    const u32 end = GUS_MIN(v->pos + RESYNC, v->j.size);
    const int rc = jr_resync(v->j.f, &v->pos, end);

    if (rc == GE_OK)
        v->lost = 0;
    else if (rc == GE_NOTFOUND && v->pos >= end && end < v->j.size)
        return GE_OK;
    return rc;
}

/* Reads on in the journal. */
static void read_journal(Activity *v)
{
    const u32 t0 = os_ticks();
    JrReader jr;
    JrEntry e;
    int n, rc;

    rc = v->lost ? find_save(v) : GE_OK;
    if (rc == GE_OK && v->lost)
        return;
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, v->j.f, v->pos, v->j.size);
    for (n = 0; n < ENTRIES && rc == GE_OK; n++) {
        rc = jr_next(&jr, doc_opbuf, &e);
        if (rc == GE_OK) {
            take_entry(v, &e);
            v->pos = e.end;
            if ((n & 7) == 7 && os_ticks() - t0 >= READ_MS)
                return;
        } else if (rc == GE_FORMAT) {
            v->pos++;
            v->now.ops = 0;
            v->lost = 1;
            return;
        }
    }
    if (rc == GE_OK)
        return;
    os_close(v->j.f);
    v->j.f = -1;
    if (v->now.ops > 0) {
        v->now.what = A_OPEN;
        add(v, &v->now, "");
    }
    end_doc(v);
}

/* The end of the work, or the user has had enough of it. */
static void stop(DkList *l)
{
    Activity *v = act_of(l);

    find_end(v->find);
    v->find = NULL;
    if (v->j.f >= 0) {
        os_close(v->j.f);
        v->j.f = -1;
        if (!v->single && !v->changed)
            mem_pfree(v->name[--v->nname]);
    }
    l->busy = 0;
    show(l);
}

/* A slice of work. */
static int act_idle(DkList *l)
{
    Activity *v = act_of(l);
    FindStats st;
    FindHit hit;
    int rc;

    if (os_ticks() - v->shown >= SHOW_MS)
        show(l);
    if (v->j.f >= 0) {
        read_journal(v);
        if (v->j.f >= 0 || v->find != NULL)
            return 1;
    } else if (v->find != NULL) {
        rc = find_next(v->find, FIND_SLICE_MS, &hit);
        if (rc == GE_OK)
            begin_doc(v, find_path(v->find));
        find_stats(v->find, &st);
        v->files = st.files;
        if (rc == GE_OK || rc == GE_BUSY)
            return 1;
    }
    stop(l);
    return 0;
}

/* ================= the window ================= */

static void act_head(DkList *l, char *buf, u16 size)
{
    const Activity *v = act_of(l);

    if (v->single)
        gus_fmt(buf, size, tui_str(STR_DA_ONE), v->root);
    else if (l->busy)
        gus_fmt(buf, size, tui_str(STR_DA_READING), tui_esc_name(),
                (unsigned)v->nname, (unsigned long)v->files, v->root);
    else if (v->stopped)
        gus_fmt(buf, size, tui_str(STR_DA_STOPPED), (unsigned)v->nname,
                (unsigned long)v->files, v->root);
    else if (v->n == 0)
        gus_fmt(buf, size, tui_str(STR_DA_NONE), v->root);
    else
        gus_fmt(buf, size, tui_str((u16)(v->full ? STR_DA_FULL
                                                 : STR_DA_DONE)),
                (unsigned)v->nname, v->root);
    (void)os_path_show(buf);
}

static int act_row(DkList *l, u16 i, char *buf, u16 size)
{
    const Activity *v = act_of(l);
    const Act *a = &v->act[i];
    char day[11], from[6], to[6], what[60], who[13];
    GusDate d;

    gus_date_from_time(a->from + (u32)os_tz_offset(a->from), &d);
    gus_fmt_hm(from, &d);
    if (day_of(a->from) != day_of(a->to))
        gus_strlcpy(from, "...", sizeof from);
    gus_date_from_time(a->to + (u32)os_tz_offset(a->to), &d);
    gus_fmt_date(day, &d);
    gus_fmt_hm(to, &d);
    if (a->what == A_FILE)
        gus_strlcpy(what, tui_str(STR_DA_FILE), sizeof what);
    else if (a->what == A_OPEN)
        gus_fmt(what, sizeof what, tui_str(STR_DA_OPEN), (unsigned)a->ops);
    else if (v->single)
        gus_fmt(what, sizeof what, tui_str(STR_DA_SAVE), (unsigned)a->ops,
                v->label != NULL ? v->label[i] : "");
    else
        gus_fmt(what, sizeof what, tui_str(STR_DA_SAVES), (unsigned)a->ops,
                (unsigned)a->saves);
    /* The day only where it begins. */
    if (i > l->top && day_of(v->act[i - 1].to) == day_of(a->to))
        memset(day, ' ', 10);
    gus_strlcpy(who, a->who < v->nwho ? v->who[a->who]
                : a->what == A_FILE ? "" : "?", sizeof who);
    gus_fmt(buf, size, "%s  %5s-%s  %-12s %-28s %s", day, from, to,
            who,
            what, v->single ? "" : v->name[a->name]);
    if (!v->single)
        (void)os_path_show(buf);
    return a->what == A_FILE ? TR_TEXT_DIM : TR_TEXT;
}

static int act_command(DkList *l, u16 cmd)
{
    const Activity *v = act_of(l);
    char path[GUS_PATH_MAX];
    int rc = GE_OK;

    if (cmd != CMD_DESK_SELECT && cmd != CMD_FOUND_VIEW)
        return GE_UNSUPPORTED;
    if (l->count == 0)
        return GE_NOTFOUND;
    if (v->single)
        gus_strlcpy(path, v->root, sizeof path);
    else
        rc = os_path_join(path, sizeof path, v->root,
                          v->name[v->act[l->cur].name]);
    if (rc != GE_OK)
        return rc;
    if (cmd == CMD_FOUND_VIEW)
        return desk_view(path);
    return v->single ? app_open(path) : dk_activity(path);
}

static void act_free(Activity *v)
{
    u16 i;

    find_end(v->find);
    if (v->j.f >= 0)
        os_close(v->j.f);
    if (v->bufs)
        doc_bufs_put();
    for (i = 0; i < v->nname; i++)
        mem_pfree(v->name[i]);
    for (i = 0; i < v->nwho; i++)
        mem_pfree(v->who[i]);
    mem_pfree(v->label);
    mem_pfree(v->act);
    mem_pfree(v);
}

static void act_destroy(DkList *l)
{
    act_free(act_of(l));
}

/* Esc ends the reading. */
static int act_event(TuiWin *w, const TuiEvent *ev)
{
    DkList *l = (DkList *)tui_win_data(w);

    if (ev->type == TUI_EV_KEY && ev->key == SK_ESC && l->busy) {
        act_of(l)->stopped = 1;
        stop(l);
        return 1;
    }
    return dk_list_event(w, ev);
}

static const TuiWinClass act_class = {
    "activity", KC_DKLIST, MENU_DKLIST, dk_list_paint, act_event,
    dk_list_command, dk_list_state, NULL, dk_list_destroy, dk_list_idle
};
static const u16 act_commands[] = { CMD_DESK_SELECT, CMD_FOUND_VIEW, 0 };
static const u16 act_hint[] = {
    CMD_DESK_SELECT, CMD_FOUND_VIEW, CMD_WINDOW_CLOSE, 0
};
static const DkListHost act_host = {
    &act_class, STR_DA_HINT, act_hint, act_commands, act_head, act_row, NULL,
    act_command, act_idle, act_destroy
};

int desk_activity(const char *path)
{
    return dk_activity(path);
}

int dk_activity(const char *path)
{
    char title[GUS_PATH_MAX + 20], home[GUS_PATH_MAX];
    Activity *v = (Activity *)mem_pcalloc(sizeof *v);
    const char *root;
    FindQuery q;
    OsStat st;
    DkList *l;
    int rc = v != NULL ? GE_OK : GE_NOMEM;

    if (rc == GE_OK) {
        v->j.f = -1;
        v->act = (Act *)mem_palloc(RECS * sizeof *v->act);
        rc = v->act == NULL ? GE_NOMEM : os_dir_home(home, sizeof home);
    }
    if (rc == GE_OK) {
        rc = doc_bufs_get();
        v->bufs = rc == GE_OK;
    }
    if (rc == GE_OK)
        rc = os_path_abs(v->root, sizeof v->root,
                         path != NULL ? path : app_setting("home.dir", home));
    if (rc == GE_OK)
        rc = os_stat(v->root, &st);
    if (rc == GE_OK && !st.is_dir) {
        v->single = 1;                  /* without memory: no comments */
        v->label = (char (*)[32])mem_palloc(RECS * sizeof *v->label);
    } else if (rc == GE_OK) {
        memset(&q, 0, sizeof q);
        gus_strlcpy(q.exts, "gw;gs;gc;grf;gss;txt;md", sizeof q.exts);
        root = v->root;
        rc = find_begin(&v->find, &q, &root, 1);
    }
    if (rc != GE_OK) {
        if (v != NULL)
            act_free(v);
        tui_error(tui_str(STR_CANNOT_SHOW), rc);
        return rc;
    }
    gus_fmt(title, sizeof title, tui_str(STR_DA_TITLE), v->root);
    (void)os_path_show(title);
    l = dk_list_open(&act_host, v, title);
    if (l == NULL) {
        act_free(v);
        return GE_NOMEM;
    }
    if (v->single)
        begin_doc(v, v->root);
    show(l);
    l->busy = (u8)(v->find != NULL || v->j.f >= 0);
    return GE_OK;
}
