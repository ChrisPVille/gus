/* apppeers.c -- colleagues in a shared document: what docpres.c has to say goes to
 * the windows, and back. See apppeers.h; the list of them is in apppeople.c. */
#include "gus.h"
#include "gustui.h"
#include "apppeers.h"
#include "gusapp.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

AppPeers app_peers;

static int tell_win(TuiWin *w, int what)
{
    const TuiWinClass *c = tui_win_class(w);
    TuiEvent ev;

    if (c->event == NULL || tui_win_going(w))
        return 0;
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_PEERS;
    ev.key = (u16)what;
    return c->event(w, &ev);
}

void app_marks_of(const Doc *d, char *buf)
{
    char mark[DOC_PRES_MARKS];

    mark[0] = '\0';
    if (doc_peers(d) != NULL && doc_share(d) != DOC_R_JOINING)
        doc_pres_marks(d, mark);
    gus_fmt(buf, APP_MARKS, tui_str(STR_ST_PEOPLE), mark);
}

int app_peers_top(int what)
{
    TuiWin *w;

    for (w = tui_win_first(); w != NULL; w = tui_win_next(w)) {
        if (tell_win(w, what))
            return 1;
        if (tui_win_class(w)->menu != 0)
            break;                      /* no dialog: he is there */
    }
    return 0;
}

/* No window opens or closes for it. */
static int host(Doc *d, int what, const DocPeer *p, DocPlace *own)
{
    TuiWin *w;

    if (what == DOC_PRES_STILL) {
        own->at[0] = tui_still();
        return 1;
    }
    app_peers.d = d;
    app_peers.p = p;
    app_peers.own = own;
    if (what == DOC_PRES_ASK)
        return app_peers_top(what);
    for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
        (void)tell_win(w, what);
    return 0;
}

void app_peers_start(void)
{
    doc_pres_host = host;
}

void app_peers_end(void)
{
    doc_pres_host = NULL;
}
