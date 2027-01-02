/* vterm.c -- a VT100/VT102 screen in memory, for tests.
 *
 * Where real terminals differ, it does what is hardest on the sender:
 * erased and scrolled-in cells take the current rendition, so a sender that
 * erases in the wrong one is noticed.
 */
#include "gus.h"
#include "gusscr.h"
#include "gusmem.h"
#include "guschar.h"
#include "scr_int.h"
#include <string.h>

#define ESC 27

/* Parser states. */
#define ST_TEXT 0
#define ST_ESC 1
#define ST_CSI 2
#define ST_G0 3
#define ST_G1 4
#define ST_G2 6
#define ST_SKIP 5       /* rest of a CSI sequence that is not understood */

#define NPARAM 8

/* VTerm.has. This table is on purpose not made from that of scr_tty.c, which
 * the tests check with it. */
#define VT_REGION 0x01  /* DECSTBM, IND and RI */
#define VT_LINES 0x02   /* IL, DL, DCH; IRM; numbers only with VT_COUNT */
#define VT_COUNT 0x04   /* more than one with a single IL, DL, DCH; ICH */
#define VT_ERASE 0x08   /* ECH */
#define VT_REPEAT 0x10  /* REP */
#define VT_OFF 0x20     /* SGR 22, 24, 25, 27 */
#define VT_COLOR 0x40   /* SGR 30..47 */
#define VT_CURSOR 0x80  /* DECTCEM */

static const struct {
    const char *name;
    u8 has;
} kinds[] = {
    { "vt100", VT_REGION },
    { "vt102", VT_REGION | VT_LINES },
    { "vt220", VT_REGION | VT_LINES | VT_COUNT | VT_ERASE | VT_OFF |
               VT_CURSOR },
    { "vt420", VT_REGION | VT_LINES | VT_COUNT | VT_ERASE | VT_OFF |
               VT_CURSOR },
    { "ansi", VT_LINES | VT_COUNT | VT_ERASE | VT_REPEAT | VT_COLOR },
    { "xterm", 0xFF },
    { "linear", 0 }
};

int vterm_init(VTerm *vt, int cols, int rows)
{
    u32 size;
    u16 i, n;

    memset(vt, 0, sizeof *vt);
    if (cols < 1 || cols > 255 || rows < 1 || rows > 255)
        return GE_RANGE;
    size = (u32)cols * (u32)rows * sizeof(ScrCell);
    if (size > MEM_BLOCK_MAX)
        return GE_TOOBIG;
    vt->cells = (ScrCell *)mem_palloc((u16)size);
    if (vt->cells == NULL)
        return GE_NOMEM;
    vt->cols = (u8)cols;
    vt->rows = (u8)rows;
    vt->bot = (u8)(rows - 1);
    vt->color = 0x07;
    vt->cursor_on = 1;
    vt->autowrap = 1;
    vt->has = 0xFF;
    n = (u16)(cols * rows);
    for (i = 0; i < n; i++) {
        vt->cells[i].ch = ' ';
        vt->cells[i].mono = 0;
        vt->cells[i].color = 0x07;
    }
    return GE_OK;
}

void vterm_type(VTerm *vt, const char *name)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(kinds); i++)
        if (strcmp(name, kinds[i].name) == 0)
            vt->has = kinds[i].has;
}

/* 1 if this terminal has what `bit` stands for; else the sequence is one it
 * does not know. */
static int has(VTerm *vt, u8 bit)
{
    if (vt->has & bit)
        return 1;
    vt->unknown++;
    return 0;
}

void vterm_free(VTerm *vt)
{
    mem_pfree(vt->cells);
    vt->cells = NULL;
}

static ScrCell *at(const VTerm *vt, int x, int y)
{
    return vt->cells + ((u16)y * vt->cols + (u16)x);
}

/* Blanks cells x0..x1-1 of row y. */
static void erase(VTerm *vt, int y, int x0, int x1)
{
    ScrCell *c = at(vt, x0, y);

    for (; x0 < x1; x0++, c++) {
        c->ch = ' ';
        c->mono = vt->mono;
        c->color = vt->color;
    }
}

