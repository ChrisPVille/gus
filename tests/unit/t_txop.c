/* t_txop.c -- operations: encoding, checking, completing, applying,
 * inverting, mapping; random ones against the model; without memory. */
#include "t_txmodel.h"

static u8 op[TX_OP_MAX], full[TX_OP_MAX], inv[TX_OP_MAX];
static u8 text[2100];

static void set_text(TxDoc *d, const char *s)
{
    u16 k;

    tx_delete(d->text, 0, tx_len(d->text) - 1);
    while (*s != '\0') {
        k = (u16)(*s == '\n' ? 1 : strcspn(s, "\n"));
        CHECK_EQ(tx_insert(d->text, tx_len(d->text) - 1, (const u8 *)s, k, 0),
                 GE_OK);
        s += k;
    }
}

static int reads(const TxDoc *d, const char *s)
{
    u8 buf[100];
    u16 n = tx_read(d->text, 0, buf, sizeof buf);

    return n == strlen(s) && memcmp(buf, s, n) == 0;
}

/* Completes op, applies the result, and checks that its inverse brings the
 * document back; leaves the operation applied. */
static void round_trip(TxDoc *d, const u8 *bare, u16 n)
{
    u32 sum = tx_checksum(d->text), after;
    u16 nf, ni, nb;

    CHECK(n > 0);
    CHECK_EQ(tx_op_complete(d, bare, n, full, sizeof full, &nf), GE_OK);
    CHECK_EQ(tx_op_validate(full, nf, tx_len(d->text)), GE_OK);
    CHECK_EQ(tx_op_invert(full, nf, inv, sizeof inv, &ni), GE_OK);
    CHECK_EQ(tx_op_apply(d, full, nf), GE_OK);
    after = tx_checksum(d->text);
    CHECK_EQ(tx_check(d->text), GE_OK);
    CHECK_EQ(tx_op_validate(inv, ni, tx_len(d->text)), GE_OK);
    CHECK_EQ(tx_op_apply(d, inv, ni), GE_OK);
    CHECK(tx_checksum(d->text) == sum);
    /* The inverse of the inverse does it again. */
    CHECK_EQ(tx_op_invert(inv, ni, full, sizeof full, &nb), GE_OK);
    CHECK_EQ(tx_op_apply(d, full, nb), GE_OK);
    CHECK(tx_checksum(d->text) == after);
    CHECK_EQ(mem_locks(), 0);
}

static void test_builders(void)
{
    static const u8 want[] = { TXO_RETAIN, 0xAC, 0x02, TXO_INSERT, 1, 2,
                               'h', 'i' };
    TxDoc *d;
    u16 n;

    CHECK_EQ(tx_op_insert(op, 100, 300, (const u8 *)"hi", 2, TXA_BOLD), 8);
    CHECK_MEM(op, want, 8);
    CHECK_EQ(tx_op_insert(op, 8, 300, (const u8 *)"hi", 2, TXA_BOLD), 8);
    CHECK_EQ(tx_op_insert(op, 7, 300, (const u8 *)"hi", 2, TXA_BOLD), 0);
    CHECK_EQ(tx_op_delete(op, 1, 0, 2), 0);
    CHECK_EQ(tx_op_attr(op, 5, 1, 2, 3, 3), 0);
    CHECK_EQ(tx_op_pattr(op, 5, 1, 2, 3, 3), 0);
    CHECK_EQ(tx_op_prop(op, 5, "title", "x"), 0);
    CHECK_EQ(tx_op_add_retain(op, 4, 5, 9), 0);
    CHECK_EQ(tx_op_add_delete(op, 4, 5, 9), 0);
    CHECK_EQ(tx_op_add_insert(op, 4, 7, text, 1, 9), 0);

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    set_text(d, "one two\nthree\n");
    round_trip(d, op, tx_op_insert(op, 100, 3, (const u8 *)"!?", 2, 1));
    CHECK(reads(d, "one!? two\nthree\n\n"));
    CHECK_EQ(tx_attr(d->text, 4), 1);
    round_trip(d, op, tx_op_insert(op, 100, 0, (const u8 *)"\n", 1, TXS_H1));
    CHECK(reads(d, "\none!? two\nthree\n\n"));
    round_trip(d, op, tx_op_delete(op, 100, 2, 11));
    CHECK(reads(d, "\noree\n\n"));
    round_trip(d, op, tx_op_attr(op, 100, 0, 7, 3, 2));
    CHECK_EQ(tx_attr(d->text, 0), TXS_H1);
    CHECK_EQ(tx_attr(d->text, 1), 2);
    round_trip(d, op, tx_op_pattr(op, 100, 0, 7, TXP_STYLE, TXS_LI));
    CHECK_EQ(tx_attr(d->text, 0), TXS_LI);
    CHECK_EQ(tx_attr(d->text, 1), 2);
    CHECK_EQ(tx_attr(d->text, 5), TXS_LI);
    round_trip(d, op, tx_op_prop(op, 100, "title", "Report"));
    CHECK_STR(tx_prop_get(d, "title"), "Report");

    /* Three sites. */
    set_text(d, "abcdef");
    n = tx_op_add_insert(op, 0, 100, (const u8 *)"<<", 2, 0);
    n = tx_op_add_retain(op, n, 100, 2);
    n = tx_op_add_delete(op, n, 100, 2);
    n = tx_op_add_insert(op, n, 100, (const u8 *)"\n", 1, TXS_H2);
    n = tx_op_add_retain(op, n, 100, 2);
    n = tx_op_add_insert(op, n, 100, (const u8 *)">>", 2, 0);
    round_trip(d, op, n);
    CHECK(reads(d, "<<ab\nef>>\n"));
    tx_doc_free(d);
    CHECK_EQ(mem_used(), 0);
}

