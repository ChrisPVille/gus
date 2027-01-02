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
#include "gusmem.h"
#include "guscore.h"
#include "guschar.h"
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
    u8 seqs;                /* SQ_* */
} TermType;

/* What the entries of these terminals in the terminfo database have; a real
 * VT220 and later neither repeats nor numbers columns. Setting left and right
 * margins (VT420, xterm) is not used: few emulators called xterm do it.
 * "ansi" has no scroll region: deleting a line at the top of a band and
 * inserting one at its bottom scrolls there. */
#define SEQ_VT SQ_REGION
#define SEQ_VT2 (SQ_REGION | SQ_ERASE)
#define SEQ_ANSI (SQ_ERASE | SQ_REPEAT)
#define SEQ_XTERM (SQ_REGION | SQ_ERASE | SQ_REPEAT)
#define SQ_COLOR (SQ_ASK | SQ_UNDER)

static const TermType types[] = {
    { "vt102", 0, 0, 1, 1, 1, 0, 0, SEQ_VT },
    { "vt100", 0, 0, 1, 1, 0, 0, 0, SEQ_VT },   /* and names not listed */
    { "vt2", 1, 0, 1, 1, 1, 1, 0, SEQ_VT2 | SQ_DEC },
    { "vt3", 1, 0, 1, 1, 1, 1, 0, SEQ_VT2 | SQ_DEC },
    { "vt4", 1, 0, 1, 1, 1, 1, 0, SEQ_VT2 | SQ_DEC },
    { "vt5", 1, 0, 1, 1, 1, 1, 0, SEQ_VT2 | SQ_DEC },
    { "ansi", 1, 8, 1, 1, 1, 0, 0, SEQ_ANSI | SQ_ASK },
    { "xterm", 2, 16, 1, 1, 1, 1, 1, SEQ_XTERM | SQ_COLOR },
    { "screen", 2, 16, 1, 1, 1, 1, 1, SEQ_VT | SQ_COLOR },
    { "tmux", 2, 16, 1, 1, 1, 1, 1, SEQ_VT | SQ_COLOR },
    { "rxvt", 2, 16, 1, 1, 1, 1, 1, SEQ_VT | SQ_COLOR },
    { "linux", 2, 16, 1, 1, 1, 1, 0, SEQ_VT2 | SQ_ASK },
    { "linear", 0, 0, 0, 0, 0, 0, 0, SQ_ASK }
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
    caps->seqs = t->seqs;
    caps->pc_keys = (u8)(t->tier == 2);
    caps->keys = (u8)(t->tier < 2 ? SCR_K_FLOW :
                      strcmp(t->name, "linux") == 0 ? SCR_K_BARE : 0);
    caps->charset = CH_ASCII;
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
    return (u8)(c == 'g' ? 0xB1 : c == '}' ? 0xA3 : '?');
}

u8 scr_dec_sign(u8 c)
{
    return (u8)(c == 0xB0 ? 'f' | 0x80 : c == 0xB1 ? 'g' | 0x80 :
                c == 0xB7 ? '~' | 0x80 : c == 0xA3 ? '}' | 0x80 :
                ch_has(CH_ASCII, c));
}

/* The set for scr_chars_fill(): the terminals of DEC, which have no colours,
 * have their graphics set beside ASCII. */
static int table_of(const ScrCaps *c, u8 set)
{
    return set == CH_ASCII && c->line_draw && !c->colors && !scr_tty_mute
        ? CH_VT100 : set;
}

