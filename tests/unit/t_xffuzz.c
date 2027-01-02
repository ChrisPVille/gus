/* t_xffuzz.c -- random sessions of several people in one document, for each type
 * of it (docs/phase3/transform.md, 6). Without arguments the sessions of the unit
 * test. On the host also:
 *
 *     t_xffuzz write 8812 3 60         one session: seed, clients, steps
 *     t_xffuzz write 8812 3 60 -v      with everything that happens in it
 *     t_xffuzz fuzz write 100000 5     so many from seed 5 on, of 2 to 5
 *                                      clients and 40 to 400 steps
 *     t_xffuzz fuzz write 30m 5        the same for 30 minutes
 */
#define TC_RANDOM
#include "t_calc.h"
/* A note is signed with the minute, but a session has to be the same at any time,
 * and the first document the same for everybody. */
static void plain_note(const FmCell *at, int on);
#define TC_NOTE(at, on) plain_note(at, on)
#include "t_calcrnd.h"

static void plain_note(const FmCell *at, int on)
{
    CaRule *q = ca_rule_at(tc_b, CR_NOTE, at);
    const u16 no = q != NULL ? q->no : ca_rule_new(tc_b, CR_NOTE, at->sheet);
    char text[80], range[24];
    FmRange r;

    ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
    (void)ca_range_text(tc_b, &r, 0, 0, range, sizeof range);
    gus_fmt(text, sizeof text, "range=%s by=ann on=\"2027-01-02 10:00\" "
            "text=\"Look %u\"", range, tc_rnd(1000));
    if (on || q != NULL)
        ca_rule_put(&ed, CR_NOTE, at->sheet, no, on ? text : NULL);
}
#include "t_rec.h"
#include "gustext.h"
#include "gusedit.h"
#include "ca_more.h"
#include "caop.h"
#include "t_xf.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define HEAP 3000000UL
#else
#define HEAP 330000UL
#endif

static u8 buf[DOC_OP_MAX];

/* ================= text ================= */

static const char *const tkeys[4] = { "title", "lang", "page", "author" };

/* Everybody has letters of his own; those of nobody are at the beginning. */
static u8 letter(int who)
{
    return (u8)((who < 0 ? 'A' : 'a' + 5 * who) + xf_rnd(5));
}

typedef struct Emit {
    Doc *d;
    u8 join;
} Emit;

static int emit(void *ctx, const u8 *op, u16 n)
{
    Emit *e = (Emit *)ctx;
    const int rc = doc_apply(e->d, op, n, e->join ? DOC_JOIN : 0);

    if (rc == GE_OK)
        e->join = 1;
    return rc;
}

static u16 some_text(u8 *p, int who)
{
    u16 n = xf_rnd(8) == 0 ? (u16)(1 + xf_rnd(40)) : (u16)(1 + xf_rnd(4)), i;

    for (i = 0; i < n; i++)
        p[i] = xf_rnd(6) == 0 ? ' ' : letter(who);
    return n;
}

static u16 some_style(TxDoc *d)
{
    static const char *const names[6] = { "mine", "yours", "h1", "h2", "code",
                                          "p" };
    const int id = tx_style_id(d, names[xf_rnd(6)], 1);

    return (u16)(id < 0 ? TXS_P : id);
}

static u16 put_insert(TxDoc *d, u16 len, int who)
{
    static const u16 attrs[6] = { 0, 0, TXA_BOLD, 3, TXA_SUG_INS,
                                  TXA_SUG_DEL };
    u8 t[40];
    u16 n;

    if (xf_rnd(4) == 0)
        return tx_op_add_insert(buf, len, sizeof buf, (const u8 *)"\n", 1,
                                (u16)(xf_rnd(2) ? 0 : some_style(d)));
    n = some_text(t, who);
    return tx_op_add_insert(buf, len, sizeof buf, t, n,
                            attrs[xf_rnd(who < 0 ? 4 : 6)]);
}

static u32 end_of(const TxComment *c, u32 len)
{
    return c->flags & TXC_FMT ? len : len - 1;
}

static u32 rnd32(u32 n)
{
    return xf_rnd((u16)GUS_MIN(n, 30000));
}

