/* t_ed_tty.c -- the editor view on a VT100: what keystrokes cost on the
 * line, scrolling, the keys of a terminal; and what it all looks like. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "scr_golden.h"
#include "t_ed.h"

static u32 mark_bytes;

/* Bytes sent since the last call. */
static u32 sent(void)
{
    u32 n = tt_vt.bytes - mark_bytes;

    mark_bytes = tt_vt.bytes;
    return n;
}

/* Feeds bytes as the terminal sends them and handles them. */
static void keys(const char *s)
{
    Step st;

    memset(&st, 0, sizeof st);
    st.bytes = s;
    tk_run(&st, 1);
}

static EdView *start(void)
{
    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    eh_open("");
    memset(eh, 0, sizeof eh);
    return eh_view(0, 0, 1, 80, 22, 0);
}

static void test_budget(void)
{
    EdView *v = start();
    int i;
    u32 n;

    eh_add("A line of some sixty characters that ends before the edge", 0,
           0);
    eh_add("\nThe second line\n", 0, 0);
    keys("\033)");
    keys("x");                  /* also switches off the menu's look */
    (void)sent();
    for (i = 0; i < 10; i++) {
        keys("x");
        n = sent();
        CHECK_EQ(n, 1);
    }
    /* In the middle of the line. */
    ed_goto(v, 7);
    keys("y");
    (void)sent();
    keys("z");
    n = sent();
    printf("typed in the middle of a line: %lu bytes\n", (unsigned long)n);
    CHECK(n <= 70);
    /* Enter in the last paragraph on the screen. */
    keys("\033>");
    (void)sent();
    keys("\r");
    n = sent();
    printf("Enter at the end: %lu bytes\n", (unsigned long)n);
    CHECK(n <= 10);
    keys("word");
    CHECK_EQ(sent(), 4);
    keys("\177");
    n = sent();
    printf("Backspace at the end: %lu bytes\n", (unsigned long)n);
    CHECK(n <= 6);
    CHECK(eh_ok());
    eh_close();
}

static void test_scroll(void)
{
    EdView *v = start();
    char line[80];
    int i;
    u32 n;

    for (i = 0; i < 60; i++) {
        gus_fmt(line, sizeof line, "%sline %02d of the text, which is long "
                "enough to cost some bytes", i ? "\n" : "", i);
        eh_add(line, 0, 0);
    }
    ed_goto(v, 0);
    for (i = 0; i < 21; i++)
        keys("\033[B");
    (void)sent();
    keys("\033[B");
    n = sent();
    printf("scrolling by a line: %lu bytes\n", (unsigned long)n);
    CHECK(n < 110);
    CHECK(eh_ok());
    /* A new line in the middle of the screen moves what is below. */
    for (i = 0; i < 9; i++)
        keys("\033[A");
    keys("\033)");
    (void)sent();
    keys("\r");
    n = sent();
    printf("Enter in the middle of the screen: %lu bytes\n",
           (unsigned long)n);
    CHECK(n < 110);
    CHECK(eh_ok());
    eh_close();
}

#ifdef GUS_DOS                  /* without the map for a VT100: F8 */
#define EXTEND "\033[19~"
#else
#define EXTEND "\033OR"         /* PF3 */
#endif

