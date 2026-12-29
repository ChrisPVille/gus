/* recval.c -- values: numbers and dates as text, sort keys, tests. */
#include "rec_int.h"
#include <string.h>

/* ================= numbers ================= */

/* n digits at p, -1 if they are not. */
static int digits(const u8 *p, int n)
{
    int v = 0;

    for (; n > 0; n--, p++) {
        if ((u8)(*p - '0') > 9)
            return -1;
        v = v * 10 + (*p - '0');
    }
    return v;
}

static int read_date(const u8 *p, u16 n, i32 *v)
{
    int y, m, d;

    if (n < 10 || p[4] != '-' || p[7] != '-')
        return 0;
    y = digits(p, 4);
    m = digits(p + 5, 2);
    d = digits(p + 8, 2);
    if (y < 0 || d < 1 || d > gus_days_in_month(y, m))
        return 0;
    *v = gus_days_from_civil(y, m, d);
    return 1;
}

static int read_time(const u8 *p, u16 n, i32 *v)
{
    int h, m;

    if (n != 5 || p[2] != ':')
        return 0;
    h = digits(p, 2);
    m = digits(p + 3, 2);
    if (h < 0 || h > 23 || m < 0 || m > 59)
        return 0;
    *v = h * 60 + m;
    return 1;
}

/* Place of a word in a list a|b|c, -1 if it is not there. */
static int place_in(const char *args, const u8 *p, u16 n)
{
    u16 k;
    int i;

    for (i = 0; *args; i++) {
        for (k = 0; args[k] && args[k] != '|'; k++)
            ;
        if (k == n && gus_strnicmp(args, (const char *)p, n) == 0)
            return i;
        args += k + (args[k] == '|');
    }
    return -1;
}

int rec_num_of(int type, const char *args, const u8 *p, u16 n, i32 *v)
{
    char buf[16];
    i32 day, min = 0;

    *v = 0;
    if (n == 0)
        return 0;
    switch (type) {
    case REC_T_DATE:
        return n == 10 && read_date(p, n, v);
    case REC_T_TIME:
        return read_time(p, n, v);
    case REC_T_STAMP:
        if (!read_date(p, n, &day) ||
            (n > 10 && (p[10] != ' ' ||
                        !read_time(p + 11, (u16)(n - 11), &min))))
            return 0;
        *v = day * 1440 + min;
        return 1;
    case REC_T_CHOICE:
        *v = place_in(args, p, n);
        if (*v < 0)
            *v = 0;
        else
            return 1;
        return 0;
    case REC_T_INT:
    case REC_T_BOOL:
    case REC_T_REF:
        if (n >= sizeof buf && type != REC_T_REF)
            return 0;
        n = (u16)GUS_MIN(n, sizeof buf - 1);
        memcpy(buf, p, n);
        buf[n] = 0;
        n = (u16)gus_atoi(buf, v);
        return n > 0 && (buf[n] == 0 || (type == REC_T_REF &&
                                         buf[n] == ' '));
    }
    return 0;
}

int rec_num_parse(int type, const char *args, const char *text, i32 *v)
{
    return rec_num_of(type, args, (const u8 *)text, (u16)strlen(text), v);
}

void rec_num_text(int type, const char *args, i32 v, char *buf, u16 size)
{
    GusDate d;
    i32 day = v, min = v;
    int y, m, dd;
    u16 n = 0;

    if (type == REC_T_STAMP) {
        day = (v >= 0 ? v : v - 1439) / 1440;
        min = v - day * 1440;
    }
    buf[0] = 0;
    if (type == REC_T_DATE || type == REC_T_STAMP) {
        gus_civil_from_days(day, &y, &m, &dd);
        if (y < 0 || y > 9999)
            return;
        n = gus_fmt(buf, size, "%04d-%02d-%02d", y, m, dd);
        if (type == REC_T_DATE || n + 1U >= size)
            return;
        buf[n++] = ' ';
    }
    memset(&d, 0, sizeof d);
    switch (type) {
    case REC_T_TIME:
    case REC_T_STAMP:
        gus_fmt(buf + n, (u16)(size - n), "%02d:%02d", (int)(min / 60),
                (int)(min % 60));
        break;
    case REC_T_CHOICE:
        for (; v > 0 && *args; args++)
            v -= *args == '|';
        for (; args[n] && args[n] != '|' && n + 1U < size; n++)
            buf[n] = args[n];
        buf[n] = 0;
        break;
    case REC_T_BOOL:
        gus_strlcpy(buf, v ? "1" : "", size);
        break;
    default:
        gus_fmt(buf, size, "%ld", (long)v);
        break;
    }
}

