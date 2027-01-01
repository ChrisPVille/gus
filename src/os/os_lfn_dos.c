/* os_lfn_dos.c -- long file names under DOS: see os_lfn.h. */
#include "os_lfn.h"
#include "guscore.h"
#include <string.h>

/* Places in the find data. */
#define AT_TIME 20
#define AT_SIZE 32
#define AT_NAME 44
#define AT_SHORT 304
#define SHORT_MAX 14

u8 os_lfn_on;
static u8 *data;

/* The functions are documented with '\', and not all take the other. */
static void slashes(char *out, const char *path, char to)
{
    u16 i;

    for (i = 0; path[i] && i < GUS_PATH_MAX - 1; i++)
        out[i] = (char)(path[i] == '/' || path[i] == '\\' ? to : path[i]);
    out[i] = 0;
}

static u16 call(OsLfnRegs *r, u16 ax)
{
    r->ax = ax;
    r->cf = 1;
    os_lfn_int(r);
    if (r->ax == OS_LFN_NONE && r->cf)
        return OS_LFN_NONE;
    return (u16)(!r->cf ? 0 : r->ax != 0 ? r->ax : 1);
}

int os_lfn_volume(int drive)
{
    OsLfnRegs r;
    char root[4], fs[32];

    memset(&r, 0, sizeof r);
    root[0] = (char)('A' + drive - 1);
    root[1] = ':';
    root[2] = '\\';
    root[3] = 0;
    r.ds = root;
    r.es = fs;
    r.cx = sizeof fs;
    /* An older DOS leaves some or all registers as they were, and may not
     * even say that it knows no such function. */
    return call(&r, 0x71A0) == 0 && (r.bx & 0x4000) != 0 && r.cx > 12 &&
        r.cx != sizeof fs;
}

void os_lfn_init(u8 *room, int drive)
{
    data = room;
    os_lfn_on = (u8)os_lfn_volume(drive);
}

u16 os_lfn_path(u16 ax, const char *path)
{
    char p[GUS_PATH_MAX];
    OsLfnRegs r;

    memset(&r, 0, sizeof r);    /* SI = 0: no wildcards */
    slashes(p, path, '\\');
    r.ds = p;
    return call(&r, (u16)(0x7100 | ax >> 8));
}

u16 os_lfn_open(const char *path, u16 access, u16 action, int *fd)
{
    char p[GUS_PATH_MAX];
    OsLfnRegs r;
    u16 e;

    memset(&r, 0, sizeof r);
    slashes(p, path, '\\');
    r.ds = p;
    r.in_si = 1;
    r.bx = access;
    r.dx = action;
    e = call(&r, 0x716C);
    if (e == 0)
        *fd = (int)r.ax;
    return e;
}

u16 os_lfn_rename(const char *from, const char *to)
{
    char a[GUS_PATH_MAX], b[GUS_PATH_MAX];
    OsLfnRegs r;

    memset(&r, 0, sizeof r);
    slashes(a, from, '\\');
    slashes(b, to, '\\');
    r.ds = a;
    r.es = b;
    return call(&r, 0x7156);
}

u16 os_lfn_attr(const char *path, int set, u16 *attr)
{
    char p[GUS_PATH_MAX];
    OsLfnRegs r;
    u16 e;

    memset(&r, 0, sizeof r);
    slashes(p, path, '\\');
    r.ds = p;
    r.bx = (u16)(set ? 1 : 0);
    r.cx = (u16)(set ? *attr : 0);
    e = call(&r, 0x7143);
    if (e == 0 && !set)
        *attr = r.cx;
    return e;
}

/* ---- finding ---- */

static u16 word(u16 at)
{
    return (u16)(data[at] | (u16)data[at + 1] << 8);
}

