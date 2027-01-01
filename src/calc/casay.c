/* casay.c -- linear mode (TK-15): the cell of the cursor as a line "B3: 42,
 * formula =A1*2", the selection, the titles of its row and column, and the
 * rows shown. */
#include "ca_ui.h"
#include "ca_rule.h"
#include "gusres.h"

#define LINE 1200               /* a value, a formula and more */

#define ID_SEL 0x40000000UL     /* lines that are no cell */
#define ID_ENTRY 0x80000000UL

static void cell_name(u16 row, u16 col, char *buf)
{
    const int n = fm_col_name(col, buf);

    gus_utoa(row + 1UL, buf + n);
}

/* What a cell shows if it is wide enough; returns 0 if nothing. */
static int value(CaWin *w, u16 row, u16 col, char *buf, u16 size)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    CaCell c;

    buf[0] = 0;
    if (ca_st_value(&s->st, row, col, &c))
        (void)ca_show(w->d->b, s, col, &c, 0, buf, size, NULL);
    return buf[0] != 0;
}

/* Appends "B3: 42, formula =A1*2" to buf of LINE bytes. */
static void put_cell(CaWin *w, char *buf)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    char *to = buf + strlen(buf), *src;
    FmCell at;
    CaCell c;

    ca_cell_at(w, &at);
    cell_name(at.row, at.col, to);
    gus_strlcat(to, ": ", 20);
    to += strlen(to);
    if (!value(w, at.row, at.col, to, FM_TEXT_MAX + 1))
        gus_strlcpy(to, tui_str(STR_LN_EMPTY), 40);
    if (!ca_st_read(&s->st, at.row, at.col, &c) || !(c.flags & CE_CODE) ||
        ca_secret(w->d->b, &at))
        return;
    src = mem_palloc(FM_SRC_MAX);
    if (src == NULL)
        return;
    ca_edit_text(w->d->b, &at, &c, src);
    to += strlen(to);
    gus_fmt(to, (u16)(LINE - (to - buf)), tui_str(STR_CA_LN_FORMULA), src);
    mem_pfree(src);
}

static void say_sheet(CaWin *w)
{
    tui_sayf(tui_str(STR_CA_LN_SHEET), ca_sheet(w->d->b, w->sheet)->name);
    w->told = (u8)(w->sheet + 1);
}

static void here(CaWin *w, char *buf)
{
    u32 id = (u32)w->sheet << 24 | (u32)w->row << 8 | w->col;
    FmRange r;
    char name[60];

    if (w->mode != CM_READY) {
        tui_line(w->text, w->cur, ID_ENTRY);
        return;
    }
    if (w->told != w->sheet + 1)
        say_sheet(w);
    buf[0] = 0;
    if (w->sel || w->whole) {
        ca_sel(w, &r);
        (void)ca_range_text(w->d->b, &r, 0, 0, name, sizeof name);
        id = ID_SEL | gus_crc32(0, (const u8 *)name, (u16)strlen(name)) >> 2;
        gus_fmt(buf, LINE, tui_str(STR_CA_LN_SEL), name);
    }
    put_cell(w, buf);
    tui_line(buf, -1, id);
}

/* The titles of the row and the column: those that stay in place, else the
 * first ones of the block of cells around the cursor. */
static void where(CaWin *w, char *buf)
{
    const u8 sel = w->sel;
    char name[12];
    FmRange r;

    say_sheet(w);
    if (w->mode != CM_READY)
        ca_fhelp_say(w);
    w->sel = 0;
    ca_block(w, &r);
    w->sel = sel;
    if (w->frow > 0)
        r.r0 = (u16)(w->frow - 1);
    if (w->fcol > 0)
        r.c0 = (u16)(w->fcol - 1);
    if (r.r0 < w->row && value(w, r.r0, w->col, buf, FM_TEXT_MAX + 1)) {
        (void)fm_col_name(w->col, name);
        tui_sayf(tui_str(STR_CA_LN_COL), name, buf);
    }
    if (r.c0 < w->col && value(w, w->row, r.c0, buf, FM_TEXT_MAX + 1)) {
        gus_utoa(w->row + 1UL, name);
        tui_sayf(tui_str(STR_CA_LN_ROW), name, buf);
    }
}

/* The cells that are shown, a line for each row that has some. */
static void all(CaWin *w, char *buf)
{
    u16 i, k, n;

    say_sheet(w);
    for (i = 0; i < w->rows; i++) {
        if (w->rowno[i] >= FM_ROWS)
            continue;
        for (k = n = 0; k < w->ncols; k++) {
            if (n > LINE - 300) {
                tui_say(buf);
                n = 0;
            }
            if (n > 0)
                strcpy(buf + n, "; ");
            else
                buf[0] = 0;
            cell_name(w->rowno[i], w->vcol[k], buf + strlen(buf));
            strcat(buf, ": ");
            if (value(w, w->rowno[i], w->vcol[k], buf + strlen(buf),
                      FM_TEXT_MAX + 1))
                n = (u16)strlen(buf);
        }
        buf[n] = 0;
        tui_say(buf);
    }
    tui_said();
}

void ca_ln(CaWin *w, u16 what)
{
    char *buf;

    if (what == TUI_LN_OPEN || ca_sheet(w->d->b, w->sheet) == NULL)
        return;
    buf = mem_palloc(LINE);
    if (buf == NULL)
        return;
    if (what == TUI_LN_HERE)
        here(w, buf);
    else if (what == TUI_LN_WHERE)
        where(w, buf);
    else
        all(w, buf);
    mem_pfree(buf);
}
