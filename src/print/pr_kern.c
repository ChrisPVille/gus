/* pr_kern.c -- kerning pairs of Times and Helvetica (PR-16).
 *
 * The tables are constants in the code segment on DOS, so only the functions
 * of this file read them. */
#include "pr_int.h"
#include "pr_kerns.h"

/* Number of the pairs of a font, or -1. */
static int face_of(int font)
{
    if (font >= PR_COURIER)
        return -1;
    return font >= PR_HELV ? 4 + (font & PR_F_BOLD) : font;
}

/* Number of characters of s up to the first pair, of which only the second
 * may be the last one, and what is added there: 0 if there is none. The pairs
 * of a letter are sorted. */
static u16 seek(int face, const u8 *s, u16 n, int *k)
{
    /* The tables lie in this section's code segment (PR_CODE): they are
     * read by index, not through pointers, as the prologue in pr_ps.c. */
    const u16 base = kern_base[face];
    u16 p, end;
    u16 left = n;
    u8 a = *s, b, c;

    while (--left != 0) {
        a = (u8)(a - 32);
        b = *++s;
        if (a < 95) {
            p = (u16)(base + kern_first[face][a]);
            end = (u16)(base + kern_first[face][a + 1]);
            for (; p < end; p++) {
                c = kern_next[p];
                if (c < b)
                    continue;
                if (c > b)
                    break;
                *k = kern_value[p] - KERN_BIAS;
                return (u16)(n - left);
            }
        }
        a = b;
    }
    *k = 0;
    return n;
}

i16 pr_kern_sum(int font, const u8 *s, u16 n)
{
    const int face = face_of(font);
    i16 sum = 0;
    u16 i;
    int k;

    if (face < 0)
        return 0;
    for (; n > 1; s += i, n = (u16)(n - i)) {
        i = seek(face, s, n, &k);
        sum = (i16)(sum + k);
    }
    return sum;
}

u16 pr_kern_next(int font, const u8 *s, u16 n, int *k)
{
    const int face = face_of(font);

    *k = 0;
    return face < 0 || n < 2 ? n : seek(face, s, n, k);
}

PrLen pr_page_text_width(const PrPage *p, int font, PrLen size, const u8 *s,
                         u16 n)
{
    PrLen w = pr_text_width(font, size, s, n);
    int k;
    u16 i;

    if (!(p->type & PR_TYPE_KERN))
        return w;
    for (; n > 0; s += i, n = (u16)(n - i)) {
        i = pr_kern_next(font, s, n, &k);
        if (k < 0)
            w -= pr_scale((u32)-k, size);
        else
            w += pr_scale((u32)k, size);
    }
    return w;
}
