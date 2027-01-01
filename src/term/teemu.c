/* teemu.c -- a VT102 with colours. See teemu.h. */
#include "teemu.h"
#include "guscore.h"
#include "gusmem.h"
#include "scr_int.h"
#include <string.h>

#define ESC 27
#define NORMAL 0x07

/* States of the parser. */
enum { ST_TEXT, ST_ESC, ST_CSI, ST_SET0, ST_SET1, ST_HASH, ST_STRING,
       ST_STRING_ESC, ST_ONE };

/* ================= the cells ================= */

static ScrCell *cell(const TeEmu *e, int x, int y)
{
    return e->cells + ((u16)e->map[y] * e->cols + (u16)x);
}

const ScrCell *te_emu_row(const TeEmu *e, int y)
{
    return cell(e, 0, y);
}

static void touch(TeEmu *e, int y, int x0, int x1)
{
    if (x0 < e->lo[y])
        e->lo[y] = (u8)x0;
    if (x1 > e->hi[y])
        e->hi[y] = (u8)x1;
}

void te_emu_clean(TeEmu *e)
{
    memset(e->lo, 0xFF, sizeof e->lo);
    memset(e->hi, 0, sizeof e->hi);
    e->up = 0;
    e->rang = 0;
}

/* Blanks cells; the background colour stays, as on colour terminals. */
static void erase(TeEmu *e, int y, int x0, int x1)
{
    ScrCell *c = cell(e, x0, y);
    const u8 color = (u8)((e->color & 0x70) | (NORMAL & 0x0F));
    int n = x1 - x0;

    if (n <= 0)
        return;
    touch(e, y, x0, x1);
    for (; n > 0; n--, c++) {
        c->ch = ' ';
        c->mono = 0;
        c->color = color;
    }
}

/* Rows top..bot go up by one; the numbers of what changed go with them. */
static void up_one(TeEmu *e, int top, int bot)
{
    const u8 row = e->map[top];
    const u16 n = (u16)(bot - top);
    int y;

    if (top == 0 && e->off != NULL)
        e->off(e->ctx, cell(e, 0, 0), e->cols);
    if (e->up == 0) {
        e->up_top = (u8)top;
        e->up_bot = (u8)bot;
    }
    memmove(e->map + top, e->map + top + 1, n);
    e->map[bot] = row;
    if (e->up_top == top && e->up_bot == bot) {
        e->up++;
        memmove(e->lo + top, e->lo + top + 1, n);
        memmove(e->hi + top, e->hi + top + 1, n);
        e->lo[bot] = 0xFF;
        e->hi[bot] = 0;
    } else {
        for (y = top; y <= bot; y++)
            touch(e, y, 0, e->cols);
    }
    erase(e, bot, 0, e->cols);
}

static void down_one(TeEmu *e, int top, int bot)
{
    const u8 row = e->map[bot];
    int y;

    memmove(e->map + top + 1, e->map + top, (u16)(bot - top));
    e->map[top] = row;
    for (y = top; y <= bot; y++)
        touch(e, y, 0, e->cols);
    erase(e, top, 0, e->cols);
}

/* n > 0: up. */
static void scroll(TeEmu *e, int top, int bot, int n)
{
    int k = n < 0 ? -n : n;

    for (k = GUS_MIN(k, bot - top + 1); k > 0; k--)
        if (n > 0)
            up_one(e, top, bot);
        else
            down_one(e, top, bot);
}

/* Moves the rest of the cursor's row right by n cells (n < 0: left). */
static void shift(TeEmu *e, int n)
{
    const int rest = e->cols - e->cx;
    ScrCell *c = cell(e, e->cx, e->cy);
    int k = n < 0 ? -n : n;

    k = GUS_MIN(k, rest);
    touch(e, e->cy, e->cx, e->cols);
    if (n > 0) {
        memmove(c + k, c, (u16)(rest - k) * sizeof *c);
        erase(e, e->cy, e->cx, e->cx + k);
    } else {
        memmove(c, c + k, (u16)(rest - k) * sizeof *c);
        erase(e, e->cy, e->cols - k, e->cols);
    }
}

/* ================= the cursor ================= */

static void line_feed(TeEmu *e)
{
    if (e->cy == e->bot)
        up_one(e, e->top, e->bot);
    else if (e->cy < e->rows - 1)
        e->cy++;
}

static void reverse_feed(TeEmu *e)
{
    if (e->cy == e->top)
        down_one(e, e->top, e->bot);
    else if (e->cy > 0)
        e->cy--;
}

