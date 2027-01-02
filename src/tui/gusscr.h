/* gusscr.h -- ICD-3 part 1: the screen engine, terminal drivers, keyboard
 * decoding and the virtual terminal (TK-1, TK-4, TK-5, TK-8, TK-16).
 *
 * Everything above this layer draws into a VIRTUAL SCREEN of cells and
 * calls scr_flush(). The engine compares the virtual screen with what the
 * terminal shows and sends the smallest update it can through the active
 * DRIVER. Drivers: a VT100-family serial terminal (T0/T1/T2 by capability),
 * the PC text screen (DOS, T2), and a memory driver for tests.
 */
#ifndef GUSSCR_H
#define GUSSCR_H

#include "gus.h"

/* ---- cells ---- */
typedef struct ScrCell {
    u8 ch;      /* character of GUS (guschar.h), or 1..31: SG_* */
    u8 mono;    /* SCR_* flags: what a monochrome terminal shows */
    u8 color;   /* PC attribute byte: background << 4 | foreground */
} ScrCell;

/* An attribute as passed to the drawing calls: colour byte and flags. */
typedef u16 ScrAttr;
#define SCR_ATTR(color, mono) ((ScrAttr)(((u16)(color) << 8) | (mono)))
#define SCR_ATTR_COLOR(a) ((u8)((a) >> 8))
#define SCR_ATTR_MONO(a) ((u8)(a))

#define SCR_BOLD 0x01
#define SCR_UNDER 0x02
#define SCR_REVERSE 0x04
#define SCR_BLINK 0x08

/* Colours for the PC attribute byte (foreground 0..15, background 0..7). */
#define SC_BLACK 0
#define SC_BLUE 1
#define SC_GREEN 2
#define SC_CYAN 3
#define SC_RED 4
#define SC_MAGENTA 5
#define SC_BROWN 6
#define SC_LGRAY 7
#define SC_DGRAY 8
#define SC_LBLUE 9
#define SC_LGREEN 10
#define SC_LCYAN 11
#define SC_LRED 12
#define SC_LMAGENTA 13
#define SC_YELLOW 14
#define SC_WHITE 15
#define SC_PAIR(fg, bg) ((u8)(((bg) << 4) | (fg)))
/* Added to a pair on a terminal with colours that can underline (SQ_UNDER). Not for
 * a PC, where it is the bit that blinks. */
#define SC_UNDER 0x80

/* Semigraphic characters, codes 1..31. Drivers map them: DEC special
 * graphics on a VT100, code page 437 on a PC, ASCII (+ - | # etc.) on a
 * terminal without line drawing or in plain mode. Double-line codes fall
 * back to single lines where the terminal has none. SG_BLOCK is a blank in
 * reverse on a serial terminal with colours. */
#define SG_HLINE 1
#define SG_VLINE 2
#define SG_ULCORNER 3
#define SG_URCORNER 4
#define SG_LLCORNER 5
#define SG_LRCORNER 6
#define SG_LTEE 7       /* |- */
#define SG_RTEE 8       /* -| */
#define SG_TTEE 9       /* T  */
#define SG_BTEE 10      /* upside-down T */
#define SG_CROSS 11
#define SG_DHLINE 12    /* double lines */
#define SG_DVLINE 13
#define SG_DULCORNER 14
#define SG_DURCORNER 15
#define SG_DLLCORNER 16
#define SG_DLRCORNER 17
#define SG_BLOCK 18     /* solid block */
#define SG_SHADE 19     /* medium shade (scroll bar track, shadows) */
#define SG_UP 20        /* arrows */
#define SG_DOWN 21
#define SG_LEFT 22
#define SG_RIGHT 23
#define SG_BULLET 24
#define SG_CHECK 25     /* check mark */
#define SG_DIAMOND 26
#define SG_ELLIPSIS 27  /* text continues */
#define SG_PARA 28      /* paragraph mark shown on screen */
#define SG_DEGREE 29
#define SG_LSHADE 30    /* light shade */
#define SG_MAX 31

