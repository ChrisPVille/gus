/* scr_key.c -- decodes terminal input into key and mouse events.
 *
 * The decoder's buffer holds the start of an unfinished sequence, or bytes
 * of an abandoned one that are still to be reported as keys. A zero byte at
 * its start (never stored otherwise) means that the rest of an over-long
 * sequence is being skipped.
 */
#include "gus.h"
#include "gusscr.h"
#include "guschar.h"
#include "guscore.h"
#include <string.h>

#define ESC 27

/* Keys by the number in CSI n ~ (0 = none). */
static const u16 tilde_keys[] = {
    0, SK_HOME, SK_INS, SK_DEL, SK_END, SK_PGUP, SK_PGDN, SK_HOME, SK_END,
    0, 0, SK_F1, SK_F1 + 1, SK_F1 + 2, SK_F1 + 3, SK_F1 + 4,
    0, SK_F1 + 5, SK_F1 + 6, SK_F1 + 7, SK_F1 + 8, SK_F10,
    0, SK_F1 + 10, SK_F12
};

void scr_keydec_init(ScrKeyDec *d, int tier)
{
    memset(d, 0, sizeof *d);
    d->tier = (u8)tier;
}

static void set_key(ScrEvent *ev, u16 key)
{
    if (key) {
        ev->type = SCR_EV_KEY;
        ev->key = key;
    }
}

/* Key code of a byte that is not part of a sequence. */
static u16 plain_key(u8 c)
{
    switch (c) {
    case 8:
    case 127:
        return SK_BKSP;
    case 9:
        return SK_TAB;
    case 13:
        return SK_ENTER;
    case ESC:
        return SK_ESC;
    }
    return (u16)(c < 32 ? SK_CTRL | (c + 64) : c);
}

/* Modifier flags of an xterm modifier parameter (1 = none). */
static u16 modifiers(u16 m)
{
    u16 k = 0;

    if (m < 2 || m > 256)
        return 0;
    m--;                        /* 16 and more: Super, CapsLock, NumLock */
    if (m & 1)
        k |= SK_SHIFT;
    if (m & 2)
        k |= SK_ALT;
    if (m & 4)
        k |= SK_CTRL;
    return k;
}

/* PF1..PF4, which are F1..F4 on a PC-style terminal. */
static u16 pf_key(int tier, u8 final)
{
    return (u16)((tier >= 2 ? SK_F1 : SK_PF1) + (final - 'P'));
}

/* Cursor keys, common to CSI and SS3 sequences. */
static u16 cursor_key(u8 final)
{
    switch (final) {
    case 'A':
        return SK_UP;
    case 'B':
        return SK_DOWN;
    case 'C':
        return SK_RIGHT;
    case 'D':
        return SK_LEFT;
    case 'H':
        return SK_HOME;
    case 'F':
        return SK_END;
    /* rxvt */
    case 'a':
        return SK_UP;
    case 'b':
        return SK_DOWN;
    case 'c':
        return SK_RIGHT;
    case 'd':
        return SK_LEFT;
    }
    return 0;
}

/* Reads up to 3 numbers separated by ';'. */
static void numbers(const u8 *s, const u8 *end, u16 *p)
{
    int i = 0;

    p[0] = p[1] = p[2] = 0;
    for (; s < end; s++) {
        if (*s == ';') {
            if (++i == 3)
                return;
        } else if (*s >= '0' && *s <= '9' && p[i] < 6000) {
            p[i] = (u16)(p[i] * 10 + (*s - '0'));
        }
    }
}

/* Mouse report: button code as in the xterm protocols, 1-based cell. */
static void set_mouse(ScrEvent *ev, u16 code, u16 x, u16 y, int release)
{
    static const u8 button[4] = { 1, 3, 2, 0 };

    if (x == 0 || y == 0)
        return;
    ev->x = (i16)(x - 1);
    ev->y = (i16)(y - 1);
    ev->key = modifiers((u16)(1 + ((code >> 2) & 7)));
    if (code & 64) {
        if ((code & 3) > 1)
            return;             /* horizontal wheel */
        ev->mouse = (u8)(code & 1 ? SM_WHEEL_DOWN : SM_WHEEL_UP);
    } else {
        ev->button = button[code & 3];
        if (code & 32)
            ev->mouse = SM_MOVE;
        else
            ev->mouse = (u8)(release ? SM_RELEASE : SM_PRESS);
        if (ev->mouse == SM_MOVE && ev->button == 0)
            return;             /* moved with no button down */
    }
    ev->type = SCR_EV_MOUSE;
}

/* A character that GUS has, or the news that it has none for it. */
static void set_char(ScrEvent *ev, u8 c, u32 u)
{
    if (c >= 128 && ch_has(CH_UTF8, c)) {
        set_key(ev, c);
        return;
    }
    ev->type = SCR_EV_NOCHAR;
    ev->key = (u16)u;
    ev->x = (i16)(u >> 16);
}

