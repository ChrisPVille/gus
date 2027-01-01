/* shtheme.c -- themes (SH-8): how a deck looks on the screen, and which
 * style sheet it prints with. */
#include "sh_int.h"
#include "gusres.h"

#define P SC_PAIR

/* The first is that of decks that name none. */
static const ShTheme themes[] = {
    { "classic", 1, 1, 0, 0, P(15, 1), P(14, 1), P(15, 1), P(7, 1) },
    { "plain", 0, 0, 0, 0, P(7, 0), P(15, 0), P(7, 0), P(8, 0) },
    { "board", 1, 0, 1, 0, P(14, 0), P(10, 0), P(15, 0), P(7, 0) },
    { "paper", 0, 1, 0, 1, P(0, 7), P(4, 7), P(1, 7), P(8, 7) }
};

const ShTheme *sh_theme_no(u16 i)
{
    return i < GUS_COUNT(themes) ? &themes[i] : NULL;
}

const ShTheme *sh_theme(const TxDoc *tx)
{
    const char *name = tx_prop_get(tx, "theme");
    u16 i;

    for (i = 0; name != NULL && i < GUS_COUNT(themes); i++)
        if (gus_stricmp(name, themes[i].name) == 0)
            return &themes[i];
    return themes;
}

/* What a style sheet named by the deck changes from. */
const char *sh_theme_sheet(const TxDoc *tx)
{
    return tui_str(sh_theme(tx)->serif ? STR_SH_SHEET_SERIF : STR_SH_SHEET);
}

ScrAttr sh_attr(const ShTheme *t, u8 look)
{
    u8 color = look & SHL_TITLE ? t->title : look & SHL_MARK ? t->mark
               : look & SHL_DIM ? t->dim : t->text;
    u8 mono = 0;

    if (look & SHL_BOLD) {
        color = (color >> 4) == 7 ? t->mark : (u8)(color | 8);
        mono |= SCR_BOLD;
    }
    if (look & (SHL_ITALIC | SHL_UNDER))
        mono |= SCR_UNDER;
    if ((look & SHL_SOLID) && scr_caps()->tier < 2) {
        /* No terminal has a full block: a blank with the colours changed. */
        color = (u8)(((color & 7) << 4) | (color >> 4));
        mono = SCR_REVERSE;
    }
    return SCR_ATTR(color, mono);
}
