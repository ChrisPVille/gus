/* scr_int.h -- private to the screen engine, its drivers and their tests. */
#ifndef SCR_INT_H
#define SCR_INT_H

#include "gusscr.h"

#define SCR_ATTR_DEF SCR_ATTR(0x07, 0)  /* the terminal's own rendition */

/* What a driver tells the engine beyond ScrDriver. Set by its open(),
 * cleared by the engine on shutdown. */
#define SCR_SEE_ALL 0       /* every attribute change matters */
#define SCR_SEE_MONO 1      /* only the mono flags are visible (serial) */
#define SCR_SEE_COLOR 2     /* only the colour byte is visible (serial) */
extern u8 scr_see;
/* Inserts the n cells at ins at (x, y), moving the rest of the row right, or
 * with NULL deletes n characters there, moving the rest left. NULL if it
 * cannot. */
extern void (*scr_insdel)(int x, int y, const ScrCell *ins, int n);
/* Set by a driver that has more input at hand: the next read will most
 * likely not wait. */
extern u8 scr_more;
#ifndef GUS_DOS
/* Changes SCR_K_* of scr_caps(): a driver learned more about the keyboard. */
void scr_keys_are(u8 clear, u8 set);
#endif
/* The cursor's shape as scr_cursor() set it; 0: hidden, where the terminal
 * can. */
extern int scr_shape;
extern u32 scr_nbytes;      /* bytes sent, counted by the driver */

/* On a serial terminal: 1 if the cell looks like one just erased. */
#define SCR_BLANK(c) ((c)->ch == ' ' && !(scr_see == SCR_SEE_MONO ? \
    ((c)->mono & (SCR_UNDER | SCR_REVERSE)) : ((c)->color & 0xF0)))

/* For cells of the same character in different attributes: 1 if the
 * terminal cannot tell. */
int scr_alike(const ScrCell *a, const ScrCell *b);
/* 1 if two cells look the same. */
#define SCR_SAME(a, b) ((a)->ch == (b)->ch && (((a)->mono == (b)->mono && \
    (a)->color == (b)->color) || scr_alike(a, b)))

/* ---- characters above 127 (scr_chars.c) ---- */
/* For each character from 128 on what is sent for it, in the codes of the
 * screen's set (of CH_UTF8: itself). 32..126 is a stand-in. Filled by the
 * driver when it opens; here since painting must not load an overlay. */
extern u8 scr_out[128];
extern u8 scr_charset;      /* the setting: CH_*, CH_AUTO = find out */
extern u8 scr_marks;        /* stand-ins are marked: underlined, or a colour */
/* What c (from 128 on) is on the screen: itself, a stand-in that misleads
 * nobody (straight quotes, a hyphen for a dash, a blank), or one to be marked. */
#define CH_REAL 0
#define CH_PLAIN 1
#define CH_MARKED 2
int scr_stand_in(u8 c);
/* The character that the cursor is on, 0 if it is hidden. */
u8 scr_at_cursor(void);
/* Fills the table for a set. */
void scr_chars_fill(int set);
void scr_chars_pc(void);
u16 scr_pc_other(u8 k);         /* the number of a key that GUS has no character for */
/* For scr_chars_fill(): ASCII with the four signs of the graphics set of a
 * VT100. scr_dec_sign() has their codes there, with the upper bit set. */
#define CH_VT100 0x80
u8 scr_dec_sign(u8 c);
/* Brings the terminal up to date and sends again what is above 127, as the
 * table has changed. */
void scr_chars_again(void);

/* ---- between scr_core.c and scr_move.c ---- */
/* Rows of the virtual screen, and of what the terminal shows. */
extern ScrCell **scr_vrow, **scr_srow;
/* The cells of r were moved left by n (n = 0: none were). */
typedef struct ScrShift {
    ScrRect r;
    i16 n;
} ScrShift;
extern ScrShift scr_shift;
/* Moves a part of row y on the terminal sideways if that saves repainting
 * most of *lo..hi. Returns 1 if it did; the row then differs from *lo on. */
int scr_shift_row(int y, int *lo, int hi);
/* Looks whether rows between y0 and y1 are what the terminal shows some rows
 * further. Returns by how many rows *top..*bot should be scrolled up, or 0 if
 * that would not save much. */
int scr_find_scroll(int y0, int y1, int *top, int *bot);

/* The cell the terminal shows, as far as the engine knows. */
const ScrCell *scr_shown(int x, int y);

/* ASCII look-alikes of the SG_* codes, by code. */
extern const char scr_sg_ascii[32];
/* The SG_* code (or plain character) a DEC special graphics byte 0x5F..0x7E
 * is stored as. */
u8 scr_dec_to_sg(u8 c);
/* The character a serial terminal with these capabilities ends up showing
 * for a cell character: itself, another SG_* code or an ASCII stand-in. */
u8 scr_tty_shows(u8 ch, const ScrCaps *caps);
/* Capabilities for a terminal type name (80x24, baud 0); 0 if the name is
 * not known (then those of a vt100). */
int scr_tty_caps(const char *name, ScrCaps *caps);

/* ---- linear mode: between scr_tty.c, scr_lin.c and tui_lin.c ---- */
/* While set, scr_drv_tty only reads, and writes what scr_tty_raw() is given. */
extern u8 scr_tty_mute;
void scr_tty_raw(const u8 *s, u16 n);
void scr_tty_char(u8 ch);   /* one from 128 on */
/* Adds text, goes back n characters, begins a new line. */
void scr_lin_text(const char *s, int n);
void scr_lin_back(int n);
void scr_lin_newline(void);

/* Where the memory driver's cursor is. */
void scr_mem_cursor(int *x, int *y, int *shape);

/* PC driver translations: a BIOS key with the shift flags to a key code (0
 * = nothing to report), a cell to character and attribute bytes. */
u16 scr_pc_key(u16 bios, u8 shift);
void scr_pc_cell(const ScrCell *c, int mono_card, u8 *pair);
/* Compares a mouse state with the last one and reports one change; returns
 * 0 if there is none (left). buttons: bit 0 left, bit 1 right. */
typedef struct ScrMouse {
    int x, y, buttons;
} ScrMouse;
int scr_pc_mouse(ScrMouse *last, const ScrMouse *now, ScrEvent *ev);

#endif
