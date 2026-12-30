/* t_lin_cards.c -- Cards in linear mode (TK-15): the rows of the list, and a
 * card as lines "label: value". */
#include "gus.h"
#include "gtest.h"
#include "t_cards.h"
#include "t_lin.h"

static void test_card(void)
{
    ct_book("lin.grf", ct_people);
    tl_begin();
    ct_begin("lin.grf");
    CHECK(tl_heard("Window: lin.grf\nBabbage, Charles"));
    tl_none();
    tl_key(SK_DOWN);
    CHECK(tl_heard("Hopper, Grace    Navy"));
    ct_cmd(CMD_APP_WHERE);
    CHECK(tl_heard("Window: lin.grf\nAll contacts\nCard 2 of 5\n"));
    tl_none();
    ct_cmd(CMD_APP_READ);
    CHECK(tl_heard("Card 2 of 5\nLast name: Hopper\nFirst name: Grace\n"
                   "Company: Navy\nPhone: 555 0100\n"));
    CHECK(tl_heard("Birthday: 1906-12-09\nCategories: compilers\n"));
    ct_end();
    CHECK_EQ(strange, 0);
}

int main(int argc, char **argv)
{
    ct_main(argc, argv);
    tl_main();
    GT_RUN(test_card);
    tk_end();
    return GT_END();
}
