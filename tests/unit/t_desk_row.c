/* t_desk_row.c -- the last row of the home window with all programs of GUS: one
 * marked letter for each of them (UX2-025). */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_int.h"
#include "app_int.h"
#include "desk_int.h"
#include "cal_int.h"
#include "guscards.h"
#include "guscalc.h"
#include "guswrite.h"
#include "gusnotes.h"
#include "gusplan.h"
#include "gusshow.h"
#include "gusterm.h"

void pl_watch_end(void);        /* pl_int.h has names that cal_int.h has too */

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
/* Those of src/main/main.c that are in the row, and the viewer. */
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &calc_module, &notes_module, &cards_module,
    &cal_module, &show_module, &plan_module, &term_module, &view_module,
    &last_module
};

/* The row, and the place of the marked letter in each name. */
static const struct Thing {
    const char *label;
    char letter;
    u8 at;
} things[] = {
    { "[Write]", 'w', 0 }, { "[Calc]", 'c', 0 }, { "[Notes]", 'n', 0 },
    { "[Cards]", 'd', 3 }, { "[Cal]", 'l', 2 }, { "[Show]", 's', 0 },
    { "[Plan]", 'p', 0 }, { "[Term]", 't', 0 }, { "[Files]", 'f', 0 },
    { "[Settings]", 'e', 1 }
};
#define THINGS ((int)GUS_COUNT(things))

/* 2026-03-05 12:00, a Thursday. */
static u32 noon(void)
{
    return 1772712000UL;
}

static void begin(void)
{
    app_apply_look();
    if (app_new("desk") != GE_OK)
        CHECK(!"no home window");
    tk_drain();
    tui_update();
}

static void end(void)
{
    cl_watch_drop();
    pl_watch_end();
    while (tui_win_first() != NULL)
        tui_win_destroy(tui_win_first());
    tk_close();
    app_reset();
}

/* The cell of character k of a thing. */
static const ScrCell *cell(int i, int k)
{
    const int y = dt_find(things[i].label);
    const char *at = y < 0 ? NULL : strstr(tk_row(y), things[i].label);

    CHECK(at != NULL);
    return scr_cell(at != NULL ? (int)(at - tk_row(y)) + k : 0, GUS_MAX(y, 0));
}

static int same(const ScrCell *c, int role)
{
    return c->color == SCR_ATTR_COLOR(tui_attr(role)) &&
           c->mono == SCR_ATTR_MONO(tui_attr(role));
}

/* The thing that is highlighted, -1 if it is none. */
static int chosen(void)
{
    int i, got = -1;

    for (i = 0; i < THINGS; i++)
        if (same(cell(i, 1), TR_TEXT_SEL)) {
            CHECK_EQ(got, -1);
            got = i;
        }
    return got;
}

/* A letter means one thing, wherever the highlight was; the others none. */
static void test_letters(void)
{
    int from, c, i, want;

    CHECK(tk_open_mem(80, 25));
    begin();
    for (from = 0; from < THINGS; from++)
        for (c = 'a'; c <= 'z'; c++) {
            want = from;
            for (i = 0; i < THINGS; i++)
                if (things[i].letter == c)
                    want = i;
            tk_type((u8)things[from].letter);
            CHECK_EQ(chosen(), from);
            tk_type((u16)c);
            CHECK_EQ(chosen(), want);
            tk_type((u16)c);            /* and no cycle */
            CHECK_EQ(chosen(), want);
        }
    tk_type('L');                       /* capitals do the same */
    CHECK_EQ(chosen(), 4);
    tk_type('D');
    CHECK_EQ(chosen(), 3);
    CHECK_STR(tui_win_class(tui_win_active())->name, "desk");
    tk_type(SK_ENTER);                  /* only this starts it */
    CHECK_STR(tui_win_class(tui_win_active())->name, "cards");
    end();
}

/* Each name shows its letter, and only that; the highlighted one shows none,
 * as in a menu. */
static void test_look(void)
{
    static const char *const names[] = { "blue", "dark", "plain", "mono" };
    u16 t;
    int i, k;

    CHECK(tk_open_mem(80, 25));
    begin();
    CHECK(tui_attr(TR_HEADING) != tui_attr(TR_TEXT));
    for (t = 0; t < GUS_COUNT(names); t++) {
        CHECK_EQ(tui_theme_set(names[t]), GE_OK);
        tk_type('w');
        tui_update();
        for (i = 0; i < THINGS; i++)
            for (k = 0; things[i].label[k]; k++)
                CHECK(same(cell(i, k), i == 0 ? TR_TEXT_SEL :
                           k == things[i].at + 1 ? TR_HEADING : TR_TEXT));
    }
    CHECK(tk_consistent());
    end();
}

/* The View menu starts the same programs with the same letters. */
static void test_menu(void)
{
    const char *title;
    u16 view;
    ResItem it;
    int i, k, n;

    CHECK(tk_open_mem(80, 25));
    view = tui_res_menu_popup(MENU_DESK, 1, &title);
    CHECK_STR(title, "&View");
    for (i = 0; i < 8; i++) {
        tui_res_popup_item(MENU_DESK, view, i, &it);
        CHECK_EQ(tui_label_hot(it.label), things[i].letter);
        n = (int)(strchr(it.label, '&') - it.label);
        CHECK_EQ(n, things[i].at);
        for (k = 0; it.label[k]; k++)   /* and the names are the same */
            CHECK(k == n || it.label[k] == things[i].label[k < n ? k + 1 : k]);
    }
    tk_close();
}

/* On a VT100, which has no Alt, the letter alone does it. */
static void test_golden(void)
{
    static const Step letter[] = { { 0, "l", 0 } };

    app_setting_set("user.name", "Ann Example");
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    begin();
    RUN(letter);
    tk_drain();
    if (!os_names_83())
        dt_gold("desk_row_vt100");
    end();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    dk_now = noon;
    dk_version = "1.0";
    GT_RUN(test_letters);
    GT_RUN(test_look);
    GT_RUN(test_menu);
    GT_RUN(test_golden);
    tk_end();
    return GT_END();
}
