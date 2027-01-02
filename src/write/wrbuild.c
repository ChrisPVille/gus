/* wrbuild.c -- building a text from front to back, and small helpers for the
 * files listed in wrext.h. */
#include "guschar.h"
#include "wr_int.h"
#include <string.h>

/* ================= building ================= */

int wr_bld_begin(WrBld *b)
{
    b->n = b->attr = 0;
    b->rc = tx_doc_new(&b->d);
    return b->rc;
}

static void put_out(WrBld *b)
{
    if (b->n > 0 && b->rc == GE_OK)
        b->rc = tx_insert(b->d->text, tx_len(b->d->text) - 1, b->buf, b->n,
                          b->attr);
    b->n = 0;
}

void wr_bld_text(WrBld *b, const u8 *s, u16 n, u16 attr)
{
    u16 k;

    if (n == 0)
        return;
    if (attr & TXA_FIRST) {     /* only the first character begins a part */
        put_out(b);
        b->attr = attr;
        b->buf[b->n++] = *s++;
        put_out(b);
        attr &= (u16)~TXA_FIRST;
        if (--n == 0)
            return;
    }
    if (attr != b->attr)
        put_out(b);
    b->attr = attr;
    while (n > 0 && b->rc == GE_OK) {
        if (b->n == sizeof b->buf)
            put_out(b);
        k = (u16)GUS_MIN(n, sizeof b->buf - b->n);
        memcpy(b->buf + b->n, s, k);
        b->n = (u16)(b->n + k);
        s += k;
        n = (u16)(n - k);
    }
}

void wr_bld_str(WrBld *b, const char *s, u16 attr)
{
    wr_bld_text(b, (const u8 *)s, (u16)strlen(s), attr);
}

void wr_bld_para(WrBld *b, u16 pattr)
{
    static const u8 mark[1] = { '\n' };

    put_out(b);
    if (b->rc == GE_OK)
        b->rc = tx_insert(b->d->text, tx_len(b->d->text) - 1, mark, 1, pattr);
}

void wr_bld_cell(WrBld *b, u16 attr)
{
    static const u8 tab[1] = { '\t' };

    wr_bld_text(b, tab, 1, attr);
}

u16 wr_bld_style(WrBld *b, const char *name)
{
    int id = b->rc == GE_OK ? tx_style_id(b->d, name, 1) : TXS_P;

    return (u16)(id < 0 ? TXS_P : id);
}

int wr_bld_open(const WrBld *b)
{
    const TxStore *t = b->d->text;
    const u32 len = tx_len(t);

    return b->n > 0 || (len > 1 && tx_char(t, len - 2) != '\n');
}

u16 wr_bld_pattr(WrBld *b, const TxDoc *src, u16 pattr)
{
    const u16 id = pattr & TXP_STYLE;
    const char *name;

    if (id < TXS_USER)
        return pattr;
    name = tx_style_name(src, id);
    return (u16)((pattr & ~TXP_STYLE) |
                 wr_bld_style(b, name != NULL ? name : "p"));
}

void wr_bld_copy(WrBld *b, const TxDoc *src, u32 from, u32 to)
{
    u8 buf[200];
    u16 n, attr;

    while (from < to && b->rc == GE_OK) {
        n = tx_run(src->text, from, buf, (u16)GUS_MIN(to - from, sizeof buf),
                   &attr);
        if (n == 0)
            break;
        from += n;
        if (buf[0] == '\n')
            wr_bld_para(b, wr_bld_pattr(b, src, attr));
        else
            wr_bld_text(b, buf, n, attr);
    }
}

void wr_bld_props(WrBld *b, const TxDoc *src)
{
    static const char *const own[] = { "rev", "history", "data" };
    const char *key;
    int i;
    u16 k;

    for (i = 0; i < tx_prop_count(src) && b->rc == GE_OK; i++) {
        key = tx_prop_key(src, i);
        for (k = 0; k < GUS_COUNT(own) && strcmp(key, own[k]) != 0; k++)
            ;
        if (k == GUS_COUNT(own))
            b->rc = tx_prop_set(b->d, key, tx_prop_value(src, i));
    }
}