/* To a place counted from 1; 0 counts as 1. */
static void go(TeEmu *e, int row, int col)
{
    const int base = e->origin ? e->top : 0;
    const int last = e->origin ? e->bot : e->rows - 1;

    row = base + GUS_MAX(row, 1) - 1;
    e->cy = (u8)GUS_MIN(row, last);
    e->cx = (u8)(GUS_MIN(GUS_MAX(col, 1), e->cols) - 1);
    e->wrap_next = 0;
}

static void tab(TeEmu *e, int n)
{
    int x = e->cx;

    for (; n > 0; n--)
        do
            x++;
        while (x < e->cols - 1 && !(e->tabs[x >> 3] & (1 << (x & 7))));
    for (; n < 0; n++)
        do
            x--;
        while (x > 0 && !(e->tabs[x >> 3] & (1 << (x & 7))));
    e->cx = (u8)GUS_MAX(GUS_MIN(x, e->cols - 1), 0);
}

static void save_cursor(TeEmu *e)
{
    e->save.cx = e->cx;
    e->save.cy = e->cy;
    e->save.mono = e->mono;
    e->save.color = e->color;
    e->save.g[0] = e->g[0];
    e->save.g[1] = e->g[1];
    e->save.shifted = e->shifted;
    e->save.origin = e->origin;
    e->save.wrap_next = e->wrap_next;
}

static void restore_cursor(TeEmu *e)
{
    e->cx = (u8)GUS_MIN(e->save.cx, e->cols - 1);
    e->cy = (u8)GUS_MIN(e->save.cy, e->rows - 1);
    e->mono = e->save.mono;
    e->color = e->save.color;
    e->g[0] = e->save.g[0];
    e->g[1] = e->save.g[1];
    e->shifted = e->save.shifted;
    e->origin = e->save.origin;
    e->wrap_next = e->save.wrap_next;
}

/* ================= starting ================= */

void te_emu_reset(TeEmu *e)
{
    int y, x;

    e->cx = e->cy = e->wrap_next = 0;
    e->top = 0;
    e->bot = (u8)(e->rows - 1);
    e->mono = 0;
    e->color = NORMAL;
    e->g[0] = e->g[1] = e->shifted = 0;
    e->insert = e->origin = e->newline = 0;
    e->autowrap = e->cursor_on = 1;
    e->app_keys = e->inverse = 0;
    e->state = ST_TEXT;
    e->last = e->printing = 0;
    memset(e->tabs, 0, sizeof e->tabs);
    for (x = 8; x < TE_COLS; x += 8)
        e->tabs[x >> 3] |= 1;
    save_cursor(e);
    for (y = 0; y < e->rows; y++)
        erase(e, y, 0, e->cols);
}

int te_emu_init(TeEmu *e, int cols, int rows)
{
    int y;

    memset(e, 0, sizeof *e);
    if (cols < 2 || cols > TE_COLS || rows < 2 || rows > TE_ROWS)
        return GE_RANGE;
    e->cells = (ScrCell *)mem_palloc((u16)((u16)(cols * rows) *
                                           sizeof(ScrCell)));
    if (e->cells == NULL)
        return GE_NOMEM;
    e->cols = (u8)cols;
    e->rows = (u8)rows;
    for (y = 0; y < rows; y++)
        e->map[y] = (u8)y;
    te_emu_clean(e);
    te_emu_reset(e);
    return GE_OK;
}

void te_emu_free(TeEmu *e)
{
    mem_pfree(e->cells);
    e->cells = NULL;
}

int te_emu_size(TeEmu *e, int cols, int rows)
{
    ScrCell *old = e->cells, *fresh;
    u8 map[TE_ROWS];
    const u8 ocols = e->cols, orows = e->rows;
    int y, from;

    if (cols == e->cols && rows == e->rows)
        return GE_OK;
    if (cols < 2 || cols > TE_COLS || rows < 2 || rows > TE_ROWS)
        return GE_RANGE;
    fresh = (ScrCell *)mem_palloc((u16)((u16)(cols * rows) *
                                        sizeof(ScrCell)));
    if (fresh == NULL)
        return GE_NOMEM;
    memcpy(map, e->map, sizeof map);
    /* The row of the cursor stays on the screen. */
    from = GUS_MAX(e->cy - (rows - 1), 0);
    e->cells = fresh;
    e->cols = (u8)cols;
    e->rows = (u8)rows;
    te_emu_clean(e);
    for (y = 0; y < rows; y++) {
        e->map[y] = (u8)y;
        erase(e, y, 0, cols);
        if (y + from < orows)
            memcpy(cell(e, 0, y), old + (u16)map[y + from] * ocols,
                   (u16)GUS_MIN(cols, (int)ocols) * sizeof(ScrCell));
    }
    mem_pfree(old);
    e->cy = (u8)(e->cy - from);
    e->cx = (u8)GUS_MIN(e->cx, cols - 1);
    e->top = 0;
    e->bot = (u8)(rows - 1);
    e->wrap_next = 0;
    return GE_OK;
}