/* ================= what users type ================= */

/* Up to three numbers separated by one other character; returns how many, 0
 * if there is anything else. */
static int numbers(const char *s, int sep, i32 *v)
{
    int n = 0, k;

    for (; n < 3; s++) {
        if (!gus_isdigit((u8)*s))
            return 0;
        k = gus_atoi(s, &v[n++]);
        s += k;
        if (*s == 0)
            return n;
        if (*s != sep)
            return 0;
    }
    return 0;
}

static int typed_date(const char *s, i32 today, i32 *day)
{
    i32 v[3];
    int n, y, m, d;

    if (gus_stricmp(s, "today") == 0 || gus_stricmp(s, "tomorrow") == 0) {
        *day = today + (s[2] == 'm' || s[2] == 'M');
        return 1;
    }
    if (*s == '+') {
        n = gus_atoi(s + 1, v);
        *day = today + v[0];
        return gus_isdigit((u8)s[1]) && s[n + 1] == 0 && v[0] < 100000L;
    }
    n = numbers(s, '-', v);
    if (n < 2)
        return 0;
    if (n == 2) {
        gus_civil_from_days(today, &y, &m, &d);
        v[2] = v[1];
        v[1] = v[0];
        v[0] = y;
    }
    if (v[0] < 1 || v[0] > 9999 || v[1] < 1 || v[1] > 12 || v[2] < 1 ||
        v[2] > gus_days_in_month((int)v[0], (int)v[1]))
        return 0;
    *day = gus_days_from_civil((int)v[0], (int)v[1], (int)v[2]);
    return 1;
}

static int typed_time(const char *s, i32 *min)
{
    i32 v[3];
    int n = numbers(s, ':', v);

    if (n == 1) {                       /* 905, 1330 or 9 */
        v[1] = v[0] >= 100 ? v[0] % 100 : 0;
        v[0] = v[0] >= 100 ? v[0] / 100 : v[0];
    } else if (n != 2) {
        return 0;
    }
    *min = v[0] * 60 + v[1];
    return v[0] < 24 && v[1] < 60;
}

/* "a , b,,c" -> "a,b,c" */
static void tidy_tags(const char *s, char *out, u16 size)
{
    u16 n = 0, k;

    while (*s) {
        while (*s == ' ' || *s == ',')
            s++;
        for (k = 0; s[k] && s[k] != ','; k++)
            ;
        while (k > 0 && s[k - 1] == ' ')
            k--;
        if (k > 0 && n + k + 2U < size) {
            if (n > 0)
                out[n++] = ',';
            memmove(out + n, s, k);
            n = (u16)(n + k);
        }
        for (s += k; *s && *s != ','; s++)
            ;
    }
    out[n] = 0;
}

int rec_check(const RecField *f, const char *text, i32 today, char *out,
              u16 size)
{
    char buf[28], *sep;
    i32 v = 0, min = 0;
    int ok;

    switch (f->type) {
    case REC_T_TEXT:
    case REC_T_MEMO:
    case REC_T_REF:
        if (out != text)
            gus_strlcpy(out, text, size);
        return GE_OK;
    case REC_T_TAGS:
        tidy_tags(text, out, size);
        return GE_OK;
    }
    while (*text == ' ')
        text++;
    if (gus_strlcpy(buf, text, sizeof buf) >= sizeof buf)
        return GE_FORMAT;
    for (ok = (int)strlen(buf); ok > 0 && buf[ok - 1] == ' '; )
        buf[--ok] = 0;
    if (ok == 0) {
        out[0] = 0;
        return GE_OK;
    }
    switch (f->type) {
    case REC_T_DATE:
        ok = typed_date(buf, today, &v);
        break;
    case REC_T_TIME:
        ok = typed_time(buf, &v);
        break;
    case REC_T_STAMP:
        sep = strchr(buf, ' ');
        if (sep != NULL)
            *sep = 0;
        ok = typed_date(buf, today, &v) &&
            (sep == NULL || typed_time(sep + 1, &min));
        if (ok && sep == NULL) {        /* a day without a time */
            rec_num_text(REC_T_DATE, "", v, out, size);
            return GE_OK;
        }
        v = v * 1440 + min;
        break;
    default:
        ok = rec_num_parse(f->type, f->args, buf, &v);
        break;
    }
    if (!ok)
        return GE_FORMAT;
    rec_num_text(f->type, f->args, v, out, size);
    return GE_OK;
}