/* One operation at up to three places. */
static u16 text_op(TxDoc *d, int who)
{
    const u32 len = tx_len(d->text);
    u32 pos = 0, at, k;
    u16 n = 0;
    int sites = 1 + xf_rnd(3) * xf_rnd(2);

    for (; sites > 0 && pos < len; sites--) {
        at = pos + rnd32(xf_rnd(2) ? len - pos : GUS_MIN(len - pos, 6));
        if (at > pos)
            n = tx_op_add_retain(buf, n, sizeof buf, at - pos);
        pos = at;
        k = xf_rnd(10);
        if (k < 5 || pos + 1 >= len) {
            n = put_insert(d, n, who);
        } else if (k < 8) {
            k = xf_rnd(50) == 0 ? 900 : 20;
            k = 1 + rnd32(GUS_MIN(len - pos - 1, k));
            n = tx_op_add_delete(buf, n, sizeof buf, k);
            pos += k;
        } else {
            k = 1 + rnd32(GUS_MIN(len - pos, 30));
            if (xf_rnd(2))
                n = tx_op_add_attr(buf, n, sizeof buf, k,
                                   (u16)(1 + xf_rnd(7)), xf_rnd(8));
            else if (xf_rnd(2))
                n = tx_op_add_pattr(buf, n, sizeof buf, k, TXP_STYLE,
                                    some_style(d));
            else
                n = tx_op_add_pattr(buf, n, sizeof buf, k,
                                    TXP_ALIGN | TXP_KEEP,
                                    (u16)(xf_rnd(4) << 8));
            pos += k;
        }
    }
    return n;
}

static int text_comment(Doc *doc, int who)
{
    TxDoc *d = (TxDoc *)doc_model(doc);
    const u32 len = tx_len(d->text);
    TxComment c;
    char text[16];
    const int n = tx_cmt_count(d);

    if (n == 0 || xf_rnd(3) == 0) {
        memset(&c, 0, sizeof c);
        c.id = who < 0 ? (u16)(n + 1) : tx_cmt_new_id(d);
        if (c.id == 0)
            return GE_OK;
        c.time = 7;
        c.author = who < 0 ? "us" : xf_name[who];
        c.from = rnd32(len);
        c.to = c.from + rnd32(len - c.from);
        if (n > 0 && xf_rnd(4) == 0) {
            TxComment other;

            (void)tx_cmt_get(d, xf_rnd((u16)n), &other);
            c.parent = other.parent != 0 ? other.parent : other.id;
        }
        gus_fmt(text, sizeof text, "say %u", xf_rnd(100));
        c.text = text;
    } else {
        (void)tx_cmt_get(d, xf_rnd((u16)n), &c);
        switch (xf_rnd(4)) {
        case 0:
            c.text = NULL;
            break;
        case 1:
            if (c.flags & TXC_SUG)
                return GE_OK;
            c.flags ^= TXC_DONE;
            break;
        case 2:
            if (c.parent != 0)
                return GE_OK;
            c.from = rnd32(end_of(&c, len) + 1);
            c.to = c.from + rnd32(end_of(&c, len) - c.from + 1);
            return doc_apply(doc, buf, tx_op_add_anchor(buf, 0, sizeof buf,
                                                        c.id, c.from, c.to), 0);
        default:
            if (c.flags & TXC_SUG)
                return GE_OK;
            gus_fmt(text, sizeof text, "or %u", xf_rnd(100));
            c.text = text;
        }
    }
    return doc_apply(doc, buf, tx_op_cmt(buf, sizeof buf, &c), 0);
}

static int text_suggest(Doc *doc, int who)
{
    TxDoc *d = (TxDoc *)doc_model(doc);
    const u32 len = tx_len(d->text);
    u32 pos = rnd32(len), n = 1U + xf_rnd(8), end;
    u8 t[60];
    TxComment c;
    Emit e;
    TxSug s;
    u16 k;
    int i;

    n = GUS_MIN(n, len - 1 - pos);
    e.d = doc;
    e.join = 0;
    memset(&s, 0, sizeof s);
    s.d = d;
    s.emit = emit;
    s.ctx = &e;
    s.author = xf_name[who];
    s.time = 1000;
    switch (xf_rnd(6)) {
    case 0:
    case 1:
        k = some_text(t, who);
        n = tx_op_insert(buf, sizeof buf, pos, t, k, TXA_SUG_INS);
        k = tx_sug_claim(&s, buf, (u16)n, sizeof buf, pos, k);
        return k == 0 ? GE_OK : emit(&e, buf, k);
    case 2:
        return n == 0 ? GE_OK : tx_sug_delete(&s, pos, pos + n, &end);
    case 3:
        if (n == 0)
            return GE_OK;
        return xf_rnd(2)
            ? tx_sug_format(&s, pos, pos + n, TXA_BOLD,
                            (u16)(xf_rnd(2) * TXA_BOLD), 0)
            : tx_sug_format(&s, pos, pos + n, TXP_ALIGN,
                            (u16)(xf_rnd(4) << 8), 1);
    default:
        for (i = tx_cmt_count(d); i > 0; i--)
            if (tx_cmt_get(d, i - 1, &c) == GE_OK && (c.flags & TXC_SUG) &&
                xf_rnd(3) == 0)
                return tx_sug_settle(&s, c.id, xf_rnd(2), xf_rnd(2));
        return GE_OK;
    }
}

