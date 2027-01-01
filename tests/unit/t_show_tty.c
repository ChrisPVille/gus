/* t_show_tty.c -- Show on a VT100: stored screens of the views and of the
 * presentation, presenting, and bytes on the line. */
#include "gus.h"
#ifdef GUS_UNIX
#include <sys/types.h>
#include <utime.h>
#endif
#include "gtest.h"
#include "t_show.h"

static const Step no[] = { { 0, "n", 0 } };

static void open_deck(void)
{
    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("pumps.gs", st_deck);
}

static void leave(void)
{
    if (doc_modified(wt_win()->d->doc))
        ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* Types a key as the terminal sends it. */
static void press(const char *bytes)
{
    Step one[1];

    memset(one, 0, sizeof one);
    one[0].bytes = bytes;
    RUN(one);
    wt_drain();
    st_rest();
}

static void gold_layout(void)
{
    dt_gold("show_layout_vt100");
}

static void gold_setup(void)
{
    dt_gold("show_setup_vt100");
}

static void gold_print(void)
{
    dt_gold("show_print_vt100");
}

static void gold_export(void)
{
    /* The real place depends on where the test runs. */
    tui_dlg_set_text((TuiDlg *)tui_win_data(tui_win_active()), ID_FILE_DIR,
                     "In /home/smith");
    dt_gold("show_export_vt100");
}

static void test_screens(void)
{
    static const Step layout[] = { { 0, 0, gold_layout }, { 0, "\033", 0 } };
    static const Step setup[] = { { 0, 0, gold_setup }, { 0, "\033", 0 } };
    static const Step print[] = { { 0, 0, gold_print }, { 0, "\033", 0 } };
    static const Step xport[] = { { 0, 0, gold_export }, { 0, "\033", 0 } };

    open_deck();
    wt_cmd(CMD_EDIT_DOWN, NULL);
    dt_gold("show_outline_vt100");
    ASKING(layout, tui_cmd(CMD_SHOW_LAYOUT, NULL));
    ASKING(setup, tui_cmd(CMD_SHOW_SETUP, NULL));
    ASKING(print, tui_cmd(CMD_FILE_PRINT, NULL));
    ASKING(xport, tui_cmd(CMD_FILE_EXPORT, NULL));
    wt_cmd_num(CMD_EDIT_GOTO, 2);
    press("\033|");
    dt_gold("show_slide_vt100");
    press("\033%");
    dt_gold("show_list_vt100");
    leave();

    st_open_mem();
    st_open("pumps.gs", st_deck);
    CHECK_EQ(wt_cmd(CMD_SHOW_PRESENT, NULL), GE_OK);
    wt_cmd_num(CMD_SHOW_GOTO, 3);
    st_rest();
    dt_gold("show_colour");
    wt_cmd(CMD_SHOW_END, NULL);
    leave();
}

/* ---- presenting ---- */

static void tick(void)
{
    TuiEvent ev;
    TuiWin *w = tui_win_active();

    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_TICK;
    (void)tui_win_class(w)->event(w, &ev);
    tui_update();
}

/* A slide with PgDn and PgUp: all of it. */
static void test_whole(void)
{
    open_deck();
    st_at("pumps");
    press("\0335");
    press("+");
    CHECK(!tk_shows(23, " next slide "));
    CHECK(dt_sees("2/6") && dt_sees("The north") && dt_sees("Costs"));
    press("\177");                      /* and steps back from there */
    CHECK(dt_sees("The north") && !dt_sees("Costs"));
    press("+");
    CHECK(dt_sees("3/6") && dt_sees("cheap") && dt_sees("loud"));
    press("-");
    CHECK(dt_sees("2/6") && dt_sees("Costs"));
    press(" ");                         /* nothing is left: the next, its title */
    CHECK(dt_sees("3/6") && !dt_sees("cheap"));
    press("q");
    leave();
}

static void test_present(void)
{
    u32 from;

    open_deck();
    st_at("pumps");
    press("\0335");
    CHECK(sh_presenting());
    /* Its keys, for two seconds. */
    CHECK(tk_shows(23, " next slide ") && tk_shows(23, "Space next "));
    dt_gold("show_keys_vt100");
    tick();
    CHECK(tk_shows(23, " next slide "));
    from = os_ticks();
    while (os_ticks() - from < 2100)
        ;
    (void)tui_step(0);          /* the clock goes on */
    tick();
    CHECK(!tk_shows(23, " next slide "));
    dt_gold("show_title_vt100");
    /* The title of slide 2 by itself, then a step at a time. */
    press(" ");
    CHECK(dt_sees("2/6") && !dt_sees("Revenue"));
    press(" ");
    CHECK(dt_sees("Revenue") && !dt_sees("The north"));
    /* An item comes with those below it. */
    press(" ");
    CHECK(dt_sees("The north") && dt_sees("valves") && !dt_sees("Costs"));
    press(" ");
    dt_gold("show_steps_vt100");
    press("\177");
    CHECK(dt_sees("valves") && !dt_sees("Costs"));
    press("n");
    press("n");
    CHECK(dt_sees("3/6") && !dt_sees("cheap"));
    /* Back: the slide before is complete. */
    press("p");
    CHECK(dt_sees("2/6") && dt_sees("Costs"));
    /* To a slide by its number, of which a digit was wrong. */
    press("4");
    CHECK(tk_shows(23, "4_"));
    press("0");
    press("\177");
    press("\r");
    CHECK(dt_sees("4/6") && !tk_shows(23, "4_"));
    press("9");
    press("\r");
    CHECK(dt_sees("4/6"));
    press("b");
    CHECK(!dt_sees("4/6") && !dt_sees("Pumps"));
    press(" ");
    CHECK(dt_sees("4/6"));
    press("<");
    CHECK(dt_sees("The year"));
    press(">");
    press("+");
    CHECK(dt_sees("End of the presentation"));
    press("p");
    CHECK(dt_sees("6/6"));
    press("+");
    press(" ");
    CHECK(!sh_presenting());
    CHECK_EQ(sh_current(st_win()), 5);
    CHECK(vterm_matches_screen(&tt_vt));
    CHECK_EQ(wt_cmd(CMD_SHOW_HERE, NULL), GE_OK);
    CHECK(dt_sees("6/6"));
    press("q");
    CHECK(!sh_presenting());
    leave();
}

/* Both columns begin in the same row, though the steps go on through both. */
static void test_columns(void)
{
    open_deck();
    wt_cmd_num(CMD_EDIT_GOTO, 3);
    press("\033|");
    CHECK(dt_find("cheap") > 0);
    CHECK_EQ(dt_find("loud"), dt_find("cheap"));
    CHECK_EQ(dt_find("quick"), dt_find("cheap") + 2);
    leave();
}

/* All at once if the deck says so; a slide that is too long goes on. */
static void test_reveal(void)
{
    char text[700];
    u16 n;
    int i;

    n = gus_fmt(text, sizeof text,
                "%%gus show 1\n%%reveal all\n@slide A\n@li a1\n@li a2\n"
                "@slide B\n");
    for (i = 1; i <= 30; i++)
        n = (u16)(n + gus_fmt(text + n, (u16)(sizeof text - n),
                              "@li item %d\n", i));
    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("long.gs", text);
    press("\0335");
    CHECK(dt_sees("a1") && dt_sees("a2"));
    press(" ");
    for (i = 0; i < 29; i++)
        press(" ");
    CHECK(dt_sees("item 30") && dt_sees("item 20") && !dt_sees("item 1 "));
    press("p");
    CHECK(!dt_sees("item 30") && dt_sees("item 29"));
    press("q");
    leave();
}

/* ---- idle work ---- */

/* The first rows of a slide are there at once; keys need not wait for the
 * others. */
static void test_pieces(void)
{
    char text[900];
    u16 n;
    int i;

    n = gus_fmt(text, sizeof text, "%%gus show 1\n%%theme plain\n"
                "%%reveal all\n");
    for (i = 1; i <= 34; i++)
        n = (u16)(n + gus_fmt(text + n, (u16)(sizeof text - n),
                              i % 17 == 1 ? "@slide S%d\n" : "@li item %d.\n",
                              i));
    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("two.gs", text);
    CHECK_EQ(tui_cmd(CMD_SHOW_PRESENT, NULL), GE_OK);
    tui_update();
    CHECK(dt_sees("item 2."));
    /* A slide only half shown, and the next one over it. */
    CHECK_EQ(tui_win_class(tui_win_active())->idle(tui_win_active()), 1);
    tui_update();
    CHECK_EQ(tui_cmd(CMD_SHOW_NEXTSLIDE, NULL), GE_OK);
    tui_update();
    CHECK(dt_sees("item 19."));
    st_rest();
    CHECK(dt_sees("item 34.") && !dt_sees("item 17.") && dt_sees("2/2"));
    CHECK(vterm_matches_screen(&tt_vt));
    press("q");
    /* Beside the list: what was there stays until all of the next is. */
    CHECK_EQ(wt_cmd(CMD_SHOW_LIST, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UP, NULL), GE_OK);
    CHECK(dt_sees("item 2.") && !dt_sees("item 19."));
    CHECK_EQ(tui_cmd(CMD_EDIT_DOWN, NULL), GE_OK);
    for (i = 0; i < 5; i++) {
        CHECK_EQ(tui_win_class(wt_win()->win)->idle(wt_win()->win), 1);
        tui_update();
        CHECK(dt_sees("item 2.") && !dt_sees("item 19."));
    }
    st_rest();
    CHECK(!dt_sees("item 2.") && dt_sees("item 19."));
    CHECK(vterm_matches_screen(&tt_vt));
    leave();
}

/* The list moves a row at a time, and with it what stands beside it. */
static void test_list_scroll(void)
{
    static char text[2400];
    u16 n = gus_fmt(text, sizeof text, "%%gus show 1\n");
    int i;

    for (i = 1; i <= 40; i++)
        n = (u16)(n + gus_fmt(text + n, (u16)(sizeof text - n),
                              "@slide Title %d.\n@li text %d.\n", i, i));
    wt_open_tty();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
    st_open("many.gs", text);
    CHECK_EQ(wt_cmd(CMD_SHOW_LIST, NULL), GE_OK);
    CHECK_EQ(wt_cmd_num(CMD_EDIT_GOTO, 20), GE_OK);
    dt_start();
    CHECK_EQ(tui_cmd(CMD_EDIT_DOWN, NULL), GE_OK);
    tui_update();
    CHECK(dt_sees("Title 21."));
    dt_bytes("a row in the list", 200);
    for (i = 21; i < 30; i++) {
        CHECK_EQ(tui_cmd(CMD_EDIT_DOWN, NULL), GE_OK);
        tui_update();
        if (i % 3 == 0)
            st_rest();
    }
    wt_pause();
    CHECK(dt_sees("Title 30.") && dt_sees("text 30.") && !dt_sees("text 29."));
    dt_gold("show_list_down_vt100");
    for (i = 30; i > 4; i--) {
        CHECK_EQ(tui_cmd(CMD_EDIT_UP, NULL), GE_OK);
        tui_update();
        if (i % 5 == 0)
            st_rest();
    }
    wt_pause();
    CHECK(dt_sees("Title 4.") && dt_sees("text 4.") && !dt_sees("text 5."));
    dt_gold("show_list_up_vt100");
    CHECK(vterm_matches_screen(&tt_vt));
    leave();
}

/* ---- the second terminal ---- */

static void test_follow(void)
{
#ifdef GUS_UNIX
    TuiEvent tick;
    TuiWin *view;
    struct utimbuf was;
    char path[GUS_PATH_MAX];

    open_deck();
    CHECK_EQ(wt_cmd(CMD_SHOW_FOLLOW, NULL), GE_OK);
    view = tui_win_active();
    CHECK(dt_sees("No presentation is running"));
    tui_win_activate(wr_wins->win);
    press("\0335");
    press("2");
    press("\r");
    press(" ");
    memset(&tick, 0, sizeof tick);
    tick.type = TUI_EV_TICK;
    tui_win_class(view)->event(view, &tick);
    /* Not wt_cmd(): in its idle time the view may get a tick of the clock and
     * find out that all is over. */
    CHECK_EQ(tui_cmd(CMD_SHOW_END, NULL), GE_OK);
    tui_win_activate(view);
    tui_update();
    CHECK(dt_sees("Slide 2 of 6"));
    CHECK(dt_sees("step 1 of 3"));
    CHECK(dt_sees("Sales are up"));
    CHECK(dt_sees("Next: For and against"));
    CHECK(dt_sees("Mention the customer."));
    CHECK(dt_sees("0:00:0"));
    tui_win_class(view)->event(view, &tick);
    tui_update();
    CHECK(dt_sees("No presentation is running"));
    CHECK_EQ(os_dir_config(path, sizeof path), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, path, "presenting"), GE_OK);
    CHECK(!wt_exists(path));
    /* What an older GUS left, or a crash. */
    wt_write(path, "");
    was.modtime = was.actime = (time_t)os_time() - 30;
    CHECK_EQ(utime(path, &was), 0);
    tui_win_class(view)->event(view, &tick);
    CHECK(wt_exists(path));             /* it may be about to be written */
    was.modtime -= 60;
    CHECK_EQ(utime(path, &was), 0);
    tui_win_class(view)->event(view, &tick);
    CHECK(!wt_exists(path));
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    leave();
#endif
}

