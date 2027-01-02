/* caline.c -- the entry line: what is in the cell, and typing into it.
 *
 * Three modes, as in Lotus and Excel. ENTER: a new entry was begun by typing;
 * the arrow keys finish it and move on, but behind an operator of a formula
 * they point at a cell (POINT). EDIT, with F2: they move in the text. */
#include "guschar.h"
#include "ca_ui.h"
#include "ca_rule.h"
#include "ca_more.h"
#include "gusres.h"

static u16 room(const CaWin *w)
{
    return (u16)GUS_MAX(tui_win_width(w->win) - CA_TEXT_X, 1);
}

void ca_line_fill(CaWin *w)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    FmCell at;
    CaCell c;

    w->text[0] = 0;
    ca_cell_at(w, &at);
    if (s != NULL && ca_st_read(&s->st, at.row, at.col, &c) &&
        !((c.flags & CE_CODE) && ca_secret(w->d->b, &at)))
        ca_edit_text(w->d->b, &at, &c, w->text);
    w->len = w->cur = (u16)strlen(w->text);
    w->off = 0;
}

void ca_line_paint(CaWin *w)
{
    /* A VT100 would get a whole line of blanks underlined. */
    const ScrAttr a = tui_attr(w->mode == CM_READY || !scr_caps()->colors
                               ? TR_TEXT : TR_FIELD);
    char name[12], sel[24];
    u16 n = (u16)fm_col_name(w->col, name), k;
    const u16 most = room(w);
    FmRange r;

    gus_utoa(w->row + 1UL, name + n);
    if (w->sel && !w->whole && w->mode == CM_READY) {   /* or what is selected */
        ca_sel(w, &r);
        if (ca_range_text(w->d->b, &r, 0, 0, sel, sizeof sel) < CA_TEXT_X)
            strcpy(name, sel);
    }
    n = (u16)strlen(name);
    tw_puts(w->win, 0, 0, name, tui_attr(TR_TEXT));
    tw_fill(w->win, n, 0, CA_TEXT_X - n, 1, ' ', tui_attr(TR_TEXT));
    k = (u16)GUS_MIN(w->len - w->off, most);
    tw_putn(w->win, CA_TEXT_X, 0, (const u8 *)w->text + w->off, k, a);
    tw_fill(w->win, CA_TEXT_X + k, 0, most - k, 1, ' ', a);
}

void ca_line_cursor(CaWin *w)
{
    tui_win_cursor(w->win, CA_TEXT_X + w->cur - w->off, 0, 1);
}

/* After a change from character `from` on, or a movement: shows it. */
static void show(CaWin *w, u16 from)
{
    const u16 most = room(w), off = w->off;

    w->fh_due = 1;
    if (w->cur < off)
        w->off = (u16)(w->cur > 8 ? w->cur - 8 : 0);
    else if (w->cur - off >= most)
        w->off = (u16)(w->cur - most + 8);
    if (w->off != off)
        from = w->off;
    if (from < 0xFFFF)
        ca_paint_line(w, from < w->off ? CA_TEXT_X
                                       : CA_TEXT_X + from - w->off);
    ca_line_cursor(w);
}

/* The cells pointed at are shown again, as they were or as they will be. */
static void point_paint(CaWin *w)
{
    FmRange r;

    ca_range_set(&r, w->sheet, GUS_MIN(w->prow, w->parow),
                 GUS_MIN(w->pcol, w->pacol), GUS_MAX(w->prow, w->parow),
                 GUS_MAX(w->pcol, w->pacol));
    ca_paint_cells(w, &r);
    ca_sel(w, &r);
    ca_paint_cells(w, &r);
}

static void mode_is(CaWin *w, int mode)
{
    if (w->mode == mode)
        return;
    if (w->mode == CM_POINT)
        point_paint(w);
    w->mode = (u8)mode;
    w->due |= 1;
}

