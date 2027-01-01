/* guscore.c -- byte-stream integers, characters, strings, numbers and
 * formatting. Checksums are in guscrc.c, the calendar and sorting in
 * gusdate.c and gussort.c. See guscore.h. */
#include "guscore.h"
#include <string.h>

/* ---- byte-stream integers ---- */

void gus_put16(u8 *p, u16 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

void gus_put32(u8 *p, u32 v)
{
    gus_put16(p, (u16)(v >> 16));
    gus_put16(p + 2, (u16)v);
}

u16 gus_get16(const u8 *p)
{
    return (u16)(((u16)p[0] << 8) | p[1]);
}

u32 gus_get32(const u8 *p)
{
    return ((u32)gus_get16(p) << 16) | gus_get16(p + 2);
}

int gus_vput(u8 *p, u32 v)
{
    int n = 0;

    while (v >= 0x80) {
        p[n++] = (u8)((u8)v | 0x80);
        v >>= 7;
    }
    p[n++] = (u8)v;
    return n;
}

int gus_vget(const u8 *p, const u8 *end, u32 *v)
{
    u32 r = 0;
    int n, shift = 0;

    for (n = 0; n < 5 && p < end; n++, p++, shift += 7) {
        r |= (u32)(*p & 0x7F) << shift;
        if (!(*p & 0x80)) {
            *v = r;
            return n + 1;
        }
    }
    return 0;
}

int gus_vlen(u32 v)
{
    int n = 1;

    while (v >= 0x80) {
        v >>= 7;
        n++;
    }
    return n;
}

/* ---- characters ---- */

int gus_isupper(int c) { return c >= 'A' && c <= 'Z'; }
int gus_islower(int c) { return c >= 'a' && c <= 'z'; }
int gus_isdigit(int c) { return c >= '0' && c <= '9'; }
int gus_isalpha(int c) { return gus_isupper(c) || gus_islower(c); }
int gus_isalnum(int c) { return gus_isalpha(c) || gus_isdigit(c); }
int gus_isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
int gus_ispunct(int c) { return c > 32 && c < 127 && !gus_isalnum(c); }
int gus_toupper(int c) { return gus_islower(c) ? c - 'a' + 'A' : c; }
int gus_tolower(int c) { return gus_isupper(c) ? c - 'A' + 'a' : c; }

int gus_isxdigit(int c)
{
    return gus_isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* ---- strings ---- */

u16 gus_strlcpy(char *dst, const char *src, u16 size)
{
    u16 len = (u16)strlen(src);
    u16 n;

    if (size > 0) {
        n = len < size ? len : (u16)(size - 1);
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return len;
}

u16 gus_strlcat(char *dst, const char *src, u16 size)
{
    u16 n = 0;

    while (n < size && dst[n])
        n++;
    return (u16)(n + gus_strlcpy(dst + n, src, (u16)(size - n)));
}

int gus_strnicmp(const char *a, const char *b, u16 n)
{
    int ca, cb;

    for (; n > 0; n--, a++, b++) {
        ca = gus_tolower((u8)*a);
        cb = gus_tolower((u8)*b);
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (ca == 0)
            break;
    }
    return 0;
}

int gus_stricmp(const char *a, const char *b)
{
    int ca, cb;

    do {
        ca = gus_tolower((u8)*a++);
        cb = gus_tolower((u8)*b++);
    } while (ca == cb && ca != 0);
    return ca == cb ? 0 : ca < cb ? -1 : 1;
}

const char *gus_strstr(const char *hay, const char *needle, int nocase)
{
    u16 n = (u16)strlen(needle);
    int c, h;

    if (n == 0)
        return hay;
    c = nocase ? gus_tolower((u8)*needle) : (u8)*needle;
    for (; *hay; hay++) {
        h = nocase ? gus_tolower((u8)*hay) : (u8)*hay;
        if (h == c && (nocase ? gus_strnicmp(hay, needle, n)
                              : strncmp(hay, needle, n)) == 0)
            return hay;
    }
    return NULL;
}

/* ---- number conversion ---- */

int gus_utoa(u32 v, char *buf)
{
    char tmp[12];
    int n = 0, len = 0, i;
    u16 w;

    /* Four digits per 32-bit division; the rest is 16-bit arithmetic. */
    while (v > 0xFFFFUL) {
        w = (u16)(v % 10000);
        v /= 10000;
        for (i = 0; i < 4; i++) {
            tmp[n++] = (char)('0' + w % 10);
            w /= 10;
        }
    }
    w = (u16)v;
    do {
        tmp[n++] = (char)('0' + w % 10);
        w /= 10;
    } while (w);
    while (n > 0)
        buf[len++] = tmp[--n];
    buf[len] = '\0';
    return len;
}

int gus_itoa(i32 v, char *buf)
{
    if (v >= 0)
        return gus_utoa((u32)v, buf);
    buf[0] = '-';
    return 1 + gus_utoa((u32)0 - (u32)v, buf + 1);
}

int gus_atoi(const char *s, i32 *v)
{
    const char *p = s;
    const char *digits;
    int neg = 0;
    u32 lim = 0x7FFFFFFFUL, r = 0;
    u16 d;

    if (*p == '-' || *p == '+')
        neg = *p++ == '-';
    if (neg)
        lim++;
    digits = p;
    for (; gus_isdigit((u8)*p); p++) {
        d = (u16)(*p - '0');
        /* 214748364 is lim / 10 for both signs. */
        if (r > 214748364UL || (r * 10 > lim - d))
            r = lim;
        else
            r = r * 10 + d;
    }
    if (p == digits)
        return 0;
    if (!neg)
        *v = (i32)r;
    else
        *v = r ? -(i32)(r - 1) - 1 : 0;
    return (int)(p - s);
}

/* ---- formatting ---- */

typedef struct FmtOut {
    char *to, *end;
    u16 lost;       /* what had no room */
} FmtOut;

/* Whole runs, not characters: the fields of the last line are formatted for
 * every cursor key. */
static void fmt_run(FmtOut *o, const char *s, int n)
{
    char *t = o->to;
    int k = (int)(o->end - t);

    if (k > n)
        k = n;
    o->lost += (u16)(n - k);
    while (k-- > 0)
        *t++ = *s++;
    o->to = t;
}

static void fmt_pad(FmtOut *o, char c, int n)
{
    for (; n > 0; n--)
        if (o->to < o->end)
            *o->to++ = c;
        else
            o->lost++;
}

static int fmt_hex(u32 v, char *buf, int upper)
{
    static const char low[] = "0123456789abcdef";
    static const char up[] = "0123456789ABCDEF";
    const char *digit = upper ? up : low;
    int shift = 28, n = 0;

    while (shift > 0 && ((v >> shift) & 15) == 0)
        shift -= 4;
    for (; shift >= 0; shift -= 4)
        buf[n++] = digit[(int)((v >> shift) & 15)];
    buf[n] = '\0';
    return n;
}

u16 gus_vfmt(char *buf, u16 size, const char *fmt, va_list ap)
{
    FmtOut o;
    char num[16];
    const char *s;
    const char *spec;
    int left, zero, width, is_long, len, i, one = 0;
    u32 u;
    i32 v;

    o.to = o.end = buf;
    if (size > 0)
        o.end += size - 1;
    o.lost = 0;
    for (;; fmt++) {
        for (spec = fmt; *fmt && *fmt != '%'; fmt++)
            ;
        if (fmt != spec)
            fmt_run(&o, spec, (int)(fmt - spec));
        if (!*fmt)
            break;
        spec = fmt++;
        if (*fmt == '{') {
            for (i = one; *++fmt && *fmt != '}';)
                if (*fmt == '|')
                    i = !one;
                else if (i)
                    fmt_run(&o, fmt, 1);
            if (!*fmt)
                fmt--;
            continue;
        }
        left = zero = width = is_long = 0;
        for (; *fmt == '-' || *fmt == '0'; fmt++) {
            if (*fmt == '-')
                left = 1;
            else
                zero = 1;
        }
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                left = 1;
                width = -width;
            }
            fmt++;
        } else {
            for (; gus_isdigit((u8)*fmt); fmt++)
                if (width < 1000)
                    width = width * 10 + (*fmt - '0');
        }
        if (*fmt == 'l') {
            is_long = 1;
            fmt++;
        }
        s = num;
        switch (*fmt) {
        case 'd':
            v = is_long ? (i32)va_arg(ap, long) : (i32)va_arg(ap, int);
            one = v == 1;
            len = gus_itoa(v, num);
            break;
        case 'u':
        case 'x':
        case 'X':
            u = is_long ? (u32)va_arg(ap, unsigned long)
                        : (u32)va_arg(ap, unsigned int);
            one = u == 1;
            len = *fmt == 'u' ? gus_utoa(u, num)
                              : fmt_hex(u, num, *fmt == 'X');
            break;
        case 'c':
            num[0] = (char)va_arg(ap, int);
            len = 1;
            zero = 0;
            break;
        case 's':
            s = va_arg(ap, const char *);
            if (s == NULL)
                s = "";
            len = (int)strlen(s);
            zero = 0;
            break;
        case '%':
            num[0] = '%';
            len = 1;
            width = 0;
            break;
        default:
            /* Unknown: show the text of the conversion itself. */
            fmt_run(&o, spec, (int)(fmt - spec) + (*fmt != 0));
            if (!*fmt)
                fmt--;
            continue;
        }
        if (left) {
            zero = 0;
        } else if (zero) {
            if (*s == '-') {
                fmt_run(&o, s++, 1);
                len--;
                width--;
            }
            fmt_pad(&o, '0', width - len);
        } else {
            fmt_pad(&o, ' ', width - len);
        }
        fmt_run(&o, s, len);
        if (left)
            fmt_pad(&o, ' ', width - len);
    }
    if (size > 0)
        *o.to = '\0';
    return (u16)((u16)(o.to - buf) + o.lost);
}

u16 gus_fmt(char *buf, u16 size, const char *fmt, ...)
{
    va_list ap;
    u16 n;

    va_start(ap, fmt);
    n = gus_vfmt(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
