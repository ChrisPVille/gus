/* tui_cmd.c -- running commands: handlers, queue, command lines. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define HANDLERS 16
#define QUEUE 8                 /* a power of two */

typedef struct Handler {
    TuiCmdFn fn;
    TuiCmdStateFn state;
    void *ctx;
} Handler;

typedef struct Posted {
    u16 cmd;
    i32 num;
} Posted;

static Handler handlers[HANDLERS];
static u8 nhandlers;
static Posted queue[QUEUE];
static u8 qhead, qtail;         /* free running */
u16 tui_cmd_now;

int tui_cmd_handler(TuiCmdFn fn, TuiCmdStateFn state, void *ctx)
{
    if (nhandlers == HANDLERS)
        return GE_TOOBIG;
    handlers[nhandlers].fn = fn;
    handlers[nhandlers].state = state;
    handlers[nhandlers].ctx = ctx;
    nhandlers++;
    return GE_OK;
}

void tui_cmd_reset(void)
{
    nhandlers = 0;
    qhead = qtail = 0;
}

/* ---- the kit's own commands ---- */

/* Leaves the application if every window agrees to close. */
static void quit(void)
{
    TuiWin *w = tui_wins;
    u16 gen = tui_win_gen;

    while (w != NULL) {
        if (w->cls->can_close != NULL && !w->cls->can_close(w))
            return;
        if (gen != tui_win_gen) {
            /* The question changed the windows: ask again from the top. */
            gen = tui_win_gen;
            w = tui_wins;
        } else {
            w = w->next;
        }
    }
    tui_quit(0);
}

static int builtin(u16 cmd, const TuiArg *arg)
{
    int r;

    switch (cmd) {
    case CMD_APP_MENU:
        tui_menu_bar(0);
        return GE_OK;
    case CMD_APP_CONTEXT:
        tui_menu_here();
        return GE_OK;
    case CMD_APP_QUIT:
        quit();
        return GE_OK;
    case CMD_APP_REDRAW:
        scr_invalidate();
        tui_damage_all();
        return GE_OK;
    case CMD_APP_PALETTE:
        tui_palette();
        return GE_OK;
    case CMD_APP_WHERE:
    case CMD_APP_READ:
        if (!tui_linear)
            return GE_UNSUPPORTED;
        if (cmd == CMD_APP_WHERE)
            tui_lin_where();
        else
            tui_lin_read();
        return GE_OK;
    case CMD_APP_HELP:
        if (arg->str != NULL)
            tui_help(arg->str);
        else
            tui_help_here();
        return GE_OK;
    }
    r = tui_macro_command(cmd, arg);
    return r != GE_UNSUPPORTED ? r : tui_win_command(cmd);
}

static u8 builtin_state(u16 cmd)
{
    u8 s;

    if (cmd == CMD_APP_MENU || cmd == CMD_APP_QUIT || cmd == CMD_APP_CONTEXT ||
        cmd == CMD_APP_REDRAW || cmd == CMD_APP_PALETTE ||
        cmd == CMD_APP_HELP)
        return TUI_CS_ENABLED;
    if (cmd == CMD_APP_WHERE || cmd == CMD_APP_READ)
        return (u8)(tui_linear ? TUI_CS_ENABLED : 0);
    s = tui_macro_cmd_state(cmd);
    return s ? s : tui_win_cmd_state(cmd);
}

/* ---- dispatch ---- */

/* Offers a command to all who may know it. */
static int dispatch(u16 cmd, const TuiArg *arg)
{
    TuiWin *w = tui_win_active();
    int i, r;

    if (w != NULL && w->cls->command != NULL) {
        r = w->cls->command(w, cmd, arg);
        if (r != GE_UNSUPPORTED)
            return r;
    }
    for (i = nhandlers - 1; i >= 0; i--) {
        r = handlers[i].fn(handlers[i].ctx, cmd, arg);
        if (r != GE_UNSUPPORTED)
            return r;
    }
    return builtin(cmd, arg);
}

