/* txop.c -- operations on rich text: building, checking, completing,
 * applying, inverting and mapping. The encoding is described in gustext.h,
 * the two-step way of applying in tx_int.h. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

#define FULL_BIT 0x10
#define ATTR_LIMIT 0xFFFFUL

/* ================= reading components ================= */

int tx_scan_num(TxScan *s, u32 *v, u32 max)
{
    const u8 *p = s->p;
    int n;

    if (p < s->end && *p < 0x80) {
        *v = *p;
        s->p = p + 1;
        return *v <= max;
    }
    if (s->end - p >= 2 && p[1] < 0x80) {
        *v = (u16)((u16)p[1] << 7 | (*p & 0x7F));
        s->p = p + 2;
        return *v <= max;
    }
    n = gus_vget(p, s->end, v);
    s->p = p + n;
    return n > 0 && *v <= max;
}

static int scan16(TxScan *s, u16 *v)
{
    u32 x;

    if (!tx_scan_num(s, &x, ATTR_LIMIT))
        return 0;
    *v = (u16)x;
    return 1;
}

/* A length followed by that many bytes. */
static int scan_bytes(TxScan *s, const u8 **p, u16 *n)
{
    if (!scan16(s, n) || *n > (u16)(s->end - s->p))
        return 0;
    *p = s->p;
    s->p += *n;
    return 1;
}

/* One recorded run of a deletion. */
static int scan_run(TxScan *s, u16 *attr, const u8 **p, u16 *n)
{
    return scan16(s, attr) && scan_bytes(s, p, n);
}

/* A run is free of paragraph marks or is exactly one. */
static int run_ok(const u8 *p, u16 n)
{
    return n <= 1 || memchr(p, '\n', n) == NULL;
}

/* Steps over the runs recorded by a full component and checks them; they
 * must cover exactly c->n characters. */
static int skip_record(TxScan *s, TxComp *c)
{
    const u8 *p;
    u32 left = c->n, count = 0, k;
    u16 attr, n;

    if (c->kind != TXO_DELETE && !tx_scan_num(s, &count, ATTR_LIMIT))
        return 0;
    c->data = s->p;
    if (c->kind == TXO_DELETE) {
        while (left > 0) {
            if (!scan_run(s, &attr, &p, &n) || n == 0 || n > left ||
                !run_ok(p, n))
                return 0;
            left -= n;
        }
    } else {
        for (; count > 0; count--) {
            if (!tx_scan_num(s, &k, left) || k == 0 || !scan16(s, &attr) ||
                (attr & ~c->mask) != 0)
                return 0;
            left -= k;
        }
    }
    c->size = (u16)(s->p - c->data);
    return left == 0;
}

/* The general way to read a component, which looks for the end at each byte. */
static int next_slowly(TxScan *s, TxComp *c)
{
    const u8 *p;
    int ok, i;

    if (s->p >= s->end)
        return 0;
    p = s->p;
    s->p++;
    c->tag = *p;
    if (c->tag == TXO_RETAIN) {
        c->kind = TXO_RETAIN;
        return tx_scan_num(s, &c->n, TX_MAX_LEN) ? 1 : GE_FORMAT;
    }
    c->kind = (u8)(c->tag & ~FULL_BIT);
    c->n = 0;
    switch (c->tag) {
    case TXO_DELETE:
    case TXO_DELETE_F:
        ok = tx_scan_num(s, &c->n, TX_MAX_LEN);
        break;
    case TXO_INSERT:
        ok = scan_run(s, &c->attr, &c->data, &c->size);
        c->n = c->size;
        break;
    case TXO_ATTR:
    case TXO_PATTR:
    case TXO_ATTR_F:
    case TXO_PATTR_F:
        ok = tx_scan_num(s, &c->n, TX_MAX_LEN) && scan16(s, &c->mask) &&
             scan16(s, &c->value);
        break;
    case TXO_PROP:
    case TXO_PROP_F:
        ok = scan_bytes(s, &c->key, &c->klen) &&
             scan_bytes(s, &c->data, &c->size);
        c->old = NULL;
        c->olen = 0;
        if (ok && c->tag == TXO_PROP_F)
            ok = scan_bytes(s, &c->old, &c->olen);
        break;
    case TXO_CMT:
    case TXO_CMT_F:
        ok = scan16(s, &c->attr) && scan_bytes(s, &c->data, &c->size);
        c->old = NULL;
        c->olen = 0;
        if (ok && c->tag == TXO_CMT_F)
            ok = scan_bytes(s, &c->old, &c->olen);
        break;
    case TXO_ANCHOR:
    case TXO_ANCHOR_F:
        ok = scan16(s, &c->attr);
        for (i = 0; ok && i < (c->tag == TXO_ANCHOR ? 2 : 4); i++)
            ok = tx_scan_num(s, &c->at[i], TX_MAX_LEN);
        break;
    default:
        ok = 0;
    }
    if (ok && (c->tag == TXO_DELETE_F || c->tag == TXO_ATTR_F ||
               c->tag == TXO_PATTR_F))
        ok = skip_record(s, c);
    return ok ? 1 : GE_FORMAT;
}

