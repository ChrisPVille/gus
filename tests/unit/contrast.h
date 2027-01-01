/* contrast.h -- for tests: whether a pair of colours can be read (OWN-12), on
 * the colours that xterm, Konsole (Breeze), the Linux console and the PC give
 * the sixteen numbers. Include after gtest.h and the TUI kit. */
#ifndef CONTRAST_H
#define CONTRAST_H

/* Relative luminance (WCAG) in thousandths, by PC colour number. */
static const i16 co_lum[4][16] = {
    { 0, 62, 437, 481, 130, 174, 566, 784,
      212, 171, 715, 787, 213, 285, 928, 1000 },
    { 19, 295, 458, 386, 186, 175, 321, 973,
      252, 371, 538, 270, 143, 129, 574, 1000 },
    { 0, 41, 321, 352, 102, 133, 194, 445,
      138, 154, 740, 806, 282, 348, 934, 1000 },
    { 0, 29, 287, 317, 85, 114, 150, 402,
      91, 156, 741, 807, 284, 350, 934, 1000 }
};
#define CO_KONSOLE 1

/* Red, green and blue of Konsole's colours. */
static const u8 co_konsole[16][3] = {
    { 35, 38, 39 }, { 29, 153, 243 }, { 17, 209, 22 }, { 26, 188, 156 },
    { 237, 21, 21 }, { 155, 89, 182 }, { 246, 116, 0 }, { 252, 252, 252 },
    { 127, 140, 141 }, { 61, 174, 233 }, { 28, 220, 154 }, { 22, 160, 133 },
    { 192, 57, 43 }, { 142, 68, 173 }, { 253, 188, 75 }, { 255, 255, 255 }
};

/* The contrast of two luminances, in hundredths. */
static i32 co_ratio(const i16 *lum, int a, int b)
{
    i32 x = lum[a], y = lum[b];

    return x > y ? (x + 50) * 100 / (y + 50) : (y + 50) * 100 / (x + 50);
}

/* 1 if text in this colour byte can be read on all four: a contrast of 2.5.
 * The blue of Konsole is so light that only white and black have that on it;
 * there 1.5 will do with a hue that is far away, as yellow is. */
static int co_ok(u8 color)
{
    const int fg = color & 15, bg = color >> 4 & 7;
    int i, k, far_off = 0;

    for (k = 0; k < 3; k++)
        far_off += abs((int)co_konsole[fg][k] - (int)co_konsole[bg][k]);
    for (i = 0; i < 4; i++)
        if (co_ratio(co_lum[i], fg, bg) <
            (i == CO_KONSOLE && far_off >= 400 ? 150 : 250))
            return 0;
    return 1;
}

static int co_screen(int x0, int y0, int x1, int y1);

static int co_check(const char *what, int no, u8 color)
{
    (void)co_screen;
    if (co_ok(color))
        return 1;
    printf("%s %d in %s: %d on %d cannot be read\n", what, no,
           tui_theme_name(), color & 15, color >> 4 & 7);
    return 0;
}

/* The characters in a part of the screen, without column x1 and row y1. */
static int co_screen(int x0, int y0, int x1, int y1)
{
    const ScrCell *c;
    int x, y, good = 1;

    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            c = scr_cell(x, y);
            if (c->ch != ' ' && !co_check("column", x, c->color))
                good = 0;
        }
    return good;
}

#endif
