/* tui_dlg.c -- dialogs: creation, access to the controls, the modal loop
 * with focus, keys and mouse.
 *
 * Keys in a dialog. Tab and Shift+Tab move the focus, and so do the arrow
 * keys where the control has no use for them. Radio buttons are one stop;
 * arrows choose among them. A hot letter works with Alt, after the key that
 * opens the menu elsewhere (F10, PF1), and alone too unless the control with
 * the focus takes letters itself (field, list, combo). Esc cancels at once: it
 * cannot wait for a letter as it does in a document window. Alt+O is OK and
 * Alt+C is Cancel unless a control has the letter; tools/grc.py sees to it that
 * few do. All other keys end here; no global command runs while a dialog is
 * open, except help and redraw.
 *
 * TUI_DM_CHANGE is sent for what the user does, not for the tui_dlg_set_*
 * calls. If the proc returns 0 for TUI_DM_ACTIVATE the default button is
 * pressed. If it returns 0 for IDHELP, help is opened.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>


/* ================= creation ================= */

/* Bytes a control needs for text that can change. */
static u16 text_bytes(const ResCtl *r)
{
    switch (r->kind) {
    case RC_EDIT:
        return (u16)(r->max + 1);
    case RC_COMBO:
        return (u16)(r->flags & RCF_EDIT ? r->max + 1 : 0);
    case RC_TEXT:
        return (u16)((u16)r->w * r->h + 1);
    case RC_LIST:
    case RC_PROGRESS:
    case RC_TREE:
    case RC_GRID:
        return 0;
    case RC_TABS:
        return (u16)(strlen(r->label) + 1);
    }
    return (u16)(r->w + 3);     /* a label with '&' */
}

/* Names in the label of tabs. */
static u16 pages(const char *s)
{
    u16 n = 1;

    for (; *s; s++)
        n = (u16)(n + (*s == '|'));
    return n;
}

static void init_ctl(Ctl *c, const ResCtl *r, char *buf)
{
    c->kind = r->kind;
    c->flags = r->flags;
    c->id = r->id;
    c->x = r->x;
    c->y = r->y;
    c->w = c->lv.w = r->w;
    c->h = c->lv.h = r->h;
    c->max = r->max;
    c->text = r->label;
    c->cap = text_bytes(r);
    if (c->cap) {
        c->buf = buf;           /* zeroed */
        if (tui_ctl_is_field(c))
            c->text = buf;
    }
    if (r->kind != RC_TEXT && r->kind != RC_TABS)
        c->hot = (u8)tui_label_hot(r->label);
    c->page = r->page;
    if (r->page > 1)
        c->st = CS_AWAY;
    if (r->kind == RC_TABS)
        c->lv.count = pages(r->label);
}

/* Control i of a table, or if that is NULL of a resource. */
static void get_ctl(const ResDlg *rd, const ResCtl *ctl, u16 i, ResCtl *rc)
{
    if (ctl != NULL)
        *rc = ctl[i];
    else
        tui_res_ctl(rd, i, rc);
}

void tui_dlg_title(TuiDlg *d, const char *title)
{
    gus_strlcpy(d->title, title, sizeof d->title);
}

TuiDlg *tui_dlg_build(const ResDlg *rd, const ResCtl *ctl, TuiDlgProc proc,
                      void *ctx)
{
    ResCtl rc;
    TuiDlg *d;
    char *buf;
    u32 size;
    u16 i, head;

    head = (u16)(sizeof *d + rd->count * sizeof(Ctl));
    size = head;
    for (i = 0; i < rd->count; i++) {
        get_ctl(rd, ctl, i, &rc);
        size += text_bytes(&rc);
    }
    if (size > MEM_BLOCK_MAX)
        return NULL;
    d = (TuiDlg *)mem_pcalloc((u16)size);
    if (d == NULL)
        return NULL;
    d->proc = proc;
    d->ctx = ctx;
    tui_dlg_title(d, rd->title);
    d->w = rd->w;
    d->h = rd->h;
    d->n = (i16)rd->count;
    d->focus = d->armed = d->link = -1;
    buf = (char *)d + head;
    for (i = 0; i < rd->count; i++) {
        get_ctl(rd, ctl, i, &rc);
        init_ctl(&d->ctl[i], &rc, buf);
        if (ctl != NULL && d->ctl[i].cap && !tui_ctl_is_field(&d->ctl[i])) {
            gus_strlcpy(buf, rc.label, d->ctl[i].cap);
            d->ctl[i].text = buf;
        }
        buf += d->ctl[i].cap;
    }
    return d;
}

TuiDlg *tui_dlg_create(u16 res, TuiDlgProc proc, void *ctx)
{
    ResDlg rd;
    TuiDlg *d;

    if (!tui_res_dlg(res, &rd))
        return NULL;
    d = tui_dlg_build(&rd, NULL, proc, ctx);
    if (d != NULL) {
        d->res = rd.mem;
        d->no = res;
    } else
        mem_pfree(rd.mem);
    return d;
}

void tui_dlg_free(TuiDlg *d)
{
    int i;

    if (d == NULL)
        return;
    tui_dlg_hide(d);
    for (i = 0; i < d->n; i++)
        if (d->ctl[i].kind == RC_GRID && d->ctl[i].ctx != NULL) {
            tui_grid_place((TuiGrid *)d->ctl[i].ctx, NULL, 0, 0, 0, 0);
            mem_pfree(d->ctl[i].ctx);
        }
    mem_pfree(d->res);
    mem_pfree(d);
}