/* Bytes that the head of any component fits into. */
#define AHEAD 24

/* The rest of a number whose first byte is not the last. */
static const u8 *long_num(const u8 *p, u32 *v)
{
    u16 r = p[-1] & 0x7F;

    if (*p < 0x80) {
        *v = r | (u16)((u16)*p << 7);
        return p + 1;
    }
    r |= (u16)((u16)(*p++ & 0x7F) << 7);
    if (*p < 0x80) {
        *v = r | (u32)*p << 14;
        return p + 1;
    }
    *v = 0xFFFFFFFFUL;          /* longer than what is read here can be */
    return p;
}

#define NUM(p, v) \
    do { \
        (v) = *(p)++; \
        if ((v) >= 0x80) \
            (p) = long_num(p, &(v)); \
    } while (0)

/* Operations are gone through again and again, and those that settle many
 * suggestions are long. What is wrong or rare is left to next_slowly(). */
int tx_comp_next(TxScan *s, TxComp *c)
{
    const u8 *p = s->p, *const end = s->end;
    u32 v, k;
    u16 n;

    if (p >= end)
        return 0;
    /* A few characters typed, and where. */
    if (*p == TXO_INSERT && end - p > 4) {
        k = 1;
        n = p[1];
        if (n >= 0x80) {
            k = 2;
            n = (u16)((n & 0x7F) | (u16)p[2] << 7);
        }
        if (p[k] < 0x80 && p[k + 1] < 0x80 &&
            p[k + 1] <= end - p - (int)(k + 2)) {
            p += k + 1;
            c->kind = c->tag = TXO_INSERT;
            c->attr = n;
            c->n = c->size = *p++;
            c->data = p;
            s->p = p + c->size;
            return 1;
        }
    }
    /* The operation of a typed character begins with it. */
    if (*p == TXO_RETAIN && end - p > 3) {
        p++;
        NUM(p, v);
        if (v <= 0x1FFFFFUL) {
            c->kind = c->tag = TXO_RETAIN;
            c->n = v;
            s->p = p;
            return 1;
        }
        return next_slowly(s, c);
    }
#ifndef GUS_DOS
    /* There this file stays in memory, and what follows, which is for long
     * operations with suggestions, costs more than its speed is worth. */
    if (end - p < AHEAD)
        return next_slowly(s, c);
    c->tag = *p++;
    NUM(p, v);
    if (v > 0x1FFFFFUL)
        return next_slowly(s, c);
    switch (c->tag) {
    case TXO_DELETE:
        c->kind = TXO_DELETE;
        c->n = v;
        c->size = 0;
        c->data = p;
        s->p = p;
        return 1;
    case TXO_CMT_F:
        c->kind = TXO_CMT;
        c->n = 0;
        c->attr = (u16)v;
        if (v > ATTR_LIMIT)
            break;
        NUM(p, v);
        if (v + 5 > (u32)(end - p))
            break;
        c->size = (u16)v;
        c->data = p;
        p += (u16)v;
        NUM(p, v);
        if (v > (u32)(end - p))
            break;
        c->olen = (u16)v;
        c->old = p;
        s->p = p + (u16)v;
        return 1;
    case TXO_ATTR_F:
    case TXO_PATTR_F:
        /* One run that covers all, as a change of what has one attribute. */
        c->kind = (u8)(c->tag & ~FULL_BIT);
        c->n = v;
        NUM(p, k);
        c->mask = (u16)k;
        if (k > ATTR_LIMIT)
            break;
        NUM(p, k);
        c->value = (u16)k;
        if (k > ATTR_LIMIT || *p++ != 1)
            break;
        c->data = p;
        NUM(p, k);
        if (k != v || k == 0)
            break;
        NUM(p, k);
        if (k > ATTR_LIMIT || (k & ~(u32)c->mask) != 0)
            break;
        c->size = (u16)(p - c->data);
        s->p = p;
        return 1;
    case TXO_DELETE_F:
        /* One run, too. */
        c->kind = TXO_DELETE;
        c->n = v;
        c->data = p;
        NUM(p, k);
        if (k > ATTR_LIMIT || *p >= 0x80)
            break;
        n = *p++;
        if (n != v || n == 0 || n > (u16)(end - p) || !run_ok(p, n))
            break;
        p += n;
        c->size = (u16)(p - c->data);
        s->p = p;
        return 1;
    }
#endif
    return next_slowly(s, c);
}

