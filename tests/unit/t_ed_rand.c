/* t_ed_rand.c -- random edits in two views on one document: after each, the
 * screen kept up to date in pieces must be what laying out and painting
 * everything anew gives. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"

#ifdef GUS_HOST
#define ROUNDS 60
#define EDITS 400
#else
#define ROUNDS 6
#define EDITS 60
#endif

static u32 seed;

static u32 rnd(u32 n)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (seed >> 8) % n;
}

/* Words, blanks, tabs and paragraph marks. */
static u16 random_text(u8 *buf, u16 max, int marks)
{
    u16 n = (u16)(1 + rnd(max)), i;
    u32 k;

    for (i = 0; i < n; i++) {
        k = rnd(100);
        buf[i] = (u8)(k < 18 ? ' ' : k < 20 ? '\t' : k < 23 && marks ? '\n' :
                      'a' + k % 26);
    }
    return n;
}

static u32 random_pos(EdView *v)
{
    u32 a = v->cur, d;

    if (rnd(3) == 0)
        return rnd(tx_len(v->t));
    d = rnd(120);               /* near the cursor: on the screen */
    if (rnd(2))
        return a > d ? a - d : 0;
    return GUS_MIN(a + d, ed_last(v));
}

/* An operation by somebody else. */
static void foreign(EdView *v)
{
    u8 op[600], text[100];
    u32 pos = random_pos(v), n = 1 + rnd(200);
    u16 len = 0, k;

    n = GUS_MIN(n, tx_len(v->t) - pos);
    switch (rnd(6)) {
    case 0:
        len = tx_op_insert(op, sizeof op, pos, (const u8 *)"\n", 1,
                           (u16)(rnd(17) | (rnd(5) ? 0 : TXP_BREAK)));
        break;
    case 1:
        k = random_text(text, 90, 0);
        len = tx_op_insert(op, sizeof op, pos, text, k, (u16)rnd(8));
        break;
    case 2:
        if (n > tx_len(v->t) - 1 - pos)
            n = tx_len(v->t) - 1 - pos;
        if (n > 0)
            len = tx_op_delete(op, sizeof op, pos, n);
        break;
    case 3:
        len = tx_op_attr(op, sizeof op, pos, n, 7, (u16)rnd(8));
        break;
    case 4:
        len = tx_op_pattr(op, sizeof op, pos, n, TXP_STYLE, (u16)rnd(17));
        break;
    case 5:                     /* two places at once */
        if (pos > 0)
            len = tx_op_add_retain(op, 0, sizeof op, pos);
        len = tx_op_add_insert(op, len, sizeof op, (const u8 *)"XX ", 3, 0);
        if (n > 1) {
            len = tx_op_add_retain(op, len, sizeof op, n - 1);
            len = tx_op_add_insert(op, len, sizeof op, (const u8 *)"\n", 1,
                                   (u16)rnd(17));
        }
        break;
    }
    if (len > 0)
        CHECK_EQ(doc_apply(eh_doc, op, len, 0), GE_OK);
}

static const u16 moves[] = {
    SK_LEFT, SK_RIGHT, SK_UP, SK_DOWN, SK_HOME, SK_END, SK_PGUP, SK_PGDN,
    SK_CTRL | SK_LEFT, SK_CTRL | SK_RIGHT, SK_CTRL | SK_UP,
    SK_CTRL | SK_DOWN, SK_CTRL | SK_HOME, SK_CTRL | SK_END
};

static const u16 changes[] = {
    CMD_EDIT_DELWORDLEFT, CMD_EDIT_DELWORDRIGHT, CMD_EDIT_CUT, CMD_EDIT_COPY,
    CMD_EDIT_PASTE, CMD_EDIT_UNDO, CMD_EDIT_REDO, CMD_TEXT_BOLD,
    CMD_TEXT_ITALIC, CMD_TEXT_SUPER, CMD_VIEW_MARKS,
    CMD_PARA_CENTER, CMD_PARA_RIGHT, CMD_PARA_ALIGN, CMD_PARA_BREAK,
    CMD_EDIT_OVERTYPE, CMD_VIEW_MARKS, CMD_EDIT_EXTEND, CMD_TABLE_ABOVE,
    CMD_TABLE_BELOW, CMD_TABLE_DELROW, CMD_TABLE_LEFT, CMD_TABLE_RIGHT,
    CMD_TABLE_DELCOL, CMD_TABLE_HEADER, CMD_PARA_ABOVE
};

