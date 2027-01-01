/* t_lin_show.c -- Show in linear mode (TK-15): slides as outlines, charts as
 * numbers, presenting step by step; and charts in a document of Write. */
#include "gus.h"
#include "gtest.h"
extern const struct GusModule calc_module;
#define WT_MODULES &write_module, &show_module, &calc_module
#include "t_show.h"
#include "t_lin.h"

#ifdef GUS_DOS                  /* DOS has no keys of a VT100 to prefer */
#define NEXT_KEY "PgDn"
#else
#define NEXT_KEY "+"
#endif

static void start(const char *path, const char *text)
{
    tl_begin();
    app_apply_look();
    CHECK_EQ(app_module_use(&write_module), GE_OK);
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open(path, text);
}

static void stop(void)
{
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    wt_close();
    CHECK_EQ(strange, 0);
}

static void go(u16 no)
{
    sh_go(st_win(), no);
}

static void test_slides(void)
{
    static char deck[1500];

    gus_strlcpy(deck, st_deck, sizeof deck);
    gus_strlcat(deck, "@slide-chart Numbers\n"
                "@object chart kind=bar title=\"Two years\" labels=\"May;Jun\" "
                "names=\"Pumps;Valves\" v1=120;135 v2=80;95\n", sizeof deck);
    start("lin.gs", deck);
    SAID("Window: lin.gs - Pumps\n# Pumps for all<<<<<<<<<<<<<");
    (void)wt_cmd(CMD_APP_WHERE, NULL);
    CHECK(tl_heard("\nSlide 1 of 7: Pumps for all\n"));
    tl_none();
    sh_view(st_win(), SV_SLIDE);
    SAID("\nPumps for all\nThe year\nSlide 1 of 7");
    tl_key(SK_PGDN);
    SAID("\nSales are up\n- Revenue grew by 12 per cent\n"
         "- The north sold more:\n- pumps, level 2\n"
         "- valves, of all sizes and for every purpose there is, level 2\n"
         "1. Costs stayed flat\nSlide 2 of 7");
    go(3);
    SAID("\nFigures\nRegion; Pumps; Valves\nNorth; 120; 3400\n"
         "South; 95; 2100\nSlide 4 of 7");
    go(6);
    SAID("\nNumbers\nBar chart: Two years\nMay: Pumps 120, Valves 80\n"
         "Jun: Pumps 135, Valves 95\nSlide 7 of 7");
    sh_view(st_win(), SV_LIST);
    SAID("\nSlide 7 of 7: Numbers");
    tl_key(SK_UP);
    SAID("\nSlide 6 of 7: Code");
    (void)wt_cmd(CMD_APP_READ, NULL);
    CHECK(tl_heard("Slide 1 of 7: Pumps for all\nSlide 2 of 7: Sales are up\n"));
    CHECK(tl_heard("Code\nint main(void)\nSlide 6 of 7: Code"));
    /* Presenting: what appears is told, the title only once. */
    go(0);
    tl_none();
    CHECK_EQ(tui_cmd(CMD_SHOW_PRESENT, NULL), GE_OK);
    SAID("\nSpace next  " NEXT_KEY " next slide  q end\nPumps for all\nThe year\n"
         "Slide 1 of 7");
    tl_key(' ');
    SAID("\nSales are up\nSlide 2 of 7, step 0 of 3");
    tl_key(' ');
    SAID("\n- Revenue grew by 12 per cent\nSlide 2 of 7, step 1 of 3");
    tl_key(' ');
    SAID("\n- The north sold more:\n- pumps, level 2\n"
         "- valves, of all sizes and for every purpose there is, level 2\n"
         "Slide 2 of 7, step 2 of 3");
    tl_key('7');
    SAID("\n7");
    tl_key(SK_ENTER);
    SAID("\nNumbers\nSlide 7 of 7, step 0 of 1");
    tl_key(SK_ESC);
    SAID("\nWindow: lin.gs - Pumps\nSlide 7 of 7: Numbers");
    stop();
}

#ifdef GUS_FULL
#define SALES "Line chart: Sales\nMay: Pumps 120, Valves 80\n" \
    "Jun: Pumps 135, Valves 95"

static void test_document(void)
{
    start("lin.gw", "%gus write 1\n@p Before\n"
          "@object chart kind=line title=Sales labels=\"May;Jun\" "
          "names=\"Pumps;Valves\" v1=120;135 v2=80;95\n@p After\n");
    SAID("Window: lin.gw\nBefore<<<<<<");
    tl_key(SK_DOWN);
    SAID("\n" SALES);
    tl_key(SK_DOWN);
    SAID("\nAfter<<<<<");
    (void)wt_cmd(CMD_APP_READ, NULL);
    CHECK(tl_heard("\nBefore\n" SALES "\n[Chart: Sales]\nAfter\n"));
    stop();
}
#endif

int main(int argc, char **argv)
{
    st_main(argc, argv);
    tl_main();
    GT_RUN(test_slides);
#ifdef GUS_FULL
    GT_RUN(test_document);
#endif
    tk_end();
    return GT_END();
}
