/* t_ed_edit.c -- the editor view: movement, selection, typing, attributes,
 * styles, clipboard, undo, two views, read-only documents, hooks. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"

static EdView *start(const char *text)
{
    CHECK(tk_open_mem(41, 12));
    eh_open(text);
    memset(eh, 0, sizeof eh);
    return eh_view(0, 0, 1, 41, 10, 0);
}

/* ---- movement ---- */

static void test_move(void)
{
    EdView *v = start("one two\nthree\n\nfour five six");

    CHECK_STR(eh_text(v), "|one two/three//four five six");
    tk_type(SK_LEFT);
    CHECK_EQ(ed_pos(v), 0);
    tk_type(SK_RIGHT);
    CHECK_EQ(ed_pos(v), 1);
    tk_type(SK_CTRL | SK_RIGHT);
    CHECK_STR(eh_text(v), "one |two/three//four five six");
    tk_type(SK_END);
    CHECK_STR(eh_text(v), "one two|/three//four five six");
    tk_type(SK_DOWN);
    CHECK_STR(eh_text(v), "one two/three|//four five six");
    tk_type(SK_DOWN);
    tk_type(SK_DOWN);           /* the column is remembered */
    CHECK_STR(eh_text(v), "one two/three//four fi|ve six");
    tk_type(SK_HOME);
    tk_type(SK_CTRL | SK_LEFT);
    CHECK_STR(eh_text(v), "one two/|three//four five six");
    tk_type(SK_CTRL | SK_UP);
    CHECK_STR(eh_text(v), "|one two/three//four five six");
    tk_type(SK_CTRL | SK_DOWN);
    tk_type(SK_CTRL | SK_DOWN);
    CHECK_STR(eh_text(v), "one two/three/|/four five six");
    tk_type(SK_CTRL | SK_END);
    CHECK_EQ(ed_pos(v), ed_last(v));
    tk_type(SK_RIGHT);
    CHECK_EQ(ed_pos(v), ed_last(v));
    tk_type(SK_CTRL | SK_HOME);
    CHECK_EQ(ed_pos(v), 0);
    tk_type(SK_UP);
    CHECK_EQ(ed_pos(v), 0);
    CHECK(eh_ok());
    eh_close();
}

static void test_page(void)
{
    char line[16];
    EdView *v = start("");
    int i;

    for (i = 0; i < 40; i++) {
        gus_fmt(line, sizeof line, "%sline %02d", i ? "\n" : "", i);
        eh_add(line, 0, 0);
    }
    ed_goto(v, 2);
    CHECK(eh_ok());
    tk_type(SK_PGDN);
    CHECK_EQ(ed_pos(v), 9 * 8 + 2);
    CHECK(tk_shows(1, "line 09"));
    CHECK(eh_ok());
    tk_type(SK_PGUP);
    CHECK_EQ(ed_pos(v), 2);
    CHECK(eh_ok());
    for (i = 0; i < 6; i++)
        tk_type(SK_PGDN);
    CHECK_EQ(ed_pos(v), 39 * 8 + 2);
    CHECK(eh_ok());
    for (i = 0; i < 6; i++)
        tk_type(SK_PGUP);
    CHECK_EQ(ed_pos(v), 2);
    CHECK(tk_shows(1, "line 00"));
    for (i = 0; i < 15; i++) {
        tk_type(SK_DOWN);
        CHECK(eh_ok());
    }
    CHECK_EQ(ed_pos(v), 15 * 8 + 2);
    for (i = 0; i < 15; i++) {
        tk_type(SK_UP);
        CHECK(eh_ok());
    }
    CHECK_EQ(ed_pos(v), 2);
    ed_goto(v, 30 * 8);
    CHECK(eh_ok());
    CHECK(v->cy >= 0);
    eh_close();
}

static void test_select(void)
{
    EdView *v = start("one two\nthree");
    u32 a, b;

    CHECK(!ed_get_selection(v, &a, &b));
    tk_type(SK_SHIFT | SK_RIGHT);
    tk_type(SK_SHIFT | SK_CTRL | SK_RIGHT);
    CHECK_STR(eh_text(v), "{one |two/three");
    CHECK(eh_ok());
    tk_type(SK_SHIFT | SK_DOWN);
    CHECK_STR(eh_text(v), "{one two/thre|e");
    CHECK(eh_ok());
    tk_type(SK_LEFT);           /* to the edge */
    CHECK_STR(eh_text(v), "|one two/three");
    CHECK(eh_ok());
    tk_type(SK_F1 + 7);         /* F8, extend */
    tk_type(SK_END);
    CHECK_STR(eh_text(v), "{one two|/three");
    CHECK(ed_cmd_state(v, CMD_EDIT_EXTEND) & TUI_CS_CHECKED);
    tk_type(SK_F1 + 7);
    tk_type(SK_RIGHT);
    CHECK_STR(eh_text(v), "one two|/three");
    tk_type(SK_CTRL | 'A');
    CHECK_STR(eh_text(v), "{one two/three|");
    ed_select(v, 5, 2);
    CHECK_STR(eh_text(v), "on|e t{wo/three");
    CHECK(ed_get_selection(v, &a, &b) && a == 2 && b == 5);
    CHECK(eh_ok());
    /* Mouse: press, drag. */
    tk_mouse(SM_PRESS, 1, 4, 1);
    tk_mouse(SM_MOVE, 1, 2, 2);
    tk_mouse(SM_RELEASE, 1, 2, 2);
    tk_drain();
    CHECK_STR(eh_text(v), "one {two/th|ree");
    CHECK(eh_ok());
    eh_close();
}

