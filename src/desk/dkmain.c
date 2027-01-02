/* dkmain.c -- Desk as a module: its commands that work everywhere, the
 * launcher (DK-2), and small helpers of its windows. */
#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define PICK_MAX 32             /* modules offered for a new document */
#define TOOLS 9                 /* settings run.1 .. run.9 */

/* ================= helpers ================= */

void dk_line(const char *text, int i, char *buf, u16 size)
{
    u16 n = 0;

    for (; i > 0 && *text; text++)
        if (*text == '\n')
            i--;
    for (; text[n] && text[n] != '\n' && n < size - 1; n++)
        buf[n] = text[n];
    buf[n] = 0;
}

ScrAttr dk_attr(int color_role, int mono_role)
{
    return SCR_ATTR(SCR_ATTR_COLOR(tui_attr(color_role)),
                    SCR_ATTR_MONO(tui_attr(mono_role)));
}

int dk_cell(TuiWin *w, int x, int y, int width, const char *s, ScrAttr text,
            ScrAttr rest)
{
    int n = (int)strlen(s);

    if (width <= 0)
        return 0;
    if (n > width) {
        tw_putn(w, x, y, (const u8 *)s, width - 1, text);
        tw_put(w, x + width - 1, y, SG_ELLIPSIS, text);
        return width;
    }
    tw_putn(w, x, y, (const u8 *)s, n, text);
    tw_fill(w, x + n, y, width - n, 1, ' ', rest);
    return n;
}

void dk_keys(char *buf, u16 size, u16 fmt, int context, const u16 *cmds)
{
    char key[6][12];
    int i;

    for (i = 0; i < 6; i++)
        key[i][0] = 0;
    for (i = 0; i < 6 && cmds[i]; i++)
        tui_key_label(cmds[i], context, key[i], sizeof key[i]);
    gus_fmt(buf, size, tui_str(fmt), key[0], key[1], key[2], key[3], key[4],
            key[5]);
}

void dk_hint(u16 fmt, int context, const u16 *cmds)
{
    char buf[100];

    dk_keys(buf, sizeof buf, fmt, context, cmds);
    tui_status_hint(buf);
}

/* ================= launcher ================= */

/* file.open: asks for a file and opens it in its module. A name without an
 * ending is that of a document before it is anything else. */