#define V(bytes, len) tx_op_validate((const u8 *)(bytes), sizeof(bytes) - 1, len)

static void test_validate(void)
{
    TxDoc *d;
    u32 sum;
    u16 n, k, i;

    CHECK_EQ(tx_op_validate(op, 0, 5), GE_OK);
    CHECK_EQ(V("\1\4", 5), GE_OK);
    CHECK_EQ(V("\1\5", 5), GE_OK);
    CHECK_EQ(V("\1\6", 5), GE_RANGE);
    CHECK_EQ(V("\1\6", 0), GE_OK);                      /* length unknown */
    CHECK_EQ(V("\1", 5), GE_FORMAT);
    CHECK_EQ(V("\1\200", 5), GE_FORMAT);                /* cut-off varint */
    CHECK_EQ(V("\1\200\200\200\200\200\1", 0), GE_FORMAT);
    CHECK_EQ(V("\1\377\377\377\377\17", 0), GE_FORMAT); /* absurd length */
    CHECK_EQ(V("\7\1", 5), GE_FORMAT);                  /* unknown tags */
    CHECK_EQ(V("\0", 5), GE_FORMAT);
    CHECK_EQ(V("\21\1", 5), GE_FORMAT);
    CHECK_EQ(V("\2\0\2ab", 5), GE_OK);
    CHECK_EQ(V("\2\0\3ab", 5), GE_FORMAT);
    CHECK_EQ(V("\2\0\2a\n", 5), GE_FORMAT);
    CHECK_EQ(V("\2\0\2\n\n", 5), GE_FORMAT);
    CHECK_EQ(V("\2\0\1\n", 5), GE_OK);
    CHECK_EQ(V("\2\200\200\4\1a", 5), GE_FORMAT);       /* attr > 16 bits */
    CHECK_EQ(V("\1\5\2\0\1a", 5), GE_RANGE);            /* after the end */
    CHECK_EQ(V("\1\4\2\0\1a", 5), GE_OK);
    CHECK_EQ(V("\3\4", 5), GE_OK);
    CHECK_EQ(V("\3\5", 5), GE_RANGE);                   /* the final mark */
    CHECK_EQ(V("\1\4\3\1", 5), GE_RANGE);
    CHECK_EQ(V("\4\5\1\1", 5), GE_OK);
    CHECK_EQ(V("\4\6\1\1", 5), GE_RANGE);
    CHECK_EQ(V("\4\5\1", 5), GE_FORMAT);
    /* Full forms: the record must fit the count. */
    CHECK_EQ(V("\23\2\0\2ab", 5), GE_OK);
    CHECK_EQ(V("\23\2\0\1a", 5), GE_FORMAT);
    CHECK_EQ(V("\23\2\0\3abc", 5), GE_FORMAT);
    CHECK_EQ(V("\23\2\0\2a\n", 5), GE_FORMAT);
    CHECK_EQ(V("\24\3\3\1\2\1\0\2\2", 5), GE_OK);
    CHECK_EQ(V("\24\3\3\1\2\1\0\1\2", 5), GE_FORMAT);
    CHECK_EQ(V("\24\3\3\1\1\3\4", 5), GE_FORMAT);       /* old not in mask */
    CHECK_EQ(V("\25\3\3\1\1\4\0", 5), GE_FORMAT);
    CHECK_EQ(V("\6\1k\1v", 5), GE_OK);
    CHECK_EQ(V("\6\0\1v", 5), GE_FORMAT);
    CHECK_EQ(V("\6\1K\1v", 5), GE_FORMAT);
    CHECK_EQ(V("\6\1k\1\n", 5), GE_FORMAT);
    CHECK_EQ(V("\26\1k\1v", 5), GE_FORMAT);
    CHECK_EQ(V("\26\1k\1v\0", 5), GE_OK);
    CHECK_EQ(V("\2\0\1a", TX_MAX_LEN), GE_RANGE);       /* text too long */

    /* An invalid operation changes nothing, even if its start is good, and
     * no cut-off operation is taken for a longer one. */
    CHECK_EQ(tx_doc_new(&d), GE_OK);
    set_text(d, "hello\nworld");
    sum = tx_checksum(d->text);
    n = tx_op_insert(op, 100, 0, (const u8 *)"x", 1, 0);
    n = tx_op_add_retain(op, n, 100, 5);
    n = tx_op_add_delete(op, n, 100, 7);
    CHECK_EQ(tx_op_apply(d, op, n), GE_RANGE);
    CHECK(tx_checksum(d->text) == sum);
    n = tx_op_prop(op, 100, "k", "v");
    n = (u16)(n + tx_op_insert(op + n, 100, 0, (const u8 *)"xy", 2, 0));
    CHECK_EQ(tx_op_apply(d, op, (u16)(n - 1)), GE_FORMAT);
    CHECK(tx_prop_get(d, "k") == NULL);
    CHECK(tx_checksum(d->text) == sum);

    k = tx_op_delete(op, 100, 2, 6);
    k = (u16)(k + tx_op_attr(op + k, 100, 0, 2, 1, 1));
    CHECK_EQ(tx_op_complete(d, op, k, full, sizeof full, &n), GE_OK);
    CHECK_EQ(tx_op_complete(d, op, k, inv, n, &i), GE_OK);
    CHECK_EQ(tx_op_complete(d, op, k, inv, (u16)(n - 1), &i), GE_TOOBIG);
    /* Whole components end at 2 (retain) and 16 (deletion). */
    for (i = 1; i < n; i++)
        if (tx_op_validate(full, i, 12) == GE_OK)
            CHECK(i == 2 || i == 16);
    CHECK_EQ(tx_op_invert(op, k, inv, sizeof inv, &i), GE_FORMAT);  /* bare */
    tx_doc_free(d);
}