/* ---- the mouse ---- */

static u32 press_at;

static u32 press_clock(void)
{
    return press_at;
}

static void twice(int x, int y)
{
    press_at += 5000;
    tk_mouse(SM_PRESS, 1, x, y);
    tk_mouse(SM_RELEASE, 1, x, y);
    tk_drain();
    press_at += 100;
    tk_mouse(SM_PRESS, 1, x, y);
    tk_drain();
}

/* A double click selects a word without the blanks behind it (UX2-140). */
static void test_word(void)
{
    EdView *v = start("one two  (three) four\nfive");

    tui_press_clock = press_clock;
    twice(5, 1);
    CHECK_STR(eh_text(v), "one {two|  (three) four/five");
    tk_mouse(SM_MOVE, 1, 6, 1);                 /* the hand shakes */
    tk_drain();
    CHECK_STR(eh_text(v), "one {two|  (three) four/five");
    tk_mouse(SM_MOVE, 1, 12, 1);                /* and goes on */
    tk_mouse(SM_RELEASE, 1, 12, 1);
    tk_drain();
    CHECK_EQ(v->anchor, 4);
    CHECK(v->cur > 9);
    twice(1, 1);
    CHECK_EQ(v->anchor, 0);
    CHECK_EQ(v->cur, 3);
    twice(11, 1);                               /* the sign is not the word */
    CHECK(v->anchor >= 9 && v->cur <= 16 && v->cur > v->anchor);
    twice(7, 1);                                /* a blank */
    CHECK_EQ(v->anchor, v->cur);
    CHECK(eh_ok());
    /* Two clicks on two words of the line are two clicks. */
    press_at += 5000;
    tk_mouse(SM_PRESS, 1, 1, 1);
    tk_mouse(SM_RELEASE, 1, 1, 1);
    tk_drain();
    press_at += 100;
    tk_mouse(SM_PRESS, 1, 6, 1);
    tk_drain();
    CHECK_EQ(v->anchor, v->cur);
    CHECK_EQ(v->cur, 6);
    tui_press_clock = os_ticks;
    eh_close();
}

/* The wheel and the bar move the view; the cursor stays in the text, off the
 * screen, until a key comes (UX2-141). */
static void test_wheel(void)
{
    char line[16];
    EdView *v = start("");
    int i;

    for (i = 0; i < 40; i++) {
        gus_fmt(line, sizeof line, "%sline %02d", i ? "\n" : "", i);
        eh_add(line, 0, 0);
    }
    ed_goto(v, 2);
    tk_drain();
    CHECK(tk_shows(1, "line 00"));
    tk_mouse(SM_WHEEL_DOWN, 0, 5, 5);
    tk_mouse(SM_WHEEL_DOWN, 0, 5, 5);
    tk_drain();
    CHECK_EQ(ed_pos(v), 2);
    CHECK(tk_shows(1, "line 06"));
    CHECK(v->cy < 0);
    CHECK(eh_ok());
    tk_mouse(SM_WHEEL_UP, 0, 5, 5);
    tk_drain();
    CHECK(tk_shows(1, "line 03"));
    tk_type('x');
    tk_drain();
    CHECK_EQ(ed_pos(v), 3);
    CHECK(v->cy >= 0);
    CHECK(tk_shows(v->cy + 1, "lixne 00"));
    CHECK(eh_ok());
    /* It ends where the text does. */
    for (i = 0; i < 30; i++)
        tk_mouse(SM_WHEEL_DOWN, 0, 5, 5);
    tk_drain();
    CHECK_EQ(ed_pos(v), 3);
    CHECK(eh_ok());
    tk_type(SK_DOWN);
    CHECK(tk_shows(v->cy + 1, "line 01"));
    /* The bar. */
    tk_mouse(SM_PRESS, 1, 40, 9);
    tk_drain();
    CHECK(eh_ok());
    eh_close();
}

/* ---- typing ---- */

