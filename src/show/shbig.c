/* shbig.c -- block letters, for titles the last row can read (SH-3). */
#include "sh_int.h"

/* The characters from 32 to 95, five rows of up to five cells: bits 27 to 23
 * are the top row from the left, then the others; bits 0 to 2 the width.
 * t_show_cell draws them all. */
static const u32 font[64] = {
    0x0000002UL, 0x8420081UL, 0xA500003UL, 0x57D5F55UL, 0x7D1C5F5UL, 0x9111094UL,
    0x641B26DUL, 0x8400001UL, 0x4421042UL, 0x8210882UL, 0xA2388A3UL, 0x0238803UL,
    0x0000882UL, 0x0038003UL, 0x0000081UL, 0x1111084UL, 0x64A5264UL, 0x46108E3UL,
    0xE0990F4UL, 0xE0982E4UL, 0x94BC214UL, 0xF4382E4UL, 0x6439264UL, 0xF088844UL,
    0x6499264UL, 0x649C264UL, 0x0401001UL, 0x0200882UL, 0x2220823UL, 0x0701C03UL,
    0x8208883UL, 0xE098044UL, 0x756F075UL, 0x64BD294UL, 0xE4B92E4UL, 0x7421074UL,
    0xE4A52E4UL, 0xF4390F4UL, 0xF439084UL, 0x742D274UL, 0x94BD294UL, 0xE2108E3UL,
    0x1085264UL, 0x9531494UL, 0x84210F4UL, 0x8EEB18DUL, 0x8E6B38DUL, 0x64A5264UL,
    0xE4B9084UL, 0x64A566DUL, 0xE4B9494UL, 0x74182E4UL, 0xF908425UL, 0x94A5264UL,
    0x8C54A25UL, 0x8C6BB8DUL, 0x8A88A8DUL, 0x8A88425UL, 0xF1110F4UL, 0xC4210C2UL,
    0x8410414UL, 0xC2108C2UL, 0x4500003UL, 0x00000F4UL
};

/* Small letters look like capitals; what the font does not have is a
 * space. */
static u32 glyph(u8 c)
{
    if (c >= 'a' && c <= 'z')
        c = (u8)(c - 32);
    return font[c >= 32 && c < 96 ? c - 32 : 0];
}

int sh_big_width(const u8 *s, u16 n)
{
    int w = 0;

    while (n-- > 0)
        w += (int)(glyph(*s++) & 7) + 1;
    return w;
}

void sh_big_draw(ShCanvas *c, int x, int y, const u8 *s, u16 n, u8 look)
{
    static const u8 blanks[] = "     ";
    u32 g;
    u8 row;                     /* the cells of a row: bits 4 to 0 */
    int i, i1, r;

    for (; n > 0; n--, s++, x += (int)(g & 7) + 1) {
        g = glyph(*s);
        for (r = 0; r < SH_BIG_ROWS; r++) {
            row = (u8)((g >> (23 - 5 * r)) & 31);
            for (i = 0; i < 5; i = i1 + 1) {
                for (i1 = i; row & (16 >> i1); i1++)
                    ;
                if (i1 > i)
                    sh_putn(c, x + i, y + r, blanks, i1 - i,
                            (u8)(look | SHL_SOLID));
            }
        }
    }
}