static void test_map(void)
{
    u32 from, to;
    u16 n;

    n = tx_op_insert(op, 100, 5, (const u8 *)"abc", 3, 0);
    CHECK_EQ(tx_op_map(op, n, 4, 1), 4);
    CHECK_EQ(tx_op_map(op, n, 5, 0), 5);
    CHECK_EQ(tx_op_map(op, n, 5, 1), 8);
    CHECK_EQ(tx_op_map(op, n, 6, 0), 9);
    CHECK_EQ(tx_op_extent(op, n, &from, &to), 1);
    CHECK_EQ(from, 5);
    CHECK_EQ(to, 8);
    CHECK_EQ(tx_op_delta(op, n), 3);

    n = tx_op_delete(op, 100, 5, 3);
    CHECK_EQ(tx_op_map(op, n, 4, 0), 4);
    CHECK_EQ(tx_op_map(op, n, 5, 0), 5);
    CHECK_EQ(tx_op_map(op, n, 7, 1), 5);
    CHECK_EQ(tx_op_map(op, n, 8, 0), 5);
    CHECK_EQ(tx_op_map(op, n, 9, 0), 6);
    CHECK_EQ(tx_op_extent(op, n, &from, &to), 1);
    CHECK_EQ(from, 5);
    CHECK_EQ(to, 5);
    CHECK_EQ(tx_op_delta(op, n), -3);

    /* Replace 3 characters at 2 by one, then insert 2 at 7. */
    n = tx_op_add_retain(op, 0, 100, 2);
    n = tx_op_add_insert(op, n, 100, (const u8 *)"X", 1, 0);
    n = tx_op_add_delete(op, n, 100, 3);
    n = tx_op_add_retain(op, n, 100, 2);
    n = tx_op_add_insert(op, n, 100, (const u8 *)"YY", 2, 0);
    CHECK_EQ(tx_op_map(op, n, 2, 0), 2);
    CHECK_EQ(tx_op_map(op, n, 2, 1), 3);
    CHECK_EQ(tx_op_map(op, n, 4, 0), 3);
    CHECK_EQ(tx_op_map(op, n, 6, 0), 4);
    CHECK_EQ(tx_op_map(op, n, 7, 0), 5);
    CHECK_EQ(tx_op_map(op, n, 7, 1), 7);
    CHECK_EQ(tx_op_map(op, n, 100, 0), 100);
    CHECK_EQ(tx_op_extent(op, n, &from, &to), 1);
    CHECK_EQ(from, 2);
    CHECK_EQ(to, 7);
    CHECK_EQ(tx_op_delta(op, n), 0);

    n = tx_op_attr(op, 100, 4, 6, 1, 1);
    CHECK_EQ(tx_op_map(op, n, 6, 0), 6);
    CHECK_EQ(tx_op_extent(op, n, &from, &to), 1);
    CHECK_EQ(from, 4);
    CHECK_EQ(to, 10);
    n = tx_op_prop(op, 100, "title", "x");
    CHECK_EQ(tx_op_extent(op, n, &from, &to), 0);
    CHECK_EQ(tx_op_map(op, n, 6, 1), 6);
}