static void text_change(Doc *doc, int who)
{
    TxDoc *d = (TxDoc *)doc_model(doc);
    static u8 more[DOC_OP_MAX];
    u16 k = xf_rnd(50), n, m;
    int rc;

    if (k == 0 && tx_len(d->text) < 3000) {     /* a long one */
        for (n = 0; n < 2000; n++)
            more[n] = letter(who);
        n = tx_op_insert(buf, sizeof buf, rnd32(tx_len(d->text)), more, 2000,
                         0);
        rc = doc_apply(doc, buf, n, 0);
    } else if (k == 1) {
        rc = doc_apply(doc, buf,
                       tx_op_delete(buf, sizeof buf, 0,
                                    GUS_MIN(tx_len(d->text) / 2, 1000)), 0);
    } else if (k < 8) {
        rc = text_comment(doc, who);
    } else if (k < 20 && who >= 0) {
        rc = text_suggest(doc, who);
    } else if (k < 23) {
        n = tx_op_prop(buf, sizeof buf, tkeys[xf_rnd(4)],
                       xf_rnd(4) ? xf_name[xf_rnd(5)] : "");
        rc = doc_apply(doc, buf, n, 0);
    } else if (k < 33) {
        /* Typing: two and more that the buffer joins. */
        u32 pos = rnd32(tx_len(d->text));

        doc_undo_break(doc);
        for (rc = GE_OK, m = (u16)(2 + xf_rnd(4)); m > 0 && rc == GE_OK; m--) {
            more[0] = letter(who);
            n = tx_op_insert(buf, sizeof buf, pos++, more, 1, 0);
            rc = doc_apply(doc, buf, n, DOC_JOIN);
        }
    } else {
        n = text_op(d, who);
        rc = n > 0 ? doc_apply(doc, buf, n, 0) : GE_OK;
        if (rc == GE_OK && xf_rnd(5) == 0 &&
            (n = text_op(d, who)) > 0)
            rc = doc_apply(doc, buf, n, DOC_JOIN);
    }
    if (rc != GE_OK && rc != GE_NOIDS) {
        xf_fail("a change of a text", who, rc);
        printf("length %ld, kind %u:", (long)tx_len(d->text), k);
        for (n = 0; n < 60; n++)
            printf(" %02x", buf[n]);
        printf("\n");
    }
}

static void text_begin(Doc *doc)
{
    int i;

    for (i = 0; i < 12; i++)
        text_change(doc, -1);
}

static void text_grant(Doc *doc)
{
    TxDoc *d = (TxDoc *)doc_model(doc);

    if (tx_cmt_grant_left(d) < 8)
        CHECK_EQ(tx_cmt_grant(d, (u16)(100 + 32 * xf_fresh++), 32), GE_OK);
}

/* Counts the letters of the others, and their comments. */
static int text_others(Doc *doc, int who, int after)
{
    static u32 was[2];
    const TxDoc *d = (const TxDoc *)doc_model(doc);
    const u8 mine = (u8)('a' + 5 * who);
    u32 n[2], pos, len = tx_len(d->text);
    u8 t[64];
    TxComment c;
    u16 k, i, attr;

    n[0] = n[1] = 0;
    for (pos = 0; pos < len; pos += k) {
        k = tx_run(d->text, pos, t, sizeof t, &attr);
        for (i = 0; i < k; i++)
            n[0] += t[i] > ' ' && (t[i] < mine || t[i] >= mine + 5);
    }
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++)
        n[1] += strcmp(c.author, xf_name[who]) != 0;
    /* What a deletion took of theirs its redo takes again. */
    if (after)
        return xf_redoing || (n[0] >= was[0] && n[1] >= was[1]);
    was[0] = n[0];
    was[1] = n[1];
    return 1;
}

static u32 crc_text(u32 crc, const char *s)
{
    return gus_crc32(crc, (const u8 *)s, (u16)(strlen(s) + 1));
}

static u32 crc_num(u32 crc, u32 v)
{
    u8 b[4];

    gus_put32(b, v);
    return gus_crc32(crc, b, 4);
}