/* ================= the controls ================= */

int tui_dlg_index(const TuiDlg *d, int id)
{
    int i;

    for (i = 0; i < d->n; i++)
        if (id != 0 && d->ctl[i].id == (u16)id)
            return i;
    return -1;
}

static Ctl *ctl_of(TuiDlg *d, int id, int *i)
{
    *i = tui_dlg_index(d, id);
    return *i >= 0 ? &d->ctl[*i] : NULL;
}

void tui_dlg_notify(TuiDlg *d, int msg, int i)
{
    if (d->proc != NULL)
        d->proc(d, msg, d->ctl[i].id, d->ctx);
}

void tui_dlg_set_text(TuiDlg *d, int id, const char *s)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL || c->buf == NULL)
        return;
    if (s != c->buf)
        gus_strlcpy(c->buf, s, c->cap);
    if (tui_ctl_is_field(c)) {
        tui_ctl_field_reset(d, i);
        return;
    }
    c->text = c->buf;
    if (c->kind != RC_TEXT)
        c->hot = (u8)tui_label_hot(c->text);
    tui_ctl_damage(d, i);
}

static int has_letter(const TuiDlg *d, int letter)
{
    int i;

    for (i = 0; i < d->n; i++)
        if (d->ctl[i].hot == letter || (d->ctl[i].kind == RC_TABS &&
                                        tui_ctl_tab_find(&d->ctl[i], -1,
                                                         letter) >= 0))
            return 1;
    return letter == 'o' || letter == 'c';
}

void tui_dlg_mark(TuiDlg *d, int id, const char *s)
{
    char buf[82];
    int i, k;
    Ctl *c = ctl_of(d, id, &i);

    if (c != NULL)
        c->hot = 0;             /* it may have the letter it had */
    for (i = 0; tui_label_hot(s) == 0 && s[i] && i < 80; i++) {
        k = gus_tolower((u8)s[i]);
        if (k >= 'a' && k <= 'z' && !has_letter(d, k)) {
            memcpy(buf, s, (size_t)i);
            buf[i] = '&';
            gus_strlcpy(buf + i + 1, s + i, (u16)(sizeof buf - i - 1));
            s = buf;
            break;
        }
    }
    tui_dlg_set_text(d, id, s);
}

void tui_dlg_text_ref(TuiDlg *d, int id, const char *s)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c != NULL && !tui_ctl_is_field(c)) {
        c->text = s;
        tui_ctl_damage(d, i);
    }
}

void tui_dlg_get_text(TuiDlg *d, int id, char *buf, u16 size)
{
    int i;
    const Ctl *c = ctl_of(d, id, &i);

    if (size == 0)
        return;
    buf[0] = 0;
    if (c == NULL)
        return;
    if (tui_ctl_is_list(c) || (c->kind == RC_COMBO && !tui_ctl_is_field(c)))
        gus_strlcpy(buf, tui_ctl_row(c, c->lv.sel), size);
    else
        gus_strlcpy(buf, c->text, size);
}

void tui_dlg_set_num(TuiDlg *d, int id, i32 v)
{
    char buf[12];

    gus_itoa(v, buf);
    tui_dlg_set_text(d, id, buf);
}

int tui_dlg_get_num(TuiDlg *d, int id, i32 *v)
{
    char buf[16];
    int n;

    tui_dlg_get_text(d, id, buf, sizeof buf);
    n = gus_atoi(buf, v);
    return n > 0 && buf[n] == 0;
}

/* Sets or clears the mark of a check box or radio button. */
static void set_on(TuiDlg *d, int i, int on)
{
    Ctl *c = &d->ctl[i];
    u8 st = (u8)(on ? c->st | CS_ON : c->st & ~CS_ON);

    if (st == c->st)
        return;
    c->st = st;
    if (d->win != NULL)
        tui_win_invalidate(d->win, c->x, c->y, 3, 1);
}

void tui_dlg_set_check(TuiDlg *d, int id, int on)
{
    int i = tui_dlg_index(d, id);

    if (i >= 0 && d->ctl[i].kind == RC_CHECK)
        set_on(d, i, on);
}

int tui_dlg_get_check(TuiDlg *d, int id)
{
    int i = tui_dlg_index(d, id);

    return i >= 0 && (d->ctl[i].st & CS_ON) != 0;
}

/* The radio group with control i: first and last. */
static void group_of(const TuiDlg *d, int i, int *a, int *b)
{
    *a = *b = i;
    while (*a > 0 && d->ctl[*a - 1].kind == RC_RADIO)
        --*a;
    while (*b < d->n - 1 && d->ctl[*b + 1].kind == RC_RADIO)
        ++*b;
}

void tui_dlg_set_radio(TuiDlg *d, int id)
{
    int i = tui_dlg_index(d, id), a, b, k;

    if (i < 0 || d->ctl[i].kind != RC_RADIO)
        return;
    group_of(d, i, &a, &b);
    for (k = a; k <= b; k++)
        set_on(d, k, k == i);
}

int tui_dlg_get_radio(TuiDlg *d, int id)
{
    int i = tui_dlg_index(d, id), a, b;

    if (i < 0 || d->ctl[i].kind != RC_RADIO)
        return 0;
    for (group_of(d, i, &a, &b); a <= b; a++)
        if (d->ctl[a].st & CS_ON)
            return d->ctl[a].id;
    return 0;
}

