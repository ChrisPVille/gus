/* t_acc.c -- the accessories (TK-14): calculator, characters, clipboard history
 * and dates, over a window and over a dialog. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "gusdate.h"
#include "gusapp.h"
#include "appacc.h"
#include "appclip.h"

static const GusModule calc = {
    "calc", "Calc", NULL, NULL, NULL, NULL, NULL
};
static const GusModule none = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &calc, &none };

static void start(void)
{
    CHECK(tk_open_mem(80, 25));
    tui_day_fixed = gus_days_from_civil(2026, 2, 13);
    app_acc_init();
    tk_pane(0, 0, 1, 60, 20, TW_DOC);
}

static void stop(void)
{
    tk_close();
    app_acc_forget();
    app_clip_forget();
    tui_day_fixed = GUS_DAY_NONE;
}

/* What was typed into the window. */
static const char *typed(void)
{
    panes[0].line[panes[0].len] = 0;
    return panes[0].line;
}

/* ---- values ---- */

static void test_values(void)
{
    static const struct {
        const char *src, *want;
    } t[] = {
        { "12*(3+4)", "84" }, { "=1/8", "0.125" }, { "  2^10 ", "1024" },
        { "1/0", "#DIV/0!" }, { "SQRT(2)^2", "2" }, { "10%", "0.1" },
        { "\"a\"&\"b\"", "ab" }, { "FOO+1", "#NAME?" }, { "A1+1", "1" },
        { "SUM(1,2,3)", "6" }
    };
    char buf[40];
    u16 i, at;

    for (i = 0; i < GUS_COUNT(t); i++) {
        CHECK_EQ(app_acc_value(t[i].src, buf, sizeof buf, &at), GE_OK);
        CHECK_STR(buf, t[i].want);
    }
    CHECK_EQ(app_acc_value("2+*3", buf, sizeof buf, &at), GE_FORMAT);
    CHECK_EQ(at, 2);
    CHECK_EQ(app_acc_value("(1", buf, sizeof buf, &at), GE_FORMAT);
}

/* ---- the calculator ---- */

static void first_result(void)
{
    CHECK(dt_sees("12*(3+4), ANS*1.19 "));      /* the hint, all of it */
    CHECK(dt_sees("12*(3+4) = 84"));
}

static void second_result(void)
{
    CHECK(dt_sees("*2 = 168"));
    CHECK(dt_sees("ANS+1 = 169"));
}

static void mistake(void)
{
    CHECK(dt_sees("look near character 3"));
}

static void test_calculator(void)
{
    static const Step s[] = {
        { SK_ALT | (SK_F1 + 6), NULL, NULL },
        { '1', NULL, NULL }, { '2', NULL, NULL }, { '*', NULL, NULL },
        { '(', NULL, NULL }, { '3', NULL, NULL }, { '+', NULL, NULL },
        { '4', NULL, NULL }, { ')', NULL, NULL }, { SK_ENTER, NULL, NULL },
        { 0, NULL, first_result }, { '*', NULL, NULL }, { '2', NULL, NULL },
        { SK_ENTER, NULL, NULL }, { 'A', NULL, NULL }, { 'N', NULL, NULL },
        { 'S', NULL, NULL }, { '+', NULL, NULL }, { '1', NULL, NULL },
        { SK_ENTER, NULL, NULL }, { 0, NULL, second_result },
        { '2', NULL, NULL }, { '+', NULL, NULL }, { '*', NULL, NULL },
        { SK_ENTER, NULL, NULL }, { 0, NULL, mistake },
        { SK_BKSP, NULL, NULL }, { '1', NULL, NULL },
        { SK_ALT | 'i', NULL, NULL }
    };
    static const Step again[] = {
        { SK_ALT | (SK_F1 + 6), NULL, NULL }, { 0, NULL, first_result },
        { SK_ALT | 'i', NULL, NULL }
    };

    start();
    RUN(s);
    CHECK_STR(typed(), "3");
    /* It remembers, and the last result is at hand. */
    RUN(again);
    CHECK_STR(typed(), "33");
    stop();
}

/* ---- characters ---- */

static void e_acute(void)
{
    CHECK(dt_sees("233 (hexadecimal E9), {e'} e acute"));
}

