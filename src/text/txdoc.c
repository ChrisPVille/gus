/* txdoc.c -- documents: a text with its style names and properties. */
#include "tx_int.h"
#include "guscore.h"
#include <string.h>

typedef TxImpl DocImpl;
#define IMPL TX_IMPL

static const char builtin[TXS_USER][8] = {
    "p", "h1", "h2", "h3", "h4", "li", "li2", "li3", "ol", "ol2", "ol3",
    "quote", "code", "caption", "title", "tr", "th"
};

int tx_doc_new(TxDoc **out)
{
    TxDoc *d = (TxDoc *)mem_pcalloc(sizeof(TxDoc));

    *out = NULL;
    if (d == NULL)
        return GE_NOMEM;
    d->impl = mem_pcalloc(sizeof(DocImpl));
    if (d->impl == NULL || tx_new(&d->text) != GE_OK) {
        mem_pfree(d->impl);
        mem_pfree(d);
        return GE_NOMEM;
    }
    *out = d;
    return GE_OK;
}

void tx_doc_free(TxDoc *d)
{
    DocImpl *m;
    u16 i;

    if (d == NULL)
        return;
    m = IMPL(d);
    for (i = 0; i < m->nuser; i++)
        mem_pfree(m->user[i]);
    for (i = 0; i < m->nprop; i++)
        mem_pfree(m->prop[i]);
    tx_cmts_free(d);
    mem_pfree(m);
    tx_free(d->text);
    mem_pfree(d);
}

int tx_doc_copy(TxDoc **out, const TxDoc *from, int (*fn)(u16 permille))
{
    TxDoc *d = (TxDoc *)mem_pcalloc(sizeof(TxDoc));
    int i, rc = GE_OK;

    *out = NULL;
    if (d == NULL)
        return GE_NOMEM;
    d->impl = mem_pcalloc(sizeof(DocImpl));
    if (d->impl == NULL) {
        mem_pfree(d);
        return GE_NOMEM;
    }
    for (i = TXS_USER; i < tx_style_count(from) && rc >= 0; i++)
        rc = tx_style_id(d, tx_style_name(from, i), 1);
    for (i = 0; i < tx_prop_count(from) && rc >= 0; i++)
        rc = tx_prop_set(d, tx_prop_key(from, i), tx_prop_value(from, i));
    if (rc >= 0)
        rc = tx_cmts_copy(d, from);
    if (rc == GE_OK)
        rc = tx_store_copy(&d->text, from->text, fn);
    if (rc != GE_OK) {
        tx_doc_free(d);
        return rc;
    }
    *out = d;
    return GE_OK;
}

void tx_doc_share(TxDoc *d, int on)
{
    IMPL(d)->shared = (u8)(on != 0);
}

int tx_name_ok(const u8 *s, u16 n)
{
    if (n == 0 || n > TX_KEY_MAX)
        return 0;
    for (; n > 0; n--, s++)
        if (!gus_islower(*s) && !gus_isdigit(*s) && *s != '_' && *s != '-')
            return 0;
    return 1;
}

/* ---- styles ---- */

const char *tx_style_name(const TxDoc *d, int id)
{
    const DocImpl *m = IMPL(d);

    if (id < 0 || id >= TXS_USER + (int)m->nuser)
        return NULL;
    return id < TXS_USER ? builtin[id] : m->user[id - TXS_USER];
}

int tx_style_id(TxDoc *d, const char *name, int add)
{
    DocImpl *m = IMPL(d);
    char *copy;
    size_t len;
    int i;

    for (i = 0; i < TXS_USER; i++)
        if (strcmp(builtin[i], name) == 0)
            return i;
    for (i = 0; i < (int)m->nuser; i++)
        if (strcmp(m->user[i], name) == 0)
            return TXS_USER + i;
    if (!add)
        return GE_NOTFOUND;
    len = strlen(name);
    /* CONTRACT NOTE: a name that is no valid style name gives GE_RANGE, and
     * GE_NOMEM is possible as well. */
    if (len > TX_KEY_MAX || !tx_name_ok((const u8 *)name, (u16)len))
        return GE_RANGE;
    if (m->nuser == TXS_MAX - TXS_USER)
        return GE_TOOBIG;
    copy = (char *)mem_palloc((u16)(len + 1));
    if (copy == NULL)
        return GE_NOMEM;
    memcpy(copy, name, len + 1);
    m->user[m->nuser++] = copy;
    return TXS_USER + (int)m->nuser - 1;
}

