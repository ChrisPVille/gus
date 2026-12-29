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
/* Inserts *ins at (x, y), moving the rest of the row right, or with NULL
 * deletes the character there, moving the rest left. NULL if it cannot. */
extern void (*scr_insdel)(int x, int y, const ScrCell *ins);
/* Set by a driver that has more input at hand: the next read will most
 * likely not wait. */
extern u8 scr_more;
extern u32 scr_nbytes;      /* bytes sent, counted by the driver */

/* On a serial terminal: 1 if the cell looks like one just erased. */
#define SCR_BLANK(c) ((c)->ch == ' ' && !(scr_see == SCR_SEE_MONO ? \
    ((c)->mono & (SCR_UNDER | SCR_REVERSE)) : ((c)->color & 0x70)))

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
