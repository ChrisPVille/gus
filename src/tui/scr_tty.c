/* scr_tty.c -- the VT100-family terminal driver.
 *
 * Tracks the terminal's cursor, rendition and character set and sends the
 * shortest sequence for each change. Automatic wrapping is switched off
 * while the driver is open: a character in the last column then leaves the
 * cursor there on every terminal, and writing the bottom right cell cannot
 * scroll the screen.
 */
#include "gus.h"
#include "gusscr.h"
#include "gusos.h"
#include "guscore.h"
#include "scr_int.h"
#include <string.h>

#ifdef __GNUC__             /* as in src/text/txbuild.c */
#pragma GCC optimize ("no-ivopts", "no-tree-slsr", "no-tree-forwprop")
#define APART __attribute__((noinline))     /* has registers of its own */
#else
#define APART
#endif

#define ESC 27
#define SO 14
#define SI 15

/* ---- terminal types ---- */

typedef struct TermType {
    const char *name;       /* prefix of $TERM */
    u8 tier, colors, line_draw, scroll_region, ins_del_char, hide_cursor;
    u8 mouse;
} TermType;

static const TermType types[] = {
    { "vt102", 0, 0, 1, 1, 1, 0, 0 },
    { "vt100", 0, 0, 1, 1, 0, 0, 0 },   /* and names not listed */
    { "vt2", 1, 0, 1, 1, 1, 1, 0 },
    { "vt3", 1, 0, 1, 1, 1, 1, 0 },
    { "vt4", 1, 0, 1, 1, 1, 1, 0 },
    { "vt5", 1, 0, 1, 1, 1, 1, 0 },
    { "ansi", 1, 8, 1, 1, 1, 0, 0 },
    { "xterm", 2, 16, 1, 1, 1, 1, 1 },
    { "screen", 2, 16, 1, 1, 1, 1, 1 },
    { "tmux", 2, 16, 1, 1, 1, 1, 1 },
    { "rxvt", 2, 16, 1, 1, 1, 1, 1 },
    { "linux", 2, 16, 1, 1, 1, 1, 0 },
    { "linear", 0, 0, 0, 0, 0, 0, 0 }
};
#define TYPE_VT100 1

int scr_tty_caps(const char *name, ScrCaps *caps)
{
    const TermType *t;
    u16 i;

    for (i = 0; i < GUS_COUNT(types); i++)
        if (strncmp(name, types[i].name, strlen(types[i].name)) == 0)
            break;
    t = &types[i < GUS_COUNT(types) ? i : TYPE_VT100];
    memset(caps, 0, sizeof *caps);
    caps->cols = 80;
    caps->rows = 24;
    caps->tier = t->tier;
    caps->colors = t->colors;
    caps->line_draw = t->line_draw;
    caps->scroll_region = t->scroll_region;
    caps->ins_del_char = t->ins_del_char;
    caps->hide_cursor = t->hide_cursor;
    caps->mouse = t->mouse;
    caps->pc_keys = (u8)(t->tier == 2);
    return i < GUS_COUNT(types);
}

/* ---- characters ---- */

const char scr_sg_ascii[32] = {
    ' ', '-', '|', '+', '+', '+', '+', '+', '+', '+', '+', '+',
    '=', '|', '+', '+', '+', '+',
    '#', ':', '^', 'v', '<', '>', '*', 'x', '*', '>', '$', 'o', '.', '?'
};

/* The DEC special graphics character for each SG_* code; 0 where the set
 * has none and the ASCII look-alike is sent. */
static const char sg_dec[32] = {
    0, 'q', 'x', 'l', 'k', 'm', 'j', 't', 'u', 'w', 'v', 'n',
    'q', 'x', 'l', 'k', 'm', 'j',
    0, 'a', 0, 0, 0, 0, '~', 0, '`', 0, 'd', 'f', 'a', 0
};

u8 scr_dec_to_sg(u8 c)
{
    int i;

    if (c == '_')
        return ' ';
    for (i = 1; i < 32; i++)
        if ((u8)sg_dec[i] == c)
            return (u8)i;
    return '?';
}