u8 scr_tty_shows(u8 ch, const ScrCaps *c)
{
    u8 k;

    if (ch >= 128) {
        if (table_of(c, c->charset) == CH_VT100) {
            k = scr_dec_sign(ch);
            return k >= 128 ? scr_dec_to_sg((u8)(k & 0x7F))
                : k != 0 ? k : ch_like(ch);
        }
        k = ch_has(c->charset, ch);
        return k >= 128 ? ch : k != 0 ? k : ch_like(ch);
    }
    if (ch >= 32)
        return (u8)(ch == 127 ? '?' : ch);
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
u8 scr_tty_mute;
static u8 linear;               /* absolute cursor moves only */
static u8 region;               /* SQ_REGION */

/* On DOS, where hardly anybody uses this driver, its buffers are there while it is
 * open. Elsewhere they are static: every key needs them. */
#define OUT 512
#define IN 64
#define SGRS 4
/* Sequences built lately. A screen alternates between few renditions. */
typedef struct Sgr {
    u8 from_flags, from_color, flags, color;
    u8 len;                     /* 0: not used */
    u8 seq[27];
} Sgr;
#ifdef GUS_DOS
typedef struct Bufs {
    Sgr sgr[SGRS];
    u8 out[OUT], in[IN];
} Bufs;
static Bufs *bufs;
#define outb (bufs->out)
#define inb (bufs->in)
#define sgrs (bufs->sgr)
#else
static u8 outb[OUT];
static u8 inb[IN];
static Sgr sgrs[SGRS];
#endif
static u16 outn;

static int cx, cy;              /* cursor; cx < 0: unknown */
static u8 vis;                  /* cursor shown: 0, 1, or 2 = unknown */
static u8 cur_flags, cur_color; /* rendition; colour 7 = the default */
static u16 cur_raw;             /* attribute byte it was set for */
static u8 graphics;             /* shifted to the graphics set */
/* Scroll region. It stays set after a scroll: the next one mostly is in the
 * same rows, and setting it sends the cursor home. */
static int rtop, rbot;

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
    if (outn == OUT)
        tty_flush();
    outb[outn++] = c;
}

