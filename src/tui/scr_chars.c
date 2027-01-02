/* scr_chars.c -- characters above 127 on the screen: which set it has, and what
 * is sent for those that it lacks. */
#include "gus.h"
#include "guschar.h"
#include "guscore.h"
#include "gusos.h"
#include "scr_int.h"

u8 scr_out[128];
u8 scr_charset;
u8 scr_marks = 1;

int scr_charset_set(const char *name)
{
    static const char *const names[] = { "auto", "ascii", "latin1", "437",
                                         "850", "utf8", "858", "dec", "dec7" };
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

void scr_marks_set(int on)
{
    if (scr_marks != (on != 0))
        scr_invalidate();
    scr_marks = (u8)(on != 0);
}

void scr_chars_fill(int set)
{
    u16 c;
    u8 k;

    for (c = 128; c < 256; c++) {
        k = set == CH_VT100 ? scr_dec_sign((u8)c) : ch_has(set, (u8)c);
        scr_out[c - 128] = k != 0 ? k : ch_like((u8)c);
    }
}

/* The set of a PC's screen and keyboard: what the user says, else the code page
 * of DOS. */
static int pc_set(void)
{
    const u16 cp = os_codepage();
    int set = CH_ASCII;

    if (cp == 437 || cp == 0)
        set = CH_437;
    else if (cp == 850 || cp == 858)
        set = cp == 850 ? CH_850 : CH_858;
    if (scr_charset != CH_AUTO && scr_charset != CH_LATIN1 &&
        scr_charset != CH_UTF8 && scr_charset < CH_DEC)
        set = scr_charset;
    return set;
}

u16 scr_pc_other(u8 k)
{
    return ch_other(pc_set(), k);
}

/* The pictures for the control codes of 437 hold three signs more. */
void scr_chars_pc(void)
{
    const int set = pc_set();

    scr_chars_fill(set);
    if (set != CH_ASCII) {
        scr_out[0x95 - 128] = 0x07;
        if (set == CH_437) {
            scr_out[0xA7 - 128] = 0x15;
            scr_out[0xB6 - 128] = 0x14;
        }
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
