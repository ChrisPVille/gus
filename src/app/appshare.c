/* appshare.c -- what the user is told of a document that several people change
 * (docs/phase3/transform.md, section 4). */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "appshare.h"
#include "tui_dlg.h"
#include "app_int.h"
#include "gusres.h"
#include <string.h>

#define TOGETHER 1000           /* ms: notes of one batch */

static const char *somebody(const char *who)
{
    return *who ? who : tui_str(STR_TOLD_SOMEBODY);
}

/* A change of his that lost. */
static void lost(char *buf, u16 size, const DocNote *n)
{
    char who[24], was[48], where[48];
    const char *of = n->of;

    gus_strlcpy(who, somebody(n->who), sizeof who);
    was[0] = 0;
    if (n->was[0])
        gus_fmt(was, sizeof was, tui_str(STR_TOLD_WAS), n->was);
    gus_strlcpy(where, n->where, sizeof where);
    switch (n->what) {
    case DOC_LOST_PLACE:
        if (*of)
            gus_fmt(buf, size, tui_str(STR_TOLD_FIELD), of, who, where, was);
        else
            gus_fmt(buf, size, tui_str(STR_TOLD_PLACE), where, who, was);
        break;
    case DOC_LOST_SHEET:
        gus_fmt(buf, size, tui_str(STR_TOLD_SHEET), of, who);
        break;
    case DOC_LOST_COMMENT:
        gus_fmt(buf, size, tui_str(STR_TOLD_COMMENT), who, was);
        break;
    default:
        if (*of)
            gus_fmt(where, sizeof where, tui_str(STR_TOLD_OF), n->where, of);
        gus_fmt(buf, size, tui_str(n->what == DOC_LOST_SET ? STR_TOLD_SET
                                   : STR_TOLD_VALUE), where, who, was);
        break;
    }
}

void app_told(void *ctx, Doc *d, const DocTold *t)
{
    static u32 last;
    static u16 more;
    char buf[160], tail[24];
    const char *name = os_path_base(doc_path(d));
    u32 now;
    u16 text;

    if (t->what == DOC_L_GONE || t->what == DOC_L_KEPT) {
        /* The answer to his own key. */
        tui_status_msg(tui_str(t->what == DOC_L_GONE ? STR_TOLD_GONE
                               : STR_TOLD_KEPT));
        return;
    }
    if (t->what == DOC_L_NOTE) {
        lost(buf, sizeof buf, t->note);
        now = os_ticks();
        more = more && now - last < TOGETHER ? (u16)(more + 1) : 1;
        last = now;
        if (more > 1) {                 /* each is in the messages */
            gus_fmt(tail, sizeof tail, tui_str(STR_TOLD_MORE), more - 1);
            app_note_keep(buf + 1);
            /* The line has 99 characters. */
            buf[GUS_MIN(strlen(buf), 99 - strlen(tail))] = 0;
            gus_strlcat(buf, tail, sizeof buf);
            tui_status_msg(buf);
            tui_status_loud();
            return;
        }
    } else if (t->what == DOC_L_BACK && t->why == 0) {
        gus_fmt(buf, sizeof buf, tui_str(STR_TOLD_BACK), t->steps,
                somebody(t->who));
    } else if (t->what == DOC_L_BACK) {
        gus_fmt(buf, sizeof buf, tui_str(STR_TOLD_WHY), t->steps,
                tui_reason(-(int)t->why));
    } else {
        text = t->what == DOC_L_STALE ? STR_TOLD_STALE
            : t->what == DOC_L_FULL ? STR_TOLD_FULL : STR_TOLD_ANEW;
        gus_fmt(buf, sizeof buf, tui_str(text), name);
    }
    app_notify(buf);
    tui_status_loud();
    scr_bell();
}
