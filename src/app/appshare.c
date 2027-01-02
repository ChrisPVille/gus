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

/* Changes of his that the server did not keep: for whom, or why. */
static void dropped(char *buf, u16 size, const DocTold *t)
{
    const char *why = t->why ? tui_reason(-(int)t->why) : somebody(t->who);

    if (t->steps == 1)
        gus_fmt(buf, size, tui_str(t->why ? STR_TOLD_WHY_ONE
                                   : STR_TOLD_BACK_ONE), why);
    else
        gus_fmt(buf, size, tui_str(t->why ? STR_TOLD_WHY : STR_TOLD_BACK),
                t->steps, why);
}

/* After he was away. 1: he is to take notice of it. */
static int together(char *buf, u16 size, const char *name, const DocTold *t)
{
    char tail[40];

    if (t->what == DOC_L_LATER) {
        if (t->why == (u8)-GE_CANCEL)
            gus_fmt(buf, size, tui_str(STR_TOLD_STOPPED), name);
        else
            gus_fmt(buf, size, tui_str(STR_TOLD_LATER), name,
                    tui_reason(-(int)t->why));
        return t->why != (u8)-GE_CANCEL;
    }
    if (t->lost > 0) {
        gus_fmt(buf, size, tui_str(t->name != NULL ? STR_TOLD_APART
                                   : STR_TOLD_DROPPED), t->lost, name,
                t->name != NULL ? os_path_base(t->name) : "");
        return 1;
    }
    gus_fmt(buf, size, tui_str(STR_TOLD_MERGED), name, t->steps, t->theirs);
    if (t->both > 0) {
        gus_fmt(tail, sizeof tail, tui_str(STR_TOLD_BOTH), t->both);
        gus_strlcat(buf, tail, size);
    }
    return 0;
}

static int merge_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    if (msg == TUI_DM_INIT)
        tui_dlg_set_text(d, ID_MERGE_TEXT, (const char *)ctx);
    if (msg == TUI_DM_BUTTON && id == ID_MERGE_DROP)
        tui_dlg_end(d, id);
    return 0;
}

int app_merge_ask(void *ctx, Doc *d, const DocAsk *a)
{
    char buf[240], on[40];
    TuiDlg *dlg;
    int r = IDOK;

    on[0] = 0;
    if (a->of[0])
        gus_fmt(on, sizeof on, tui_str(STR_MERGE_ON), a->of);
    gus_fmt(buf, sizeof buf, tui_str(STR_MERGE_ASK), a->steps, on, a->name);
    dlg = tui_dlg_create(DLG_MERGE, merge_proc, buf);
    if (dlg != NULL) {
        r = tui_dlg_run(dlg);
        tui_dlg_free(dlg);
    }
    return r == IDOK ? DOC_ASK_KEEP : r == ID_MERGE_DROP ? DOC_ASK_DROP
                                                         : DOC_ASK_LATER;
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
    } else if (t->what == DOC_L_BACK) {
        dropped(buf, sizeof buf, t);
    } else if (t->what == DOC_L_LATER || t->what == DOC_L_MERGED) {
        if (!together(buf, sizeof buf, name, t)) {
            app_notify(buf);
            return;
        }
    } else {
        text = t->what != DOC_L_STALE ? STR_TOLD_ANEW
            : t->name != NULL ? STR_TOLD_STALE_COPY : STR_TOLD_STALE;
        gus_fmt(buf, sizeof buf, tui_str(text), name,
                t->name != NULL ? os_path_base(t->name) : "");
    }
    app_notify(buf);
    tui_status_loud();
    scr_bell();
}
