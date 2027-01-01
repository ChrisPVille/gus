/* scr_chars.c -- characters above 127 on the screen: which set it has, and what
 * is sent for those that it lacks. */
#include "gus.h"
#include "guschar.h"
#include "guscore.h"
#include "scr_int.h"

u8 scr_out[128];
u8 scr_charset;

int scr_charset_set(const char *name)
{
    static const char *const names[] = { "auto", "ascii", "latin1", "", "",
                                         "utf8" };
    const u8 was = scr_charset;
    u8 i;

    for (i = 0; i < GUS_COUNT(names) - 1; i++)
        if (gus_stricmp(name, names[i]) == 0)
            break;
    if (gus_stricmp(name, names[i]) != 0)
        i = CH_AUTO;
    scr_charset = i;
    if (i != was)
        scr_invalidate();       /* clear() takes the new one */
    return i != CH_AUTO || gus_stricmp(name, names[0]) == 0 ? GE_OK
                                                           : GE_NOTFOUND;
}

void scr_chars_fill(int set)
{
    u16 c;
    u8 k;

    for (c = 128; c < 256; c++) {
        k = ch_has(set, (u8)c);
        scr_out[c - 128] = k != 0 ? k : ch_like((u8)c);
    }
}

void scr_chars_again(void)
{
    ScrRect was;
    ScrCell c;
    int x, y;

    scr_flush();                /* now the rows are where the terminal's are */
    scr_get_clip(&was);
    scr_clip(NULL);
    for (y = 0; y < scr_rows(); y++)
        for (x = 0; x < scr_cols(); x++) {
            c = *scr_cell(x, y);
            if (c.ch < 128)
                continue;
            scr_srow[y][x].ch = 0;      /* unlike any other */
            scr_put(x, y, ' ', SCR_ATTR(c.color, c.mono));
            scr_put(x, y, c.ch, SCR_ATTR(c.color, c.mono));
        }
    scr_clip(&was);
    scr_flush();
}
