/* cdsay.c -- linear mode (TK-15): the kit tells the row of the list; here is
 * the card beside it, a line for each field or member. */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

void cd_ln(CdWin *w, u16 what)
{
    const RecSet *s = w->book->set;
    const RecNo no = rec_list_at(&w->list);
    char buf[80];
    int i;

    if (what != TUI_LN_WHERE && what != TUI_LN_ALL)
        return;
    tui_say_rows(w->win, 0, 1);         /* who is shown */
    gus_strlcpy(buf, tui_str(STR_LN_EMPTY), sizeof buf);
    if (no != REC_NONE)
        gus_fmt(buf, sizeof buf, tui_str(STR_CD_LN_CARD),
                (unsigned)w->list.cur + 1, (unsigned)rec_view_count(w->view));
    tui_say(buf);
    if (what == TUI_LN_WHERE)
        return;
    if (no != REC_NONE && cd_is_group(s, &w->map, no)) {
        cd_name(s, &w->map, no, buf, sizeof buf);
        tui_say(buf);
        for (i = 0; cd_member_line(s, &w->map, no, i, buf, sizeof buf); i++)
            tui_say(buf);
    } else {
        rec_say(s, no);
    }
    tui_said();
}