/* ================= characters ================= */

static void show(TeEmu *e, u8 ch)
{
    ScrCell *c;

    if (e->wrap_next) {
        e->cx = 0;
        line_feed(e);
        e->wrap_next = 0;
    }
    if (e->insert)
        shift(e, 1);
    c = cell(e, e->cx, e->cy);
    c->ch = ch;
    c->mono = e->mono;
    c->color = e->color;
    touch(e, e->cy, e->cx, e->cx + 1);
    e->last = ch;
    if (e->cx < e->cols - 1)
        e->cx++;
    else
        e->wrap_next = e->autowrap;
}

/* The characters from s on that go into the row of the cursor as they are.
 * Returns how many. This is where the time goes when much text comes. */
static u16 show_run(TeEmu *e, const u8 *s, u16 n)
{
    const u8 mono = e->mono, color = e->color;
    ScrCell *c;
    u16 room, k;

    if (e->wrap_next || e->insert || e->g[e->shifted])
        return 0;
    room = (u16)(e->cols - 1 - e->cx);  /* the last one is for show() */
    n = GUS_MIN(n, room);
    c = cell(e, e->cx, e->cy);
    for (k = 0; k < n && s[k] >= ' ' && s[k] != 127; k++, c++) {
        c->ch = s[k];
        c->mono = mono;
        c->color = color;
    }
    if (k > 0) {
        touch(e, e->cy, e->cx, e->cx + (int)k);
        e->cx = (u8)(e->cx + k);
        e->last = s[k - 1];
    }
    return k;
}

static void control(TeEmu *e, u8 c)
{
    switch (c) {
    case 7:
        e->rang = 1;
        break;
    case 8:
        if (e->cx > 0)
            e->cx--;
        e->wrap_next = 0;
        break;
    case 9:
        tab(e, 1);
        break;
    case 10:
    case 11:
    case 12:
        line_feed(e);
        if (e->newline)
            e->cx = 0;
        e->wrap_next = 0;
        break;
    case 13:
        e->cx = 0;
        e->wrap_next = 0;
        break;
    case 14:
        e->shifted = 1;
        break;
    case 15:
        e->shifted = 0;
        break;
    case 24:
    case 26:
        e->state = ST_TEXT;             /* gives up a sequence */
        break;
    }
}

/* ================= sequences ================= */

static void answer(TeEmu *e, const char *s)
{
    if (e->reply != NULL)
        e->reply(e->ctx, (const u8 *)s, (u16)strlen(s));
}

static void escape(TeEmu *e, u8 c)
{
    int x, y;

    e->state = ST_TEXT;
    switch (c) {
    case '[':
        e->state = ST_CSI;
        e->nparam = e->priv = e->mid = 0;
        memset(e->param, 0, sizeof e->param);
        break;
    case '(':
        e->state = ST_SET0;
        break;
    case ')':
        e->state = ST_SET1;
        break;
    case '#':
        e->state = ST_HASH;
        break;
    case ']':
    case 'P':
    case '^':
    case '_':
    case 'X':
        e->state = ST_STRING;
        break;
    case ' ':
    case '*':
    case '+':
    case '%':
        e->state = ST_ONE;              /* one more character, no meaning */
        break;
    case '7':
        save_cursor(e);
        break;
    case '8':
        restore_cursor(e);
        break;
    case 'D':
        line_feed(e);
        e->wrap_next = 0;
        break;
    case 'E':
        e->cx = 0;
        line_feed(e);
        e->wrap_next = 0;
        break;
    case 'H':
        e->tabs[e->cx >> 3] |= (u8)(1 << (e->cx & 7));
        break;
    case 'M':
        reverse_feed(e);
        e->wrap_next = 0;
        break;
    case 'Z':
        answer(e, "\033[?6c");
        break;
    case 'c':
        te_emu_reset(e);
        break;
    case 1:                             /* ESC # 8: the test picture */
        for (y = 0; y < e->rows; y++) {
            erase(e, y, 0, e->cols);
            for (x = 0; x < e->cols; x++)
                cell(e, x, y)->ch = 'E';
        }
        e->top = 0;
        e->bot = (u8)(e->rows - 1);
        go(e, 1, 1);
        break;
    }
}

