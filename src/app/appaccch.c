/* appaccch.c -- the character table (TK-14): ASCII, and the characters from 128
 * on. What the screen cannot show has its stand-in, as everywhere. */
#include "gus.h"
#include "guscore.h"
#include "gusapp.h"
#include "appacc.h"
#include "guschar.h"
#include "gusres.h"

#define COLS 16
#define ROWS(block) ((block) ? 8 : 6)   /* 32 to 127, 128 to 255 */

typedef struct Chars {
    TuiGrid *grid;
    u8 block;                   /* 0 or 1 */
} Chars;

static u8 code_at(const Chars *c, u16 row, u16 col)
{
    return (u8)((c->block ? 128 : 32) + row * COLS + col);
}

/* 1 unless the code has no character. */
static int is_one(u8 ch)
{
    return ch < 127 || (ch >= 128 && ch_has(CH_UTF8, ch) != 0);
}

static void cell(void *ctx, u16 row, u16 col, char *buf, u16 size)
{
    const Chars *c = (const Chars *)ctx;
    u8 ch;

    if (row == TUI_GRID_HEAD) {
        gus_fmt(buf, size, "%X", col);
        return;
    }
    ch = code_at(c, row, col);
    buf[0] = (char)(is_one(ch) ? ch : 0);
    buf[1] = 0;
}

static u8 width(void *ctx, u16 col)
{
    (void)ctx;
    (void)col;
    return 2;
}

static const TuiGridHost host = { cell, width, NULL };

/* Says what the character is, which the screen may not have. */
static void name_it(TuiDlg *d, const Chars *c)
{
    const u8 ch = code_at(c, c->grid->row, c->grid->col);
    char name[40], buf[80];
    name[0] = buf[0] = 0;
    if (ch >= 128)
        tui_char_name(ch, name, sizeof name);
    if (!is_one(ch))
        ;
    else if (name[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_AH_NAMED), ch, ch, ch, name);
    else
        gus_fmt(buf, sizeof buf, tui_str(STR_AH_CODE), ch, ch, ch);
    tui_dlg_set_text(d, ID_AH_NAME, buf);
    tui_say(name);
}

/* Names the keys for the other page, and for Compose. */
static void say_keys(TuiDlg *d, const Chars *c)
{
    char buf[80], key[16];

    tui_key_label(CMD_ACC_COMPOSE, KC_GLOBAL, key, sizeof key);
    gus_fmt(buf, sizeof buf, tui_str(STR_AH_PAGE), !scr_caps()->pc_keys
            ? c->block ? "Esc L" : "Esc A"
            : c->block ? "Ctrl+PgUp" : "Ctrl+PgDn", key);
    tui_dlg_set_text(d, ID_AH_PAGE, buf);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Chars *c = (Chars *)ctx;

    if (msg == TUI_DM_INIT) {
        tui_dlg_focus(d, ID_AH_GRID);
        say_keys(d, c);
        name_it(d, c);
    } else if (msg == TUI_DM_CHANGE && id == ID_AH_TABS) {
        c->block = (u8)tui_dlg_get_sel(d, ID_AH_TABS);
        tui_grid_count(c->grid, ROWS(c->block), COLS);
        say_keys(d, c);
        name_it(d, c);
    } else if (msg == TUI_DM_CHANGE) {
        name_it(d, c);
    } else if (msg == TUI_DM_ACTIVATE) {
        tui_dlg_end(d, IDOK);
        return 1;
    }
    return 0;
}

void app_acc_chars(void)
{
    static u8 block, row, col;  /* where the user was the last time */
    char buf[2];
    Chars c;
    TuiDlg *d = tui_dlg_create(DLG_ACC_CHARS, proc, &c);
    int id;

    c.block = block;
    c.grid = d != NULL ? tui_dlg_grid(d, ID_AH_GRID, &host, &c, ROWS(block), COLS)
        : NULL;
    if (c.grid == NULL) {
        tui_dlg_free(d);
        tui_error(tui_cmd_title(CMD_ACC_CHARACTERS), GE_NOMEM);
        return;
    }
    tui_dlg_set_sel(d, ID_AH_TABS, block);
    tui_grid_go(c.grid, row, col);
    id = tui_dlg_run(d);
    block = c.block;
    row = (u8)c.grid->row;
    col = (u8)c.grid->col;
    buf[0] = (char)code_at(&c, row, col);
    buf[1] = 0;
    tui_dlg_free(d);
    if (id == IDOK && is_one((u8)buf[0]))
        tui_type(buf);
}