static void test_props(void)
{
    TxDoc *d;
    u16 n;

    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_prop_set(d, "title", "A"), GE_OK);
    CHECK_EQ(tx_prop_set(d, "author", "B"), GE_OK);
    /* The same property twice, a removal and a new one, with text. */
    n = tx_op_prop(op, 200, "title", "A1");
    n = (u16)(n + tx_op_insert(op + n, 100, 0, (const u8 *)"xy", 2, 0));
    n = (u16)(n + tx_op_prop(op + n, 100, "title", ""));
    n = (u16)(n + tx_op_prop(op + n, 100, "lang", "en"));
    CHECK_EQ(tx_op_complete(d, op, n, full, sizeof full, &n), GE_OK);
    CHECK_EQ(tx_op_apply(d, full, n), GE_OK);
    CHECK_EQ(tx_prop_count(d), 2);
    CHECK_STR(tx_prop_key(d, 0), "author");
    CHECK_STR(tx_prop_key(d, 1), "lang");
    CHECK(tx_prop_get(d, "title") == NULL);
    CHECK_EQ(tx_op_invert(full, n, inv, sizeof inv, &n), GE_OK);
    CHECK_EQ(tx_op_apply(d, inv, n), GE_OK);
    CHECK_EQ(tx_prop_count(d), 2);
    CHECK_STR(tx_prop_key(d, 0), "title");      /* in its old place */
    CHECK_STR(tx_prop_value(d, 0), "A");
    CHECK_STR(tx_prop_value(d, 1), "B");
    CHECK_EQ(tx_len(d->text), 1);
    tx_doc_free(d);
    CHECK_EQ(mem_used(), 0);
}

/* The model before the operation, for the mapping functions. */
#define OP_TEXT 1500
static u8 old_ch[OP_TEXT + 1];
static u32 old_len;

/* Builds a random operation of up to `sites` changes and makes the same
 * changes to the model. */
