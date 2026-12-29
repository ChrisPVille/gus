/* rechead.c -- the header lines of a record file: schema and properties. */
#include "rec_int.h"
#include <string.h>

/* ================= lines ================= */

static u16 line_len(const char *p)
{
    u16 n;

    for (n = 0; p[n] && p[n] != '\n'; n++)
        ;
    return n;
}

static const char *next_line(const char *p)
{
    p += line_len(p);
    return *p ? p + 1 : p;
}

/* Value of a line if it is `%key`, NULL if it is not. */
static const char *value_of(const char *p, const char *key)
{
    u16 k = (u16)strlen(key);

    if (*p != '%' || strncmp(p + 1, key, k) != 0)
        return NULL;
    p += 1 + k;
    return *p == ' ' ? p + 1 : *p == '\n' || *p == 0 ? p : NULL;
}

const char *rec_head_find(const char *head, const char *key, u16 *n)
{
    const char *v;

    for (; head != NULL && *head; head = next_line(head)) {
        v = value_of(head, key);
        if (v != NULL) {
            *n = line_len(v);
            return v;
        }
    }
    *n = 0;
    return NULL;
}

/* Puts a line in place of n bytes of the header at `at`. */
static int put_line(RecSet *s, u16 at, u16 n, const char *key,
                    const char *value, u16 k)
{
    char *b;
    u16 len = (u16)strlen(key);
    int rc;

    if (k == 0)
        return rec_buf_put(&s->head, at, n, "", 0);
    if (k > REC_TEXT_MAX)
        return GE_TOOBIG;
    b = (char *)mem_palloc((u16)(len + k + 3));
    if (b == NULL)
        return GE_NOMEM;
    b[0] = '%';
    memcpy(b + 1, key, len);
    b[len + 1] = ' ';
    memcpy(b + len + 2, value, k);
    b[len + 2 + k] = '\n';
    rc = rec_buf_put(&s->head, at, n, b, (u16)(len + k + 3));
    mem_pfree(b);
    return rc;
}

/* The same for the line with the value v, or a new one if v is NULL. */
static int replace(RecSet *s, const char *v, const char *key,
                   const char *value, u16 k)
{
    u16 at = s->head.len, n = 0;

    if (v != NULL) {
        for (; v > s->head.p && v[-1] != '\n'; v--)
            ;
        at = (u16)(v - s->head.p);
        n = (u16)(next_line(v) - v);
    }
    return put_line(s, at, n, key, value, k);
}

int rec_head_set(RecSet *s, const char *key, const char *value, u16 n)
{
    u16 old;

    return replace(s, rec_head_find(s->head.p, key, &old), key, value, n);
}

/* ================= definitions of fields ================= */

const char *rec_head_def(const RecSet *s, int i, u16 *n)
{
    const char *p = s->head.p, *v;

    for (; p != NULL && *p; p = next_line(p)) {
        v = value_of(p, "field");
        if (v != NULL && i-- == 0) {
            *n = line_len(v);
            return v;
        }
    }
    *n = 0;
    return NULL;
}

int rec_head_def_set(RecSet *s, int i, const char *def, u16 n)
{
    u16 old;

    return replace(s, rec_head_def(s, i, &old), "field", def, n);
}

static const char *const types[] = {
    "text", "memo", "int", "date", "time", "stamp", "bool", "choice", "tags",
    "ref"
};

/* A definition line in its parts. */
typedef struct Def {
    const char *name, *type, *args, *label;
    u16 nname, ntype, nargs, nlabel;
    u8 width;
} Def;

static void split(Def *d, const char *p, u16 n)
{
    const char *end = p + n;

    memset(d, 0, sizeof *d);
    for (d->name = p; p < end && *p != ' '; p++)
        ;
    d->nname = (u16)GUS_MIN(p - d->name, REC_NAME_MAX - 1);
    while (p < end && *p == ' ')
        p++;
    for (d->type = p; p < end && gus_isalnum((u8)*p); p++)
        ;
    d->ntype = (u16)(p - d->type);
    d->args = p;
    if (p < end && *p == '(') {
        for (d->args = ++p; p < end && *p != ')'; p++)
            ;
        d->nargs = (u16)(p - d->args);
        p += p < end;
    }
    if (p < end && *p == ':')
        for (p++; p < end && gus_isdigit((u8)*p) && d->width < 20; p++)
            d->width = (u8)(d->width * 10 + (*p - '0'));
    while (p < end && *p != ' ')
        p++;
    while (p < end && *p == ' ')
        p++;
    d->label = p;
    d->nlabel = (u16)(end - p);
}

int rec_def_ok(const char *def, u16 n)
{
    Def d;
    u16 i;

    split(&d, def, n);
    for (i = 0; i < n; i++)
        if ((u8)def[i] < ' ')
            return 0;
    for (i = 0; i < d.nname; i++)
        if (!gus_isalnum((u8)d.name[i]) && d.name[i] != '_')
            return 0;
    return d.nname > 0 && d.ntype > 0;
}

static const char *keep(char **to, const char *s, u16 n)
{
    char *p = *to;

    memcpy(p, s, n);
    p[n] = 0;
    *to = p + n + 1;
    return p;
}

