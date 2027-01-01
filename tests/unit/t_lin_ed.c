/* t_lin_ed.c -- the text editor in linear mode (TK-15): what is written while
 * somebody types, moves and deletes, as a screen reader hears it. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"
#include "t_lin.h"

static EdView *start(void)
{
    tl_begin();
    eh_open("");
    memset(eh, 0, sizeof eh);
    return eh_view(0, 0, 1, 80, 22, 0);
}

static void test_editor(void)
{
    EdView *v = start();
    int i;

    SAID("Window: EDIT\n");
    tl_keys("Dear");
    SAID("Dear");
    tl_keys(" Ada,");
    SAID(" Ada,");
    tui_key(SK_BKSP);
    SAID("< <");
    tui_key(SK_ENTER);
    SAID("\n");
    tl_keys("thanks");
    SAID("thanks");
    tui_key(SK_UP);                         /* the line, then its column */
    SAID("\nDear Ada<<");
    tui_key(SK_RIGHT);
    SAID("d");
    tui_key(SK_CTRL | SK_HOME);
    SAID("<<<<<<<");
    tl_keys("My ");
    SAID("My Dear Ada<<<<<<<<");
    tui_key(SK_END);
    SAID("Dear Ada");
    /* A line that wraps: the word goes on in the next one. */
    for (i = 0; i < 8; i++) {
        tl_keys(" abcdefg");
        SAID(" abcdefg");
    }
    tl_keys(" abcdefg");
    SAID("\nabcdefg");
    /* What is deleted is gone from the line, which is told again. */
    ed_select(v, 3, 8);
    tui_update();
    CHECK(strncmp(heard, "\nMy Dear Ada abcdefg", 20) == 0);
    nheard = 0;
    tui_key(SK_DEL);
    tui_update();
    CHECK(strncmp(heard, "\nMy Ada abcdefg", 15) == 0);
    CHECK(eh_ok());
    eh_close();
    tl_end();
}

/* A letter that the terminal has not comes as its stand-in, without a mark; when
 * the user rests on it, it is told what it is. */
static void test_stand_in(void)
{
    EdView *v;
    int i;

    tt_set = CH_ASCII;
    v = start();
    eh_add("caf\351 noir", 0, 0);
    ed_goto(v, 2);
    tui_update();
    nheard = 0;
    tui_key(SK_RIGHT);
    SAID("f");
    for (i = 0; i < 50 && !tui_settled(); i++)
        tui_step(0);
    tui_update();
    CHECK(strstr(heard, "{e'} e acute") != NULL);
    eh_close();
    tl_end();
    tt_set = CH_AUTO;
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    tl_main();
    eh_unused();
    GT_RUN(test_editor);
    GT_RUN(test_stand_in);
    tk_end();
    return GT_END();
}
