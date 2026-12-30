/* t_lin_notes.c -- Notes in linear mode (TK-15): the list with whole titles,
 * the text beside it, looking for a note. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"
#include "t_lin.h"

static void test_notes(void)
{
    tl_begin();
    app_apply_look();
    tn_clear();
    tn_note("a.gw", "%gus write 1\n@p A title that is longer than the list "
            "is wide\n@p Second line\n");
    tn_note("b.gw", "%gus write 1\n@p Shopping\n@p Milk\n");
    /* As tn_open() has it. By date, the second one would come first if the
     * clock went on to the next second between them. */
    app_setting_set("notes.sort", "title");
    CHECK_EQ(app_new("notes"), GE_OK);
    tn_settle();
    CHECK(tl_heard("Window: Notes\n"
                   "A title that is longer than the list is wide, "));
    CHECK(tl_heard(", 1 of "));
    tl_none();
    tl_key(SK_DOWN);
    tn_settle();
    CHECK(tl_heard("\nShopping, ") && tl_heard(", 2 of 2"));
    tl_key(SK_UP);
    tn_settle();
    tl_none();
    tn_cmd(CMD_APP_READ, NULL);         /* the list, then the note */
    CHECK(tl_heard("general (2)\nA title that is longer"));
    CHECK(tl_heard("\nA title that is longer than the list is wide\n"
                   "Second line\n"));
    tl_none();
    tl_keys("shop");
    tn_settle();
    CHECK(tl_heard("Shopping, ") && tl_heard(", 1 of 1"));
    CHECK(!tl_heard("No such note"));
    tl_none();
    tl_key(SK_ENTER);                   /* into the note: the editor */
    tn_settle();
    CHECK(tl_heard("\nShopping"));
    tl_none();
    tn_cmd(CMD_APP_WHERE, NULL);
    CHECK(tl_heard("Window: Notes\nFind: shop_\n"));
    tn_close();
    CHECK_EQ(strange, 0);
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    tl_main();
    GT_RUN(test_notes);
    tk_end();
    return GT_END();
}
