/* t_ed.h -- for tests of the editor view: a window that holds one view, and
 * ways to say what the text and the selection are. Include after
 * tui_tt.h. */
#ifndef T_ED_H
#define T_ED_H

#include "ed_int.h"

typedef struct Host {
    TuiWin *w;
    EdView *v;
    int changed;                /* bits the hook was called with */
} Host;

static Host eh[2];
static Doc *eh_doc;
static GssSheet *eh_sheet;
static TuiArg eh_arg;

static void eh_paint(TuiWin *w)
{
    ed_paint(((Host *)tui_win_data(w))->v);
}

static int eh_event(TuiWin *w, const TuiEvent *ev)
{
    Host *h = (Host *)tui_win_data(w);

    if (ev->type == TUI_EV_RESIZE) {
        CHECK_EQ(ed_place(h->v, w, 0, 0, tui_win_width(w),
                          tui_win_height(w)), GE_OK);
        return 1;
    }
    return ed_event(h->v, ev);
}

static int eh_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    return ed_command(((Host *)tui_win_data(w))->v, cmd, arg);
}

static u8 eh_cmd_state(TuiWin *w, u16 cmd)
{
    return ed_cmd_state(((Host *)tui_win_data(w))->v, cmd);
}

static void eh_destroy(TuiWin *w)
{
    Host *h = (Host *)tui_win_data(w);

    ed_free(h->v);
    h->v = NULL;
}

static int eh_idle(TuiWin *w)
{
    return ed_idle(((Host *)tui_win_data(w))->v);
}

static const TuiWinClass eh_class = {
    "edhost", KC_EDIT, MENU_DEMO, eh_paint, eh_event, eh_command,
    eh_cmd_state, NULL, eh_destroy, eh_idle
};

/* Opens window i with a view of the document. */
static EdView *eh_view(int i, int x, int y, int w, int h, u16 flags)
{
    Host *p = &eh[i];

    memset(p, 0, sizeof *p);
    if (ed_new(&p->v, eh_doc, eh_sheet) != GE_OK)
        return NULL;
    p->w = tui_win_open(&eh_class, "EDIT", x, y, w, h,
                        (u16)(flags | TW_TICK), p);
    CHECK(p->w != NULL);
    CHECK_EQ(ed_place(p->v, p->w, 0, 0, tui_win_width(p->w),
                      tui_win_height(p->w)), GE_OK);
    return p->v;
}

/* Text at the end of the document; '\n' makes paragraphs of a style. */
static void eh_add(const char *s, u16 attr, u16 pattr)
{
    TxStore *t = ((TxDoc *)doc_model(eh_doc))->text;
    u8 op[300];
    u16 k, n;

    for (; *s; s += k) {
        k = 1;
        while (*s != '\n' && s[k] && s[k] != '\n' && k < 200)
            k++;
        n = tx_op_insert(op, sizeof op, tx_len(t) - 1, (const u8 *)s, k,
                         *s == '\n' ? pattr : attr);
        CHECK_EQ(doc_apply(eh_doc, op, n, 0), GE_OK);
    }
}