void ca_line_begin(CaWin *w, int mode, u16 ch)
{
    FmCell at;

    if (!ca_can_edit(w))
        return;
    ca_cell_at(w, &at);
    if (ca_locked(w->d->b, &at)) {      /* before anything is typed in vain */
        (void)ca_changed_rc(w, GE_PERM);
        return;
    }
    if (ch) {
        w->text[0] = (char)ch;
        w->text[1] = 0;
        w->len = w->cur = 1;
        w->off = 0;
    } else {
        ca_line_fill(w);
    }
    w->same = ch == 0;
    w->fh_shut = 0;
    w->fh_on = 0;
    w->line_due = 0;
    if (w->row != w->top)
        ca_show_cell(w, w->row, w->col);
    mode_is(w, mode);
    show(w, 0);
    ca_paint_line(w, 0);
}

static void ready(CaWin *w)
{
    if (w->fhelp != NULL)
        ca_fhelp_close(w);
    mode_is(w, CM_READY);
    w->line_due = 1;
    ca_cursor(w);
}

void ca_line_cancel(CaWin *w)
{
    ready(w);
    ca_show_cell(w, w->row, w->col);
    ca_cursor(w);
}

int ca_line_accept(CaWin *w)
{
    FmError err;
    FmCell at;
    CaEdit e;
    int rc, rc2;

    if (w->same) {
        ca_line_cancel(w);
        return 1;
    }
    if (w->d->b->rules != NULL && !ca_entry_ok(w)) {
        w->cur = w->len;
        mode_is(w, CM_EDIT);
        show(w, 0xFFFF);
        return 0;
    }
    ca_cell_at(w, &at);
    ca_begin(&e, w->d->doc);
    rc = ca_type_in(w, &e, &at, w->text, &err);
    rc2 = ca_end(&e);
    if (rc == GE_FORMAT) {
        w->cur = GUS_MIN(err.pos, w->len);
        if ((err.why == FMP_PAREN && w->text[w->cur] != ')') ||
            err.why == FMP_STRING)
            w->cur = w->len;            /* where the missing one goes */
        mode_is(w, CM_EDIT);
        show(w, 0xFFFF);
        tui_status_msg(tui_str((u16)(STR_CA_FE_SYNTAX + err.why
                                     - FMP_SYNTAX)));
        return 0;
    }
    if (rc2 != GE_OK) {
        if (ca_array_told(rc2))
            return 0;
        app_doc_error(w->d->doc, tui_str(STR_CA_CANNOT_CHANGE), rc2);
        return 0;
    }
    ready(w);
    ca_show_cell(w, w->row, w->col);
    ca_cursor(w);
    return 1;
}

/* ================= changing the text ================= */

static void take_out(CaWin *w, u16 from, u16 to)
{
    memmove(w->text + from, w->text + to, w->len - to + 1U);
    w->len = (u16)(w->len - (to - from));
    w->cur = from;
    w->same = 0;
}

static int put_in(CaWin *w, u16 at, const char *s, u16 n)
{
    if (w->len + n >= FM_SRC_MAX) {
        scr_bell();
        return 0;
    }
    memmove(w->text + at + n, w->text + at, w->len - at + 1U);
    memcpy(w->text + at, s, n);
    w->len = (u16)(w->len + n);
    w->cur = (u16)(at + n);
    w->same = 0;
    return 1;
}

void ca_line_insert(CaWin *w, const char *s, u16 n)
{
    u16 at = w->cur;

    if (put_in(w, at, s, n))
        show(w, at);
    if (w->mode == CM_POINT)
        mode_is(w, CM_ENTER);
}

void ca_line_replace(CaWin *w, u16 from, u16 to, const char *s)
{
    take_out(w, from, to);
    (void)put_in(w, from, s, (u16)strlen(s));
    show(w, from);
}

/* The place `to` of the text, which is not inside a tag like {u+0141}. */
static u16 place(const CaWin *w, u16 to, int right)
{
    u16 end;

    if (memchr(w->text, '{', to) == NULL)
        return to;
    to = ch_tag_in((const u8 *)w->text, w->len, to, &end);
    return right ? end : to;
}