/* Stand-in for characters that are not printable ASCII or semigraphics.
 * Bytes 128..159 would act as control characters. */
static u8 high_char(u8 ch, int tier)
{
    return (u8)(ch == 127 || (ch >= 128 && (tier == 0 || ch < 160)) ?
                '?' : ch);
}

u8 scr_tty_shows(u8 ch, const ScrCaps *c)
{
    if (ch >= 32)
        return high_char(ch, c->tier);
    if (c->line_draw && sg_dec[ch])
        return scr_dec_to_sg((u8)sg_dec[ch]);
    return (u8)scr_sg_ascii[ch];
}

/* ---- output ---- */

static ScrCaps tc;              /* of the open terminal */
static ScrCaps redir_caps;
static ScrSink sink;            /* redirection, or NULL */
static ScrSource source;
static u8 redirected;
static u8 linear;               /* absolute cursor moves only */

static u8 outb[512];
static u16 outn;

static int cx, cy;              /* cursor; cx < 0: unknown */
static u8 vis;                  /* cursor shown: 0, 1, or 2 = unknown */
static u8 cur_flags, cur_color; /* rendition; colour 7 = the default */
static u16 cur_raw;             /* attribute byte it was set for */
static u8 graphics;             /* shifted to the graphics set */

static void tty_flush(void)
{
    if (outn == 0)
        return;
    scr_nbytes += outn;
    if (!redirected)
        os_tty_write(outb, outn);
    else if (sink != NULL)
        sink(outb, outn);
    outn = 0;
}

static void out(u8 c)
{
    if (outn == sizeof outb)
        tty_flush();
    outb[outn++] = c;
}

static void outs(const char *s)
{
    while (*s)
        out((u8)*s++);
}

/* Where the next n bytes go. Sequences are written there in one go, since a
 * call of out() for each of their bytes takes longer than all the rest;
 * done() takes them, up to o. */
static u8 *room(u16 n)
{
    if (outn + n > sizeof outb)
        tty_flush();
    return outb + outn;
}

static void done(const u8 *o)
{
    outn = (u16)(o - outb);
}

/* Writes a number of up to 3 digits at o; returns the place behind it. */
static u8 *put_num(u8 *o, u16 v)
{
    if (v >= 100)
        *o++ = (u8)('0' + v / 100);
    if (v >= 10)
        *o++ = (u8)('0' + v / 10 % 10);
    *o++ = (u8)('0' + v % 10);
    return o;
}

/* CSI n final, leaving out n = 1. */
static void out_csi(int n, u8 final)
{
    u8 *o = room(8);

    *o++ = ESC;
    *o++ = '[';
    if (n != 1)
        o = put_num(o, (u16)n);
    *o++ = final;
    done(o);
}

static int csi_len(int n)
{
    return n == 1 ? 3 : n < 10 ? 4 : n < 100 ? 5 : 6;
}

/* ---- cursor moves ---- */

/* Moves from the known position if that is shorter than `limit` bytes.
 * Returns 1 if it did. Vertical moves stay inside the scroll region that
 * may be set, and never pass its margins. */
static int move_relative(int x, int y, int limit)
{
    int dx = x - cx, dy = y - cy;
    int h = 0, v = 0;           /* cost */
    int cr = 0, nv;

    if (dy > 0)
        v = GUS_MIN(dy, csi_len(dy));
    else if (dy < 0)
        v = GUS_MIN(-2 * dy, csi_len(-dy));
    if (v >= limit)
        return 0;
    if (dx < 0) {
        h = GUS_MIN(-dx, csi_len(-dx));
        cr = x == 0 || 1 + csi_len(x) < h;
        if (cr)
            h = x == 0 ? 1 : 1 + csi_len(x);
    } else if (dx > 0) {
        h = csi_len(dx);
    }
    if (h + v >= limit)
        return 0;

    if (cr) {
        out('\r');
        dx = x;
    }
    if (dx > 0)
        out_csi(dx, 'C');
    else if (dx < 0 && -dx <= csi_len(-dx))
        for (; dx < 0; dx++)
            out('\b');
    else if (dx < 0)
        out_csi(-dx, 'D');
    nv = dy < 0 ? -dy : dy;
    if (dy > 0 && v == nv)
        for (; nv > 0; nv--)
            out('\n');
    else if (dy > 0)
        out_csi(nv, 'B');
    else if (dy < 0 && v == 2 * nv)
        for (; nv > 0; nv--) {
            out(ESC);
            out('M');
        }
    else if (dy < 0)
        out_csi(nv, 'A');
    return 1;
}