/* An untitled document with some text. */
static void eh_open(const char *text)
{
    CHECK_EQ(doc_open(&eh_doc, &ed_doctype_write, NULL,
                      DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(gss_new(&eh_sheet), GE_OK);
    eh_add(text, 0, 0);
    memset(&eh_arg, 0, sizeof eh_arg);
}

static void eh_close(void)
{
    tk_close();
    doc_close(eh_doc);
    gss_free(eh_sheet);
    ed_clip_clear();
}

static int eh_cmd(u16 cmd)
{
    return tui_cmd(cmd, &eh_arg);
}

static int eh_style(const char *name)
{
    int rc;

    eh_arg.str = name;
    rc = eh_cmd(CMD_PARA_STYLE);
    eh_arg.str = NULL;
    return rc;
}

static void eh_type(const char *s)
{
    for (; *s; s++)
        tk_type((u16)(*s == '\n' ? SK_ENTER : (u8)*s));
}

/* The text with '/' for paragraph marks and '>' for tabs, '|' at the cursor
 * and '{' at the other end of a selection. The final mark is left out. */
static const char *eh_text(EdView *v)
{
    static char buf[600];
    u32 pos, last = ed_last(v);
    int n = 0;
    u8 c;

    for (pos = 0; pos <= last && n < (int)sizeof buf - 4; pos++) {
        if (pos == v->cur)
            buf[n++] = '|';
        if (pos == v->anchor && v->anchor != v->cur)
            buf[n++] = '{';
        c = tx_char(v->t, pos);
        if (pos < last)
            buf[n++] = (char)(c == '\n' ? '/' : c == '\t' ? '>' : c);
    }
    buf[n] = 0;
    return buf;
}

/* Shows the rows of a view and what they should be. */
static void eh_dump(EdView *v)
{
    static EdRow was[30];
    int y, h = GUS_MIN(v->h, 29);
    const EdRow *a, *b;

    memcpy(was, v->row, (u16)((h + 1) * (int)sizeof(EdRow)));
    v->stale = 1;
    ed_fix(v);
    for (y = 0; y <= h; y++) {
        a = &was[y];
        b = &v->row[y];
        printf("%2d: %lu f%d a%x n%d l%d c%d   %lu f%d a%x n%d l%d c%d\n", y,
               (unsigned long)a->pos, a->flags, a->pattr, a->num, a->left,
               a->cells, (unsigned long)b->pos, b->flags, b->pattr, b->num,
               b->left, b->cells);
    }
}

static ScrCell eh_screen[25][80];       /* before painting anew */

static void eh_save_screen(void)
{
    int x, y;

    for (y = 0; y < scr_rows() && y < 25; y++)
        for (x = 0; x < scr_cols() && x < 80; x++)
            eh_screen[y][x] = *scr_cell(x, y);
}

/* Shows the first cell of every line that differs from the saved one. */
static void eh_show_diff(void)
{
    const ScrCell *a, *b;
    int x, y;

    for (y = 0; y < scr_rows() && y < 25; y++)
        for (x = 0; x < scr_cols() && x < 80; x++) {
            a = &eh_screen[y][x];
            b = scr_cell(x, y);
            if (memcmp(a, b, sizeof *a) != 0) {
                printf("%d,%d: %d mono %x color %x, should be %d mono %x "
                       "color %x\n%s\n", x, y, a->ch, a->mono, a->color,
                       b->ch, b->mono, b->color, tk_row(y));
                break;
            }
        }
}

/* Everything agrees: rows with a new layout, screen with a new painting,
 * the cursor cell with the cursor. */
static int eh_ok(void)
{
    int i, y, ok = 1;
    EdView *v;

    tui_update();
    for (i = 0; i < 2; i++) {
        v = eh[i].v;
        if (v == NULL)
            continue;
        if (!ed_rows_check(v)) {
            printf("view %d: rows differ from a new layout\n", i);
            eh_dump(v);
            ok = 0;
        }
        y = ed_row_at(v, v->cur);
        if (y != v->cy || (y >= 0 && v->cx != ed_col(v, y, v->cur))) {
            printf("view %d: cursor cell %d,%d wrong\n", i, v->cx, v->cy);
            ok = 0;
        }
    }
    eh_save_screen();
    if (!tk_consistent()) {
        printf("screen differs from a new painting\n");
        eh_show_diff();
        ok = 0;
    }
    return ok;
}

static u16 eh_pattr(EdView *v, u32 pos)
{
    return tx_para_attr(v->t, pos);
}

/* Not every test uses all of this. */
static void eh_unused(void)
{
    (void)eh_style;
    (void)eh_type;
    (void)eh_text;
    (void)eh_ok;
    (void)eh_pattr;
    (void)eh_view;
    (void)eh_cmd;
    (void)eh_close;
    (void)eh_open;
    (void)eh_unused;
}

#endif