/* ================= sort keys ================= */

#define KEY_TEXT 40U            /* bytes of a text that count */
#define KEY_EMPTY 0xFFFFFFFFUL

#ifdef GUS_DOS
#define FOLD(c) REC_FOLD(c)     /* 256 bytes are worth more there */
#else
/* REC_FOLD as a table: takes half as long on the 68010. */
static const u8 fold[256] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37,
    38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
    56, 57, 58, 59, 60, 61, 62, 63, 64, 97, 98, 99, 100, 101, 102, 103, 104,
    105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118,
    119, 120, 121, 122, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116,
    117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130,
    131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144,
    145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158,
    159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172,
    173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186,
    187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200,
    201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214,
    215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228,
    229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242,
    243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255
};
#define FOLD(c) fold[(u8)(c)]
#endif

/* Word w of the letters p[0 .. n-1], filled up with zeros. */
static u32 text_word(const u8 *p, u16 n, u16 w)
{
    u16 hi, lo = 0;

    w = (u16)(w * 4);
    if (w >= n)
        return 0;
    p += w;
    n = (u16)(n - w);
    hi = (u16)(FOLD(p[0]) << 8);
    if (n > 1)
        hi |= FOLD(p[1]);
    if (n > 2)
        lo = (u16)(FOLD(p[2]) << 8);
    if (n > 3)
        lo |= FOLD(p[3]);
    return (u32)hi << 16 | lo;
}

/* The digits of a date or time, eight to a word. */
static u32 digit_word(const u8 *p, u16 n, u16 w)
{
    u32 v = 0;
    u16 k = 0;

    w = (u16)(w * 8);
    for (; n > 0 && k < w + 8U; n--, p++) {
        if ((u8)(*p - '0') > 9)
            continue;
        if (k++ >= w)
            v = v << 4 | (u32)(*p - '0');
    }
    for (; k < w + 8U; k++)
        v <<= 4;
    return v;
}

/* How many words a value of n > 0 bytes has in a key. */
static u16 words_of(const RecField *f, u16 n)
{
    switch (f->type) {
    case REC_T_INT:
    case REC_T_BOOL:
    case REC_T_CHOICE:
        return 1;
    case REC_T_DATE:
    case REC_T_TIME:
    case REC_T_STAMP:
        return 2;
    default:
        return (u16)(GUS_MIN(n, KEY_TEXT) / 4 + 1);
    }
}

/* Word w of them. */
static u32 value_word(const RecField *f, const u8 *p, u16 n, u16 w)
{
    i32 num;

    switch (f->type) {
    case REC_T_INT:
    case REC_T_BOOL:
    case REC_T_CHOICE:
        return rec_num_of(f->type, f->args, p, n, &num)
            ? (u32)num + 0x80000000UL : KEY_EMPTY - 1;
    case REC_T_DATE:
    case REC_T_TIME:
    case REC_T_STAMP:
        return digit_word(p, n, w);
    default:
        return text_word(p, (u16)GUS_MIN(n, KEY_TEXT), w);
    }
}

void rec_key_words(const RecSet *s, const RecSort *o, RecNo no, u16 w,
                   u32 *out, u16 count, u32 last)
{
    const RecField *f;
    const u8 *rec, *p, *end;
    u16 len, n, i, words;
    int at = 0;                         /* p is column `at` */
    u32 v;
    MemH h;

    p = rec = rec_lock(s, no, &len, &h);
    end = rec + len;
    for (i = 0; i < o->n && count > 0; i++) {
        f = &s->field[o->field[i]];
        if ((int)o->field[i] < at) {
            p = rec;
            at = 0;
        }
        p = rec_col(p, end, (int)o->field[i] - at, &n);
        at = (int)o->field[i];
        words = (u16)(n == 0 ? 1 : words_of(f, n));
        if (w >= words) {
            w = (u16)(w - words);
            continue;
        }
        for (; w < words && count > 0; w++, count--) {
            v = KEY_EMPTY;
            if (n != 0) {
                v = value_word(f, p, n, w);
                if (o->desc >> i & 1)
                    v = ~v;
            }
            *out++ = v;
        }
        w = 0;
    }
    mem_unlock(h);
    if (count > 0)
        *out++ = last ? last : rec_id(s, no);   /* nothing follows it */
    for (; count > 1; count--)
        *out++ = 0;
}

