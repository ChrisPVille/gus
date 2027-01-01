/* nttext.c -- finding notes: the list's filter also looks in their texts, in
 * idle time, and a title is chosen to make a link to it. */
#include "nt_int.h"
#include "gusdesk.h"
#include "gusfind.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define LEAVE 72000UL           /* a search takes 20 KB; notes need the rest */

/* ================= the filter in the texts ================= */

/* The words of the filter but for tags. "": they are too short to look for. */
static void words_of(const char *s, char *buf, u16 size)
{
    u16 n = 0, letters = 0;

    while (*s) {
        if (*s == '#') {
            while (*s && *s != ' ')
                s++;
        } else {
            for (; *s && *s != ' '; s++)
                if (*s != '"' && n + 2 < size) {
                    buf[n++] = *s;
                    letters++;
                }
            if (n > 0 && n + 2 < size)
                buf[n++] = ' ';
        }
        while (*s == ' ')
            s++;
    }
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    buf[letters > 1 ? n : 0] = 0;
}

static int begin(Notes *n)
{
    const char *const root = n->book.dir;
    FindQuery q;

    memset(&q, 0, sizeof q);
    words_of(n->book.filter, q.text, sizeof q.text);
    if (q.text[0] == 0)
        return GE_EOF;
    if (mem_avail() < LEAVE)
        return GE_NOMEM;
    strcpy(q.exts, "gw");
    q.per_file = 1;
    return find_begin(&n->seek, &q, &root, 1);
}

void nt_texts_end(Notes *n)
{
    find_end(n->seek);
    n->seek = NULL;
}

int nt_texts_slice(Notes *n, int now)
{
    NtBook *b = &n->book;
    FindHit hit;
    int rc;

    if (b->texts == NT_T_NEW) {
        nt_texts_end(n);
        if (b->filter[0] && !now && !tui_quiet())
            return 0;           /* the next letter makes it another search */
        b->texts = NT_T_ON;
        rc = b->filter[0] ? begin(n) : GE_EOF;
        if (rc == GE_OK)
            return 1;
    } else {
        rc = find_next(n->seek, FIND_SLICE_MS, &hit);
        if (rc == GE_OK && nt_hit(b, os_path_base(find_path(n->seek))))
            nt_list_changed(n);
        if (rc == GE_OK || rc == GE_BUSY)
            return 1;
    }
    nt_texts_end(n);
    b->texts = NT_T_DONE;
    if (b->filter[0] && nt_rows(b) == 0)
        tui_win_invalidate(n->win, 0, 0, nt_list_width(n), 0);
    return 0;
}

/* Enter with no note in the list: one may still be found. */
int nt_none_there(Notes *n)
{
    NtBook *b = &n->book;
    int rc = GE_OK;

    tui_progress_begin(tui_str(STR_NT_TITLE), tui_str(STR_NT_LOOKING));
    while (rc == GE_OK && nt_rows(b) == 0 && b->texts != NT_T_DONE) {
        (void)nt_texts_slice(n, 1);
        rc = tui_progress_update(0);
    }
    tui_progress_end();
    return rc == GE_OK && nt_rows(b) == 0 ? desk_search("", b->filter) : rc;
}

/* ================= a link to a note ================= */

/* What a link cannot have in it. */
static const char brackets[] = "[]\n\t";

typedef struct Choose {
    TuiDlg *d;
    const NtBook *b;
    MemH id;                    /* u16[]: the notes shown */
    u16 n, tested;              /* those of the order that were looked at:
                                 * twice, titles that begin so come first */
    u8 fresh;                   /* another text: from the top */
    char text[32];
} Choose;

static u16 id_at(MemH h, u16 row)
{
    const u16 id = ((const u16 *)mem_lock(h))[row];

    mem_unlock(h);
    return id;
}

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Choose *c = (const Choose *)ctx;

    nt_str(c->b, id_at(c->id, row), NT_S_TITLE, buf, size);
}