/* 1 if this begins an accent that belongs to the letter before it: U+0300 to
 * U+036F. Some systems send pasted text so. */
#define ACCENT(c) (((c) & 0xFE) == 0xCC)

/* The character that a letter and the accent u make; 0 if GUS has none. */
static u8 joined(u8 letter, u32 u)
{
    static const u8 accents[] = {
        0x00, '`', 0x01, '\'', 0x02, '^', 0x03, '~', 0x08, '"', 0x0A, '*',
        0x0C, '<', 0x27, ','
    };
    u16 i;

    for (i = 0; i < sizeof accents; i += 2)
        if (u == 0x300UL + accents[i])
            return ch_compose(letter, accents[i + 1]);
    return 0;
}

/* Bytes above 127 at b[0], or a letter and the start of an accent. As
 * parse(). */
static int high(const ScrKeyDec *d, int expired, ScrEvent *ev)
{
    const u8 *b = d->buf;
    const int at = b[0] < 128;
    u32 u = 0;
    u8 c;
    int r;

    if (d->set != CH_UTF8) {
        /* 128 to 159 are control characters of a terminal. */
        set_char(ev, (u8)(b[0] >= 160 ? ch_back(d->set, b[0]) : 0), 0);
        return 1;
    }
    r = ch_get_utf8(b + at, d->len - at, &u);
    if (r == 0 && !expired)
        return 0;
    if (at) {
        c = r > 0 ? joined(b[0], u) : 0;
        if (c != 0) {
            set_key(ev, c);
            return 1 + r;
        }
        set_key(ev, b[0]);
        return 1;
    }
    /* Of a broken one the first byte tells, the others are passed over. */
    if (r > 0 || b[0] >= 0xC0)
        set_char(ev, (u8)(r > 0 ? ch_from_unicode(u) : 0), u);
    return r > 0 ? r : 1;
}

/* A key in the long form: its character, what that is with Shift (0: not
 * told) and the modifiers. What a terminal without the long form sends for the
 * key is what it is here, as far as that is a key of its own. */
static u16 long_key(u16 c, u16 shifted, u16 m)
{
    static const u16 pad[] = {  /* 57409.., the keypad */
        '.', '/', '*', '-', '+', SK_KP_ENTER, '=', ',', SK_LEFT, SK_RIGHT,
        SK_UP, SK_DOWN, SK_PGUP, SK_PGDN, SK_HOME, SK_END, SK_INS, SK_DEL
    };

    if (c == ESC)
        return (u16)(SK_ESC | (m & SK_ALT));
    if (c == 8 || c == 9 || c == 13 || c == 127)
        return (u16)(plain_key((u8)c) | m);
    if (c >= 57399U && c < 57409U)
        return (u16)(c - 57399U + '0');
    if (c >= 57409U && c < 57409U + GUS_COUNT(pad))
        return (u16)(pad[c - 57409U] | (pad[c - 57409U] < 0x100 ? 0 : m));
    if (shifted >= 128)
        shifted = ch_from_unicode(shifted);
    if (c >= 128)
        c = ch_from_unicode(c);
    if (c < 32)
        return 0;
    if (m & SK_SHIFT) {
        if (shifted >= 32)
            c = shifted;
        else if (c >= 'a' && c <= 'z')
            c = (u16)(c - ('a' - 'A'));
        m &= (u16)~SK_SHIFT;
    }
    if (!(m & SK_CTRL))
        return (u16)(c | m);
    if (c >= 'a' && c <= 'z')
        c = (u16)(c - ('a' - 'A'));
    else if (c == '2' || c == '@')
        c = ' ';
    else if (c >= '4' && c <= '6')
        c = (u16)('\\' + (c - '4'));
    else if (c == '7' || c == '/' || c == '-')
        c = '_';
    else if (c == '3' || c == '[')
        return SK_ESC;
    else if (c == '8' || c == '?')
        return SK_BKSP;
    return (u16)(c == ' ' || (c >= 'A' && c <= '_') ? c | m : 0);
}

/* The number at s, which may be that of any character. */
static u32 char_number(const u8 *s, const u8 *end)
{
    u32 u = 0;

    for (; s < end && *s >= '0' && *s <= '9' && u < 0x110000UL; s++)
        u = u * 10 + (u32)(*s - '0');
    return u;
}

/* A key in the long form that gave none: one for a character that GUS has not,
 * if it is no command and not one of the keys that have numbers in the private
 * area of Unicode. */
static void no_long_key(ScrEvent *ev, u32 u, u16 m)
{
    if (ev->type == SCR_EV_NONE && u >= 160 && u < 0x110000UL &&
        !(m & (SK_CTRL | SK_ALT)) && (u < 0xE000UL || u >= 0xF900UL))
        set_char(ev, 0, u);
}

