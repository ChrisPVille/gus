/* fftext.c -- functions on text. Bytes are characters, and so is the tag of one that
 * GUS has not, {u+0141}: a sheet gives the same results when GUS learns it. */
#include "form_int.h"
#include "fmwhat.h"
#include "guschar.h"

/* The tag at s[i], or 1 for another character. */
static u16 size_at(const char *s, u16 len, u16 i)
{
    u32 u;
    const int n = s[i] == '{'
        ? ch_tag((const u8 *)s + i, (u16)(len - i), &u) : 0;

    return (u16)(n > 0 ? n : 1);
}

/* How many characters are in s[0..len). */
static u16 count(const char *s, u16 len)
{
    u16 i, n = 0;

    if (memchr(s, '{', len) == NULL)
        return len;
    for (i = 0; i < len; i = (u16)(i + size_at(s, len, i)))
        n++;
    return n;
}

/* Where character n is, or the end. */
static u16 place(const char *s, u16 len, i32 n)
{
    u16 i;

    if (memchr(s, '{', len) == NULL)
        return (u16)GUS_MIN(n, (i32)len);
    for (i = 0; i < len && n > 0; n--)
        i = (u16)(i + size_at(s, len, i));
    return i;
}

/* Where needle first occurs in hay at or after `from`, or -1. */
static i16 find(const char *hay, u16 nh, const char *needle, u16 nn,
                u16 from, int nocase)
{
    u16 i;

    for (i = from; i + nn <= nh; i++)
        if ((nocase ? gus_strnicmp(hay + i, needle, nn) == 0
                    : memcmp(hay + i, needle, nn) == 0) &&
            !ch_tag_cut((const u8 *)hay, nh, i, (u16)(i + nn)))
            return (i16)i;
    return -1;
}

static u16 trim(char *to, const char *s, u16 len)
{
    u16 i, n = 0;

    for (i = 0; i < len; i++)
        if (s[i] != ' ' || (n && to[n - 1] != ' '))
            to[n++] = s[i];
    if (n && to[n - 1] == ' ')
        n--;
    return n;
}

static u16 change_case(char *to, const char *s, u16 len, int what)
{
    u16 i, n;
    int in_word = 0;

    for (i = 0; i < len; i++) {
        int c = (u8)s[i];

        n = size_at(s, len, i);
        if (n > 1) {
            memcpy(to + i, s + i, n);
            i = (u16)(i + n - 1);
            in_word = 1;
            continue;
        }

        if (what == T_UPPER || (what == T_PROPER && !in_word))
            c = gus_toupper(c);
        else
            c = gus_tolower(c);
        in_word = gus_isalpha(c);
        to[i] = (char)c;
    }
    return len;
}

static int part(FmCall *c, const char *s, u16 len, i32 from, i32 n)
{
    if (from < 0 || n < 0)
        return FME_VALUE;
    from = place(s, len, from);
    n = place(s + from, (u16)(len - from), n);
    memcpy(c->text, s + from, (u16)n);
    return fm_ret_text(c, (u16)n);
}

static int join(FmCall *c)
{
    const char *s;
    u16 len, n = 0;
    u8 i;
    int rc;

    for (i = 0; i < c->argc; i++) {
        rc = fm_arg_text(c, i, &s, &len);
        if (rc)
            return rc;
        if (n + len > FM_TEXT_MAX)
            return FME_VALUE;
        memcpy(c->text + n, s, len);
        n = (u16)(n + len);
    }
    return fm_ret_text(c, n);
}

int ff_text(FmCall *c)
{
    const char *s, *t;
    u16 len, nt;
    i32 n = 1, k;
    i16 at;
    int rc, what = c->def->what;

    if (what == T_CONCATENATE)
        return join(c);
    if (what == T_CHAR) {
        rc = fm_arg_int(c, 0, &n);
        if (rc)
            return rc;
        if (n < 1 || n > 255)
            return FME_VALUE;
        c->text[0] = (char)n;
        return fm_ret_text(c, 1);
    }
    rc = fm_arg_text(c, 0, &s, &len);
    if (rc)
        return rc;
    switch (what) {
    case T_LEN:
        return fm_ret_int(c, count(s, len));
    case T_LEFT:
    case T_RIGHT:
        if (c->argc > 1) {
            rc = fm_arg_int(c, 1, &n);
            if (rc)
                return rc;
        }
        if (what == T_LEFT || n < 0)
            return part(c, s, len, 0, n);
        k = count(s, len);
        return part(c, s, len, n > k ? 0 : k - n, n);
    case T_MID:
        rc = fm_arg_int(c, 1, &k);
        if (!rc)
            rc = fm_arg_int(c, 2, &n);
        return rc ? rc : part(c, s, len, k - 1, n);
    case T_CODE:
        return len ? fm_ret_int(c, (u8)*s) : FME_VALUE;
    case T_TRIM:
        return fm_ret_text(c, trim(c->text, s, len));
    case T_UPPER:
    case T_LOWER:
    case T_PROPER:
        return fm_ret_text(c, change_case(c->text, s, len, what));
    default:
        break;
    }
    rc = fm_arg_text(c, 1, &t, &nt);
    if (rc)
        return rc;
    if (what == T_EXACT)
        return fm_ret_bool(c, len == nt && memcmp(s, t, len) == 0);
    if (c->argc > 2) {
        rc = fm_arg_int(c, 2, &n);
        if (rc)
            return rc;
        if (n < 1 || n > (i32)count(t, nt) + 1)
            return FME_VALUE;
    }
    at = find(t, nt, s, len, place(t, nt, n - 1), what == T_SEARCH);
    return at < 0 ? FME_VALUE : fm_ret_int(c, (i32)count(t, (u16)at) + 1);
}