/* Moves rows top..bot up by n (n < 0: down), blanking the vacated ones. */
static void scroll(VTerm *vt, int top, int bot, int n)
{
    int h = bot - top + 1, k = n < 0 ? -n : n;
    u16 size;
    int y;

    k = GUS_MIN(k, h);
    size = (u16)((u16)((h - k) * vt->cols) * sizeof(ScrCell));
    if (n > 0)
        memmove(at(vt, 0, top), at(vt, 0, top) + k * vt->cols, size);
    else
        memmove(at(vt, 0, top) + k * vt->cols, at(vt, 0, top), size);
    for (y = 0; y < k; y++)
        erase(vt, n > 0 ? bot - y : top + y, 0, vt->cols);
}

/* Moves the rest of the cursor row right by n cells (n < 0: left). */
static void shift(VTerm *vt, int n)
{
    int rest = vt->cols - vt->cx, k = n < 0 ? -n : n;
    ScrCell *c = at(vt, vt->cx, vt->cy);

    k = GUS_MIN(k, rest);
    if (n > 0) {
        memmove(c + k, c, (rest - k) * sizeof *c);
        erase(vt, vt->cy, vt->cx, vt->cx + k);
    } else {
        memmove(c, c + k, (rest - k) * sizeof *c);
        erase(vt, vt->cy, vt->cols - k, vt->cols);
    }
}

static void line_feed(VTerm *vt)
{
    if (vt->cy == vt->bot)
        scroll(vt, vt->top, vt->bot, 1);
    else if (vt->cy < vt->rows - 1)
        vt->cy++;
}

static void reverse_feed(VTerm *vt)
{
    if (vt->cy == vt->top)
        scroll(vt, vt->top, vt->bot, -1);
    else if (vt->cy > 0)
        vt->cy--;
}

/* Shows a character at the cursor, as it is stored. */
static void show_cell(VTerm *vt, u8 ch)
{
    ScrCell *c;

    if (vt->wrap_pending) {
        vt->cx = 0;
        line_feed(vt);
        vt->wrap_pending = 0;
    }
    if (vt->insert_mode)
        shift(vt, 1);
    vt->last = ch;
    c = at(vt, vt->cx, vt->cy);
    c->ch = ch;
    c->mono = vt->mono;
    c->color = vt->color;
    if (vt->cx < vt->cols - 1)
        vt->cx++;
    else
        vt->wrap_pending = vt->autowrap;
}

static void show_char(VTerm *vt, u8 ch)
{
    if ((vt->shifted ? vt->g1_graphics : vt->g0_graphics) &&
        ch >= '_' && ch < 127)
        ch = scr_dec_to_sg(ch);
    show_cell(vt, ch);
}

/* A byte above 127. Those from 128 to 159 are control characters where the
 * terminal does not take UTF-8. What is broken counts as unknown. */
static void high_byte(VTerm *vt, u8 c)
{
    u32 u;
    int r;

    if (vt->set == CH_AUTO) {
        show_cell(vt, c);
        return;
    }
    if (vt->single) {
        vt->unknown++;
        vt->single = 0;
    }
    if (vt->set != CH_UTF8) {
        c = (u8)(c >= 160 ? ch_back(vt->set, c) : 0);
        r = c != 0;
    } else {
        vt->wide[vt->nwide++] = c;
        r = ch_get_utf8(vt->wide, vt->nwide, &u);
        if (r == 0)
            return;
        vt->nwide = 0;
        c = (u8)(r > 0 ? ch_from_unicode(u) : 0);
    }
    if (c == 0)
        vt->unknown++;
    else
        show_cell(vt, c);
}

static void control(VTerm *vt, u8 c)
{
    switch (c) {
    case 0:
    case 7:
        return;
    case 8:
        if (vt->cx > 0)
            vt->cx--;
        break;
    case 10:
    case 11:
    case 12:
        line_feed(vt);
        break;
    case 13:
        vt->cx = 0;
        break;
    case 14:
        vt->shifted = 1;
        return;
    case 15:
        vt->shifted = 0;
        return;
    default:
        vt->unknown++;
        return;
    }
    vt->wrap_pending = 0;
}

