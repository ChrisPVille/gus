/* cdpick.c -- choosing a contact, for other modules: in the user's own book and
 * in those of others that he shares (CD-2). */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define SLICE_MS 10
#define KEYS "cdmail"           /* RecKeys: a byte, 1 if there is an address
                                 * for mail or it is a group */

typedef struct Source {
    RecBook *book;
    RecView *view;
    RecKeys *keys;              /* for CARDS_EMAIL */
    CdMap map;
    char name[14];              /* "" for the own book */
    u8 lost;                    /* there was no memory to look in it */
} Source;

typedef struct Pick {
    TuiDlg *d;
    Source src[1 + CD_BOOKS];
    int n;                      /* sources */
    int what;
    u8 changed;                 /* rows to be shown */
    u8 fresh;                   /* another text: from the top */
    u16 from;                   /* the first that is new */
    Source *of;                 /* the answer */
    RecNo no;
} Pick;

/* ================= the books ================= */

void cd_shared(int i, char *path, u16 size)
{
    char key[14];

    gus_fmt(key, sizeof key, "cards.book%d", i + 1);
    gus_strlcpy(path, app_setting(key, ""), size);
}

static void mail_key(void *ctx, RecNo no, void *key)
{
    const Source *s = (const Source *)ctx;
    u8 *k = (u8 *)key;

    k[0] = (u8)(rec_get(s->book->set, no, s->map.f[CF_EMAIL], NULL, 0) > 0 ||
                cd_is_group(s->book->set, &s->map, no));
    k[1] = 0;
}

static void on_view(void *ctx, RecView *v, int what, u16 row);

/* Takes over one use of the book. */
static int add_source(Pick *p, RecBook *b, const char *name)
{
    Source *s = &p->src[p->n];
    int rc;

    s->book = b;
    cd_map(&s->map, b->set);
    gus_strlcpy(s->name, name, sizeof s->name);
    rc = rec_view_new(&s->view, b->set, NULL);
    if (rc == GE_OK && p->what == CARDS_EMAIL &&
        rec_keys_of(b->set, KEYS) == NULL)
        rc = rec_keys_new(&s->keys, b->set, KEYS, 2, mail_key, s);
    if (rc != GE_OK) {
        rec_view_free(s->view);
        rec_book_release(b);
        memset(s, 0, sizeof *s);
        return rc;
    }
    rec_view_notify(s->view, on_view, p);
    p->n++;
    return GE_OK;
}

static void drop_sources(Pick *p)
{
    while (p->n > 0) {
        Source *s = &p->src[--p->n];

        rec_view_free(s->view);
        if (s->keys != NULL)
            rec_keys_free(s->keys);
        rec_book_release(s->book);
    }
}

/* The own book, which is made if need be. */
static int own_book(RecBook **b)
{
    char path[GUS_PATH_MAX];
    int rc = app_module_use(&cards_module);

    if (rc == GE_OK)
        rc = rec_default_path(path, sizeof path, tui_str(STR_CD_FILE));
    if (rc != GE_OK) {
        tui_error(tui_str(STR_CD_FILE), rc);
        return rc;
    }
    return rec_book_open(b, &cd_type, path, 1);
}

/* A book that cannot be had now, on a server that is off say, is told of on
 * the status line only: the others are still of use. */
static void add_shared(Pick *p)
{
    char path[GUS_PATH_MAX], name[14], rest[80], shown[100], *dot;
    RecBook *b;
    int i, rc;

    for (i = 0; i < CD_BOOKS; i++) {
        cd_shared(i, path, sizeof path);
        if (path[0] == 0)
            continue;
        gus_strlcpy(name, os_path_base(path), sizeof name);
        dot = strrchr(name, '.');
        if (dot != NULL)
            *dot = 0;
        rc = rec_book_peek(&b, &cd_type, path);
        if (rc == GE_OK)
            rc = add_source(p, b, name);
        if (rc != GE_OK) {
            gus_fmt(rest, sizeof rest, tui_str(STR_CD_NO_SHARED), "",
                    tui_reason(rc));
            tui_status_msgf(tui_str(STR_CD_NO_SHARED),
                            app_path_fit(shown, sizeof shown, path, rest),
                            tui_reason(rc));
        }
    }
}

/* ================= rows ================= */

static u16 count_of(const Source *s)
{
    return s->lost ? 0 : rec_view_count(s->view);
}

/* The rows of the first book, then those of the next. */
static RecNo at_row(const Pick *p, u16 row, const Source **s)
{
    int i;

    for (i = 0; i < p->n; i++) {
        *s = &p->src[i];
        if (row < count_of(*s))
            return rec_view_at((*s)->view, row);
        row = (u16)(row - count_of(*s));
    }
    return REC_NONE;
}

