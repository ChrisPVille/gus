/* t_txstore.c -- the text store against known answers, against a reference
 * model, with many chunks and without memory. */
#include "t_txmodel.h"

static u8 big[2100];

/* Compares the functions that take a position, at pos. */
static int m_same_at(const TxStore *t, u32 pos)
{
    u8 buf[20];
    u32 s = pos, e = pos, i, index = 0, count = 0;
    u16 n;

    while (s > 0 && m_ch[s - 1] != '\n')
        s--;
    while (m_ch[e] != '\n')
        e++;
    for (i = 0; i < m_len; i++) {
        if (m_ch[i] == '\n') {
            count++;
            if (i < pos)
                index++;
        }
    }
    n = tx_read(t, pos, buf, sizeof buf);
    return n == GUS_MIN(m_len - pos, sizeof buf) &&
           memcmp(buf, m_ch + pos, n) == 0 &&
           tx_char(t, pos) == m_ch[pos] && tx_attr(t, pos) == m_at[pos] &&
           tx_para_index(t, pos) == index && tx_para_start(t, pos) == s &&
           tx_para_end(t, pos) == e && tx_para_pos(t, index) == s &&
           tx_para_attr(t, pos) == m_at[e] && tx_para_count(t) == count;
}

static void put(TxStore *t, u32 pos, const char *s, u16 attr)
{
    CHECK_EQ(tx_insert(t, pos, (const u8 *)s, (u16)strlen(s), attr), GE_OK);
}

/* 1 if the text reads s (up to 100 characters). */
static int reads(const TxStore *t, const char *s)
{
    u8 buf[100];
    u16 n = tx_read(t, 0, buf, sizeof buf);

    return n == strlen(s) && memcmp(buf, s, n) == 0;
}

static void test_basic(void)
{
    TxStore *t;
    u8 buf[20];
    u16 attr;

    CHECK_EQ(tx_new(&t), GE_OK);
    CHECK_EQ(tx_len(t), 1);
    CHECK_EQ(tx_char(t, 0), '\n');
    CHECK_EQ(tx_char(t, 1), 0);
    CHECK_EQ(tx_attr(t, 1), 0);
    CHECK_EQ(tx_para_count(t), 1);
    CHECK_EQ(tx_check(t), GE_OK);
    CHECK_EQ(tx_delete(t, 0, 1), GE_RANGE);
    CHECK_EQ(tx_insert(t, 1, (const u8 *)"x", 1, 0), GE_RANGE);
    CHECK_EQ(tx_insert(t, 0, (const u8 *)"a\n", 2, 0), GE_RANGE);
    CHECK_EQ(tx_insert(t, 0, (const u8 *)"\na", 2, 0), GE_RANGE);
    CHECK_EQ(tx_insert(t, 0, big, TX_CHUNK + 1, 0), GE_RANGE);
    CHECK_EQ(tx_insert(t, 0, (const u8 *)"", 0, 0), GE_OK);
    CHECK_EQ(tx_len(t), 1);

    put(t, 0, "world", 0);
    put(t, 0, "hello ", TXA_BOLD);
    put(t, 11, "!", 0);                     /* before the final mark */
    CHECK(reads(t, "hello world!\n"));
    CHECK_EQ(tx_run(t, 2, buf, 20, &attr), 4);
    CHECK_EQ(attr, TXA_BOLD);
    CHECK_MEM(buf, "llo ", 4);
    CHECK_EQ(tx_run(t, 2, NULL, 3, &attr), 3);
    CHECK_EQ(tx_run(t, 6, buf, 20, &attr), 6);
    CHECK_EQ(attr, 0);
    CHECK_EQ(tx_run(t, 12, buf, 20, &attr), 1);
    CHECK_EQ(buf[0], '\n');

    /* Splitting and joining a paragraph. */
    put(t, 5, "\n", TXS_H1);
    CHECK(reads(t, "hello\n world!\n"));
    CHECK_EQ(tx_para_count(t), 2);
    CHECK_EQ(tx_para_attr(t, 0), TXS_H1);
    CHECK_EQ(tx_para_attr(t, 5), TXS_H1);
    CHECK_EQ(tx_para_attr(t, 6), 0);
    CHECK_EQ(tx_para_start(t, 5), 0);
    CHECK_EQ(tx_para_start(t, 6), 6);
    CHECK_EQ(tx_para_end(t, 0), 5);
    CHECK_EQ(tx_para_end(t, 6), 14 - 1);
    CHECK_EQ(tx_para_index(t, 5), 0);
    CHECK_EQ(tx_para_index(t, 6), 1);
    CHECK_EQ(tx_para_pos(t, 1), 6);
    CHECK_EQ(tx_para_pos(t, 99), 6);
    CHECK_EQ(tx_set_pattr(t, 13, 1, TXP_STYLE, TXS_LI), GE_OK);
    CHECK_EQ(tx_delete(t, 5, 1), GE_OK);
    CHECK(reads(t, "hello world!\n"));
    CHECK_EQ(tx_para_attr(t, 0), TXS_LI);   /* those of the later mark */

    CHECK_EQ(tx_delete(t, 5, 8), GE_RANGE);
    CHECK_EQ(tx_delete(t, 13, 0), GE_RANGE);
    CHECK_EQ(tx_delete(t, 5, 7), GE_OK);
    CHECK(reads(t, "hello\n"));
    CHECK_EQ(tx_check(t), GE_OK);
    CHECK_EQ(mem_locks(), 0);
    tx_free(t);
    tx_free(NULL);
    CHECK_EQ(mem_used(), 0);
}