static u32 text_whole(Doc *doc)
{
    const TxDoc *d = (const TxDoc *)doc_model(doc);
    const u32 len = tx_len(d->text);
    u32 crc = 0, pos, a, b;
    TxComment c;
    u16 attr, k;
    u8 t[64];
    const char *v;
    int i;

    for (pos = 0; pos < len; pos += k) {
        k = tx_run(d->text, pos, t, sizeof t, &attr);
        if (t[0] == '\n') {
            crc = crc_num(crc, attr & ~(u32)TXP_STYLE);
            crc = crc_text(crc, tx_style_name(d, attr & TXP_STYLE));
        } else {
            for (i = 0; i < (int)k; i++)
                crc = crc_num(crc, (u32)attr << 8 | t[i]);
        }
    }
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++) {
        a = c.from;
        b = c.to;
        if ((c.flags & TXC_SUG) && a == b)
            continue;                           /* void */
        crc = crc_num(crc, (u32)c.id << 8 | c.flags);
        crc = crc_num(crc, c.parent);
        crc = crc_num(crc, c.time);
        if (c.parent == 0) {
            crc = crc_num(crc, a);
            crc = crc_num(crc, b);
        }
        crc = crc_text(crc_text(crc, c.author), c.text);
    }
    for (i = 0; i < 4; i++)
        crc = crc_text(crc, (v = tx_prop_get(d, tkeys[i])) != NULL ? v : "");
    return crc;
}

static int text_sound(Doc *doc)
{
    const TxDoc *d = (const TxDoc *)doc_model(doc);
    const u32 len = tx_len(d->text);
    TxComment c;
    int i;

    if (tx_check(d->text) != GE_OK || len == 0 ||
        tx_char(d->text, len - 1) != '\n')
        return 0;
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++)
        if (c.parent == 0 && (c.from > c.to || c.to > end_of(&c, len)))
            return 0;
    return 1;
}

static void text_show(Doc *doc)
{
    const TxDoc *d = (const TxDoc *)doc_model(doc);
    TxComment c;
    u32 pos;
    u16 k, attr;
    u8 t[32];
    int i;

    for (pos = 0; pos < tx_len(d->text); pos += k) {
        k = tx_run(d->text, pos, t, sizeof t, &attr);
        printf("%ld+%u: %04x\n", (long)pos, k, attr);
    }
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++)
        printf("comment %u of %u, %x, %ld-%ld, %s: %s\n", c.id, c.parent,
               c.flags, (long)c.from, (long)c.to, c.author, c.text);
    for (i = 0; i < tx_prop_count(d); i++)
        printf("%s=%s\n", tx_prop_key(d, i), tx_prop_value(d, i));
}

static void none_took(int c)
{
}

static const XfType text_type = {
    "write", &ed_doctype_write, text_begin, text_grant, text_change,
    text_others, text_whole, text_sound, none_took,
    text_show
};

/* ================= what an undo may not touch ================= */

/* For records and cells: the places where somebody else wrote last. An undo
 * that writes there is wrong, unless it takes the place itself away. */
typedef struct Places {
    u32 a[64], b[64];
    u8 n;
} Places;

static Places places[XF_CLIENTS];
static int touched, structure;

static void place(Doc *d, int origin, u32 a, u32 b)
{
    Places *p;
    u16 i;
    const int c = xf_who(d);

    if (c >= xf_n)
        return;
    p = &places[c];
    for (i = 0; i < p->n; i++)
        if (p->a[i] == a && p->b[i] == b)
            break;
    if (xf_loud)
        printf("  place %d: %lx %lx by %d%s\n", c, (long)a, (long)b, origin,
               i < p->n ? ", of others" : "");
    if (origin == DOC_FROM_UNDO) {
        touched += i < p->n;
    } else if (origin == DOC_FROM_REMOTE) {
        if (i == p->n && p->n < 64) {
            p->a[i] = a;
            p->b[i] = b;
            p->n++;
        }
    } else if (i < p->n) {
        p->n--;
        p->a[i] = p->a[p->n];
        p->b[i] = p->b[p->n];
    }
}

static void places_gone(Doc *d)
{
    const int c = xf_who(d);

    structure = 1;
    if (c < xf_n)
        places[c].n = 0;
}

/* What comes with rows that come or go is put right by the editor or by the
 * transform: a formula in it can well be of this user. */
static void places_took(int c)
{
    if (structure)
        places[c].n = 0;
    structure = 0;
}

static int places_others(Doc *d, int who, int after)
{
    if (after)
        return touched == 0 || structure;
    touched = structure = 0;
    return 1;
}

/* ================= records ================= */

static void rec_heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    u32 id, field;
    int k;

    if (op[0] != 'S' && op[0] != 's') {
        if (strchr("DdCc", op[0]) != NULL)
            places_gone(d);
        return;
    }
    k = gus_vget(op + 1, op + n, &id);
    (void)gus_vget(op + 1 + k, op + n, &field);
    place(d, origin, id, field);
}