static void scan_begin(TxScan *s, const u8 *op, u16 n)
{
    s->p = op;
    s->end = op + n;
}

/* ================= writing components ================= */

/* Output buffer; once something did not fit, bad stays set. */
typedef struct Out {
    u8 *buf;
    u16 len, cap;
    int bad;
} Out;

static void out_begin(Out *o, u8 *buf, u16 len, u16 cap)
{
    o->buf = buf;
    o->len = len;
    o->cap = cap;
    o->bad = len > cap;
}

static void out_bytes(Out *o, const u8 *p, u16 n)
{
    if (o->bad || n > (u16)(o->cap - o->len)) {
        o->bad = 1;
        return;
    }
    if (n > 0)
        memcpy(o->buf + o->len, p, n);
    o->len = (u16)(o->len + n);
}

static void out_num(Out *o, u32 v)
{
    if (o->bad || (u16)(o->cap - o->len) < 5) {
        if (o->bad || gus_vlen(v) > (int)(o->cap - o->len)) {
            o->bad = 1;
            return;
        }
    }
    if (v < 0x80)
        o->buf[o->len++] = (u8)v;
    else
        o->len = (u16)(o->len + gus_vput(o->buf + o->len, v));
}

/* A tag and a number. */
static void out_head(Out *o, u8 tag, u32 n)
{
    out_num(o, tag);            /* tags are less than 128 */
    out_num(o, n);
}

static void out_run(Out *o, u16 attr, const u8 *p, u16 n)
{
    out_num(o, attr);
    out_num(o, n);
    out_bytes(o, p, n);
}

static void out_insert(Out *o, u16 attr, const u8 *p, u16 n)
{
    out_head(o, TXO_INSERT, attr);
    out_num(o, n);
    out_bytes(o, p, n);
}

static void out_attr(Out *o, u8 tag, u32 n, u16 mask, u16 value)
{
    out_head(o, tag, n);
    out_num(o, mask);
    out_num(o, value);
}

static void out_text(Out *o, const u8 *p, u16 n)
{
    out_num(o, n);
    out_bytes(o, p, n);
}

/* ---- builders ---- */

static u16 out_end(const Out *o)
{
    return (u16)(o->bad ? 0 : o->len);
}

/* Starts a one-site operation at pos. */
static void site_begin(Out *o, u8 *buf, u16 cap, u32 pos)
{
    out_begin(o, buf, 0, cap);
    if (pos > 0)
        out_head(o, TXO_RETAIN, pos);
}

/* Only the first character of text has bits of TXA_FIRST. */
static void out_first(Out *o, const u8 *text, u16 n, u16 attr)
{
    if ((attr & TXA_FIRST) && n > 1 && *text != '\n') {
        out_insert(o, attr, text++, 1);
        n--;
        attr &= (u16)~TXA_FIRST;
    }
    out_insert(o, attr, text, n);
}

u16 tx_op_insert(u8 *buf, u16 cap, u32 pos, const u8 *text, u16 n, u16 attr)
{
    Out o;

    site_begin(&o, buf, cap, pos);
    out_first(&o, text, n, attr);
    return out_end(&o);
}

u16 tx_op_delete(u8 *buf, u16 cap, u32 pos, u32 n)
{
    Out o;

    site_begin(&o, buf, cap, pos);
    out_head(&o, TXO_DELETE, n);
    return out_end(&o);
}

u16 tx_op_attr(u8 *buf, u16 cap, u32 pos, u32 n, u16 mask, u16 value)
{
    Out o;

    site_begin(&o, buf, cap, pos);
    out_attr(&o, TXO_ATTR, n, mask, value);
    return out_end(&o);
}

u16 tx_op_pattr(u8 *buf, u16 cap, u32 pos, u32 n, u16 mask, u16 value)
{
    Out o;

    site_begin(&o, buf, cap, pos);
    out_attr(&o, TXO_PATTR, n, mask, value);
    return out_end(&o);
}

u16 tx_op_prop(u8 *buf, u16 cap, const char *key, const char *value)
{
    Out o;

    out_begin(&o, buf, 0, cap);
    out_head(&o, TXO_PROP, (u32)strlen(key));
    out_bytes(&o, (const u8 *)key, (u16)strlen(key));
    out_text(&o, (const u8 *)value, (u16)strlen(value));
    return out_end(&o);
}

