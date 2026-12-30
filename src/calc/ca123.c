/* ca123.c -- the menu of 1-2-3 (CA-20): "/" opens a line of words, chosen by
 * their first letters. The tree is data, STR_SL_* in src/res/xcalc.grc:
 *
 *     Name|what it does|action      one line for each item
 *
 * An action is a command with its argument, or
 *     >K           the menu STR_SL_A + ('K' - 'A')
 *     ?r command   asks for a range first and selects it
 *     ?c command   the same for one cell
 *     !            nothing: the menu closes
 *     =copy =move  ask for both ranges
 *     =erase       clears the sheet
 */
#include "ca_ui.h"
#include "ca_more.h"
#include "gusres.h"

#define DEEP 6
#define ACTION 60

typedef struct Level {
    u16 str;
    char action[ACTION];        /* of the item read last */
} Level;

/* Item i of a menu; its action goes to l->action. */
static int item(void *ctx, int i, char *name, u16 nsize, char *help,
                u16 hsize)
{
    Level *l = ctx;
    const char *s = tui_str(l->str);
    char *to[3];
    u16 size[3], n;
    int k;

    for (; i > 0 && *s; s++)
        i -= *s == '\n';
    if (*s == 0)
        return 0;
    to[0] = name;
    to[1] = help;
    to[2] = l->action;
    size[0] = nsize;
    size[1] = hsize;
    size[2] = ACTION;
    for (k = 0; k < 3; k++) {
        for (n = 0; *s && *s != '\n' && *s != '|'; s++)
            if (n + 1 < size[k])
                to[k][n++] = *s;
        to[k][n] = 0;
        if (*s == '|')
            s++;
    }
    return 1;
}

static void read_item(Level *l, int i)
{
    char name[20], help[80];

    if (!item(l, i, name, sizeof name, help, sizeof help))
        l->action[0] = 0;
}

/* The item that begins with a letter, or -1. */
static int by_letter(Level *l, char c)
{
    char name[20], help[80];
    int i;

    for (i = 0; item(l, i, name, sizeof name, help, sizeof help); i++)
        if (gus_toupper((u8)name[0]) == gus_toupper((u8)c))
            return i;
    return -1;
}

/* ================= asking ================= */

typedef struct Ask {
    CaWin *w;
    FmRange r;
} Ask;

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Ask *a = ctx;
    char buf[60];

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_CX_RANGE, buf, sizeof buf);
    if (ca_range_parse(a->w->d->b, buf, a->w->sheet, &a->r) == GE_OK)
        return 0;
    ca_refuse(STR_CX_BAD_RANGE);
    return 1;
}

/* a->r is offered and becomes what the user wants. */
static int ask(Ask *a, u16 what)
{
    char buf[FM_NAME_MAX + 30];
    TuiDlg *d = ca_dlg_make(DLG_CX_ASK, proc, a);
    int id;

    if (d == NULL)
        return 0;
    tui_dlg_set_text(d, ID_CX_WHAT, tui_str(what));
    (void)ca_range_text(a->w->d->b, &a->r, a->r.sheet != a->w->sheet, 0, buf,
                        sizeof buf);
    tui_dlg_set_text(d, ID_CX_RANGE, buf);
    id = ca_dlg_run(d, "calc.slash");
    tui_dlg_free(d);
    return id == IDOK;
}

static void show(CaWin *w, const FmRange *r)
{
    if (r->sheet != w->sheet)
        ca_sheet_to(w, r->sheet);
    ca_select(w, r);
}

/* /Copy and /Move: where from, then where to. */
static int copy(CaWin *w, int move)
{
    FmCell home;
    FmRange from;
    Ask a;
    int rc;

    a.w = w;
    ca_cell_at(w, &home);
    ca_sel(w, &a.r);
    if (!ask(&a, STR_CX_FROM))
        return GE_CANCEL;
    from = a.r;
    ca_range_set(&a.r, home.sheet, home.row, home.col, home.row, home.col);
    if (!ask(&a, STR_CX_TO))
        return GE_CANCEL;
    show(w, &from);
    rc = ca_command(w, move ? CMD_EDIT_CUT : CMD_EDIT_COPY, NULL);
    if (rc != GE_OK)
        return rc;
    if (move) {
        a.r.r1 = a.r.r0;
        a.r.c1 = a.r.c0;
    }
    show(w, &a.r);
    rc = ca_command(w, CMD_EDIT_PASTE, NULL);
    /* the cursor does not move in 1-2-3 */
    ca_range_set(&a.r, home.sheet, home.row, home.col, home.row, home.col);
    show(w, &a.r);
    return rc;
}

static int run(CaWin *w, const char *action)
{
    Ask a;

    if (strcmp(action, "=copy") == 0 || strcmp(action, "=move") == 0)
        return copy(w, action[1] == 'm');
    if (strcmp(action, "=erase") == 0) {
        (void)ca_command(w, CMD_EDIT_SELECTALL, NULL);
        return ca_command(w, CMD_CALC_CLEAR_ALL, NULL);
    }
    if (action[0] == '?') {
        a.w = w;
        ca_sel(w, &a.r);
        if (action[1] == 'c') {
            a.r.r0 = a.r.r1 = w->row;
            a.r.c0 = a.r.c1 = (u8)w->col;
        }
        if (!ask(&a, action[1] == 'c' ? STR_CX_CELL : STR_CX_ASK_RANGE))
            return GE_CANCEL;
        show(w, &a.r);
        action += 3;
    }
    return *action == '!' || *action == 0 ? GE_OK : tui_cmd_line(action);
}

/* path: the first letters, as in "WIR", or NULL: the user chooses. */
int ca_slash(CaWin *w, const char *path)
{
    Level l[DEEP];
    signed char sel[DEEP];
    int n = 0, i;

    memset(sel, 0, sizeof sel);
    l[0].str = STR_SL_A;
    for (;;) {
        i = TUI_HM_LEAVE;
        if (path != NULL && *path) {
            i = by_letter(&l[n], *path++);
            if (i < 0)
                return GE_NOTFOUND;
        } else {
            i = tui_hmenu(0, item, &l[n], sel[n]);
        }
        if (i == TUI_HM_LEAVE)
            return GE_CANCEL;
        if (i == TUI_HM_BACK) {
            if (n-- == 0)
                return GE_CANCEL;
            continue;
        }
        sel[n] = (signed char)i;
        read_item(&l[n], i);
        if (l[n].action[0] != '>')
            return run(w, l[n].action);
        if (n + 1 < DEEP) {
            l[n + 1].str = (u16)(STR_SL_A + l[n].action[1] - 'A');
            sel[++n] = 0;
        }
    }
}
