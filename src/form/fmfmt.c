/* fmfmt.c -- number formats, and what a typed text means. */
#include "form_int.h"

/* ---- output ---- */

typedef struct Out {
    char *p;
    u16 n, size;            /* size without the NUL */
} Out;

static void put(Out *o, int c)
{
    if (o->n < o->size)
        o->p[o->n++] = (char)c;
}

static void puts_n(Out *o, const char *s, u16 n)
{
    while (n-- > 0)
        put(o, *s++);
}

/* A name of days or months: its first n letters, or all. */
static void put_name(Out *o, const char *s, u16 n)
{
    u16 i;

    for (i = 0; s[i] && (n == 0 || i < n); i++)
        put(o, i ? gus_tolower(s[i]) : s[i]);
}

static void put_num(Out *o, i32 v, u16 digits)
{
    char b[12];
    u16 n = (u16)gus_utoa((u32)v, b);

    while (digits-- > n)
        put(o, '0');
    puts_n(o, b, n);
}

/* ---- the parts of a format ---- */

/* Bytes of the element at s: a quoted text, an escaped or spaced character,
 * brackets, or one character. */
static u16 element(const char *s)
{
    u16 n = 1;
    char close;

    switch (s[0]) {
    case '\\':
    case '_':
    case '*':
        return (u16)(s[1] ? 2 : 1);
    case '"':
    case '[':
        break;
    default:
        return 1;
    }
    close = (char)(s[0] == '"' ? '"' : ']');
    while (s[n] && s[n] != close)
        n++;
    return (u16)(s[n] ? n + 1 : n);
}

/* Section i of a format: its start and length; 0 if there is none. */
static const char *section(const char *f, u16 i, u16 *len)
{
    const char *s = f;

    if (!strchr(f, ';')) {              /* most have one section */
        *len = (u16)strlen(f);
        return i == 0 ? f : NULL;
    }
    for (;;) {
        while (*f && *f != ';')
            f += element(f);
        if (i-- == 0) {
            *len = (u16)(f - s);
            return s;
        }
        if (!*f)
            return NULL;
        s = ++f;
    }
}

static int is_general(const char *s)
{
    return (*s == 'G' || *s == 'g') && gus_strnicmp(s, "GENERAL", 7) == 0;
}

/* AM/PM or A/P: its length, or 0. */
static u16 is_half(const char *s)
{
    if (*s != 'A' && *s != 'a')
        return 0;
    if (gus_strnicmp(s, "AM/PM", 5) == 0)
        return 5;
    return (u16)(gus_strnicmp(s, "A/P", 3) == 0 ? 3 : 0);
}

/* [h], [mm], [s]: elapsed time. */
static int elapsed(const char *s)
{
    int c = gus_tolower(s[1]);

    if (s[0] != '[' || (c != 'h' && c != 'm' && c != 's'))
        return 0;
    return s[2] == ']' || (s[3] == ']' && gus_tolower(s[2]) == c) ? c : 0;
}

/* What a section shows: 'd' a date or time, '0' a number, '@' text, 'G'
 * General, ' ' only literal text. */
static int kind(const char *s, u16 len)
{
    const char *end = s + len;
    int k = ' ', c;

    for (; s < end; s += element(s)) {
        c = gus_tolower(*s);
        if (elapsed(s))
            return 'd';
        if (is_general(s))
            return 'G';
        if (c == 'd' || c == 'm' || c == 'y' || c == 'h' || c == 's')
            return 'd';
        if (c == '0' || c == '#' || c == '?')
            return '0';
        if (c == '@')
            k = '@';
    }
    return k;
}

/* Puts an element that is itself: text, escapes, spaces. */
static void literal(Out *o, const char *s, u16 n)
{
    if (*s == '"')
        puts_n(o, s + 1, (u16)(n - (n > 1 && s[n - 1] == '"' ? 2 : 1)));
    else if (*s == '\\' && n == 2)
        put(o, s[1]);
    else if (*s == '_' && n == 2)
        put(o, ' ');
    else if (*s != '[' && *s != '*')
        put(o, *s);
}

/* ---- numbers ---- */

typedef struct Plan {
    u8 whole, frac;         /* places before and after the point */
    u8 whole0;              /* places from the leftmost 0 to the point */
    u8 group, pct, scale;   /* 1,000s; % signs; divisions by 1,000 */
    u8 expo;                /* places after E+; 0: none */
} Plan;

static int is_place(int c)
{
    return c == '0' || c == '#' || c == '?';
}