static u16 random_op(u16 sites, u32 max)
{
    u32 left = m_len, pos = 0, k;
    u16 n = 0, m, mask, value;
    u8 *p;

    for (; sites > 0 && n < sizeof op - 650; sites--) {
        k = rnd(rnd(3) == 0 ? 400 : 20);
        if (k >= left)
            break;
        n = tx_op_add_retain(op, n, sizeof op, k);
        pos += k;
        left -= k;
        value = (u16)rnd(8);
        switch (rnd(4)) {
        case 0:
            m = (u16)(1 + rnd(rnd(6) == 0 ? 600 : 10));
            if (m_len + m > max)
                m = 0;
            rnd_text(text, m);
            if (rnd(4) == 0 && m > 0) {
                m = 1;
                text[0] = '\n';
            }
            n = tx_op_add_insert(op, n, sizeof op, text, m, value);
            m_insert(pos, text, m, value);
            pos += m;
            break;
        case 1:
            k = rnd(rnd(6) == 0 ? 600 : 12);
            k = GUS_MIN(k, left - 1);
            n = tx_op_add_delete(op, n, sizeof op, k);
            m_delete(pos, k);
            left -= k;
            break;
        default:
            k = rnd(rnd(6) == 0 ? 600 : 12);
            k = GUS_MIN(k, left);
            mask = (u16)(1 + rnd(7));
            p = op + n;
            if (rnd(2) == 0) {
                m = tx_op_attr(p, (u16)(sizeof op - n), 0, k, mask, value);
                m_attr(pos, k, mask, value, 0);
            } else {
                m = tx_op_pattr(p, (u16)(sizeof op - n), 0, k, mask, value);
                m_attr(pos, k, mask, value, 1);
            }
            n = (u16)(n + m);
            pos += k;
            left -= k;
            break;
        }
    }
    return n;
}

/* Every character that survives is where the map says, and nothing outside
 * the extent has changed. */
static int maps_ok(const u8 *p, u16 n)
{
    u32 from, to, i, q;
    int any = tx_op_extent(p, n, &from, &to);

    if ((i32)(m_len - old_len) != tx_op_delta(p, n))
        return 0;
    if (!any)
        return memcmp(m_ch, old_ch, (size_t)m_len) == 0;
    if (memcmp(m_ch, old_ch, (size_t)from) != 0 || to > m_len ||
        m_len - to > old_len ||
        memcmp(m_ch + to, old_ch + (old_len - (m_len - to)),
               (size_t)(m_len - to)) != 0)
        return 0;
    for (i = 0; i < 20; i++) {
        q = rnd(old_len);
        if (tx_op_map(p, n, q, 0) > tx_op_map(p, n, q, 1))
            return 0;
        /* A deleted one maps to what follows: tell it by its neighbour. */
        if (q + 1 < old_len &&
            tx_op_map(p, n, q + 1, 0) == tx_op_map(p, n, q, 1) + 1 &&
            m_ch[tx_op_map(p, n, q, 1)] != old_ch[q])
            return 0;
    }
    return tx_op_map(p, n, old_len - 1, 1) == m_len - 1;
}

#ifdef GUS_HOST
#define ROUNDS 15000
#else
#define ROUNDS 60
#endif

static void test_random(void)
{
    TxDoc *d;
    u16 i, n, nf, ni;
    u32 sum, len;
    int use_full;

    m_reset();
    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (i = 0; i < ROUNDS; i++) {
        memcpy(old_ch, m_ch, (size_t)m_len);
        old_len = m_len;
        sum = tx_checksum(d->text);
        len = tx_len(d->text);
        n = random_op((u16)(1 + rnd(8)), OP_TEXT);
        if (!maps_ok(op, n) ||
            tx_op_complete(d, op, n, full, sizeof full, &nf) != GE_OK ||
            !maps_ok(full, nf) ||
            tx_op_invert(full, nf, inv, sizeof inv, &ni) != GE_OK)
            break;
        use_full = rnd(2) == 0;
        if (tx_op_apply(d, use_full ? full : op, use_full ? nf : n) != GE_OK ||
            !m_same(d->text))
            break;
        if (tx_op_apply(d, inv, ni) != GE_OK || tx_len(d->text) != len ||
            tx_check(d->text) != GE_OK || tx_checksum(d->text) != sum)
            break;
        if (tx_op_apply(d, op, n) != GE_OK || !m_same(d->text))
            break;
    }
    CHECK_EQ(i, ROUNDS);
    tx_doc_free(d);
    CHECK_EQ(mem_used(), 0);
}