/* ANSI colour number to that of the PC. */
static u8 pc_color(int n)
{
    return (u8)((n & 2) | ((n & 1) << 2) | ((n & 4) >> 2));
}

static void rendition(TeEmu *e)
{
    int i, p;

    for (i = 0; i <= e->nparam; i++) {
        p = (int)e->param[i];
        switch (p) {
        case 0:
            e->mono = 0;
            e->color = NORMAL;
            break;
        case 1:
            e->mono |= SCR_BOLD;
            break;
        case 4:
            e->mono |= SCR_UNDER;
            break;
        case 5:
            e->mono |= SCR_BLINK;
            break;
        case 7:
            e->mono |= SCR_REVERSE;
            break;
        case 21:
        case 22:
            e->mono &= (u8)~SCR_BOLD;
            break;
        case 24:
            e->mono &= (u8)~SCR_UNDER;
            break;
        case 25:
            e->mono &= (u8)~SCR_BLINK;
            break;
        case 27:
            e->mono &= (u8)~SCR_REVERSE;
            break;
        case 38:
        case 48:
            /* 256 colours: these it does not have. */
            i += i < (int)e->nparam && e->param[i + 1] == 5 ? 2 : 4;
            break;
        default:
            if (p >= 30 && p <= 39)
                e->color = (u8)((e->color & 0x70) |
                                (p == 39 ? 7 : pc_color(p - 30)));
            else if (p >= 40 && p <= 49)
                e->color = (u8)((e->color & 0x0F) |
                                (p == 49 ? 0 : pc_color(p - 40) << 4));
            else if (p >= 90 && p <= 97)
                e->color = (u8)((e->color & 0x70) | 8 | pc_color(p - 90));
            else if (p >= 100 && p <= 107)
                e->color = (u8)((e->color & 0x0F) | pc_color(p - 100) << 4);
        }
    }
}

static void set_modes(TeEmu *e, u8 on)
{
    int i, y;

    for (i = 0; i <= e->nparam; i++) {
        if (!e->priv) {
            if (e->param[i] == 4)
                e->insert = on;
            else if (e->param[i] == 20)
                e->newline = on;
            continue;
        }
        switch (e->param[i]) {
        case 1:
            e->app_keys = on;
            break;
        case 3:                 /* 80 or 132 columns: only what goes with it */
            e->top = 0;
            e->bot = (u8)(e->rows - 1);
            for (y = 0; y < e->rows; y++)
                erase(e, y, 0, e->cols);
            go(e, 1, 1);
            break;
        case 5:
            if (e->inverse != on)
                for (y = 0; y < e->rows; y++)
                    touch(e, y, 0, e->cols);
            e->inverse = on;
            break;
        case 6:
            e->origin = on;
            go(e, 1, 1);
            break;
        case 7:
            e->autowrap = on;
            if (!on)
                e->wrap_next = 0;
            break;
        case 25:
            e->cursor_on = on;
            break;
        }
    }
}

/* ED and EL: 0 to the end, 1 from the start, 2 all. */
static void erase_part(TeEmu *e, u16 how, int line_only)
{
    int y;

    if (how > 2)
        return;
    if (!line_only)
        for (y = 0; y < e->rows; y++)
            if (how == 2 || (how == 0 && y > e->cy) ||
                (how == 1 && y < e->cy))
                erase(e, y, 0, e->cols);
    erase(e, e->cy, how == 0 ? e->cx : 0, how == 1 ? e->cx + 1 : e->cols);
}

static void report(TeEmu *e)
{
    char s[16];

    if (e->param[0] == 5) {
        answer(e, "\033[0n");
    } else if (e->param[0] == 6) {
        gus_fmt(s, sizeof s, "\033[%d;%dR",
                e->cy - (e->origin ? e->top : 0) + 1, e->cx + 1);
        answer(e, s);
    }
}