/* ---- capabilities ---- */
typedef struct ScrCaps {
    u8 cols, rows;
    u8 tier;            /* 0 = VT100, 1 = VT220/ANSI colour, 2 = PC/xterm */
    u8 colors;          /* 0 (monochrome), 8 or 16 */
    u8 line_draw;       /* has semigraphics */
    u8 scroll_region;   /* can scroll a band of full-width rows */
    u8 ins_del_char;    /* can insert/delete characters in a row (VT102+) */
    u8 hide_cursor;
    u8 mouse;
    u8 pc_keys;         /* sends the full CUA key set (F-keys, Alt, ...) */
    u32 baud;           /* 0 = no limit (PC screen, pty) */
    u8 seqs;            /* SQ_*: what else a serial terminal understands */
    u8 keys;            /* SCR_K_*: what its keyboard can and cannot send */
    u8 charset;         /* CH_* (guschar.h): what it has beyond ASCII; CH_AUTO
                         * for the serial driver: it asks the terminal */
} ScrCaps;
#define SCR_K_LONG 0x01     /* tells Ctrl+I, Ctrl+M, Ctrl+H, Ctrl+Enter and the
                             * like from Tab, Enter, Bksp */
#define SCR_K_FLOW 0x02     /* the line keeps Ctrl+S and Ctrl+Q */
#define SCR_K_BARE 0x04     /* no Shift, Ctrl or Alt with arrows and F-keys */
#define SQ_REGION 0x01      /* DECSTBM and RI; without them a band scrolls by
                             * deleting and inserting lines */
#define SQ_ERASE 0x02       /* ECH: erases n characters */
#define SQ_REPEAT 0x04      /* REP: the last character n times more */
#define SQ_ASK 0x08         /* its name does not say which characters it has */
#define SQ_DEC 0x10         /* made by DEC, or so it says: VT220 and later */
#define SQ_UNDER 0x20       /* underlines in colours: SC_UNDER */

/* ---- characters above 127 ----
 * Cells hold characters of GUS. The drivers alone know what the screen has: it
 * gets the character itself, or an ASCII one that stands for it. Nothing above
 * 127 goes to a terminal that is not known to take it. */
/* The setting screen.charset: auto, ascii, latin1, utf8. Before scr_init(), or
 * later: then the next flush repaints. GE_NOTFOUND (and auto) for another. */
int scr_charset_set(const char *name);
/* Whether what stands for a character that the screen has not is marked. */
void scr_marks_set(int on);

/* ---- drivers ---- */
struct ScrEvent;

typedef struct ScrDriver {
    const char *name;
    /* Prepares the terminal and fills caps. */
    int (*open)(ScrCaps *caps);
    void (*close)(void);
    /* Shows cells[0..n) at column x of row y. The engine calls this only
     * for spans that differ from what the terminal shows, from left to right.
     * cells is in a whole row, of which the terminal shows what is before x. */
    void (*put)(int x, int y, const ScrCell *cells, int n);
    /* Scrolls rows top..bot (inclusive, full width) up by n lines (n < 0:
     * down); vacated rows become blank with attribute `fill`. NULL if the
     * terminal cannot. */
    void (*scroll)(int top, int bot, int n, ScrAttr fill);
    /* Clears the whole screen to blank cells with attribute `fill`. */
    void (*clear)(ScrAttr fill);
    /* Cursor position and shape: 0 hidden, 1 normal, 2 block. */
    void (*cursor)(int x, int y, int shape);
    /* Sends everything buffered to the terminal. */
    void (*flush)(void);
    /* Rings the bell. */
    void (*bell)(void);
    /* Waits up to timeout_ms for input and decodes one event; returns 1
     * with *ev filled, 0 on timeout, GE_EOF if the terminal is gone. */
    int (*read)(struct ScrEvent *ev, u16 timeout_ms);
} ScrDriver;

/* The VT100-family driver on the controlling terminal (os_tty_*). Chooses
 * its tier from os_tty_type() unless $GUSTERM names one of: vt100, vt102,
 * vt220, ansi, xterm, linear. */
