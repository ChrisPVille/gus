/* gdrule.c -- what is allowed over which link, for the kinds of messages that change
 * the users or the server (docs/phase3/server.md, 2.5 and 4.8). Nothing else decides
 * that; tests/unit/t_gusd.c goes through all cases. */
#include "gusd.h"

int gd_may(int kind, int local, u32 uid, u32 own, int in, int flags)
{
    switch (kind) {
    case LK_PASSWORD:
        /* Nobody's password is changed over any link, be it the socket of this machine
         * (owner, 2027-01-02); `gusd passwd` does it. */
        return GE_UNSUPPORTED;
    case LK_ADMIN:
        if (!local)
            return GE_PERM;
        if (uid == 0 || uid == own || (in && (flags & LK_AUTH_ADMIN)))
            return GE_OK;
        return GE_PERM;
    }
    return in ? GE_OK : GE_PERM;
}