/* The order of the file from its %sort line. */
static void read_sort(RecSet *s)
{
    char name[REC_NAME_MAX];
    u16 n, k;
    const char *p = rec_head_find(s->head.p, "sort", &n), *end = p + n;
    int f;

    memset(&s->sort, 0, sizeof s->sort);
    s->nlead = 0;
    while (p != NULL && p < end && s->sort.n < 3) {
        if (*p == ' ') {
            p++;
            continue;
        }
        if (*p == '-') {
            s->sort.desc |= (u8)(1 << s->sort.n);
            p++;
        }
        for (k = 0; p + k < end && p[k] != ' '; k++)
            if (k < sizeof name - 1)
                name[k] = p[k];
        name[GUS_MIN(k, sizeof name - 1)] = 0;
        p += k;
        f = rec_field(s, name);
        if (f >= 0)
            s->sort.field[s->sort.n++] = (u8)f;
        else
            s->sort.desc &= (u8)~(1 << s->sort.n);
    }
    for (k = 0; k < s->sort.n; k++)
        if (s->sort.field[k] != k)
            return;
    if (s->sort.desc == 0)
        s->nlead = s->sort.n;
}

/* The value of the next line that defines a field, from *p on, which is moved
 * behind it; NULL after the last. */
static const char *next_def(const char **p, u16 *n)
{
    const char *v = NULL;

    while (v == NULL && *p != NULL && **p) {
        v = value_of(*p, "field");
        *n = line_len(*p);
        if (v != NULL)
            *n = (u16)(*n - (v - *p));
        *p = v != NULL ? v + *n : *p + *n;
        *p += **p != 0;
    }
    return v;
}

int rec_head_parse(RecSet *s)
{
    const char *p, *at;
    u16 n, i, t, count = 0;
    u32 bytes = 0;
    RecField *f;
    char *to;
    Def d;

    for (at = s->head.p; next_def(&at, &n) != NULL; ) {
        count++;
        bytes += n + 4;
    }
    if (count > REC_FIELDS || bytes > 16000)
        return GE_TOOBIG;
    f = (RecField *)mem_pcalloc((u16)(count * sizeof *f + bytes + 1));
    if (f == NULL)
        return GE_NOMEM;
    to = (char *)(f + count);
    for (i = 0, at = s->head.p; i < count; i++) {
        p = next_def(&at, &n);
        split(&d, p, n);
        f[i].name = keep(&to, d.name, d.nname);
        f[i].label = keep(&to, d.nlabel ? d.label : d.name,
                          d.nlabel ? d.nlabel : d.nname);
        f[i].args = keep(&to, d.args, d.nargs);
        f[i].width = d.width;
        for (t = 0; t < GUS_COUNT(types); t++)
            if (strlen(types[t]) == d.ntype &&
                strncmp(types[t], d.type, d.ntype) == 0)
                f[i].type = (u8)t;
    }
    mem_pfree(s->field);
    s->field = f;
    s->nfields = (u8)count;
    read_sort(s);
    return GE_OK;
}

int rec_head_merge(RecSet *s, const char *schema)
{
    char name[REC_NAME_MAX];
    const char *p, *v;
    u16 n, k;
    int rc = GE_OK;

    for (p = schema; *p && rc == GE_OK; p = next_line(p)) {
        n = line_len(p);
        v = value_of(p, "field");
        for (k = 0; v == NULL && p[k + 1] > ' ' && k < sizeof name - 1; k++)
            name[k] = p[k + 1];
        for (; v != NULL && v[k] > ' ' && k < sizeof name - 1; k++)
            name[k] = v[k];
        name[k] = 0;
        if (v != NULL ? rec_field(s, name) < 0
                      : rec_head_find(s->head.p, name, &k) == NULL) {
            rc = rec_buf_add(&s->head, p, n);
            if (rc == GE_OK)
                rc = rec_buf_add(&s->head, "\n", 1);
        }
    }
    return rc;
}

/* ================= for the modules ================= */

int rec_field_count(const RecSet *s)
{
    return s->nfields;
}

const RecField *rec_field_info(const RecSet *s, int field)
{
    return &s->field[field];
}

int rec_field(const RecSet *s, const char *name)
{
    int i;

    for (i = 0; i < s->nfields; i++)
        if (strcmp(s->field[i].name, name) == 0)
            return i;
    return -1;
}

int rec_choice(const RecSet *s, int field, int i, char *buf, u16 size)
{
    const char *p = s->field[field].args;
    u16 n;

    for (; i > 0 && *p; p++)
        i -= *p == '|';
    for (n = 0; p[n] && p[n] != '|'; n++)
        if (n + 1U < size)
            buf[n] = p[n];
    buf[GUS_MIN(n, size - 1U)] = 0;
    return n > 0;
}

void rec_prop(const RecSet *s, const char *key, char *buf, u16 size)
{
    u16 n;
    const char *v = rec_head_find(s->head.p, key, &n);

    buf[0] = 0;
    if (v != NULL)
        gus_strlcpy(buf, v, (u16)GUS_MIN(size, n + 1U));
}