void scr_tty_raw(const u8 *s, u16 n)
{
    while (n-- > 0)
        out(*s++);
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
    if (outn + n > OUT)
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
    u8 n = (u8)v, d;            /* no screen has more than 255 columns */

    /* Counting takes half as long as dividing twice does. */
    if (n >= 100) {
        for (d = '0'; n >= 100; d++)
            n = (u8)(n - 100);
        *o++ = d;
    }
    if (n >= 10 || v >= 100) {
        for (d = '0'; n >= 10; d++)
            n = (u8)(n - 10);
        *o++ = d;
    }
    *o++ = (u8)('0' + n);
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

#define CSI_LEN(n) ((n) == 1 ? 3 : (n) < 10 ? 4 : (n) < 100 ? 5 : 6)

/* ---- cursor moves ---- */

/* 1 if a move from row a to row b cannot meet a margin: neither scrolls nor
 * stops there. */
static int no_margin(int a, int b)
{
    return a == b || (a < rtop && b < rtop) || (a > rbot && b > rbot) ||
        (a >= rtop && a <= rbot && b >= rtop && b <= rbot);
}

/* Moves from the known position if that is shorter than `limit` bytes.
 * Returns 1 if it did. */
static int move_relative(int x, int y, int limit)
{
    int dx = x - cx, dy = y - cy;
    int h = 0, v = 0;           /* cost */
    int cr = 0, nv;

    if (dy > 0)
        v = GUS_MIN(dy, CSI_LEN(dy));
    else if (dy < 0)
        v = region ? GUS_MIN(-2 * dy, CSI_LEN(-dy)) : CSI_LEN(-dy);
    if (v >= limit || !no_margin(cy, y))
        return 0;
    if (dx < 0) {
        h = GUS_MIN(-dx, CSI_LEN(-dx));
        cr = x == 0 || 1 + CSI_LEN(x) < h;
        if (cr)
            h = x == 0 ? 1 : 1 + CSI_LEN(x);
    } else if (dx > 0) {
        h = CSI_LEN(dx);
    }
    if (h + v >= limit)
        return 0;

    if (cr) {
        out('\r');
        dx = x;
    }
    if (dx > 0)
        out_csi(dx, 'C');
    else if (dx < 0 && -dx <= CSI_LEN(-dx))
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
    else if (dy < 0 && region && v == 2 * nv)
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
    cost = x ? CSI_LEN(x + 1) + 1 + (y ? CSI_LEN(y + 1) - 3 : 0)
             : CSI_LEN(y + 1);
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

static void set_rendition(u8 flags, u8 color)
{
    u8 b[32];
    Sgr *g;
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

/* Sets the rendition of a cell. A blank only needs what shows on it: bold does
 * where it is underlined or in reverse (the last line of a VT100). With
 * colours a solid block is a blank in reverse, which has the colour of the
 * character; what follows it needs a rendition of its own. A mark is an
 * underline, or none where there is one. */
static void set_attr(const ScrCell *c, int mark)
{
    u8 flags = 0, color = 7;

    if (tc.colors == 0) {
        flags = (u8)(c->mono & 0x0F);
        if (c->ch == ' ' &&
            !((flags | cur_flags) & (SCR_UNDER | SCR_REVERSE)))
            return;
        cur_raw = c->mono;
    } else {
        color = (u8)(c->color & 0x7F);
        if (c->ch == ' ' && !(cur_flags & (SCR_REVERSE | SCR_UNDER)) &&
            !((c->color ^ cur_color) & 0xF0))
            return;
        cur_raw = c->color;
        if (c->color & SC_UNDER)
            flags = SCR_UNDER;
        if (tc.colors == 8 && (color & 8)) {
            flags |= SCR_BOLD;
            color &= 0x77;
        }
        if (c->ch == SG_BLOCK) {
            flags |= SCR_REVERSE;
            cur_raw = 0xFFFF;
        }
    }
    if (mark) {
        flags ^= SCR_UNDER;
        cur_raw = 0xFFFF;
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

/* ---- the character set ---- */

static ScrKeyDec dec;           /* of the input */
static u8 named;                /* CH_*: what the type of the terminal says */
static u8 probing;              /* an answer is to come */
static ScrCaps *told;           /* the engine's copy of tc */

static void take_set(u8 set)
{
    tc.charset = told->charset = set;
    dec.set = set;
    scr_chars_fill(table_of(&tc, set));
}

/* The setting, unless it is a code page: those are for a PC. */
static u8 wanted(void)
{
    return (u8)(scr_charset == CH_437 || scr_charset == CH_850 ||
                scr_charset == CH_858 ? CH_AUTO : scr_charset);
}

/* Puts the set into the upper half of a VT220 and later: as G2, which is there
 * from now on. "<" is what a VT220 has beside ASCII; on later ones the user
 * says what it is. */
static void designate(void)
{
    if (tc.seqs & SQ_DEC && (tc.charset == CH_LATIN1 || tc.charset >= CH_DEC))
        outs(tc.charset == CH_LATIN1 ? "\033.A\033}" : "\033*<\033}");
}

/* Chooses the set: what the user says, what the system knows, else the
 * terminal is asked. The question is one character that is one in UTF-8 and two
 * in any other set, and where the cursor is then. Until the answer comes it
 * gets ASCII. The second row: an answer that names the first looks like a
 * key (Shift+F3). One that says it is from DEC is asked which it is, too. */
static void find_set(void)
{
    const u8 set = wanted() != CH_AUTO ? wanted() : named;

    probing = 0;
    if (set != CH_AUTO) {
        if (set != tc.charset)
            take_set(set);
        designate();
        return;
    }
    take_set(CH_ASCII);
    outs("\033[2;1H\303\251\033[6n");
    if (tc.seqs & SQ_DEC)
        outs("\033[c");
    probing = 1;
}

/* The terminal has said where its cursor is, or what it is: 62 and a list for a
 * VT220, 63 for a VT320, and so on; 1 and 6 are for a VT100 and a VT102. */
static void answer(const ScrEvent *ev)
{
    if (probing != (ev->key == 'R' ? 1 : 2))
        return;
    if (ev->key == 'c') {
        named = (u8)(ev->x == 62 ? CH_DEC : ev->x > 62 && ev->x < 70
                     ? CH_LATIN1 : CH_ASCII);
    } else if (ev->y != 2 && tc.seqs & SQ_DEC) {
        probing = 2;
        return;
    } else {
        named = (u8)(ev->y == 2 ? CH_UTF8 : tc.tier == 2 ? CH_LATIN1
                                                         : CH_ASCII);
    }
    probing = 0;
    take_set(named);
    designate();
    scr_chars_again();
}

/* ---- driver calls ---- */

/* Sends a character from 128 on, or what stands for it. */
void scr_tty_char(u8 ch)
{
    const u8 k = scr_out[ch - 128];

    /* The graphics set is for ASCII, but not every terminal knows that. */
    set_graphics((u8)(k >= 128 && tc.charset == CH_ASCII));
    if (k >= 128 && tc.charset == CH_UTF8) {
        done(room(3) + ch_put_utf8(outb + outn, ch));
    } else if (k >= 128 && tc.charset == CH_DEC7) {
        outs("\033N");
        out((u8)(k & 0x7F));
    } else {
        out((u8)(tc.charset == CH_ASCII ? k & 0x7F : k));
    }
}

/* Sends one cell with whatever has to change for it. */
static void put_cell(const ScrCell *c)
{
    u8 ch = c->ch;

    const int mark = ch >= 128 && scr_marks && scr_stand_in(ch) == CH_MARKED;

    if ((tc.colors ? c->color : c->mono) != cur_raw || ch == SG_BLOCK || mark)
        set_attr(c, mark);
    if (ch < 32) {
        if (ch == SG_BLOCK && tc.colors) {
            out(' ');
            return;
        }
        if (tc.line_draw && sg_dec[ch]) {
            set_graphics(1);
            out((u8)sg_dec[ch]);
            return;
        }
        ch = (u8)scr_sg_ascii[ch];
    }
    if (ch >= 127) {
        if (ch >= 128) {
            scr_tty_char(ch);
            return;
        }
        ch = '?';
    }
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
    const u8 at = (u8)(tc.colors ? 2 : 1);
    const u8 raw = (u8)cur_raw, top = (u8)((graphics ? '_' : 127) - ' ');
    u8 ch;
    u16 left;

    if (cur_raw > 0xFF)
        return 0;
    n = GUS_MIN(n, (int)(OUT - outn));
    if (n <= 0)
        return 0;
    left = (u16)n;
    do {
        if (p[at] != raw)
            break;
        ch = *p;
        if ((u8)(ch - ' ') >= top) {
            /* Frames: codes below ' '. */
            if (!graphics || ch >= ' ' || sg_dec[ch] == 0)
                break;
            ch = (u8)sg_dec[ch];
        }
        *o++ = ch;
        p += sizeof(ScrCell);
    } while (--left != 0);
    n -= (int)left;
    outn = (u16)(outn + n);
    return n;
}

/* The sequence from a rendition to another in the same colour, if it was sent
 * lately, else NULL. */
static const Sgr *sent_lately(u8 from, u8 flags)
{
    const Sgr *g = &sgrs[(flags ^ (from >> 1) ^ cur_color) & (SGRS - 1)];

    return g->len != 0 && g->flags == flags && g->from_flags == from &&
        g->color == cur_color && g->from_color == cur_color ? g : NULL;
}

/* Sends text with stand-ins that are marked one by one, as long as it is in the
 * current rendition: the bytes that put_cell() and put_plain() would send, in
 * a third of the time. Starts at a stand-in; one that has no plain text after
 * it is left to put_cell(). Returns how many cells it has sent. */
static APART int put_marked(const ScrCell *c, int n)
{
    const u8 at = (u8)(tc.colors ? 2 : 1), raw = (u8)cur_raw;
    const Sgr *on, *off;
    const u8 *p = &c->ch, *s;
    u8 *o;
    u8 k, ch;
    u16 left = (u16)GUS_MIN(n, 255);

    if (cur_raw > 0xFF || graphics || !scr_marks)
        return 0;
    on = sent_lately(cur_flags, (u8)(cur_flags ^ SCR_UNDER));
    off = sent_lately((u8)(cur_flags ^ SCR_UNDER), cur_flags);
    if (on == NULL || off == NULL)
        return 0;
    n = (int)left;
    while (left > 1 && *p >= 128 && p[at] == raw &&
           p[sizeof(ScrCell) + at] == raw &&
           (u8)(p[sizeof(ScrCell)] - ' ') < 127 - ' ' &&
           scr_stand_in(*p) == CH_MARKED) {
        o = room((u16)(2 * sizeof on->seq + left));
        for (s = on->seq, k = on->len; k != 0; k--)
            *o++ = *s++;
        *o++ = scr_out[*p - 128];
        for (s = off->seq, k = off->len; k != 0; k--)
            *o++ = *s++;
        p += sizeof(ScrCell);
        left--;
        do {
            ch = *p;
            if ((u8)(ch - ' ') >= 127 - ' ' || p[at] != raw)
                break;
            *o++ = ch;
            p += sizeof(ScrCell);
        } while (--left != 0);
        done(o);
    }
    return n - (int)left;
}

/* Sends n cells at the cursor, one by one. */
static void put_each(const ScrCell *c, int n)
{
    int k;

    while (n > 0) {
        if (c->ch >= 128 && (k = put_marked(c, n)) != 0) {
            c += k;
            n -= k;
            continue;
        }
        put_cell(c++);
        if (--n > 0) {
            k = put_plain(c, n);
            c += k;
            n -= k;
        }
    }
}

/* Characters from which on repeating one is worth it: the sequence takes four
 * or five bytes. Every run that long has three of them from a place on that
 * REPEAT_STEP divides, so most of the text is not looked at. */
#define REPEAT_MIN 8
#define REPEAT_STEP 6

/* 1 if two cells are the same. */
static int equal(const ScrCell *a, const ScrCell *b)
{
    return a->ch == b->ch && a->mono == b->mono && a->color == b->color;
}

/* The same as put_each() on a terminal that can repeat a character. */
static void put_repeating(const ScrCell *c, int n)
{
    const ScrCell *p = c;       /* cells before p are in no run */
    const ScrCell *a;
    int left = n;               /* cells from p on */
    int k;

    while (left >= REPEAT_MIN) {
        if (p->ch != p[2].ch || p->ch != p[1].ch) {
            p += REPEAT_STEP;
            left -= REPEAT_STEP;
            continue;
        }
        k = 0;                  /* cells of the run, those before p first */
        for (a = p; a > c && equal(a - 1, p); a--)
            k++;
        do {
            p++;
            k++;
            left--;
        } while (left > 0 && equal(p, a));
        if (k < REPEAT_MIN)
            continue;
        put_each(c, n - left - k);
        put_cell(a);
        out_csi(k - 1, 'b');
        c = p;
        n = left;
    }
    put_each(c, n);
}

/* Sends n cells at the cursor. */
static void put_cells(const ScrCell *c, int n)
{
    cx += n;
    if (cx >= scr_cols())
        cx = scr_cols() - 1;
    if (tc.seqs & SQ_REPEAT)
        put_repeating(c, n);
    else
        put_each(c, n);
}

/* 1 if a cell takes one byte as things are: nothing has to change for it. Not
 * a blank: the terminal may show it with other attributes that look the same. */
static int one_byte(const ScrCell *c)
{
    if (c->ch == ' ' || (tc.colors ? c->color : c->mono) != cur_raw)
        return 0;
    if (c->ch < ' ')
        return graphics && sg_dec[c->ch];
    return c->ch < (graphics ? '_' : 127);
}

/* Moves to column x, which is at most two from the cursor or from the edge, by
 * sending again what stands on the way: as a rule the frame of a window. Three
 * bytes for the usual sequence are many when each row of a box needs it. */
static void move_over(const ScrCell *c, int x, int y)
{
    const int from = y == cy && cx < x ? cx : 0;
    int k = x - from;

    if (cx < 0 || linear || k < 1 || k > 2 || y < cy || y > cy + 1 ||
        (from == 0 && cx > 0 && cx - x <= 1 + k))
        return;
    for (c -= k; k > 0; k--)
        if (!one_byte(c + k - 1))
            return;
    move_to(from, y);
    put_each(c, x - from);
    cx = x;
}

/* CONTRACT NOTE: the cells left of x are those of the same row, and the
 * terminal shows them already. */
static void tty_put(int x, int y, const ScrCell *c, int n)
{
    const int tail = x + n == scr_cols();
    int k = 0;

    if (tail || (tc.seqs & SQ_ERASE))
        while (k < n && SCR_BLANK(c + n - 1 - k))
            k++;
    if (k <= (tail ? 3 : CSI_LEN(k)))
        k = 0;
    n -= k;
    if (n > 0) {
        move_over(c, x, y);
        move_to(x, y);
        put_cells(c, n);
    }
    if (k > 0) {
        move_to(x + n, y);
        set_erase();
        out_csi(tail ? 1 : k, (u8)(tail ? 'K' : 'X'));
    }
}

static void tty_insdel(int x, int y, const ScrCell *ins, int n)
{
    move_to(x, y);
    if (ins == NULL) {
        set_erase();
        if (tc.tier != 0) {
            out_csi(n, 'P');
            return;
        }
        for (; n > 0; n--)      /* a VT102 deletes one at a time */
            out_csi(1, 'P');
    } else if (tc.tier == 0) {
        /* It has insert mode but no insert character. */
        outs("\033[4h");
        put_cells(ins, n);
        outs("\033[4l");
    } else {
        set_erase();
        out_csi(n, '@');
        put_cells(ins, n);
    }
}

/* Limits scrolling to these rows; the cursor goes home. */
static void set_region(int top, int bot)
{
    u8 *o;

    if (top == rtop && bot == rbot)
        return;
    o = room(12);
    *o++ = ESC;
    *o++ = '[';
    if (top > 0)
        o = put_num(o, (u16)(top + 1));
    if (bot < scr_rows() - 1) {
        *o++ = ';';
        o = put_num(o, (u16)(bot + 1));
    }
    *o++ = 'r';
    done(o);
    rtop = top;
    rbot = bot;
    cx = cy = 0;
}

/* Deletes (final 'M') or inserts ('L') lines at row y; those below move, down
 * to the end of the scroll region. */
static void lines(int y, int count, u8 final)
{
    move_to(0, y);
    if (tc.tier != 0) {
        out_csi(count, final);
        return;
    }
    for (; count > 0; count--)          /* a VT102 one at a time */
        out_csi(1, final);
}

/* CONTRACT NOTE: `fill` is ignored here and in tty_clear(): terminals
 * differ in what they fill with, so only the default rendition can be
 * relied on. The engine asks for that and paints any other fill. */
static void tty_scroll(int top, int bot, int n, ScrAttr fill)
{
    const int last = scr_rows() - 1;
    int count = n > 0 ? n : -n;

    (void)fill;
    set_erase();
    if (tc.ins_del_char && bot == last && rbot == last && top >= rtop) {
        lines(top, count, (u8)(n > 0 ? 'M' : 'L'));
        return;
    }
    if (!region) {
        lines(n > 0 ? top : bot - count + 1, count, 'M');
        lines(n > 0 ? bot - count + 1 : top, count, 'L');
        return;
    }
    set_region(top, bot);
    if (count > 4 && tc.ins_del_char && tc.tier != 0) {
        lines(top, count, (u8)(n > 0 ? 'M' : 'L'));
        return;
    }
    move_to(GUS_MAX(cx, 0), n > 0 ? bot : top);
    for (; count > 0; count--)
        if (n > 0)
            out('\n');
        else
            outs("\033M");
}

/* Also sets every mode the driver relies on, so that a repaint repairs a
 * terminal that was switched off or garbled. */
static void tty_clear(ScrAttr fill)
{
    (void)fill;
    find_set();
    if (tc.line_draw)
        outs("\033)0\017");
    outs("\033[m");
    outs(region ? "\033[r" : "\033[H");
    outs("\033[?7l\033[J");
    cx = cy = 0;
    rtop = 0;
    rbot = scr_rows() - 1;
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

static u16 esc_ms = SCR_ESC_MS; /* how long a sequence may be under way */
static u8 flow_mode;            /* SCR_FLOW_* */
static u8 asked;                /* for the long form of keys */
static u16 inpos, inlen;
static u8 fresh;                /* bytes arrived since in_time was set */
static u32 in_time;             /* when the last bytes arrived */

/* Fills the empty input buffer. Returns the count, 0 on timeout, < 0 if
 * the terminal is gone. */
static int fill_input(u16 timeout_ms)
{
    i16 r;

    if (!redirected)
        r = os_tty_read(inb, IN, timeout_ms);
    else if (source != NULL)
        r = source(inb, IN, timeout_ms);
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
        if (r && ev->type == SCR_EV_REPLY) {
            answer(ev);
            continue;
        }
        if (r) {
            scr_more = (u8)(inpos < inlen);
#ifndef GUS_DOS
            if (dec.long_keys && !(tc.keys & SCR_K_LONG)) {
                tc.keys |= SCR_K_LONG;
                scr_keys_are(0, SCR_K_LONG);
            }
#endif
            return 1;
        }
        scr_more = 0;

        /* The clock is read only where it matters: that takes as long as
         * painting some fifty cells. */
        wait = timeout_ms;
        esc = dec.len > 0;      /* an unfinished sequence */
        if (timed || (esc && timeout_ms != 0xFFFF && timeout_ms != 0)) {
            t = os_ticks();
            if (!timed)
                start = t;
            timed = 1;
            t -= start;
            wait = (u16)(t >= timeout_ms ? 0 : timeout_ms - t);
        }
        if (esc) {
            if (fresh)
                in_time = os_ticks();
            fresh = 0;
            t = os_ticks() - in_time;
            t = t >= esc_ms ? 0 : esc_ms - t;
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
        if (os_woke())
            return 0;           /* an unfinished sequence is kept, its time
                                 * runs on */
        if (esc && os_ticks() - in_time >= esc_ms) {
            if (scr_keydec_timeout(&dec, ev))
                return 1;
        } else if (timeout_ms == 0 ||
                   (timeout_ms != 0xFFFF &&
                    (!timed || os_ticks() - start >= timeout_ms))) {
            return 0;           /* or a signal came: no harm is done */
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

/* Sets the line as flow_mode says, and tc.keys. */
static void set_flow(void)
{
    int on = os_tty_flow(flow_mode == SCR_FLOW_ON ? OS_FLOW_ON :
                         flow_mode == SCR_FLOW_OFF || tc.tier == 2 ?
                         OS_FLOW_OFF : OS_FLOW_LINE);

    tc.keys = (u8)((tc.keys & ~SCR_K_FLOW) | (on ? SCR_K_FLOW : 0));
}

void scr_tty_flow(int mode)
{
    flow_mode = (u8)mode;
#ifndef GUS_DOS
    if (!redirected && tc.cols != 0) {
        set_flow();
        scr_keys_are(SCR_K_FLOW, (u8)(tc.keys & SCR_K_FLOW));
    }
#endif
}

/* xterm and its kind send Ctrl+I, Ctrl+M and the like in a long form if they
 * are asked to: by "modifyOtherKeys", or, where that is unknown, by the
 * keyboard protocol of kitty (flags 1 and 4, for the character with Shift).
 * Others pass over both. */
static int can_ask(const char *type)
{
    return strncmp(type, "xterm", 5) == 0 || strncmp(type, "tmux", 4) == 0;
}

/* Takes the buffers, or gives them back. */
static int have_bufs(void)
{
#ifdef GUS_DOS
    if (bufs == NULL)
        bufs = (Bufs *)mem_palloc(sizeof *bufs);
    return bufs != NULL;
#else
    return 1;
#endif
}

static void drop_bufs(void)
{
#ifdef GUS_DOS
    mem_pfree(bufs);
    bufs = NULL;
#endif
}

static int tty_open(ScrCaps *caps)
{
    const char *name;
    int r, w, h;

    if (!have_bufs())
        return GE_NOMEM;
    asked = 0;
    if (redirected) {
        tc = redir_caps;
    } else {
        r = os_tty_open();
        if (r != GE_OK) {
            drop_bufs();
            return r;
        }
        name = scr_tty_mute ? NULL : os_getenv("GUSTERM");
        if (name == NULL || !scr_tty_caps(name, &tc)) {
            name = os_tty_type();
            scr_tty_caps(name, &tc);
        }
        asked = (u8)(can_ask(name) && !scr_tty_mute);
        set_flow();
        esc_ms = (u16)(os_getenv("SSH_CONNECTION") != NULL ||
                       os_getenv("SSH_TTY") != NULL ? SCR_ESC_FAR_MS
                                                    : SCR_ESC_MS);
        os_tty_size(&w, &h);
        tc.cols = clamp_size(w);
        tc.rows = clamp_size(h);
        tc.baud = os_tty_baud();
    }
    /* A caller that redirects knows the set, unless it says CH_AUTO. */
    named = tc.charset;
    if (!redirected && (tc.seqs & (SQ_ASK | SQ_DEC)))
        named = (u8)(tc.seqs & SQ_ASK && os_tty_utf8() ? CH_UTF8 : CH_AUTO);
    probing = 0;
    tc.charset = wanted() != CH_AUTO ? wanted()
        : named != CH_AUTO ? named : CH_ASCII;
    told = caps;
    *caps = tc;
    memset(sgrs, 0, SGRS * sizeof(Sgr));
    linear = (u8)(!tc.line_draw && !tc.scroll_region);
    region = (u8)(tc.seqs & SQ_REGION);
    rtop = 0;
    rbot = tc.rows - 1;
    scr_see = (u8)(tc.colors ? SCR_SEE_COLOR : SCR_SEE_MONO);
    scr_insdel = tc.ins_del_char ? tty_insdel : NULL;
    scr_keydec_init(&dec, tc.tier);
    dec.console = (u8)((tc.keys & SCR_K_BARE) != 0);
    take_set(tc.charset);
    inpos = inlen = 0;
    outn = 0;
    cx = -1;
    if (scr_tty_mute)
        return GE_OK;
    if (tc.tier == 2)
        outs("\033[?1049h");
    if (asked)
        outs("\033[>4;2m\033[>5u");
    if (tc.mouse)
        outs("\033[?1002h\033[?1006h");
    outs("\033(B");
    return GE_OK;
}

static void tty_close(void)
{
    if (scr_tty_mute) {
        tty_flush();
        if (!redirected)
            os_tty_close();
        drop_bufs();
        tc.cols = 0;
        return;
    }
    if (asked)
        outs("\033[<u\033[>4m");
    if (tc.mouse)
        outs("\033[?1006l\033[?1002l");
    if (tc.line_draw)
        out(SI);
    if (tc.seqs & SQ_DEC && tc.charset == CH_LATIN1)
        outs("\033*<");         /* as its user has it */
    if (region)
        outs("\033[r");
    outs("\033[m\033[H\033[J\033[?7h");
    if (tc.hide_cursor)
        outs("\033[?25h");
    if (tc.tier == 2)
        outs("\033[?1049l");
    tty_flush();
    if (!redirected)
        os_tty_close();
    drop_bufs();
    tc.cols = 0;                /* closed */
}

const ScrDriver scr_drv_tty = {
    "tty", tty_open, tty_close, tty_put, tty_scroll, tty_clear, tty_cursor,
    tty_flush, tty_bell, tty_read
};