static void plan_number(const char *s, u16 len, Plan *p)
{
    const char *end = s + len;
    int point = 0;
    u8 commas = 0;

    memset(p, 0, sizeof *p);
    for (; s < end; s += element(s)) {
        if (is_place(*s)) {
            if (point) {
                p->frac++;
            } else {
                if (commas)
                    p->group = 1;
                p->whole++;
                if (p->whole0 || *s == '0')
                    p->whole0++;
            }
            commas = 0;
        } else if (*s == '.') {
            point = 1;
            p->scale = (u8)(p->scale + commas);
            commas = 0;
        } else if (*s == ',') {
            if (p->whole)
                commas++;
        } else if (*s == '%') {
            p->pct++;
        } else if ((*s == 'E' || *s == 'e') && s + 1 < end &&
                   (s[1] == '+' || s[1] == '-')) {
            for (s += 2; s < end && *s == '0'; s++)
                p->expo++;
            if (p->expo == 0)
                p->expo = 1;
            s--;
        }
    }
    p->scale = (u8)(p->scale + commas);
}

/* Digit i before the point (0: the units) or after it (-1, -2, ...). */
static int digit(const FmDec *d, i16 i)
{
    i16 at = (i16)(d->e - i);

    return at >= 0 && at < d->n ? d->d[at] : '0';
}

/* Scales and rounds a for the plan. For exponents d->e becomes 0 and *expo
 * takes its place. */
static void shape(const FmNum *a, const Plan *p, FmDec *d, i16 *expo)
{
    u32 v;

    *expo = 0;
    if (p->expo == 0 &&
        fm_round_quick(a, (i16)(p->frac + 2 * p->pct - 3 * p->scale), &v)) {
        fm_dec_set(d, 0, v, p->frac);
        return;
    }
    fm_to_dec(a, FM_DIGITS, d);
    if (d->d[0] == '0')
        return;
    d->e = (i16)(d->e + 2 * p->pct - 3 * p->scale);
    if (p->expo) {
        fm_dec_round(d, (i16)(p->frac - d->e));
        *expo = d->e;
        d->e = 0;
    } else {
        fm_dec_round(d, p->frac);
    }
}

static void put_expo(Out *o, const char *s, i16 e, u8 places)
{
    if (e < 0)
        put(o, '-');
    else if (s[1] == '+')
        put(o, '+');
    put_num(o, e < 0 ? -e : e, places);
}

static void put_number(Out *o, const char *s, u16 len, const Plan *p,
                       const FmDec *d, i16 expo)
{
    const char *end = s + len;
    i16 left = (i16)(p->whole - 1);     /* places after this one */
    i16 top = (i16)(d->d[0] == '0' ? -1 : d->e);    /* highest digit */
    i16 low, at = 0, i;
    int point = 0, trail;
    u16 n;

    /* digits after the point that are not zero */
    low = (i16)(d->d[0] == '0' ? 0 : d->n - 1 - d->e);
    while (low > 0 && digit(d, (i16)-low) == '0')
        low--;
    if (p->whole == 0 && top >= 0)      /* ".00": no digit may be lost */
        for (i = top; i >= 0; i--)
            put(o, digit(d, i));
    for (; s < end; s += n) {
        n = element(s);
        if (is_place(*s) && !point) {
            i = left--;
            /* the first place takes all digits that have none */
            for (at = (i16)(i == p->whole - 1 && top > i ? top : i);
                 at >= i; at--) {
                if (at <= top || at < p->whole0) {
                    put(o, digit(d, at));
                    if (p->group && at > 0 && at % 3 == 0)
                        put(o, ',');
                } else if (*s == '?') {
                    put(o, ' ');
                }
            }
            at = 0;
        } else if (is_place(*s)) {
            at--;
            trail = -at > low;
            if (!trail || *s == '0')
                put(o, digit(d, at));
            else if (*s == '?')
                put(o, ' ');
        } else if (*s == '.' && !point) {
            point = 1;
            at = 0;
            put(o, '.');
        } else if (*s == ',') {
            continue;
        } else if ((*s == 'E' || *s == 'e') && s + 1 < end &&
                   (s[1] == '+' || s[1] == '-')) {
            put(o, 'E');
            put_expo(o, s, expo, p->expo);
            for (n = 2; s + n < end && s[n] == '0'; n++)
                ;
        } else {
            literal(o, s, n);
        }
    }
}

/* ---- dates ---- */

static u16 run_of(const char *s, const char *end)
{
    u16 n = 1;

    while (s + n < end && gus_tolower(s[n]) == gus_tolower(*s))
        n++;
    return n;
}