static void test_attr(void)
{
    TxStore *t;
    u16 attr;

    CHECK_EQ(tx_new(&t), GE_OK);
    put(t, 0, "one", TXA_ITALIC);
    put(t, 3, "\n", TXS_H2 | TXP_KEEP);
    put(t, 4, "two", 0);
    CHECK_EQ(tx_set_attr(t, 1, 7, TXA_BOLD | TXA_UNDER, TXA_BOLD), GE_OK);
    CHECK_EQ(tx_attr(t, 0), TXA_ITALIC);
    CHECK_EQ(tx_attr(t, 1), TXA_ITALIC | TXA_BOLD);
    CHECK_EQ(tx_attr(t, 3), TXS_H2 | TXP_KEEP);     /* a mark is skipped */
    CHECK_EQ(tx_attr(t, 4), TXA_BOLD);
    CHECK_EQ(tx_attr(t, 7), 0);
    CHECK_EQ(tx_set_pattr(t, 0, 8, TXP_STYLE, 0xFF00 | TXS_LI), GE_OK);
    CHECK_EQ(tx_attr(t, 3), TXS_LI | TXP_KEEP);
    CHECK_EQ(tx_attr(t, 7), TXS_LI);
    CHECK_EQ(tx_attr(t, 0), TXA_ITALIC);
    CHECK_EQ(tx_set_attr(t, 0, 8, 0xFFFF, 0), GE_OK);
    CHECK_EQ(tx_run(t, 0, NULL, 99, &attr), 3);
    CHECK_EQ(attr, 0);
    CHECK_EQ(tx_set_attr(t, 0, 9, 1, 1), GE_RANGE);
    CHECK_EQ(tx_set_attr(t, 9, 0, 1, 1), GE_RANGE);
    CHECK_EQ(tx_set_attr(t, 8, 0, 1, 1), GE_OK);
    CHECK_EQ(tx_check(t), GE_OK);
    tx_free(t);
}

static void test_checksum(void)
{
    static const u8 flat[9] = { 'a', 0, 1, 'b', 0x02, 0, '\n', 0, 3 };
    TxStore *t;

    CHECK_EQ(tx_new(&t), GE_OK);
    put(t, 0, "a", 1);
    put(t, 1, "b", 0x0200);
    CHECK_EQ(tx_set_pattr(t, 0, 3, 0xFFFF, 3), GE_OK);
    CHECK(tx_checksum(t) == gus_crc32(0, flat, 9));
    tx_free(t);
}

