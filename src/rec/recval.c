/* recval.c -- values: numbers and dates as text, sort keys, tests. */
#include "rec_int.h"
#include <string.h>

#ifdef __GNUC__
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif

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

/* Word w of the letters p[0 .. n-1], filled up with zeros. */
static u32 text_word(const u8 *p, u16 n, u16 w)
{
    u16 hi, lo = 0;

    w = (u16)(w * 4);
    if (w >= n)
        return 0;
    p += w;
    n = (u16)(n - w);
    hi = (u16)(REC_FOLD(p[0]) << 8);
    if (n > 1)
        hi |= REC_FOLD(p[1]);
    if (n > 2)
        lo = (u16)(REC_FOLD(p[2]) << 8);
    if (n > 3)
        lo |= REC_FOLD(p[3]);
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
                   u32 *out, u16 count)
{
    const RecField *f;
    const u8 *rec, *p;
    u16 len, n, i, words;
    u32 v;
    MemH h;

    rec = rec_lock(s, no, &len, &h);
    for (i = 0; i < o->n && count > 0; i++) {
        f = &s->field[o->field[i]];
        p = rec_col(rec, rec + len, (int)o->field[i], &n);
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
        *out++ = rec_id(s, no);         /* nothing follows it */
    for (; count > 1; count--)
        *out++ = 0;
}

u32 rec_key(const RecSet *s, const RecSort *o, RecNo no, u16 w)
{
    u32 v;

    rec_key_words(s, o, no, w, &v, 1);
    return v;
}

int rec_cmp(const RecSet *s, const RecSort *o, RecNo a, RecNo b, u16 w)
{
    u32 x, y;

    if (a == b)
        return 0;
    do {
        x = rec_key(s, o, a, w);
        y = rec_key(s, o, b, w);
        w++;
    } while (x == y);
    return x < y ? -1 : 1;
}

int rec_in_line(const RecSet *s, const u8 *a, u16 na, const u8 *b, u16 nb)
{
    const u8 *ea = a + na, *eb = b + nb;
    u16 i, n, k;
    u8 x, y;

    for (i = 0; i < s->nlead; i++) {
        if (s->field[i].type != REC_T_TEXT && s->field[i].type != REC_T_DATE &&
            s->field[i].type != REC_T_STAMP)
            return -1;
        if (a == ea || *a == '\t') {
            if (b < eb && *b != '\t')
                return -1;              /* empty ones come last */
        } else if (b == eb || *b == '\t') {
            return 1;
        }
        if (s->field[i].type != REC_T_TEXT) {
            /* Dates of the same form compare as text; for others, sort. */
            for (n = 0; a + n < ea && a[n] != '\t'; n++)
                if (b + n >= eb || (gus_isdigit(a[n]) ? !gus_isdigit(b[n])
                                                      : a[n] != b[n]))
                    return -1;
            if ((n != 0 && n != 10 && n != 16) ||
                (b + n < eb && b[n] != '\t'))
                return -1;
        }
        /* What is the same goes fast. */
        n = (u16)GUS_MIN(GUS_MIN(ea - a, eb - b), (int)KEY_TEXT - 1);
        for (k = n; k > 0 && *a == *b && *a != '\t'; k--) {
            a++;
            b++;
        }
        for (n = (u16)(n - k); ; n++) {
            x = a < ea && *a != '\t' ? *a++ : 0;
            y = b < eb && *b != '\t' ? *b++ : 0;
            if (x != y) {
                x = REC_FOLD(x);
                y = REC_FOLD(y);
                if (x != y)
                    return x < y ? 1 : -1;
            }
            if (x == 0)
                break;
            if (n == KEY_TEXT - 1)
                return -1;
        }
        a += a < ea;
        b += b < eb;
    }
    return 0;
}

/* ================= tests ================= */

/* Whether the byte at q, not before p, is the second one of an escape. */
static int escaped(const u8 *p, const u8 *q)
{
    int odd = 0;

    while (q > p && *--q == '\\')
        odd = !odd;
    return odd;
}

/* The first byte in q .. end-1 that is lo or, with fold, its capital; end if
 * there is none. */
static APART const u8 *find_byte(const u8 *q, const u8 *end, u8 lo, int fold)
{
    const u8 mask = (u8)(fold ? 0x20 : 0);

#if UINT_MAX > 0xFFFFU
    const u32 one = 0x01010101UL, sign = 0x80808080UL;
    const u32 want = (u32)lo << 24 | (u32)lo << 16 | (u32)lo << 8 | lo;
    const u32 low = (u32)mask << 24 | (u32)mask << 16 | (u32)mask << 8 | mask;
    const u32 *w;
    u32 x, y;
    u16 k;

    if (end - q >= 16) {
        for (; ((size_t)q & 3) != 0; q++)
            if ((*q | mask) == lo)
                return q;
        w = (const u32 *)(const void *)q;
        for (k = (u16)(end - q) >> 3; k != 0; k--) {
            x = (*w++ | low) ^ want;
            y = (*w++ | low) ^ want;
            /* Bytes from 0x81 on do this too: then the search goes on. */
            if (((x - one) | (y - one)) & sign)
                for (q = (const u8 *)(w - 2); q < (const u8 *)w; q++)
                    if ((*q | mask) == lo)
                        return q;
        }
        q = (const u8 *)w;
    }
#endif
    for (; q < end; q++)
        if ((*q | mask) == lo)
            return q;
    return end;
}

/* Whether text (as stored, in small letters, k > 0 bytes) is in
 * p[0 .. n-1]. */
static int contains(const u8 *p, u16 n, const u8 *text, u16 k)
{
    const u8 *end, *q;
    int fold = (u8)(text[0] - 'a') < 26;
    u16 i;

    if (n < k)
        return 0;
    for (q = p, end = p + (n - k) + 1; ; q++) {
        q = find_byte(q, end, text[0], fold);
        if (q == end)
            return 0;
        for (i = 1; i < k && REC_FOLD(q[i]) == text[i]; i++)
            ;
        if (i == k && !escaped(p, q))
            return 1;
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

u16 rec_needle(const RecTest *t, u8 *text)
{
    u16 k = rec_encode(t->text, 1, text, REC_NEEDLE), i;

    for (i = 0; i < k; i++)
        text[i] = REC_FOLD(text[i]);
    return k;
}

int rec_match(const RecSet *s, const RecTest *t, const u8 *text, u16 k,
              RecNo no)
{
    const u8 *p;
    u16 len, n;
    MemH h;
    i32 v;
    int r = 0;

    p = rec_lock(s, no, &len, &h);
    n = len;
    if (t->field != REC_ANY)
        p = rec_col(p, p + len, (int)t->field, &n);
    switch (t->op & ~REC_NOT) {
    case REC_HAS:
        r = k == 0 || contains(p, n, text, k);
        break;
    case REC_IS:
        r = n == k && gus_strnicmp((const char *)p, (const char *)text,
                                   k) == 0;
        break;
    case REC_BEGINS:
        r = n >= k && gus_strnicmp((const char *)p, (const char *)text,
                                   k) == 0;
        break;
    case REC_TAGGED:
        r = has_tag(p, n, text, k);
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
    u8 text[REC_NEEDLE];

    t.op = REC_TAGGED;
    t.field = (u8)field;
    gus_strlcpy(t.text, tag, sizeof t.text);
    return field >= 0 && rec_match(s, &t, text, rec_needle(&t, text),
                                   no);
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
