/* t_show.h -- for the tests of Show: decks on a test screen. Include after
 * gtest.h. */
#ifndef T_SHOW_H
#define T_SHOW_H

#include "gusshow.h"
#ifndef WT_MODULES
#define WT_MODULES &write_module, &show_module
#endif
#include "t_wr.h"
#include "sh_int.h"

/* A deck with one slide of each layout but the chart. */
static const char st_deck[] =
    "%gus show 1\n%title Pumps\n"
    "@slide-title Pumps for all\n@p The year\n"
    "@slide Sales are up\n@li Revenue grew by \\b{12 per cent}\n"
    "@li:kn The north sold more:\n@li2 pumps\n"
    "@li2 valves, of all sizes and for every purpose there is\n"
    "@ol Costs stayed flat\n"
    "@note Mention the customer.\n"
    "@slide-two For and against\n@li cheap\n@li quick\n@li:pb loud\n"
    "@slide-table Figures\n@th Region\tPumps\tValves\n"
    "@tr North\t120\t3400\n@tr South\t95\t2100\n"
    "@slide-quote What they say\n@quote Best pump ever.\n@p A customer\n"
    "@slide-code Code\n@code int main(void)\n";

static void st_open_mem(void)
{
    wt_open_mem();
    CHECK_EQ(app_module_use(&show_module), GE_OK);
}

/* Opens a file with this text; no spelling marks, which depend on the
 * dictionary. */
static void st_open(const char *path, const char *text)
{
    CHECK_EQ(app_setting_set("spell.marks", "0"), GE_OK);
    wr_spell_reset();
    if (text != NULL)
        wt_write(path, text);
    CHECK_EQ(app_open(path), GE_OK);
    wt_pause();
}

static ShWin *st_win(void)
{
    return (ShWin *)(void *)wt_win();
}

/* All idle work of the active window: wt_drain() leaves out popups, as a
 * presentation is one. */
static void st_rest(void)
{
    TuiWin *w = tui_win_active();

    while (w != NULL && tui_win_class(w)->idle != NULL &&
           tui_win_class(w)->idle(w))
        ;
    tui_update();
}

/* The styles of all paragraphs, "slide li li2 ". */
static const char *st_styles(void)
{
    static char buf[400];
    const TxDoc *tx = wt_win()->d->tx;
    u32 pos;

    buf[0] = 0;
    for (pos = 0; pos < tx_len(tx->text); pos++) {
        pos = tx_para_end(tx->text, pos);
        gus_strlcat(buf, tx_style_name(tx, tx_attr(tx->text, pos) &
                                           TXP_STYLE), sizeof buf);
        gus_strlcat(buf, " ", sizeof buf);
    }
    return buf;
}

/* Puts the cursor before a text. */
static void st_at(const char *text)
{
    const TxStore *t = wt_win()->d->tx->text;
    char buf[40];
    u16 n = (u16)strlen(text);
    u32 pos;

    for (pos = 0; pos + n <= tx_len(t); pos++) {
        (void)tx_read(t, pos, (u8 *)buf, n);
        if (memcmp(buf, text, n) == 0) {
            ed_goto(wt_win()->v, pos);
            return;
        }
    }
    CHECK(0);
}

static void st_main(int argc, char **argv)
{
    wt_main(argc, argv);
    (void)st_deck;
    (void)st_open_mem;
    (void)st_open;
    (void)st_win;
    (void)st_styles;
    (void)st_at;
    (void)st_rest;
}

#endif
