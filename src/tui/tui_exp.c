/* tui_exp.c -- the export dialog (OWN-17): the file dialog (tui_file.c) with a list of
 * the types that can be written, each by its name, and their options.
 *
 * The type that is chosen decides what is written. The name follows it: its
 * extension changes along, unless the user gave it one that no type has. And a
 * name that is typed with the extension of a type chooses that type. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusio.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

typedef struct ExpType {
    char ext[5];
    char name[35];
} ExpType;

struct TuiExpDlg {
    TuiExport *x;
    u16 n;
    u16 opts;                   /* those that show: TUI_XO_* */
    u16 sizes, sets;            /* STR_X_SIZES, _SETS, for line_row() */
    char exts[64];              /* "pdf;ps;md" */
    ExpType t[TUI_EXP_TYPES];
};

/* Finds the line "ext|name" of the names and takes the name. */
static void name_of(ExpType *t, const char *s)
{
    const u16 k = (u16)strlen(t->ext);
    u16 n;

    for (;;) {
        if (strncmp(s, t->ext, k) == 0 && s[k] == '|')
            break;
        s = strchr(s, '\n');
        if (s++ == NULL)
            return;
    }
    s += k + 1;
    for (n = 0; s[n] && s[n] != '\n' && n < sizeof t->name - 1; n++)
        t->name[n] = s[n];
}

TuiExpDlg *tui_exp_new(TuiExport *x)
{
    TuiExpDlg *e = (TuiExpDlg *)mem_pcalloc(sizeof *e);
    const char *s;
    u16 i, k;

    if (e == NULL)
        return NULL;
    e->x = x;
    e->sizes = STR_X_SIZES;
    e->sets = STR_X_SETS;
    gus_strlcpy(e->exts, tui_str(x->types), sizeof e->exts);
    for (s = e->exts; *s && e->n < TUI_EXP_TYPES; e->n++) {
        for (k = 0; *s && *s != ';'; s++)
            if (k < sizeof e->t[0].ext - 1)
                e->t[e->n].ext[k++] = *s;
        s += *s == ';';
    }
    s = tui_str(STR_X_TYPES);
    for (i = 0; i < e->n; i++)
        name_of(&e->t[i], s);
    if (x->type >= e->n)
        x->type = 0;
    return e;
}

const char *tui_exp_exts(const TuiExpDlg *e)
{
    return e->exts;
}

const char *tui_exp_ext(const TuiExpDlg *e)
{
    return e->t[e->x->type].ext;
}

/* The type of an extension, -1 if none has it. Pages for a line printer may have
 * that of a text where it is no type of its own. */
static int find(const TuiExpDlg *e, const char *ext)
{
    u16 i;

    for (i = 0; i < e->n; i++)
        if (gus_stricmp(ext, e->t[i].ext) == 0)
            return (int)i;
    return gus_stricmp(ext, "txt") == 0 ? find(e, "prn") : -1;
}

/* ================= options ================= */

static int is_one(const char *ext, const char *all)
{
    return gus_strstr(all, ext, 0) != NULL;
}

/* The options that a type has, of those of the program. */
static u16 options(const TuiExpDlg *e)
{
    const char *ext = tui_exp_ext(e);
    u16 o = TUI_XO_VIEW;

    if (is_one(ext, "csv tsv"))
        o |= TUI_XO_ROWS;
    else if (is_one(ext, "txt"))
        o |= TUI_XO_WIDTH;
    else if (is_one(ext, "bmp pbm pcx xbm"))
        o |= TUI_XO_DOTS;
    else if (is_one(ext, "pdf ps pcl prn"))
        o |= TUI_XO_FORM;
    if (is_one(ext, "pdf"))
        o |= TUI_XO_SMALL;
    if (is_one(ext, "csv tsv txt md"))
        o |= TUI_XO_CHARS;
    return (u16)(o & (e->x->opts | TUI_XO_CHARS));
}

static void show(TuiDlg *d, int id, int on)
{
    Ctl *c = &d->ctl[tui_dlg_index(d, id)];

    c->st = (u8)(on ? c->st & ~CS_HIDDEN : c->st | CS_HIDDEN);
}

static void show_options(TuiExpDlg *e, TuiDlg *d)
{
    const u16 o = options(e);

    if (o == e->opts)
        return;
    e->opts = o;
    show(d, ID_X_SMALL, o & TUI_XO_SMALL);
    show(d, ID_X_ALL, o & TUI_XO_ROWS);
    show(d, ID_X_WIDTHS, o & TUI_XO_WIDTH);
    show(d, ID_X_WIDTH, o & TUI_XO_WIDTH);
    show(d, ID_X_DOTS, o & TUI_XO_DOTS);
    show(d, ID_X_DOT, o & TUI_XO_DOTS);
    show(d, ID_X_FORMS, o & TUI_XO_FORM);
    show(d, ID_X_FORM, o & TUI_XO_FORM);
    show(d, ID_X_CHARSS, o & TUI_XO_CHARS);
    show(d, ID_X_CHARS, o & TUI_XO_CHARS);
    show(d, ID_X_VIEWS, o & TUI_XO_VIEW);
    show(d, ID_X_VIEW, o & TUI_XO_VIEW);
    if (d->win != NULL)
        tui_win_invalidate(d->win, 0, 0, 0, 0);
}