static void one_edit(EdView *v)
{
    static u8 text[300];
    u16 n;
    int i;

    switch (rnd(13)) {
    case 12:
        if (rnd(4) == 0) {
            i = ed_table_new(v, 1 + (int)rnd(4), 1 + (int)rnd(5));
            CHECK(i == GE_OK || i == GE_UNSUPPORTED);
        }
        break;
    case 0:
    case 1:
        tk_type((u16)(rnd(6) ? 'a' + rnd(26) : ' '));
        break;
    case 2:
        tk_type(rnd(3) ? SK_BKSP : SK_ENTER);
        break;
    case 3:
        tk_type(rnd(5) ? SK_DEL : SK_TAB);
        break;
    case 4:
    case 5:
        tk_type((u16)(moves[rnd(GUS_COUNT(moves))] |
                      (rnd(4) ? 0 : SK_SHIFT)));
        break;
    case 6:
        ed_goto(v, random_pos(v));
        break;
    case 7:
        ed_select(v, random_pos(v), random_pos(v));
        break;
    case 8:
        (void)eh_cmd(changes[rnd(GUS_COUNT(changes))]);
        break;
    case 9:
        n = random_text(text, sizeof text, 1);
        if (tx_len(v->t) < 6000) {
            i = ed_replace_selection(v, text, n, ED_ATTR_KEEP);
            CHECK(i == GE_OK || i == GE_CANCEL);    /* into a definition */
        }
        break;
    case 10:
        i = ed_set_style(v, (int)rnd(17));
        CHECK(i == GE_OK || i == GE_UNSUPPORTED);   /* no row becomes text */
        break;
    case 11:
        foreign(v);
        break;
    }
}

static void test_random(void)
{
    int round, i, k, bad;
    u32 start;

    for (round = 0; round < ROUNDS; round++) {
        seed = start = 1000UL + (u32)round;
        CHECK(tk_open_mem(80, 25));
        eh_open("");
        /* The first view can scroll the terminal, the second cannot. */
        (void)eh_view(1, 34, 10, 20 + (int)rnd(20), 6 + (int)rnd(8), TW_DOC);
        (void)eh_view(0, 0, 1, round & 1 ? 80 : 12 + (int)rnd(40),
                      3 + (int)rnd(12), 0);
        if (round & 2)
            tui_win_activate(eh[1].w);
        for (i = 0; i < EDITS; i++) {
            k = tui_win_active() == eh[1].w;
            one_edit(eh[k].v);
            /* Now and then several changes before the screen is painted. */
            if (rnd(4) == 0)
                continue;
            bad = !eh_ok();
            CHECK(tx_check(eh[0].v->t) == GE_OK);
            CHECK(!bad);
            if (bad) {
                printf("seed %lu, edit %d\n", (unsigned long)start, i);
                eh_close();
                return;
            }
        }
        eh_close();
    }
}

/* A long text with long paragraphs and tables in a small window: where the
 * cursor and the ends of the selection are, found the quick way, is what
 * counting from the beginning gives. */