static void test_type(void)
{
    EdView *v = start("");

    eh_type("Hello wrld");
    tk_type(SK_LEFT);
    tk_type(SK_LEFT);
    tk_type(SK_LEFT);
    eh_type("o");
    CHECK_STR(eh_text(v), "Hello wo|rld");
    CHECK(eh_ok());
    tk_type(SK_INS);
    eh_type("XYZ!");
    CHECK_STR(eh_text(v), "Hello woXYZ!|");
    tk_type(SK_INS);
    ed_select(v, 5, 12);
    eh_type("?");
    CHECK_STR(eh_text(v), "Hello?|");
    CHECK(eh_ok());
    tk_type(SK_TAB);
    eh_type("x\ny");
    CHECK_STR(eh_text(v), "Hello?>x/y|");
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    CHECK_STR(eh_text(v), "Hello?>x|");
    tk_type(SK_HOME);
    tk_type(SK_DEL);
    CHECK_STR(eh_text(v), "|ello?>x");
    tk_type(SK_BKSP);
    CHECK_STR(eh_text(v), "|ello?>x");
    tk_type(SK_CTRL | SK_DEL);
    CHECK_STR(eh_text(v), "|?>x");
    tk_type(SK_CTRL | SK_END);
    tk_type(SK_CTRL | SK_BKSP);
    CHECK_STR(eh_text(v), "?>|");
    CHECK(eh_ok());
    eh_close();
}

static void test_wrap_typing(void)
{
    EdView *v = start("");
    int i;

    for (i = 0; i < 30; i++) {
        eh_type(i % 7 == 3 ? "extraordinary " : "word ");
        CHECK(eh_ok());
    }
    ed_goto(v, 20);
    for (i = 0; i < 60; i++) {
        eh_type(i % 9 == 5 ? " " : "z");
        CHECK(eh_ok());
    }
    for (i = 0; i < 60; i++) {
        tk_type(i & 1 ? SK_BKSP : SK_DEL);
        CHECK(eh_ok());
    }
    eh_close();
}

/* Blanks hang over the edge of a full line and take no cells. */
static void test_hanging(void)
{
    EdView *v = start("");
    int i;

    for (i = 0; i < 40; i++)
        eh_type("x");
    eh_type("   ");
    CHECK(eh_ok());
    CHECK_EQ(v->row[0].cells, 40);
    for (i = 0; i < 5; i++) {
        tk_type(SK_BKSP);
        CHECK(eh_ok());
        CHECK_EQ(v->row[0].cells, GUS_MIN(40, 42 - i));
    }
    eh_close();
}

static void test_paragraphs(void)
{
    EdView *v = start("Head");

    CHECK_EQ(eh_style("h1"), GE_OK);
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    CHECK(tk_consistent());
    tk_type(SK_END);
    eh_type("\nbody");
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    CHECK_EQ(eh_pattr(v, 5), TXS_P);
    CHECK(eh_ok());
    ed_goto(v, 0);              /* in front of a heading */
    tk_type(SK_ENTER);
    CHECK_STR(eh_text(v), "/|Head/body");
    CHECK_EQ(eh_pattr(v, 0), TXS_P);
    CHECK_EQ(eh_pattr(v, 1), TXS_H1);
    ed_goto(v, 3);              /* within one */
    tk_type(SK_ENTER);
    CHECK_EQ(eh_pattr(v, 1), TXS_H1);
    CHECK_EQ(eh_pattr(v, 4), TXS_H1);
    CHECK(eh_ok());
    tk_type(SK_CTRL | SK_END);
    CHECK_EQ(eh_style("ol"), GE_OK);
    CHECK(tk_consistent());
    CHECK(tk_shows(4, "1. body"));
    eh_type("\nsecond\n");
    CHECK(tk_shows(5, "2. second"));
    CHECK(tk_shows(6, "3."));
    tk_type(SK_ENTER);          /* an empty item ends the list */
    CHECK_STR(eh_text(v), "/He/ad/body/second/|");
    CHECK_EQ(eh_pattr(v, ed_last(v)), TXS_P);
    CHECK(eh_ok());
    /* Joining keeps the style of the first. */
    ed_goto(v, 4);
    tk_type(SK_BKSP);
    ed_goto(v, 5);
    tk_type(SK_DEL);
    CHECK_STR(eh_text(v), "/Head|body/second/");
    CHECK_EQ(eh_pattr(v, 1), TXS_H1);
    CHECK(eh_ok());
    /* But an empty paragraph vanishes. */
    ed_goto(v, 0);
    tk_type(SK_DEL);
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    CHECK_EQ(eh_style("nosuch"), GE_NOTFOUND);
    CHECK(eh_ok());
    eh_close();
}