static void out_cmt_value(Out *o, const TxComment *c)
{
    out_num(o, c->from);
    out_num(o, c->to);
    out_num(o, c->parent);
    out_num(o, c->flags);
    out_num(o, c->time);
    out_text(o, (const u8 *)c->author, (u16)strlen(c->author));
    out_text(o, (const u8 *)c->text, (u16)strlen(c->text));
}

u16 tx_op_cmt(u8 *buf, u16 cap, const TxComment *c)
{
    return tx_op_add_cmt(buf, 0, cap, c);
}

u16 tx_op_add_cmt(u8 *buf, u16 len, u16 cap, const TxComment *c)
{
    Out o;
    u16 at, n, digits;
    u8 tmp[5];

    out_begin(&o, buf, len, cap);
    out_head(&o, TXO_CMT, c->id);
    if (c->text == NULL) {
        out_num(&o, 0);
        return out_end(&o);
    }
    at = o.len;
    out_cmt_value(&o, c);
    n = (u16)(o.len - at);
    digits = (u16)gus_vput(tmp, n);
    out_bytes(&o, tmp, digits);         /* makes room for it */
    if (!o.bad) {
        memmove(buf + at + digits, buf + at, n);
        memcpy(buf + at, tmp, digits);
    }
    return out_end(&o);
}

u16 tx_op_add_anchor(u8 *buf, u16 len, u16 cap, u16 id, u32 from, u32 to)
{
    Out o;

    out_begin(&o, buf, len, cap);
    out_head(&o, TXO_ANCHOR, id);
    out_num(&o, from);
    out_num(&o, to);
    return out_end(&o);
}

u16 tx_op_add_retain(u8 *buf, u16 len, u16 cap, u32 n)
{
    Out o;

    out_begin(&o, buf, len, cap);
    out_head(&o, TXO_RETAIN, n);
    return out_end(&o);
}

u16 tx_op_add_insert(u8 *buf, u16 len, u16 cap, const u8 *text, u16 n,
                     u16 attr)
{
    Out o;

    out_begin(&o, buf, len, cap);
    out_first(&o, text, n, attr);
    return out_end(&o);
}

u16 tx_op_add_delete(u8 *buf, u16 len, u16 cap, u32 n)
{
    Out o;

    out_begin(&o, buf, len, cap);
    out_head(&o, TXO_DELETE, n);
    return out_end(&o);
}

static u16 add_attr(u8 *buf, u16 len, u16 cap, u8 tag, u32 n, u16 mask,
                    u16 value)
{
    Out o;

    out_begin(&o, buf, len, cap);
    out_attr(&o, tag, n, mask, value);
    return out_end(&o);
}

u16 tx_op_add_attr(u8 *buf, u16 len, u16 cap, u32 n, u16 mask, u16 value)
{
    return add_attr(buf, len, cap, TXO_ATTR, n, mask, value);
}

u16 tx_op_add_pattr(u8 *buf, u16 len, u16 cap, u32 n, u16 mask, u16 value)
{
    return add_attr(buf, len, cap, TXO_PATTR, n, mask, value);
}

/* ================= checking ================= */

/* Property values are one line of text. */
static int value_ok(const u8 *p, u16 n)
{
    if (n > TX_VALUE_MAX)
        return 0;
    for (; n > 0; n--, p++)
        if (*p == 0 || *p == '\n' || *p == '\r')
            return 0;
    return 1;
}

static int comp_ok(const TxComp *c)
{
    if (c->kind == TXO_INSERT)
        return run_ok(c->data, c->size);
    if (c->kind == TXO_PROP)
        return tx_name_ok(c->key, c->klen) && value_ok(c->data, c->size) &&
               value_ok(c->old, c->olen);
    if (c->kind == TXO_CMT)
        return c->attr != 0 && tx_cmt_ok(c->data, c->size) &&
               tx_cmt_ok(c->old, c->olen);
    return 1;                   /* recorded runs were checked in reading */
}

/* What one pass over an operation finds out about it. */
typedef struct Info {
    u8 bare;                /* there are components to complete */
    u8 props;               /* there are property changes */
    u8 cmts;                /* there are changes of comments */
    u8 anchors;             /* some of them are recorded ranges */
    u16 changes;            /* number of components that change something */
    TxComp c;               /* the last of them that changes text */
    u32 pos;                /* and its position */
} Info;