extern const ScrDriver scr_drv_tty;
/* The PC text screen and BIOS keyboard (os_vid_*, os_kbd_*). */
extern const ScrDriver scr_drv_pc;
/* Linear mode (TK-15): lines of text on either, nothing that has a place on a
 * screen. tui_init(NULL) takes it when $GUSTERM is "linear". */
extern const ScrDriver scr_drv_lin;
/* Keeps the "terminal" in memory; for tests. scr_mem_cell() reads what it
 * shows; scr_mem_feed() queues input events for its read(). Capabilities
 * are those of a 16-colour T2 screen of scr_mem_size (default 80x25). */
extern const ScrDriver scr_drv_mem;
void scr_mem_size(int cols, int rows);
const ScrCell *scr_mem_cell(int x, int y);
void scr_mem_feed(const struct ScrEvent *ev);
u32 scr_mem_puts(void);     /* number of put() calls so far */

/* The VT100-family driver can also write to a sink and read from a source
 * instead of the terminal, so that tests (and the DOS Term module's peer)
 * can drive it: scr_tty_redirect(out, in, caps) before scr_init(); pass
 * NULLs to restore. `in` returns bytes read (0 = none yet). caps gives the
 * size, tier and baud to assume. */
typedef void (*ScrSink)(const u8 *bytes, u16 n);
typedef i16 (*ScrSource)(u8 *buf, u16 n, u16 timeout_ms);
void scr_tty_redirect(ScrSink out, ScrSource in, const ScrCaps *caps);

/* Flow control of the line by Ctrl+S and Ctrl+Q: SCR_FLOW_AUTO has it on real
 * lines with a terminal of the VT family, which needs it, and nowhere else.
 * Takes effect at once, and for every later scr_init(). */
#define SCR_FLOW_AUTO 0
#define SCR_FLOW_ON 1
#define SCR_FLOW_OFF 2
void scr_tty_flow(int mode);

/* ---- the engine ---- */
/* Opens the driver and allocates the virtual screen (two cell buffers of
 * cols*rows from gusmem's pointer allocator). The screen starts blank with
 * attribute 0x07/0 and is painted by the first scr_flush(). */
int scr_init(const ScrDriver *drv);
void scr_shutdown(void);
/* Gives the terminal back for a while, to run another program on it, and
 * takes it again. Nothing is sent and nothing may be read in between.
 * *resized is set if the size changed: then the virtual screen is blank as
 * after SCR_EV_RESIZE. An error leaves the screen suspended. */
void scr_suspend(void);
int scr_resume(int *resized);
const ScrCaps *scr_caps(void);
int scr_cols(void);
int scr_rows(void);

/* Clip rectangle for all drawing calls (screen coordinates, inclusive
 * left/top, exclusive right/bottom). Drawing outside it is discarded. */
typedef struct ScrRect {
    i16 x0, y0, x1, y1;
} ScrRect;
void scr_clip(const ScrRect *r);        /* NULL = whole screen */
void scr_get_clip(ScrRect *r);

void scr_put(int x, int y, u8 ch, ScrAttr a);
/* Draws a NUL-terminated string; returns the number of cells drawn before
 * clipping (its length). */
int scr_puts(int x, int y, const char *s, ScrAttr a);
/* Draws at most n bytes. */
void scr_putn(int x, int y, const u8 *s, int n, ScrAttr a);
void scr_fill(int x, int y, int w, int h, u8 ch, ScrAttr a);
/* Changes only the attributes of an area (selection bars, shadows). */
void scr_recolor(int x, int y, int w, int h, ScrAttr a);
/* Single-line (dbl = 0) or double-line box outline. */
void scr_box(int x, int y, int w, int h, int dbl, ScrAttr a);
void scr_hline(int x, int y, int w, u8 ch, ScrAttr a);
void scr_vline(int x, int y, int h, u8 ch, ScrAttr a);
/* Reads back a cell of the virtual screen (x, y inside the screen). */
const ScrCell *scr_cell(int x, int y);
/* Moves the contents of full-width rows top..bot up by n lines (n < 0:
 * down) in the virtual screen and remembers the scroll, so that scr_flush
 * can use the terminal's scroll region instead of repainting. The vacated
 * rows are filled with blanks of attribute `fill` and are then normally
 * drawn by the caller. */
