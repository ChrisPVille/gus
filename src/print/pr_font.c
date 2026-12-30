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
    return pr_widths(check_font(font))[PR_COL(ch)];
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

PrLen pr_ratio(PrLen a, PrLen b, PrLen c)
{
    const PrLen most = PR_INCH(200);
    PrLen q = b / c, rest = b % c, v;

    if (q > 0 && a > most / q)
        return most;
    for (v = a * q; a > 0 && rest > 0; ) {      /* the binary fraction */
        a >>= 1;
        rest <<= 1;
        if (rest >= c) {
            rest -= c;
            v += a;
        }
    }
    return v;
}

PrLen pr_text_width(int font, PrLen size, const u8 *s, u16 n)
{
    const u16 *w = pr_widths(check_font(font));
    u32 sum = 0;

    for (; n > 0; n--, s++)
        sum += w[PR_COL(*s)];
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
