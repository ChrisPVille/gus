/* guschar.c -- the characters of GUS in Unicode, in ASCII and in the sets of
 * screens and printers.
 *
 * On DOS the tables are constants in the code segment of this section: they are
 * read by index, by the functions of this file only, and take no memory while
 * they are not needed. */
#include "guschar.h"

#ifdef GUS_DOS
#define CH_CODE __based(__segname("_CODE"))
#else
#define CH_CODE
#endif

/* What stands for the characters from 128 on where there is only ASCII. A sign
 * whose look-alike would say something else (per mille, fractions, raised
 * figures, plus-minus) is '?'. */
static const char CH_CODE like[129] =
    "E\?,f\".++^\?S<O\?Z\?\?''\"\"*--~Ts>o\?zY"
    " !cL\?Y|S\"Ca<\?-R-o\?\?\?'u\?.,\?o>\?\?\?\?"
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuyty";

/* The characters from 160 on in code pages 437 and 850; 0: not there. The
 * paragraph signs of 437 are control characters for a printer. */
static const u8 CH_CODE cp437[96] = {
    0xFF, 0xAD, 0x9B, 0x9C, 0x00, 0x9D, 0x00, 0x00, 0x00, 0x00, 0xA6, 0xAE,
    0xAA, 0x00, 0x00, 0x00, 0xF8, 0xF1, 0xFD, 0x00, 0x00, 0xE6, 0x00, 0xFA,
    0x00, 0x00, 0xA7, 0xAF, 0xAC, 0xAB, 0x00, 0xA8, 0x00, 0x00, 0x00, 0x00,
    0x8E, 0x8F, 0x92, 0x80, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xA5, 0x00, 0x00, 0x00, 0x00, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x9A, 0x00, 0x00, 0xE1, 0x85, 0xA0, 0x83, 0x00, 0x84, 0x86, 0x91, 0x87,
    0x8A, 0x82, 0x88, 0x89, 0x8D, 0xA1, 0x8C, 0x8B, 0x00, 0xA4, 0x95, 0xA2,
    0x93, 0x00, 0x94, 0xF6, 0x00, 0x97, 0xA3, 0x96, 0x81, 0x00, 0x00, 0x98
};
static const u8 CH_CODE cp850[96] = {
    0xFF, 0xAD, 0xBD, 0x9C, 0xCF, 0xBE, 0xDD, 0xF5, 0xF9, 0xB8, 0xA6, 0xAE,
    0xAA, 0xF0, 0xA9, 0xEE, 0xF8, 0xF1, 0xFD, 0xFC, 0xEF, 0xE6, 0xF4, 0xFA,
    0xF7, 0xFB, 0xA7, 0xAF, 0xAC, 0xAB, 0xF3, 0xA8, 0xB7, 0xB5, 0xB6, 0xC7,
    0x8E, 0x8F, 0x92, 0x80, 0xD4, 0x90, 0xD2, 0xD3, 0xDE, 0xD6, 0xD7, 0xD8,
    0xD1, 0xA5, 0xE3, 0xE0, 0xE2, 0xE5, 0x99, 0x9E, 0x9D, 0xEB, 0xE9, 0xEA,
    0x9A, 0xED, 0xE8, 0xE1, 0x85, 0xA0, 0x83, 0xC6, 0x84, 0x86, 0x91, 0x87,
    0x8A, 0x82, 0x88, 0x89, 0x8D, 0xA1, 0x8C, 0x8B, 0xD0, 0xA4, 0x95, 0xA2,
    0x93, 0xE4, 0x94, 0xF6, 0x9B, 0x97, 0xA3, 0x96, 0x81, 0xEC, 0xE7, 0x98
};

/* 128 to 159 as Unicode; 0: no meaning. */
static const u16 CH_CODE uni[32] = {
    0x20AC, 0x0000, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x0000, 0x017D, 0x0000,
    0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x0000, 0x017E, 0x0178
};

/* The two signs for each character from 128 on. */
static const char CH_CODE pairs[257] =
    "e=\0\0,'f,,\"..|-|=^^%oS<.<OE\0\0Z<\0\0"
    "\0\0'<'>\"<\">.=-n-m~~TMs<.>oe\0\0z<Y\""
    "  !!c/L-xoY=||so\"\"OCa_<<-,--OR-^"
    "oo+-2^3^''muP!.^,,1^o_>>141234\?\?"
    "A`A'A^A~A\"A*AEC,E`E'E^E\"I`I'I^I\""
    "D-N~O`O'O^O~O\"xxO/U`U'U^U\"Y'THss"
    "a`a'a^a~a\"a*aec,e`e'e^e\"i`i'i^i\""
    "d-n~o`o'o^o~o\":-o/u`u'u^u\"y'thy\"";