int tui_cmd(u16 cmd, const TuiArg *arg)
{
    static const TuiArg none = { NULL, 0, 0 };
    int r, token;
    u16 outer = tui_cmd_now;

    if (cmd < 1 || cmd > tui_cmd_count())
        return GE_NOTFOUND;
    if (arg == NULL)
        arg = &none;
    token = tui_macro_enter(cmd, arg);
    tui_cmd_now = cmd;
    r = dispatch(cmd, arg);
    tui_cmd_now = outer;
    tui_macro_leave(token, cmd, arg, r);
    return r;
}

u8 tui_cmd_state(u16 cmd)
{
    TuiWin *w = tui_win_active();
    int i;
    u8 s;

    if (w != NULL && w->cls->cmd_state != NULL) {
        s = w->cls->cmd_state(w, cmd);
        if (!(s & TUI_CS_UNKNOWN))
            return s;
    }
    for (i = nhandlers - 1; i >= 0; i--) {
        if (handlers[i].state == NULL)
            continue;
        s = handlers[i].state(handlers[i].ctx, cmd);
        if (!(s & TUI_CS_UNKNOWN))
            return s;
    }
    return builtin_state(cmd);
}

int tui_cmd_text(u16 cmd, const char *text)
{
    TuiArg arg;
    int n;

    if (text == NULL || *text == 0)
        return tui_cmd(cmd, NULL);
    arg.str = text;
    n = gus_atoi(text, &arg.num);
    arg.has_num = (u8)(n > 0 && text[n] == 0);
    if (arg.has_num)
        arg.str = NULL;
    else
        arg.num = 0;
    return tui_cmd(cmd, &arg);
}

void tui_cmd_user(u16 cmd, const char *text)
{
    if (tui_watch != NULL)
        tui_watch(TUI_W_CMD, cmd, NULL);
    if (tui_cmd_text(cmd, text) == GE_UNSUPPORTED) {
        tui_status_msgf(tui_str(STR_UNAVAILABLE), tui_cmd_title(cmd));
        scr_bell();
    }
}

void tui_cmd_post(u16 cmd, i32 num)
{
    if ((u8)(qhead - qtail) == QUEUE)
        return;
    queue[qhead & (QUEUE - 1)].cmd = cmd;
    queue[qhead & (QUEUE - 1)].num = num;
    qhead++;
}

int tui_cmd_run_posted(void)
{
    TuiArg arg;
    Posted p;
    int n = 0;

    /* At most one queue full: a command may post itself again. */
    while (qhead != qtail && n < QUEUE) {
        p = queue[qtail++ & (QUEUE - 1)];
        arg.str = NULL;
        arg.num = p.num;
        arg.has_num = 1;
        tui_cmd(p.cmd, &arg);
        n++;
    }
    return n;
}

/* Removes the quotes and backslashes of a quoted argument in place. */
static void unquote(char *s)
{
    char *to = s;

    for (s++; *s && *s != '"'; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *to++ = (char)(*s == 'n' ? '\n' : *s);
        } else {
            *to++ = *s;
        }
    }
    *to = 0;
}

int tui_cmd_line(const char *line)
{
    char *copy, *s;
    TuiArg arg;
    u16 cmd, n;
    int r;

    while (gus_isspace((u8)*line))
        line++;
    n = (u16)strlen(line);
    while (n > 0 && gus_isspace((u8)line[n - 1]))
        n--;
    copy = (char *)mem_palloc((u16)(n + 1));
    if (copy == NULL)
        return GE_NOMEM;
    memcpy(copy, line, n);
    copy[n] = 0;
    for (s = copy; *s && !gus_isspace((u8)*s); s++)
        ;
    while (gus_isspace((u8)*s))
        *s++ = 0;
    cmd = tui_cmd_find(copy);
    if (cmd == 0) {
        r = GE_NOTFOUND;
    } else if (*s == '"') {
        unquote(s);
        arg.str = s;
        arg.num = 0;
        arg.has_num = 0;
        r = tui_cmd(cmd, &arg);
    } else {
        r = tui_cmd_text(cmd, s);
    }
    mem_pfree(copy);
    return r;
}