static u16 rows(const Pick *p)
{
    u16 n = 0;
    int i;

    for (i = 0; i < p->n; i++)
        n = (u16)(n + count_of(&p->src[i]));
    return n;
}

/* Name and company, or the address for mail; and whose book it is. */
static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Pick *p = (const Pick *)ctx;
    const Source *s;
    RecNo no = at_row(p, row, &s);
    u16 n;

    buf[0] = 0;
    if (no == REC_NONE)
        return;
    cd_sort_name(s->book->set, &s->map, no, buf, size);
    n = (u16)strlen(buf);
    if (n + 4U < size) {
        if (cd_is_group(s->book->set, &s->map, no))
            gus_strlcpy(buf + n + 2, tui_str(STR_CD_IS_GROUP),
                        (u16)(size - n - 2));
        else if (rec_get(s->book->set, no,
                         s->map.f[p->what == CARDS_EMAIL ? CF_EMAIL : CF_ORG],
                         buf + n + 2, (u16)(size - n - 2)) == 0)
            buf[n + 2] = 0;
        if (buf[n + 2])
            buf[n] = buf[n + 1] = ' ';
    }
    if (s->name[0]) {
        gus_strlcat(buf, "  [", size);
        gus_strlcat(buf, s->name, size);
        gus_strlcat(buf, "]", size);
    }
}

static void on_view(void *ctx, RecView *v, int what, u16 row)
{
    Pick *p = (Pick *)ctx;
    int i;

    if (what == REC_CH_ALL)
        row = 0;
    for (i = 0; i < p->n && p->src[i].view != v; i++)
        row = (u16)(row + count_of(&p->src[i]));
    if (!p->changed || row < p->from)
        p->from = row;
    p->changed = 1;
}

/* Shows new rows. Where the user has gone stays highlighted. */
static void show(Pick *p)
{
    const u16 sel = p->fresh ? 0 : tui_dlg_get_sel(p->d, ID_CD_PICK_LIST);
    const u16 count = rows(p);

    if (!p->changed)
        return;
    p->changed = p->fresh = 0;
    tui_dlg_list_from(p->d, ID_CD_PICK_LIST, count, p->from);
    if (sel > 0 && sel < count)
        tui_dlg_set_sel(p->d, ID_CD_PICK_LIST, sel);
}

static int pick_idle(void *ctx)
{
    Pick *p = (Pick *)ctx;
    int i, more = 0;

    for (i = 0; i < p->n && !more; i++)
        more = rec_view_busy(p->src[i].view) &&
            (rec_view_slice(p->src[i].view, SLICE_MS) || i + 1 < p->n);
    show(p);
    return more;
}

/* Enter may come before the row it means. Returns 0 if there is none. */
static int chosen(Pick *p)
{
    const Source *s;
    u16 want = p->fresh ? 0 : tui_dlg_get_sel(p->d, ID_CD_PICK_LIST);
    int i;

    for (i = 0; i < p->n && at_row(p, want, &s) == REC_NONE; i++) {
        u16 before = 0;
        int k;

        for (k = 0; k < i; k++)
            before = (u16)(before + count_of(&p->src[k]));
        if (want >= before && !p->src[i].lost)
            (void)rec_view_wait(p->src[i].view, (u16)(want - before));
    }
    show(p);
    return at_row(p, want, &s) != REC_NONE;
}

static int filter(Pick *p)
{
    char text[32];
    RecFilter f;
    RecTest *t;
    int i, rc = GE_OK, one;

    p->fresh = 1;
    tui_dlg_get_text(p->d, ID_CD_PICK_FIND, text, sizeof text);
    for (i = 0; i < p->n; i++) {
        memset(&f, 0, sizeof f);
        if (p->what == CARDS_EMAIL &&
            (t = rec_filter_add(&f, REC_KEY8, 0, KEYS)) != NULL)
            t->lo = t->hi = 1;
        if (text[0])
            rec_filter_add(&f, REC_HAS, REC_ANY, text);
        one = rec_view_filter(p->src[i].view, &f);
        /* Rows that do not fit what was typed must not be there: Enter would
         * take one of them. */
        p->src[i].lost = (u8)(one != GE_OK);
        if (one != GE_OK)
            rc = one;
    }
    p->changed = 1;
    p->from = 0;
    if (rc != GE_OK)
        tui_status_msg(tui_reason(rc));
    return rc;
}