static void escape(VTerm *vt, u8 c)
{
    vt->state = ST_TEXT;
    switch (c) {
    case '[':
        vt->state = ST_CSI;
        vt->nparam = 0;
        vt->priv = 0;
        memset(vt->param, 0, sizeof vt->param);
        return;
    case '(':
        vt->state = ST_G0;
        return;
    case ')':
        vt->state = ST_G1;
        return;
    case 'D':
        if (has(vt, VT_REGION))
            line_feed(vt);
        break;
    case 'E':
        vt->cx = 0;
        line_feed(vt);
        break;
    case 'M':
        if (has(vt, VT_REGION))
            reverse_feed(vt);
        break;
    case '=':
    case '>':
        return;
    case '*':                   /* the upper half of a VT220 and later */
    case '.':
        if (has(vt, VT_OFF))
            vt->state = ST_G2;
        return;
    case '}':
        (void)has(vt, VT_OFF);
        return;
    case 'N':
        vt->single = (u8)has(vt, VT_OFF);
        return;
    default:
        vt->unknown++;
        return;
    }
    vt->wrap_pending = 0;
}

/* ANSI colour number to PC colour number. */
static u8 pc_color(int n)
{
    return (u8)((n & 2) | ((n & 1) << 2) | ((n & 4) >> 2));
}

static void rendition(VTerm *vt, int p)
{
    if ((p >= 22 && p <= 27 && !has(vt, VT_OFF)) ||
        (p >= 30 && !has(vt, VT_COLOR)))
        return;
    if (p == 0) {
        vt->mono = 0;
        vt->color = 0x07;
    } else if (p == 1) {
        vt->mono |= SCR_BOLD;
    } else if (p == 4) {
        vt->mono |= SCR_UNDER;
    } else if (p == 5) {
        vt->mono |= SCR_BLINK;
    } else if (p == 7) {
        vt->mono |= SCR_REVERSE;
    } else if (p == 22) {
        vt->mono &= (u8)~SCR_BOLD;
    } else if (p == 24) {
        vt->mono &= (u8)~SCR_UNDER;
    } else if (p == 25) {
        vt->mono &= (u8)~SCR_BLINK;
    } else if (p == 27) {
        vt->mono &= (u8)~SCR_REVERSE;
    } else if ((p >= 30 && p <= 37) || p == 39) {
        vt->color = (u8)((vt->color & 0xF0) |
                         (p == 39 ? 7 : pc_color(p - 30)));
    } else if ((p >= 40 && p <= 47) || p == 49) {
        vt->color = (u8)((vt->color & 0x0F) |
                         (p == 49 ? 0 : pc_color(p - 40) << 4));
    } else if (p >= 90 && p <= 97) {
        vt->color = (u8)((vt->color & 0xF0) | 8 | pc_color(p - 90));
    } else {
        vt->unknown++;
    }
}

static void set_mode(VTerm *vt, u16 p, u8 on)
{
    if ((!vt->priv && p == 4 && !has(vt, VT_LINES)) ||
        (vt->priv && p == 25 && !has(vt, VT_CURSOR)))
        return;
    if (!vt->priv && p == 4)
        vt->insert_mode = on;
    else if (vt->priv && p == 7)
        vt->autowrap = on;
    else if (vt->priv && p == 25)
        vt->cursor_on = on;
    else if (!vt->priv || (p != 1 && p != 1000 && p != 1002 && p != 1006 &&
                           p != 1049))
        vt->unknown++;
}

/* ED and EL: 0 to the end, 1 from the start, 2 all. */
static void erase_display(VTerm *vt, u16 how, int line_only)
{
    int y;

    if (how > 2) {
        vt->unknown++;
        return;
    }
    if (!line_only)
        for (y = 0; y < vt->rows; y++)
            if (how == 2 || (how == 0 && y > vt->cy) ||
                (how == 1 && y < vt->cy))
                erase(vt, y, 0, vt->cols);
    erase(vt, vt->cy, how == 0 ? vt->cx : 0,
          how == 1 ? vt->cx + 1 : vt->cols);
}