u16 ch_unicode(u8 c)
{
    const u16 u = c >= 128 && c < 160 ? uni[c - 128] : c;

    return u != 0 ? u : c;
}

u8 ch_from_unicode(u32 u)
{
    u8 i;

    if (u < 0x100 && (u < 128 || u >= 160 || uni[(u16)u - 128] == 0))
        return (u8)u;
    for (i = 0; i < 32; i++)
        if (uni[i] == u)
            return (u8)(128 + i);
    return 0;
}

u8 ch_like(u8 c)
{
    return (u8)like[c - 128];
}

/* What DEC Multinational has not of Latin-1. */
static const char CH_CODE no_dec[] =
    "\240\246\250\254\255\256\257\264\270\276\320\327\335\336\360\367\375\376\377";

/* The code in DEC Multinational. */
static u8 in_dec(u8 c)
{
    u8 i;

    switch (c) {
    case 0x8C:                  /* OE, oe, Y with two dots, both cases */
        return 0xD7;
    case 0x9C:
        return 0xF7;
    case 0x9F:
        return 0xDD;
    case 0xFF:
        return 0xFD;
    case 0xA4:
        return 0xA8;
    }
    for (i = 0; no_dec[i] != 0; i++)
        if ((u8)no_dec[i] == c)
            return 0;
    return (u8)(c >= 160 ? c : 0);
}

/* The code as the set has it. */
static u8 code_in(int set, u8 c)
{
    switch (set) {
    case CH_LATIN1:
        return (u8)(c >= 160 ? c : 0);
    case CH_UTF8:
        return (u8)(c >= 160 || uni[c - 128] != 0 ? c : 0);
    case CH_WIN:                /* as of 1992, in the LaserJet 4 */
        return (u8)(c >= 160 ||
                    (uni[c - 128] != 0 && c != 0x80 && c != 0x8E &&
                     c != 0x9E) ? c : 0);
    case CH_DEC:
    case CH_DEC7:
        return in_dec(c);
    case CH_437:
    case CH_850:
    case CH_858:
        if (c == 0x80 && set == CH_858)
            return 0xD5;
        if (c < 160)
            return (u8)(c == 0x83 ? 0x9F : 0);
        return set == CH_437 ? cp437[c - 160] : cp850[c - 160];
    }
    return 0;
}

u8 ch_has(int set, u8 c)
{
    return (u8)(c == 0xA0 ? ' ' : c == 0xAD ? '-' : code_in(set, c));
}

u8 ch_back(int set, u8 k)
{
    u8 c;

    for (c = 255; c >= 128; c--)
        if (k >= 128 && code_in(set, c) == k)
            return c;
    return 0;
}

int ch_put_utf8(u8 *o, u8 c)
{
    const u16 u = ch_unicode(c);

    if (u < 0x800) {
        o[0] = (u8)(0xC0 | (u >> 6));
        o[1] = (u8)(0x80 | (u & 0x3F));
        return 2;
    }
    o[0] = (u8)(0xE0 | (u >> 12));
    o[1] = (u8)(0x80 | ((u >> 6) & 0x3F));
    o[2] = (u8)(0x80 | (u & 0x3F));
    return 3;
}

int ch_get_utf8(const u8 *s, int n, u32 *u)
{
    const u8 a = s[0];
    const int len = a < 0xE0 ? 2 : a < 0xF0 ? 3 : 4;
    u32 v = (u32)(a & (0x7F >> len));
    int i;

    if (a < 0xC2 || a > 0xF4)
        return -1;
    for (i = 1; i < len; i++) {
        if (i == n)
            return 0;
        if ((s[i] & 0xC0) != 0x80)
            return -1;
        v = v << 6 | (u32)(s[i] & 0x3F);
        /* Longer than it has to be, half of a pair of 16-bit codes, or too
         * large: the second byte shows it. */
        if (i == 1 && ((len == 3 && (v < 0x20 || (v >= 0x360 && v < 0x380))) ||
                       (len == 4 && (v < 0x10 || v >= 0x110))))
            return -1;
    }
    *u = v;
    return len;
}

int ch_pair(u8 c, char *two)
{
    const u16 i = (u16)((c - 128) * 2);

    two[0] = pairs[i];
    two[1] = pairs[i + 1];
    return two[0] != 0;
}

u8 ch_compose(u8 a, u8 b)
{
    u16 i;

    for (i = 0; i < 256 && a != 0; i += 2)
        if (((u8)pairs[i] == a && (u8)pairs[i + 1] == b) ||
            ((u8)pairs[i] == b && (u8)pairs[i + 1] == a))
            return (u8)(128 + i / 2);
    return 0;
}
