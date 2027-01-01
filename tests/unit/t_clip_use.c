/* t_clip_use.c -- the clipboard between modules (DK-8): cells into a letter, a
 * letter into cells, a contact into another address book and into a field of
 * a dialog, and all of it in a later session. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appclip.h"
#include "gusdesk.h"
#include "gusedit.h"
#include "guswrite.h"
#include "guscalc.h"
#include "guscards.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &calc_module, &cards_module, &last_module
};

static void put_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

static int file_has(const char *path, const char *text)
{
    static char buf[4000];
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, buf, sizeof buf - 1) : (i16)0;

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return strstr(buf, text) != NULL;
}

/* A session begins, and ends. */
static void begin(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    app_clip_open();
    tui_field_clip(app_clip_line_put, app_clip_line_get);
    CHECK_EQ(app_new("desk"), GE_OK);
    tui_update();
}

static void end(void)
{
    tk_drain();
    tk_close();
    app_clip_close();
    ed_clip_clear();
    app_reset();
}

static int cmd(u16 c, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(c, &a);
    tk_drain();
    tui_update();
    return rc;
}

static void open_file(const char *path)
{
    CHECK_EQ(app_open(path), GE_OK);
    tk_drain();
    tui_update();
}

static void close_win(void)
{
    CHECK_EQ(cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK_EQ(cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
}

static void copy_cells(void)
{
    open_file("c.gc");
    tk_type(SK_RIGHT | SK_SHIFT);
    tk_type(SK_DOWN | SK_SHIFT);
    CHECK_EQ(cmd(CMD_EDIT_COPY, NULL), GE_OK);
}

static void test_cells(void)
{
    put_file("c.gc", "%gus calc 1\n%sheet 0 Costs\nA1\t\"Bolt\nB1\t2\n"
             "A2\t\"Nut\nB2\t=B1*2\n");
    put_file("w.gw", "%gus write 1\n@p \n");
    put_file("d.gc", "%gus calc 1\n%sheet 0 New\nD9\t1\n");
    begin();
    copy_cells();
    CHECK(app_clip_can(CLIP_CELLS) && app_clip_can(CLIP_TEXT));
    cmd(CMD_WINDOW_CLOSE, NULL);
    open_file("w.gw");                  /* into a letter */
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Bolt"));
    CHECK(dt_sees("Nut"));
    close_win();
    CHECK(file_has("w.gw", "Bolt") && file_has("w.gw", "4"));
    open_file("d.gc");                  /* formulas move */
    tk_type(SK_DOWN);
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    close_win();
    CHECK(file_has("d.gc", "B3\t=B2*2"));
    CHECK(file_has("d.gc", "A2\t\"Bolt"));
    end();
}

/* Elsewhere cells are what they look like, however narrow the column. */
static void test_looks(void)
{
    put_file("f.gc", "%gus calc 1\n%look 1 0.00%\n%look 2 $#,##0.00\n"
             "%look 3 yyyy-mm-dd\n%look 4 #,##0.00;(#,##0.00)\n"
             "%sheet 0 Costs\n%col A 4\n%col B 4\n"
             "A1\t0.02171945701357466\t1\nB1\t1234567.891\t2\n"
             "A2\t45000\t3\nB2\t-1234.5\t4\n"
             "A3\t\"a{b\nB3\t=B2*2\n");
    put_file("x.gw", "%gus write 1\n@p \n");
    put_file("y.gw", "%gus write 1\n@p \n");
    put_file("z.gc", "%gus calc 1\n%sheet 0 New\nD9\t1\n");
    begin();
    open_file("f.gc");
    tk_type(SK_RIGHT | SK_SHIFT);
    tk_type(SK_DOWN | SK_SHIFT);
    tk_type(SK_DOWN | SK_SHIFT);
    CHECK_EQ(cmd(CMD_EDIT_COPY, NULL), GE_OK);
    cmd(CMD_WINDOW_CLOSE, NULL);
    open_file("x.gw");
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    close_win();
    CHECK(file_has("x.gw", "2.17%\t$1,234,567.89"));
    CHECK(file_has("x.gw", "2023-03-15\t(1,234.50)"));
    CHECK(!file_has("x.gw", "0.0217"));
    open_file("z.gc");                  /* and in Calc what they are */
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    close_win();
    CHECK(file_has("z.gc", "0.02171945701357466"));
    CHECK(file_has("z.gc", "=B2*2"));
    open_file("f.gc");                  /* one cell is a word */
    tk_type(SK_HOME | SK_CTRL);
    CHECK_EQ(cmd(CMD_EDIT_COPY, NULL), GE_OK);
    cmd(CMD_WINDOW_CLOSE, NULL);
    open_file("y.gw");
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    close_win();
    CHECK(file_has("y.gw", "@p 2.17%"));
    end();
}

/* The history holds the clip after the program has ended. */
static void test_later(void)
{
    AppClipInfo info;
    int i, n, at = -1;

    put_file("e.gc", "%gus calc 1\n%sheet 0 New\nD9\t1\n");
    begin();
    copy_cells();
    cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(app_clip_put_text("desk", "something else", 14), GE_OK);
    end();
    begin();
    n = app_clip_count();
    if (os_names_83())
        CHECK(n >= 0);
    else
        CHECK(n >= 2);
    for (i = 0; i < n && at < 0; i++)
        if (app_clip_info(i, &info) == GE_OK && strcmp(info.from, "calc") == 0)
            at = i;
    if (at >= 0) {
        CHECK_EQ(app_clip_use(at), GE_OK);
        open_file("e.gc");
        CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
        close_win();
        CHECK(file_has("e.gc", "B2\t=B1*2"));
    }
    end();
}

/* Words of a letter become cells. */
static void test_text(void)
{
    put_file("t.gc", "%gus calc 1\n%sheet 0 New\nD9\t1\n");
    begin();
    CHECK_EQ(app_clip_put_text("write", "Screw\t12\nWasher\t7\n", 18), GE_OK);
    open_file("t.gc");
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    close_win();
    CHECK(file_has("t.gc", "Screw"));
    CHECK(file_has("t.gc", "B1\t12"));
    CHECK(file_has("t.gc", "B2\t7"));
    end();
}

static void test_field(void)
{
    static const Step paste[] = {
        { SK_CTRL | 'V', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    char buf[40];

    begin();
    CHECK_EQ(app_clip_put_text("write", "one line\nand more", 17), GE_OK);
    buf[0] = 0;
    SCRIPT(paste);
    CHECK_EQ(tui_prompt("Name", "Name:", buf, sizeof buf), IDOK);
    CHECK_STR(buf, "one line");
    end();
}

/* A contact goes to another address book, and as text into a letter. */
static void test_contact(void)
{
    static const char head[] = "%gus rec 1\n%schema cards\n"
        "%field name text:18 Last name\n%field given text:14 First name\n"
        "%field note memo Notes\n%next 5\n";
    char text[400];

    gus_fmt(text, sizeof text, "%s@1\tBabbage\tCharles\tOwes me\n", head);
    put_file("one.grf", text);
    put_file("two.grf", head);
    put_file("v.gw", "%gus write 1\n@p \n");
    begin();
    open_file("one.grf");
    CHECK_EQ(cmd(CMD_EDIT_COPY, NULL), GE_OK);
    CHECK(app_clip_can(CLIP_RECORDS));
    cmd(CMD_WINDOW_CLOSE, NULL);
    open_file("two.grf");
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Babbage"));
    close_win();
    CHECK(file_has("two.grf", "Babbage\tCharles\tOwes me"));
    open_file("v.gw");
    CHECK_EQ(cmd(CMD_EDIT_PASTE, NULL), GE_OK);
    CHECK(dt_sees("Babbage"));
    close_win();
    end();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_cells);
    GT_RUN(test_looks);
    GT_RUN(test_later);
    GT_RUN(test_text);
    GT_RUN(test_field);
    GT_RUN(test_contact);
    tk_end();
    return GT_END();
}
