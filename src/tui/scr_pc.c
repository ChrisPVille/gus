/* scr_pc.c -- the PC driver: text screen, BIOS keyboard and mouse. */
#include "gus.h"
#include "gusscr.h"
#include "gusos.h"
#include "scr_int.h"
#include <string.h>

#define CHUNK 64                /* cells translated at a time */

/* Code page 437 for the SG_* codes. */
static const u8 sg_437[32] = {
    0x20, 0xC4, 0xB3, 0xDA, 0xBF, 0xC0, 0xD9, 0xC3, 0xB4, 0xC2, 0xC1, 0xC5,
    0xCD, 0xBA, 0xC9, 0xBB, 0xC8, 0xBC,
    0xDB, 0xB1, 0x18, 0x19, 0x1B, 0x1A, 0x07, 0xFB, 0x04, 0xAF, 0x14, 0xF8,
    0xB0, 0x3F
};

static OsVideo vid;
static u8 pairs[2 * CHUNK];
static ScrMouse mouse;          /* last state reported */
static u8 pointer_on;           /* mouse pointer drawn at mouse.x, .y */
static int cur_x, cur_y, cur_shape;

/* ---- output ---- */

void scr_pc_cell(const ScrCell *c, int mono_card, u8 *pair)
{
    u8 a = c->color;

    pair[0] = c->ch < 32 ? sg_437[c->ch]
        : c->ch < 128 ? c->ch : scr_out[c->ch - 128];
    if (mono_card) {
        a = 0x07;
        if (c->mono & SCR_REVERSE)
            a = 0x70;
        else if (c->mono & SCR_UNDER)
            a = 0x01;
        if (c->mono & SCR_BOLD)
            a |= 0x08;
        if (c->mono & SCR_BLINK)
            a |= 0x80;
    }
    /* A color card cannot underline: what stands for another character is
     * magenta, light on dark grounds. */
    if (c->ch >= 128 && scr_marks && scr_stand_in(c->ch) == CH_MARKED)
        a = (u8)(mono_card ? a ^ (a & 0x70 ? 0x08 : 0x06)
                 : (a & 0xF0) | ((a & 0x70) == 0x70 || (a & 0x70) == 0x30
                                 ? 5 : 13));
    pair[1] = a;
}

static void p_put(int x, int y, const ScrCell *c, int n)
{
    int i, k;

    for (; n > 0; n -= k, x += k) {
        k = GUS_MIN(n, CHUNK);
        for (i = 0; i < k; i++, c++) {
            scr_pc_cell(c, vid.mono, pairs + 2 * i);
            if (pointer_on && y == mouse.y && x + i == mouse.x)
                pairs[2 * i + 1] ^= 0x77;
        }
        os_vid_put(x, y, pairs, (u16)k);
    }
}

static void p_clear(ScrAttr fill)
{
    ScrCell c;
    int x, y;

    scr_chars_pc();
    c.ch = ' ';
    c.mono = SCR_ATTR_MONO(fill);
    c.color = SCR_ATTR_COLOR(fill);
    for (y = 0; y < vid.rows; y++)
        for (x = 0; x < vid.cols; x++)
            p_put(x, y, &c, 1);
}

static void p_cursor(int x, int y, int shape)
{
    if (x == cur_x && y == cur_y && shape == cur_shape)
        return;
    os_vid_cursor(x, y, shape);
    cur_x = x;
    cur_y = y;
    cur_shape = shape;
}

static void p_flush(void)
{
}

static void p_bell(void)
{
    os_write(OS_STDOUT, "\a", 1);
}

/* Moves the mouse pointer, a cell with its colours inverted. */
static void draw_pointer(int x, int y)
{
    if (pointer_on) {
        pointer_on = 0;
        p_put(mouse.x, mouse.y, scr_shown(mouse.x, mouse.y), 1);
    }
    mouse.x = x;
    mouse.y = y;
    pointer_on = 1;
    p_put(x, y, scr_shown(x, y), 1);
}

/* ---- input ---- */

/* Key by scan code, for keys without a character; 0 = none. */
typedef struct ScanRange {
    u8 first, last;
    u16 key;                    /* of the first; the others follow */
} ScanRange;