void tui_dlg_list(TuiDlg *d, int id, u16 count, TuiListFn fn, void *ctx)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL || (!tui_ctl_is_list(c) && c->kind != RC_COMBO))
        return;
    if (i == d->focus)
        tui_ctl_drop_close(d, 0);
    c->fn = fn;
    c->ctx = ctx;
    c->lv.count = count;
    if (c->lv.sel >= count)
        c->lv.sel = (u16)(count ? count - 1 : 0);
    tui_ctl_list_fit(&c->lv);
    tui_ctl_damage(d, i);
    tui_ctl_cursor(d);
}

void tui_dlg_tree(TuiDlg *d, int id, u16 count, TuiListFn fn, TuiTreeFn node,
                  void *ctx)
{
    int i = tui_dlg_index(d, id);

    if (i < 0 || d->ctl[i].kind != RC_TREE)
        return;
    d->ctl[i].node = node;
    tui_dlg_list(d, id, count, fn, ctx);
}

TuiGrid *tui_dlg_grid(TuiDlg *d, int id, const TuiGridHost *host, void *ctx,
                      u16 rows, u16 cols)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL || c->kind != RC_GRID)
        return NULL;
    if (c->ctx == NULL)
        c->ctx = mem_pcalloc(sizeof(TuiGrid));
    else
        (void)tui_grid_done((TuiGrid *)c->ctx, 0);
    if (c->ctx != NULL)
        tui_grid_init((TuiGrid *)c->ctx, host, ctx, rows, cols);
    tui_ctl_damage(d, i);
    return tui_ctl_grid(d, i);
}

void tui_dlg_list_from(TuiDlg *d, int id, u16 count, u16 from)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);
    int bar;

    if (c == NULL)
        return;
    bar = c->lv.count > c->lv.h;
    if (d->win == NULL || c->lv.top != 0 || c->lv.sel != 0 ||
        bar != (count > c->lv.h)) {
        from = 0;
    } else if (bar) {
        tui_win_invalidate(d->win, c->x + c->w - 1, c->y, 1, c->h);
    }
    c->lv.sel = c->lv.top = 0;
    c->lv.count = count;
    if (d->win != NULL && from < c->h)
        tui_win_invalidate(d->win, c->x, c->y + from, c->w, c->h - from);
    tui_ctl_cursor(d);
}

void tui_dlg_list_more(TuiDlg *d, int id, u16 count)
{
    int i, from;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL || count <= c->lv.count)
        return;
    from = c->lv.count > c->lv.h ? c->h : (int)c->lv.count;
    if (from < (int)c->h && count > c->lv.h)
        from = 0;               /* a scroll bar appears */
    c->lv.count = count;
    if (d->win == NULL)
        return;
    if (from < (int)c->h)
        tui_win_invalidate(d->win, c->x, c->y + from, c->w, c->h - from);
    else
        tui_win_invalidate(d->win, c->x + c->w - 1, c->y, 1, c->h);
}

void tui_dlg_set_sel(TuiDlg *d, int id, u16 row)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);
    TuiDlgProc proc = d->proc;

    if (c == NULL || (!tui_ctl_is_list(c) && c->kind != RC_COMBO &&
                      c->kind != RC_TABS))
        return;
    d->proc = NULL;             /* only the user's changes are reported */
    if (c->kind == RC_TABS)
        tui_dlg_page(d, i, row);
    else
        tui_ctl_list_go(d, i, row);
    d->proc = proc;
}

u16 tui_dlg_get_sel(TuiDlg *d, int id)
{
    int i = tui_dlg_index(d, id);

    return (u16)(i >= 0 ? d->ctl[i].lv.sel : 0);
}

void tui_dlg_set_progress(TuiDlg *d, int id, u16 permille)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL)
        return;
    permille = (u16)GUS_MIN(permille, 1000);
    /* A bar is at most 80 cells: steps below 1 % do not show. */
    if (permille / 10 != c->permille / 10)
        tui_ctl_damage(d, i);
    c->permille = permille;
}

void tui_dlg_refresh(TuiDlg *d, int id)
{
    tui_ctl_damage(d, tui_dlg_index(d, id));
}

void tui_dlg_size(TuiDlg *d, int w, int h)
{
    d->w = (u8)w;
    d->h = (u8)h;
}

void tui_dlg_place(TuiDlg *d, int id, int x, int y, int w, int h)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);

    if (c == NULL)
        return;
    c->st = (u8)(w ? c->st & ~CS_HIDDEN : c->st | CS_HIDDEN);
    c->x = (u8)x;
    c->y = (u8)y;
    c->w = c->lv.w = (u8)w;
    c->h = c->lv.h = (u8)h;
    tui_ctl_list_fit(&c->lv);
}

void tui_dlg_limit(TuiDlg *d, int id, u16 n)
{
    int i = tui_dlg_index(d, id);

    if (i >= 0)
        d->ctl[i].max = (u16)GUS_MIN(n, d->ctl[i].max);
}

void tui_dlg_link(TuiDlg *d, int list_id)
{
    d->link = (i16)tui_dlg_index(d, list_id);
}

/* ================= the focus ================= */

/* 1 if the control can have the focus. */
static int can_focus(const Ctl *c)
{
    return !(c->st & (CS_OFF | CS_GONE)) && c->kind != RC_LABEL &&
        c->kind != RC_TEXT && c->kind != RC_GROUP && c->kind != RC_PROGRESS;
}