/* A character that GUS does not have: TUI_TAG_*. */
u8 ca_line_tag(CaWin *w)
{
    const u16 n = (u16)strlen(tui_tag), was = w->len;

    if (w->mode == CM_READY) {
        ca_line_begin(w, CM_ENTER, '{');
        if (w->mode == CM_READY)
            return TUI_TAG_TOLD;
        ca_line_insert(w, tui_tag + 1, (u16)(n - 1));
        return TUI_TAG_IN;
    }
    if (was + n >= FM_SRC_MAX)
        return TUI_TAG_FULL;
    ca_line_insert(w, tui_tag, n);
    return TUI_TAG_IN;
}

void ca_line_char(CaWin *w, u16 ch)
{
    char c = (char)ch;

    if (ch >= ' ' && ch < 0x100)
        ca_line_insert(w, &c, 1);
}

/* ================= pointing ================= */

/* 1 if a reference can stand at the cursor. */
static int wants_ref(const CaWin *w)
{
    u16 i = w->cur;

    if (w->text[0] != '=')
        return 0;
    while (i > 0 && w->text[i - 1] == ' ')
        i--;
    return i > 0 && strchr("=+-*/^&<>(,;:", w->text[i - 1]) != NULL;
}

/* Writes the reference in place of the one before. */
static void point_text(CaWin *w)
{
    char buf[24];
    u16 n;

    n = (u16)fm_col_name(GUS_MIN(w->pcol, w->pacol), buf);
    n = (u16)(n + gus_utoa(GUS_MIN(w->prow, w->parow) + 1UL, buf + n));
    if (w->prow != w->parow || w->pcol != w->pacol) {
        buf[n++] = ':';
        n = (u16)(n + fm_col_name(GUS_MAX(w->pcol, w->pacol), buf + n));
        n = (u16)(n + gus_utoa(GUS_MAX(w->prow, w->parow) + 1UL, buf + n));
    }
    if (w->cur > w->pfrom)
        take_out(w, w->pfrom, w->cur);
    (void)put_in(w, w->pfrom, buf, n);
    show(w, w->pfrom);
}

/* An arrow key while a formula is typed. */
static int point(CaWin *w, u16 key)
{
    const int more = (key & SK_SHIFT) != 0;
    const CaSheet *s = ca_sheet(w->d->b, w->sheet);

    if (w->mode != CM_POINT) {
        if (w->mode != CM_ENTER || !wants_ref(w))
            return 0;
        w->pfrom = w->cur;
        w->prow = w->parow = w->row;
        w->pcol = w->pacol = w->col;
        mode_is(w, CM_POINT);
    }
    point_paint(w);
    switch (key & ~SK_SHIFT) {
    case SK_UP:
        w->prow = ca_row_step(s, w->prow, -1);
        break;
    case SK_DOWN:
        w->prow = ca_row_step(s, w->prow, 1);
        break;
    case SK_LEFT:
        w->pcol = (u16)(w->pcol ? w->pcol - 1 : 0);
        break;
    case SK_RIGHT:
        w->pcol = (u16)GUS_MIN(w->pcol + 1, FM_COLS - 1);
        break;
    case SK_PGUP:
        w->prow = (u16)(w->prow > w->rows ? w->prow - w->rows : 0);
        break;
    case SK_PGDN:
        w->prow = (u16)GUS_MIN(w->prow + w->rows, FM_ROWS - 1);
        break;
    }
    if (!more) {
        w->parow = w->prow;
        w->pacol = w->pcol;
    }
    ca_show_cell(w, w->prow, w->pcol);
    point_paint(w);
    point_text(w);
    return 1;
}

/* ================= $ ================= */