int tx_style_count(const TxDoc *d)
{
    return TXS_USER + (int)IMPL(d)->nuser;
}

/* Exchanges the styles a and b of all paragraphs. */
static int swap_paras(TxStore *t, u16 a, u16 b)
{
    u32 pos, len = tx_len(t);
    u16 id;
    int rc = GE_OK;

    for (pos = 0; pos < len && rc == GE_OK; pos++) {
        pos = tx_para_end(t, pos);
        id = (u16)(tx_attr(t, pos) & TXP_STYLE);
        if (id == a || id == b)
            rc = tx_set_pattr(t, pos, 1, TXP_STYLE, id == a ? b : a);
    }
    return rc;
}

int tx_style_renumber(TxDoc *d, int id, const char *name)
{
    DocImpl *m = IMPL(d);
    char *s;
    int now;

    if (id < TXS_USER || id > tx_style_count(d))
        return GE_RANGE;
    now = tx_style_id(d, name, 1);
    if (now < 0 || now == id)
        return now < 0 ? now : GE_OK;
    if (now < TXS_USER)
        return GE_RANGE;
    s = m->user[id - TXS_USER];
    m->user[id - TXS_USER] = m->user[now - TXS_USER];
    m->user[now - TXS_USER] = s;
    return swap_paras(d->text, (u16)id, (u16)now);
}

/* ---- properties ----
 * A removed property stays in the list, marked `gone`, so that setting it
 * again (undo) puts it back in its old place in the file. */

/* Index of a key, removed or not; nprop if it is not there. */
static u16 find_prop(const DocImpl *m, const char *key)
{
    u16 i;

    for (i = 0; i < m->nprop; i++)
        if (strcmp(m->prop[i]->key, key) == 0)
            break;
    return i;
}

/* Properties that are not removed. */
static u16 live_props(const DocImpl *m)
{
    u16 i, n = 0;

    for (i = 0; i < m->nprop; i++)
        if (!m->prop[i]->gone)
            n++;
    return n;
}

/* Property number i of those not removed, or NULL. */
static const TxProp *nth_prop(const TxDoc *d, int i)
{
    const DocImpl *m = IMPL(d);
    u16 k;

    if (i < 0)
        return NULL;
    for (k = 0; k < m->nprop; k++)
        if (!m->prop[k]->gone && i-- == 0)
            return m->prop[k];
    return NULL;
}

/* Puts a new record into the list in place of the one with the same key, or
 * at the end. There must be fewer than TX_PROPS_MAX live properties if the
 * key is new. */
static void put_prop(DocImpl *m, TxProp *p)
{
    u16 i = find_prop(m, p->key);

    if (i == m->nprop && i == TX_PROPS_MAX) {
        for (i = 0; !m->prop[i]->gone; i++)
            ;
        mem_pfree(m->prop[i]);
        m->nprop--;
        memmove(&m->prop[i], &m->prop[i + 1],
                (u16)((m->nprop - i) * sizeof m->prop[0]));
        i = m->nprop;
    }
    if (i == m->nprop)
        m->nprop++;
    else
        mem_pfree(m->prop[i]);
    p->next = NULL;
    m->prop[i] = p;
}

static TxProp *new_prop(const u8 *key, u16 klen, const u8 *value, u16 n)
{
    TxProp *p = (TxProp *)mem_palloc((u16)(sizeof(TxProp) + n));

    if (p == NULL)
        return NULL;
    p->next = NULL;
    p->gone = 0;
    memcpy(p->key, key, klen);
    p->key[klen] = '\0';
    if (n > 0)
        memcpy(p->value, value, n);
    p->value[n] = '\0';
    return p;
}

const char *tx_prop_get(const TxDoc *d, const char *key)
{
    const DocImpl *m = IMPL(d);
    u16 i = find_prop(m, key);

    return i < m->nprop && !m->prop[i]->gone ? m->prop[i]->value : NULL;
}