/* Operations with many sites, large runs and dense attributes on a text of
 * many chunks (host only: it is the reservation arithmetic that is on
 * trial, and it is the same everywhere). */
#ifdef GUS_HOST
static void test_dense(void)
{
    TxDoc *d;
    u16 i, n;
    u32 k;

    m_reset();
    CHECK_EQ(tx_doc_new(&d), GE_OK);
    for (i = 0; i < 6000; i++) {
        n = 0;
        if (rnd(4) == 0) {              /* one long run */
            k = rnd(m_len);
            rnd_text(text, 2048);
            if (m_len < 60000UL) {
                n = tx_op_insert(op, sizeof op, k, text, 2048, 1);
                m_insert(k, text, 2048, 1);
            }
        } else {
            n = random_op((u16)(1 + rnd(400)), 60000UL);
        }
        if (tx_op_validate(op, n, 0) != GE_OK)
            break;
        if (tx_op_apply(d, op, n) != GE_OK || tx_check(d->text) != GE_OK)
            break;
        if (i % 50 == 0 && !m_same(d->text))
            break;
        if (m_len > 50000UL) {
            k = rnd(m_len - 45000UL);
            n = tx_op_delete(op, sizeof op, k, 45000UL);
            m_delete(k, 45000UL);
            if (tx_op_apply(d, op, n) != GE_OK || !m_same(d->text))
                break;
        }
    }
    CHECK_EQ(i, 6000);
    tx_doc_free(d);
}
#endif

/* Operations refused for lack of memory change neither text nor
 * properties; the others work completely. */
static void test_nomem(void)
{
    TxDoc *d;
    u16 i, n, refused = 0, done = 0;
    u32 sum, len;
    int rc;

    mem_shutdown();
    CHECK_EQ(mem_init(14000, 14000, 256), GE_OK);
    CHECK_EQ(tx_doc_new(&d), GE_OK);
    CHECK_EQ(tx_prop_set(d, "k", "old"), GE_OK);
    rnd_text(text, 2000);
    for (i = 0; i < ROUNDS; i++) {
        /* An operation needs only the text's length to be built. */
        m_len = tx_len(d->text);
        tx_read(d->text, 0, m_ch, (u16)m_len);
        n = random_op((u16)(1 + rnd(rnd(4) == 0 ? 40 : 6)), 5000);
        n = (u16)(n + tx_op_prop(op + n, 100, "k", "new"));
        sum = tx_checksum(d->text);
        len = tx_len(d->text);
        rc = tx_op_apply(d, op, n);
        if (tx_check(d->text) != GE_OK || mem_locks() != 0)
            break;
        if (rc == GE_OK) {
            done++;
            if (tx_len(d->text) != m_len ||
                strcmp(tx_prop_get(d, "k"), "new") != 0 ||
                tx_prop_set(d, "k", "old") != GE_OK)
                break;
        } else {
            refused++;
            if (rc != GE_NOMEM || tx_len(d->text) != len ||
                tx_checksum(d->text) != sum ||
                strcmp(tx_prop_get(d, "k"), "old") != 0)
                break;
        }
        if (rnd(3) == 0 && m_len < 4000)
            (void)tx_insert(d->text, rnd(tx_len(d->text)), text, 900, 0);
    }
    CHECK_EQ(i, ROUNDS);
    CHECK(refused > 0);
    CHECK(done > 0);
    tx_doc_free(d);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
#ifdef GUS_HOST
    CHECK_EQ(mem_init(4000000UL, 4000000UL, 0), GE_OK);
#else
    CHECK_EQ(mem_init(60000UL, 60000UL, 0), GE_OK);
#endif
    GT_RUN(test_builders);
    GT_RUN(test_validate);
    GT_RUN(test_map);
    GT_RUN(test_props);
    GT_RUN(test_random);
#ifdef GUS_HOST
    GT_RUN(test_dense);
#endif
    GT_RUN(test_nomem);
    mem_shutdown();
    return GT_END();
}