/* Whether the m after s are followed by seconds. */
static int before_seconds(const char *s, const char *end)
{
    for (; s < end; s += element(s))
        if (gus_isalpha((u8)*s) || *s == '[')
            return gus_tolower(*s) == 's' || elapsed(s) == 's';
    return 0;
}

static int put_date(Out *o, const char *s, u16 len, const FmNum *a)
{
    const char *end = s + len, *q;
    i32 day, sec, h;
    int y, m, d, c, half = 0, after_h = 0;
    u16 n, k;

    if (fm_date_split(a, &day, &sec))
        return -1;
    fm_date_civil(day, &y, &m, &d);
    for (q = s; q < end; q += element(q))
        if (is_half(q))
            half = 1;
    h = sec / 3600;
    for (; s < end; s += n) {
        c = gus_tolower(*s);
        k = is_half(s);
        if (k) {
            n = k;
            put(o, h < 12 ? 'A' : 'P');
            if (k == 5)
                put(o, 'M');
            continue;
        }
        if (elapsed(s)) {
            n = element(s);
            c = elapsed(s);
            if (c == 's' && day > 24000L)
                return -1;          /* does not fit 32 bits */
            put_num(o, c == 'h' ? day * 24 + h
                       : c == 'm' ? day * 1440 + sec / 60
                       : day * 86400L + sec,
                    (u16)(n - 2));
            after_h = c == 'h';
            continue;
        }
        n = run_of(s, end);
        if (c == 'y') {
            put_num(o, n > 2 ? y : y % 100, (u16)(n > 2 ? 4 : 2));
        } else if (c == 'd') {
            if (n > 2)
                put_name(o, fm_day_name((int)((day + 6) % 7)),
                         (u16)(n == 3 ? 3 : 0));
            else
                put_num(o, d, n);
        } else if (c == 'h') {
            put_num(o, half ? (h + 11) % 12 + 1 : h, (u16)(n > 1 ? 2 : 1));
        } else if (c == 's') {
            put_num(o, sec % 60, (u16)(n > 1 ? 2 : 1));
        } else if (c == 'm') {
            if (after_h || before_seconds(s + n, end))
                put_num(o, sec / 60 % 60, (u16)(n > 1 ? 2 : 1));
            else if (n > 2)
                put_name(o, fm_month_name(m - 1),
                         (u16)(n == 3 ? 3 : n == 5 ? 1 : 0));
            else
                put_num(o, m, n);
        } else {
            n = element(s);
            literal(o, s, n);
            continue;
        }
        after_h = c == 'h';
    }
    return 0;
}

/* ---- all of it ---- */

/* The section for a text, or NULL for the text as it is. */
static const char *text_section(const char *code, u16 *len)
{
    const char *s = section(code, 3, len);

    if (s)
        return s;
    s = section(code, 0, len);
    return s && kind(s, *len) == '@' ? s : NULL;
}

static int take_align(const char **s, u16 *len)
{
    int a = FM_ALIGN_AUTO;

    if (*len && **s == '<')
        a = FM_ALIGN_LEFT;
    else if (*len && **s == '>')
        a = FM_ALIGN_RIGHT;
    else if (*len && **s == '^')
        a = FM_ALIGN_CENTER;
    if (a != FM_ALIGN_AUTO) {
        ++*s;
        --*len;
    }
    return a;
}

/* A number through one section; `minus`: a sign is needed. */
static int number_section(Out *o, const char *s, u16 len, const FmNum *a,
                          int minus, u16 width)
{
    char b[FM_NUMTEXT];
    const char *end = s + len;
    u16 n, used;
    Plan p;
    FmDec d;
    i16 expo;
    int k = kind(s, len);

    if (k == 'd') {
        if (minus)
            return -1;
        return put_date(o, s, len, a);
    }
    if (minus)
        put(o, '-');
    if (k == '0') {
        plan_number(s, len, &p);
        shape(a, &p, &d, &expo);
        put_number(o, s, len, &p, &d, expo);
        return 0;
    }
    for (; s < end; s += n) {
        if (is_general(s) || *s == '@') {
            n = (u16)(*s == '@' ? 1 : 7);
            used = o->n;                /* text before it takes room */
            used = fm_general(a, (u16)(width == 0 ? 0 :
                              width > used ? width - used : 1), b);
            if (used == 0)
                return -1;
            puts_n(o, b, used);
        } else {
            n = element(s);
            literal(o, s, n);
        }
    }
    return 0;
}

/* Whether a shows as zero in a section. */
static int shows_zero(const char *s, u16 len, const FmNum *a)
{
    Plan p;
    FmDec d;
    i16 expo;

    if (a->hi == 0)
        return 1;
    if (kind(s, len) != '0')
        return 0;
    plan_number(s, len, &p);
    shape(a, &p, &d, &expo);
    return d.d[0] == '0';
}