static void set_margins(VTerm *vt)
{
    int top = GUS_MAX(vt->param[0], 1);
    int bot = vt->param[1] ? vt->param[1] : vt->rows;

    if (bot > vt->rows || top >= bot) {
        vt->unknown++;
        return;
    }
    vt->top = (u8)(top - 1);
    vt->bot = (u8)(bot - 1);
    vt->cx = vt->cy = 0;
}

static void csi(VTerm *vt, u8 final)
{
    int n = GUS_MAX(vt->param[0], 1);
    int m = GUS_MAX(vt->param[1], 1);
    int i;

    vt->state = ST_TEXT;
    if (final != 'b')
        vt->last = 0;
    if (vt->priv && final != 'h' && final != 'l') {
        vt->unknown++;
        return;
    }
    switch (final) {
    case 'm':
        for (i = 0; i <= vt->nparam; i++)
            rendition(vt, vt->param[i]);
        return;
    case 'h':
    case 'l':
        for (i = 0; i <= vt->nparam; i++)
            set_mode(vt, vt->param[i], (u8)(final == 'h'));
        return;
    case 'H':
    case 'f':
        vt->cy = (u8)(GUS_MIN(n, vt->rows) - 1);
        vt->cx = (u8)(GUS_MIN(m, vt->cols) - 1);
        break;
    case 'A':
        i = vt->cy >= vt->top ? vt->top : 0;
        vt->cy = (u8)GUS_MAX(vt->cy - n, i);
        break;
    case 'B':
        i = vt->cy <= vt->bot ? vt->bot : vt->rows - 1;
        vt->cy = (u8)GUS_MIN(vt->cy + n, i);
        break;
    case 'C':
        vt->cx = (u8)GUS_MIN(vt->cx + n, vt->cols - 1);
        break;
    case 'D':
        vt->cx = (u8)GUS_MAX(vt->cx - n, 0);
        break;
    case 'J':
    case 'K':
        erase_display(vt, vt->param[0], final == 'K');
        break;
    case '@':
        if (has(vt, VT_COUNT))
            shift(vt, n);
        break;
    case 'P':
        if (has(vt, n > 1 ? VT_COUNT : VT_LINES))
            shift(vt, -n);
        break;
    case 'X':
        if (has(vt, VT_ERASE))
            erase(vt, vt->cy, vt->cx, GUS_MIN(vt->cx + n, vt->cols));
        break;
    case 'b':
        /* What the last one ended up as is shown again; anything but a
         * character in between makes this undefined. */
        if (has(vt, VT_REPEAT) && vt->last != 0)
            for (; n > 0; n--)
                show_cell(vt, vt->last);
        else
            vt->unknown++;
        return;
    case 'L':
    case 'M':
        if (!has(vt, n > 1 ? VT_COUNT : VT_LINES))
            break;
        if (vt->cy >= vt->top && vt->cy <= vt->bot)
            scroll(vt, vt->cy, vt->bot, final == 'M' ? n : -n);
        break;
    case 'r':
        if (has(vt, VT_REGION))
            set_margins(vt);
        break;
    default:
        vt->unknown++;
        return;
    }
    vt->wrap_pending = 0;
}

/* One byte inside a CSI sequence. */
static void csi_byte(VTerm *vt, u8 c)
{
    u16 *p = &vt->param[vt->nparam];

    if (c >= '0' && c <= '9') {
        if (*p < 1000)
            *p = (u16)(*p * 10 + (c - '0'));
    } else if (c == ';' && vt->nparam < NPARAM - 1) {
        vt->nparam++;
    } else if (c == '?' && vt->nparam == 0 && *p == 0) {
        vt->priv = 1;
    } else if (c >= 64) {
        csi(vt, c);
    } else {
        vt->unknown++;
        vt->state = ST_SKIP;
    }
}