static int open_file(const char *path)
{
    char buf[GUS_PATH_MAX];

    if (path == NULL) {
        gus_strlcpy(buf, app_start_dir(), sizeof buf);
        if (tui_file_dialog(tui_str(STR_OPEN_TITLE), buf, sizeof buf,
                            tui_str(STR_OPEN_EXTS), TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        path = buf;
    }
    return app_open(path);
}

/* file.new: offers the modules that have documents. */
static int new_file(const char *module)
{
    const char *titles[PICK_MAX], *names[PICK_MAX];
    int i, n = 0;

    if (module != NULL)
        return app_new(module);
    for (i = 0; gus_modules[i]->name != NULL && n < PICK_MAX; i++)
        if (app_module_creates(gus_modules[i])) {
            titles[n] = gus_modules[i]->title;
            names[n++] = gus_modules[i]->name;
        }
    if (n == 0) {
        tui_msgbox(tui_str(STR_NEW_TITLE), tui_str(STR_NO_NEW), TUI_MB_OK);
        return GE_OK;
    }
    i = n == 1 ? 0 : tui_pick(tui_str(STR_NEW_TITLE), titles, n, 0);
    return i >= 0 ? app_new(names[i]) : GE_CANCEL;
}

/* ---- commands of the system ---- */

static void wait_key(void)
{
    u8 c[16];

    if (os_tty_open() != GE_OK)
        return;
    os_tty_read(c, sizeof c, 0xFFFF);
    os_tty_close();
}

void (*dk_wait_key)(void) = wait_key;

static void put(const char *s)
{
    os_write(OS_STDOUT, s, (u16)strlen(s));
}

int dk_run(const char *cmd)
{
    char buf[60];
    int r;

    /* It may read files that are saved but not complete. */
    if (doc_finish_all() == GE_CANCEL)
        return GE_CANCEL;
    tui_suspend();
    put("$ ");
    put(cmd);
    put("\r\n");
    r = os_run(cmd, NULL, NULL);
    if (r >= 0) {
        put("\r\n");
        gus_fmt(buf, sizeof buf, tui_str(STR_RUN_DONE), r);
        put(buf);
        dk_wait_key();
    }
    if (tui_resume() != GE_OK)
        return GE_EOF;
    if (r >= 0)
        app_notifyf(tui_str(STR_RUN_ENDED), cmd, r);
    if (r < 0)
        tui_error(tui_str(STR_CANNOT_RUN), r);
    return GE_OK;
}

#define RUN_MAX 128             /* bytes of a command line typed */

static int run_command(const char *cmd)
{
    char *last;

    if (cmd == NULL) {
        last = (char *)app_kept(KEPT_RUN, RUN_MAX, tui_str(STR_RUN_TITLE));
        if (last == NULL)
            return GE_NOMEM;
        if (tui_prompt_file(tui_str(STR_RUN_TITLE), tui_str(STR_RUN_LABEL),
                            last, RUN_MAX) != IDOK || last[0] == 0)
            return GE_CANCEL;
        cmd = last;
    }
    return dk_run(cmd);
}

/* Setting run.<n>, "Title|command". Without a title the command is one. */
static const char *tool(int n, char *title, u16 size)
{
    char key[8];
    const char *s, *bar;

    gus_fmt(key, sizeof key, "run.%d", n);
    s = app_setting(key, "");
    bar = strchr(s, '|');
    gus_strlcpy(title, s, size);
    if (bar == NULL)
        return *s ? s : NULL;
    if (bar - s < (int)size)
        title[bar - s] = 0;
    return bar[1] ? bar + 1 : NULL;
}

static int run_tool(int n)
{
    char title[32];
    const char *cmd = n >= 1 && n <= TOOLS ? tool(n, title, sizeof title)
                                           : NULL;

    return cmd != NULL ? dk_run(cmd) : GE_NOTFOUND;
}

/* CONTRACT NOTE: the kit's menus are compiled, so the user's commands cannot
 * be lines of the Tools menu; its item "My Commands..." lists them. */
static int pick_tool(void)
{
    char titles[TOOLS][32];
    const char *items[TOOLS];
    int number[TOOLS], i, n = 0;

    for (i = 1; i <= TOOLS; i++)
        if (tool(i, titles[n], sizeof titles[n]) != NULL) {
            items[n] = titles[n];
            number[n++] = i;
        }
    if (n == 0) {
        tui_msgbox(tui_str(STR_TOOLS_TITLE), tui_str(STR_NO_TOOLS),
                   TUI_MB_OK);
        return GE_OK;
    }
    i = tui_pick(tui_str(STR_TOOLS_TITLE), items, n, 0);
    return i >= 0 ? run_tool(number[i]) : GE_CANCEL;
}

/* A command of a module before its first use; from then on its own handler,
 * the newer one, gets them. */
static int first_use(const char *module, u16 cmd, const TuiArg *arg)
{
    static u8 busy;
    const GusModule *m = app_module(module);
    int r = m != NULL && !busy ? app_module_use(m) : GE_UNSUPPORTED;

    if (r == GE_OK) {
        busy = 1;
        r = tui_cmd(cmd, arg);
        busy = 0;
    }
    return r;
}

/* ================= the module ================= */

static int desk_command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    switch (cmd) {
    case CMD_FILE_OPEN:
        return open_file(arg->str);
    case CMD_FILE_NEW:
        return new_file(arg->str);
    case CMD_DESK_HOME:
        return dk_home_open();
    case CMD_DESK_FILES:
    case CMD_DESK_TRASH:
        return dk_files_open(NULL);
    case CMD_DESK_RUN:
        return run_command(arg->str);
    case CMD_DESK_TOOLS:
        return pick_tool();
    case CMD_DESK_TOOL:
        return run_tool((int)GUS_MIN(GUS_MAX(arg->num, 0), TOOLS + 1));
    case CMD_DESK_SETTINGS:
        dk_settings();
        return GE_OK;
    case CMD_DESK_SEARCH:
        return desk_search(NULL, arg->str);
    case CMD_DESK_UNSAVED:
        (void)app_unsaved();
        desk_home_changed();
        return GE_OK;
    case CMD_NOTES_OPEN:
    case CMD_NOTES_CAPTURE:
    case CMD_NOTES_JOURNAL:
        return first_use("notes", cmd, arg);
    case CMD_PLAN_OPEN:
    case CMD_PLAN_CAPTURE:
        return first_use("plan", cmd, arg);
    case CMD_TERM_OPEN:
    case CMD_TERM_CALL:
        return first_use("term", cmd, arg);
    case CMD_STATS_SHOW:
        return first_use("admin", cmd, arg);
    case CMD_CARDS_OPEN:
        return first_use("cards", cmd, arg);
    case CMD_FILE_TEMPLATE:
        return first_use("write", cmd, arg);
    case CMD_CAL_OPEN:
        return app_module("cal") != NULL ? app_new("cal") : GE_UNSUPPORTED;
    }
    return dk_more_command(cmd, arg->str, NULL, NULL);
}

static u8 desk_state(void *ctx, u16 cmd)
{
    (void)ctx;
    switch (cmd) {
    case CMD_FILE_OPEN:
    case CMD_FILE_NEW:
    case CMD_DESK_HOME:
    case CMD_DESK_FILES:
    case CMD_DESK_TRASH:
    case CMD_DESK_RUN:
    case CMD_DESK_TOOLS:
    case CMD_DESK_TOOL:
    case CMD_DESK_SETTINGS:
    case CMD_DESK_SEARCH:
    case CMD_DESK_UNSAVED:
        return TUI_CS_ENABLED;
    case CMD_NOTES_OPEN:
    case CMD_NOTES_CAPTURE:
    case CMD_NOTES_JOURNAL:
        return app_module("notes") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_PLAN_OPEN:
    case CMD_PLAN_CAPTURE:
        return app_module("plan") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_TERM_OPEN:
    case CMD_TERM_CALL:
        return app_module("term") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_STATS_SHOW:
        return app_module("admin") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_CARDS_OPEN:
        return app_module("cards") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_FILE_TEMPLATE:
        return app_module("write") != NULL ? TUI_CS_ENABLED : 0;
    case CMD_CAL_OPEN:
        return app_module("cal") != NULL ? TUI_CS_ENABLED : 0;
    }
    return dk_more_state(cmd, NULL);
}

static int desk_init(void)
{
    tui_set_menu(MENU_DESK);
    dk_keep_apply();
    return tui_cmd_handler(desk_command, desk_state, NULL);
}

static int desk_open(const char *path)
{
    return path != NULL ? dk_files_open(path) : dk_home_open();
}

const GusModule desk_module = {
    "desk", "Desk", NULL, desk_init, desk_open, NULL, NULL
};