#define AT_ONCE 4               /* words */

int rec_cmp(const RecSet *s, const RecSort *o, RecNo a, RecNo b)
{
    u32 x[AT_ONCE], y[AT_ONCE];
    u16 w, i;

    if (a == b)
        return 0;
    for (w = 0; ; w += AT_ONCE) {
        rec_key_words(s, o, a, w, x, AT_ONCE, 0);
        rec_key_words(s, o, b, w, y, AT_ONCE, 0);
        for (i = 0; i < AT_ONCE; i++)
            if (x[i] != y[i])
                return x[i] < y[i] ? -1 : 1;
    }
}

/* Whether a value ends at p, where there is a byte of REC_ENDS. */
static int is_end(const u8 *p)
{
    return *p == '\t' || *p == '\n' || (*p == '\r' && p[1] == '\n');
}

/* Stamps where one has a time and the other, all day, has none: that one
 * counts as midnight. As rec_in_line(); -1 also if one has another form. */
static int mixed_stamps(const u8 *a, const u8 *b)
{
    const u8 *timed = REC_ENDS(a[10]) ? b : a;
    u16 n;
    int d;

    for (n = 10; n < 16; n++)
        if (n == 10 ? timed[n] != ' ' : n == 13 ? timed[n] != ':'
            : !gus_isdigit(timed[n]))
            return -1;
    if (!REC_ENDS(timed[16]))
        return -1;
    d = memcmp(a, b, 10);
    if (d != 0)
        return d < 0 ? 1 : -1;
    return timed == b && memcmp(b + 11, "00:00", 5) != 0 ? 1 : -1;
}

int rec_in_line(const RecSet *s, const u8 *a, const u8 *b)
{
    u16 i, n;
    u8 x, y, type;
    int d;

    for (i = 0; i < s->nlead; i++) {
        type = s->field[i].type;
        if (type != REC_T_TEXT && type != REC_T_DATE && type != REC_T_STAMP)
            return -1;
        if (REC_ENDS(*a)) {
            if (!REC_ENDS(*b))
                return -1;              /* empty ones come last */
        } else if (REC_ENDS(*b)) {
            return is_end(b) ? 1 : -1;
        }
        if (type != REC_T_TEXT) {
            /* Dates of the same form compare as text; for others, sort. */
            for (n = 0, d = 0; !REC_ENDS(x = *a); n++, a++, b++)
                if (x != (y = *b)) {
                    if ((u8)(x - '0') > 9 || (u8)(y - '0') > 9)
                        return n == 10 && type == REC_T_STAMP && REC_ENDS(y)
                            ? mixed_stamps(a - n, b - n) : -1;
                    if (d == 0)
                        d = x < y ? 1 : -1;
                }
            if (n == 10 && type == REC_T_STAMP && !REC_ENDS(*b))
                return mixed_stamps(a - n, b - n);
            if ((n != 0 && n != 10 && n != 16) || !REC_ENDS(*b) ||
                !is_end(a) || !is_end(b))
                return -1;
            if (d != 0)
                return d;
            a += *a == '\t';
            b += *b == '\t';
            continue;
        }
        for (n = KEY_TEXT; ; n--) {
            if (n == 0)
                return -1;
            x = *a++;
            y = *b++;
            if (REC_ENDS(x) || REC_ENDS(y))
                break;
            if (x != y && FOLD(x) != FOLD(y))
                return FOLD(x) < FOLD(y) ? 1 : -1;
        }
        a--;
        b--;
        if ((REC_ENDS(x) && !is_end(a)) || (REC_ENDS(y) && !is_end(b)) ||
            !REC_ENDS(x))
            return -1;
        if (!REC_ENDS(y))
            return 1;
        a += x == '\t';                 /* else what follows is empty */
        b += y == '\t';
    }
    return 0;
}

/* ================= tests ================= */

/* Whether the byte at q, not before p, is the second one of an escape. */
int rec_escaped(const u8 *p, const u8 *q)
{
    int odd = 0;

    while (q > p && *--q == '\\')
        odd = !odd;
    return odd;
}

#if UINT_MAX > 0xFFFFU
/* The end of the first of n times 8 bytes at w in which a byte can be the one
 * wanted (bytes from 0x81 on make it stop, too); NULL if there is none. A
 * function of its own, and one operation a statement: then all but one of the
 * values are in registers. */