static void test_characters(void)
{
    static const Step s[] = {
        { SK_ALT | (SK_F1 + 7), NULL, NULL },
        { SK_CTRL | SK_PGDN, NULL, NULL },
        { SK_DOWN, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { SK_DOWN, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { SK_DOWN, NULL, NULL }, { SK_DOWN, NULL, NULL },
        { SK_HOME, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { SK_RIGHT, NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { 0, NULL, e_acute },
        { SK_ENTER, NULL, NULL }
    };
    static const Step again[] = {
        { SK_ALT | (SK_F1 + 7), NULL, NULL }, { 0, NULL, e_acute },
        { SK_ENTER, NULL, NULL }
    };

    start();
    RUN(s);
    CHECK_STR(typed(), "\351");
    RUN(again);
    CHECK_STR(typed(), "\351\351");
    stop();
}

static void euro(void)
{
    CHECK(dt_sees("128 (hexadecimal 80), {e=} euro"));
    CHECK(dt_sees("Ctrl+PgUp: the other page.  Ctrl+], then two signs"));
}

static void no_code(void)
{
    CHECK(!dt_sees("hexadecimal"));
}

/* The 27 between 128 and 159 are in the table, and a code that means nothing is
 * neither named nor typed. */
static void test_more_characters(void)
{
    static const Step s[] = {
        { SK_ALT | (SK_F1 + 7), NULL, NULL },
        /* From e acute, where the last test left it. */
        { SK_UP, NULL, NULL }, { SK_UP, NULL, NULL }, { SK_UP, NULL, NULL },
        { SK_UP, NULL, NULL }, { SK_UP, NULL, NULL }, { SK_UP, NULL, NULL },
        { SK_HOME, NULL, NULL }, { 0, NULL, euro },
        { SK_RIGHT, NULL, NULL }, { 0, NULL, no_code },
        { SK_ENTER, NULL, NULL }
    };
    static const Step again[] = {
        { SK_ALT | (SK_F1 + 7), NULL, NULL }, { SK_LEFT, NULL, NULL },
        { 0, NULL, euro }, { SK_ENTER, NULL, NULL }
    };

    start();
    RUN(s);
    CHECK_STR(typed(), "");
    RUN(again);
    CHECK_STR(typed(), "\200");
    stop();
}

static void asks(void)
{
    CHECK(tk_shows(24, "Compose: two signs"));
}

static void asks_more(void)
{
    CHECK(tk_shows(24, "Compose: ~ and ..."));
}

static void no_pair(void)
{
    CHECK_STR(tui_stat_msg, "No character is made of q and x");
}

static void in_field(void)
{
    CHECK(dt_sees("1\366"));
}

/* Two signs make a character, in either order, in a text and in a dialog. */
static void test_compose(void)
{
#define COMPOSE { SK_CTRL | ']', NULL, NULL }
    static const Step s[] = {
        COMPOSE, { 0, NULL, asks }, { 'e', NULL, NULL }, { '\'', NULL, NULL },
        COMPOSE, { '~', NULL, NULL }, { 0, NULL, asks_more }, { 'n', NULL, NULL },
        COMPOSE, { 'x', NULL, NULL }, { SK_BKSP, NULL, NULL },
        { '1', NULL, NULL }, { '2', NULL, NULL },
        COMPOSE, { 'q', NULL, NULL }, { 'x', NULL, NULL }, { 0, NULL, no_pair },
        COMPOSE, { SK_ESC, NULL, NULL },
        /* The same from the menu, for who cannot type Ctrl+]. */
        { SK_CTRL | '_', NULL, NULL }, { 'm', NULL, NULL },
        { 's', NULL, NULL }, { 's', NULL, NULL }
    };
    static const Step dialog[] = {
        { SK_ALT | (SK_F1 + 6), NULL, NULL }, { '1', NULL, NULL }, COMPOSE,
        { 'o', NULL, NULL }, { '"', NULL, NULL }, { 0, NULL, in_field },
        { SK_ESC, NULL, NULL }
    };

    start();
    RUN(s);
    CHECK_STR(typed(), "\351\361\275\337");
    RUN(dialog);
    CHECK_STR(typed(), "\351\361\275\337");
    stop();
}

/* ---- the clipboard ---- */

static void two_clips(void)
{
    CHECK(dt_sees("write   second"));
    CHECK(dt_sees("calc    first"));
}

static void test_clipboard(void)
{
    static const Step s[] = {
        { SK_ALT | (SK_F1 + 8), NULL, NULL }, { 0, NULL, two_clips },
        { SK_DOWN, NULL, NULL }, { SK_ENTER, NULL, NULL }
    };
    static const Step forget[] = {
        { SK_ALT | (SK_F1 + 8), NULL, NULL }, { SK_ALT | 'f', NULL, NULL },
        { SK_ALT | 'f', NULL, NULL }
    };
    static const Step empty[] = {
        { SK_ALT | (SK_F1 + 8), NULL, NULL }, { SK_ENTER, NULL, NULL }
    };
    AppClipInfo info;

    start();
    CHECK_EQ(app_clip_put_text("calc", "first", 5), GE_OK);
    CHECK_EQ(app_clip_put_text("write", "second", 6), GE_OK);
    RUN(s);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_PASTE);
    CHECK_EQ(app_clip_info(0, &info), GE_OK);
    CHECK_STR(info.first, "first");
    RUN(forget);
    CHECK_EQ(app_clip_count(), 0);
    RUN(empty);
    stop();
}

/* ---- the menu, a date, and a dialog below ---- */

static void test_menu(void)
{
    static const Step s[] = {
        { SK_CTRL | '_', NULL, NULL }, { 'd', NULL, NULL },
        { SK_RIGHT, NULL, NULL }, { SK_ENTER, NULL, NULL }
    };

    start();
    RUN(s);
    CHECK_STR(typed(), "2026-02-14");
    stop();
}

/* From a field: the result goes into it. No accessory opens over another. */
static void test_dialog(void)
{
    static const Step s[] = {
        { 'x', NULL, NULL }, { SK_ALT | (SK_F1 + 6), NULL, NULL },
        { SK_ALT | (SK_F1 + 7), NULL, NULL },
        { '6', NULL, NULL }, { '*', NULL, NULL }, { '7', NULL, NULL },
        { SK_ALT | 'i', NULL, NULL },
        { SK_ALT | (SK_F1 + 8), NULL, NULL }, { SK_ENTER, NULL, NULL },
        { SK_ENTER, NULL, NULL }
    };
    char buf[30] = "";

    start();
    CHECK_EQ(app_clip_put_text("calc", "clip\nmore", 9), GE_OK);
    SCRIPT(s);
    CHECK_EQ(tui_prompt("Name", "Name:", buf, sizeof buf), IDOK);
    CHECK_STR(buf, "x42clip");
    stop();
}

/* Every shipped key map has free keys for them: nothing else has these. */
static void test_keys(void)
{
    static const struct {
        u16 key, cmd;
    } t[] = {
        { SK_CTRL | '_', CMD_ACC_MENU }, { SK_ALT | (SK_F1 + 5), CMD_ACC_DATE },
        { SK_ALT | (SK_F1 + 6), CMD_ACC_CALCULATOR },
        { SK_ALT | (SK_F1 + 7), CMD_ACC_CHARACTERS },
        { SK_ALT | (SK_F1 + 8), CMD_ACC_CLIPBOARD },
        { SK_SHIFT | SK_F10, CMD_APP_CONTEXT },
        { SK_CTRL | '^', CMD_APP_WHERE }
    };
    TuiKeyLine b;
    u16 i, k, m;
    int seen = 0;

    start();
    for (m = 0; *tui_keymap_name(m); m++)
        for (k = 0; tui_keymap_entry(m, k, &b); k++)
            for (i = 0; i < GUS_COUNT(t); i++)
                if (b.key == t[i].key && b.first == 0) {
                    CHECK_EQ(b.cmd, t[i].cmd);
                    seen++;
                }
    CHECK(seen >= (int)GUS_COUNT(t));
    stop();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_values);
    GT_RUN(test_calculator);
    GT_RUN(test_characters);
    GT_RUN(test_more_characters);
    GT_RUN(test_compose);
    GT_RUN(test_clipboard);
    GT_RUN(test_menu);
    GT_RUN(test_dialog);
    GT_RUN(test_keys);
    tk_end();
    return GT_END();
}
