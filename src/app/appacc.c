/* appacc.c -- the accessories: the menu, dates, one at a time. */
#include "gus.h"
#include "guscore.h"
#include "gusdate.h"
#include "gusapp.h"
#include "appacc.h"
#include "gusres.h"

/* Inserts a day: 2026-02-13, which every field for a date and every reader
 * understands, or as the setting "date.insert" = long says, 13 February 2026. */
static void insert_date(void)
{
    char buf[40], month[16];
    i32 day = GUS_DAY_NONE;
    int y, m, d;

    if (!tui_date_pick(NULL, &day))
        return;
    gus_civil_from_days(day, &y, &m, &d);
    if (gus_stricmp(app_setting("date.insert", "iso"), "long") == 0) {
        tui_month_name(m, month, sizeof month);
        gus_fmt(buf, sizeof buf, "%d %s %d", d, month, y);
    } else {
        gus_fmt(buf, sizeof buf, "%04d-%02d-%02d", y, m, d);
    }
    tui_type(buf);
}

int app_acc_run(u16 cmd)
{
    static u8 open;             /* none opens over another */
    ScrRect a;

    if (cmd == CMD_ACC_COMPOSE) {   /* in a field of another, too */
        tui_compose();
        return GE_OK;
    }
    if (cmd == CMD_ACC_MENU) {
        if (open)
            return GE_UNSUPPORTED;
        tui_work_area(&a);
        tui_menu_popup(MENU_ACC, (a.x0 + a.x1) / 2 - 15, a.y0 + 4);
        return GE_OK;
    }
    if (open)
        return GE_UNSUPPORTED;
    open = 1;
    if (cmd == CMD_ACC_CALCULATOR)
        app_acc_calc();
    else if (cmd == CMD_ACC_CHARACTERS)
        app_acc_chars();
    else if (cmd == CMD_ACC_CLIPBOARD)
        app_acc_clip();
    else
        insert_date();
    open = 0;
    return GE_OK;
}

void app_acc_forget(void)
{
    app_acc_calc_free();
}