void scr_scroll(int top, int bot, int n, ScrAttr fill);
/* The same for any rectangle, and in both directions: its contents move left
 * by dx columns and up by dy rows (negative: right, down). What is beside it
 * stays. With columns beside it a serial terminal can only help where few of
 * them are left over (a border, a scroll bar); else the cells that now differ
 * are sent. Moving sideways uses the terminal's inserting and deleting of
 * characters. Either way the drawing of what has only moved is saved. */
void scr_move(const ScrRect *r, int dx, int dy, ScrAttr fill);
/* Logical cursor, shown after the next flush: shape 0 hides it. */
void scr_cursor(int x, int y, int shape);
/* Sends the differences to the terminal. Cost is proportional to the rows
 * touched since the last flush, not to the screen size. */
void scr_flush(void);
/* Forgets what the terminal shows: the next flush repaints everything. */
void scr_invalidate(void);
void scr_bell(void);
/* Bytes sent to the terminal so far (0 for the PC and memory drivers), and
 * cells sent through put(): for budgets and golden tests. */
u32 scr_bytes_out(void);
u32 scr_cells_out(void);

/* ---- input events ---- */
#define SCR_EV_NONE 0
#define SCR_EV_KEY 1
#define SCR_EV_MOUSE 2
#define SCR_EV_RESIZE 3
#define SCR_EV_NOCHAR 4     /* a character that cannot be taken: its Unicode
                             * number is key + x * 65536, or 0 for a byte above
                             * 127 that the terminal should not send */
#define SCR_EV_REPLY 5      /* what the terminal says of itself, for the serial
                             * driver only: numbers in x, y, its kind in key */

/* Key codes. Printable ASCII is itself (32..126), as are the characters
 * of GUS from 128 on, however the terminal sends them. Ctrl+letter is SK_CTRL | 'A'..'Z'. Ctrl+I/M/H arrive as
 * SK_TAB/SK_ENTER/SK_BKSP unless the terminal tells them apart (SCR_K_LONG);
 * Ctrl+S and Ctrl+Q stay with the line if it has flow control (SCR_K_FLOW).
 * Ctrl+Space is SK_CTRL | ' '. Alt+x, or Esc followed at once by x, is
 * SK_ALT | x. */
#define SK_SHIFT 0x1000
#define SK_CTRL 0x2000
#define SK_ALT 0x4000
#define SK_BASE 0x0FFF      /* mask for the key without modifiers */

#define SK_ENTER 0x100
#define SK_TAB 0x101
#define SK_ESC 0x102
#define SK_BKSP 0x103
#define SK_UP 0x104
#define SK_DOWN 0x105
#define SK_LEFT 0x106
#define SK_RIGHT 0x107
#define SK_HOME 0x108
#define SK_END 0x109
#define SK_PGUP 0x10A
#define SK_PGDN 0x10B
#define SK_INS 0x10C
#define SK_DEL 0x10D
#define SK_F1 0x111         /* SK_F1 + n - 1 for F1..F12 */
#define SK_F10 0x11A
#define SK_F12 0x11C
#define SK_PF1 0x121        /* VT100 PF1..PF4 (ESC O P..S) on tier 0/1 */
#define SK_PF2 0x122
#define SK_PF3 0x123
#define SK_PF4 0x124
#define SK_KP_ENTER 0x125   /* keypad Enter in application mode */

#define SM_PRESS 1
#define SM_RELEASE 2
#define SM_MOVE 3           /* with a button held */
#define SM_WHEEL_UP 4
#define SM_WHEEL_DOWN 5

typedef struct ScrEvent {
    u8 type;                /* SCR_EV_* */
    u8 mouse;               /* SM_* for mouse events */
    u8 button;              /* 1 left, 2 right, 3 middle */
    u8 pad;
    u16 key;                /* key code with modifiers */
    i16 x, y;               /* mouse cell, or new size on resize */
} ScrEvent;

/* Waits up to timeout_ms (0xFFFF = for ever) for the next event. Returns 1
 * and fills *ev, 0 on timeout, GE_EOF if the terminal is gone. A lone Esc
 * is reported as SK_ESC once it is clear that no sequence follows (after
 * SCR_ESC_MS without more input). */