/* CONTRACT NOTE: an empty value is kept as an empty property, because
 * "%key" lines with nothing after them are legal in a file and must survive;
 * NULL removes the property. In TXO_PROP the empty value removes it. */
int tx_prop_set(TxDoc *d, const char *key, const char *value)
{
    DocImpl *m = IMPL(d);
    TxProp *p;
    u16 i;
    size_t klen = strlen(key), n;

    if (klen > TX_KEY_MAX || !tx_name_ok((const u8 *)key, (u16)klen))
        return GE_RANGE;
    i = find_prop(m, key);
    if (value == NULL) {
        if (i < m->nprop)
            m->prop[i]->gone = 1;
        return GE_OK;
    }
    n = strlen(value);
    if (n > TX_VALUE_MAX)
        return GE_TOOBIG;
    if ((i == m->nprop || m->prop[i]->gone) &&
        live_props(m) >= TX_PROPS_MAX)
        return GE_TOOBIG;
    p = new_prop((const u8 *)key, (u16)klen, (const u8 *)value, (u16)n);
    if (p == NULL)
        return GE_NOMEM;
    put_prop(m, p);
    return GE_OK;
}

int tx_prop_count(const TxDoc *d)
{
    return (int)live_props(IMPL(d));
}

const char *tx_prop_key(const TxDoc *d, int i)
{
    const TxProp *p = nth_prop(d, i);

    return p != NULL ? p->key : NULL;
}

const char *tx_prop_value(const TxDoc *d, int i)
{
    const TxProp *p = nth_prop(d, i);

    return p != NULL ? p->value : NULL;
}

/* ---- property changes of operations ---- */

void tx_props_drop(TxProp *list)
{
    TxProp *p;

    while ((p = list) != NULL) {
        list = p->next;
        mem_pfree(p);
    }
}

/* Nonzero if key has a value in the document or gets one in the list. */
static int will_live(const TxDoc *d, const TxProp *list, const char *key)
{
    for (; list != NULL; list = list->next)
        if (!list->gone && strcmp(list->key, key) == 0)
            return 1;
    return tx_prop_get(d, key) != NULL;
}

int tx_props_prepare(const TxDoc *d, const u8 *op, u16 n, TxProp **list)
{
    TxScan s;
    TxComp c;
    TxProp *head = NULL, *last = NULL, *p;
    u16 live = live_props(IMPL(d));
    int rc = GE_OK;

    s.p = op;
    s.end = op + n;
    while (rc == GE_OK && tx_comp_next(&s, &c) > 0) {
        if (c.kind != TXO_PROP)
            continue;
        p = new_prop(c.key, c.klen, c.data, c.size);
        if (p == NULL) {
            rc = GE_NOMEM;
            break;
        }
        p->gone = (u8)(c.size == 0);
        /* Counts as if nothing were removed: simple, and never too low. */
        if (!p->gone && !will_live(d, head, p->key) && ++live > TX_PROPS_MAX)
            rc = GE_TOOBIG;
        if (last == NULL)
            head = p;
        else
            last->next = p;
        last = p;
    }
    if (rc != GE_OK) {
        tx_props_drop(head);
        head = NULL;
    }
    *list = head;
    return rc;
}

void tx_props_commit(TxDoc *d, TxProp *list)
{
    DocImpl *m = IMPL(d);
    TxProp *p;
    u16 i;

    while ((p = list) != NULL) {
        list = p->next;
        if (p->gone) {
            i = find_prop(m, p->key);
            if (i < m->nprop)
                m->prop[i]->gone = 1;
            mem_pfree(p);
        } else {
            put_prop(m, p);
        }
    }
}

/* ================= documents that are shared ================= */

/* The sum of the text from *at on, of `most` characters or a few more. 0: that was the
 * last of it. A paragraph mark counts with the name of its style. */