static void move_to(int x, int y)
{
    int cost;
    u8 *o;

    if (cx == x && cy == y)
        return;
    /* CSI y ; x H, where 1 may be left out */
    cost = x ? csi_len(x + 1) + 1 + (y ? csi_len(y + 1) - 3 : 0)
             : csi_len(y + 1);
    if (cx < 0 || linear || !move_relative(x, y, cost)) {
        o = room(12);
        *o++ = ESC;
        *o++ = '[';
        if (y)
            o = put_num(o, (u16)(y + 1));
        if (x) {
            *o++ = ';';
            o = put_num(o, (u16)(x + 1));
        }
        *o++ = 'H';
        done(o);
    }
    cx = x;
    cy = y;
}

/* ---- rendition ---- */

/* PC colour numbers have red and blue the other way round. */
static const u8 ansi_color[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

/* Builds the SGR sequence to reach flags/color, starting from a reset or
 * from the current rendition. Returns its length, 0 if it is impossible. */
static int build_sgr(u8 *b, int reset, u8 flags, u8 color)
{
    static const u8 on[4] = { 1, 4, 7, 5 };
    static const u8 off[4] = { 22, 24, 27, 25 };
    u8 from = (u8)(reset ? 0 : cur_flags);
    u8 fromc = (u8)(reset ? 7 : cur_color);
    u8 p[8];                    /* parameters */
    int n = 0, i, len = 2;

    if (color == 7 && fromc != 7)
        return 0;
    if ((from & ~flags) != 0 &&
        (tc.tier == 0 || (tc.tier == 1 && tc.colors != 0)))
        return 0;               /* cannot switch off single attributes */
    if (reset)
        p[n++] = 0;
    for (i = 0; i < 4; i++) {
        if ((flags & ~from) & (1 << i))
            p[n++] = on[i];
        else if ((from & ~flags) & (1 << i))
            p[n++] = off[i];
    }
    if (color != fromc) {
        /* Leaving the terminal's default colours sets both, so that text
         * stays readable on a terminal with a light background. */
        if (fromc == 7 || ((color ^ fromc) & 0x0F))
            p[n++] = (u8)((color & 8 ? 90 : 30) + ansi_color[color & 7]);
        if (fromc == 7 || ((color ^ fromc) & 0x70))
            p[n++] = (u8)(40 + ansi_color[color >> 4]);
    }
    b[0] = ESC;
    b[1] = '[';
    for (i = 0; i < n; i++) {
        if (i > 0)
            b[len++] = ';';
        if (p[i] >= 10)
            b[len++] = (u8)('0' + p[i] / 10);
        if (p[i] != 0)
            b[len++] = (u8)('0' + p[i] % 10);
    }
    b[len++] = 'm';
    return len;
}

/* Sequences built lately. A screen alternates between few renditions. */
#define SGRS 4
static struct Sgr {
    u8 from_flags, from_color, flags, color;
    u8 len;                     /* 0: not used */
    u8 seq[27];
} sgrs[SGRS];

static void set_rendition(u8 flags, u8 color)
{
    u8 b[32];
    struct Sgr *g;
    const u8 *s;
    u8 *o;
    int n, m;

    if (flags == cur_flags && color == cur_color)
        return;
    g = &sgrs[(flags ^ (cur_flags >> 1) ^ color) & (SGRS - 1)];
    if (g->len == 0 || g->flags != flags || g->from_flags != cur_flags ||
        g->color != color || g->from_color != cur_color) {
        n = build_sgr(b, 1, flags, color);
        memcpy(g->seq, b, (u16)n);
        m = build_sgr(b, 0, flags, color);
        if (m > 0 && m < n) {
            memcpy(g->seq, b, (u16)m);
            n = m;
        }
        g->len = (u8)n;
        g->from_flags = cur_flags;
        g->from_color = cur_color;
        g->flags = flags;
        g->color = color;
    }
    o = room(sizeof g->seq);
    for (s = g->seq, n = g->len; n > 0; n--)
        *o++ = *s++;
    done(o);
    cur_flags = flags;
    cur_color = color;
}

/* Sets the rendition of a cell. A blank only needs what shows on it. */
static void set_attr(const ScrCell *c)
{
    u8 flags = 0, color = 7;

    if (tc.colors == 0) {
        flags = (u8)(c->mono & 0x0F);
        if (c->ch == ' ' &&
            !((flags ^ cur_flags) & (SCR_UNDER | SCR_REVERSE)))
            return;
        cur_raw = c->mono;
    } else {
        color = (u8)(c->color & 0x7F);
        if (c->ch == ' ' && !((color ^ cur_color) & 0x70))
            return;
        cur_raw = c->color;
        if (tc.colors == 8 && (color & 8)) {
            flags = SCR_BOLD;
            color &= 0x77;
        }
    }
    set_rendition(flags, color);
}

/* Makes sure that erased cells come out in the default rendition whether
 * or not the terminal erases with the current one. */
static void set_erase(void)
{
    if ((cur_flags & (SCR_UNDER | SCR_REVERSE)) || (cur_color & 0x70)) {
        set_rendition(0, 7);
        cur_raw = 0xFFFF;
    }
}

static void set_graphics(u8 on)
{
    if (graphics != on) {
        graphics = on;
        out((u8)(on ? SO : SI));
    }
}

/* ---- driver calls ---- */

/* Sends one cell with whatever has to change for it. */
static void put_cell(const ScrCell *c)
{
    u8 ch = c->ch;

    if ((tc.colors ? c->color : c->mono) != cur_raw)
        set_attr(c);
    if (ch < 32) {
        if (tc.line_draw && sg_dec[ch]) {
            set_graphics(1);
            out((u8)sg_dec[ch]);
            return;
        }
        ch = (u8)scr_sg_ascii[ch];
    }
    if (ch >= 127)
        ch = high_char(ch, tc.tier);
    /* The graphics set differs from ASCII only from here on. */
    if (graphics && ch >= '_')
        set_graphics(0);
    out(ch);
}

/* Copies cells to the output while they are characters of the current set in
 * the current rendition. Returns how many. */
static APART int put_plain(const ScrCell *c, int n)
{
    const u8 *p = &c->ch;
    u8 *o = outb + outn;
    const u8 *q = tc.colors ? &c->color : &c->mono;
    const u8 raw = (u8)cur_raw, top = (u8)((graphics ? '_' : 127) - ' ');
    u8 ch;
    u16 left;

    if (cur_raw > 0xFF)
        return 0;
    n = GUS_MIN(n, (int)(sizeof outb - outn));
    left = (u16)n;
    if (left != 0) do {
        ch = (u8)(*p - ' ');
        if (*q != raw)
            break;
        if (ch < top) {
            *o++ = (u8)(ch + ' ');
        } else {
            /* Frames: codes below ' '. */
            if (!graphics || *p >= ' ' || sg_dec[*p] == 0)
                break;
            *o++ = (u8)sg_dec[*p];
        }
        p += sizeof(ScrCell);
        q += sizeof(ScrCell);
    } while (--left != 0);
    n -= (int)left;
    outn = (u16)(outn + n);
    return n;
}

/* Sends n cells at the cursor. */
static void put_cells(const ScrCell *c, int n)
{
    int k;

    cx += n;
    if (cx >= scr_cols())
        cx = scr_cols() - 1;
    while (n > 0) {
        put_cell(c++);
        if (--n > 0) {
            k = put_plain(c, n);
            c += k;
            n -= k;
        }
    }
}

static void tty_put(int x, int y, const ScrCell *c, int n)
{
    int k = 0;

    if (x + n == scr_cols())
        while (k < n && SCR_BLANK(c + n - 1 - k))
            k++;
    if (k < 4)
        k = 0;
    n -= k;
    if (n > 0) {
        move_to(x, y);
        put_cells(c, n);
    }
    if (k > 0) {
        move_to(x + n, y);
        set_erase();
        outs("\033[K");
    }
}

static void tty_insdel(int x, int y, const ScrCell *ins)
{
    move_to(x, y);
    if (ins == NULL) {
        set_erase();
        out_csi(1, 'P');
    } else if (tc.tier == 0) {
        /* A VT102 has insert mode but no insert character. */
        outs("\033[4h");
        put_cells(ins, 1);
        outs("\033[4l");
    } else {
        out_csi(1, '@');
        put_cells(ins, 1);
    }
}

/* CONTRACT NOTE: `fill` is ignored here and in tty_clear(): terminals
 * differ in what they fill with, so only the default rendition can be
 * relied on. The engine asks for that and paints any other fill. */
static void tty_scroll(int top, int bot, int n, ScrAttr fill)
{
    int count = n > 0 ? n : -n;
    int last = scr_rows() - 1;
    int region = top > 0 || bot < last;
    u8 *o;

    (void)fill;
    set_erase();
    if (tc.ins_del_char && bot == last) {
        move_to(0, top);
        out_csi(count, (u8)(n > 0 ? 'M' : 'L'));
        return;
    }
    if (region) {
        o = room(12);
        *o++ = ESC;
        *o++ = '[';
        if (top > 0)
            o = put_num(o, (u16)(top + 1));
        *o++ = ';';
        o = put_num(o, (u16)(bot + 1));
        *o++ = 'r';
        done(o);
        cx = cy = 0;            /* setting the margins homes the cursor */
    }
    if (n > 0) {
        move_to(GUS_MAX(cx, 0), bot);
        for (; count > 0; count--)
            out('\n');
    } else {
        move_to(GUS_MAX(cx, 0), top);
        for (; count > 0; count--)
            outs("\033M");
    }
    if (region) {
        outs("\033[r");
        cx = cy = 0;
    }
}

/* Also sets every mode the driver relies on, so that a repaint repairs a
 * terminal that was switched off or garbled. */
static void tty_clear(ScrAttr fill)
{
    (void)fill;
    if (tc.line_draw)
        outs("\033)0\017");
    outs("\033[m");
    if (tc.scroll_region)
        outs("\033[r");
    else
        outs("\033[H");
    outs("\033[?7l\033[J");
    cx = cy = 0;
    cur_flags = 0;
    cur_color = 7;
    cur_raw = 0xFFFF;
    graphics = 0;
    vis = 2;
}

static void tty_cursor(int x, int y, int shape)
{
    u8 show = (u8)(shape != 0);

    if (show)
        move_to(x, y);
    if (tc.hide_cursor && vis != show) {
        outs(show ? "\033[?25h" : "\033[?25l");
        vis = show;
    }
}

static void tty_bell(void)
{
    out(7);
}

/* ---- input ---- */

static ScrKeyDec dec;
static u8 inb[64];
static u16 inpos, inlen;
static u8 fresh;                /* bytes arrived since in_time was set */
static u32 in_time;             /* when the last bytes arrived */

/* Fills the empty input buffer. Returns the count, 0 on timeout, < 0 if
 * the terminal is gone. */
static int fill_input(u16 timeout_ms)
{
    i16 r;

    if (!redirected)
        r = os_tty_read(inb, sizeof inb, timeout_ms);
    else if (source != NULL)
        r = source(inb, sizeof inb, timeout_ms);
    else
        r = (i16)(timeout_ms == 0xFFFF ? GE_EOF : 0);
    inpos = 0;
    inlen = (u16)GUS_MAX(r, 0);
    fresh |= (u8)(r > 0);
    return r;
}

static u8 clamp_size(int v)
{
    return (u8)(v < 1 ? 1 : v > 255 ? 255 : v);
}

static int tty_read(ScrEvent *ev, u16 timeout_ms)
{
    u32 start = 0, t;
    u16 wait, used;
    int timed = 0;              /* start is set */
    int r, w, h, esc;

    for (;;) {
        if (!redirected && os_tty_resized()) {
            os_tty_size(&w, &h);
            memset(ev, 0, sizeof *ev);
            ev->type = SCR_EV_RESIZE;
            ev->x = clamp_size(w);
            ev->y = clamp_size(h);
            return 1;
        }
        r = scr_keydec_feed(&dec, inb + inpos, (u16)(inlen - inpos), &used,
                            ev);
        inpos = (u16)(inpos + used);
        if (r) {
            scr_more = (u8)(inpos < inlen);
            return 1;
        }
        scr_more = 0;

        /* The clock is read only where it matters: that takes as long as
         * painting some fifty cells. */
        wait = timeout_ms;
        if (timeout_ms != 0xFFFF && timeout_ms != 0) {
            t = os_ticks();
            if (!timed)
                start = t;
            timed = 1;
            t -= start;
            wait = (u16)(t >= timeout_ms ? 0 : timeout_ms - t);
        }
        esc = dec.len > 0;      /* an unfinished sequence */
        if (esc) {
            if (fresh)
                in_time = os_ticks();
            fresh = 0;
            t = os_ticks() - in_time;
            t = t >= SCR_ESC_MS ? 0 : SCR_ESC_MS - t;
            if (t <= wait)
                wait = (u16)t;
            else
                esc = 0;        /* the caller's time runs out first */
        }
        r = fill_input(wait);
        if (r < 0)
            return GE_EOF;
        if (r > 0)
            continue;
        if (esc && os_ticks() - in_time >= SCR_ESC_MS) {
            if (scr_keydec_timeout(&dec, ev))
                return 1;
        } else if (timeout_ms == 0 || (timeout_ms != 0xFFFF &&
                                       os_ticks() - start >= timeout_ms)) {
            return 0;
        }
    }
}

/* ---- opening and closing ---- */

void scr_tty_redirect(ScrSink o, ScrSource in, const ScrCaps *caps)
{
    redirected = (u8)(o != NULL || in != NULL || caps != NULL);
    sink = o;
    source = in;
    if (caps != NULL)
        redir_caps = *caps;
    else
        scr_tty_caps("vt100", &redir_caps);
}

static int tty_open(ScrCaps *caps)
{
    const char *name;
    int r, w, h;

    if (redirected) {
        tc = redir_caps;
    } else {
        r = os_tty_open();
        if (r != GE_OK)
            return r;
        name = os_getenv("GUSTERM");
        if (name == NULL || !scr_tty_caps(name, &tc))
            scr_tty_caps(os_tty_type(), &tc);
        os_tty_size(&w, &h);
        tc.cols = clamp_size(w);
        tc.rows = clamp_size(h);
        tc.baud = os_tty_baud();
    }
    *caps = tc;
    memset(sgrs, 0, sizeof sgrs);
    linear = (u8)(!tc.line_draw && !tc.scroll_region);
    scr_see = (u8)(tc.colors ? SCR_SEE_COLOR : SCR_SEE_MONO);
    scr_insdel = tc.ins_del_char ? tty_insdel : NULL;
    scr_keydec_init(&dec, tc.tier);
    inpos = inlen = 0;
    outn = 0;
    cx = -1;
    if (tc.tier == 2)
        outs("\033[?1049h");
    if (tc.mouse)
        outs("\033[?1002h\033[?1006h");
    outs("\033(B");
    return GE_OK;
}

static void tty_close(void)
{
    if (tc.mouse)
        outs("\033[?1006l\033[?1002l");
    if (tc.line_draw)
        out(SI);
    outs("\033[m\033[H\033[J\033[?7h");
    if (tc.hide_cursor)
        outs("\033[?25h");
    if (tc.tier == 2)
        outs("\033[?1049l");
    tty_flush();
    if (!redirected)
        os_tty_close();
}

const ScrDriver scr_drv_tty = {
    "tty", tty_open, tty_close, tty_put, tty_scroll, tty_clear, tty_cursor,
    tty_flush, tty_bell, tty_read
};
