/* pr_chars.c -- the characters of the suite in the sets of printers (PR-3).
 *
 * Text is Latin-1 (ISO 8859-1). The codes 128 to 159, which mean nothing there,
 * are taken as in Windows code page 1252: quotes, dashes, the bullet, the euro
 * and some letters. PostScript and PDF have all of these; for the other
 * drivers a character that the printer's set lacks becomes one that looks
 * like it (a letter without its accent), or '?', but never a blank.
 *
 * On DOS the tables are constants in the code segment of this section: they are
 * read by index, by the functions of this file only. */
#include "pr_int.h"
#include "guschar.h"
#include "guscore.h"
#include "gusos.h"

u8 pr_charset;

/* 128 to 159 in the encoding of titles in PDF files (PDFDocEncoding; from 160 on
 * that is Latin-1). */
static const u8 PR_CODE pdfdoc[32] = {
    0xA0, 0x3F, 0x91, 0x86, 0x8C, 0x83, 0x81, 0x82, 0x5E, 0x8B, 0x97, 0x88,
    0x96, 0x3F, 0x99, 0x3F, 0x3F, 0x8F, 0x90, 0x8D, 0x8E, 0x80, 0x85, 0x84,
    0x7E, 0x92, 0x9D, 0x89, 0x9C, 0x3F, 0x9E, 0x98
};

int pr_charset_set(const char *name)
{
    static const char *const names[] = {
        "auto", "ascii", "latin1", "cp437", "cp850", "utf8"
    };
    u8 i;

    for (i = 0; i < GUS_COUNT(names); i++)
        if (gus_stricmp(name, names[i]) == 0) {
            pr_charset = i;
            return GE_OK;
        }
    pr_charset = PR_CS_AUTO;
    return GE_NOTFOUND;
}

u8 pr_text_set(void)
{
    if (pr_charset != PR_CS_AUTO)
        return pr_charset;
    switch (os_codepage()) {
    case 0:
        return PR_CS_UTF8;
    case 437:
        return PR_CS_437;
    case 850:
    case 858:                   /* the same with a euro */
        return PR_CS_850;
    case 1252:
        return PR_CS_LATIN1;
    }
    return PR_CS_ASCII;
}

u8 pr_char_has(int set, u8 c)
{
    if (c < 128)
        return (u8)(c < 32 || c == 127 ? ' ' : c);
    return ch_has(set, c);      /* PR_CS_* are CH_* */
}

u8 pr_char_in(int set, u8 c)
{
    const u8 k = pr_char_has(set, c);

    return k != 0 ? k : ch_like(c);
}

void pr_put_char(IoWr *w, int set, u8 c)
{
    u8 b[3];

    if (set != PR_CS_UTF8 || c < 128 || ch_has(CH_UTF8, c) != c)
        io_putc(w, pr_char_in(set, c));
    else
        io_write(w, b, (u16)ch_put_utf8(b, c));
}

u8 pr_char_pdfdoc(u8 c)
{
    return c >= 128 && c < 160 ? pdfdoc[c - 128]
         : c >= 160 ? (u8)(c == 0xA0 ? ' ' : c == 0xAD ? '-' : c)
         : pr_char_has(PR_CS_ASCII, c);
}
