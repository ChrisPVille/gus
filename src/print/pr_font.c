/* pr_font.c -- queries of the built-in font metrics (PR-3). */
#include "pr_int.h"

static int check_font(int font)
{
    return font >= 0 && font < PR_NFONTS ? font : 0;
}

const char *pr_font_name(int font)
{
    return pr_fonts[check_font(font)].name;
}

u16 pr_char_width(int font, u8 ch)
{
    u8 i = (u8)(ch - 32);

    return pr_fonts[check_font(font)].w[i < PR_NWIDTHS ? i : 0];
}

PrLen pr_scale(u32 w, PrLen size)
{
    u16 pt = (u16)((u32)size / 1000);
    u16 frac = (u16)((u32)size - (u32)pt * 1000);
    u32 v = w * pt;

    if (frac != 0)
        v += w * frac / 1000;
    return (PrLen)v;
}

PrLen pr_text_width(int font, PrLen size, const u8 *s, u16 n)
{
    const u16 *w = pr_fonts[check_font(font)].w;
    u32 sum = 0;
    u8 i;

    while (n-- > 0) {
        i = (u8)(*s++ - 32);
        sum += w[i < PR_NWIDTHS ? i : 0];
    }
    return pr_scale(sum, size);
}

u16 pr_font_ascent(int font)
{
    return pr_fonts[check_font(font)].ascent;
}

u16 pr_font_descent(int font)
{
    return pr_fonts[check_font(font)].descent;
}