/* ---- bytes ---- */

static void test_bytes(void)
{
    static const Step key[] = { { 0, "w", 0 } };
    WrWin *w;
    int i;

    open_deck();
    w = wt_win();
    st_at("quick");
    ed_goto(w->v, ed_pos(w->v) + 5);
    wt_pause();
    dt_start();
    for (i = 0; i < 10; i++) {
        RUN(key);
        CHECK(tt_vt.bytes - dt_mark <= 40);
        dt_mark = tt_vt.bytes;
    }
    wt_pause();
    dt_start();
    press("\r");
    dt_bytes("Enter in the outline", 160);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    ed_goto(w->v, 0);
    wt_pause();
    dt_start();
    press("\033|");
    dt_bytes("from the outline to the slide", 1500);
    press("\033[B");
    dt_bytes("the next slide in the slide view", 1500);
    press("\033|");
    wt_pause();
    dt_start();
    press("\0335");
    dt_bytes("presenting begins", 2000);
    press(" ");
    dt_bytes("the next slide, its title", 1200);
    press(" ");
    dt_bytes("a step", 60);
    press("+");
    dt_bytes("the next slide", 1200);
    press("+");
    press("+");
    press("+");
    dt_start();
    press("b");
    dt_bytes("a blank screen", 600);
    press("q");
    leave();
}

int main(int argc, char **argv)
{
    st_main(argc, argv);
    GT_RUN(test_screens);
    GT_RUN(test_present);
    GT_RUN(test_whole);
    GT_RUN(test_columns);
    GT_RUN(test_reveal);
    GT_RUN(test_pieces);
    GT_RUN(test_list_scroll);
    GT_RUN(test_follow);
    GT_RUN(test_bytes);
    tk_end();
    return GT_END();
}