/* Looks at the next notes. 1: there are more. */
static int choose_idle(void *ctx)
{
    Choose *c = (Choose *)ctx;
    char title[NT_TITLE];
    const u16 was = c->n;
    const u16 all = c->b->n, len = (u16)strlen(c->text);
    u16 id, k, sel;
    int front;

    for (k = 0; k < 24 && c->tested < 2 * all; k++) {
        id = id_at(c->b->order, c->tested % all);
        nt_str(c->b, id, NT_S_TITLE, title, sizeof title);
        front = gus_strnicmp(title, c->text, len) == 0;
        if (c->tested++ < all ? !front
                              : front || gus_strstr(title, c->text, 1) == NULL)
            continue;
        ((u16 *)mem_lock(c->id))[c->n++] = id;
        mem_unlock(c->id);
    }
    if (c->fresh || c->n != was) {
        sel = c->fresh ? 0 : tui_dlg_get_sel(c->d, ID_NT_LINK_LIST);
        tui_dlg_list_from(c->d, ID_NT_LINK_LIST, c->n, c->fresh ? 0 : was);
        if (sel > 0)
            tui_dlg_set_sel(c->d, ID_NT_LINK_LIST, sel);
        c->fresh = 0;
    }
    return c->tested < 2 * all;
}

static int choose(TuiDlg *d, int msg, int id, void *ctx)
{
    Choose *c = (Choose *)ctx;

    if (msg == TUI_DM_INIT)
        tui_dlg_list(d, ID_NT_LINK_LIST, 0, row_text, c);
    if (msg == TUI_DM_INIT || (msg == TUI_DM_CHANGE && id == ID_NT_LINK_FIND)) {
        tui_dlg_get_text(d, ID_NT_LINK_FIND, c->text, sizeof c->text);
        c->n = c->tested = 0;
        c->fresh = 1;
        (void)choose_idle(c);
    }
    if (msg == TUI_DM_BUTTON && id == IDOK) {
        while (c->n == 0 && choose_idle(c))
            ;                   /* Enter may come before the row it means */
        if (c->n == 0) {
            scr_bell();
            return 1;
        }
    }
    return 0;
}

/* Puts what the link says into buf: the title, or the name of the file if the
 * title has brackets. */
static int choose_title(const NtBook *b, char *buf, u16 size)
{
    Choose *c = (Choose *)mem_pcalloc(sizeof *c);
    int rc = GE_NOMEM;
    u16 id;

    if (c == NULL)
        return rc;
    c->b = b;
    c->id = mem_alloc((u16)(NT_MAX * sizeof(u16)));
    c->d = c->id != 0 ? tui_dlg_create(DLG_NT_LINK, choose, c) : NULL;
    if (c->d != NULL) {
        tui_dlg_link(c->d, ID_NT_LINK_LIST);
        c->d->idle = choose_idle;
        rc = GE_CANCEL;
        if (tui_dlg_run(c->d) == IDOK) {
            id = id_at(c->id, tui_dlg_get_sel(c->d, ID_NT_LINK_LIST));
            rc = nt_str(b, id, NT_S_TITLE, buf, size);
            if (strpbrk(buf, brackets) != NULL) {
                rc = nt_str(b, id, NT_S_NAME, buf, size);
                if (os_path_ext(buf) > buf)
                    buf[os_path_ext(buf) - buf - 1] = 0;
            }
        }
        tui_dlg_free(c->d);
    }
    if (c->id != 0)
        mem_free(c->id);
    mem_pfree(c);
    return rc;
}

int nt_insert_link(Notes *n, const char *title)
{
    char buf[NT_TITLE + 4], text[NT_TITLE];
    u32 a, b;
    u16 k;
    int rc = GE_OK;

    if (n->focus != NT_EDIT || n->doc == NULL)
        return GE_UNSUPPORTED;
    text[0] = 0;
    if (title != NULL) {
        gus_strlcpy(text, title, sizeof text);
    } else if (ed_get_selection(n->v, &a, &b)) {
        if (b - a < sizeof text) {
            k = tx_read(n->tx->text, a, (u8 *)text, (u16)(b - a));
            text[k] = 0;
        }
        if (text[0] == 0 || strpbrk(text, brackets) != NULL) {
            tui_status_msg(tui_str(STR_NT_NO_WRAP));
            return GE_RANGE;
        }
    } else {
        nt_book_finish(&n->book);
        rc = choose_title(&n->book, text, sizeof text);
        if (rc == GE_NOMEM)
            tui_error(tui_str(STR_NT_TITLE), rc);
    }
    if (rc != GE_OK)
        return rc;
    gus_fmt(buf, sizeof buf, "[[%s]]", text);
    return ed_replace_selection(n->v, (const u8 *)buf, (u16)strlen(buf),
                                ED_ATTR_KEEP);
}