static REC_APART const u8 *scan_words(const u32 *w, u16 n, const RecNeedle *k,
                                      u32 one, u32 sign)
{
    const u32 want = k->want, low = k->low;
    u32 x, y;

    do {
        x = *w++;
        x |= low;
        x ^= want;
        x -= one;
        y = *w++;
        y |= low;
        y ^= want;
        y -= one;
        x |= y;
        if ((x & sign) != 0)
            return (const u8 *)w;
    } while (--n != 0);
    return NULL;
}
#endif

/* The first place from q on that has the rarest letter of a text and the one
 * beside it; end if there is none. */
static REC_APART const u8 *find_byte(const u8 *q, const u8 *end,
                                     const RecNeedle *n)
{
    const u8 mask = n->mask, lo = n->text[n->rare];
    /* A letter beside it says most often that it is not the text, too. */
    const int beside = n->beside;
    const u8 other = n->text[n->rare + beside];
#if UINT_MAX > 0xFFFFU
    const u8 *stop;

    for (; ((size_t)q & 3) != 0 && q < end; q++)
        if ((*q | mask) == lo && FOLD(q[beside]) == other)
            return q;
    while (end - q >= 8) {
        stop = scan_words((const u32 *)(const void *)q, (u16)((end - q) >> 3),
                          n, 0x01010101UL, 0x80808080UL);
        if (stop == NULL) {
            q = end - ((end - q) & 7);
            break;
        }
        for (q = stop - 8; q < stop; q++)
            if ((*q | mask) == lo && FOLD(q[beside]) == other)
                return q;
    }
#endif
    for (; q < end; q++)
        if ((*q | mask) == lo && FOLD(q[beside]) == other)
            return q;
    return end;
}

u16 rec_looked;

/* Whether the text looked for is in p[0 .. n-1]. */
static int contains(const u8 *p, u16 n, const RecNeedle *k)
{
    const u8 *q = p + k->rare, *end, *t;
    u16 i;

    if (n < k->n)
        return 0;
    for (end = q + (n - k->n) + 1; ; q++) {
        q = find_byte(q, end, k);
        if (q == end)
            return 0;
        t = q - k->rare;
        for (i = 0; i < k->n && FOLD(t[i]) == k->text[i]; i++)
            ;
        if (i == k->n && !rec_escaped(p, t)) {
            rec_looked = (u16)(rec_looked - (end - q));
            return 1;
        }
    }
}

static int has_tag(const u8 *p, u16 n, const u8 *tag, u16 k)
{
    u16 i, j;

    for (i = 0; i < n; i = (u16)(j + 1)) {
        for (j = i; j < n && p[j] != ','; j++)
            ;
        if (j - i == k && gus_strnicmp((const char *)p + i,
                                       (const char *)tag, k) == 0)
            return 1;
    }
    return 0;
}

/* How often a character is met, roughly. */
static int common(u8 c)
{
    static const char some[] = "etaoinsrhldcumfpgwybvkxjqz";
    const char *p = c != 0 ? strchr(some, c) : NULL;

    return p != NULL ? (int)(30 - (p - some)) : c == ' ' || c == '0' ? 40 : 15;
}

const u8 *rec_find_text(const u8 *p, const u8 *end, const RecNeedle *k)
{
    const u8 *q = p + k->rare, *t;
    u16 i;

    if (end - p < (int)k->n)
        return end;
    for (; ; q++) {
        q = find_byte(q, end - (k->n - 1 - k->rare), k);
        if (q == end - (k->n - 1 - k->rare))
            return end;
        t = q - k->rare;
        for (i = 0; i < k->n && FOLD(t[i]) == k->text[i]; i++)
            ;
        if (i == k->n)
            return t;
    }
}

void rec_needle(const RecTest *t, RecNeedle *k)
{
    u16 i;

    k->n = (u8)rec_encode(t->text, 1, k->text, REC_NEEDLE);
    for (i = 0, k->rare = 0; i < k->n; i++) {
        k->text[i] = REC_FOLD(k->text[i]);
        if (common(k->text[i]) < common(k->text[k->rare]))
            k->rare = (u8)i;
    }
    k->beside = (i8)(k->rare > 0 ? -1 : k->n > 1);
    k->want = k->n > 0 ? k->text[k->rare] : 0;
    k->mask = (u8)((u8)(k->want - 'a') < 26 ? 0x20 : 0);
    k->low = k->mask;
    for (i = 0; i < 3; i++) {
        k->want |= k->want << 8;
        k->low |= k->low << 8;
    }
}

