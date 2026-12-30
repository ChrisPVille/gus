/* appaccch.c -- the character table (TK-14): the characters of the suite, ISO
 * 8859-1, in its two printable blocks. */
#include "gus.h"
#include "guscore.h"
#include "gusapp.h"
#include "appacc.h"
#include "gusres.h"

#define COLS 16
#define ROWS 6                  /* of a block: 32 to 127, 160 to 255 */

typedef struct Chars {
    TuiGrid *grid;
    u8 block;                   /* 0 or 1 */
} Chars;

static u8 code_at(const Chars *c, u16 row, u16 col)
{
    return (u8)((c->block ? 160 : 32) + row * COLS + col);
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
    buf[0] = (char)(ch == 127 ? 0 : ch);
    buf[1] = 0;
}

static u8 width(void *ctx, u16 col)
{
    (void)ctx;
    (void)col;
    return 2;
}

static const TuiGridHost host = { cell, width, NULL };

/* Says what the character is: a terminal without it shows a question mark. */
static void name_it(TuiDlg *d, const Chars *c)
{
    const u8 ch = code_at(c, c->grid->row, c->grid->col);
    char name[40], buf[80];
    const char *s;
    int i, n;

    name[0] = 0;
    if (ch >= 160) {
        s = tui_str((u16)(ch < 192 ? STR_AH_A0 : ch < 224 ? STR_AH_C0
                          : STR_AH_E0));
        for (i = ch % 32; i > 0 && *s; s++)
            i -= *s == '|';
        for (n = 0; s[n] && s[n] != '|' && n < (int)sizeof name - 1; n++)
            name[n] = s[n];
        name[n] = 0;
    }
    if (name[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_AH_NAMED), ch, ch, ch, name);
    else
        gus_fmt(buf, sizeof buf, tui_str(STR_AH_CODE), ch, ch, ch);
    tui_dlg_set_text(d, ID_AH_NAME, buf);
    tui_say(name);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Chars *c = (Chars *)ctx;

    if (msg == TUI_DM_INIT) {
        tui_dlg_focus(d, ID_AH_GRID);
        name_it(d, c);
    } else if (msg == TUI_DM_CHANGE && id == ID_AH_TABS) {
        c->block = (u8)tui_dlg_get_sel(d, ID_AH_TABS);
        tui_grid_count(c->grid, ROWS, COLS);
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
    c.grid = d != NULL ? tui_dlg_grid(d, ID_AH_GRID, &host, &c, ROWS, COLS)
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
    if (id == IDOK && buf[0] != 127)
        tui_type(buf);
}