static void found(OsLfnFound *f)
{
    const char *s = (const char *)data + AT_NAME;

    data[AT_SHORT - 1] = 0;
    data[AT_SHORT + SHORT_MAX - 1] = 0;
    f->attr = word(0);
    f->time = word(AT_TIME);
    f->date = word(AT_TIME + 2);
    f->size = (u32)word(AT_SIZE + 2) << 16 | word(AT_SIZE);
    /* A name that GUS has no room for, or with characters that the code page
     * has not ('?', which cannot be opened): the short one names it, too. */
    if ((strlen(s) >= OS_NAME_MAX || strchr(s, '?') != NULL) &&
        data[AT_SHORT] != 0)
        s = (const char *)data + AT_SHORT;
    f->name = s;
}

u16 os_lfn_first(const char *pattern, u16 attr, u16 *h, OsLfnFound *f)
{
    char p[GUS_PATH_MAX];
    OsLfnRegs r;
    u16 e;

    memset(&r, 0, sizeof r);
    memset(data, 0, OS_LFN_DATA);
    slashes(p, pattern, '\\');
    r.ds = p;
    r.es = data;
    r.cx = attr;
    r.si = 1;                   /* times as DOS has them */
    e = call(&r, 0x714E);
    if (e == 0) {
        *h = r.ax;
        found(f);
    }
    return e;
}

u16 os_lfn_next(u16 h, OsLfnFound *f)
{
    OsLfnRegs r;
    u16 e;

    memset(&r, 0, sizeof r);
    memset(data, 0, OS_LFN_DATA);
    r.es = data;
    r.bx = h;
    r.si = 1;
    e = call(&r, 0x714F);
    if (e == 0)
        found(f);
    return e;
}

void os_lfn_close(u16 h)
{
    OsLfnRegs r;

    memset(&r, 0, sizeof r);
    r.bx = h;
    (void)call(&r, 0x71A1);
}

/* ---- whole paths ---- */

int os_lfn_cwd(char *buf, u16 size, int drive)
{
    OsLfnRegs r;
    char *p = (char *)data;
    u16 e;

    memset(&r, 0, sizeof r);
    memset(data, 0, OS_LFN_DATA);
    r.ds = data;
    r.in_si = 1;
    r.dx = (u16)drive;
    e = call(&r, 0x7147);
    if (e != 0)
        return e == OS_LFN_NONE ? GE_UNSUPPORTED : GE_NOTFOUND;
    if (strlen(p) + 4 > GUS_MIN(size, GUS_PATH_MAX))
        return GE_TOOBIG;
    buf[0] = (char)('A' + drive - 1);
    buf[1] = ':';
    buf[2] = '/';
    slashes(buf + 3, p, '/');
    return GE_OK;
}

/* The long form of p in data; 0 if there is none that GUS can take. */
static int whole(char *p, u16 size)
{
    OsLfnRegs r;
    const char *s = (const char *)data;
    u16 i, n = 0;

    memset(&r, 0, sizeof r);
    memset(data, 0, OS_LFN_DATA);
    r.ds = p;
    r.in_si = 1;
    r.es = data;
    r.cx = 0x8002;              /* long names; a SUBST drive keeps its letter */
    if (call(&r, 0x7160) != 0 || strlen(s) >= size || s[0] == 0 ||
        s[1] != ':')
        return 0;
    for (i = 0; s[i]; i++) {
        n = (u16)(s[i] == '\\' || s[i] == '/' ? 0 : n + 1);
        if (n >= OS_NAME_MAX || s[i] == '?')
            return 0;           /* as found() names it */
    }
    return 1;
}

void os_lfn_whole(char *path, u16 size)
{
    char p[GUS_PATH_MAX];
    char *last;

    size = (u16)GUS_MIN(size, GUS_PATH_MAX);
    if (strchr(path, '~') == NULL)
        return;                 /* no short name of a long one */
    slashes(p, path, '\\');
    if (whole(p, size)) {
        slashes(path, (const char *)data, '/');
        return;
    }
    /* A file that is not there yet: its directory. */
    last = strrchr(p, '\\');
    if (last == NULL || last < p + 3)
        return;
    *last++ = 0;
    if (whole(p, (u16)(size - strlen(last) - 1))) {
        slashes(path, (const char *)data, '/');
        (void)os_path_join(path, size, path, last);
    }
}