static void csi(TeEmu *e, u8 final)
{
    const int n = GUS_MAX((int)e->param[0], 1);
    int i, k;

    e->state = ST_TEXT;
    if (e->mid != 0 || (e->priv && final != 'h' && final != 'l'))
        return;
    switch (final) {
    case 'm':
        rendition(e);
        return;
    case 'h':
    case 'l':
        set_modes(e, (u8)(final == 'h'));
        return;
    case 'H':
    case 'f':
        go(e, (int)e->param[0], (int)e->param[1]);
        return;
    case 'A':
    case 'F':
        i = e->cy >= e->top ? e->top : 0;
        e->cy = (u8)GUS_MAX(e->cy - n, i);
        if (final == 'F')
            e->cx = 0;
        break;
    case 'B':
    case 'e':
    case 'E':
        i = e->cy <= e->bot ? e->bot : e->rows - 1;
        e->cy = (u8)GUS_MIN(e->cy + n, i);
        if (final == 'E')
            e->cx = 0;
        break;
    case 'C':
    case 'a':
        e->cx = (u8)GUS_MIN(e->cx + n, e->cols - 1);
        break;
    case 'D':
        e->cx = (u8)GUS_MAX(e->cx - n, 0);
        break;
    case 'G':
    case '`':
        e->cx = (u8)(GUS_MIN(n, e->cols) - 1);
        break;
    case 'd':
        i = e->cx + 1;
        go(e, n, i);
        break;
    case 'I':
        tab(e, GUS_MIN(n, TE_COLS));
        break;
    case 'Z':
        tab(e, -GUS_MIN(n, TE_COLS));
        break;
    case 'J':
    case 'K':
        erase_part(e, e->param[0], final == 'K');
        break;
    case '@':
        shift(e, n);
        break;
    case 'P':
        shift(e, -n);
        break;
    case 'X':
        erase(e, e->cy, e->cx, GUS_MIN(e->cx + n, e->cols));
        break;
    case 'L':
    case 'M':
        if (e->cy >= e->top && e->cy <= e->bot) {
            /* Lines that are deleted at the top have not been read past. */
            void (*off)(void *, const ScrCell *, u16) = e->off;

            e->off = NULL;
            scroll(e, e->cy, e->bot, final == 'M' ? n : -n);
            e->off = off;
            e->cx = 0;
        }
        break;
    case 'S':
    case 'T':
        scroll(e, e->top, e->bot, final == 'S' ? n : -n);
        break;
    case 'b':
        for (k = GUS_MIN(n, 1000); k > 0 && e->last != 0; k--)
            show(e, e->last);
        return;
    case 'g':
        if (e->param[0] == 0)
            e->tabs[e->cx >> 3] &= (u8)~(1 << (e->cx & 7));
        else if (e->param[0] == 3)
            memset(e->tabs, 0, sizeof e->tabs);
        return;
    case 'r':
        i = GUS_MIN(n, e->rows);
        k = e->param[1] ? GUS_MIN((int)e->param[1], e->rows) : e->rows;
        if (i >= k)
            return;
        e->top = (u8)(i - 1);
        e->bot = (u8)(k - 1);
        go(e, 1, 1);
        return;
    case 's':
        save_cursor(e);
        return;
    case 'u':
        restore_cursor(e);
        return;
    case 'c':
        if (e->param[0] == 0)
            answer(e, "\033[?6c");      /* "I am a VT102" */
        return;
    case 'n':
        report(e);
        return;
    case 'i':
        if (e->param[0] == 5 && e->print != NULL) {
            e->printing = 1;
            e->pmatch = 0;
        }
        return;
    default:
        return;
    }
    e->wrap_next = 0;
}

static void csi_byte(TeEmu *e, u8 c)
{
    u16 *p = &e->param[e->nparam];

    if (c >= '0' && c <= '9') {
        if (*p < 1000)
            *p = (u16)(*p * 10 + (c - '0'));
    } else if (c == ';' || c == ':') {
        if (e->nparam < TE_PARAMS - 1)
            e->nparam++;
    } else if (c == '?' && e->nparam == 0) {
        e->priv = 1;
    } else if (c >= 64) {
        csi(e, c);
    } else {
        e->mid = c;                     /* '>', '!', ' ' ...: not for a VT102 */
    }
}

/* Hands text to the printer until ESC [ 4 i has come; that may arrive in
 * pieces. Returns how many bytes were taken. */
static u16 print_run(TeEmu *e, const u8 *s, u16 n)
{
    static const u8 end[4] = { ESC, '[', '4', 'i' };
    u16 i, from = 0;

    for (i = 0; i < n; i++) {
        if (s[i] == end[e->pmatch]) {
            if (e->pmatch == 0 && i > from)
                e->print(e->ctx, s + from, (u16)(i - from));
            if (++e->pmatch == 4) {
                e->printing = 0;
                e->print(e->ctx, s, 0);
                return (u16)(i + 1);
            }
            from = (u16)(i + 1);
        } else if (e->pmatch > 0) {
            e->print(e->ctx, end, e->pmatch);
            e->pmatch = 0;
            from = i;
            if (s[i] == ESC)
                i--;                    /* looked at once more */
        }
    }
    if (e->pmatch == 0 && n > from)
        e->print(e->ctx, s + from, (u16)(n - from));
    return n;
}