static void test_places(void)
{
    static u8 text[300];
    EdView *v;
    u32 pos;
    int round, i, bad = 0;

    for (round = 0; round < ROUNDS / 3 && !bad; round++) {
        seed = 4000UL + (u32)round;
        CHECK(tk_open_mem(80, 25));
        eh_open("");
        memset(eh, 0, sizeof eh);
        v = eh_view(0, 0, 1, 20 + (int)rnd(60), 5 + (int)rnd(18), 0);
        while (tx_len(v->t) < 24000) {
            CHECK_EQ(ed_replace_selection(v, text, random_text(text, 290,
                                          tx_len(v->t) > 10000), 0), GE_OK);
            if (tx_len(v->t) > 10000 && rnd(8) == 0) {
                i = ed_table_new(v, 3, 3);
                CHECK(i == GE_OK || i == GE_UNSUPPORTED);   /* in another */
            }
            if (rnd(4) == 0 && tx_len(v->t) > 10000)
                ed_goto(v, 10000 + rnd(tx_len(v->t) - 10000));
        }
        for (i = 0; i < EDITS && !bad; i++) {
            switch (rnd(8)) {
            case 0:
                ed_goto(v, rnd(tx_len(v->t)));
                break;
            case 1:
                pos = rnd(tx_len(v->t));
                ed_select(v, pos, rnd(3) ? random_pos(v)
                                         : rnd(tx_len(v->t)));
                break;
            case 2:
                (void)ed_scroll(v, (int)rnd(9) - 4);
                break;
            case 3:
                tk_type((u16)((rnd(2) ? SK_PGUP : SK_PGDN) |
                              (rnd(3) ? 0 : SK_SHIFT)));
                break;
            case 4:             /* line by line over the edge */
                for (bad = (int)rnd(20); bad > 0; bad--)
                    tk_type((u16)(rnd(8) ? SK_UP : SK_SHIFT | SK_UP));
                break;
            default:
                one_edit(v);
            }
            if (rnd(4) != 0 && !eh_info_ok(v)) {
                printf("round %d, edit %d\n", round, i);
                bad = 1;
            }
        }
        CHECK(!bad);
        eh_close();
    }
}

/* Known once, the place of the top line stays known while the user types,
 * moves and scrolls: only jumps and changes above it cost more. */
static void test_known(void)
{
    static u8 text[300];
    EdView *v;
    EdInfo in;
    int i;

    seed = 5;
    CHECK(tk_open_mem(80, 25));
    eh_open("");
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 1, 80, 23, 0);
    for (i = 0; i < 40; i++)
        CHECK_EQ(ed_replace_selection(v, text, random_text(text, 290, 1), 0),
                 GE_OK);
    ed_goto(v, tx_len(v->t) / 2);
    ed_info(v, &in);
    for (i = 0; i < 60; i++) {
        tk_type((u16)(i % 5 == 0 ? SK_ENTER : i % 5 == 1 ? 'x' :
                      i < 30 ? SK_PGDN : SK_PGUP));
        CHECK(v->top_ok || v->stale);
        CHECK(eh_info_ok(v));
    }
    eh_close();
}

/* The lines are those tx_wrap_line gives for widths of all kinds. */
static void test_wrap(void)
{
    static u8 text[300];
    EdView *v;
    int round, y;
    u16 cells;
    u32 pos;

    for (round = 0; round < ROUNDS; round++) {
        seed = 77UL + (u32)round;
        CHECK(tk_open_mem(80, 25));
        eh_open("");
        memset(eh, 0, sizeof eh);
        v = eh_view(0, 0, 1, 2 + (int)rnd(78), 23, 0);
        CHECK_EQ(ed_replace_selection(v, text, random_text(text, 290, 1), 0),
                 GE_OK);
        ed_goto(v, 0);
        CHECK(eh_ok());
        pos = 0;
        for (y = 0; y < v->h && !(v->row[y].flags & ER_NONE); y++) {
            CHECK_EQ(v->row[y].pos, pos);
            pos = tx_wrap_line(v->t, pos, (u16)v->width, (u16)v->width,
                               &cells);
            CHECK_EQ(v->row[y].cells, cells);
        }
        eh_close();
    }
}

/* Without memory for the change nothing is lost and the view is right. */
static void test_no_memory(void)
{
    static u8 text[300];
    EdView *v;
    int i, rc = GE_OK;

    CHECK(tk_open_mem(80, 25));
    eh_open("");
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 1, 80, 23, 0);
    memset(text, 'm', sizeof text);
    for (i = 0; i < 2000 && rc == GE_OK; i++)
        rc = ed_replace_selection(v, text, sizeof text, 0);
    CHECK_EQ(rc, GE_NOMEM);
    CHECK_EQ(tx_check(v->t), GE_OK);
    CHECK(eh_ok());
    eh_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_random);
    GT_RUN(test_places);
    GT_RUN(test_known);
    GT_RUN(test_wrap);
    GT_RUN(test_no_memory);
    tk_end();
    return GT_END();
}