/* 1 if Tab stops here: of radio buttons only at the one that is set, or
 * the first if none is. */
static int tab_stop(const TuiDlg *d, int i)
{
    int a, b, k;

    if (!can_focus(&d->ctl[i]))
        return 0;
    if (d->ctl[i].kind != RC_RADIO || (d->ctl[i].st & CS_ON))
        return 1;
    group_of(d, i, &a, &b);
    for (k = a; k <= b; k++)
        if (can_focus(&d->ctl[k]) && (k < i || (d->ctl[k].st & CS_ON)))
            return 0;
    return 1;
}

/* Next stop after control i in steps of dir, i itself if there is no
 * other, -1 if there is none at all. */
static int next_stop(const TuiDlg *d, int i, int dir)
{
    int n;

    for (n = 0; n < d->n; n++) {
        i += dir;
        if (i < 0)
            i = d->n - 1;
        else if (i >= d->n)
            i = 0;
        if (tab_stop(d, i))
            return i;
    }
    return -1;
}

/* Gives the focus to control i; a field's text becomes selected. */
static void set_focus(TuiDlg *d, int i)
{
    int old = d->focus;
    TuiGrid *g;

    if (i == old)
        return;
    tui_ctl_drop_close(d, 0);
    if (old >= 0 && (g = tui_ctl_grid(d, old)) != NULL) {
        if (!tui_grid_done(g, 1))
            (void)tui_grid_done(g, 0);
        tui_grid_focus(g, 0);
    }
    if (i >= 0 && (g = tui_ctl_grid(d, i)) != NULL)
        tui_grid_focus(g, 1);
    d->focus = (i16)i;
    if (old >= 0 && d->ctl[old].kind != RC_CHECK &&
        d->ctl[old].kind != RC_RADIO)
        tui_ctl_damage(d, old);
    if (i >= 0 && d->ctl[i].kind != RC_CHECK && d->ctl[i].kind != RC_RADIO)
        tui_ctl_damage(d, i);
    if (i >= 0 && tui_ctl_is_field(&d->ctl[i]))
        tui_ctl_field_reset(d, i);
    else
        tui_ctl_cursor(d);
}

void tui_dlg_focus(TuiDlg *d, int id)
{
    int i = tui_dlg_index(d, id);

    if (i < 0 || !can_focus(&d->ctl[i]))
        return;
    /* A field that has it already, as after a message about what is in it: all
     * of it is selected, as when one comes to it. */
    if (i == d->focus && tui_ctl_is_field(&d->ctl[i]))
        tui_ctl_field_reset(d, i);
    else
        set_focus(d, i);
}

int tui_dlg_focused(const TuiDlg *d)
{
    return d->focus < 0 ? 0 : d->ctl[d->focus].id;
}

void tui_dlg_enable(TuiDlg *d, int id, int on)
{
    int i;
    Ctl *c = ctl_of(d, id, &i);
    u8 st;

    if (c == NULL)
        return;
    st = (u8)(on ? c->st & ~CS_OFF : c->st | CS_OFF);
    if (st == c->st)
        return;
    c->st = st;
    tui_ctl_damage(d, i);
    if (d->win != NULL && (d->focus < 0 || (!on && i == d->focus)))
        set_focus(d, next_stop(d, i, 1));
}