static int format_number(Out *o, const char *code, const FmNum *a, u16 width,
                         u8 *align)
{
    const char *s, *neg, *zero;
    u16 len, nlen, zlen;
    FmNum t = *a;
    int minus = (a->hi >> 31) != 0, al;

    t.hi &= 0x7FFFFFFFUL;
    s = section(code, 0, &len);
    neg = section(code, 1, &nlen);
    zero = section(code, 2, &zlen);
    if (minus || zero) {            /* -0.001 as 0.00 has no sign */
        const char *q = s;
        u16 ql = len;

        if (minus && neg) {
            q = neg;
            ql = nlen;
        }
        take_align(&q, &ql);
        if (shows_zero(q, ql, &t)) {
            minus = 0;
            if (zero) {
                s = zero;
                len = zlen;
            }
        }
    }
    if (minus && neg) {
        s = neg;
        len = nlen;
        minus = 0;
    }
    al = take_align(&s, &len);
    if (al != FM_ALIGN_AUTO)
        *align = (u8)al;
    return number_section(o, s, len, &t, minus, width);
}

u16 fm_format(const FmVal *v, const char *code, u16 width, char *buf,
              u16 size, u8 *align)
{
    Out o;
    const char *s;
    u16 len, n;
    u8 al = FM_ALIGN_RIGHT;
    int bad = 0, a, general;
    FmNum t;

    o.p = buf;
    o.n = 0;
    o.size = (u16)(size - 1);
    general = !code || !*code;
    if (general)
        code = "General";
    else
        general = is_general(code) && code[7] == '\0';
    switch (v->type) {
    case FMV_INT:
        if (general) {              /* most cells */
            char b[12];

            n = (u16)gus_itoa(v->u.i, b);
            if (n <= width || width == 0) {
                puts_n(&o, b, n);
                break;
            }
        }
        /* fall through */
    case FMV_NUM:
        fm_val_num(v, &t);
        if (general && size >= FM_NUMTEXT) {
            o.n = fm_general(&t, width, buf);
            bad = o.n == 0;
            break;
        }
        bad = format_number(&o, code, &t, width, &al);
        break;
    case FMV_TEXT:
        al = FM_ALIGN_LEFT;
        s = text_section(code, &len);
        if (s) {
            a = take_align(&s, &len);
            if (a != FM_ALIGN_AUTO)
                al = (u8)a;
            for (; len > 0; s += n, len = (u16)(len - n)) {
                n = element(s);
                if (*s == '@')
                    puts_n(&o, v->u.t, v->len);
                else
                    literal(&o, s, n);
            }
        } else {
            puts_n(&o, v->u.t, v->len);
        }
        break;
    case FMV_BOOL:
    case FMV_ERR:
        al = FM_ALIGN_CENTER;
        s = v->type == FMV_ERR ? fm_err_text(v->err)
            : v->err ? "TRUE" : "FALSE";
        puts_n(&o, s, (u16)strlen(s));
        break;
    default:
        al = FM_ALIGN_LEFT;
        break;
    }
    if (v->type != FMV_TEXT && (bad || (width && o.n > width))) {
        o.n = 0;
        n = (u16)(width ? width : 5);
        while (n-- > 0)
            put(&o, '#');
    }
    buf[o.n] = '\0';
    if (align)
        *align = al;
    return o.n;
}

int fm_format_ok(const char *code)
{
    const char *s;
    u16 i, len, n;
    char q;

    if (strlen(code) >= FM_FMT_MAX)
        return 0;
    for (s = code; *s; s += n) {
        n = element(s);
        q = *s;
        if ((q == '"' && (n < 2 || s[n - 1] != '"')) ||
            (q == '[' && s[n - 1] != ']') ||
            ((q == '\\' || q == '_' || q == '*') && n != 2))
            return 0;
    }
    if (section(code, 4, &len))
        return 0;
    for (i = 0; i < 4; i++) {       /* letters that mean nothing */
        const char *end;
        int k;

        s = section(code, i, &len);
        if (!s)
            break;
        k = kind(s, len);
        for (end = s + len; s < end; s += n) {
            n = element(s);
            if (is_general(s))
                n = 7;
            else if (is_half(s))
                n = is_half(s);
            else if (gus_isalpha((u8)*s) && *s != 'E' && *s != 'e' &&
                     (k != 'd' || !strchr("dmyhsDMYHS", *s)))
                return 0;
        }
    }
    return 1;
}

/* ---- what is typed ---- */

