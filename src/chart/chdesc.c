/* chdesc.c -- the text of a chart's description, as in files. */
#include "ch_int.h"
#include "guscore.h"
#include <string.h>

static const char *const kinds[CH_KINDS] = { "bar", "line", "scatter", "pie" };

void ch_desc_init(ChDesc *d)
{
    memset(d, 0, sizeof *d);
    d->flags = CH_F_LEGEND;
}

int ch_next(const char **s, char *key, u16 ksize, char *val, u16 vsize)
{
    const char *p = *s;
    u16 n = 0;
    int quoted, rc = 1;

    while (gus_isspace((u8)*p))
        p++;
    if (*p == 0) {
        *s = p;
        return 0;
    }
    while (*p && *p != '=' && !gus_isspace((u8)*p)) {
        if (n + 1 >= ksize)
            return GE_TOOBIG;
        key[n++] = *p++;
    }
    key[n] = 0;
    if (*p != '=' || n == 0)
        return GE_FORMAT;
    p++;
    quoted = *p == '"';
    if (quoted)
        p++;
    for (n = 0; quoted ? *p != 0 : *p != 0 && !gus_isspace((u8)*p); p++) {
        if (quoted && *p == '"') {
            if (p[1] != '"')
                break;
            p++;
        }
        if (n + 1 >= vsize)
            rc = GE_TOOBIG;
        else
            val[n++] = *p;
    }
    val[n] = 0;
    if (quoted) {
        if (*p != '"')
            return GE_FORMAT;
        p++;
    }
    *s = p;
    return rc;
}

static int set_number(ChDesc *d, FmNum *to, u8 flag, const char *val)
{
    FmNum n;
    u16 len = (u16)strlen(val);

    if (len == 0) {
        d->flags &= (u8)~flag;
        return 1;
    }
    if (fm_num_parse(val, len, &n) != (int)len ||
        (flag == CH_F_STEP && fm_cmp(&n, &fm_zero) <= 0))
        return GE_RANGE;
    *to = n;
    d->flags |= flag;
    return 1;
}

static int set_text(char *to, u16 size, const char *val)
{
    if (strlen(val) >= size)
        return GE_RANGE;
    strcpy(to, val);
    return 1;
}

int ch_desc_set(ChDesc *d, const char *key, const char *val)
{
    int i;

    if (strcmp(key, "kind") == 0) {
        for (i = 0; i < CH_KINDS; i++)
            if (strcmp(val, kinds[i]) == 0) {
                d->kind = (u8)i;
                return 1;
            }
        return GE_RANGE;
    }
    if (strcmp(key, "legend") == 0) {
        i = strcmp(val, "yes") == 0;
        if (!i && strcmp(val, "no") != 0)
            return GE_RANGE;
        d->flags = (u8)((d->flags & ~CH_F_LEGEND) | (i ? CH_F_LEGEND : 0));
        return 1;
    }
    if (strcmp(key, "title") == 0)
        return set_text(d->title, sizeof d->title, val);
    if (strcmp(key, "xtitle") == 0)
        return set_text(d->xtitle, sizeof d->xtitle, val);
    if (strcmp(key, "ytitle") == 0)
        return set_text(d->ytitle, sizeof d->ytitle, val);
    if (strcmp(key, "format") == 0 || strcmp(key, "xformat") == 0) {
        if (val[0] && !fm_format_ok(val))
            return GE_RANGE;
        return *key == 'x' ? set_text(d->xfmt, sizeof d->xfmt, val)
                           : set_text(d->fmt, sizeof d->fmt, val);
    }
    if (strcmp(key, "min") == 0)
        return set_number(d, &d->min, CH_F_MIN, val);
    if (strcmp(key, "max") == 0)
        return set_number(d, &d->max, CH_F_MAX, val);
    if (strcmp(key, "step") == 0)
        return set_number(d, &d->step, CH_F_STEP, val);
    return 0;
}

int ch_put(char *buf, u16 size, const char *key, const char *val)
{
    const u16 at = (u16)strlen(buf);
    u16 n = (u16)(at + strlen(key) + 5);
    const char *p;
    char *d;
    int quote = *val == 0 || *val == '"';

    for (p = val; *p; p++) {
        n = (u16)(n + (*p == '"' ? 2 : 1));
        if (gus_isspace((u8)*p))
            quote = 1;
    }
    if (n > size)
        return GE_TOOBIG;
    d = buf + at;
    if (at)
        *d++ = ' ';
    strcpy(d, key);
    d += strlen(d);
    *d++ = '=';
    if (quote)
        *d++ = '"';
    for (p = val; *p; p++) {
        if (quote && *p == '"')
            *d++ = '"';
        *d++ = *p;
    }
    if (quote)
        *d++ = '"';
    *d = 0;
    return GE_OK;
}

int ch_desc_put(const ChDesc *d, char *buf, u16 size)
{
    char num[FM_NUMTEXT];
    int rc = ch_put(buf, size, "kind", kinds[d->kind]), i;

    for (i = 0; rc == GE_OK && i < 5; i++) {
        const char *key = i == 0 ? "title" : i == 1 ? "xtitle"
            : i == 2 ? "ytitle" : i == 3 ? "format" : "xformat";
        const char *val = i == 0 ? d->title : i == 1 ? d->xtitle
            : i == 2 ? d->ytitle : i == 3 ? d->fmt : d->xfmt;

        if (*val)
            rc = ch_put(buf, size, key, val);
    }
    for (i = 0; rc == GE_OK && i < 3; i++)
        if (d->flags & (CH_F_MIN << i)) {
            (void)fm_num_text(i == 0 ? &d->min : i == 1 ? &d->max : &d->step,
                              num);
            rc = ch_put(buf, size, i == 0 ? "min" : i == 1 ? "max" : "step",
                        num);
        }
    if (rc == GE_OK && !(d->flags & CH_F_LEGEND))
        rc = ch_put(buf, size, "legend", "no");
    return rc;
}