static void charset(VTerm *vt, u8 c)
{
    u8 *g = vt->state == ST_G0 ? &vt->g0_graphics : &vt->g1_graphics;

    if (vt->state == ST_G2) {
        vt->state = ST_TEXT;
        if (c == 'A' || c == '<')
            vt->set = (u8)(c == 'A' ? CH_LATIN1 : CH_DEC);
        else
            vt->unknown++;
        return;
    }
    if (c != '0' && c != 'A' && c != 'B')
        vt->unknown++;
    *g = (u8)(c == '0');
    vt->state = ST_TEXT;
}

void vterm_feed(VTerm *vt, const u8 *bytes, u16 n)
{
    u8 c;

    vt->bytes += n;
    for (; n > 0; n--) {
        c = *bytes++;
        if (c < 32 && c != ESC)
            vt->last = 0;
        if (c < 128 && vt->nwide != 0) {
            vt->nwide = 0;
            vt->unknown++;
        }
        if (c == ESC) {
            if (vt->state != ST_TEXT)
                vt->unknown++;      /* the last one was cut short */
            vt->state = ST_ESC;
        } else if (c < 32) {
            control(vt, c);
        } else if (vt->state == ST_TEXT) {
            if (c >= 128)
                high_byte(vt, c);
            else if (vt->single && vt->set != CH_UTF8) {
                vt->single = 0;
                high_byte(vt, (u8)(c | 0x80));
            } else if (c != 127)
                show_char(vt, c);
        } else if (vt->state == ST_ESC) {
            escape(vt, c);
        } else if (vt->state == ST_CSI) {
            csi_byte(vt, c);
        } else if (vt->state == ST_SKIP) {
            if (c >= 64)
                vt->state = ST_TEXT;
        } else {
            charset(vt, c);
        }
    }
}

const ScrCell *vterm_cell(const VTerm *vt, int x, int y)
{
    return at(vt, x, y);
}

void vterm_row_text(const VTerm *vt, int y, char *buf)
{
    const ScrCell *c = at(vt, 0, y);
    int n;

    for (n = vt->cols; n > 0; n--, c++)
        *buf++ = c->ch < 32 ? scr_sg_ascii[c->ch] : (char)c->ch;
    *buf = '\0';
}

/* 1 if the terminal's cell t is what a cell s of the engine should look
 * like. The foreground of a blank cannot be seen. */
static int cell_matches(const ScrCell *t, const ScrCell *s,
                        const ScrCaps *caps)
{
    u8 color, d;

    const int solid = s->ch == SG_BLOCK && caps->colors; /* in reverse */
    u8 mark = (u8)(s->ch >= 128 && scr_marks &&
                   scr_stand_in(s->ch) == CH_MARKED ? SCR_UNDER : 0);

    if (t->ch != s->ch &&
        t->ch != (solid ? ' ' : scr_tty_shows(s->ch, caps)))
        return 0;
    if (caps->colors == 0) {
        d = (u8)((t->mono ^ s->mono ^ mark) & 0x0F);
        /* Bold can be seen on a blank that is underlined or in reverse. */
        if (s->ch == ' ' && !((t->mono | s->mono) & (SCR_UNDER | SCR_REVERSE)))
            return 1;
        return d == 0;
    }
    color = t->color;
    if (caps->colors == 8 && (t->mono & SCR_BOLD))
        color |= 8;             /* bold stands for bright */
    d = (u8)((color ^ s->color) & 0x7F);
    if (s->ch == ' ')
        d &= 0x70;
    if (s->color & SC_UNDER)
        mark ^= SCR_UNDER;
    return d == 0 && (t->mono & ~SCR_BOLD) ==
        (mark ^ (solid ? SCR_REVERSE : 0));
}

int vterm_matches_screen(const VTerm *vt)
{
    const ScrCaps *caps = scr_caps();
    const ScrCell *t = vt->cells, *s;
    int x, y;

    if (vt->cols != scr_cols() || vt->rows != scr_rows())
        return 0;
    for (y = 0; y < vt->rows; y++) {
        s = scr_cell(0, y);
        for (x = 0; x < vt->cols; x++, s++, t++)
            if (!cell_matches(t, s, caps))
                return 0;
    }
    return 1;
}