static u32 some_record(RecSet *s)
{
    RecNo no = rec_next(s, REC_NONE);
    u16 k = xf_rnd(rec_count(s));

    while (k-- > 0)
        no = rec_next(s, no);
    return rec_id(s, no);
}

static const char *rec_word(int who)
{
    static char w[12];

    gus_fmt(w, sizeof w, "%s%u", who < 0 ? "us" : xf_name[who], xf_rnd(50));
    return xf_rnd(6) ? w : "";
}

static int rec_bulk(Doc *d, int who)
{
    RecBulk *b;
    RecDraft *r;
    u32 id;
    int i, rc = rec_draft_new(&r, rec_of(d), REC_NONE);

    if (rc != GE_OK)
        return rc;
    rc = rec_bulk_new(&b, d);
    for (i = 0; i < 5 && rc == GE_OK; i++) {
        rec_draft_clear(r);
        (void)rec_draft_set(r, F_NAME, rec_word(who));
        rc = rec_bulk_add(b, r, 0, &id);
    }
    if (rc == GE_OK)
        rc = rec_bulk_flush(b);
    rec_bulk_free(b);
    rec_draft_free(r);
    return rc;
}

static void rec_change(Doc *d, int who)
{
    static const char *const keys[3] = { "note", "view", "title" };
    RecSet *s = rec_of(d);
    const u16 count = rec_count(s), k = count < 3 ? 0 : xf_rnd(40);
    u32 id = count > 0 ? some_record(s) : 0;
    char def[40];
    RecDraft *r;
    int rc;

    if (who >= 0)
        tr_seed = xf_next();
    if (k < 6 && count < 40) {
        id = tr_add(d, rec_word(who), rec_word(who), xf_rnd(100), 0);
        rc = GE_OK;
    } else if (k == 6 && count < 40) {
        rc = rec_bulk(d, who);
    } else if (k < 11) {
        rc = rec_delete(d, id, 0);
        if (rc == GE_OK && xf_rnd(3) == 0 && rec_count(s) > 0)
            rc = rec_delete(d, some_record(s), DOC_JOIN);
    } else if (k < 13) {
        rc = rec_prop_set(d, keys[xf_rnd(3)], rec_word(who), 0);
    } else if (k == 13 && rec_field_count(s) < 14) {
        gus_fmt(def, sizeof def, "f%u text:%u New", rec_field_count(s),
                5 + xf_rnd(9));
        rc = rec_field_add(d, def, 0);
    } else if (k == 14) {
        gus_fmt(def, sizeof def, "given text:%u Given%u", 5 + xf_rnd(9),
                xf_rnd(9));
        rc = rec_field_change(d, F_GIVEN, def, 0);
    } else if (k < 18) {
        rc = rec_draft_new(&r, s, rec_find(s, id));
        if (rc == GE_OK) {
            (void)rec_draft_set(r, F_NAME, rec_word(who));
            (void)rec_draft_set(r, F_NOTE, rec_word(who));
            (void)rec_draft_set(r, F_CAT, rec_word(who));
            rc = rec_draft_commit(d, r, 0, NULL);
            rec_draft_free(r);
        }
    } else {
        rc = rec_set(d, id, xf_rnd(3) ? F_NAME : (int)xf_rnd(rec_field_count(s)) ==
                     F_GIVEN ? F_GIVEN : F_NOTE, rec_word(who), 0);
        if (rc == GE_OK && xf_rnd(3) == 0)
            rc = rec_set(d, some_record(s), F_GIVEN, rec_word(who), DOC_JOIN);
    }
    if (rc != GE_OK)
        xf_fail("a change of a record", who, rc);
}

static void rec_begin(Doc *d)
{
    int i;

    for (i = 0; i < 6; i++)
        (void)tr_add(d, rec_word(-1), rec_word(-1), xf_rnd(100), 0);
    CHECK_EQ(rec_prop_set(d, "title", "all", 0), GE_OK);
    CHECK_EQ(doc_listen(d, rec_heard, NULL), GE_OK);
}

static void rec_grants(Doc *d)
{
    RecSet *s = rec_of(d);

    if (rec_grant_left(s) < 20)
        CHECK_EQ(rec_grant(s, 1000 + 64 * xf_fresh++, 64), GE_OK);
}