/* tx_op_validate, which also fills in *info. */
static int examine(const u8 *op, u16 n, u32 len, Info *info)
{
    TxScan s;
    TxComp c;
    u32 pos = 0, added = 0, limit, room;
    int rc;

    info->bare = info->props = info->cmts = info->anchors = 0;
    info->changes = 0;
    if (n > TX_OP_MAX)
        return GE_FORMAT;
    limit = len != 0 ? len : TX_MAX_LEN;
    room = TX_MAX_LEN - (len != 0 ? GUS_MIN(len, TX_MAX_LEN) : 0);
    scan_begin(&s, op, n);
    while ((rc = tx_comp_next(&s, &c)) > 0) {
        if (c.tag == TXO_RETAIN) {
            if (c.n > limit - pos)
                return GE_RANGE;
            pos += c.n;
            continue;
        }
        if (!comp_ok(&c))
            return GE_FORMAT;
        info->changes++;
        if (c.kind == TXO_PROP) {
            info->props = 1;
        } else if (c.kind > TXO_PROP) {
            info->cmts = 1;
            if (c.tag == TXO_ANCHOR_F)
                info->anchors = 1;
        } else {
            /* Not all of the struct: this runs twice for a key. */
            info->pos = pos;
            info->c.kind = c.kind;
            info->c.n = c.n;
            info->c.attr = c.attr;
            info->c.mask = c.mask;
            info->c.value = c.value;
            info->c.data = c.data;
            info->c.size = c.size;
        }
        if (c.kind == TXO_INSERT) {
            added += c.n;
            if (pos >= limit || added > room)
                return GE_RANGE;
            continue;
        }
        if (c.tag == c.kind)
            info->bare = 1;
        if (c.n > 0) {
            if (c.n > limit - pos)
                return GE_RANGE;
            pos += c.n;
            if (c.kind == TXO_DELETE && pos == limit)
                return GE_RANGE;
        }
    }
    return rc;
}

int tx_op_validate(const u8 *op, u16 n, u32 len)
{
    Info info;

    return examine(op, n, len, &info);
}

/* ================= completing ================= */

/* Writes the characters of a deletion with their attributes. */
static void record_delete(Out *o, const TxStore *t, u32 pos, u32 n)
{
    u8 tmp[32];
    u16 k, attr, room;

    while (n > 0 && !o->bad) {
        if (n <= sizeof tmp) {              /* the usual few characters */
            k = tx_run(t, pos, tmp, (u16)n, &attr);
            out_run(o, attr, tmp, k);
            pos += k;
            n -= k;
            continue;
        }
        room = (u16)GUS_MIN(n, TX_OP_MAX);
        k = tx_run(t, pos, NULL, room, &attr);
        out_num(o, attr);
        out_num(o, k);
        if (o->bad || k > (u16)(o->cap - o->len)) {
            o->bad = 1;
            return;
        }
        (void)tx_run(t, pos, o->buf + o->len, k, &attr);
        o->len = (u16)(o->len + k);
        pos += k;
        n -= k;
    }
}

/* Writes the count and runs of the attributes a change overwrites.
 * Characters the change does not concern join the run before them. */
static void record_attr(Out *o, const TxStore *t, u32 pos, const TxComp *c)
{
    u8 tmp[5];
    u32 left = c->n, len = 0;
    u16 start = o->len, count = 0, k, attr, old = 0;
    int known = 0, digits;

    while (left > 0 && !o->bad) {
        k = tx_run(t, pos, NULL, (u16)GUS_MIN(left, 0x7FFF), &attr);
        if ((tx_char(t, pos) == '\n') == (c->kind == TXO_PATTR)) {
            attr &= c->mask;
            if (known && attr != old) {
                out_num(o, len);
                out_num(o, old);
                count++;
                len = 0;
            }
            old = attr;
            known = 1;
        }
        len += k;
        pos += k;
        left -= k;
    }
    if (len > 0) {
        out_num(o, len);
        out_num(o, old);
        count++;
    }
    /* The count goes in front of the runs. */
    digits = gus_vput(tmp, count);
    k = (u16)(o->len - start);
    out_bytes(o, tmp, (u16)digits);
    if (!o->bad) {
        memmove(o->buf + start + digits, o->buf + start, k);
        memcpy(o->buf + start, tmp, (u16)digits);
    }
}

/* Writes the value a property has before component c of the operation op:
 * the one an earlier component gives it, or the document's. */
