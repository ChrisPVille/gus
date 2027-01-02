/* lkuser.c -- the file with the users of a server (lkauth.h; server.md 2.5). */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "lkauth.h"
#include <string.h>

#define FIELDS 7
#define LINE 192                /* the longest line has 161 characters */
#define BUF 256

/* The fixed texts of the file. On DOS they lie in the code of this file, which is
 * an overlay: a string would be resident. */
enum { T_HEAD, T_SECRET, T_END, T_NEW };
static const char GUS_CODE texts[4][12] = { "%gus users ", "secret ", "%end ", ".new" };

/* Copies one to buf, with its end; returns its length. */
static u16 text(char *buf, int which)
{
    u16 n = 0;

    while ((buf[n] = texts[which][n]) != '\0')
        n++;
    return n;
}

/* If s begins with the text, what follows it; else NULL. */
static const char *after(const char *s, int which)
{
    char t[12];
    u16 n = text(t, which);

    return strncmp(s, t, n) == 0 ? s + n : NULL;
}

static u16 hex_text(char *buf, const u8 *p, u16 n)
{
    u16 i, d;

    for (i = 0; i < 2 * n; i++) {
        d = i & 1 ? p[i >> 1] & 15 : p[i >> 1] >> 4;
        buf[i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    return i;
}

/* The last line, without its end: "%end COUNT CRC". */
static u16 end_text(char *buf, u16 count, u32 crc)
{
    u8 sum[4];
    u16 n = text(buf, T_END);

    gus_put32(sum, crc);
    n = (u16)(n + gus_utoa(count, buf + n));
    buf[n++] = ' ';
    n = (u16)(n + hex_text(buf + n, sum, 4));
    buf[n] = '\0';
    return n;
}

/* ---- the users in memory ---- */

/* The order of the file: by bytes, as unsigned. */
static int name_cmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(u8)*a - (int)(u8)*b;
}

/* The place of a name, or where it would be. */
static u16 place(const LkUsers *us, const char *name, int *found)
{
    u16 lo = 0, hi = us->n, mid;
    int c;

    *found = 0;
    while (lo < hi) {
        mid = (u16)((lo + hi) / 2);
        c = name_cmp(us->u[mid].name, name);
        if (c == 0) {
            *found = 1;
            return mid;
        }
        if (c < 0)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    return lo;
}

LkUser *lk_users_find(const LkUsers *us, const char *name, u16 n)
{
    char key[LK_USER_MAX + 1];
    int found;
    u16 i;

    if (!lk_user_ok((const u8 *)name, n))
        return NULL;
    memcpy(key, name, n);
    key[n] = '\0';
    i = place(us, key, &found);
    return found ? &us->u[i] : NULL;
}

/* Nonzero if the file can hold the full name. */
static int full_ok(const char *s, u16 n)
{
    u16 i;

    if (n > LK_FULL_MAX)
        return 0;
    for (i = 0; i < n; i++)
        if ((u8)s[i] < ' ' || s[i] == 127 || s[i] == ':')
            return 0;
    return 1;
}

/* The length of a string in a field of so many bytes; that if it has no end. */
static u16 length(const char *s, u16 size)
{
    u16 n = 0;

    while (n < size && s[n] != '\0')
        n++;
    return n;
}

static int user_ok(const LkUser *u)
{
    return lk_user_ok((const u8 *)u->name, length(u->name, sizeof u->name)) &&
           full_ok(u->full, length(u->full, sizeof u->full)) &&
           (u->flags & ~(LK_AUTH_CHANGE | LK_AUTH_ADMIN | LK_U_CLOSED)) == 0 &&
           u->form.n > 0 && u->form.n <= LK_ROUNDS_MAX;
}

int lk_users_put(LkUsers *us, const LkUser *u)
{
    int found;
    u16 i;

    if (!user_ok(u))
        return GE_FORMAT;
    i = place(us, u->name, &found);
    if (!found) {
        if (us->n >= us->max)
            return GE_TOOBIG;
        memmove(us->u + i + 1, us->u + i, (us->n - i) * sizeof *us->u);
        us->n++;
    }
    us->u[i] = *u;
    return GE_OK;
}

int lk_users_begin(LkUsers *us, LkUser *room, u16 max)
{
    LkB2s s;
    int rc = lk_fresh(&s, us->secret, LK_SECRET);

    lk_wipe(&s, sizeof s);
    us->u = room;
    us->n = 0;
    us->max = max;
    us->line = 0;
    return rc < 0 ? rc : GE_OK;
}

/* ---- reading ---- */

typedef struct Rd {
    OsFile f;
    u32 crc;                    /* of all lines before this one */
    u16 have, pos;              /* bytes in buf, and how many are taken */
    u16 line;
    u8 buf[BUF];
    char text[LINE];            /* the line, without its end */
} Rd;

static int fill(Rd *r)
{
    i16 k = os_read(r->f, r->buf, sizeof r->buf);

    r->pos = 0;
    r->have = k > 0 ? (u16)k : 0;
    return k < 0 ? k : GE_OK;
}

/* The next line. GE_FORMAT if it is too long, has no end or has control
 * characters in it. */
static int next_line(Rd *r)
{
    u16 n = 0;
    u8 c;
    int rc;

    r->line++;
    for (;;) {
        if (r->pos == r->have) {
            rc = fill(r);
            if (rc != GE_OK)
                return rc;
            if (r->have == 0)
                return GE_FORMAT;
        }
        c = r->buf[r->pos++];
        if (c == '\n')
            break;
        if (c < ' ' || n >= sizeof r->text - 1)
            return GE_FORMAT;
        r->text[n++] = (char)c;
    }
    r->text[n] = '\0';
    return GE_OK;
}

/* Takes the line into the checksum, with its end. */
static void sum_line(Rd *r)
{
    u8 nl = '\n';

    r->crc = gus_crc32(r->crc, (const u8 *)r->text, (u16)strlen(r->text));
    r->crc = gus_crc32(r->crc, &nl, 1);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Exactly n bytes as lower-case hex. */
static int get_hex(const char *s, u8 *p, u16 n)
{
    int a, b;

    if (strlen(s) != (size_t)2 * n)
        return GE_FORMAT;
    for (; n > 0; n--, s += 2) {
        a = hex_digit(s[0]);
        b = hex_digit(s[1]);
        if (a < 0 || b < 0)
            return GE_FORMAT;
        *p++ = (u8)(a << 4 | b);
    }
    return GE_OK;
}

/* A number of 1 to 5 digits and nothing else. */
static int get_number(const char *s, u32 *v)
{
    i32 i;
    int n = (int)strlen(s);

    if (n < 1 || n > 5 || !gus_isdigit((u8)s[0]) || gus_atoi(s, &i) != n)
        return GE_FORMAT;
    *v = (u32)i;
    return GE_OK;
}

static int get_flags(const char *s, u8 *flags)
{
    u8 f = 0;

    if (s[0] != '-' || s[1] != '\0') {
        if (s[0] == '\0')
            return GE_FORMAT;
        for (; *s != '\0'; s++) {
            if (*s == 'a')
                f |= LK_AUTH_ADMIN;
            else if (*s == 'm')
                f |= LK_AUTH_CHANGE;
            else if (*s == 'c')
                f |= LK_U_CLOSED;
            else
                return GE_FORMAT;
        }
    }
    *flags = f;
    return GE_OK;
}

/* Takes a line apart, in its place. */
static int get_user(char *s, LkUser *u)
{
    char *f[FIELDS];
    u32 n;
    u16 i;

    for (i = 0; i < FIELDS; i++) {
        f[i] = s;
        s = strchr(s, ':');
        if ((s == NULL) != (i == FIELDS - 1))
            return GE_FORMAT;
        if (s != NULL)
            *s++ = '\0';
    }
    if (!lk_user_ok((const u8 *)f[0], (u16)strlen(f[0])) || !full_ok(f[1], (u16)strlen(f[1])) ||
        get_hex(f[2], u->form.salt, LK_NUM) != GE_OK || get_number(f[3], &n) != GE_OK ||
        n == 0 || n > LK_ROUNDS_MAX || get_hex(f[4], u->form.sk, LK_KEY) != GE_OK ||
        get_hex(f[5], u->form.vk, LK_KEY) != GE_OK || get_flags(f[6], &u->flags) != GE_OK)
        return GE_FORMAT;
    (void)gus_strlcpy(u->name, f[0], sizeof u->name);
    (void)gus_strlcpy(u->full, f[1], sizeof u->full);
    u->form.n = (u16)n;
    return GE_OK;
}

/* The last line, and nothing behind it. */
static int get_end(Rd *r, u16 count)
{
    char want[32];
    int rc;

    (void)end_text(want, count, r->crc);
    if (strcmp(r->text, want) != 0)
        return GE_FORMAT;
    if (r->pos < r->have)
        return GE_FORMAT;
    rc = fill(r);
    return rc == GE_OK && r->have > 0 ? GE_FORMAT : rc;
}

/* Goes through the file; with take the users and the secret are put into us. */
static int walk(Rd *r, LkUsers *us, int take)
{
    LkUser u;
    char last[LK_USER_MAX + 1];
    const char *rest;
    u8 secret[LK_SECRET];
    u16 count = 0;
    int rc;

    r->crc = 0;
    r->line = r->pos = r->have = 0;
    last[0] = '\0';
    rc = next_line(r);
    if (rc == GE_OK) {
        rest = after(r->text, T_HEAD);
        if (rest == NULL)
            rc = GE_FORMAT;
        else if (rest[0] != '1' || rest[1] != '\0')
            rc = GE_VERSION;
    }
    if (rc == GE_OK) {
        sum_line(r);
        rc = next_line(r);
    }
    if (rc == GE_OK) {
        rest = after(r->text, T_SECRET);
        rc = rest != NULL ? get_hex(rest, secret, LK_SECRET) : GE_FORMAT;
    }
    if (rc == GE_OK)
        sum_line(r);
    while (rc == GE_OK) {
        rc = next_line(r);
        if (rc == GE_OK && r->text[0] == '%') {
            rc = get_end(r, count);
            break;
        }
        if (rc != GE_OK)
            break;
        sum_line(r);
        rc = get_user(r->text, &u);
        /* In order, and so nobody is there twice. */
        if (rc == GE_OK && name_cmp(last, u.name) >= 0)
            rc = GE_FORMAT;
        if (rc == GE_OK && count >= us->max)
            rc = GE_TOOBIG;
        if (rc != GE_OK)
            break;
        memcpy(last, u.name, sizeof last);
        if (take)
            us->u[count] = u;
        count++;
    }
    if (rc == GE_OK && take) {
        memcpy(us->secret, secret, sizeof secret);
        us->n = count;
    }
    lk_wipe(&u, sizeof u);
    lk_wipe(secret, sizeof secret);
    return rc;
}

int lk_users_read(LkUsers *us, const char *path)
{
    Rd r;
    int rc;

    us->line = 0;
    r.f = os_open(path, OS_RD);
    if (r.f < 0)
        return r.f;
    rc = walk(&r, us, 0);
    if (rc == GE_OK && os_seek(r.f, 0, OS_SEEK_SET) != 0)
        rc = GE_IO;
    if (rc == GE_OK) {
        rc = walk(&r, us, 1);
        /* It was good a moment ago: the disk fails. Some are of the old file and
         * some of the new one now. */
        if (rc != GE_OK)
            us->n = 0;
    }
    if (rc == GE_FORMAT)
        us->line = r.line;
    (void)os_close(r.f);
    lk_wipe(&r, sizeof r);
    return rc;
}

/* ---- writing ---- */

typedef struct Wr {
    OsFile f;
    u32 crc;
    u16 n;                      /* characters in text */
    int rc;                     /* the first error */
    char text[LINE];
} Wr;

/* Writes the line that is in text. */
static void put_line(Wr *w)
{
    i16 k;

    if (w->rc != GE_OK)
        return;
    w->text[w->n++] = '\n';
    w->crc = gus_crc32(w->crc, (const u8 *)w->text, w->n);
    k = os_write(w->f, w->text, w->n);
    if (k != (i16)w->n)
        w->rc = k < 0 ? k : GE_IO;
}

static void put_user(Wr *w, const LkUser *u)
{
    char *t = w->text;
    u16 n = gus_strlcpy(t, u->name, LINE);

    t[n++] = ':';
    n = (u16)(n + gus_strlcpy(t + n, u->full, (u16)(LINE - n)));
    t[n++] = ':';
    n = (u16)(n + hex_text(t + n, u->form.salt, LK_NUM));
    t[n++] = ':';
    n = (u16)(n + gus_utoa(u->form.n, t + n));
    t[n++] = ':';
    n = (u16)(n + hex_text(t + n, u->form.sk, LK_KEY));
    t[n++] = ':';
    n = (u16)(n + hex_text(t + n, u->form.vk, LK_KEY));
    t[n++] = ':';
    if (u->flags & LK_AUTH_ADMIN)
        t[n++] = 'a';
    if (u->flags & LK_AUTH_CHANGE)
        t[n++] = 'm';
    if (u->flags & LK_U_CLOSED)
        t[n++] = 'c';
    if (u->flags == 0)
        t[n++] = '-';
    w->n = n;
    put_line(w);
}

/* The new file beside the old: its name with .new in place of an extension. */
static int new_path(char *buf, const char *path)
{
    u16 n = (u16)strlen(path), ext = (u16)strlen(os_path_ext(path));

    if (ext > 0)
        n = (u16)(n - ext - 1);
    if (n + 5 > GUS_PATH_MAX)
        return GE_TOOBIG;
    memcpy(buf, path, n);
    (void)text(buf + n, T_NEW);
    return GE_OK;
}

/* Only its owner may read and write it, before it has its first byte. */
static OsFile create(const char *tmp, const char *path)
{
    OsStat st;
    int rc;

    if (os_stat(path, &st) != GE_OK)
        memset(&st, 0, sizeof st);
    st.perm = 0600;
    /* One that a crash left behind. */
    rc = os_remove(tmp);
    if (rc != GE_OK && rc != GE_NOTFOUND)
        return rc;
    return os_create_like(tmp, &st);
}

int lk_users_write(const LkUsers *us, const char *path)
{
    char tmp[GUS_PATH_MAX];
    Wr w;
    u16 i;
    int rc = new_path(tmp, path);

    /* What could not be read again is not written. */
    for (i = 0; i < us->n && rc == GE_OK; i++)
        if (!user_ok(&us->u[i]) || (i > 0 && name_cmp(us->u[i - 1].name, us->u[i].name) >= 0))
            rc = GE_FORMAT;
    if (rc != GE_OK)
        return rc;
    w.f = create(tmp, path);
    if (w.f < 0)
        return w.f;
    w.rc = GE_OK;
    w.crc = 0;
    w.n = text(w.text, T_HEAD);
    w.text[w.n++] = '1';
    put_line(&w);
    w.n = text(w.text, T_SECRET);
    w.n = (u16)(w.n + hex_text(w.text + w.n, us->secret, LK_SECRET));
    put_line(&w);
    for (i = 0; i < us->n; i++)
        put_user(&w, &us->u[i]);
    w.n = end_text(w.text, us->n, w.crc);
    put_line(&w);
    rc = os_close_sync(w.f);
    if (w.rc != GE_OK)
        rc = w.rc;
    if (rc == GE_OK)
        rc = os_rename(tmp, path);
    if (rc != GE_OK)
        (void)os_remove(tmp);
    lk_wipe(&w, sizeof w);
    return rc;
}