/* Digits with optional sign, currency, grouping, percent or parentheses. */
static int plain_number(const char *s, u16 len, FmNum *r, const char **fmt)
{
    char b[48];
    u16 n = 0, i = 0, group = 0, digits = 0;
    int money = 0, pct = 0, neg = 0, paren = 0, point = 0, commas = 0;
    int sign = 0;

    if (len > 2 && s[0] == '(' && s[len - 1] == ')') {
        paren = neg = 1;
        s++;
        len = (u16)(len - 2);
    }
    if (len > 1 && s[len - 1] == '%') {
        pct = 1;
        for (len--; len > 0 && s[len - 1] == ' '; len--)
            ;
    }
    for (; i < len && (s[i] == '-' || s[i] == '+' || s[i] == '$'); i++) {
        if (s[i] == '$') {
            if (money++)
                return 0;
        } else {
            if (sign++ || paren)
                return 0;
            neg = s[i] == '-';
        }
    }
    for (; i < len; i++) {
        if (s[i] == ',' && !point) {
            if (digits == 0 || (commas ? group != 3 : digits > 3))
                return 0;
            commas = 1;
            group = 0;
            continue;
        }
        if (s[i] == '.') {
            point = 1;
        } else if (gus_isdigit((u8)s[i])) {
            if (!point) {
                digits++;
                group++;
            }
        } else {
            break;                      /* an exponent, or no number */
        }
        if (commas && !point && group > 3)
            return 0;
        if (n + 1U < sizeof b)
            b[n++] = s[i];
        else if (!point)
            return 0;
    }
    if (commas && group != 3)
        return 0;
    for (; i < len; i++) {
        if (n + 1U >= sizeof b)
            return 0;
        b[n++] = s[i];
    }
    if (n == 0 || !(gus_isdigit((u8)b[0]) || b[0] == '.') ||
        fm_num_parse(b, n, r) != (int)n)
        return 0;
    if (pct) {
        FmNum h;

        fm_from_i32(&h, 100);
        fm_div(r, r, &h);
    }
    if (neg)
        fm_neg(r, r);
    *fmt = NULL;
    if (pct)
        *fmt = point ? "0.00%" : "0%";
    else if (money)
        *fmt = point ? "$#,##0.00" : "$#,##0";
    else if (commas)
        *fmt = point ? "#,##0.00" : "#,##0";
    return 1;
}

int fm_text_num(const char *s, u16 len, int dmy, const FmNum *now, FmVal *v,
                const char **fmt)
{
    FmNum n;
    u16 i;

    while (len > 0 && s[len - 1] == ' ')
        len--;
    while (len > 0 && *s == ' ') {
        s++;
        len--;
    }
    for (i = 0; i < len && !gus_isdigit((u8)s[i]); i++)
        ;
    if (i == len)                       /* every number and date has a digit */
        return 0;
    if (!plain_number(s, len, &n, fmt) &&
        fm_date_parse(s, len, dmy, now, &n, fmt) != len)
        return 0;
    fm_val_set(v, &n);
    return 1;
}

int fm_entry(const FmHost *h, const char *src, FmVal *v, const char **fmt)
{
    u16 len;
    const char *s = src;
    int c;

    *fmt = NULL;
    memset(v, 0, sizeof *v);
    if (*src == '\'') {                 /* text, whatever it looks like */
        src++;
    } else {
        while (*s == ' ')
            s++;
        if (!*s)
            return FM_ENT_EMPTY;
        c = (u8)s[1];
        if (*s == '=' ||
            ((*s == '+' || *s == '-') &&
             (gus_isalpha(c) || c == '(' || c == '$' || c == '@') &&
             !fm_text_num(s, (u16)strlen(s), h->dmy, &h->now, v, fmt)) ||
            (*s == '@' && gus_isalpha(c))) {
            *fmt = NULL;
            return FM_ENT_FORMULA;
        }
        len = (u16)strlen(s);
        while (len > 0 && s[len - 1] == ' ')
            len--;
        if (len == 4 && gus_strnicmp(s, "TRUE", 4) == 0) {
            v->type = FMV_BOOL;
            v->err = 1;
            return FM_ENT_VALUE;
        }
        if (len == 5 && gus_strnicmp(s, "FALSE", 5) == 0) {
            v->type = FMV_BOOL;
            return FM_ENT_VALUE;
        }
        if (fm_text_num(s, len, h->dmy, &h->now, v, fmt))
            return FM_ENT_VALUE;
    }
    *fmt = NULL;                        /* the try may have set it */
    v->type = FMV_TEXT;
    v->u.t = src;
    v->len = (u16)strlen(src);
    return FM_ENT_TEXT;
}