static void test_break(void)
{
    EdView *v = start("one\ntwo\nthree");

    ed_goto(v, 5);
    CHECK_EQ(eh_cmd(CMD_PARA_BREAK), GE_OK);
    CHECK(eh_ok());
    CHECK(tk_shows(2, "page break") && tk_shows(3, "two"));
    tk_type(SK_UP);
    CHECK_EQ(ed_pos(v), 1);
    tk_type(SK_DOWN);
    CHECK_EQ(ed_pos(v), 5);
    tk_type(SK_ENTER);          /* the break stays in front */
    CHECK(eh_pattr(v, 4) & TXP_BREAK);
    CHECK(!(eh_pattr(v, 6) & TXP_BREAK));
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK(eh_ok());
    CHECK_EQ(eh_cmd(CMD_PARA_BREAK), GE_OK);
    CHECK_EQ(eh_pattr(v, 5), 0);
    CHECK_EQ(eh_cmd(CMD_PARA_CENTER), GE_OK);
    CHECK_EQ(eh_pattr(v, 5), TXP_ALIGN_CENTER);
    CHECK(ed_cmd_state(v, CMD_PARA_CENTER) & TUI_CS_CHECKED);
    CHECK(eh_ok());
    eh_type("xy");
    CHECK(eh_ok());
    CHECK_EQ(eh_cmd(CMD_PARA_RIGHT), GE_OK);
    eh_type("xy");
    CHECK(eh_ok());
    CHECK_EQ(eh_cmd(CMD_PARA_ALIGN), GE_OK);
    CHECK_EQ(eh_pattr(v, 5), 0);
    CHECK_EQ(eh_cmd(CMD_PARA_KEEP), GE_OK);
    CHECK_EQ(eh_pattr(v, 5), TXP_KEEP);
    CHECK_EQ(eh_cmd(CMD_VIEW_MARKS), GE_OK);
    CHECK(eh_ok());
    eh_type("k");
    CHECK(eh_ok());
    eh_close();
}

/* ---- attributes ---- */

static void test_attrs(void)
{
    EdView *v = start("plain text here");
    EdInfo info;

    ed_select(v, 6, 10);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_EQ(tx_attr(v->t, 6), TXA_BOLD);
    CHECK_EQ(tx_attr(v->t, 9), TXA_BOLD);
    CHECK_EQ(tx_attr(v->t, 5), 0);
    CHECK_EQ(tx_attr(v->t, 10), 0);
    CHECK_STR(eh_text(v), "plain {text| here");
    CHECK(ed_cmd_state(v, CMD_TEXT_BOLD) & TUI_CS_CHECKED);
    ed_select(v, 0, 10);        /* mixed: on */
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_EQ(tx_attr(v->t, 0), TXA_BOLD);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_EQ(tx_attr(v->t, 7), 0);
    CHECK_EQ(eh_cmd(CMD_TEXT_SUPER), GE_OK);
    CHECK_EQ(eh_cmd(CMD_TEXT_SUB), GE_OK);
    CHECK_EQ(tx_attr(v->t, 0), TXA_SUB);
    CHECK_EQ(eh_cmd(CMD_TEXT_PLAIN), GE_OK);
    CHECK_EQ(tx_attr(v->t, 0), 0);
    CHECK(eh_ok());
    /* For what is typed next. */
    tk_type(SK_CTRL | SK_END);
    tk_type(SK_CTRL | 'B');
    ed_info(v, &info);
    CHECK_EQ(info.attr, TXA_BOLD);
    eh_type("bo\nld");
    CHECK_EQ(tx_attr(v->t, 15), TXA_BOLD);
    CHECK_EQ(tx_attr(v->t, 18), TXA_BOLD);
    tk_type(SK_CTRL | 'B');
    eh_type("x");
    CHECK_EQ(tx_attr(v->t, 20), 0);
    tk_type(SK_LEFT);           /* taken from the character before */
    eh_type("y");
    CHECK_EQ(tx_attr(v->t, 20), TXA_BOLD);
    CHECK(eh_ok());
    eh_close();
}

static void test_special(void)
{
    EdView *v = start("ab");

    eh_add("note", TXA_NOTE, 0);
    eh_add("cd", 0, 0);
    ed_goto(v, 2);
    eh_type("1");
    CHECK_EQ(tx_attr(v->t, 2), 0);
    ed_goto(v, 5);
    eh_type("2");
    CHECK_EQ(tx_attr(v->t, 5), TXA_NOTE);
    ed_goto(v, 8);
    eh_type("3");
    CHECK_EQ(tx_attr(v->t, 8), 0);
    CHECK_STR(eh_text(v), "ab1no2te3|cd");
    CHECK(eh_ok());
    eh_close();
}

/* ---- undo ---- */