int wr_bld_end(WrBld *b, int rc, TxDoc **out)
{
    TxStore *t = b->d->text;
    u32 len;
    u16 pattr;

    put_out(b);
    if (b->rc == GE_OK)
        b->rc = rc;
    if (b->rc == GE_OK) {
        /* The text began with a mark, which is one too many. */
        len = tx_len(t);
        if (len > 1 && tx_char(t, len - 2) == '\n') {
            pattr = tx_attr(t, len - 2);
            b->rc = tx_delete(t, len - 2, 1);
            if (b->rc == GE_OK)
                b->rc = tx_set_pattr(t, len - 2, 1, 0xFFFFU, pattr);
        }
    }
    if (b->rc != GE_OK) {
        tx_doc_free(b->d);
        *out = NULL;
        return b->rc;
    }
    *out = b->d;
    return GE_OK;
}

/* ================= helpers ================= */

int wr_pair(const char *list, const char *key, char *buf, u16 size)
{
    const u16 n = (u16)strlen(key);
    u16 k;

    while (*list) {
        if (gus_strnicmp(list, key, n) == 0 && list[n] == '=') {
            list += n + 1;
            for (k = 0; list[k] && list[k] != '|' && k < size - 1; k++)
                buf[k] = list[k];
            buf[k] = 0;
            return 1;
        }
        while (*list && *list++ != '|')
            ;
    }
    return 0;
}

int wr_rel_path(char *buf, u16 size, const char *doc, const char *file)
{
    const u16 dir = (u16)(os_path_base(doc) - doc);

    if (file[0] == '/' || file[0] == '\\' || dir == 0 ||
        (file[0] != 0 && file[1] == ':'))
        return os_path_abs(buf, size, file);
    if (dir + strlen(file) >= size)
        return GE_TOOBIG;
    memcpy(buf, doc, dir);
    gus_strlcpy(buf + dir, file, (u16)(size - dir));
    return GE_OK;
}

const char *wr_rel_name(const char *doc, const char *file)
{
    const u16 dir = (u16)(os_path_base(doc) - doc);

    return dir > 0 && strncmp(doc, file, dir) == 0 ? file + dir : file;
}

u16 wr_part(const TxStore *t, u32 from, u32 to, u16 bit)
{
    const u32 end = tx_part_end(t, from, bit);

    return (u16)GUS_MIN(GUS_MIN(end, to) - from, 0xFFFFUL);
}

u16 wr_run(const TxStore *t, u32 from, u8 *buf, u16 n, u16 *attr, u16 *skip)
{
    u32 edge, u;

    *skip = 0;
    n = tx_run(t, from, buf, n, attr);
    if (n == 0 || (*attr & TXA_FIELD))
        return n;
    edge = tx_tag_edge(t, from + n, 0);
    if (edge > from)
        n = (u16)(edge - from);
    if ((*attr & TXA_RAW) && n > 2 && buf[0] == '\\' && buf[1] == 'c' &&
        ch_tag(buf + 2, (u16)(n - 2), &u) != 0)
        *skip = 2;
    return n;
}

int wr_set_prop(WrDoc *d, const char *key, const char *value, int *join)
{
    u8 *op;
    const char *old = tx_prop_get(d->tx, key);
    int rc;

    if (strcmp(old != NULL ? old : "", value) == 0)
        return GE_OK;
    op = (u8 *)mem_palloc(320);
    if (op == NULL)
        return GE_NOMEM;
    rc = wr_apply(d, op, tx_op_prop(op, 320, key, value), join);
    mem_pfree(op);
    return rc;
}

int wr_para_is(const TxDoc *tx, u32 pos, const char *style)
{
    const char *s = tx_style_name(tx, tx_para_attr(tx->text, pos) &
                                  TXP_STYLE);

    return s != NULL && strcmp(s, style) == 0;
}

int wr_para_next(const TxDoc *tx, const char *style, u32 *pos)
{
    const u32 len = tx_len(tx->text);
    /* const is for the caller: nothing is added. */
    TxDoc copy;
    int id;

    copy = *tx;
    id = tx_style_id(&copy, style, 0);
    if (id < 0)
        return 0;
    for (; *pos < len; *pos = tx_para_end(tx->text, *pos) + 1)
        if ((int)(tx_para_attr(tx->text, *pos) & TXP_STYLE) == id) {
            *pos = tx_para_start(tx->text, *pos);
            return 1;
        }
    return 0;
}

u32 wr_para_text(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    const u32 from = tx_para_start(tx->text, pos);
    const u32 n = tx_para_end(tx->text, pos) - from;

    buf[tx_read(tx->text, from, (u8 *)buf,
                (u16)GUS_MIN(n, (u32)size - 1))] = 0;
    return n;
}
