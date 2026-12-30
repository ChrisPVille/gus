/* spthes.c -- reading the thesaurus (docs/formats/gth.md). A look-up takes some
 * thirty small reads, which is nothing to a user who has asked for it. */
#include "gusthes.h"
#include "gusos.h"
#include "gusmem.h"
#include "guscore.h"
#include <string.h>

#define PER_BLOCK 16
#define HEAD 24
#define RECORD (2 + TH_WORD_MAX + 3)
#define ITEMS 512               /* bytes of a sense that are read */

static OsFile file = -1;
static u32 words, blocks_at, senses_at;

static u32 get32(const u8 *p)
{
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

/* Reads up to n bytes from a place; returns how many, or a GE_* code. */
static i16 read_at(u32 at, u8 *buf, u16 n)
{
    if (os_seek(file, (i32)at, OS_SEEK_SET) != (i32)at)
        return GE_IO;
    return os_read(file, buf, n);
}

void th_close(void)
{
    if (file >= 0)
        os_close(file);
    file = -1;
}

int th_open(const char *language, const char *path)
{
    char dir[GUS_PATH_MAX], whole[GUS_PATH_MAX], name[16];
    u8 head[HEAD];
    i16 n;
    int rc = GE_OK;

    if (file >= 0)
        return GE_OK;
    if (path == NULL) {
        gus_fmt(name, sizeof name, "%s.gth", language);
        rc = os_dir_lib(dir, sizeof dir);
        if (rc == GE_OK)
            rc = os_path_join(whole, sizeof whole, dir, name);
        path = whole;
    }
    if (rc != GE_OK)
        return rc;
    file = os_open(path, OS_RD);
    if (file < 0)
        return (int)file;
    n = read_at(0, head, HEAD);
    if (n != HEAD || memcmp(head, "GTH\x1a", 4) != 0)
        rc = n < 0 ? (int)n : GE_FORMAT;
    else if (head[4] != 1)
        rc = GE_VERSION;
    words = get32(head + 8);
    blocks_at = get32(head + 12);
    senses_at = get32(head + 16);
    if (rc != GE_OK)
        th_close();
    return rc;
}

/* ================= words by number ================= */

/* Reads word `no` into word (TH_WORD_MAX + 1 bytes), and where its senses are.
 * A block is read from its beginning: each word shares its front with the one
 * before. */
static int read_word(u32 no, char *word, u32 *senses)
{
    u8 buf[PER_BLOCK * 16];
    u8 where[4];
    u32 at;
    u16 have = 0, k = 0, i, stop = (u16)(no % PER_BLOCK);
    i16 n;

    if (no >= words)
        return GE_FORMAT;
    n = read_at(blocks_at + no / PER_BLOCK * 4, where, 4);
    if (n != 4)
        return n < 0 ? (int)n : GE_FORMAT;
    at = get32(where);
    for (i = 0; ; i++) {
        if (have - k < RECORD) {        /* the rest of the block */
            at += k;
            n = read_at(at, buf, sizeof buf);
            if (n < 0)
                return n;
            have = (u16)n;
            k = 0;
        }
        if (k + 2 > have || buf[k] + buf[k + 1] > TH_WORD_MAX ||
            k + 5 + buf[k + 1] > have)
            return GE_FORMAT;
        memcpy(word + buf[k], buf + k + 2, buf[k + 1]);
        word[buf[k] + buf[k + 1]] = 0;
        k = (u16)(k + 2 + buf[k + 1]);
        if (i == stop)
            break;
        k += 3;
    }
    *senses = senses_at + ((u32)buf[k] | (u32)buf[k + 1] << 8 |
                           (u32)buf[k + 2] << 16);
    return GE_OK;
}

/* The bytes of the words are in ascending order. */
static int find_word(const char *word, u32 *senses)
{
    char have[TH_WORD_MAX + 1];
    u32 lo = 0, hi = words, mid;
    int rc, d;

    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        rc = read_word(mid, have, senses);
        if (rc != GE_OK)
            return rc;
        d = strcmp(word, have);
        if (d == 0)
            return GE_OK;
        if (d < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return GE_NOTFOUND;
}

/* ================= endings ================= */

static int ends(const char *s, u16 n, const char *with)
{
    const u16 k = (u16)strlen(with);

    return n >= k + 2 && strcmp(s + n - k, with) == 0;
}

/* Attempt number i at the word without its ending, n bytes long; 0: that
 * one is nothing. */
static int without(char *s, u16 n, int i)
{
    switch (i) {
    case 0:
        if (!ends(s, n, "ies") && !ends(s, n, "ied") && !ends(s, n, "ily"))
            return 0;
        strcpy(s + n - 3, "y");
        return 1;
    case 1:                     /* gardens, moved, larger */
        if (!ends(s, n, "s") && !ends(s, n, "d") && !ends(s, n, "r"))
            return 0;
        s[n - 1] = 0;
        return 1;
    case 2:                     /* boxes, walked, warmer, quickly */
        if (!ends(s, n, "es") && !ends(s, n, "ed") && !ends(s, n, "er") &&
            !ends(s, n, "ly") && !ends(s, n, "st"))
            return 0;
        s[n - 2] = 0;
        return 1;
    case 3:                     /* walking, warmest */
    case 4:                     /* moving */
        if (!ends(s, n, "ing") && !ends(s, n, "est"))
            return 0;
        strcpy(s + n - 3, i == 4 ? "e" : "");
        return 1;
    case 5:                     /* stopped, stopping, bigger */
        n = (u16)(ends(s, n, "ing") || ends(s, n, "est") ? n - 3
                  : ends(s, n, "ed") || ends(s, n, "er") ? n - 2 : 0);
        if (n < 3 || s[n - 1] != s[n - 2])
            return 0;
        s[n - 1] = 0;
        return 1;
    }
    return -1;
}

/* ================= senses ================= */

static int read_senses(u32 at, ThSense *s, int max)
{
    u8 buf[4];
    int count, i;
    i16 n = read_at(at, buf, 1);

    if (n != 1)
        return n < 0 ? (int)n : GE_FORMAT;
    count = GUS_MIN((int)buf[0], max);
    at++;
    for (i = 0; i < count; i++) {
        n = read_at(at, buf, 4);        /* kind, items, bytes */
        if (n != 4)
            return n < 0 ? (int)n : GE_FORMAT;
        s[i].pos = buf[0];
        s[i].n = buf[1];
        s[i].at = at + 4;
        at += 4 + ((u32)buf[2] | (u32)buf[3] << 8);
    }
    return count;
}

int th_find(const char *word, char *found, ThSense *s, int max)
{
    const u16 n = (u16)strlen(word);
    char base[TH_WORD_MAX + 1];
    u32 senses;
    u16 i;
    int rc, form = -1, some = 1;

    if (file < 0 || n == 0 || n > TH_WORD_MAX)
        return 0;
    for (i = 0; i < n; i++)
        base[i] = (char)gus_tolower((u8)word[i]);
    base[n] = 0;
    for (;;) {
        strcpy(found, base);
        if (form >= 0)
            some = without(found, n, form);
        if (some < 0)
            return 0;
        rc = some ? find_word(found, &senses) : GE_NOTFOUND;
        if (rc == GE_OK)
            return read_senses(senses, s, max);
        if (rc != GE_NOTFOUND)
            return rc;
        form++;
    }
}

int th_item(const ThSense *s, u16 i, char *buf, u8 *kind)
{
    u8 *items;
    u32 v = 0, senses;
    u16 k = 0, shift;
    i16 n;
    int rc = GE_FORMAT;

    if (i >= s->n || file < 0)
        return 0;
    items = (u8 *)mem_palloc(ITEMS);
    if (items == NULL)
        return 0;
    n = read_at(s->at, items, ITEMS);
    for (;; i--) {
        for (v = 0, shift = 0; (i16)k < n && shift < 28; shift += 7) {
            v |= (u32)(items[k] & 0x7F) << shift;
            if (!(items[k++] & 0x80)) {
                rc = GE_OK;
                break;
            }
        }
        if (i == 0 || (i16)k >= n)
            break;
        rc = GE_FORMAT;
    }
    if (i > 0)
        rc = GE_FORMAT;
    mem_pfree(items);
    *kind = (u8)(v & 3);
    return rc == GE_OK && read_word(v >> 2, buf, &senses) == GE_OK;
}