static void test_undo(void)
{
    EdView *v = start("");
    int i;

    CHECK(!(ed_cmd_state(v, CMD_EDIT_UNDO) & TUI_CS_ENABLED));
    CHECK_EQ(ed_undo(v), GE_NOTFOUND);
    eh_type("some words");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "|");
    CHECK_EQ(ed_redo(v), GE_OK);
    CHECK_STR(eh_text(v), "some words|");
    tk_type(SK_LEFT);           /* a new step after moving */
    tk_type(SK_RIGHT);
    eh_type("!");
    tk_type(SK_CTRL | 'Z');
    CHECK_STR(eh_text(v), "some words|");
    tk_type(SK_CTRL | 'Y');
    CHECK_STR(eh_text(v), "some words!|");
    /* A long run is taken back in pieces that start with a word. */
    ed_select(v, 0, ed_last(v));
    tk_type(SK_DEL);
    eh_type("one two three four five six seven eight");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "one two three four five |");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "|");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "some words!|");
    /* Enter with its style change is one step. */
    CHECK_EQ(eh_style("h2"), GE_OK);
    tk_type(SK_ENTER);
    CHECK_EQ(eh_pattr(v, ed_last(v)), TXS_P);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "some words!|");
    CHECK_EQ(eh_pattr(v, 0), TXS_H2);
    /* Backspaces are one step. */
    for (i = 0; i < 5; i++)
        tk_type(SK_BKSP);
    CHECK_STR(eh_text(v), "some w|");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "some words!|");
    CHECK(eh_ok());
    /* Attributes leave the cursor alone. */
    ed_select(v, 0, 4);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    ed_goto(v, 7);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(ed_pos(v), 7);
    CHECK_EQ(tx_attr(v->t, 0), 0);
    CHECK(eh_ok());
    /* Joined by the host. */
    CHECK_EQ(ed_replace_selection(v, (const u8 *)"A", 1, 0), GE_OK);
    ed_join_next(v);
    CHECK_EQ(ed_replace_selection(v, (const u8 *)"B", 1, 0), GE_OK);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "some wo|rds!");
    eh_close();
}

/* Undoing what is not in the text leaves the cursor where it is, wherever an
 * earlier undo was. */
static void test_undo_nothing(void)
{
    EdView *v = start("");
    u8 op[40];
    u16 n;
    int i;

    for (i = 0; i < 30; i++)
        eh_add("a paragraph\n", 0, 0);
    ed_select(v, 300, 305);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_EQ(ed_undo(v), GE_OK);
    ed_select(v, 4, ed_last(v));
    tk_type(SK_DEL);
    n = tx_op_prop(op, sizeof op, "title", "x");
    CHECK_EQ(doc_apply(eh_doc, op, n, 0), GE_OK);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "a pa|");
    CHECK(eh_ok());
    eh_close();
}

/* A deletion and an attribute change of several operations. */
static void test_large(void)
{
    EdView *v = start("");
    u32 len, sum;
    int i;

    for (i = 0; i < 120; i++) {
        eh_add("some text with ", 0, 0);
        eh_add("alternating", (u16)(i & 1 ? TXA_BOLD : TXA_ITALIC), 0);
        eh_add(" looks\n", 0, (u16)(i % 5));
    }
    len = tx_len(v->t);
    sum = tx_checksum(v->t);
    tk_type(SK_CTRL | 'A');
    CHECK_EQ(eh_cmd(CMD_TEXT_UNDER), GE_OK);
    CHECK_EQ(tx_attr(v->t, 0), TXA_UNDER);
    CHECK_EQ(tx_attr(v->t, len - 3), TXA_UNDER);
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(tx_checksum(v->t), sum);
    CHECK_EQ(eh_style("quote"), GE_OK);
    CHECK_EQ(eh_pattr(v, 0), TXS_QUOTE);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(tx_checksum(v->t), sum);
    tk_type(SK_CTRL | 'A');
    tk_type(SK_DEL);
    CHECK_EQ(tx_len(v->t), 1);
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(tx_len(v->t), len);
    CHECK_EQ(tx_checksum(v->t), sum);
    CHECK(eh_ok());
    /* Through the clipboard, and back. */
    tk_type(SK_CTRL | 'A');
    tk_type(SK_CTRL | 'X');
    CHECK_EQ(tx_len(v->t), 1);
    tk_type(SK_CTRL | 'V');
    CHECK_EQ(tx_len(v->t), len);
    CHECK_EQ(tx_check(v->t), GE_OK);
    CHECK(eh_ok());
    eh_close();
}

/* ---- the clipboard ---- */

static void test_clip(void)
{
    EdView *v = start("one\ntwo\nthree");
    u8 buf[20];
    u16 n;

    CHECK_EQ(ed_paste(v), GE_NOTFOUND);
    ed_select(v, 4, 7);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_EQ(eh_style("li"), GE_OK);
    ed_select(v, 5, 10);        /* "wo/th" */
    tk_type(SK_CTRL | 'C');
    CHECK_EQ(ed_clip_len(), 5);
    n = ed_clip_text(1, buf, sizeof buf);
    CHECK_EQ(n, 4);
    CHECK_MEM(buf, "o\nth", 4);
    ed_goto(v, 1);
    tk_type(SK_CTRL | 'V');
    CHECK_STR(eh_text(v), "owo/th|ne/two/three");
    CHECK_EQ(eh_pattr(v, 0), TXS_LI);
    CHECK_EQ(eh_pattr(v, 4), TXS_P);
    CHECK_EQ(tx_attr(v->t, 1), TXA_BOLD);
    CHECK_EQ(tx_attr(v->t, 4), 0);
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "o|ne/two/three");
    ed_select(v, 0, 4);
    tk_type(SK_CTRL | 'X');
    CHECK_STR(eh_text(v), "|two/three");
    CHECK_EQ(eh_pattr(v, 0), TXS_LI);
    /* Plain text takes the style of the place. */
    CHECK_EQ(ed_clip_set_text((const u8 *)"a\nb", 3), GE_OK);
    CHECK_EQ(ed_paste(v), GE_OK);
    CHECK_STR(eh_text(v), "a/b|two/three");
    CHECK_EQ(eh_pattr(v, 0), TXS_LI);
    CHECK_EQ(eh_pattr(v, 2), TXS_LI);
    CHECK(eh_ok());
    eh_close();
}