/* Edits at and across chunk boundaries of a text of several chunks. */
static void test_chunks(void)
{
    TxStore *t;
    u16 i, attr;

    m_reset();
    CHECK_EQ(tx_new(&t), GE_OK);
    rnd_text(big, TX_CHUNK);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(tx_insert(t, tx_len(t) - 1, big, TX_CHUNK, 0), GE_OK);
        m_insert(m_len - 1, big, TX_CHUNK, 0);
    }
    CHECK(m_same(t));
    CHECK_EQ(tx_run(t, 0, NULL, 5000, &attr), 2 * TX_CHUNK);
    /* A mark and a letter at many places, the text being full there. */
    for (i = 1000; i < 3900; i += 150) {
        put(t, i, "\n", i & 7);
        m_insert(i, (const u8 *)"\n", 1, i & 7);
        put(t, i + 1, "Z", TXA_BOLD);
        m_insert(i + 1, (const u8 *)"Z", 1, TXA_BOLD);
        if (!m_same_at(t, i + 1) || !m_same_at(t, i))
            break;
    }
    CHECK(i >= 3900);
    CHECK(m_same(t));
    CHECK_EQ(tx_delete(t, 500, 3000), GE_OK);
    m_delete(500, 3000);
    CHECK(m_same(t));
    CHECK_EQ(tx_delete(t, 0, tx_len(t) - 1), GE_OK);
    CHECK_EQ(tx_len(t), 1);
    CHECK_EQ(tx_check(t), GE_OK);
    tx_free(t);
    CHECK_EQ(mem_used(), 0);
}

/* One random change of store and model; returns the store's status. */
static int step(TxStore *t, u32 max)
{
    u32 pos, n;
    u16 k, mask, value;
    int rc, marks;
    static u32 near_pos;

    /* Mostly close to the last place, as a person edits. */
    pos = rnd(3) == 0 ? rnd(m_len) : near_pos + rnd(9);
    if (pos >= m_len)
        pos = m_len - 1;
    near_pos = pos;
    value = (u16)rnd(8);
    switch (rnd(8)) {
    case 0: case 1: case 2:
        k = (u16)(1 + rnd(rnd(12) == 0 ? 1500 : 12));
        if (m_len + k > max)
            return GE_OK;
        rnd_text(big, k);
        rc = tx_insert(t, pos, big, k, value);
        if (rc == GE_OK)
            m_insert(pos, big, k, value);
        near_pos += k;
        return rc;
    case 3:
        if (m_len >= max)
            return GE_OK;
        rc = tx_insert(t, pos, (const u8 *)"\n", 1, value);
        if (rc == GE_OK)
            m_insert(pos, (const u8 *)"\n", 1, value);
        return rc;
    case 4: case 5:
        n = rnd(rnd(25) == 0 ? 3000 : 25);
        if (n > m_len - 1 - pos)
            n = m_len - 1 - pos;
        rc = tx_delete(t, pos, n);
        if (rc == GE_OK)
            m_delete(pos, n);
        return rc;
    default:
        n = rnd(rnd(12) == 0 ? 2000 : 8);
        if (n > m_len - pos)
            n = m_len - pos;
        mask = (u16)(1 + rnd(7));
        marks = rnd(3) == 0;
        rc = marks ? tx_set_pattr(t, pos, n, mask, value)
                   : tx_set_attr(t, pos, n, mask, value);
        if (rc == GE_OK)
            m_attr(pos, n, mask, value, marks);
        return rc;
    }
}

#ifdef GUS_HOST
#define STEPS 60000L
#define EVERY 250
#else
#define STEPS 1500L
#define EVERY 125
#endif

static void test_model(void)
{
    TxStore *t;
    long i;

    m_reset();
    CHECK_EQ(tx_new(&t), GE_OK);
    for (i = 1; i <= STEPS; i++) {
        if (step(t, M_MAX) != GE_OK)
            break;
        if (i % 25 == 0 && !m_same_at(t, rnd(m_len)))
            break;
        if (i % EVERY == 0 && !m_same(t))
            break;
    }
    CHECK_EQ(i, STEPS + 1);
    tx_free(t);
    CHECK_EQ(mem_used(), 0);
}

/* Enough chunks for several directory pages; more than 1 MB on the host. */
#ifdef GUS_HOST
#define PARAS 630U
#else
#define PARAS 75U
#endif