static const ScanRange scans[] = {
    { 0x3B, 0x44, SK_F1 }, { 0x54, 0x5D, SK_SHIFT | SK_F1 },
    { 0x5E, 0x67, SK_CTRL | SK_F1 }, { 0x68, 0x71, SK_ALT | SK_F1 },
    { 0x85, 0x86, SK_F1 + 10 }, { 0x87, 0x88, SK_SHIFT | (SK_F1 + 10) },
    { 0x89, 0x8A, SK_CTRL | (SK_F1 + 10) },
    { 0x8B, 0x8C, SK_ALT | (SK_F1 + 10) },
    { 0x0F, 0x0F, SK_SHIFT | SK_TAB },
    { 0x47, 0x47, SK_HOME }, { 0x48, 0x48, SK_UP }, { 0x49, 0x49, SK_PGUP },
    { 0x4B, 0x4B, SK_LEFT }, { 0x4D, 0x4D, SK_RIGHT },
    { 0x4F, 0x4F, SK_END }, { 0x50, 0x50, SK_DOWN },
    { 0x51, 0x51, SK_PGDN }, { 0x52, 0x53, SK_INS },
    { 0x73, 0x74, SK_CTRL | SK_LEFT }, { 0x75, 0x75, SK_CTRL | SK_END },
    { 0x76, 0x76, SK_CTRL | SK_PGDN }, { 0x77, 0x77, SK_CTRL | SK_HOME },
    { 0x84, 0x84, SK_CTRL | SK_PGUP }, { 0x8D, 0x8D, SK_CTRL | SK_UP },
    { 0x91, 0x91, SK_CTRL | SK_DOWN }, { 0x92, 0x93, SK_CTRL | SK_INS },
    { 0x94, 0x94, SK_CTRL | SK_TAB },
    { 0x97, 0x97, SK_ALT | SK_HOME }, { 0x98, 0x98, SK_ALT | SK_UP },
    { 0x99, 0x99, SK_ALT | SK_PGUP }, { 0x9B, 0x9B, SK_ALT | SK_LEFT },
    { 0x9D, 0x9D, SK_ALT | SK_RIGHT }, { 0x9F, 0x9F, SK_ALT | SK_END },
    { 0xA0, 0xA0, SK_ALT | SK_DOWN }, { 0xA1, 0xA1, SK_ALT | SK_PGDN },
    { 0xA2, 0xA3, SK_ALT | SK_INS }, { 0xA5, 0xA5, SK_ALT | SK_TAB },
    { 0x01, 0x01, SK_ALT | SK_ESC }, { 0x0E, 0x0E, SK_ALT | SK_BKSP },
    { 0x1C, 0x1C, SK_ALT | SK_ENTER }, { 0xA6, 0xA6, SK_ALT | SK_ENTER }
};

/* Characters on the keys 0x10..0x35, for Alt combinations. */
static const char alt_chars[] =
    "qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./";
static const char alt_digits[] = "1234567890-=";    /* 0x78..0x83 */
/* The same with Shift, which the BIOS does not tell apart. A letter stays. */
static const char shift_chars[] =
    "qwertyuiop{}\0\0asdfghjkl:\"~\0|zxcvbnm<>?";
static const char shift_digits[] = "!@#$%^&*()_+";

u16 scr_pc_key(u16 bios, u8 shift)
{
    u8 scan = (u8)(bios >> 8), c = (u8)bios;
    u16 i, k = 0;

    if (c == 0 || (c == 0xE0 && scan != 0)) {
        for (i = 0; i < GUS_COUNT(scans); i++)
            if (scan >= scans[i].first && scan <= scans[i].last)
                k = (u16)(scans[i].key + (scan - scans[i].first));
        if (k != 0) {
            if (shift & 3)
                k |= SK_SHIFT;
            if (shift & 4)
                k |= SK_CTRL;
            if (shift & 8)
                k |= SK_ALT;
            return k;
        }
        if (scan >= 0x10 && scan <= 0x35)
            k = (u8)(shift & 3 ? shift_chars : alt_chars)[scan - 0x10];
        else if (scan >= 0x78 && scan <= 0x83)
            k = (u8)(shift & 3 ? shift_digits : alt_digits)[scan - 0x78];
        return (u16)(k ? SK_ALT | k : 0);
    }
    switch (c) {
    /* Ctrl+H, Ctrl+I and Ctrl+M have the scan codes of their letters. */
    case 8:
        return scan == 0x23 ? SK_CTRL | 'H' : SK_BKSP;
    case 9:
        return scan == 0x17 ? SK_CTRL | 'I' : SK_TAB;
    case 10:                    /* Ctrl+Enter, unless it is Ctrl+J */
        return scan == 0x24 ? SK_CTRL | 'J' : SK_CTRL | SK_ENTER;
    case 13:
        return scan == 0x32 ? SK_CTRL | 'M' : SK_ENTER;
    case ' ':
        return shift & 4 && !(shift & 8) ? SK_CTRL | ' ' : ' ';
    case 27:
        return SK_ESC;
    case 127:
        return SK_CTRL | SK_BKSP;
    case 255:                   /* the no-break space of all code pages */
        return 0xA0;
    }
    if (c >= 128) {             /* what the screen shows as this code */
        for (i = 0; i < 128; i++)
            if (scr_out[i] == c)
                return (u16)(i + 128);
        return 0;
    }
    return (u16)(c < 32 ? SK_CTRL | (c + 64) : c);
}

