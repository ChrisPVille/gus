/* appaccmd.c -- the commands of the accessories and of the manual, for whoever
 * asks: small, as it is asked about every command that no window knows. */
#include "gus.h"
#include "appacc.h"
#include "appman.h"
#include "docrem.h"
#include "apppeers.h"
#include "gusres.h"

static int is_acc(u16 cmd)
{
    return cmd >= CMD_ACC_MENU && cmd <= CMD_ACC_DATE;
}

static int is_man(u16 cmd)
{
    return cmd == CMD_HELP_PRINT || cmd == CMD_HELP_EXPORT;
}

static int run(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd == CMD_APP_ABOUT)
        return app_about();
    if (cmd == CMD_LINK_OFFLINE) {
        doc_rem_offline(!doc_rem_is_offline());
        tui_idle_in(0);
        return GE_OK;
    }
    if (cmd == CMD_VIEW_PEOPLE)
        return app_people(1);
    if (is_man(cmd))
        return app_man_command(cmd, arg);
    return is_acc(cmd) ? app_acc_run(cmd) : GE_UNSUPPORTED;
}

static u8 state(void *ctx, u16 cmd)
{
    (void)ctx;
    if (cmd == CMD_LINK_OFFLINE)
        return (u8)(!doc_rem_on ? 0 : doc_rem_is_offline() ?
                    TUI_CS_ENABLED | TUI_CS_CHECKED : TUI_CS_ENABLED);
    if (cmd == CMD_VIEW_PEOPLE)
        return (u8)(doc_rem_on && app_people(0) ? TUI_CS_ENABLED : 0);
    return (u8)(is_acc(cmd) || is_man(cmd) || cmd == CMD_APP_ABOUT ?
                TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

/* From a dialog: 1 if the command was one of these. */
static int from_dialog(u16 cmd)
{
    return is_acc(cmd) && app_acc_run(cmd) != GE_UNSUPPORTED;
}

void app_acc_init(void)
{
    tui_cmd_handler(run, state, NULL);
    tui_dlg_command(from_dialog);
}