/* A test of a key. */
static int match_key(const RecTest *t, const RecKeys *k, RecNo no)
{
    u32 key[REC_KEY_MAX / 4];
    const u8 *p = (const u8 *)(const void *)key + t->field;
    i32 v;
    int r;

    if (k == NULL)
        return 0;
    rec_keys_get(k, no, key);
    v = (t->op & ~REC_NOT) == REC_KEY8 ? (i32)*p
        : (i32)*(const u16 *)(const void *)p;
    r = v >= t->lo && v <= t->hi;
    return (t->op & REC_NOT) != 0 ? !r : r;
}

int rec_match(const RecSet *s, const RecTest *t, const RecNeedle *needle,
              RecNo no)
{
    const char *text = (const char *)needle->text;
    const u16 k = needle->n;
    const u8 *p;
    u16 len, n;
    MemH h;
    i32 v;
    int r = 0;

    if ((t->op & ~REC_NOT) >= REC_KEY8)
        return match_key(t, needle->keys, no);
    p = rec_lock(s, no, &len, &h);
    n = len;
    if (t->field != REC_ANY)
        p = rec_col(p, p + len, (int)t->field, &n);
    rec_looked = (u16)(rec_looked + len);
    switch (t->op & ~REC_NOT) {
    case REC_HAS:
        r = k == 0 || contains(p, n, needle);
        break;
    case REC_IS:
        r = n == k && gus_strnicmp((const char *)p, text, k) == 0;
        break;
    case REC_BEGINS:
        r = n >= k && gus_strnicmp((const char *)p, text, k) == 0;
        break;
    case REC_TAGGED:
        r = has_tag(p, n, needle->text, k);
        break;
    case REC_RANGE:
        r = t->field < s->nfields &&
            rec_num_of(s->field[t->field].type, s->field[t->field].args, p, n,
                       &v) && v >= t->lo && v <= t->hi;
        break;
    case REC_EMPTY:
        r = n == 0;
        break;
    }
    mem_unlock(h);
    return (t->op & REC_NOT) != 0 ? !r : r;
}

int rec_has_tag(const RecSet *s, RecNo no, int field, const char *tag)
{
    RecTest t;
    RecNeedle k;

    t.op = REC_TAGGED;
    t.field = (u8)field;
    gus_strlcpy(t.text, tag, sizeof t.text);
    rec_needle(&t, &k);
    return field >= 0 && rec_match(s, &t, &k, no);
}

/* Puts a tag into the sorted lines of buf. Returns 1 if it is new. */
static int note_tag(char *buf, u16 size, const char *tag)
{
    u16 k = (u16)strlen(tag), n, len = (u16)strlen(buf);
    char *p = buf;
    int c;

    while (*p) {
        for (n = 0; p[n] && p[n] != '\n'; n++)
            ;
        c = gus_strnicmp(tag, p, GUS_MIN(n, k));
        if (c == 0)
            c = (int)k - (int)n;
        if (c == 0)
            return 0;
        if (c < 0)
            break;
        p += n + (p[n] == '\n');
    }
    if (len + k + 2U > size)
        return 0;
    if (*p) {
        memmove(p + k + 1, p, (u16)(len - (p - buf) + 1));
        p[k] = '\n';
    } else {
        if (len > 0)
            *p++ = '\n';
        p[k] = 0;
    }
    memcpy(p, tag, k);
    return 1;
}

int rec_tags(const RecSet *s, int field, char *buf, u16 size)
{
    char all[160], *p, *q;
    RecNo no;
    int n = 0;

    buf[0] = 0;
    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        rec_get(s, no, field, all, sizeof all);
        for (p = all; *p; p = q) {
            for (q = p; *q && *q != ','; q++)
                ;
            if (*q)
                *q++ = 0;
            if (*p)
                n += note_tag(buf, size, p);
        }
    }
    return n;
}

int rec_contains(const RecSet *s, RecNo no, const u8 *fields, u16 nfields,
                 const char *text)
{
    static RecTest t;                   /* the text asked for last */
    static RecNeedle k;
    u16 i;

    if (t.op == 0 || strcmp(t.text, text) != 0) {
        t.op = REC_HAS;
        gus_strlcpy(t.text, text, sizeof t.text);
        rec_needle(&t, &k);
    }
    for (i = 0; i < nfields; i++) {
        t.field = fields[i];
        if (rec_match(s, &t, &k, no))
            return 1;
    }
    return 0;
}
