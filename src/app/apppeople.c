/* apppeople.c -- View, People: who else is in a shared document, and the way to where
 * they are (docs/phase3/server.md, 5.5). */
#include "gus.h"
#include "guscore.h"
#include "gusres.h"
#include "gusmem.h"
#include "gusapp.h"
#include "apppeers.h"
#include "docrem.h"
#include <string.h>

#define ROW 57                  /* of the list, with NUL */
#define USER_W 9
#define FULL_W 15
#define ROLE_W 11

typedef struct People {
    u16 n;
    u8 slot[DOC_SRV_CLIENTS];
    char row[DOC_SRV_CLIENTS][ROW];
} People;

/* Adds s in w cells and a blank. */
static void put(char *row, const char *s, int w)
{
    int n = (int)strlen(row), i;

    for (i = 0; i < w && n < ROW - 2; i++)
        row[n++] = *s ? *s++ : ' ';
    if (*s)
        row[n - 1] = '>';
    row[n++] = ' ';
    row[n] = '\0';
}

static void fill(People *t, Doc *d)
{
    const DocPeer *p;
    char where[40], role[2 * ROLE_W], *row;

    for (p = doc_peers(d); p != NULL && t->n < DOC_SRV_CLIENTS; p = p->next) {
        row = t->row[t->n];
        t->slot[t->n++] = p->slot;
        row[0] = (char)p->mark;
        row[1] = ' ';
        row[2] = '\0';
        put(row, p->user, USER_W);
        put(row, p->full, FULL_W);
        gus_strlcpy(role, tui_str(p->role >= 3 ? STR_PP_CHANGE : p->role == 2
                                  ? STR_PP_SUGGEST : STR_PP_READ), sizeof role);
        put(row, role, ROLE_W);
        where[0] = '\0';
        app_peers.p = p;
        app_peers.buf = where;
        app_peers.size = sizeof where;
        (void)app_peers_top(PEERS_WHERE);
        if (p->idle)
            gus_strlcat(where, tui_str(STR_PP_AWAY), sizeof where);
        put(row, where, ROW - 2 - (int)strlen(row));
    }
}

static void line(void *ctx, u16 row, char *buf, u16 size)
{
    gus_strlcpy(buf, ((const People *)ctx)->row[row], size);
}

/* The document of the window that is active, NULL if it has none. */
static Doc *doc_here(void)
{
    app_peers.d = NULL;
    return app_peers_top(PEERS_WHICH) ? app_peers.d : NULL;
}

static int people(Doc *d)
{
    const DocPeer *p;
    const char *topic;
    People *t;
    TuiDlg *dlg;
    u8 slot = 0;
    int id = IDCANCEL;

    if (d == NULL || doc_peers(d) == NULL) {
        tui_status_msg(tui_str(STR_PP_NOBODY));
        return GE_OK;
    }
    doc_pres_settle(d);
    t = (People *)mem_pcalloc(sizeof *t);
    dlg = tui_dlg_create(DLG_PEOPLE, NULL, NULL);
    if (t != NULL && dlg != NULL) {
        fill(t, d);
        tui_dlg_list(dlg, ID_PP_LIST, t->n, line, t);
        topic = tui_help_context("doc.people");
        id = tui_dlg_run(dlg);
        tui_help_context(topic);
        slot = t->slot[tui_dlg_get_sel(dlg, ID_PP_LIST)];
    } else {
        tui_error(tui_str(STR_PP_CANNOT), GE_NOMEM);
    }
    tui_dlg_free(dlg);
    mem_pfree(t);
    if (id != IDOK || doc_here() != d)
        return GE_OK;
    /* He may have gone meanwhile. */
    doc_pres_settle(d);
    for (p = doc_peers(d); p != NULL && p->slot != slot; p = p->next)
        ;
    if (p == NULL || p->at.n == 0) {
        tui_status_msg(tui_str(STR_PP_NOWHERE));
        return GE_OK;
    }
    app_peers.p = p;
    (void)app_peers_top(PEERS_GO);
    return GE_OK;
}

int app_peers_cmd(u16 cmd, int run)
{
    Doc *d;

    if (cmd == CMD_LINK_OFFLINE) {
        if (!run)
            return doc_rem_is_offline() ? TUI_CS_ENABLED | TUI_CS_CHECKED : TUI_CS_ENABLED;
        doc_rem_offline(!doc_rem_is_offline());
        tui_idle_in(0);
        return GE_OK;
    }
    d = doc_here();
    if (run)
        return people(d);
    return d != NULL && doc_share(d) != 0 ? TUI_CS_ENABLED : 0;
}