static void record_prop(Out *o, const TxDoc *d, const u8 *op, const TxComp *c)
{
    char key[TX_KEY_MAX + 1];
    const char *value;
    const u8 *old = NULL;
    TxScan s;
    TxComp e;
    u16 n = 0;

    /* Up to this component: its cut-off head ends the scan. */
    scan_begin(&s, op, (u16)(c->key - op));
    while (tx_comp_next(&s, &e) > 0) {
        if (e.kind == TXO_PROP && e.klen == c->klen &&
            memcmp(e.key, c->key, e.klen) == 0) {
            old = e.data;
            n = e.size;
        }
    }
    if (old == NULL) {
        memcpy(key, c->key, c->klen);
        key[c->klen] = '\0';
        value = tx_prop_get(d, key);
        if (value != NULL) {
            old = (const u8 *)value;
            n = (u16)strlen(value);
        }
    }
    out_text(o, old, n);
}

/* Writes the value of a comment, or nothing if it is not there. */
static void out_cmt(Out *o, const TxDoc *d, u16 id)
{
    TxComment c;
    u32 n;
    u16 na, nt;

    if (tx_cmt_get(d, tx_cmt_find(d, id), &c) != GE_OK) {
        out_num(o, 0);
        return;
    }
    na = (u16)strlen(c.author);
    nt = (u16)strlen(c.text);
    n = (u32)gus_vlen(c.from) + gus_vlen(c.to) + gus_vlen(c.parent) +
        gus_vlen(c.flags) + gus_vlen(c.time) + gus_vlen(na) + na +
        gus_vlen(nt) + nt;
    out_num(o, n);
    out_cmt_value(o, &c);
}

/* Writes the range a comment has. */
static void record_anchor(Out *o, const TxDoc *d, u16 id)
{
    int i = tx_cmt_find(d, id);
    u32 from = 0, to = 0;

    if (i >= 0)
        (void)tx_cmt_range(d, i, &from, &to);   /* of whatever kind */
    out_num(o, from);
    out_num(o, to);
}

/* Adds the ranges of comments that a deletion touches: taking the deletion
 * back would not restore them. */
static void record_anchors(Out *o, const TxDoc *d, const u8 *op, u16 n)
{
    TxCmts *t = TX_IMPL(d)->cmts;
    TxCmt *x, *end = t->c + t->n;
    u32 from, to;

    if (!tx_cmts_mark(d, op, n))
        return;
    for (x = t->c; x < end; x++) {
        if (!x->mark)
            continue;
        x->mark = 0;
        from = x->from;
        to = x->to;
        tx_cmt_map(op, n, x, &from, &to);
        out_head(o, TXO_ANCHOR_F, x->id);
        out_num(o, from);
        out_num(o, to);
        out_num(o, x->from);
        out_num(o, x->to);
    }
}

int tx_op_complete(const TxDoc *doc, const u8 *op, u16 n, u8 *out, u16 cap,
                   u16 *outlen)
{
    TxScan s;
    TxComp c;
    Out o;
    Info info;
    const TxCmts *cmts = TX_IMPL(doc)->cmts;
    const u8 *from;
    u32 pos = 0;
    int rc;

    rc = examine(op, n, tx_len(doc->text), &info);
    if (rc != GE_OK)
        return rc;
    out_begin(&o, out, 0, cap);
    if (!info.bare)
        out_bytes(&o, op, n);
    scan_begin(&s, op, (u16)(info.bare ? n : 0));   /* else: all is done */
    from = op;
    while (tx_comp_next(&s, &c) > 0) {
        if (c.tag != c.kind || c.tag < TXO_DELETE) {
            out_bytes(&o, from, (u16)(s.p - from));
        } else {
            c.tag |= FULL_BIT;
            out_bytes(&o, &c.tag, 1);
            out_bytes(&o, from + 1, (u16)(s.p - from - 1));
            if (c.kind == TXO_DELETE)
                record_delete(&o, doc->text, pos, c.n);
            else if (c.kind == TXO_PROP)
                record_prop(&o, doc, op, &c);
            else if (c.kind == TXO_CMT)
                out_cmt(&o, doc, c.attr);
            else if (c.kind == TXO_ANCHOR)
                record_anchor(&o, doc, c.attr);
            else
                record_attr(&o, doc->text, pos, &c);
        }
        if (c.kind != TXO_INSERT)
            pos += c.n;
        from = s.p;
    }
    if (cmts != NULL && cmts->n > 0 && !info.anchors)
        record_anchors(&o, doc, op, n);
    if (o.bad)
        return GE_TOOBIG;
    *outlen = o.len;
    return GE_OK;
}

/* ================= applying ================= */