void te_emu_feed(TeEmu *e, const u8 *s, u16 n)
{
    u16 k;
    u8 c;

    while (n > 0) {
        if (e->printing) {
            k = print_run(e, s, n);
            s += k;
            n = (u16)(n - k);
            continue;
        }
        if (e->state == ST_TEXT && (k = show_run(e, s, n)) > 0) {
            s += k;
            n = (u16)(n - k);
            continue;
        }
        c = *s++;
        n--;
        if (e->state == ST_STRING || e->state == ST_STRING_ESC) {
            if (c == 7 || c == 24 || c == 26 ||
                (c == '\\' && e->state == ST_STRING_ESC))
                e->state = ST_TEXT;
            else
                e->state = (u8)(c == ESC ? ST_STRING_ESC : ST_STRING);
        } else if (c == ESC) {
            e->state = ST_ESC;
        } else if (c < ' ') {
            control(e, c);              /* also in the middle of a sequence */
        } else if (c == 127) {
            ;
        } else {
            switch (e->state) {
            case ST_TEXT:
                if (e->g[e->shifted] && c >= '_' && c < 127)
                    c = scr_dec_to_sg(c);
                show(e, c);
                break;
            case ST_ESC:
                escape(e, c);
                break;
            case ST_CSI:
                csi_byte(e, c);
                break;
            case ST_SET0:
            case ST_SET1:
                e->g[e->state - ST_SET0] = (u8)(c == '0');
                e->state = ST_TEXT;
                break;
            case ST_HASH:
                e->state = ST_TEXT;
                if (c == '8')
                    escape(e, 1);
                break;
            default:
                e->state = ST_TEXT;
            }
        }
    }
}

/* ================= keys ================= */

int te_emu_key(const TeEmu *e, u16 key, u8 bksp, u8 *out)
{
    /* ESC [ number ~ of a VT220, which most programs know, from SK_HOME. */
    static const u8 edit[6] = { 1, 4, 5, 6, 2, 3 };
    static const u8 fkeys[8] = { 15, 17, 18, 19, 20, 21, 23, 24 };
    static const u8 arrows[4] = { 'A', 'B', 'D', 'C' };
    const u16 base = (u16)(key & SK_BASE);
    int n = 0;

    if ((key & SK_ALT) && base < 0x100)
        out[n++] = ESC;
    if (base < 0x100) {
        if (!(key & SK_CTRL))
            out[n++] = (u8)base;
        else if ((base >= '@' && base <= '_') || base == ' ')
            out[n++] = (u8)(base & 31);
        else
            return 0;
        return n;
    }
    switch (base) {
    case SK_ENTER:
    case SK_KP_ENTER:
        out[n++] = 13;
        if (e->newline)
            out[n++] = 10;
        return n;
    case SK_TAB:
        if (key & SK_SHIFT)
            return (int)gus_fmt((char *)out, 8, "\033[Z");
        out[n++] = 9;
        return n;
    case SK_ESC:
        out[n++] = ESC;
        return n;
    case SK_BKSP:
        if (key & SK_ALT)
            out[n++] = ESC;
        out[n++] = bksp;
        return n;
    }
    if (base >= SK_UP && base <= SK_RIGHT)
        return (int)gus_fmt((char *)out, 8, e->app_keys ? "\033O%c" : "\033[%c",
                            arrows[base - SK_UP]);
    if (base >= SK_HOME && base <= SK_DEL)
        return (int)gus_fmt((char *)out, 8, "\033[%d~", edit[base - SK_HOME]);
    if (base >= SK_PF1 && base <= SK_PF4)
        return (int)gus_fmt((char *)out, 8, "\033O%c", 'P' + (base - SK_PF1));
    if (base >= SK_F1 && base < SK_F1 + 4)
        return (int)gus_fmt((char *)out, 8, "\033O%c", 'P' + (base - SK_F1));
    if (base >= SK_F1 + 4 && base <= SK_F12)
        return (int)gus_fmt((char *)out, 8, "\033[%d~",
                            fkeys[base - SK_F1 - 4]);
    return 0;
}
