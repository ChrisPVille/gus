/* t_tui_move.c -- what windows only move, recolour or paint later: random
 * operations on every terminal type. After each update the terminal has to
 * show what the engine drew, and that has to be what painting all of it anew
 * gives. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"

static const char *const types[] = {
    "vt100", "vt102", "vt220", "ansi", "xterm", "linear"
};

static u16 rnd(u16 n)
{
    static u32 seed = 1234;

    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

/* ---- a window of two parts, each a view of an endless sheet ---- */

typedef struct Part {
    int px, py;                 /* what of the sheet is at the top left */
    u8 salt;                    /* another sheet */
    int hx, hy, hw;             /* the highlight, in the part; hw = 0: none */
} Part;

typedef struct View {
    TuiWin *w;
    Part part[2];               /* left and right of the column `split` */
    int split;
    u32 cells;                  /* painted */
} View;

static View views[4];

static u8 sheet(const Part *p, int x, int y)
{
    static const char words[] = "Lorem ipsum  dolor sit amet,      consetetur "
        "elitr   sed diam ";
    u16 row = (u16)(p->py + y + 1000), col = (u16)(p->px + x + 1000);

    if (row % 5 == 0)
        return ' ';
    if (row % 7 == 0)
        return SG_HLINE;
    if (col % 11 == 0)
        return (u8)('0' + (row + p->salt) % 10);
    return (u8)words[(u16)(col + row * 13 + p->salt * 17) %
                     (sizeof words - 1)];
}

static void part_area(const View *v, int i, int *x, int *cw)
{
    *x = i ? v->split : 0;
    *cw = i ? tui_win_width(v->w) - v->split : v->split;
}

static void view_paint(TuiWin *w)
{
    View *v = (View *)tui_win_data(w);
    const Part *p;
    int x0, x1, y0, y1, x, y, i, px, cw;

    tw_dirty_cols(w, &x0, &x1);
    tw_dirty_rows(w, &y0, &y1);
    v->cells += (u32)(x1 - x0) * (u32)(y1 - y0);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            i = x >= v->split;
            p = &v->part[i];
            part_area(v, i, &px, &cw);
            tw_put(w, x, y, sheet(p, x - px, y),
                   tui_attr(y == p->hy && x - px >= p->hx &&
                            x - px < p->hx + p->hw ? TR_TEXT_SEL : TR_TEXT));
        }
}

static const TuiWinClass view_class = {
    "view", KC_EDIT, 0, view_paint, NULL, NULL, NULL, NULL, NULL, NULL
};

static void open_view(int i, int x, int y, int cw, int ch, u16 flags)
{
    View *v = &views[i];

    memset(v, 0, sizeof *v);
    v->split = cw / 3;
    v->part[1].salt = 3;
    v->w = tui_win_open(&view_class, "View", x, y, cw, ch, flags, v);
    CHECK(v->w != NULL);
}

/* ---- operations ---- */

/* Colours the highlight of a part, as far as it is in the part. */
static void show_mark(const View *v, int i, int on)
{
    const Part *p = &v->part[i];
    int x, cw, n;

    part_area(v, i, &x, &cw);
    n = GUS_MIN(p->hw, cw - p->hx);
    if (n > 0)
        tui_win_recolor(v->w, x + p->hx, p->hy, n, 1,
                        tui_attr(on ? TR_TEXT_SEL : TR_TEXT));
}

static void op_mark(View *v, int i)
{
    Part *p = &v->part[i];

    show_mark(v, i, 0);
    p->hx = (int)rnd(20);
    p->hy = (int)rnd(12);
    p->hw = (int)rnd(12);
    show_mark(v, i, 1);
}

static void op_move(View *v, int i, int dx, int dy)
{
    Part *p = &v->part[i];
    int x, cw;

    part_area(v, i, &x, &cw);
    if (cw <= 0)
        return;
    show_mark(v, i, 0);
    p->px += dx;
    p->py += dy;
    tui_win_move(v->w, x, 0, cw, 0, dx, dy);
    show_mark(v, i, 1);
}

static void op_later(View *v, int i)
{
    int x, cw;

    part_area(v, i, &x, &cw);
    if (cw <= 0)
        return;
    v->part[i].salt = (u8)rnd(50);
    tui_win_later(v->w, x, 0, cw, 0);
}

