/* tui_theme.c -- themes: what each role looks like. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"

#define P SC_PAIR
#define B SCR_BOLD
#define U SCR_UNDER
#define R SCR_REVERSE

/* Columns: flags for monochrome terminals (the same in every theme), then
 * the colour byte in the blue, the dark and the grey palette. Frames look
 * alike on a monochrome terminal whether active or not, so that switching
 * windows on a serial line only repaints the titles.
 *
 * t_tui_color checks the contrast of every pair on the colours of xterm,
 * Konsole and the PC. Bright on light grey or red on blue do not pass: white
 * on light grey was the OK button once. Of the desktop only the background is
 * seen. */
static const u8 roles[TR_COUNT][4] = {
    /* DESKTOP */ { 0, P(7, 3), P(7, 0), P(7, 0) },
    /* MENUBAR */ { R, P(0, 7), P(7, 4), P(0, 7) },
    /* MENUBAR_SEL */ { 0, P(15, 0), P(15, 0), P(7, 0) },
    /* MENUBAR_HOT */ { R | B, P(4, 7), P(14, 4), P(0, 7) },
    /* MENU */ { 0, P(0, 7), P(7, 4), P(0, 7) },
    /* MENU_SEL */ { R, P(15, 0), P(0, 7), P(7, 0) },
    /* MENU_HOT */ { B, P(4, 7), P(14, 4), P(15, 0) },
    /* MENU_OFF */ { 0, P(8, 7), P(0, 4), P(8, 7) },
    /* MENU_FRAME */ { 0, P(0, 7), P(7, 4), P(0, 7) },
    /* FRAME */ { 0, P(7, 1), P(8, 0), P(7, 0) },
    /* FRAME_ACTIVE */ { 0, P(15, 1), P(11, 0), P(15, 0) },
    /* TITLE */ { 0, P(7, 1), P(7, 0), P(7, 0) },
    /* TITLE_ACTIVE */ { R, P(0, 7), P(0, 3), P(0, 7) },
    /* TEXT */ { 0, P(7, 1), P(7, 0), P(7, 0) },
    /* TEXT_SEL */ { R, P(1, 7), P(0, 7), P(0, 7) },
    /* TEXT_DIM */ { 0, P(3, 0), P(8, 0), P(8, 0) },
    /* TEXT_MARK */ { U | B, P(15, 4), P(15, 4), P(15, 0) },
    /* DIALOG */ { 0, P(0, 7), P(7, 1), P(0, 7) },
    /* DIALOG_FRAME */ { 0, P(0, 7), P(15, 1), P(0, 7) },
    /* DIALOG_TITLE */ { B, P(0, 7), P(15, 1), P(0, 7) },
    /* LABEL */ { 0, P(0, 7), P(7, 1), P(0, 7) },
    /* LABEL_HOT */ { B, P(4, 7), P(14, 1), P(15, 0) },
    /* BUTTON */ { 0, P(0, 7), P(7, 1), P(0, 7) },
    /* BUTTON_FOCUS */ { R, P(15, 0), P(0, 7), P(15, 0) },
    /* BUTTON_DEFAULT */ { B, P(15, 1), P(15, 0), P(7, 0) },
    /* FIELD */ { U, P(15, 1), P(15, 0), P(7, 0) },
    /* FIELD_FOCUS */ { U | B, P(15, 1), P(15, 0), P(15, 0) },
    /* FIELD_SEL */ { R, P(1, 7), P(0, 7), P(0, 7) },
    /* LIST */ { 0, P(0, 7), P(7, 1), P(0, 7) },
    /* LIST_SEL */ { R, P(15, 0), P(0, 7), P(15, 0) },
    /* LIST_SEL_BLUR */ { B, P(15, 1), P(15, 0), P(7, 0) },
    /* STATUS */ { R, P(0, 7), P(7, 4), P(0, 7) },
    /* STATUS_KEY */ { R | B, P(4, 7), P(14, 4), P(0, 7) },
    /* STATUS_MSG */ { R | B, P(1, 7), P(15, 4), P(0, 7) },
    /* SCROLL */ { 0, P(7, 1), P(8, 0), P(7, 0) },
    /* SCROLL_THUMB */ { 0, P(15, 1), P(7, 0), P(15, 0) },
    /* SHADOW */ { 0, P(8, 0), P(8, 0), P(8, 0) },
    /* HELP */ { 0, P(0, 3), P(7, 0), P(7, 0) },
    /* HELP_LINK */ { U, P(11, 0), P(11, 0), P(15, 0) },
    /* HELP_LINK_SEL */ { R, P(15, 1), P(0, 3), P(0, 7) },
    /* HEADING */ { B, P(14, 1), P(14, 0), P(15, 0) },
    /* ERROR */ { R | B, P(15, 4), P(15, 4), P(15, 0) },
    /* PRESENCE */ { U, P(10, 0), P(10, 0), P(15, 0) },
    /* TEXT_NOTE */ { U, P(0, 3), P(0, 3), P(15, 0) },
    /* TEXT_INS */ { U, P(10, 0), P(10, 0), P(15, 0) },
    /* TEXT_DEL */ { R | U, P(7, 4), P(12, 0), P(8, 0) },
    /* TEXT_HEAD */ { B | U, P(0, 6), P(0, 6), P(15, 0) },
    /* TEXT_TAG */ { R, P(0, 2), P(0, 2), P(0, 7) },
    /* PRESENCE_AT */ { U | B, P(0, 2), P(0, 2), P(15, 0) }
};

