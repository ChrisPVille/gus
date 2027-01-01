/* dkset.c -- the settings dialog (DK-5). */
#include "gus.h"
#include "guscore.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

/* The values of a combo, separated by '\n'; the first is the default. */
typedef struct Choice {
    u16 id;
    const char *key;
    const char *values;
    u16 names;                  /* the same in words, a string of as many lines */
} Choice;

static Choice choices[] = {
    { ID_SET_TERM, "term",
      "auto\nvt100\nvt102\nvt220\nansi\nxterm\nlinear", STR_SET_TERMS },
#ifdef GUS_DOS
    { ID_SET_CHARS, "screen.charset", "auto\n437\n850\n858\nascii",
      STR_SET_PAGES },
#else
    { ID_SET_CHARS, "screen.charset", "auto\nascii\nlatin1\ndec\ndec7\nutf8",
      STR_SET_CHARS },
#endif
    { ID_SET_THEME, "theme", "auto\nmono\nblue\ndark\nplain", STR_SET_THEMES },
    { ID_SET_KEYS, "keymap", "auto\nmodern\nclassic\nwordstar\nlotus",
      STR_SET_KEYS },
#ifndef GUS_DOS
    { ID_SET_ESC, "esc", "auto\nprefix\nplain", STR_SET_ESCS },
    { ID_SET_FLOW, "flow", "auto\non\noff", STR_SET_FLOWS },
#endif
    { ID_SET_DRIVER, "print.driver", "ps\npcl\ntext", STR_SET_DRIVERS },
    { ID_SET_PAPER, "paper", "a4\nletter\nlegal\na5", STR_SET_PAPERS },
    { ID_SET_DATES, "date.order", "mdy\ndmy", STR_SET_DATES }
};

typedef struct Field {
    u16 id;
    const char *key;
} Field;

static const Field fields[] = {
    { ID_SET_QUEUE, "printer" }, { ID_SET_NAME, "user.name" },
    { ID_SET_INIT, "user.initials" }
};

#define VALUE_MAX 16

static void value_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Choice *c = (const Choice *)ctx;

    dk_line(tui_str(c->names), (int)row, buf, size);
    if (buf[0] == 0)
        dk_line(c->values, (int)row, buf, size);
}

/* Row of the current value; the default if it is another one. */
static u16 fill_choice(TuiDlg *d, Choice *c)
{
    char v[VALUE_MAX];
    const char *now;
    u16 n = 1, i, sel = 0;

    for (now = c->values; *now; now++)
        n = (u16)(n + (*now == '\n'));
    now = app_setting(c->key, "");
    if (c->id == ID_SET_KEYS)
        now = tui_keymap_now(now);
    for (i = 0; i < n; i++) {
        dk_line(c->values, (int)i, v, sizeof v);
        if (gus_stricmp(v, now) == 0)
            sel = i;
    }
    tui_dlg_list(d, c->id, n, value_row, c);
    tui_dlg_set_sel(d, c->id, sel);
    return sel;
}

/* Keeps a value; the first failure is reported. */
static void store(const char *key, const char *value, int *status)
{
    int r = app_setting_set(key, value);

    if (r != GE_OK && *status == GE_OK) {
        *status = r;
        tui_error(tui_str(STR_CANNOT_SAVE), r);
    }
}

#if defined(__NetBSD__) && defined(__m68k__)
/* The string that says what the FPU card does; as app_find_fpu() decides. Other
 * machines have no such card. */
static u16 fpu_state(void)
{
    if (gus_stricmp(app_setting("fpu", "auto"), "off") == 0)
        return STR_FPU_OFF;
    if (os_fpu_arith() == NULL)
        return STR_FPU_NONE;
    return gus_stricmp(app_setting("fpu.functions", "on"), "off") == 0
           ? STR_FPU_BASIC : STR_FPU_ALL;
}
#endif

/* The other dialog with settings. */
static int set_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)d;
    (void)ctx;
    if (msg != TUI_DM_BUTTON || id != ID_SET_KEEP)
        return 0;
    dk_keep_settings();
    return 1;
}

/* How many days ahead the home window shows tasks. */
static void store_days(TuiDlg *d, int *status)
{
    char buf[APP_VALUE_MAX];
    i32 n;

    if (!tui_dlg_get_num(d, ID_SET_DAYS, &n) || n == dk_days())
        return;
    gus_itoa(n, buf);
    store("desk.days", buf, status);
}

/* The box that helps with formulas in Calc is there unless it is turned off. */
static int helper_on(void)
{
    return app_setting_num("calc.helper", 1) != 0;
}

static int marks_on(void)
{
    return app_setting_num("screen.marks", 1) != 0;
}

void dk_settings(void)
{
    TuiDlg *d = tui_dlg_create(DLG_SETTINGS, set_proc, NULL);
    u16 was[GUS_COUNT(choices)], i, sel;
    char buf[APP_VALUE_MAX];
    const char *topic;
    int id, status = GE_OK;

    if (d == NULL) {
        tui_error(tui_str(STR_CANNOT_SAVE), GE_NOMEM);
        return;
    }
    for (i = 0; i < GUS_COUNT(choices); i++)
        was[i] = fill_choice(d, &choices[i]);
    for (i = 0; i < GUS_COUNT(fields); i++)
        tui_dlg_set_text(d, fields[i].id, app_setting(fields[i].key, ""));
    tui_dlg_set_num(d, ID_SET_DAYS, dk_days());
    tui_dlg_set_check(d, ID_SET_HELPER, helper_on());
    tui_dlg_set_check(d, ID_SET_MARKS, marks_on());
#if defined(__NetBSD__) && defined(__m68k__)
    tui_dlg_set_text(d, ID_SET_FPU, tui_str(fpu_state()));
#endif
    topic = tui_help_context("settings");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    if (id == IDOK) {
        /* What was not touched stays, also a value unknown here. */
        for (i = 0; i < GUS_COUNT(choices); i++) {
            sel = tui_dlg_get_sel(d, choices[i].id);
            if (sel == was[i])
                continue;
            dk_line(choices[i].values, (int)sel, buf, sizeof buf);
            store(choices[i].key, buf, &status);
        }
        for (i = 0; i < GUS_COUNT(fields); i++) {
            tui_dlg_get_text(d, fields[i].id, buf, sizeof buf);
            store(fields[i].key, buf, &status);
        }
        store_days(d, &status);
        if (tui_dlg_get_check(d, ID_SET_HELPER) != helper_on())
            store("calc.helper", helper_on() ? "0" : "1", &status);
        if (tui_dlg_get_check(d, ID_SET_MARKS) != marks_on())
            store("screen.marks", marks_on() ? "0" : "1", &status);
    }
    tui_dlg_free(d);
    if (id == IDOK) {
        app_apply_look();
        desk_home_changed();
    }
}