/* What only a terminal needs: Esc sequences for everything. */
static void test_keys(void)
{
    EdView *v = start();

    keys("one two");
    keys("\033(");
    CHECK_STR(eh_text(v), "|one two");
    keys("\033)");
    CHECK_STR(eh_text(v), "one two|");
    keys("\033\177");         /* Esc, Bksp */
    CHECK_STR(eh_text(v), "one |");
    keys("\002bold\002");       /* Ctrl+B */
    CHECK_EQ(tx_attr(v->t, 5), TXA_BOLD);
    keys("\033{");
    CHECK_STR(eh_text(v), "|one bold");
    keys("\033d");
    CHECK_STR(eh_text(v), "|bold");
    keys("\004");               /* Ctrl+D */
    CHECK_STR(eh_text(v), "|old");
    keys("\033y");
    keys("Xy");
    CHECK_STR(eh_text(v), "Xy|d");
    keys("\033y");
    keys("\0331");
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    keys("\033p");
    CHECK_EQ(eh_pattr(v, 0), TXS_P);
    keys("\005");               /* Ctrl+E */
    CHECK_EQ(eh_pattr(v, 0), TXP_ALIGN_CENTER);
    keys("\033,");
    CHECK_EQ(eh_pattr(v, 0), TXP_ALIGN_LEFT);
    keys("\012");               /* Ctrl+J */
    CHECK_EQ(eh_pattr(v, 0), 0);
    keys("\033\r");
    CHECK_EQ(eh_pattr(v, 0), TXP_BREAK);
    keys("\033\r");
    keys("\r\t");
    CHECK_STR(eh_text(v), "Xy/>|d");
    keys("\033<");
    keys(EXTEND);
    keys("\033>");
    CHECK_STR(eh_text(v), "{Xy/>d|");
    keys("\003");
    keys("\033>");
    keys("\026");               /* Ctrl+C, Ctrl+V */
    CHECK_STR(eh_text(v), "Xy/>dXy/>d|");
    keys("\032");               /* Ctrl+Z */
    CHECK_STR(eh_text(v), "Xy/>d|");
    keys(EXTEND "\033(");       /* select to the start of the line */
    CHECK_STR(eh_text(v), "Xy/|>d{");
    keys("\033\033");           /* Esc Esc drops it */
    CHECK_STR(eh_text(v), "Xy/|>d");
    keys("\033)");
    CHECK(eh_ok());
    eh_close();
}

/* Typed on a UTF-8 terminal: one character each in the text and on the screen,
 * and what GUS has not is there as its number, and is told (UX-009). */
static void test_accents(void)
{
    EdView *v;

    tt_set = CH_UTF8;
    v = start();
    keys("caf\303\251 \342\202\254""5");
    CHECK_STR(eh_text(v), "caf\351 \2005|");
    tui_update();
    CHECK_EQ(vterm_cell(&tt_vt, v->x + 3, 1)->ch, 0xE9);
    CHECK_EQ(vterm_cell(&tt_vt, v->x + 5, 1)->ch, 0x80);
    keys("\177\177\177\177");
    CHECK_STR(eh_text(v), "caf|");
    /* What GUS has not is there as its number, typed or pasted (UX2-159). */
    keys("\305\231");
    tk_drain();
    CHECK_STR(eh_text(v), "caf{u+0159}|");
    CHECK_STR(tui_stat_msg, "r caron is kept as {u+0159}: GUS cannot show it yet");
    keys("\177");
    CHECK_STR(eh_text(v), "caf|");
    keys("\305\201\303\263d\305\272 \360\237\230\200!");
    tk_drain();
    CHECK_STR(eh_text(v), "caf{u+0141}\363d{u+017a} {u+1f600}!|");
    CHECK_STR(tui_stat_msg, "Kept as numbers like {u+0159}: 3 characters that "
              "GUS does not have");
    CHECK(eh_ok());
    eh_close();
    /* A strict one sees the letters without their accents, not "?". */
    tt_set = CH_ASCII;
    v = start();
    eh_add("caf\351 na\357ve", 0, 0);
    tui_update();
    CHECK_EQ(vterm_cell(&tt_vt, v->x + 3, 1)->ch, 'e');
    CHECK_EQ(vterm_cell(&tt_vt, v->x + 7, 1)->ch, 'i');
    /* And a byte that it should not send is told, once. */
    keys("\351");
    tk_drain();
    CHECK(strncmp(tui_stat_msg, "The terminal sends 8-bit", 24) == 0);
    eh_close();
    tt_set = CH_AUTO;
}

/* A French paragraph on a VT100: what the marks of stand-ins cost, and the name
 * of the one under the cursor on the last line. */