/* Both ends of what is pasted, in an empty paragraph and in one with text. */
static void test_clip_list(void)
{
    EdView *v = start("one\ntwo\nthree\n\nend");

    ed_select(v, 4, 13);
    CHECK_EQ(eh_style("li"), GE_OK);
    CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);     /* two, three: no mark */
    ed_goto(v, 14);
    CHECK_EQ(ed_paste(v), GE_OK);
    CHECK_STR(eh_text(v), "one/two/three/two/three|/end");
    CHECK_EQ(eh_pattr(v, 14), TXS_LI);
    CHECK_EQ(eh_pattr(v, 18), TXS_LI);
    CHECK_EQ(eh_pattr(v, 24), TXS_P);
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(v), GE_OK);                /* in one step */
    CHECK_STR(eh_text(v), "one/two/three/|/end");
    CHECK_EQ(eh_pattr(v, 14), TXS_P);
    ed_goto(v, 15);
    CHECK_EQ(ed_paste(v), GE_OK);               /* in front of "end" */
    CHECK_EQ(eh_pattr(v, 15), TXS_LI);
    CHECK_EQ(eh_pattr(v, 19), TXS_P);
    CHECK_EQ(ed_undo(v), GE_OK);
    ed_select(v, 4, 7);                         /* only words of one */
    CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);
    CHECK_STR(tui_stat_msg, "Copied");
    ed_goto(v, 14);
    CHECK_EQ(ed_paste(v), GE_OK);
    CHECK_EQ(eh_pattr(v, 14), TXS_P);
    CHECK_EQ(ed_undo(v), GE_OK);
    ed_select(v, 4, 14);                        /* with both marks */
    CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);
    ed_goto(v, 14);
    CHECK_EQ(ed_paste(v), GE_OK);
    CHECK_STR(eh_text(v), "one/two/three/two/three/|/end");
    CHECK_EQ(eh_pattr(v, 18), TXS_LI);
    CHECK_EQ(eh_pattr(v, 24), TXS_P);
    CHECK(eh_ok());
    eh_close();
}

static void test_fragment(void)
{
    EdView *v = start("xy");
    TxDoc *d;
    int id;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_style_id(d, "other", 1), TXS_USER);
    id = tx_style_id(d, "mine", 1);
    CHECK_EQ(tx_insert(d->text, 0, (const u8 *)"ab", 2, TXA_ITALIC), GE_OK);
    CHECK_EQ(tx_insert(d->text, 2, (const u8 *)"\n", 1, (u16)id), GE_OK);
    CHECK_EQ(tx_insert(d->text, 3, (const u8 *)"cd", 2, 0), GE_OK);
    ed_goto(v, 1);
    CHECK_EQ(ed_insert_doc_fragment(v, d, 1, 5), GE_OK);
    CHECK_STR(eh_text(v), "xb/cd|y");
    CHECK_STR(tx_style_name(v->tx, eh_pattr(v, 0)), "mine");
    CHECK_EQ(tx_attr(v->t, 1), TXA_ITALIC);
    CHECK_EQ(ed_insert_doc_fragment(v, v->tx, 0, 1), GE_RANGE);
    CHECK(eh_ok());
    tx_doc_free(d);
    eh_close();
}

/* ---- several views, read-only, hooks ---- */

static void test_two_views(void)
{
    EdView *a, *b;

    CHECK(tk_open_mem(80, 25));
    eh_open("alpha beta gamma\ndelta epsilon");
    a = eh_view(0, 0, 1, 30, 10, TW_DOC);
    b = eh_view(1, 32, 1, 20, 10, TW_DOC);
    ed_select(b, 6, 10);
    ed_goto(a, 0);
    tui_win_activate(eh[0].w);
    eh_type("NEW ");
    CHECK_STR(eh_text(a), "NEW |alpha beta gamma/delta epsilon");
    CHECK_STR(eh_text(b), "NEW alpha {beta| gamma/delta epsilon");
    CHECK(eh_ok());
    ed_select(a, 0, 12);
    tk_type(SK_DEL);
    CHECK_STR(eh_text(b), "{ta| gamma/delta epsilon");
    CHECK(eh_ok());
    CHECK_EQ(ed_undo(a), GE_OK);
    CHECK_STR(eh_text(a), "NEW alpha be|ta gamma/delta epsilon");
    CHECK(eh_ok());
    eh_close();
}

/* One character put in by another view just before the tab the cursor
 * stands behind: the tab takes more than the cell before the cursor. */
