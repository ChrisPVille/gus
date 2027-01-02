/* os_net_unix.c -- connections to other programs and machines: Unix sockets, TCP
 * and a serial line (NetBSD on the CMMC-68 and the Linux build host). See gusos.h.
 *
 * An OsNet is a descriptor. That of a serial line is a copy of the one that
 * os_ser_unix.c has, so that who listens on a line and the connection that came
 * over it are two; the bytes go through os_ser_read() and os_ser_write().
 *
 * The time of a wait is that of poll(), which the rigs hold (tests/gate/g2shim.c). */
#include "gusos.h"
#include "guscore.h"

#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#define WAITING 8               /* connections nobody has accepted yet */

static OsNet ser_at = -1;       /* who listens on the serial line */
static OsNet ser_link = -1;     /* the connection over it */

typedef struct Addr {
    int family;                 /* AF_UNIX, AF_INET; AF_UNSPEC: a serial line */
    socklen_t len;
    union {
        struct sockaddr any;
        struct sockaddr_un un;
        struct sockaddr_in in;
    } sa;
    char dev[64];
    u32 baud;
} Addr;

static int net_error(int e)
{
    switch (e) {
    case ENOENT:
    case ENOTDIR:
    case ENOTSOCK:              /* NetBSD: the path of a file */
    case EADDRNOTAVAIL:
    case ECONNREFUSED:
    case EHOSTUNREACH:
    case EHOSTDOWN:
    case ENETUNREACH:
    case ENETDOWN:
    case ETIMEDOUT:
        return GE_NOTFOUND;
    case EACCES:
    case EPERM:
    case EROFS:
        return GE_PERM;
    case EADDRINUSE:
        return GE_LOCKED;
    case EAGAIN:                /* Linux: too many wait to be accepted */
        return GE_BUSY;
    case EMFILE:
    case ENFILE:
    case ENOBUFS:
    case ENOMEM:
        return GE_NOMEM;
    case ENOSPC:
        return GE_FULL;
    case EAFNOSUPPORT:
    case EPROTONOSUPPORT:
        return GE_UNSUPPORTED;
    default:
        return GE_IO;
    }
}

/* The number s, all of it, from 1 to max. 0: it is none. */
static u32 number(const char *s, u32 max)
{
    u32 n = 0;

    for (; *s >= '0' && *s <= '9' && n <= max; s++)
        n = n * 10 + (u32)(*s - '0');
    return *s || n > max ? 0 : n;
}

static int parse(Addr *a, const char *s)
{
    char host[INET_ADDRSTRLEN];
    const char *colon;
    size_t n;
    u32 port = OS_NET_PORT;

    memset(a, 0, sizeof *a);
    if (strncmp(s, "unix:", 5) == 0) {
        s += 5;
        if (*s == 0)
            return GE_RANGE;
        if (strlen(s) >= sizeof a->sa.un.sun_path)
            return GE_TOOBIG;
        a->family = a->sa.un.sun_family = AF_UNIX;
        strcpy(a->sa.un.sun_path, s);
        a->len = sizeof a->sa.un;
        return GE_OK;
    }
    if (strncmp(s, "tcp:", 4) == 0) {
        s += 4;
        n = strcspn(s, ":");
        if (n >= sizeof host)
            return GE_RANGE;
        memcpy(host, s, n);
        host[n] = 0;
        if (s[n])
            port = number(s + n + 1, 65535UL);
        a->family = a->sa.in.sin_family = AF_INET;
        a->sa.in.sin_port = htons((u16)port);
        a->len = sizeof a->sa.in;
        return port != 0 && inet_pton(AF_INET, host, &a->sa.in.sin_addr) == 1
                   ? GE_OK : GE_RANGE;
    }
    if (strncmp(s, "tty:", 4) == 0) {
        s += 4;
        colon = strrchr(s, ':');
        if (colon == NULL || colon == s)
            return GE_RANGE;
        n = (size_t)(colon - s);
        if (n >= sizeof a->dev)
            return GE_TOOBIG;
        memcpy(a->dev, s, n);
        a->family = AF_UNSPEC;
        a->baud = number(colon + 1, 115200UL);
        return a->baud ? GE_OK : GE_RANGE;
    }
    return GE_UNSUPPORTED;
}