static void test_marks(void)
{
    static const char text[] = "Le th\351\342tre fran\347ais a \351t\351 "
        "r\351nov\351 l'\351t\351 dernier; la sc\350ne, tr\350s ab\356m\351e, "
        "a \351t\351 refaite o\371 elle \351tait, et l'on y joue d\351j\340.";
    u32 key[2], page[2];
    EdView *v;
    int on, i;

    tt_set = CH_ASCII;
    for (on = 0; on < 2; on++) {
        scr_marks_set(on);
        v = start();
        eh_add(text, 0, 0);
        ed_goto(v, 0);
        tui_update();
        keys("x");
        (void)sent();
        for (i = 0; i < 5; i++)
            keys("x");
        key[on] = sent() / 5;
        scr_invalidate();
        tui_update();
        page[on] = sent();
        CHECK(vterm_matches_screen(&tt_vt));
        i = vterm_cell(&tt_vt, v->x + 11, 1)->mono;
        CHECK_EQ(vterm_cell(&tt_vt, v->x + 11, 1)->ch, 'e');
        CHECK_EQ(i, on ? SCR_UNDER : 0);
        /* On it the last line says what it is; the mark is not needed. */
        ed_goto(v, 11);
        tui_update();
        for (i = 0; i < 50 && !tui_settled(); i++)
            tui_step(0);
        tui_update();
        CHECK(tk_shows(23, "{e'} e acute"));
        keys("\033[C\033[C\033[C");
        for (i = 0; i < 50 && !tui_settled(); i++)
            tui_step(0);
        CHECK(!tk_shows(23, "{e'}"));
        eh_close();
    }
    printf("a key before 20 stand-ins: %lu bytes, %lu with marks; "
           "the screen anew: %lu and %lu\n", (unsigned long)key[0],
           (unsigned long)key[1], (unsigned long)page[0],
           (unsigned long)page[1]);
    tt_set = CH_AUTO;
}

/* A page with a bit of everything. */
static void golden(const char *name, int tty)
{
    EdView *v;

    if (tty)
        CHECK(tk_open_tty("vt100", 80, 24, 9600));
    else
        CHECK(tk_open_mem(80, 24));
    eh_open("");
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 0, 80, 23, TW_DOC);
    eh_add("The Annual Report", 0, 0);
    eh_add("\n", 0, TXS_TITLE);
    eh_add("Results", 0, 0);
    eh_add("\n", 0, TXS_H1);
    eh_add("Plain text with ", 0, 0);
    eh_add("bold", TXA_BOLD, 0);
    eh_add(", ", 0, 0);
    eh_add("italic", TXA_ITALIC, 0);
    eh_add(" and ", 0, 0);
    eh_add("underlined", TXA_UNDER, 0);
    eh_add(" words", 0, 0);
    eh_add("a note", TXA_NOTE, 0);
    eh_add(" that goes on over the edge of the window, page ", 0, 0);
    eh_add("page", TXA_FIELD, 0);
    eh_add(".\n", 0, 0);
    eh_add("a bullet\n", 0, TXS_LI);
    eh_add("one below it\n", 0, TXS_LI2);
    eh_add("first\n", 0, TXS_OL);
    eh_add("detail\n", 0, TXS_OL2);
    eh_add("second, and this one is so long that it needs another line to "
           "show all of it\n", 0, TXS_OL);
    eh_add("Name\tQuantity\tPrice\n", 0, TXS_TH);
    eh_add("Bolts\t12\t3.50\n", 0, TXS_TR);
    eh_add("Somebody said this.\n", 0, TXS_QUOTE);
    eh_add("code()\n", 0, TXS_CODE);
    eh_add("at the right\n", 0, TXP_ALIGN_RIGHT);
    eh_add("a new page", 0, 0);
    eh_add("\n", 0, TXP_BREAK);
    ed_select(v, 60, 75);
    tui_update();
    (void)ed_idle(v);
    CHECK(eh_ok());
    golden_check(name, scr_cell, 80, 24, v->cx + 1, v->cy + 1, 1);
    eh_close();
}

static void test_golden(void)
{
    golden("edit_mem", 0);
    golden("edit_vt100", 1);
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_budget);
    GT_RUN(test_scroll);
    GT_RUN(test_keys);
    GT_RUN(test_accents);
    GT_RUN(test_marks);
    GT_RUN(test_golden);
    tk_end();
    return GT_END();
}
