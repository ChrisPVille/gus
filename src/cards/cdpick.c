/* cdpick.c -- choosing a contact, for other modules. */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define SLICE_MS 10

typedef struct Pick {
    TuiDlg *d;
    RecBook *book;
    RecView *view;
    CdMap map;
    int what;
    u8 changed;                 /* rows to be shown */
    u8 fresh;                   /* another text: from the top */
    u16 from;                   /* the first that is new */
} Pick;

/* Name and company, or the address for mail. */
static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Pick *p = (const Pick *)ctx;
    RecNo no = rec_view_at(p->view, row);
    u16 n;

    buf[0] = 0;
    if (no == REC_NONE)
        return;
    cd_sort_name(p->book->set, &p->map, no, buf, size);
    n = (u16)strlen(buf);
    if (n + 4U < size &&
        rec_get(p->book->set, no,
                p->map.f[p->what == CARDS_EMAIL ? CF_EMAIL : CF_ORG],
                buf + n + 2, (u16)(size - n - 2)) > 0)
        buf[n] = buf[n + 1] = ' ';
}

static void on_view(void *ctx, RecView *v, int what, u16 row)
{
    Pick *p = (Pick *)ctx;

    (void)v;
    if (what == REC_CH_ALL)
        row = 0;
    if (!p->changed || row < p->from)
        p->from = row;
    p->changed = 1;
}

/* Shows new rows. Where the user has gone stays highlighted. */
static void show(Pick *p)
{
    const u16 sel = p->fresh ? 0 : tui_dlg_get_sel(p->d, ID_CD_PICK_LIST);
    const u16 count = rec_view_count(p->view);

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
    int more = rec_view_busy(p->view) && rec_view_slice(p->view, SLICE_MS);

    show(p);
    return more;
}

/* Enter may come before the row it means. Returns 0 if there is none. */
static int chosen(Pick *p)
{
    int ok = rec_view_wait(p->view, p->fresh ? 0
                           : tui_dlg_get_sel(p->d, ID_CD_PICK_LIST));

    show(p);
    return ok;
}

static int filter(Pick *p)
{
    char text[32];
    RecFilter f;

    memset(&f, 0, sizeof f);
    p->fresh = 1;
    tui_dlg_get_text(p->d, ID_CD_PICK_FIND, text, sizeof text);
    if (text[0])
        rec_filter_add(&f, REC_HAS, REC_ANY, text);
    if (p->what == CARDS_EMAIL)
        rec_filter_add(&f, REC_EMPTY | REC_NOT, p->map.f[CF_EMAIL], NULL);
    return rec_view_filter(p->view, &f);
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

/* The answer in the form asked for. */
static void answer(const Pick *p, RecNo no, char *buf, u16 size)
{
    const RecSet *s = p->book->set;
    char name[80], mail[80];
    int i;
    u16 n = 0;

    cd_name(s, &p->map, no, name, sizeof name);
    buf[0] = 0;
    switch (p->what) {
    case CARDS_REF:
        gus_fmt(buf, size, "%lu %s", (unsigned long)rec_id(s, no), name);
        break;
    case CARDS_EMAIL:
        rec_get(s, no, p->map.f[CF_EMAIL], mail, sizeof mail);
        gus_fmt(buf, size, "%s <%s>", name, mail);
        break;
    case CARDS_ADDRESS:
        for (i = 0; n + 2U < size &&
             cd_address(s, &p->map, no, i, buf + n, (u16)(size - n - 1));
             i++) {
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

int cards_pick(int what, char *buf, u16 size)
{
    char path[GUS_PATH_MAX];
    Pick p;
    RecNo no = REC_NONE;
    int rc;

    memset(&p, 0, sizeof p);
    p.what = what;
    rc = app_module_use(&cards_module);
    if (rc == GE_OK)
        rc = rec_default_path(path, sizeof path, tui_str(STR_CD_FILE));
    if (rc != GE_OK) {
        tui_error(tui_str(STR_CD_FILE), rc);
        return 0;
    }
    if (rec_book_open(&p.book, &cd_type, path, 1) != GE_OK)
        return 0;
    cd_map(&p.map, p.book->set);
    if (rec_view_new(&p.view, p.book->set, NULL) == GE_OK) {
        rec_view_notify(p.view, on_view, &p);
        p.d = tui_dlg_create(DLG_CD_PICK, pick_proc, &p);
        if (p.d != NULL) {
            tui_dlg_link(p.d, ID_CD_PICK_LIST);
            p.d->idle = pick_idle;
        }
        if (tui_dlg_run(p.d) == IDOK)
            no = rec_view_at(p.view, tui_dlg_get_sel(p.d, ID_CD_PICK_LIST));
        tui_dlg_free(p.d);
        if (no != REC_NONE)
            answer(&p, no, buf, size);
        rec_view_free(p.view);
    } else {
        tui_error(tui_str(STR_CD_FILE), GE_NOMEM);
    }
    rec_book_release(p.book);
    return no != REC_NONE;
}