/* Every descriptor here: no call waits, and no program that is started has it. */
static void prepare(int fd)
{
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

static int new_socket(const Addr *a)
{
    const int fd = socket(a->family, SOCK_STREAM, 0);

    if (fd >= 0)
        prepare(fd);
    return fd;
}

/* A frame is small and somebody waits for it: TCP is not to gather them. */
static void no_delay(int fd)
{
    const int on = 1;

    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
}

/* Removes the name of a socket on which nobody listens any more: its program was
 * killed. GE_LOCKED if somebody does, GE_EXISTS if it is no socket. */
static int remove_stale(const Addr *a)
{
    struct stat sb;
    int fd, r, e;

    if (lstat(a->sa.un.sun_path, &sb) != 0)
        return errno == ENOENT ? GE_OK : net_error(errno);
    if (!S_ISSOCK(sb.st_mode))
        return GE_EXISTS;
    fd = new_socket(a);
    if (fd < 0)
        return net_error(errno);
    r = connect(fd, &a->sa.any, a->len);
    e = errno;
    close(fd);
    if (r == 0 || e != ECONNREFUSED)
        return r != 0 && (e == EACCES || e == EPERM) ? GE_PERM : GE_LOCKED;
    return unlink(a->sa.un.sun_path) == 0 || errno == ENOENT
               ? GE_OK : net_error(errno);
}

/* Opens the line for a connection, or to listen. Returns a copy of its
 * descriptor. */
static OsNet ser_open(const Addr *a)
{
    OsSerSet set;
    OsSerInfo info;
    int r, fd;

    set.baud = a->baud;
    set.bits = 8;
    set.parity = 'N';
    set.stop = 1;
    set.flow = 0;
    r = os_ser_open(a->dev, &set, NULL, 0);
    if (r != GE_OK)
        return r;
    /* RTS and CTS where the cable has them: without the wire CTS is off, and
     * nothing would ever be sent. */
    os_ser_info(&info);
    if (info.cts) {
        set.flow = OS_SER_RTS;
        if (os_ser_set(&set) != GE_OK) {
            set.flow = 0;
            os_ser_set(&set);
        }
    }
    fd = fcntl(os_ser_fd(), F_DUPFD_CLOEXEC, 0);
    if (fd < 0) {
        r = net_error(errno);
        os_ser_close();
        return r;
    }
    return fd;
}

OsNet os_net_listen(const char *addr)
{
    const int on = 1;
    Addr a;
    int fd, r = parse(&a, addr);

    if (r != GE_OK)
        return r;
    if (a.family == AF_UNSPEC) {
        fd = ser_open(&a);
        if (fd >= 0)
            ser_at = fd;
        return fd;
    }
    fd = new_socket(&a);
    if (fd < 0)
        return net_error(errno);
    if (a.family == AF_INET)    /* connections that have ended are no obstacle */
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    r = bind(fd, &a.sa.any, a.len);
    if (r != 0 && errno == EADDRINUSE && a.family == AF_UNIX) {
        r = remove_stale(&a);
        if (r != GE_OK) {
            close(fd);
            return r;
        }
        r = bind(fd, &a.sa.any, a.len);
    }
    if (r == 0 && a.family == AF_UNIX)
        r = chmod(a.sa.un.sun_path, 0666);
    if (r == 0)
        r = listen(fd, WAITING);
    if (r != 0) {
        r = net_error(errno);
        close(fd);
        return r;
    }
    return fd;
}

/* The serial line has no connections: one begins with the first byte. */
static OsNet ser_accept(void)
{
    struct pollfd pf;
    int k;

    if (ser_link >= 0)
        return GE_NOTFOUND;
    pf.fd = ser_at;
    pf.events = POLLIN;
    pf.revents = 0;
    if (poll(&pf, 1, 0) <= 0)
        return GE_NOTFOUND;
    if (ioctl(ser_at, FIONREAD, &k) != 0 || k <= 0)
        return GE_EOF;          /* something is there, but no byte: the end */
    ser_link = fcntl(ser_at, F_DUPFD_CLOEXEC, 0);
    return ser_link >= 0 ? ser_link : net_error(errno);
}

OsNet os_net_accept(OsNet at)
{
    int fd;

    if (at < 0)
        return GE_IO;
    if (at == ser_at)
        return ser_accept();
    fd = accept(at, NULL, NULL);
    if (fd < 0)
        switch (errno) {
        case EMFILE:
        case ENFILE:
        case ENOBUFS:
        case ENOMEM:
            return GE_NOMEM;
        case EBADF:
        case EINVAL:
        case ENOTSOCK:
        case EOPNOTSUPP:
            return GE_IO;
        default:                /* nobody, or he has gone again */
            return GE_NOTFOUND;
        }
    prepare(fd);
    no_delay(fd);               /* a Unix socket refuses that: no harm */
    return fd;
}

OsNet os_net_connect(const char *addr)
{
    Addr a;
    int fd, r = parse(&a, addr);

    if (r != GE_OK)
        return r;
    if (a.family == AF_UNSPEC) {
        fd = ser_open(&a);
        if (fd >= 0)
            ser_link = fd;
        return fd;
    }
    fd = new_socket(&a);
    if (fd < 0)
        return net_error(errno);
    if (a.family == AF_INET)
        no_delay(fd);
    /* After a signal it goes on by itself, as with EINPROGRESS. */
    if (connect(fd, &a.sa.any, a.len) != 0 && errno != EINPROGRESS &&
        errno != EINTR) {
        r = net_error(errno);
        close(fd);
        return r;
    }
    return fd;
}

/* What an error of read or write means: 0 if it may go better later. */
static i16 moved(int e)
{
    switch (e) {
    case EAGAIN:
#if EWOULDBLOCK != EAGAIN
    case EWOULDBLOCK:
#endif
    case EINTR:
    case ENOBUFS:
    case ENOMEM:
        return 0;
    default:
        return (i16)(net_error(e) == GE_NOTFOUND ? GE_NOTFOUND : GE_EOF);
    }
}

i16 os_net_read(OsNet net, u8 *buf, u16 n)
{
    ssize_t r;

    if (net < 0)
        return GE_EOF;
    if (n == 0)
        return 0;
    if (net == ser_link)
        return os_ser_read(buf, n);
    r = recv(net, buf, n > 32767 ? 32767 : n, 0);
    return (i16)(r > 0 ? r : r == 0 ? GE_EOF : moved(errno));
}

i16 os_net_write(OsNet net, const u8 *buf, u16 n)
{
    socklen_t len = sizeof(int);
    int e, why = 0;
    ssize_t r;

    if (net < 0)
        return GE_EOF;
    if (n == 0)
        return 0;
    if (net == ser_link)
        return os_ser_write(buf, n);
    r = send(net, buf, n > 32767 ? 32767 : n, MSG_NOSIGNAL);
    if (r >= 0)
        return (i16)r;
    e = errno;
    if (e == ENOTCONN)          /* NetBSD while it connects; Linux: EAGAIN */
        return 0;
    /* NetBSD gives EPIPE also when the connection was refused, and keeps the
     * reason. */
    if (e == EPIPE && getsockopt(net, SOL_SOCKET, SO_ERROR, &why, &len) == 0 &&
        why != 0)
        e = why;
    return moved(e);
}

void os_net_close(OsNet net)
{
    Addr a;
    socklen_t len = sizeof a.sa.un;
    socklen_t on_len = sizeof(int);
    int on = 0, named;

    if (net < 0)
        return;
    if (net == ser_at || net == ser_link) {
        close(net);
        if (net == ser_at)
            ser_at = -1;
        else
            ser_link = -1;
        if (ser_at < 0 && ser_link < 0)
            os_ser_close();
        return;
    }
    /* Who listened on a Unix socket takes its name away, unless somebody else
     * listens under it by now. An accepted connection has the same name. */
    memset(&a, 0, sizeof a);
    a.family = AF_UNIX;
    a.len = sizeof a.sa.un;
    named = getsockopt(net, SOL_SOCKET, SO_ACCEPTCONN, &on, &on_len) == 0 &&
            on && getsockname(net, &a.sa.any, &len) == 0 &&
            a.sa.any.sa_family == AF_UNIX &&
            memchr(a.sa.un.sun_path, 0, sizeof a.sa.un.sun_path) != NULL;
    close(net);
    if (named)
        remove_stale(&a);
}

int os_net_fd(OsNet net)
{
    return net;
}

int os_net_wait(OsNetWait *w, u16 n, u32 timeout_ms)
{
    struct pollfd pf[OS_NET_WAITS];
    int i, k;

    if (n > OS_NET_WAITS)
        return GE_TOOBIG;
    for (i = 0; i < n; i++) {
        w[i].got = 0;
        /* poll() tells of an end even to who wants nothing, and what comes over
         * the serial line while a connection has it is for that one. */
        pf[i].fd = w[i].want == 0 || (w[i].net == ser_at && ser_link >= 0)
                       ? -1 : w[i].net;
        pf[i].events = (short)((w[i].want & OS_NET_READ ? POLLIN : 0) |
                               (w[i].want & OS_NET_WRITE ? POLLOUT : 0));
        pf[i].revents = 0;
    }
    k = poll(pf, (nfds_t)n, timeout_ms == OS_NET_EVER ? -1 :
             (int)GUS_MIN(timeout_ms, 0x7FFFFFFFUL));
    if (k < 0)
        return errno == EINTR ? 0 : net_error(errno);
    for (i = 0; i < n; i++) {
        if (pf[i].revents & (POLLERR | POLLHUP | POLLNVAL))
            w[i].got = w[i].want;       /* reading or writing tells the error */
        if (pf[i].revents & POLLIN)
            w[i].got |= OS_NET_READ;
        if (pf[i].revents & POLLOUT)
            w[i].got |= OS_NET_WRITE;
    }
    return k;
}