int scr_read(ScrEvent *ev, u16 timeout_ms);
#define SCR_ESC_MS 60
#define SCR_ESC_FAR_MS 200  /* the same over a network */

/* Decoder for terminal input, usable on its own (tests, Term module):
 * feed bytes, collect events. */
typedef struct ScrKeyDec {
    u8 buf[16];
    u8 len;
    u8 tier;
    u8 console;             /* Linux console: Esc Tab is Shift+Tab */
    u8 long_keys;           /* set by the first key in the long form (see
                             * tty_open()): the terminal does as asked */
    u8 set;                 /* CH_*: how characters above 127 come */
} ScrKeyDec;
void scr_keydec_init(ScrKeyDec *d, int tier);
/* Consumes input bytes. Each call returns 1 with *ev filled when an event
 * is complete (call again with n = 0 to drain further events from bytes
 * already taken), 0 when more input is needed. */
int scr_keydec_feed(ScrKeyDec *d, const u8 *bytes, u16 n, u16 *used,
                    ScrEvent *ev);
/* Call when SCR_ESC_MS passed without input: flushes a pending lone Esc or
 * an incomplete sequence as key events. Returns 1 with *ev, else 0. */
int scr_keydec_timeout(ScrKeyDec *d, ScrEvent *ev);

/* ---- the virtual terminal (TK-16) ----
 * A VT100/VT102 emulator: parses the bytes a driver sends and keeps the
 * resulting screen, so that tests can check exactly what a real terminal
 * would show and count the bytes it took. Supports what the tty driver
 * emits: CUP, CUU/CUD/CUF/CUB, CR, LF, BS, ED, EL, SGR (0 1 4 5 7, 30-37,
 * 40-47, 90-97, 22 24 25 27 39 49), DECSTBM, IND, RI, NEL, SO/SI and
 * ESC ( 0 / ESC ( B / ESC ) 0 charset selection, ICH, DCH, IL, DL, IRM,
 * DECTCEM, DECCKM/DECKPAM, DECAWM, mouse mode switches (recorded only),
 * ECH, REP. After vterm_type() it is a terminal of that type and has only what
 * that one understands. Unknown sequences are counted in `unknown` and
 * skipped. */
typedef struct VTerm {
    u8 cols, rows;
    ScrCell *cells;         /* cols*rows, owned (mem_palloc) */
    u8 cx, cy;              /* cursor */
    u8 cursor_on;
    u8 top, bot;            /* scroll region */
    u8 mono, color;         /* current rendition */
    u8 g0_graphics, g1_graphics, shifted;
    u8 insert_mode, wrap_pending, autowrap;
    u8 state;               /* parser state */
    u8 nparam, priv;
    u16 param[8];
    u32 bytes;              /* total bytes fed */
    u32 unknown;            /* sequences not understood */
    u8 has;                 /* VT_* (vterm.c); all after vterm_init() */
    u8 last;                /* the last character shown, 0 = none */
    u8 set;                 /* CH_*: what bytes above 127 are; a terminal with
                             * CH_AUTO shows them as they are */
    u8 single;              /* the next character is from G2 */
    u8 nwide, wide[4];      /* the start of a UTF-8 character */
} VTerm;

int vterm_init(VTerm *vt, int cols, int rows);
/* Takes away what a terminal type of $GUSTERM lacks ("vt100", ...). */
void vterm_type(VTerm *vt, const char *name);
void vterm_free(VTerm *vt);
void vterm_feed(VTerm *vt, const u8 *bytes, u16 n);
const ScrCell *vterm_cell(const VTerm *vt, int x, int y);
/* Copies row y as text into buf (cols + 1 bytes): semigraphics become
 * ASCII look-alikes (- | + # * etc.), trailing blanks are kept. */
void vterm_row_text(const VTerm *vt, int y, char *buf);
/* 1 if the virtual terminal shows exactly the engine's virtual screen
 * (characters, and attributes as far as the tier can show them). */
int vterm_matches_screen(const VTerm *vt);

#endif
