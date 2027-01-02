/* gdpres.c -- who is in a document, and where their cursors are
 * (docs/phase3/server.md, 5.5). The server keeps no cursor: a PRESENCE is passed on as
 * it came, and whoever hears that somebody has come sends his own again. */
#include "gusd.h"
#include "guscore.h"
#include <string.h>

/* If more than this waits for a link, what it would get of the cursors now is old when
 * it arrives: half a second at 9600 bits a second, the low mark of 1.10. */
#define BEHIND 480U

#define MARKS 36

static int mark_at(int i)
{
    return i < 26 ? 'A' + i : '0' + i - 26;
}

static int taken(const GdDoc *g, int slot, int mark)
{
    int i;

    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (i != slot && g->slot[i].link != NULL && g->slot[i].mark == mark)
            return 1;
    return 0;
}

int gd_mark(const GdDoc *g, int slot, const char *user)
{
    const int c = gus_toupper((u8)*user);
    int i, at = 0;

    for (i = 0; i < MARKS; i++)
        if (mark_at(i) == c)
            at = i;
    for (i = 0; i < MARKS - 1 && taken(g, slot, mark_at(at)); i++)
        at = (at + 1) % MARKS;
    return mark_at(at);
}

/* The colleague who has a slot, or that he has gone, to one link. */
static void who(const GdDoc *g, int slot, int here, GdLink *l, int channel)
{
    const GdSlot *s = &g->slot[slot];
    const LkUser *u;
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.kind = LK_WHO;
    m.channel = (u8)channel;
    m.u.who.here = (u8)here;
    m.u.who.slot = (u8)slot;
    if (here) {
        m.u.who.mark = s->mark;
        m.u.who.role = s->link->ch[s->channel]->role;
        m.u.who.name.p = (const u8 *)s->user;
        m.u.who.name.n = (u16)strlen(s->user);
        u = lk_users_find(&gd.users, s->user, m.u.who.name.n);
        if (u != NULL) {
            m.u.who.full.p = (const u8 *)u->full;
            m.u.who.full.n = (u16)strlen(u->full);
        }
    }
    gd_send(l, &m, NULL);
}

/* Whether others know of him. */
static int known(const GdDoc *g, int slot)
{
    const GdSlot *s = &g->slot[slot];

    return s->link != NULL && s->link->ch[s->channel]->state == GD_C_LIVE;
}

void gd_who_all(const GdDoc *g, int slot)
{
    const GdSlot *s = &g->slot[slot];
    int i;

    for (i = 0; i < DOC_SRV_CLIENTS; i++)
        if (i != slot && known(g, i))
            who(g, i, 1, s->link, s->channel);
}

void gd_who_tell(const GdDoc *g, int slot, int here)
{
    const GdSlot *s;
    int i;

    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        s = &g->slot[i];
        /* Who still waits for OPENED hears of all of them after that. */
        if (i != slot && s->link != NULL &&
            s->link->ch[s->channel]->state != GD_C_WAIT)
            who(g, slot, here, s->link, s->channel);
    }
}

void gd_presence(const GdDoc *g, int slot, const LkMsg *m)
{
    const GdSlot *s;
    LkMsg out = *m;
    int i;

    out.u.presence.slot = (u8)slot;
    for (i = 0; i < DOC_SRV_CLIENTS; i++) {
        s = &g->slot[i];
        if (i == slot || !known(g, i) || s->link->queued > BEHIND)
            continue;                   /* what is dropped is gone */
        out.channel = s->channel;
        gd_send(s->link, &out, NULL);
    }
}