/* ================= type and name ================= */

static void type_row(void *ctx, u16 row, char *buf, u16 size)
{
    gus_strlcpy(buf, ((const TuiExpDlg *)ctx)->t[row].name, size);
}

/* ctx: the STR_* of a text with a line for each row. */
static void line_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *s = tui_str(*(const u16 *)ctx);
    u16 n;

    while (row > 0 && *s)
        if (*s++ == '\n')
            row--;
    for (n = 0; s[n] && s[n] != '\n' && n < size - 1; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

/* Gives a combo the lines of a text; *text has to stay. */
static void combo(TuiDlg *d, int id, u16 *text, u16 sel)
{
    const char *s;
    u16 n = 1;

    if (*text == 0)
        return;
    for (s = tui_str(*text); *s; s++)
        n = (u16)(n + (*s == '\n'));
    tui_dlg_list(d, id, n, line_row, text);
    tui_dlg_set_sel(d, id, sel);
}

/* The name gets the extension of the type. */
static void rename_it(const TuiExpDlg *e, TuiDlg *d)
{
    char name[GUS_PATH_MAX];
    const char *ext;
    u16 n;

    tui_dlg_get_text(d, ID_FILE_NAME, name, sizeof name);
    n = (u16)strlen(name);
    if (n == 0)
        return;
    ext = os_path_ext(name);
    if (*ext && find(e, ext) < 0)
        return;
    n = (u16)(n - strlen(ext));
    if (*ext == 0 && name[n - 1] != '.' && n < sizeof name - 1)
        name[n++] = '.';
    gus_strlcpy(name + n, tui_exp_ext(e), (u16)(sizeof name - n));
    tui_dlg_set_text(d, ID_FILE_NAME, name);
}

void tui_exp_begin(TuiExpDlg *e, TuiDlg *d)
{
    TuiExport *x = e->x;

    tui_dlg_list(d, ID_X_TYPE, e->n, type_row, e);
    tui_dlg_set_sel(d, ID_X_TYPE, x->type);
    tui_dlg_link(d, ID_X_TYPE);
    tui_dlg_set_check(d, ID_X_SMALL, x->small);
    tui_dlg_set_check(d, ID_X_ALL, x->all);
    tui_dlg_set_num(d, ID_X_WIDTH, x->width);
    combo(d, ID_X_DOT, &e->sizes, x->dots);
    combo(d, ID_X_CHARS, &e->sets, io_text_no);
    combo(d, ID_X_FORM, &x->forms, x->form);
    combo(d, ID_X_VIEW, &x->views, x->view);
    if (x->note != 0)
        tui_dlg_set_text(d, ID_X_NOTE, tui_str(x->note));
    e->opts = 0xFFFF;
    show_options(e, d);
    rename_it(e, d);
}

void tui_exp_change(TuiExpDlg *e, TuiDlg *d, int id)
{
    char name[GUS_PATH_MAX];
    int i;

    if (id == ID_X_TYPE) {
        e->x->type = tui_dlg_get_sel(d, id);
        rename_it(e, d);
    } else if (id == ID_FILE_NAME) {
        tui_dlg_get_text(d, id, name, sizeof name);
        i = find(e, os_path_ext(name));
        if (i < 0 || i == (int)e->x->type)
            return;
        e->x->type = (u16)i;
        tui_dlg_set_sel(d, ID_X_TYPE, (u16)i);
    } else {
        return;
    }
    show_options(e, d);
}

int tui_exp_done(TuiExpDlg *e, TuiDlg *d)
{
    TuiExport *x = e->x;
    i32 v;

    if (e->opts & TUI_XO_WIDTH) {
        if (!tui_dlg_get_num(d, ID_X_WIDTH, &v) ||
            (v != 0 && (v < 20 || v > 250))) {
            tui_msgbox(d->title, tui_str(STR_X_WIDTH), TUI_MB_OK);
            tui_dlg_focus(d, ID_X_WIDTH);
            return 1;
        }
        x->width = (u8)v;
    }
    x->small = (u8)tui_dlg_get_check(d, ID_X_SMALL);
    x->all = (u8)((e->opts & TUI_XO_ROWS) && tui_dlg_get_check(d, ID_X_ALL));
    x->dots = (u8)tui_dlg_get_sel(d, ID_X_DOT);
    if (e->opts & TUI_XO_CHARS)
        io_text_no = (u8)tui_dlg_get_sel(d, ID_X_CHARS);
    x->form = (u8)tui_dlg_get_sel(d, ID_X_FORM);
    x->view = (u8)tui_dlg_get_sel(d, ID_X_VIEW);
    gus_strlcpy(x->ext, tui_exp_ext(e), sizeof x->ext);
    return 0;
}
