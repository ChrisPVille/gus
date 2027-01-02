/* t_peer.h -- for tests of what colleagues in a shared document look like: says what
 * the server would say of them. Include after tui_dt.h. The document needs a
 * link: peer_begin() opens one that goes nowhere. */
#ifndef T_PEER_H
#define T_PEER_H

#include "apppeers.h"
#include "doc_int.h"

static Doc *d;
static DocPres *pres;
static DocPresHost real;
static u32 still, now;
static LkMsg mine;                       /* the last PRESENCE of his own */
static u8 out_buf[DOC_PRES_BUF];
static int outs;
static int shows, hides;             /* colleagues' places */
static int asked;                    /* the windows, whatever */
static int slices;                   /* each paints a row at most */
static u32 seq;

static int host(Doc *doc, int what, const DocPeer *p, DocPlace *own)
{
    if (what == DOC_PRES_STILL) {
        own->at[0] = still;
        own->at[1] = tui_inputs;
        return 1;
    }
    shows += what == DOC_PRES_SHOW && p->row == 1;
    slices += what == DOC_PRES_SHOW;
    hides += what == DOC_PRES_HIDE;
    asked++;
    return real(doc, what, p, own);
}

static int send(void *ctx, Doc *doc, const DocMsg *m)
{
    if (m->kind == DOC_M_OP)
        seq = m->seq;
    return GE_OK;
}

static void told(void *ctx, Doc *doc, const DocTold *t) { }
static const DocHost link_host = { send, told };

static const char *const user[] = { "", "ann", "bertram", "cy", "dee", "eve", "fay" };
static const char *const full[] = { "", "Ann Aldous", "Bertram Miller", "Cyril Quill",
    "Dee Dalloway-Winterbottom", "Eve", "Fay Wray" };

static void who(int slot, int here)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.u.who.here = (u8)here;
    m.u.who.slot = (u8)slot;
    m.u.who.mark = (u8)("?ABCDEF"[slot]);
    m.u.who.role = (u8)(slot == 2 ? 2 : slot == 3 ? 1 : 3);
    m.u.who.name.p = (const u8 *)user[slot];
    m.u.who.name.n = (u16)strlen(user[slot]);
    m.u.who.full.p = (const u8 *)full[slot];
    m.u.who.full.n = (u16)strlen(full[slot]);
    CHECK_EQ(doc_pres_who(&pres, d, 9, &m), GE_OK);
}

/* One of them is somewhere; state: LK_PRES_*. */
static void at(int slot, int state, int n, u32 a, u32 b, u32 c, u32 e, u32 f)
{
    u32 v[5];
    u8 buf[25];
    u16 len = 0;
    LkMsg m;
    int i;

    v[0] = a, v[1] = b, v[2] = c, v[3] = e, v[4] = f;
    memset(&m, 0, sizeof m);
    for (i = 0; i < n; i++)
        CHECK_EQ(lk_num_put(v[i], buf, sizeof buf, &len), GE_OK);
    m.u.presence.slot = (u8)slot;
    m.u.presence.state = (u8)state;
    m.u.presence.count = (u32)n;
    m.u.presence.at.p = buf;
    m.u.presence.at.n = len;
    doc_pres_came(pres, d, &m);
}

static void text_at(int slot, u32 pos, u32 len, int back)
{
    at(slot, back ? LK_PRES_BACK : 0, 2, pos, len, 0, 0, 0);
}

/* So much time passes without a key, and the idle work is done; paint is called after
 * each slice. */
static void rest_with(u32 ms, void (*paint)(void))
{
    u16 due;
    LkMsg m;
    int was;

    still += ms;
    now += ms;
    /* One slice after the other, as long as there is more to do. */
    do {
        due = 0;
        was = slices;
        if (doc_pres_idle(pres, d, now, &due, &m, out_buf)) {
            mine = m;
            outs++;
        }
        CHECK(slices - was <= 1);
        paint();
    } while (due == 1);
}

static void rest(u32 ms) { rest_with(ms, tk_drain); }

static void peer_begin(Doc *doc)
{
    d = doc;
    CHECK_EQ(doc_link_open(d, &link_host, NULL, 0, 0), GE_OK);
    d->share = DOC_R_SHARED;
    doc_pres_host = app_peers_host;
    real = doc_pres_host;
    doc_pres_host = host;
    still = 0;
    now = os_ticks();
    outs = shows = hides = slices = 0;
}

static void peer_end(void)
{
    doc_pres_end(&pres, d);
    CHECK_EQ(doc_pres_any, 0);
    CHECK(d->pres == NULL);
    doc_pres_host = NULL;
    d->share = 0;
    doc_link_close(d);
    /* Not every test uses all of this file. */
    (void)text_at;
}

#endif