static void test_before_tab(void)
{
    EdView *a, *b;

    CHECK(tk_open_mem(80, 25));
    eh_open("ab\tcdef\n\tx y");
    a = eh_view(0, 0, 1, 30, 10, TW_DOC);
    b = eh_view(1, 32, 1, 20, 10, TW_DOC);
    ed_goto(a, 3);
    ed_goto(b, 2);
    CHECK(eh_ok());
    eh_type("X");
    CHECK_STR(eh_text(a), "abX>|cdef/>x y");
    CHECK(eh_ok());
    tk_type(SK_BKSP);
    CHECK_STR(eh_text(a), "ab>|cdef/>x y");
    CHECK(eh_ok());
    /* A tab and more before anything is painted. */
    CHECK_EQ(ed_type(b, '\t'), GE_OK);
    CHECK_EQ(ed_type(b, 'z'), GE_OK);
    ed_goto(b, 0);
    CHECK_EQ(ed_type(b, 'y'), GE_OK);
    CHECK(eh_ok());
    eh_close();
}

static void test_read_only(void)
{
    EdView *v = start("fixed text");
    u32 rev = doc_revision(eh_doc);

    ed_set_read_only(v, 1);
    eh_type("x\n");
    tk_type(SK_BKSP);
    tk_type(SK_DEL);
    tk_type(SK_TAB);
    CHECK_EQ(ed_set_style(v, TXS_H1), GE_PERM);
    CHECK_EQ(ed_toggle_attr(v, TXA_BOLD), GE_PERM);
    CHECK_EQ(ed_undo(v), GE_PERM);
    CHECK_EQ(ed_replace_selection(v, (const u8 *)"a", 1, 0), GE_PERM);
    CHECK_EQ(doc_revision(eh_doc), rev);
    CHECK(tk_shows(11, "Read only"));
    tk_type(SK_SHIFT | SK_END);
    CHECK_EQ(ed_cut(v), GE_PERM);
    CHECK_EQ(ed_copy(v), GE_OK);
    CHECK_EQ(ed_clip_len(), 10);
    CHECK(!(ed_cmd_state(v, CMD_EDIT_CUT) & TUI_CS_ENABLED));
    CHECK(ed_cmd_state(v, CMD_EDIT_COPY) & TUI_CS_ENABLED);
    CHECK_EQ(ed_cmd_state(v, CMD_FILE_SAVE), TUI_CS_UNKNOWN);
    eh_close();
}

static void on_change(void *ctx, EdView *v, int what)
{
    (void)v;
    *(int *)ctx |= what;
}

static int two_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                     int max)
{
    (void)ctx;
    (void)v;
    if (max < 1 || from >= 8 || to <= 4)
        return 0;
    out[0].from = 4;
    out[0].to = 8;
    out[0].note = 0;
    return 1;
}

static void test_hooks(void)
{
    EdView *v = start("one four long words that go on over the edge of it");
    EdHooks h;
    EdInfo info;
    int what = 0;

    memset(&h, 0, sizeof h);
    h.ctx = &what;
    h.changed = on_change;
    h.marks = two_marks;
    ed_set_hooks(v, &h);
    CHECK(eh_ok());
    CHECK(scr_cell(4, 1)->mono != scr_cell(3, 1)->mono ||
          scr_cell(4, 1)->color != scr_cell(3, 1)->color);
    CHECK_EQ(scr_cell(8, 1)->color, scr_cell(3, 1)->color);
    (void)ed_changes(v);
    tk_type(SK_RIGHT);
    CHECK_EQ(what, ED_CH_CURSOR);
    CHECK_EQ(ed_changes(v), ED_CH_CURSOR);
    CHECK_EQ(ed_changes(v), 0);
    eh_type("x");
    CHECK(what & ED_CH_TEXT);
    ed_goto(v, 45);
    ed_info(v, &info);
    CHECK_EQ(info.line, 1);
    CHECK_EQ(info.para, 0);
    CHECK_EQ(info.col, 45 - (int)v->row[1].pos);
    CHECK_EQ(info.len, 52);
    eh_close();
}

/* ---- the document type ---- */

static void test_doctype(void)
{
    Doc *d;
    TxDoc *m;
    u8 op[40];
    u16 n;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, "ed_t.gw",
                      DOC_CREATE | DOC_NORECOVER, NULL), GE_OK);
    n = tx_op_insert(op, sizeof op, 0, (const u8 *)"saved", 5, TXA_BOLD);
    CHECK_EQ(doc_apply(d, op, n, 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(doc_modified(d), 0);
    doc_close(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "ed_t.gw", 0, NULL), GE_OK);
    m = (TxDoc *)doc_model(d);
    CHECK_EQ(tx_len(m->text), 6);
    CHECK_EQ(tx_attr(m->text, 0), TXA_BOLD);
    CHECK_EQ(ed_doctype_write.get_rev(m), 1);
    ed_doctype_write.set_rev(m, 3000000000UL);
    CHECK_EQ(ed_doctype_write.get_rev(m), 3000000000UL);
    doc_close(d);
    CHECK_EQ(os_remove("ed_t.gw"), 0);
}