static u32 rec_whole(Doc *d)
{
    RecSet *s = rec_of(d);
    static char t[200];
    static const char *const keys[3] = { "note", "view", "title" };
    RecNo no;
    u32 sum = 0, crc;
    int f, n = rec_field_count(s);

    for (no = rec_next(s, REC_NONE); no != REC_NONE; no = rec_next(s, no)) {
        crc = crc_num(0, rec_id(s, no));
        for (f = 0; f < n; f++) {
            t[0] = '\0';
            rec_get(s, no, f, t, sizeof t);
            crc = crc_text(crc, t);
        }
        sum += crc;
    }
    sum = crc_num(sum, rec_count(s));
    for (f = 0; f < n; f++) {
        sum = crc_text(sum, rec_field_info(s, f)->name);
        sum = crc_text(sum, rec_field_info(s, f)->label);
        sum = crc_num(sum, rec_field_info(s, f)->width);
    }
    for (f = 0; f < 3; f++) {
        rec_prop(s, keys[f], t, sizeof t);
        sum = crc_text(sum, t);
    }
    return sum;
}

static void show_none(Doc *d)
{
}

static int always(Doc *d)
{
    return 1;
}

static const XfType rec_type = {
    "records", &tr_type, rec_begin, rec_grants, rec_change, places_others,
    rec_whole, always, places_took, show_none
};

/* ================= cells ================= */

static int cell_heard(void *ctx, const FmCell *at, CaCell *c)
{
    int *origin = (int *)ctx;

    /* A formula that is the same but for what it gives counts as the same. */
    int same = c[0].clen == c[1].clen;

    if (same && c[0].clen > 0)
        same = memcmp(c[0].code, c[1].code, c[0].clen) == 0;
    else if (same && c[0].v.type == c[1].v.type)
        same = c[0].v.type == FMV_TEXT
            ? c[0].v.len == c[1].v.len &&
              memcmp(c[0].v.u.t, c[1].v.u.t, c[0].v.len) == 0
            : c[0].v.type == FMV_INT
            ? c[0].v.u.i == c[1].v.u.i
            : memcmp(&c[0].v.u, &c[1].v.u, sizeof(FmNum)) == 0;
    else
        same = 0;
    if (!same)
        place(tc_doc, *origin, ((u32)at->sheet << 16) + at->row, at->col);
    return GE_OK;
}

static void calc_heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    Doc *was = tc_doc;
    u16 i;

    if (xf_loud) {
        printf("heard %d, origin %d:", xf_who(d), origin);
        for (i = 0; i < n && i < 120; i++)
            printf(" %02x", op[i]);
        printf("\n");
    }
    if ((op[0] & 7) == CO_SHIFT || (op[0] & 7) == CO_SHEET ||
        (op[0] & 7) == CO_PERM) {
        places_gone(d);
    } else if ((op[0] & 7) == CO_CELLS) {
        tc_doc = d;
        (void)ca_op_each(op, n, cell_heard, &origin);
        tc_doc = was;
    }
}

static void calc_use(Doc *d)
{
    tc_doc = d;
    tc_b = (CaBook *)doc_model(d);
    tc_seed = xf_next();
}

static int calc_more(void);

static void calc_change(Doc *d, int who)
{
    int rc;

    calc_use(d);
    rc = xf_rnd(3) ? change() : calc_more();
    /* The editor says no: it has taken back what it had begun. */
    if (rc != GE_OK && rc != CA_RC_NO_NUMBER && rc != GE_RANGE &&
        rc != GE_EXISTS && rc != GE_TOOBIG && rc != GE_PERM &&
        rc != GE_UNSUPPORTED)
        xf_fail("a change of a workbook", who, rc);
}

static void calc_begin(Doc *d)
{
    int i;

    calc_use(d);
    ca_begin(&ed, d);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    for (i = 0; i < 10; i++)
        (void)change();
    CHECK_EQ(doc_listen(d, calc_heard, NULL), GE_OK);
}

static void calc_grants(Doc *d)
{
    static const char *const keys[] = {
        "note", "valid", "cond", "sift", "group", "chart", "cross", "whatif",
        "query"
    };
    static u32 of;              /* the session these count for */
    static u16 names, sheets;
    CaBook *b = (CaBook *)doc_model(d);
    u16 i;

    if (of != xf_base) {
        of = xf_base;
        names = 1;
        sheets = 2;
    }
    for (i = 0; i < GUS_COUNT(keys); i++)
        if (ca_grant_left(b, keys[i]) < 2)
            CHECK_EQ(ca_grant(b, keys[i], (u16)(200 + 8 * xf_fresh++), 8),
                     GE_OK);
    if (ca_grant_left(b, CA_GRANT_NAME) < 2 && names < 200) {
        CHECK_EQ(ca_grant(b, CA_GRANT_NAME, names, 4), GE_OK);
        names = (u16)(names + 4);
    }
    if (ca_grant_left(b, CA_GRANT_SHEET) < 1 && sheets < 60) {
        CHECK_EQ(ca_grant(b, CA_GRANT_SHEET, sheets, 1), GE_OK);
        sheets++;
    }
}