static int sum_text(const TxDoc *d, u32 *at, u32 *sum, u16 most)
{
    u8 buf[48 * 3];
    const char *name;
    u32 pos = *at, len = tx_len(d->text), crc = *sum;
    u16 n, k, attr, id;

    while (pos < len && most > 0) {
        n = tx_run(d->text, pos, buf + 96, 48, &attr);
        pos += n;
        most = n < most ? (u16)(most - n) : 0;
        if (buf[96] == '\n') {
            id = (u16)(attr & TXP_STYLE);
            name = tx_style_name(d, id);
            if (name != NULL)
                id = gus_crc16(0xFFFF, (const u8 *)name, (u16)strlen(name));
            buf[0] = '\n';
            gus_put16(buf + 1, (u16)(attr & ~TXP_STYLE));
            gus_put16(buf + 3, id);
            crc = gus_crc32(crc, buf, 5);
            continue;
        }
        /* From the front on: what is written stays behind what is read. */
        for (k = 0; k < n; k++) {
            buf[3 * k] = buf[96 + k];
            gus_put16(buf + 3 * k + 1, attr);
        }
        crc = gus_crc32(crc, buf, (u16)(3 * n));
    }
    *at = pos;
    *sum = crc;
    return pos < len;
}

static u32 sum_str(u32 crc, const char *s)
{
    return gus_crc32(crc, (const u8 *)s, (u16)(strlen(s) + 1));
}

static u32 sum_cmts(const TxDoc *d, u32 crc)
{
    TxComment c;
    u8 buf[17];
    int i;

    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++) {
        if ((c.flags & TXC_SUG) && c.from == c.to)
            continue;
        if (c.parent != 0 && !(c.flags & TXC_SUG))
            c.from = c.to = 0;
        gus_put16(buf, c.id);
        gus_put16(buf + 2, c.parent);
        buf[4] = c.flags;
        gus_put32(buf + 5, c.from);
        gus_put32(buf + 9, c.to);
        gus_put32(buf + 13, c.time);
        crc = gus_crc32(crc, buf, sizeof buf);
        crc = sum_str(sum_str(crc, c.author), c.text);
    }
    return crc;
}

int tx_doc_sum_some(void *model, u32 *at, u32 *part, u16 most)
{
    const TxDoc *d = (const TxDoc *)model;
    const DocImpl *m = IMPL(d);
    u32 sum = 0;
    u16 i;
    u8 buf[4];

    if (sum_text(d, at, part, most))
        return GE_BUSY;
    for (i = 0; i < m->nprop; i++)
        if (!m->prop[i]->gone && strcmp(m->prop[i]->key, "rev") != 0)
            sum += sum_str(sum_str(0, m->prop[i]->key), m->prop[i]->value);
    gus_put32(buf, sum);
    *part = gus_crc32(sum_cmts(d, *part), buf, sizeof buf);
    return GE_OK;
}

u32 tx_doc_checksum(void *model)
{
    u32 at = 0, sum = 0;

    while (tx_doc_sum_some(model, &at, &sum, 0xFFFF) == GE_BUSY)
        ;
    return sum;
}

int tx_op_styles(u8 *op, u16 n, int (*fn)(void *ctx, int id), void *ctx)
{
    TxScan s, in;
    TxComp c;
    u8 *at;
    u32 v;
    int rc, id, i;

    s.p = op;
    s.end = op + n;
    while (at = op + (s.p - op), (rc = tx_comp_next(&s, &c)) > 0) {
        if (c.tag != c.kind)
            return GE_FORMAT;
        if (c.kind == TXO_INSERT && c.n > 0 && c.data[0] == '\n') {
            id = c.attr & TXP_STYLE;
            i = 0;
        } else if (c.kind == TXO_PATTR && (c.mask & TXP_STYLE) != 0) {
            id = c.value & c.mask & TXP_STYLE;
            i = 2;
            if (id != 0 && (c.mask & TXP_STYLE) != TXP_STYLE)
                return GE_FORMAT;       /* half a number */
        } else {
            continue;
        }
        if (id < TXS_USER)
            continue;
        if (id >= TXS_MAX)
            return GE_FORMAT;
        id = fn(ctx, id);
        if (id < 0)
            return id;
        /* A number has its low seven bits in the first byte, and there are
         * fewer styles than that. */
        in.p = at + 1;
        in.end = s.p;
        for (; i > 0; i--)
            (void)tx_scan_num(&in, &v, 0xFFFFFFFFUL);
        at += in.p - at;
        *at = (u8)((*at & 0x80) | id);
    }
    return rc;
}