/* The next of A1, $A$1, A$1, $A1 for the reference at the cursor. */
void ca_line_abs(CaWin *w)
{
    char buf[16];
    u16 a = w->cur, z = w->cur, i, letters, digits;
    int col, row;

#define PART(c) ((c) == '$' || gus_isalpha(c) || gus_isdigit(c))
    while (a > 0 && PART(w->text[a - 1]))
        a--;
    while (z < w->len && PART(w->text[z]))
        z++;
#undef PART
    i = a;
    col = w->text[i] == '$';
    i = (u16)(i + col);
    for (letters = i; i < z && gus_isalpha(w->text[i]); i++)
        ;
    letters = (u16)(i - letters);
    row = i < z && w->text[i] == '$';
    digits = (u16)(i + row);
    if (letters == 0 || letters > 2 || digits >= z || z - digits > 5 ||
        w->text[0] != '=') {
        tui_status_msg(tui_str(STR_CA_NO_REF));
        return;
    }
    for (i = digits; i < z; i++)
        if (!gus_isdigit(w->text[i]))
            return;
    /* A1 -> $A$1 -> A$1 -> $A1 -> A1 */
    i = 0;
    if ((!col && !row) || (!col && row))
        buf[i++] = '$';
    memcpy(buf + i, w->text + a + col, letters);
    i = (u16)(i + letters);
    if ((!col && !row) || (col && row))
        buf[i++] = '$';
    memcpy(buf + i, w->text + digits, (u16)(z - digits));
    i = (u16)(i + z - digits);
    take_out(w, a, z);
    (void)put_in(w, a, buf, i);
    if (w->mode == CM_POINT)
        mode_is(w, CM_ENTER);
    show(w, a);
}

/* ================= keys ================= */

int ca_line_key(CaWin *w, u16 key)
{
    static const u16 ends[][3] = {      /* key, rows, columns to go */
        { SK_ENTER, 1, 0 }, { SK_KP_ENTER, 1, 0 },
        { SK_ENTER | SK_SHIFT, 0xFFFF, 0 }, { SK_TAB, 0, 1 },
        { SK_TAB | SK_SHIFT, 0, 0xFFFF }, { SK_UP, 0xFFFF, 0 },
        { SK_DOWN, 1, 0 }, { SK_LEFT, 0, 0xFFFF }, { SK_RIGHT, 0, 1 }
    };
    const u16 base = (u16)(key & ~SK_SHIFT);
    u16 i, row, col;

    if (w->fhelp != NULL && ca_fhelp_key(w, key))
        return 1;
    if (key == SK_ESC) {
        ca_line_cancel(w);
        return 1;
    }
    if (w->mode == CM_EDIT) {
        i = w->cur;
        switch (key) {
        case SK_LEFT:
            i = (u16)(i ? i - 1 : 0);
            break;
        case SK_RIGHT:
            i = (u16)GUS_MIN(i + 1, w->len);
            break;
        case SK_HOME:
            i = 0;
            break;
        case SK_END:
            i = w->len;
            break;
        case SK_LEFT | SK_CTRL:
        case SK_LEFT | SK_ALT:
            i = (u16)(i > 10 ? i - 10 : 0);
            break;
        case SK_RIGHT | SK_CTRL:
        case SK_RIGHT | SK_ALT:
            i = (u16)GUS_MIN(i + 10, w->len);
            break;
        default:
            i = 0xFFFF;
        }
        if (i != 0xFFFF) {
            w->cur = place(w, i, i > w->cur);
            show(w, 0xFFFF);
            return 1;
        }
    } else if (((base >= SK_UP && base <= SK_RIGHT) || base == SK_PGUP ||
                base == SK_PGDN) && point(w, key)) {
        return 1;
    }
    if (key == SK_BKSP || key == SK_DEL) {
        i = (u16)(w->cur - (key == SK_BKSP));
        if (i < w->len) {               /* also when it is below 0 */
            row = place(w, (u16)(i + 1), 1);
            i = place(w, i, 0);
            take_out(w, i, row);
            show(w, i);
        }
        if (w->mode == CM_POINT)
            mode_is(w, CM_ENTER);
        return 1;
    }
    for (i = 0; i < GUS_COUNT(ends); i++)
        if (key == ends[i][0]) {
            if (!ca_line_accept(w))
                return 1;
            row = ca_row_step(ca_sheet(w->d->b, w->sheet), w->row,
                              (i16)(ends[i][1] == 0xFFFF ? -1
                                                         : (int)ends[i][1]));
            col = (u16)(w->col + ends[i][2]);
            ca_goto(w, row, col == 0xFFFF ? 0 : col, 0);
            return 1;
        }
    return 0;
}