static int pick_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Pick *p = (Pick *)ctx;

    if (msg == TUI_DM_INIT) {
        tui_dlg_list(d, ID_CD_PICK_LIST, 0, row_text, p);
        p->changed = 1;
        (void)filter(p);
    }
    if (msg == TUI_DM_CHANGE && id == ID_CD_PICK_FIND)
        (void)filter(p);
    if (msg == TUI_DM_BUTTON && id == IDOK && !chosen(p)) {
        scr_bell();
        return 1;
    }
    return 0;
}

/* Lets the user choose; p->of and p->no are the answer. The sources stay. */
static int run(Pick *p)
{
    const Source *s = NULL;

    p->no = REC_NONE;
    p->d = tui_dlg_create(DLG_CD_PICK, pick_proc, p);
    if (p->d != NULL) {
        tui_dlg_link(p->d, ID_CD_PICK_LIST);
        p->d->idle = pick_idle;
    }
    if (tui_dlg_run(p->d) == IDOK)
        p->no = at_row(p, tui_dlg_get_sel(p->d, ID_CD_PICK_LIST), &s);
    p->of = &p->src[p->no != REC_NONE ? s - p->src : 0];
    tui_dlg_free(p->d);
    return p->no != REC_NONE;
}

static Pick *begin(int what)
{
    Pick *p = (Pick *)mem_pcalloc(sizeof *p);
    RecBook *b;
    int rc;

    if (p == NULL) {
        tui_error(tui_str(STR_CD_FILE), GE_NOMEM);
        return NULL;
    }
    p->what = what;
    if (own_book(&b) != GE_OK) {
        mem_pfree(p);
        return NULL;
    }
    rc = add_source(p, b, "");
    if (rc != GE_OK) {
        tui_error(tui_str(STR_CD_FILE), GE_NOMEM);
        mem_pfree(p);
        return NULL;
    }
    if (what != CARDS_REF)
        add_shared(p);
    return p;
}

static void end(Pick *p)
{
    drop_sources(p);
    mem_pfree(p);
}

/* ================= the answer ================= */

/* A contact in the form asked for. */
static void text_of(const RecSet *s, const CdMap *m, RecNo no, int what,
                    char *buf, u16 size)
{
    char name[80], mail[80];
    int i;
    u16 n = 0;

    cd_name(s, m, no, name, sizeof name);
    buf[0] = 0;
    switch (what) {
    case CARDS_REF:
        gus_fmt(buf, size, "%lu %s", (unsigned long)rec_id(s, no), name);
        break;
    case CARDS_EMAIL:
        if (rec_get(s, no, m->f[CF_EMAIL], mail, sizeof mail) > 0)
            gus_fmt(buf, size, "%s <%s>", name, mail);
        break;
    case CARDS_ADDRESS:
        for (i = 0; n + 2U < size &&
             cd_address(s, m, no, i, buf + n, (u16)(size - n - 1)); i++) {
            n = (u16)(n + strlen(buf + n));
            buf[n++] = '\n';
            buf[n] = 0;
        }
        break;
    default:
        gus_strlcpy(buf, name, size);
        break;
    }
}

/* Calls fn for the contact, or each person of the group. */
static int each(const Pick *p, CardsFn fn, void *ctx)
{
    const RecSet *s = p->of->book->set;
    u32 *id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    char text[200];
    u16 n = 0, i;
    int count = 0;

    if (id != NULL)
        n = cd_people(s, &p->of->map, rec_id(s, p->no), id);
    for (i = 0; i < n; i++) {
        text_of(s, &p->of->map, rec_find(s, id[i]), p->what, text,
                sizeof text);
        if (text[0]) {
            fn(ctx, text);
            count++;
        }
    }
    mem_pfree(id);
    return count;
}

typedef struct Joined {
    char *buf;
    u16 size;
} Joined;

/* Adds a person that fits. */
static void join(void *ctx, const char *text)
{
    const Joined *j = (const Joined *)ctx;
    const u16 n = (u16)strlen(j->buf);

    if (n + strlen(text) + 3 > j->size)
        return;
    if (n > 0)
        gus_strlcat(j->buf, ", ", j->size);
    gus_strlcat(j->buf, text, j->size);
}

int cards_pick(int what, char *buf, u16 size)
{
    Pick *p = begin(what);
    Joined j;
    int ok = 0;

    if (p == NULL)
        return 0;
    if (run(p)) {
        ok = 1;
        if (what == CARDS_EMAIL &&
            cd_is_group(p->of->book->set, &p->of->map, p->no)) {
            j.buf = buf;
            j.size = size;
            buf[0] = 0;
            ok = each(p, join, &j) > 0;
        } else {
            text_of(p->of->book->set, &p->of->map, p->no, what, buf, size);
        }
    }
    end(p);
    return ok;
}