/* CSI code:shifted:base ; modifiers:event ; text u */
static void csi_u(const u8 *s, const u8 *end, ScrEvent *ev)
{
    u16 p[3], shifted = 0, m;
    const u8 *q;
    u8 plain[16];
    u32 u = char_number(s, end);
    int n = 0, skip = 0, field = 0;

    for (q = s; q < end; q++) {
        if (*q == ':') {
            if (field == 0 && skip == 0) {
                numbers(q + 1, end, p);
                shifted = p[0];
            }
            skip = 1;
        } else if (*q == ';') {
            skip = 0;
            field++;
        }
        if (!skip && n < (int)sizeof plain)
            plain[n++] = *q;
    }
    numbers(plain, plain + n, p);
    m = modifiers(p[1]);
    if (u < 0x10000UL)
        set_key(ev, long_key((u16)u, shifted, m));
    for (q = s; q < end && *q != ':' && *q != ';'; q++)
        ;
    if ((m & SK_SHIFT) && q < end && *q == ':' && shifted != 0)
        u = char_number(q + 1, end);
    no_long_key(ev, u, m);
}

/* A complete CSI sequence: s[0..n) follows ESC [, the last byte is final. */
static void csi_event(ScrKeyDec *d, const u8 *s, int n, ScrEvent *ev)
{
    const int tier = d->tier;
    u8 final = s[n - 1];
    u16 p[3];
    u16 k = 0, m;
    u32 u;
    int i;

    if (s[0] == '<') {
        if (final == 'M' || final == 'm') {
            numbers(s + 1, s + n - 1, p);
            set_mouse(ev, p[0], p[1], p[2], final == 'm');
        }
        return;
    }
    if (s[0] == '?' && (final == 'c' || final == ';')) {    /* what it is */
        numbers(s + 1, s + n - 1, p);
        ev->type = SCR_EV_REPLY;
        ev->key = 'c';
        ev->x = (i16)p[0];
        return;
    }
    if (s[0] > '<' && s[0] <= '?')
        return;                 /* the terminal describing itself */
    numbers(s, s + n - 1, p);
    if (final == 'R' && p[0] > 1) {     /* where its cursor is */
        ev->type = SCR_EV_REPLY;
        ev->key = final;
        ev->x = (i16)p[0];
        ev->y = (i16)p[1];
        return;
    }
    m = modifiers(p[1]);
    switch (final) {
    case '^':                   /* rxvt: Ctrl, Ctrl+Shift, Shift */
        m = SK_CTRL;
        break;
    case '@':
        m = SK_CTRL | SK_SHIFT;
        break;
    case '$':
        m = SK_SHIFT;
        break;
    case '~':
        if (p[0] != 27)
            break;
        d->long_keys = 1;
        for (i = n - 1; i > 0 && s[i - 1] != ';'; i--)
            ;
        u = char_number(s + i, s + n - 1);
        if (u < 0x10000UL)
            set_key(ev, long_key((u16)u, 0, m));
        no_long_key(ev, u, m);
        return;
    case 'u':
        d->long_keys = 1;
        csi_u(s, s + n - 1, ev);
        return;
    case 'Z':
        set_key(ev, SK_SHIFT | SK_TAB);
        return;
    case 'P':
    case 'Q':
    case 'R':
    case 'S':
        set_key(ev, (u16)(pf_key(tier, final) | m));
        return;
    default:
        k = cursor_key(final);
        if (final >= 'a')
            m = SK_SHIFT;
        if (k)
            set_key(ev, (u16)(k | m));
        return;
    }
    if (tier == 1 && p[0] == 23)
        k = SK_ESC;             /* where a VT220 has it: F11 */
    else if (p[0] < GUS_COUNT(tilde_keys))
        k = tilde_keys[p[0]];
    else if (tier == 1 && p[0] == 28)
        k = SK_F1;              /* VT220 Help */
    else if (tier == 1 && p[0] == 29)
        k = SK_F10;             /* VT220 Do */
    if (k)
        set_key(ev, (u16)(k | m));
}

/* A complete SS3 sequence, laid out as for csi_event(). */
static void ss3_event(int tier, const u8 *s, int n, ScrEvent *ev)
{
    u8 final = s[n - 1];
    u16 p[3];
    u16 k, m;

    numbers(s, s + n - 1, p);
    m = modifiers(p[1] ? p[1] : p[0]);
    if (final >= 'P' && final <= 'S')
        k = pf_key(tier, final);
    else if (final == 'M')
        k = SK_KP_ENTER;
    else if (final >= 'j' && final <= 'y')
        k = (u16)(final - 'p' + '0');   /* keypad: * + , - . / 0..9 */
    else if (final == 'X')
        k = '=';
    else {
        k = cursor_key(final);
        if (final >= 'a')
            m = SK_CTRL;
    }
    if (k)
        set_key(ev, (u16)(k | m));
}