/* ---- a character that GUS has not: {u+0141} ---- */

/* It is one character for the cursor and for what deletes. */
static void test_tag(void)
{
    EdView *v = start("");

    eh_type("Z");
    tui_no_char(0x142);
    eh_type("oty");
    CHECK_STR(eh_text(v), "Z{u+0142}oty|");
    tk_type(SK_HOME);
    tk_type(SK_RIGHT);
    tk_type(SK_RIGHT);
    CHECK_STR(eh_text(v), "Z{u+0142}|oty");
    tk_type(SK_LEFT);
    CHECK_STR(eh_text(v), "Z|{u+0142}oty");
    tk_type(SK_DEL);
    CHECK_STR(eh_text(v), "Z|oty");
    tui_no_char(0x142);
    tk_type(SK_BKSP);
    CHECK_STR(eh_text(v), "Z|oty");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(ed_pos(v), 9);
    /* All of it is in the word. */
    tk_type(SK_CTRL | SK_LEFT);
    CHECK_EQ(ed_pos(v), 0);
    tk_type(SK_CTRL | SK_RIGHT);
    CHECK_EQ(ed_pos(v), ed_last(v));
    tk_type(SK_CTRL | SK_BKSP);
    CHECK_STR(eh_text(v), "|");
    /* Above and below: never inside. */
    eh_type("12345\n");
    tui_no_char(0x1F600UL);
    eh_type("x\n12345");
    tk_type(SK_UP);
    CHECK_STR(eh_text(v), "12345/|{u+1f600}x/12345");
    tk_type(SK_DOWN);
    tk_type(SK_END);
    tk_type(SK_UP);
    tk_type(SK_SHIFT | SK_RIGHT);
    CHECK_STR(eh_text(v), "12345/{{u+1f600}|x/12345");
    /* It takes the place of what is selected. */
    tui_no_char(0x141);
    CHECK_STR(eh_text(v), "12345/{u+0141}|x/12345");
    /* Typed over: one for one, both ways. */
    tk_type(SK_INS);
    tk_type(SK_HOME);
    eh_type("L");
    CHECK_STR(eh_text(v), "12345/L|x/12345");
    tui_no_char(0x17A);
    CHECK_STR(eh_text(v), "12345/L{u+017a}|/12345");
    tui_no_char(0x17A);
    CHECK_STR(eh_text(v), "12345/L{u+017a}{u+017a}|/12345");
    tk_type(SK_INS);
    /* What only looks like one is text. */
    eh_type("{U+0141}");
    tk_type(SK_BKSP);
    CHECK_STR(eh_text(v), "12345/L{u+017a}{u+017a}{U+0141|/12345");
    CHECK(eh_ok());
    eh_close();
}

/* A word with one is one burst of typing: one step back. */
static void test_tag_undo(void)
{
    extern u8 ed_op[];
    u8 op[16];
    EdView *v = start("");

    eh_type("Z");
    tui_no_char(0x142);
    eh_type("oty");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(eh_text(v), "|");
    CHECK_EQ(ed_redo(v), GE_OK);
    CHECK_STR(eh_text(v), "Z{u+0142}oty|");
    /* Another one in place of it is not made of parts of the first. */
    ed_select(v, 1, 9);
    CHECK_EQ(ed_replace_selection(v, (const u8 *)"{u+0141}", 8, ED_ATTR_KEEP),
             GE_OK);
    CHECK_STR(eh_text(v), "Z{u+0141}|oty");
    /* The last thing was to take the first brace, not the one digit that differs. */
    CHECK(memcmp(ed_op, op, tx_op_delete(op, sizeof op, 1, 1)) == 0);
    ed_set_read_only(v, 1);
    tui_no_char(0x142);
    CHECK_STR(eh_text(v), "Z{u+0141}|oty");
    CHECK(eh_ok());
    eh_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_move);
    GT_RUN(test_page);
    GT_RUN(test_select);
    GT_RUN(test_word);
    GT_RUN(test_wheel);
    GT_RUN(test_type);
    GT_RUN(test_tag);
    GT_RUN(test_tag_undo);
    GT_RUN(test_wrap_typing);
    GT_RUN(test_hanging);
    GT_RUN(test_paragraphs);
    GT_RUN(test_break);
    GT_RUN(test_attrs);
    GT_RUN(test_special);
    GT_RUN(test_undo);
    GT_RUN(test_undo_nothing);
    GT_RUN(test_large);
    GT_RUN(test_clip);
    GT_RUN(test_clip_list);
    GT_RUN(test_fragment);
    GT_RUN(test_two_views);
    GT_RUN(test_before_tab);
    GT_RUN(test_read_only);
    GT_RUN(test_hooks);
    GT_RUN(test_doctype);
    tk_end();
    return GT_END();
}