/* Reserves what the text changes need. */
static int reserve(TxStore *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    TxRes r;
    u32 pos = 0;

    tx_res_begin(&r);
    scan_begin(&s, op, n);
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_INSERT) {
            if (c.n > 0)
                tx_res_insert(t, &r, pos, c.size);
            continue;
        }
        if (c.kind == TXO_ATTR || c.kind == TXO_PATTR)
            tx_res_attr(t, &r, pos, c.n, c.mask, (u16)(c.value & c.mask),
                        c.kind == TXO_PATTR);
        pos += c.n;
    }
    return tx_res_end(t, &r);
}

/* Makes the text changes. */
static int change(TxStore *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;
    int rc = GE_OK;

    scan_begin(&s, op, n);
    while (rc == GE_OK && tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_DELETE) {
            tx_raw_delete(t, pos, c.n);
            continue;
        }
        if (c.kind == TXO_INSERT)
            rc = tx_raw_insert(t, pos, c.data, c.size, c.attr);
        else if (c.kind == TXO_ATTR || c.kind == TXO_PATTR)
            rc = tx_raw_attr(t, pos, c.n, c.mask, (u16)(c.value & c.mask),
                             c.kind == TXO_PATTR);
        pos += c.n;
    }
    return rc;
}

/* Tidies the store around every change of an applied operation. */
static void tidy_sites(TxStore *t, const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;

    tx_settle(t);
    scan_begin(&s, op, n);
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_DELETE)
            c.n = 0;
        if (c.kind != TXO_RETAIN && c.kind < TXO_PROP)
            tx_tidy(t, pos, c.n);
        pos += c.n;
    }
}

/* Applies the only change of an operation, on text. The functions of the
 * store are all-or-nothing by themselves. */
static int apply_one(TxStore *t, u32 pos, const TxComp *c)
{
    switch (c->kind) {
    case TXO_INSERT:
        return tx_insert(t, pos, c->data, c->size, c->attr);
    case TXO_DELETE:
        return tx_delete(t, pos, c->n);
    case TXO_ATTR:
        return tx_set_attr(t, pos, c->n, c->mask, c->value);
    default:
        return tx_set_pattr(t, pos, c->n, c->mask, c->value);
    }
}

int tx_op_apply(TxDoc *doc, const u8 *op, u16 n)
{
    TxStore *t = doc->text;
    const TxCmts *cmts = TX_IMPL(doc)->cmts;
    TxProp *list = NULL;
    TxBody *bodies = NULL;
    Info info;
    int rc;

    rc = examine(op, n, t->len, &info);
    if (rc != GE_OK || info.changes == 0)
        return rc;
    if (info.changes == 1 && !info.props && !info.cmts &&
        (info.c.kind != TXO_INSERT || info.c.size <= TX_CHUNK)) {
        rc = apply_one(t, info.pos, &info.c);
        if (cmts != NULL && rc == GE_OK && info.c.kind < TXO_ATTR)
            tx_cmts_commit(doc, op, n, 0, NULL);
        return rc;
    }

    rc = reserve(t, op, n);
    if (rc == GE_OK && info.cmts)
        rc = tx_cmts_prepare(doc, op, n, &bodies);
    if (rc == GE_OK && info.props)
        rc = tx_props_prepare(doc, op, n, &list);
    if (rc != GE_OK) {
        tx_cmts_drop(bodies);
        tx_settle(t);
        return rc;
    }
    if (info.props)
        tx_props_commit(doc, list);
    rc = change(t, op, n);
    if (t->untidy)
        tidy_sites(t, op, n);
    tx_cmts_commit(doc, op, n, info.cmts, bodies);
    return rc;
}

/* ================= inverting ================= */

/* The inverse of an attribute change: each stretch gets its old bits back.
 * Stretches that had the new value already are left alone, which keeps the
 * inverse of a mixed selection small. */
static void invert_attr(Out *o, const TxComp *c)
{
    TxScan s;
    u32 len;
    u16 old, value = (u16)(c->value & c->mask);

    scan_begin(&s, c->data, c->size);
    while (s.p < s.end && tx_scan_num(&s, &len, TX_MAX_LEN) &&
           scan16(&s, &old)) {
        if (old == value) {
            out_head(o, TXO_RETAIN, len);
            continue;
        }
        out_attr(o, c->tag, len, c->mask, old);
        out_num(o, 1);
        out_num(o, len);
        out_num(o, value);
    }
}

static void turn_round(u8 *p, u16 n)
{
    u8 *q = p + n, c;

    while (p + 1 < q) {
        c = *p;
        *p++ = *--q;
        *q = c;
    }
}

