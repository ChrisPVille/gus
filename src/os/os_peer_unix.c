/* os_peer_unix.c -- whose program is at the other end of a Unix socket. See gusos.h.
 * A file of its own for the server: getpwuid() brings the name service switch into
 * a static program, and the clients do without. */
#define _GNU_SOURCE             /* struct ucred */
#include "gusos.h"
#include "guscore.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The name of an account, in buf or in what belongs to the system. */
static const char *account(uid_t u, char *buf, int size)
{
    const struct passwd *pw = getpwuid(u);
#ifdef __NetBSD__
    FILE *f;
    char *p, *q, *end;
    int whole = 1, was;

    /* The system image in the MRAM of the CMMC-68 has no /etc/pwd.db, which the
     * library reads, only master.passwd, which everybody may read there: its own
     * programs look there (libhack of the port), and so does this. */
    if (pw == NULL && access("/etc/pwd.db", F_OK) != 0 &&
        (f = fopen("/etc/master.passwd", "re")) != NULL) {
        while (fgets(buf, size, f) != NULL) {
            was = whole;                /* at the start of a line */
            whole = strchr(buf, '\n') != NULL;
            p = strchr(buf, ':');
            if (!was || p == NULL || p == buf ||
                (q = strchr(p + 1, ':')) == NULL || q[1] < '0' || q[1] > '9')
                continue;
            if (strtoul(q + 1, &end, 10) == (unsigned long)u && *end == ':') {
                *p = 0;
                fclose(f);
                return buf;
            }
        }
        fclose(f);
    }
#endif
    (void)buf;
    (void)size;
    return pw != NULL ? pw->pw_name : NULL;
}

int os_net_peer(OsNet net, u32 *uid, char *name, u16 size)
{
    struct sockaddr_storage sa;
    socklen_t len = sizeof sa;
    socklen_t on_len = sizeof(int);
    char line[256];
    const char *s;
    uid_t u;
    int on = 0;

    if (size > 0)
        name[0] = 0;
    /* Linux has an answer for every socket, if only a wrong one: for who
     * listens it is he himself. */
    memset(&sa, 0, sizeof sa);
    if (net < 0 || getsockname(net, (struct sockaddr *)&sa, &len) != 0 ||
        sa.ss_family != AF_UNIX ||
        getsockopt(net, SOL_SOCKET, SO_ACCEPTCONN, &on, &on_len) != 0 || on)
        return GE_UNSUPPORTED;
#ifdef SO_PEERCRED
    {
        struct ucred c;

        len = sizeof c;
        if (getsockopt(net, SOL_SOCKET, SO_PEERCRED, &c, &len) != 0)
            return GE_IO;
        u = c.uid;
    }
#else
    {
        gid_t g;

        if (getpeereid(net, &u, &g) != 0)
            return GE_IO;
    }
#endif
    if (u == (uid_t)-1)
        return GE_IO;
    *uid = (u32)u;
    s = account(u, line, sizeof line);
    if (s == NULL)
        return GE_NOTFOUND;
    if (strlen(s) >= size)
        return GE_TOOBIG;
    strcpy(name, s);
    return GE_OK;
}
