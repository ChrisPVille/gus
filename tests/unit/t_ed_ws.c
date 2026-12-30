/* t_ed_ws.c -- the editor with the WordStar key map (TK-6): the diamond, the
 * sequences behind Ctrl+K and Ctrl+Q, and the commands made for them. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"

#define C(c) (SK_CTRL | (c))

static void press(u16 a, u16 b)
{
    tui_key(a);
    if (b)
        tui_key(b);
    tui_update();
}

static void is(EdView *v, const char *want)     /* | the cursor, / a mark */
{
    const char *have = eh_text(v);

    if (strcmp(have, want) != 0)
        printf("[%s] instead of [%s]\n", have, want);
    CHECK(strcmp(have, want) == 0);
}

static EdView *start(const char *text)
{
    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_keymap_set("wordstar"), GE_OK);
    eh_open("");
    memset(eh, 0, sizeof eh);
    eh_add(text, 0, 0);
    return eh_view(0, 0, 1, 80, 22, 0);
}

static void test_diamond(void)
{
    EdView *v = start("One two\nthree\nfour");

    ed_goto(v, 0);
    press(C('D'), C('D'));
    is(v, "On|e two/three/four");
    press(C('X'), C('S'));
    is(v, "One two/t|hree/four");
    press(C('E'), C('F'));
    is(v, "One |two/three/four");
    press(C('A'), C('G'));
    is(v, "|ne two/three/four");
    press(C('Q'), 'd');                     /* with and without Ctrl */
    is(v, "ne two|/three/four");
    press(C('Q'), C('C'));
    is(v, "ne two/three/four|");
    press(SK_ALT | 'q', 'r');               /* a terminal: Esc Q R */
    is(v, "|ne two/three/four");
    CHECK(eh_ok());
    eh_close();
}

static void test_delete(void)
{
    EdView *v = start("One two\nthree\nfour");

    ed_goto(v, 4);
    press(C('Q'), 'y');
    is(v, "One |/three/four");
    press(C('U'), 0);
    is(v, "One two|/three/four");           /* behind what came back */
    ed_goto(v, 4);
    press(C('Q'), SK_BKSP);
    is(v, "|two/three/four");
    press(C('U'), 0);
    ed_goto(v, 10);
    press(C('Y'), 0);
    is(v, "One two/|four");
    press(C('Y'), 0);                       /* the last line */
    is(v, "One two/|");
    ed_goto(v, 0);
    press(C('T'), 0);
    is(v, "|two/");
    CHECK(eh_ok());
    eh_close();
}

/* A block: begin, end, and then away with it. */
static void test_block(void)
{
    EdView *v = start("One two three");
    int i;

    ed_goto(v, 4);
    press(C('K'), 'b');
    for (i = 0; i < 4; i++)
        press(C('D'), 0);
    press(C('K'), C('Y'));
    is(v, "One |three");
    /* A key that ends no sequence changes nothing, and none is typed. */
    press(C('K'), '!');
    is(v, "One |three");
    press(C('K'), SK_ESC);
    press('x', 0);
    is(v, "One x|three");
    CHECK(eh_ok());
    eh_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_diamond);
    GT_RUN(test_delete);
    GT_RUN(test_block);
    tk_end();
    return GT_END();
}