static void test_large(void)
{
    TxStore *t;
    u32 i, total = 0, len;

    CHECK_EQ(tx_new(&t), GE_OK);
    memset(big, 'x', sizeof big);
    /* Paragraphs of 1900 characters, the last ones first. */
    for (i = 0; i < PARAS; i++) {
        big[0] = (u8)(100 + i % 100);
        CHECK_EQ(tx_insert(t, 0, (const u8 *)"\n", 1, 0), GE_OK);
        CHECK_EQ(tx_insert(t, 0, big, 1900, 0), GE_OK);
        total += 1901;
    }
    CHECK_EQ(tx_check(t), GE_OK);
    CHECK_EQ(tx_len(t), total + 1);
    CHECK_EQ(tx_para_count(t), PARAS + 1);
    for (i = 0; i < PARAS; i += 7) {
        CHECK_EQ(tx_para_pos(t, i), i * 1901);
        CHECK_EQ(tx_para_index(t, i * 1901 + 5), i);
        CHECK_EQ(tx_char(t, i * 1901), 100 + (PARAS - 1 - i) % 100);
        CHECK_EQ(tx_para_start(t, i * 1901 + 1900), i * 1901);
    }
    /* Changes across all of it. */
    CHECK_EQ(tx_set_attr(t, 10, total - 20, 1, 1), GE_OK);
    CHECK_EQ(tx_attr(t, total / 2), 1);
    CHECK_EQ(tx_attr(t, 1900), 0);
    CHECK_EQ(tx_set_pattr(t, 0, total, 0xFF, 5), GE_OK);
    CHECK_EQ(tx_para_attr(t, total / 2), 5);
    CHECK_EQ(tx_check(t), GE_OK);
    len = tx_len(t);
    CHECK_EQ(tx_delete(t, 1000, total - 2000), GE_OK);
    CHECK_EQ(tx_len(t), len - (total - 2000));
    CHECK_EQ(tx_para_count(t), 2);
    CHECK_EQ(tx_check(t), GE_OK);
    CHECK_EQ(tx_delete(t, 0, tx_len(t) - 1), GE_OK);
    CHECK_EQ(tx_check(t), GE_OK);
    tx_free(t);
    CHECK_EQ(mem_used(), 0);
}

/* With hardly any memory, refused changes leave the text as it was. */
static void test_nomem(void)
{
    TxStore *t;
    long i, refused = 0;
    u32 sum;
    int rc;

    mem_shutdown();
    CHECK_EQ(mem_init(600, 0, 256), GE_NOMEM);
    CHECK_EQ(mem_init(9000, 9000, 256), GE_OK);
    m_reset();
    CHECK_EQ(tx_new(&t), GE_OK);
    rnd_text(big, 700);
    while ((rc = tx_insert(t, m_len / 2, big, 700, 0)) == GE_OK)
        m_insert(m_len / 2, big, 700, 0);
    CHECK_EQ(rc, GE_NOMEM);
    CHECK(m_same(t));
    for (i = 1; i <= STEPS / 5; i++) {
        sum = tx_checksum(t);
        if (i % 4 == 0) {                   /* keep it full */
            rc = tx_insert(t, m_len / 2, big, 700, 0);
            if (rc == GE_OK)
                m_insert(m_len / 2, big, 700, 0);
        } else {
            rc = step(t, M_MAX);
            rnd_text(big, 700);
        }
        if (rc == GE_NOMEM) {
            refused++;
            if (tx_checksum(t) != sum || !m_same(t))
                break;
        } else if (rc != GE_OK) {
            break;
        }
    }
    CHECK_EQ(i, STEPS / 5 + 1);
    CHECK(refused > 5);
    CHECK(m_same(t));
    /* Deleting always works, and makes room again. */
    CHECK_EQ(tx_delete(t, 0, tx_len(t) - 1), GE_OK);
    rnd_text(big, 500);
    CHECK_EQ(tx_insert(t, 0, big, 500, 0), GE_OK);
    tx_free(t);
    CHECK_EQ(mem_used(), 0);

    /* Not even a new text. */
    while (mem_palloc(200) != NULL)
        ;
    CHECK_EQ(tx_new(&t), GE_NOMEM);
    CHECK(t == NULL);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
#ifdef GUS_HOST
    CHECK_EQ(mem_init(4000000UL, 4000000UL, 0), GE_OK);
#else
    CHECK_EQ(mem_init(190000UL, 170000UL, 512), GE_OK);
#endif
    GT_RUN(test_basic);
    GT_RUN(test_attr);
    GT_RUN(test_checksum);
    GT_RUN(test_chunks);
    GT_RUN(test_model);
    GT_RUN(test_large);
    GT_RUN(test_nomem);
    mem_shutdown();
    return GT_END();
}