/* Adds to the result; returns 0 when it does not fit. */
static int append(FmCall *c, u16 *n, const char *s, u16 len)
{
    if (*n + len > FM_TEXT_MAX)
        return 0;
    memcpy(c->text + *n, s, len);
    *n = (u16)(*n + len);
    return 1;
}

/* SUBSTITUTE(text, old, new, [which]). */
static int substitute(FmCall *c, const char *s, u16 len)
{
    FmVal *a = c->arg;
    const char *old, *neu;
    char b1[FM_NUMTEXT], b2[FM_NUMTEXT];
    u16 no, nn, n = 0, from = 0;
    i32 which = 0, seen = 0;
    i16 at;
    int rc;

    rc = fm_val_text(&a[1], b1, &old, &no);
    if (!rc)
        rc = fm_val_text(&a[2], b2, &neu, &nn);
    if (!rc && c->argc > 3) {
        rc = fm_arg_int(c, 3, &which);
        if (!rc && which < 1)
            rc = FME_VALUE;
    }
    if (rc)
        return rc;
    while (no && (at = find(s, len, old, no, from, 0)) >= 0) {
        seen++;
        if (!append(c, &n, s + from, (u16)(at - from)))
            return FME_VALUE;
        if (which == 0 || which == seen)
            rc = append(c, &n, neu, nn);
        else
            rc = append(c, &n, old, no);
        if (!rc)
            return FME_VALUE;
        from = (u16)(at + no);
        if (which == seen)
            break;
    }
    if (!append(c, &n, s + from, (u16)(len - from)))
        return FME_VALUE;
    return fm_ret_text(c, n);
}

/* TEXT(value, format). */
static int as_text(FmCall *c)
{
    const FmHost *h = c->eval->host;
    char code[FM_FMT_MAX];
    const char *t, *fmt;
    FmVal v = c->arg[0], n;
    u16 len;
    int rc;

    rc = fm_arg_text(c, 1, &t, &len);
    if (rc)
        return rc;
    if (len >= FM_FMT_MAX)
        return FME_VALUE;
    memcpy(code, t, len);
    code[len] = '\0';
    if (len == 0)
        return fm_ret_text(c, 0);
    if (!fm_format_ok(code))
        return FME_VALUE;
    if (v.type == FMV_TEXT &&
        fm_text_num(v.u.t, v.len, h->dmy, &h->now, &n, &fmt))
        v = n;
    if (v.type == FMV_EMPTY || v.type == FMV_NONE) {
        v.type = FMV_INT;
        v.u.i = 0;
    }
    return fm_ret_text(c, fm_format(&v, code, 0, c->text, FM_TEXT_MAX + 1,
                                    NULL));
}

int ff_edit(FmCall *c)
{
    const char *s, *t;
    u16 len, nt, n = 0;
    i32 from, k;
    FmNum x;
    int rc, what = c->def->what;

    if (what == T_VALUE) {
        rc = fm_arg_num(c, 0, &x);
        return rc ? rc : fm_ret_num(c, &x);
    }
    if (what == T_TEXT)
        return as_text(c);
    rc = fm_arg_text(c, 0, &s, &len);
    if (rc)
        return rc;
    if (what == T_SUBSTITUTE)
        return substitute(c, s, len);
    if (what == T_REPT) {
        rc = fm_arg_int(c, 1, &k);
        if (rc)
            return rc;
        if (k < 0 || k > FM_TEXT_MAX * (i32)FM_TEXT_MAX)
            return FME_VALUE;
        while (len && k-- > 0)
            if (!append(c, &n, s, len))
                return FME_VALUE;
        return fm_ret_text(c, n);
    }
    rc = fm_arg_int(c, 1, &from);       /* REPLACE(text, from, n, new) */
    if (!rc)
        rc = fm_arg_int(c, 2, &k);
    if (!rc)
        rc = fm_arg_text(c, 3, &t, &nt);
    if (rc)
        return rc;
    if (from < 1 || k < 0)
        return FME_VALUE;
    from = place(s, len, from - 1);
    k = place(s + from, (u16)(len - from), k);
    if (!append(c, &n, s, (u16)from) || !append(c, &n, t, nt) ||
        !append(c, &n, s + from + k, (u16)(len - from - k)))
        return FME_VALUE;
    return fm_ret_text(c, n);
}