/* The inverse of a change of a property or comment, put in front of what is
 * there: several changes of one must be taken back in reverse order. */
static void invert_other(Out *o, const TxComp *c)
{
    const u16 was = o->len;

    if (c->kind == TXO_ANCHOR) {
        out_head(o, TXO_ANCHOR_F, c->attr);
        out_num(o, c->at[2]);
        out_num(o, c->at[3]);
        out_num(o, c->at[0]);
        out_num(o, c->at[1]);
    } else {
        if (c->kind == TXO_PROP) {
            out_head(o, TXO_PROP_F, c->klen);
            out_bytes(o, c->key, c->klen);
        } else {
            out_head(o, TXO_CMT_F, c->attr);
        }
        out_text(o, c->old, c->olen);
        out_text(o, c->data, c->size);
    }
    if (o->bad || was == 0)
        return;
    turn_round(o->buf, was);
    turn_round(o->buf + was, (u16)(o->len - was));
    turn_round(o->buf, o->len);
}

int tx_op_invert(const u8 *op, u16 n, u8 *out, u16 cap, u16 *outlen)
{
    TxScan s, runs;
    TxComp c;
    Out o;
    const u8 *p;
    u16 attr, k;
    int rc = tx_op_validate(op, n, 0);

    if (rc != GE_OK)
        return rc;
    scan_begin(&s, op, n);
    out_begin(&o, out, 0, cap);
    while (tx_comp_next(&s, &c) > 0) {
        switch (c.tag) {
        case TXO_RETAIN:
            out_head(&o, TXO_RETAIN, c.n);
            break;
        case TXO_INSERT:
            out_head(&o, TXO_DELETE_F, c.n);
            if (c.n > 0)
                out_run(&o, c.attr, c.data, c.size);
            break;
        case TXO_DELETE_F:
            scan_begin(&runs, c.data, c.size);
            while (runs.p < runs.end && scan_run(&runs, &attr, &p, &k))
                out_insert(&o, attr, p, k);
            break;
        case TXO_ATTR_F:
        case TXO_PATTR_F:
            invert_attr(&o, &c);
            break;
        case TXO_PROP_F:
        case TXO_CMT_F:
        case TXO_ANCHOR_F:
            invert_other(&o, &c);
            break;
        default:
            return GE_FORMAT;       /* a bare component */
        }
    }
    if (o.bad)
        return GE_TOOBIG;
    *outlen = o.len;
    return GE_OK;
}

/* ================= positions ================= */

u32 tx_op_map(const u8 *op, u16 n, u32 pos, int after)
{
    TxScan s;
    TxComp c;
    u32 left = pos, to = 0;     /* still to walk; position after op */

    scan_begin(&s, op, n);
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind >= TXO_PROP)
            continue;
        if (c.kind == TXO_INSERT) {
            if (left == 0 && !after)
                break;
            to += c.n;
            continue;
        }
        if (left < c.n)
            return c.kind == TXO_DELETE ? to : to + left;
        left -= c.n;
        if (c.kind != TXO_DELETE)
            to += c.n;
    }
    return to + left;
}

int tx_op_span(const u8 *op, u16 n, u32 *from, u32 *to, i32 *delta)
{
    TxScan s;
    TxComp c;
    u32 pos = 0;
    int any = 0;

    *from = *to = 0;
    *delta = 0;
    scan_begin(&s, op, n);
    while (tx_comp_next(&s, &c) > 0) {
        if (c.kind == TXO_PROP || c.n == 0)
            continue;
        if (c.kind != TXO_RETAIN && !any) {
            any = 1;
            *from = pos;
        }
        if (c.kind == TXO_DELETE)
            *delta -= (i32)c.n;
        else
            pos += c.n;
        if (c.kind == TXO_INSERT)
            *delta += (i32)c.n;
        if (c.kind != TXO_RETAIN)
            *to = pos;
    }
    return any;
}

int tx_op_extent(const u8 *op, u16 n, u32 *from, u32 *to)
{
    i32 delta;

    return tx_op_span(op, n, from, to, &delta);
}

i32 tx_op_delta(const u8 *op, u16 n)
{
    u32 from, to;
    i32 delta;

    (void)tx_op_span(op, n, &from, &to, &delta);
    return delta;
}

u16 tx_op_kinds(const u8 *op, u16 n)
{
    TxScan s;
    TxComp c;
    u16 kinds = 0;

    scan_begin(&s, op, n);
    while (tx_comp_next(&s, &c) > 0)
        if (c.kind != TXO_RETAIN)
            kinds |= (u16)(1U << c.kind);
    return kinds;
}