static void random_op(void)
{
    View *v = &views[rnd(GUS_COUNT(views))];
    int i = (int)rnd(2), n;

    if (v->w == NULL) {
        if (rnd(4) == 0)
            open_view((int)(v - views), (int)rnd(50), 1 + (int)rnd(12),
                      12 + (int)rnd(40), 5 + (int)rnd(12),
                      (u16)(rnd(2) ? TW_DOC : TW_POPUP | TW_FRAME));
        return;
    }
    switch (rnd(16)) {
    case 0:
        if (v != views) {       /* one always stays */
            tui_win_close(v->w);
            v->w = NULL;
        }
        break;
    case 1:
        tui_win_activate(v->w);
        break;
    case 2:
        /* Often as wide as the screen: there a terminal scrolls. */
        if (rnd(2))
            tui_win_place(v->w, 0, 1, scr_cols() - (int)rnd(3), 20);
        else
            tui_win_place(v->w, (int)rnd(40), 1 + (int)rnd(10),
                          12 + (int)rnd(40), 5 + (int)rnd(14));
        n = tui_win_width(v->w);
        v->split = rnd(3) ? (int)rnd((u16)n) : 0;
        tui_win_invalidate(v->w, 0, 0, 0, 0);
        break;
    case 3:
        op_later(v, i);
        break;
    case 4:
        v->part[i].salt = (u8)rnd(50);
        tui_win_invalidate(v->w, 0, 0, 0, 0);
        break;
    case 5:
        tui_win_vscroll(v->w, rnd(100), 100);
        break;
    case 6:
    case 7:
        op_move(v, i, (int)rnd(25) - 12, 0);
        break;
    case 8:
        op_move(v, i, (int)rnd(7) - 3, (int)rnd(5) - 2);
        break;
    case 9:
    case 10:
    case 11:
        op_mark(v, i);
        break;
    default:
        op_move(v, i, 0, rnd(4) ? (int)rnd(3) - 1 : (int)rnd(31) - 15);
        break;
    }
}

static int waiting(void)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(views); i++)
        if (views[i].w != NULL && tui_win_waiting(views[i].w))
            return 1;
    return 0;
}

static int good(const char *type, int step)
{
    int ok = vterm_matches_screen(&tt_vt) && tt_vt.unknown == 0;

    CHECK(ok);
    if (ok && !waiting()) {
        ok = tk_consistent();
        CHECK(ok);
    }
    if (!ok)
        printf("  %s, step %d, unknown %lu\n", type, step,
               (unsigned long)tt_vt.unknown);
    return ok;
}

static void test_random(void)
{
#ifdef GUS_HOST
    const int steps = 5000;
#else
    const int steps = 40;
#endif
    u16 t, i;
    int k, n;

    for (t = 0; t < GUS_COUNT(types); t++) {
        memset(views, 0, sizeof views);
        /* With and without a serial line: what is moved differs. */
        CHECK(tk_open_tty(types[t], 80, 24, (t & 1) ? 0 : 9600UL));
        open_view(0, 0, 1, 80, 20, TW_DOC);
        for (k = 0; k < steps; k++) {
            for (n = (int)rnd(4); n >= 0; n--)
                random_op();
            tui_update();
            if (!good(types[t], k))
                break;
            if (rnd(2)) {
                tui_paint_slice();
                if (!good(types[t], k))
                    break;
            }
        }
        while (tui_paint_slice())
            ;
        CHECK(!waiting() && tk_consistent());
        for (i = 0; i < GUS_COUNT(views); i++)
            if (views[i].w != NULL)
                tui_win_close(views[i].w);
        tk_close();
    }
}

/* ---- what it saves ---- */

static void test_saves(void)
{
    View *v = &views[0];
    u32 bytes;
    int n;

    CHECK(tk_open_tty("vt102", 80, 24, 9600UL));
    open_view(0, 0, 1, 80, 20, TW_DOC);
    tui_update();

    v->cells = 0;               /* a row of one part: 26 columns */
    op_move(v, 0, 0, 1);
    tui_update();
    CHECK_EQ(v->cells, 26);

    v->cells = 0;               /* a column: only what comes in */
    op_move(v, 1, 2, 0);
    tui_update();
    CHECK_EQ(v->cells, 2 * 18);

    v->cells = 0;               /* the cell cursor calls no paint() */
    v->part[1].hw = 9;
    show_mark(v, 1, 1);
    tui_update();
    bytes = tt_vt.bytes;
    show_mark(v, 1, 0);
    v->part[1].hy = 1;
    show_mark(v, 1, 1);
    tui_update();
    CHECK_EQ(v->cells, 0);
    CHECK(tt_vt.bytes - bytes <= 2 * 9 + 24);
    CHECK(tk_consistent());

    /* Later: nothing at once, then all of it, by itself in idle time. */
    v->cells = 0;
    op_later(v, 1);
    tui_update();
    CHECK(v->cells == 0 && tui_win_waiting(v->w));
    CHECK(tui_paint_slice());
    CHECK_EQ(v->cells, 2 * 52);
    for (n = 0; n < 50 && tui_win_waiting(v->w); n++)
        tui_step(0);
    CHECK(!tui_win_waiting(v->w));
    CHECK_EQ(v->cells, 18 * 52);
    CHECK(tk_consistent());

    /* Painting all at once leaves nothing to do; closing neither. */
    op_later(v, 0);
    tui_win_invalidate(v->w, 0, 0, 0, 0);
    CHECK(!tui_win_waiting(v->w));
    op_later(v, 0);
    tui_win_close(v->w);
    CHECK(!tui_paint_slice());
    tk_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_saves);
    GT_RUN(test_random);
    tk_end();
    return GT_END();
}