/* What change() does not do. */
static int calc_more(void)
{
    static const char *const plain[] = { "header", "page", "freeze", "xyz" };
    static const char *const addressed[] = { "print", "titles", "filter" };
    char text[80], range[30];
    FmRange r;
    FmCell at;
    int id, k;
    u16 no;

    where(&r, 20, 8);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    (void)ca_range_text(tc_b, &r, tc_rnd(2), 0, range, sizeof range);
    ca_begin(&ed, tc_doc);
    switch (k = tc_rnd(15)) {
    case 0:
    case 1:
        id = ca_sheet_free_id(tc_b);
        gus_fmt(text, sizeof text, "New%d", xf_rnd(8) ? id : 5);
        if (id >= 0 && tc_b->nsheets < 5 && ca_sheet_find(tc_b, text, 
                                            (u16)strlen(text)) < 0)
            ca_set_sheet(&ed, (u8)id, text, tc_rnd(tc_b->nsheets + 1U));
        break;
    case 2:
        if (tc_b->nsheets > 2 && r.sheet != 1)
            ca_set_sheet(&ed, r.sheet, NULL, -1);
        break;
    case 3:
        gus_fmt(text, sizeof text, "Old%u", tc_rnd(30));
        if (ca_sheet_find(tc_b, text, (u16)strlen(text)) < 0)
            ca_set_sheet(&ed, r.sheet, r.sheet == 1 ? NULL : text,
                         tc_rnd(tc_b->nsheets));
        break;
    case 4:
    case 5:
        r.r1 = (u16)(r.r0 + tc_rnd(3));
        r.c1 = (u8)(r.c0 + tc_rnd(2));
        gus_fmt(text, sizeof text, "=%s*2", range);
        (void)ca_array_type(&ed, &at, &r, text, NULL);
        break;
    case 6:
    case 7:
        no = ca_name_free_id(tc_b);
        if (no == CA_NO_NUMBER)
            break;
        gus_fmt(text, sizeof text, "name%u", tc_rnd(10) ? no : 7);
        if (ca_name_find(tc_b, text, (u16)strlen(text)) < 0)
            ca_set_name(&ed, no, text, &r);
        break;
    case 8:
        no = (u16)(1 + tc_rnd(tc_b->nnames + 1U));
        if (ca_name(tc_b, no) != NULL && ca_name(tc_b, no)->set)
            ca_set_name(&ed, no, NULL, tc_rnd(2) ? &r : NULL);
        break;
    case 9:
        no = ca_grant_take(tc_b, "chart");
        gus_fmt(text, sizeof text, "chart%u", no);
        gus_fmt(text + 20, 60, "range=%s type=line", range);
        ca_set_prop(&ed, r.sheet, text, text + 20);
        break;
    case 10:
        ca_set_prop(&ed, r.sheet, addressed[tc_rnd(3)],
                    tc_rnd(4) ? range : NULL);
        break;
    case 11:
        ca_tool_key(range, "whatif", ca_tool_new(tc_b, at.sheet, "whatif"));
        text[0] = 0;
        ca_tool_range(tc_b, text, sizeof text, "in1", &r);
        ca_set_prop(&ed, at.sheet, range, text);
        break;
    default:
        gus_fmt(text, sizeof text, "%u", tc_rnd(5));
        ca_set_prop(&ed, k == 12 ? CA_BOOK : r.sheet, plain[tc_rnd(4)],
                    tc_rnd(4) ? text : NULL);
        break;
    }
    return ca_end(&ed);
}

static u32 calc_whole(Doc *d)
{
    Doc *was = tc_doc;
    CaBook *b = tc_b;
    u32 sum;

    tc_doc = d;
    tc_b = (CaBook *)doc_model(d);
    tc_b->all = 1;
    tc_calc();
    sum = tc_sum(tc_b, TC_VALUES);
    tc_doc = was;
    tc_b = b;
    return sum;
}

