/* t_txmodel.h -- shared by t_txstore.c and t_txop.c: a trivial reference model of a
 * text (flat arrays) and a comparison with the real store. */
#ifndef T_TXMODEL_H
#define T_TXMODEL_H

#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gustext.h"
#include "gtest.h"

#ifdef GUS_HOST
#define M_MAX 200000UL
#else
#define M_MAX 6000
#endif

static u8 m_ch[M_MAX];
static u16 m_at[M_MAX];
static u32 m_len;

static u32 rnd_seed = 1;

/* A number from 0 to n - 1. */
static u32 rnd(u32 n)
{
    rnd_seed = rnd_seed * 1103515245UL + 12345;
    if (n <= 0x7FFF)
        return (u16)((u16)(rnd_seed >> 16) & 0x7FFF) % (u16)n;
    return (rnd_seed >> 4) % n;
}

static void m_reset(void)
{
    m_ch[0] = '\n';
    m_at[0] = 0;
    m_len = 1;
}

static void m_insert(u32 pos, const u8 *text, u16 n, u16 attr)
{
    u16 i;

    memmove(m_ch + pos + n, m_ch + pos, (size_t)(m_len - pos));
    memmove(m_at + pos + n, m_at + pos, (size_t)(m_len - pos) * 2);
    for (i = 0; i < n; i++) {
        m_ch[pos + i] = text[i];
        m_at[pos + i] = attr;
    }
    m_len += n;
}

static void m_delete(u32 pos, u32 n)
{
    m_len -= n;
    memmove(m_ch + pos, m_ch + pos + n, (size_t)(m_len - pos));
    memmove(m_at + pos, m_at + pos + n, (size_t)(m_len - pos) * 2);
}

static void m_attr(u32 pos, u32 n, u16 mask, u16 value, int marks)
{
    for (; n > 0; n--, pos++)
        if ((m_ch[pos] == '\n') == marks)
            m_at[pos] = (u16)((m_at[pos] & ~mask) | (value & mask));
}

/* 1 if the store holds what the model holds and is consistent. */
static int m_same(const TxStore *t)
{
    static u8 buf[300];
    u32 pos = 0;
    u16 n, i, attr;

    if (tx_check(t) != GE_OK || mem_locks() != 0 || tx_len(t) != m_len)
        return 0;
    while (pos < m_len) {
        n = tx_run(t, pos, buf, sizeof buf, &attr);
        if (n == 0 || memcmp(buf, m_ch + pos, n) != 0)
            return 0;
        for (i = 0; i < n; i++)
            if (m_at[pos + i] != attr || (n > 1 && buf[i] == '\n'))
                return 0;
        pos += n;
        /* The run is as long as it can be. */
        if (n < sizeof buf && pos < m_len && buf[0] != '\n' &&
            m_ch[pos] != '\n' && m_at[pos] == attr)
            return 0;
    }
    return tx_run(t, pos, buf, 10, &attr) == 0;
}

/* Fills buf with n random characters that are no paragraph marks. */
static void rnd_text(u8 *buf, u16 n)
{
    while (n-- > 0)
        buf[n] = (u8)(rnd(20) == 0 ? 200 : 'a' + rnd(26));
}

#endif