int scr_pc_mouse(ScrMouse *last, const ScrMouse *now, ScrEvent *ev)
{
    int diff = last->buttons ^ now->buttons, bit;
    int moved = last->x != now->x || last->y != now->y;

    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_MOUSE;
    ev->x = (i16)now->x;
    ev->y = (i16)now->y;
    last->x = now->x;
    last->y = now->y;
    if (diff != 0) {
        bit = diff & 1 ? 1 : 2;
        ev->button = (u8)bit;
        ev->mouse = (u8)(now->buttons & bit ? SM_PRESS : SM_RELEASE);
        last->buttons ^= bit;
        return 1;
    }
    if (moved && now->buttons != 0) {
        ev->button = (u8)(now->buttons & 1 ? 1 : 2);
        ev->mouse = SM_MOVE;
        return 1;
    }
    return 0;
}

/* Polls the mouse, moves the pointer and reports a change. */
static int poll_mouse(ScrEvent *ev)
{
    ScrMouse now, was = mouse;
    int r;

    if (!vid.has_mouse || !os_mouse_get(&now.x, &now.y, &now.buttons))
        return 0;
    now.buttons &= 3;
    if (now.x < 0 || now.x >= vid.cols || now.y < 0 || now.y >= vid.rows)
        return 0;
    if (now.x != was.x || now.y != was.y)
        draw_pointer(now.x, now.y);
    r = scr_pc_mouse(&was, &now, ev);
    mouse.buttons = was.buttons;
    return r;
}

static int p_read(ScrEvent *ev, u16 timeout_ms)
{
    u32 start = os_ticks();
    u16 bios, key;
    int lost;

    for (;;) {
        /* With a mouse to watch, only look at the keyboard. */
        bios = os_kbd_read((u16)(vid.has_mouse ? 0 : timeout_ms));
        if (bios != 0) {
            key = scr_pc_key(bios, os_kbd_shift());
            lost = (u8)bios >= 128 && ((u8)bios != 0xE0 || bios < 0x100);
            if (key != 0 || lost) {
                memset(ev, 0, sizeof *ev);
                ev->type = (u8)(key != 0 ? SCR_EV_KEY : SCR_EV_NOCHAR);
                if (key == 0) {     /* one that GUS has not: its number */
                    key = scr_pc_other((u8)bios);
                    ev->x = (i16)-(key == 0);
                }
                ev->key = key;
                return 1;
            }
        } else if (poll_mouse(ev)) {
            return 1;
        }
        if (timeout_ms != 0xFFFF && os_ticks() - start >= timeout_ms)
            return 0;
        if (vid.has_mouse && bios == 0)
            os_sleep(1);
    }
}

/* ---- opening ---- */

static int p_open(ScrCaps *caps)
{
    int r = os_vid_open(&vid);

    if (r != GE_OK)
        return r;
    caps->cols = vid.cols;
    caps->rows = vid.rows;
    caps->tier = 2;
    caps->colors = (u8)(vid.mono ? 0 : 16);
    caps->line_draw = 1;
    caps->hide_cursor = 1;
    caps->mouse = vid.has_mouse;
    caps->pc_keys = 1;
    caps->keys = SCR_K_LONG;
    memset(&mouse, 0, sizeof mouse);
    if (vid.has_mouse)
        os_mouse_get(&mouse.x, &mouse.y, &mouse.buttons);
    pointer_on = 0;
    cur_shape = -1;
    return GE_OK;
}

/* scroll is NULL: writing to video memory is as fast as moving it, so the
 * engine repaints. */
const ScrDriver scr_drv_pc = {
    "pc", p_open, os_vid_close, p_put, NULL, p_clear, p_cursor, p_flush,
    p_bell, p_read
};