/* 1 if each array formula has all of its cells, and each of these its formula. */
static int arrays_sound(CaBook *b, CaSheet *s, u8 id)
{
    static u8 first[FM_CODE_MAX];
    FmRange all, r;
    FmCell at;
    CaCell c;
    u16 down, right, x, y, n;
    u8 flags;
    long parts = 0;

    ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    memset(&at, 0, sizeof at);
    at.sheet = id;
    while (at.row < FM_ROWS && ca_st_next(&s->st, &all, &at, CA_FORMULAS,
                                          &flags)) {
        (void)ca_st_read(&s->st, at.row, at.col, &c);
        switch (flags & CE_FORMULA ? fm_code_array(c.code, c.clen, &down,
                                                   &right) : 0) {
        case FM_ARR_ANCHOR:
            if (xf_loud)
                printf("array %u %u.%u of %ux%u\n", id, at.row, at.col, down,
                       right);
            if (!fm_array_range(&at, c.code, c.clen, &r))
                return 0;
            parts += (r.r1 - r.r0 + 1L) * (r.c1 - r.c0 + 1) - 1;
            break;
        case FM_ARR_PART:
            parts--;
            if (xf_loud)
                printf("part %u %u.%u: %u %u\n", id, at.row, at.col, down,
                       right);
            x = (u16)(at.row - down);
            y = (u16)(at.col - right);
            if (down > at.row || right > at.col)
                return 0;
            (void)ca_st_read(&s->st, x, y, &c);
            if (c.clen == 0)
                return 0;
            n = c.clen;
            memcpy(first, c.code, n);
            if (fm_code_array(first, n, &down, &right) != FM_ARR_ANCHOR)
                return 0;
            break;
        }
        if (++at.col == 0)
            at.row++;
    }
    return parts == 0;
}

static int calc_sound(Doc *d)
{
    CaBook *b = (CaBook *)doc_model(d);
    u16 i;

    for (i = 0; i < b->nsheets; i++)
        if (ca_st_check(&ca_sheet(b, b->order[i])->st) != GE_OK ||
            !arrays_sound(b, ca_sheet(b, b->order[i]), b->order[i]))
            return 0;
    return 1;
}

static const XfType calc_type = {
    "calc", &ca_doctype, calc_begin, calc_grants, calc_change, places_others,
    calc_whole, calc_sound, places_took,
    show_none
};

/* ================= the runs ================= */

static const XfType *const types[3] = { &text_type, &rec_type, &calc_type };

/* The sum over the sessions of the unit test on the targets: the same on all
 * three. */
static const u32 sums[3] = {
    0x573E0A58UL, 0xBEE95930UL, 0xE6B1A39AUL
};

#ifdef GUS_HOST
#define SESSIONS 2000
#else
#define SESSIONS 40
#endif

static void sessions(int t)
{
    u32 seed, crc = 0;

    for (seed = 1; seed <= 40 && !xf_bad; seed++)
        crc = crc_num(crc, xf_run(types[t], seed, 3, 30));
    if (crc != sums[t])
        printf("%s: %08lx\n", types[t]->name, (unsigned long)crc);
    CHECK_EQ(crc, sums[t]);
#if SESSIONS > 40
    for (seed = 1; seed <= SESSIONS && !xf_bad; seed++)
        (void)xf_run(types[t], seed, 3, 60);
    xf_report(types[t]->name);
#endif
}

static void t_text(void) { sessions(0); }
static void t_records(void) { sessions(1); }
static void t_cells(void) { sessions(2); }

static const XfType *type_of(const char *name)
{
    int i;

    for (i = 0; i < 3; i++)
        if (strcmp(types[i]->name, name) == 0)
            return types[i];
    printf("no type %s\n", name);
    exit(2);
}

int main(int argc, char **argv)
{
    long i, n, from;
    u32 end = 0;

    (void)tc_new;                       /* of the headers, not used here */
    (void)tc_close;
    (void)tc_type;
    (void)tc_src;
    (void)tc_val;
    (void)tc_copy;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    if (argc >= 5 && strcmp(argv[1], "fuzz") == 0) {
        n = atol(argv[3]);
        from = atol(argv[4]);
        if (argv[3][strlen(argv[3]) - 1] == 'm') {
            end = os_time() + 60 * (u32)n;
            n = 2000000000L;
        }
        printf("%s: from seed %ld on\n", argv[2], from);
        for (i = 0; i < n && gt_fails == 0 && (end == 0 || os_time() < end);
             i++) {
            xf_state = (u32)(from + i) * 7919 + 1;
            (void)xf_next();
            (void)xf_run(type_of(argv[2]), (u32)(from + i), 2 + xf_rnd(4),
                         40 + xf_rnd(361));
            if (i % 10000 == 9999) {
                printf("%ld done\n", i + 1);
                fflush(stdout);
            }
        }
        xf_report(argv[2]);
    } else if (argc >= 5) {
        xf = type_of(argv[1]);
        xf_loud = argc > 5;
        printf("checksum %08lx\n",
               (unsigned long)xf_session((u32)atol(argv[2]), atoi(argv[3]),
                                         atoi(argv[4])));
    } else {
        GT_RUN(t_text);
        GT_RUN(t_records);
        GT_RUN(t_cells);
    }
    mem_shutdown();
    return GT_END();
}