int cards_pick_each(int what, CardsFn fn, void *ctx)
{
    Pick *p = begin(what);
    int n = 0;

    if (p == NULL)
        return 0;
    if (run(p))
        n = each(p, fn, ctx);
    end(p);
    return n;
}

u32 cd_pick_in(RecBook *b)
{
    Pick *p = (Pick *)mem_pcalloc(sizeof *p);
    u32 id = 0;

    if (p == NULL)
        return 0;
    p->what = CARDS_REF;
    b->uses++;
    if (add_source(p, b, "") == GE_OK && run(p))
        id = rec_id(b->set, p->no);
    end(p);
    return id;
}

int cards_me(int what, char *buf, u16 size)
{
    char path[GUS_PATH_MAX];
    const u32 id = (u32)app_setting_num("cards.me", 0);
    RecBook *b;
    CdMap map;
    RecNo no;
    OsStat st;

    buf[0] = 0;
    if (id == 0 ||
        rec_default_path(path, sizeof path, tui_str(STR_CD_FILE)) != GE_OK ||
        os_stat(path, &st) != GE_OK ||
        rec_book_peek(&b, &cd_type, path) != GE_OK)
        return 0;
    cd_map(&map, b->set);
    no = rec_find(b->set, id);
    if (no != REC_NONE)
        text_of(b->set, &map, no, what, buf, size);
    rec_book_release(b);
    return buf[0] != 0;
}

/* ================= which books are shared ================= */

static void set_shared(int i, const char *path)
{
    char key[14];
    int rc;

    gus_fmt(key, sizeof key, "cards.book%d", i + 1);
    rc = app_setting_set(key, path);
    if (rc != GE_OK)
        tui_error(tui_str(STR_CD_BOOKS), rc);
}

/* Asks for one more. */
static void share_one(int i)
{
    char path[GUS_PATH_MAX], schema[REC_NAME_MAX];
    int rc;

    gus_strlcpy(path, app_setting("home.dir", "."), sizeof path);
    if (tui_file_dialog(tui_str(STR_CD_BOOKS), path, sizeof path, "grf",
                        TUI_FD_OPEN) != IDOK)
        return;
    rc = rec_file_schema(path, schema, sizeof schema);
    if (rc == GE_OK && strcmp(schema, "cards") != 0)
        rc = GE_FORMAT;
    if (rc == GE_OK && strlen(path) >= APP_VALUE_MAX)
        rc = GE_TOOBIG;
    if (rc != GE_OK)
        tui_error(os_path_base(path), rc);
    else
        set_shared(i, path);
}

void cd_books_dialog(void)
{
    char (*path)[GUS_PATH_MAX] =
        (char (*)[GUS_PATH_MAX])mem_palloc((CD_BOOKS + 1) * GUS_PATH_MAX);
    char open[24], drop[24];
    const char *item[CD_BOOKS + 1], *how[2];
    const char *topic = tui_help_context("cards.shared");
    int slot[CD_BOOKS + 1], n, i, empty, k = -1;

    gus_strlcpy(open, tui_str(STR_CD_BOOK_OPEN), sizeof open);
    gus_strlcpy(drop, tui_str(STR_CD_BOOK_DROP), sizeof drop);
    how[0] = open;
    how[1] = drop;
    while (path != NULL) {
        for (i = n = 0, empty = -1; i < CD_BOOKS; i++) {
            cd_shared(i, path[n], GUS_PATH_MAX);
            if (path[n][0]) {
                slot[n] = i;
                item[n] = path[n];
                n++;
            } else if (empty < 0) {
                empty = i;
            }
        }
        if (empty >= 0) {
            gus_strlcpy(path[n], tui_str(STR_CD_BOOK_NEW), GUS_PATH_MAX);
            slot[n] = -1;
            item[n] = path[n];
            n++;
        }
        i = tui_pick(tui_str(STR_CD_BOOKS), item, n, 0);
        if (i < 0)
            break;
        if (slot[i] < 0) {
            share_one(empty);
            continue;
        }
        k = tui_pick(os_path_base(path[i]), how, 2, 0);
        if (k == 1)
            set_shared(slot[i], "");
        if (k == 0)
            break;
    }
    tui_help_context(topic);
    if (path != NULL && k == 0)
        (void)cd_open(path[i]);
    mem_pfree(path);
}