/* Examines the sequence at the start of the buffer. Returns the number of
 * bytes dealt with, with *ev filled if they make an event; 0 if more are
 * needed. With `expired`, no more will come. */
static int parse(ScrKeyDec *d, int expired, ScrEvent *ev)
{
    u8 *b = d->buf;
    int n = d->len, i, csi;
    u8 c;

    if (b[0] == 0) {            /* skipping */
        if (n < 2)
            return expired;
        if (b[1] < 32 || b[1] >= 127)
            return 1;
        if (b[1] >= 64)
            return 2;
        b[1] = 0;
        return 1;
    }
    if (b[0] >= 128 || (n > 1 && d->set == CH_UTF8 && ACCENT(b[1]) &&
                        gus_isalpha(b[0])))
        return high(d, expired, ev);
    if (b[0] != ESC) {
        set_key(ev, plain_key(b[0]));
        return 1;
    }
    if (n == 1 || b[1] == ESC || b[1] >= 128) {
        if (n == 1 && !expired)
            return 0;
        set_key(ev, SK_ESC);
        return 1;
    }
    c = b[1];
    csi = c == '[';
    if (!csi && c != 'O') {
        if (c == 9 && d->console)
            set_key(ev, SK_SHIFT | SK_TAB);
        else
            set_key(ev, (u16)(SK_ALT | plain_key(c)));
        return 2;
    }

    if (csi && n > 2 && b[2] == '[') {          /* Linux console F1..F5 */
        if (n > 3) {
            if (b[3] >= 'A' && b[3] <= 'E')
                set_key(ev, (u16)(SK_F1 + (b[3] - 'A')));
            return 4;
        }
    } else if (csi && n > 2 && b[2] == 'M' && d->tier >= 2) {
        if (n >= 6) {                           /* old mouse report */
            i = b[3] - 32;
            set_mouse(ev, (u16)((i & 3) == 3 && !(i & 32) ? i & ~3 : i),
                      (u16)(b[4] - 32), (u16)(b[5] - 32), (i & 3) == 3);
            return 6;
        }
        if (expired)
            return n;
    } else {
        for (i = 2; i < n; i++) {
            c = b[i];
            if (c < 32 || c >= 127)
                return i;                       /* broken off */
            if (c >= 64 || (csi && c == '$')) {
                if (csi)
                    csi_event(d, b + 2, i - 1, ev);
                else
                    ss3_event(d->tier, b + 2, i - 1, ev);
                return i + 1;
            }
            if (!csi && c != ';' && (c < '0' || c > '9'))
                break;                          /* Alt+O and a character */
        }
        if (n == (int)sizeof d->buf) {
            if (b[2] == '?') {
                b[n - 1] = ';';     /* long, but the beginning is enough */
                csi_event(d, b + 2, n - 2, ev);
            }
            b[n - 1] = 0;
            return n - 1;
        }
        if (n > 2 && b[2] == '<' && expired)
            return n;                           /* half a mouse report */
        if (i < n)
            expired = 1;
    }
    if (!expired)
        return 0;
    set_key(ev, (u16)(SK_ALT | b[1]));
    return 2;
}

/* Takes events or rubbish off the start of the buffer. Returns 1 with *ev,
 * or 0 when nothing complete is left. */
static int drain(ScrKeyDec *d, int expired, ScrEvent *ev)
{
    int n;

    memset(ev, 0, sizeof *ev);
    while (d->len > 0) {
        n = parse(d, expired, ev);
        if (n == 0)
            return 0;
        d->len = (u8)(d->len - n);
        memmove(d->buf, d->buf + n, d->len);
        if (ev->type != SCR_EV_NONE)
            return 1;
    }
    return 0;
}

int scr_keydec_feed(ScrKeyDec *d, const u8 *bytes, u16 n, u16 *used,
                    ScrEvent *ev)
{
    u16 i = 0;
    int r;
    u8 c;

    for (;;) {
        /* A letter waits if an accent for it comes with it. */
        r = i < n && ACCENT(bytes[i]) && d->set == CH_UTF8 && d->len == 1 &&
            gus_isalpha(d->buf[0]) ? 0 : drain(d, 0, ev);
        if (r != 0 || i >= n)
            break;
        c = bytes[i++];
        /* Byte 0 is Ctrl+Space where there is no bad line. */
        if (c != 0) {
            d->buf[d->len++] = c;
        } else if (d->tier == 2 && d->len == 0) {
            set_key(ev, SK_CTRL | ' ');
            r = 1;
            break;
        }
    }
    *used = i;
    return r;
}

int scr_keydec_timeout(ScrKeyDec *d, ScrEvent *ev)
{
    return drain(d, 1, ev);
}