/* Colours of italic, underlined and typewriter text. Only grey, white and yellow
 * can be read on the light blue of Konsole, so the others are on black. */
static const u8 text_fg[4][3] = {
    { 0, 0, 0 },
    { P(14, 1), P(7, 0), P(10, 0) },
    { P(11, 0), P(14, 0), P(10, 0) },
    { P(15, 0), P(15, 0), P(7, 0) }
};

typedef struct Theme {
    const char *name;
    u8 palette;             /* column of roles[] */
    u8 shadows;
} Theme;

static const Theme themes[] = {
    { "mono", 3, 1 }, { "blue", 1, 1 }, { "dark", 2, 1 }, { "plain", 3, 0 }
};
static const Theme *theme = themes;

ScrAttr tui_attr(int role)
{
    const u8 *r = roles[role];

    return SCR_ATTR(r[theme->palette], r[0]);
}

ScrAttr tui_text_attr(int flags)
{
    ScrAttr a = tui_attr(TR_TEXT);
    u8 color = SCR_ATTR_COLOR(a), mono = 0, fg = 0;
    const u8 *f = text_fg[theme->palette];

    if (flags == 0)
        return a;
    if (flags & TUI_TA_HEAD)
        return tui_attr(TR_TEXT_HEAD);
    if (flags & TUI_TA_TAG)
        return tui_attr(flags & TUI_TA_SEL ? TR_TEXT_DIM : TR_TEXT_TAG);
    if (flags & TUI_TA_DIM)
        color = SCR_ATTR_COLOR(tui_attr(TR_TEXT_DIM));
    if (flags & TUI_TA_MONO)
        fg = f[2];
    if (flags & TUI_TA_UNDER)
        fg = f[1];
    if (flags & TUI_TA_ITALIC)
        fg = f[0];
    if (fg)
        color = fg;
    if (flags & (TUI_TA_ITALIC | TUI_TA_UNDER))
        mono |= SCR_UNDER;
    if (flags & TUI_TA_BOLD) {
        mono |= SCR_BOLD;
        if (fg || !(flags & TUI_TA_DIM))
            color |= 8;
    }
    if (flags & (TUI_TA_INS | TUI_TA_DEL)) {
        a = tui_attr(flags & TUI_TA_DEL ? TR_TEXT_DEL : TR_TEXT_INS);
        color = SCR_ATTR_COLOR(a);
        mono |= SCR_ATTR_MONO(a);
    }
    if (flags & (TUI_TA_MARK | TUI_TA_NOTE | TUI_TA_LINK)) {
        a = tui_attr(flags & TUI_TA_MARK ? TR_TEXT_MARK :
                     flags & TUI_TA_NOTE ? TR_TEXT_NOTE : TR_HELP_LINK);
        color = SCR_ATTR_COLOR(a);
        mono |= SCR_ATTR_MONO(a);
    }
    if (flags & TUI_TA_SEL) {
        color = SCR_ATTR_COLOR(tui_attr(TR_TEXT_SEL));
        mono |= SCR_REVERSE;
    }
#ifndef GUS_DOS
    if ((flags & TUI_TA_UNDER) && (scr_caps()->seqs & SQ_UNDER))
        color |= SC_UNDER;
#endif
    return SCR_ATTR(color, mono);
}

int tui_theme_set(const char *name)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(themes); i++)
        if (gus_stricmp(name, themes[i].name) == 0) {
            theme = &themes[i];
            tui_damage_all();
            return GE_OK;
        }
    return GE_NOTFOUND;
}

const char *tui_theme_name(void)
{
    return theme->name;
}

int tui_shadows(void)
{
    u32 baud = scr_caps()->baud;

    return theme->shadows && (baud == 0 || baud > 19200);
}

void tui_theme_default(void)
{
    theme = &themes[scr_caps()->colors ? 1 : 0];
}