void tui_dlg_page(TuiDlg *d, int i, int n)
{
    Ctl *t = &d->ctl[i], *c;
    int k;

    n = GUS_MAX(0, GUS_MIN(n, (int)t->lv.count - 1));
    if (n == (int)t->lv.sel)
        return;
    tui_ctl_drop_close(d, 0);
    t->lv.sel = (u16)n;
    for (k = 0, c = d->ctl; k < d->n; k++, c++)
        if (c->page)
            c->st = (u8)(c->page == n + 1 ? c->st & ~CS_AWAY :
                         c->st | CS_AWAY);
    if (d->focus >= 0 && !can_focus(&d->ctl[d->focus]))
        set_focus(d, i);
    if (d->win != NULL)
        tui_win_invalidate(d->win, 0, 0, 0, 0);
    tui_ctl_cursor(d);
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

/* Goes a page on or back from wherever the focus is. */
static void turn_page(TuiDlg *d, int by)
{
    int i, n;

    for (i = 0; i < d->n; i++)
        if (d->ctl[i].kind == RC_TABS) {
            n = (int)d->ctl[i].lv.count;
            tui_dlg_page(d, i, (d->ctl[i].lv.sel + n + by) % n);
        }
}

/* ================= actions ================= */

void tui_dlg_end(TuiDlg *d, int id)
{
    d->result = id;
    d->ended = 1;
    d->m.done = 1;
}

static void press(TuiDlg *d, int i)
{
    int id = d->ctl[i].id;
    TuiGrid *g = d->focus >= 0 ? tui_ctl_grid(d, d->focus) : NULL;

    /* What is being typed into a cell belongs to what is confirmed. */
    if (g != NULL && !tui_grid_done(g, id != IDCANCEL))
        return;
    if (!can_focus(&d->ctl[i])) {
        scr_bell();
        return;
    }
    if (d->proc != NULL && d->proc(d, TUI_DM_BUTTON, id, d->ctx))
        return;
    if (id >= IDOK && id <= IDNO)
        tui_dlg_end(d, id);
    else if (id == IDHELP)
        tui_help_dialog(d->no);
}

static void press_default(TuiDlg *d)
{
    int i;

    for (i = 0; i < d->n; i++)
        if (d->ctl[i].kind == RC_BUTTON && (d->ctl[i].flags & RCF_DEFAULT)) {
            press(d, i);
            return;
        }
}

static void cancel(TuiDlg *d)
{
    int i = tui_dlg_index(d, IDCANCEL);

    if (i >= 0 && can_focus(&d->ctl[i]))
        press(d, i);
    else
        tui_dlg_end(d, IDCANCEL);
}

static void toggle(TuiDlg *d, int i)
{
    set_on(d, i, !(d->ctl[i].st & CS_ON));
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

/* Selects radio button i, which gets the focus. */
static void choose_radio(TuiDlg *d, int i)
{
    int a, b, k;

    set_focus(d, i);
    if (d->ctl[i].st & CS_ON)
        return;
    group_of(d, i, &a, &b);
    for (k = a; k <= b; k++)
        set_on(d, k, k == i);
    tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

/* Enter or a double click on a list. */
static void activate(TuiDlg *d, int i)
{
    if (d->proc == NULL || d->ctl[i].lv.count == 0 ||
        !d->proc(d, TUI_DM_ACTIVATE, d->ctl[i].id, d->ctx))
        press_default(d);
}

/* The next control of row y that goes with the one the letter belongs to,
 * behind i and the focus. -1 if there is none. */
static int row_next(const TuiDlg *d, int i, int y)
{
    for (i = GUS_MAX(i, d->focus) + 1; i < d->n; i++)
        if (d->ctl[i].y == y && (d->ctl[i].flags & RCF_WITH) &&
            can_focus(&d->ctl[i]))
            return i;
    return -1;
}

/* Does what the hot letter of a control asks for. The letter of a row with more
 * than one field goes to the next of them each time. Returns 0 if no control
 * has it. */
static int hot_key(TuiDlg *d, int letter)
{
    int i, k, n;

    letter = gus_tolower(letter);
    /* Starts after the focus, so that a letter used twice reaches both. */
    for (n = 0, i = GUS_MAX(d->focus, 0) + 1; n < d->n; n++, i++) {
        if (i >= d->n)
            i = 0;
        if (d->ctl[i].st & (CS_OFF | CS_GONE))
            continue;
        if (d->ctl[i].kind == RC_TABS) {
            k = tui_ctl_tab_find(&d->ctl[i], -1, letter);
            if (k < 0)
                continue;
            set_focus(d, i);
            tui_dlg_page(d, i, k);
            return 1;
        }
        if (d->ctl[i].hot != letter)
            continue;
        k = -1;
        switch (d->ctl[i].kind) {
        case RC_BUTTON:
            press(d, i);
            break;
        case RC_CHECK:
            set_focus(d, i);
            toggle(d, i);
            k = d->ctl[i].st & CS_ON ? row_next(d, i, d->ctl[i].y) : -1;
            break;
        case RC_RADIO:
            choose_radio(d, i);
            k = row_next(d, i, d->ctl[i].y);
            break;
        default:
            k = next_stop(d, i, 1);
            if (k >= 0 && d->focus >= k && d->ctl[d->focus].y == d->ctl[k].y) {
                n = row_next(d, i, d->ctl[k].y);
                k = n >= 0 ? n : k;
            }
            break;
        }
        if (k >= 0)
            set_focus(d, k);
        return 1;
    }
    return 0;
}

/* A letter with Alt or behind the menu key. */
static int marked_key(TuiDlg *d, int letter)
{
    int i;

    if (hot_key(d, letter))
        return 1;
    letter = gus_tolower(letter);
    i = letter == 'o' ? tui_dlg_index(d, IDOK) :
        letter == 'c' ? tui_dlg_index(d, IDCANCEL) : -1;
    if (i < 0)
        return 0;
    tui_ctl_drop_close(d, 0);
    press(d, i);
    return 1;
}

/* ================= keys ================= */

/* Key for moving that a key stands for in the active key map, or the key
 * itself. */
static u16 translate(const TuiDlg *d, u16 key)
{
    static const struct {
        u16 cmd, key;
    } moves[] = {
        { CMD_EDIT_LEFT, SK_LEFT }, { CMD_EDIT_RIGHT, SK_RIGHT },
        { CMD_EDIT_UP, SK_UP }, { CMD_EDIT_DOWN, SK_DOWN },
        { CMD_EDIT_WORDLEFT, SK_CTRL | SK_LEFT },
        { CMD_EDIT_WORDRIGHT, SK_CTRL | SK_RIGHT },
        { CMD_EDIT_HOME, SK_HOME }, { CMD_EDIT_END, SK_END },
        { CMD_EDIT_PAGEUP, SK_PGUP }, { CMD_EDIT_PAGEDOWN, SK_PGDN },
        { CMD_EDIT_TOP, SK_HOME }, { CMD_EDIT_BOTTOM, SK_END }
    };
    u16 cmd, i;

    if (key == SK_KP_ENTER)
        return SK_ENTER;
    if (!(key & ~SK_BASE))
        return key;
    cmd = tui_key_cmd(KC_EDIT, key);
    for (i = 0; cmd && i < GUS_COUNT(moves); i++)
        if (moves[i].cmd == cmd)
            /* In a grid Home and End stay in the row. */
            return (u16)((cmd == CMD_EDIT_TOP || cmd == CMD_EDIT_BOTTOM) &&
                         d->focus >= 0 && d->ctl[d->focus].kind == RC_GRID ?
                         SK_CTRL | moves[i].key : moves[i].key);
    return key;
}

/* Tells the dialog if the cell cursor went from (row, col). */
static void grid_moved(TuiDlg *d, int i, const TuiGrid *g, u16 row, u16 col)
{
    tui_ctl_cursor(d);
    if (g->row != row || g->col != col)
        tui_dlg_notify(d, TUI_DM_CHANGE, i);
}

static int grid_key(TuiDlg *d, int i, u16 key)
{
    TuiGrid *g = tui_ctl_grid(d, i);
    u16 row, col;

    if (g == NULL)
        return 0;
    /* Tab leaves the grid unless something is being typed. */
    if (g->edit == NULL && (key & SK_BASE) == SK_TAB)
        return 0;
    row = g->row;
    col = g->col;
    if (!tui_grid_key(g, key)) {
        if (key != SK_ENTER)
            return 0;
        if (d->proc == NULL || !d->proc(d, TUI_DM_ACTIVATE, d->ctl[i].id,
                                        d->ctx))
            press_default(d);
        return 1;
    }
    grid_moved(d, i, g, row, col);
    return 1;
}

/* Keys particular to the control with the focus. Returns 1 if used. */
static int ctl_key(TuiDlg *d, int i, u16 key)
{
    const Ctl *c = &d->ctl[i];
    int a, b, k, dir;

    if (tui_ctl_is_field(c) &&
        (tui_ctl_field_clip(d, i, key) || tui_ctl_field_key(d, i, key)))
        return 1;
    switch (c->kind) {
    case RC_EDIT:
        if (d->link >= 0 && (key == SK_UP || key == SK_DOWN ||
                             key == SK_PGUP || key == SK_PGDN))
            return tui_ctl_list_key(d, d->link, key);
        return 0;
    case RC_LIST:
        if (key == SK_ENTER) {
            activate(d, i);
            return 1;
        }
        return tui_ctl_list_key(d, i, key);
    case RC_TREE:
        if (key == SK_ENTER) {
            activate(d, i);
            return 1;
        }
        return tui_ctl_tree_key(d, i, key) || tui_ctl_list_key(d, i, key);
    case RC_TABS:
        if (key != SK_LEFT && key != SK_RIGHT)
            return 0;
        turn_page(d, key == SK_LEFT ? -1 : 1);
        return 1;
    case RC_GRID:
        return grid_key(d, i, key);
    case RC_COMBO:
        if (key == ' ') {       /* Enter is OK, as everywhere */
            tui_ctl_drop_open(d, i);
            return 1;
        }
        /* A letter goes to a line, which can be seen; what would take a line
         * from a list that is closed does nothing. */
        return key > ' ' && key < 0x100 && tui_ctl_list_key(d, i, key);
    case RC_CHECK:
        if (key == ' ')
            toggle(d, i);
        return key == ' ';
    case RC_BUTTON:
        if (key != ' ' && key != SK_ENTER)
            return 0;
        press(d, i);
        return 1;
    case RC_RADIO:
        if (key == ' ') {
            choose_radio(d, i);
            return 1;
        }
        if (key < SK_UP || key > SK_RIGHT)
            return 0;
        dir = key == SK_DOWN || key == SK_RIGHT ? 1 : -1;
        group_of(d, i, &a, &b);
        for (k = i + dir; k != i; k += dir) {
            if (k < a)
                k = b;
            else if (k > b)
                k = a;
            if (k == i)
                break;
            if (can_focus(&d->ctl[k])) {
                choose_radio(d, k);
                break;
            }
        }
        return 1;
    }
    return 0;
}

static void dlg_key(TuiDlg *d, u16 key)
{
    /* Characters are typed: no need to look them up in the key maps. */
    if ((key < ' ' || key > 0xFF) &&
        tui_key_cmd(KC_GLOBAL, key) == CMD_APP_HELP) {
        tui_help_dialog(d->no);
        return;
    }
    if (d->letter) {            /* the key behind the menu key */
        d->letter = 0;
        tui_status_over(NULL);
        if (key == SK_ESC)
            return;
        if (key == SK_TAB)      /* a VT100 has no Shift+Tab */
            key |= SK_SHIFT;
        else if (key > ' ' && key < 0x100)
            key |= SK_ALT;
    } else if ((key < ' ' || key > 0xFF) &&
               tui_key_cmd(KC_GLOBAL, key) == CMD_APP_MENU) {
        d->letter = 1;
        tui_status_over(tui_str(STR_LETTER));
        return;
    }
    if ((key & SK_ALT) && (key & SK_BASE) < 0x100 &&
        marked_key(d, key & SK_BASE))
        return;
    if (key == (SK_ALT | SK_DOWN) && d->drop == NULL && d->focus >= 0 &&
        d->ctl[d->focus].kind == RC_COMBO) {
        tui_ctl_drop_open(d, d->focus);
        return;
    }
    key = translate(d, key);
    if (d->drop != NULL) {
        tui_ctl_drop_key(d, (u16)(key == SK_TAB ? SK_ENTER : key));
        if (key != SK_TAB)
            return;
    }
    if (key == SK_ESC && !(d->focus >= 0 &&
                           d->ctl[d->focus].kind == RC_GRID)) {
        cancel(d);
        return;
    }
    if (d->focus >= 0 && ctl_key(d, d->focus, key))
        return;
    switch (key) {
    case SK_ESC:                /* the grid had nothing to give up */
        cancel(d);
        break;
    case SK_CTRL | SK_PGUP:
    case SK_CTRL | SK_PGDN:
        turn_page(d, key == (SK_CTRL | SK_PGUP) ? -1 : 1);
        break;
    case SK_ENTER:
        press_default(d);
        break;
    case SK_TAB:
    case SK_DOWN:
    case SK_RIGHT:
        set_focus(d, next_stop(d, d->focus, 1));
        break;
    case SK_SHIFT | SK_TAB:
    case SK_UP:
    case SK_LEFT:
        set_focus(d, next_stop(d, GUS_MAX(d->focus, 0), -1));
        break;
    default:
        if (key > ' ' && key < 0x100 &&
            (d->focus < 0 || !tui_ctl_takes_letters(&d->ctl[d->focus])) &&
            !hot_key(d, key))
            scr_bell();         /* it was typed for something else */
        break;
    }
}

/* ================= the mouse ================= */

/* Control at a place in the client area, -1 if none. A group or text is
 * only found where nothing else is. */
static int ctl_at(const TuiDlg *d, int x, int y)
{
    const Ctl *c;
    int i;

    for (i = 0, c = d->ctl; i < d->n; i++, c++)
        if (can_focus(c) && x >= c->x && x < c->x + c->w && y >= c->y &&
            y < c->y + c->h)
            return i;
    return -1;
}

/* A press, movement or the wheel in grid i. */
static void grid_mouse(TuiDlg *d, int i, const ScrEvent *ev)
{
    TuiGrid *g = tui_ctl_grid(d, i);
    TuiEvent e;
    u16 row, col;

    if (g == NULL)
        return;
    memset(&e, 0, sizeof e);
    e.type = TUI_EV_MOUSE;
    e.mouse = ev->mouse;
    e.button = ev->button;
    e.x = (i16)(ev->x - d->win->client.x0);
    e.y = (i16)(ev->y - d->win->client.y0);
    row = g->row;
    col = g->col;
    if (tui_grid_mouse(g, &e) == 2 && g->host->change == NULL)
        (void)grid_key(d, i, SK_ENTER);
    else
        grid_moved(d, i, g, row, col);
}

/* The left button went down on control i. */
static void click(TuiDlg *d, int i, int x, int y, const ScrEvent *ev)
{
    const Ctl *c = &d->ctl[i];
    u32 now;
    u16 row = c->lv.sel;

    set_focus(d, i);
    x -= c->x;
    y -= c->y;
    switch (c->kind) {
    case RC_BUTTON:
        d->armed = (i16)i;      /* pressed when the button is released */
        break;
    case RC_CHECK:
        toggle(d, i);
        break;
    case RC_RADIO:
        choose_radio(d, i);
        break;
    case RC_EDIT:
        tui_ctl_field_click(d, i, x);
        break;
    case RC_COMBO:
        if (tui_ctl_is_field(c) && x < c->w - 1)
            tui_ctl_field_click(d, i, x);
        else
            tui_ctl_drop_open(d, i);
        break;
    case RC_TABS:
        i = tui_ctl_tab_find(c, x, 0);
        if (i >= 0)
            tui_dlg_page(d, (int)(c - d->ctl), i);
        break;
    case RC_GRID:
        grid_mouse(d, i, ev);
        break;
    case RC_LIST:
    case RC_TREE:
        if (!tui_ctl_list_click(d, i, x, y)) {
            d->click_at = 0;
            break;
        }
        d->armed = (i16)i;
        now = os_ticks();
        if (d->click_at && row == c->lv.sel &&
            now + 1 - d->click_at <= TUI_TWICE_MS) {   /* + 1: see below */
            d->click_at = 0;
            d->armed = -1;
            activate(d, i);
        } else {
            d->click_at = now | 1;      /* 0 is none; may be 1 ms ahead */
        }
        break;
    }
}

/* Returns 0 for a press on the frame, with which the kit moves windows. */
static int dlg_mouse(TuiDlg *d, const ScrEvent *ev)
{
    int x = ev->x - d->win->client.x0, y = ev->y - d->win->client.y0;
    int inside = tui_win_at(ev->x, ev->y) == d->win;
    int i = inside ? ctl_at(d, x, y) : -1, armed = d->armed;
    ScrRect at, in;

    if (d->drop != NULL) {
        tui_ctl_drop_mouse(d, ev);
        return 1;
    }
    switch (ev->mouse) {
    case SM_PRESS:
        at.x0 = ev->x;
        at.y0 = ev->y;
        at.x1 = (i16)(at.x0 + 1);
        at.y1 = (i16)(at.y0 + 1);
        if (inside && !tui_rect_cut(&in, &at, &d->win->client))
            return 0;
        if (i >= 0 && ev->button == 1)
            click(d, i, x, y, ev);
        break;
    case SM_MOVE:
        if (armed >= 0 && armed == i && tui_ctl_is_list(&d->ctl[i]) &&
            x < d->ctl[i].x + d->ctl[i].w - 1)
            tui_ctl_list_click(d, i, x - d->ctl[i].x, y - d->ctl[i].y);
        break;
    case SM_RELEASE:
        d->armed = -1;
        if (armed < 0 || armed != i)
            break;
        if (d->ctl[i].kind == RC_BUTTON)
            press(d, i);
        else if (d->once && x < d->ctl[i].x + d->ctl[i].w - 1)
            activate(d, i);
        break;
    case SM_WHEEL_UP:
    case SM_WHEEL_DOWN:
        if (i >= 0 && d->ctl[i].kind == RC_GRID)
            grid_mouse(d, i, ev);
        else if (i >= 0 && tui_ctl_is_list(&d->ctl[i]))
            tui_ctl_list_key(d, i, (u16)(ev->mouse == SM_WHEEL_UP ? SK_UP :
                                         SK_DOWN));
        break;
    }
    return 1;
}

/* ================= running ================= */

static void dlg_paint(TuiWin *w)
{
    tui_ctl_paint((TuiDlg *)tui_win_data(w));
}

static int dlg_event(TuiWin *w, const TuiEvent *ev)
{
    TuiDlg *d = (TuiDlg *)tui_win_data(w);

    if (ev->type == TUI_EV_LINE)
        tui_lin_dlg(d, ev->key);
    if (ev->type == TUI_EV_TICK && d->proc != NULL)
        d->proc(d, TUI_DM_TICK, 0, d->ctx);
    return 0;
}

static int dlg_idle(TuiWin *w)
{
    TuiDlg *d = (TuiDlg *)tui_win_data(w);

    return d->idle != NULL ? d->idle(d->ctx) : 0;
}

static const TuiWinClass dlg_class = {
    "dialogs", KC_DIALOG, 0, dlg_paint, dlg_event, NULL, NULL, NULL, NULL,
    dlg_idle
};

static int (*anywhere)(u16 cmd);

void tui_dlg_command(int (*fn)(u16 cmd))
{
    anywhere = fn;
}

/* 1 if the key was for a command that works over dialogs, too. */
static int over_all(u16 key)
{
    u16 cmd;

    if (anywhere == NULL || (key >= ' ' && key <= 0xFF))
        return 0;
    cmd = tui_key_cmd(KC_GLOBAL, key);
    return cmd != 0 && anywhere(cmd);
}

/* A character that GUS has not, for the field or the grid that has the focus. */
static void dlg_tag(TuiDlg *d)
{
    const int i = d->focus;

    if (i >= 0 && tui_ctl_is_field(&d->ctl[i]))
        tui_ctl_field_tag(d, i);
    else if (i >= 0 && d->ctl[i].kind == RC_GRID && d->ctl[i].ctx != NULL)
        tui_grid_tag(tui_ctl_grid(d, i));
}

static int dlg_modal(TuiModal *m, const ScrEvent *ev)
{
    TuiDlg *d = (TuiDlg *)m;

    if (ev->type == SCR_EV_KEY && d->drop == NULL && over_all(ev->key))
        ;
    else if (ev->type == SCR_EV_KEY)
        dlg_key(d, ev->key);
    else if (ev->type == SCR_EV_MOUSE)
        return dlg_mouse(d, ev);
    else if (ev->type == SCR_EV_NOCHAR)
        dlg_tag(d);
    else
        tui_ctl_drop_close(d, 0);       /* the screen was resized */
    return 1;
}

int tui_dlg_show(TuiDlg *d, int passive)
{
    u16 flags = TW_POPUP | TW_FRAME | TW_MOVABLE | TW_NOCLOSE | TW_TICK;
    ScrRect a;
    int x, y;

    tui_work_area(&a);
    x = GUS_MAX((a.x1 - d->w) / 2, 0);
    y = GUS_MAX(a.y0 + (a.y1 - a.y0 - d->h) / 2, 0);
    if (passive)
        d->win = tui_win_create(&dlg_class, d->title, x, y, d->w, d->h,
                                (u16)(flags | TWI_PASSIVE), d);
    else
        d->win = tui_win_open(&dlg_class, d->title, x, y, d->w, d->h, flags,
                              d);
    if (d->win == NULL) {
        scr_bell();
        return 0;
    }
    tui_ctl_cursor(d);
    return 1;
}

void tui_dlg_hide(TuiDlg *d)
{
    int i;

    tui_ctl_drop_close(d, 0);
    if (d->letter)
        tui_status_over(NULL);
    d->letter = 0;
    for (i = 0; i < d->n; i++)
        if (d->ctl[i].kind == RC_GRID && d->ctl[i].ctx != NULL)
            tui_grid_place((TuiGrid *)d->ctl[i].ctx, NULL, 0, 0, 0, 0);
    if (d->win != NULL)
        tui_win_destroy(d->win);
    d->win = NULL;
}

/* d may be NULL, as when tui_dlg_create had no memory. */
int tui_dlg_run(TuiDlg *d)
{
    if (d == NULL)
        return IDCANCEL;
    d->result = IDCANCEL;
    d->ended = 0;
    d->armed = -1;
    d->m.event = dlg_modal;
    d->m.tags = 1;
    if (!d->inited) {
        d->inited = 1;
        if (d->proc != NULL)
            d->proc(d, TUI_DM_INIT, 0, d->ctx);
    }
    if (d->focus < 0 || !can_focus(&d->ctl[d->focus]))
        set_focus(d, next_stop(d, -1, 1));
    if (d->focus >= 0 && tui_ctl_is_field(&d->ctl[d->focus]))
        tui_ctl_field_reset(d, d->focus);
    if (!d->ended && tui_dlg_show(d, 0)) {
        tui_status_dialog(1);
        tui_modal_run(&d->m);
        tui_status_dialog(0);
    }
    tui_dlg_hide(d);
    return d->result;
}
