/* gustui.h -- ICD-3 part 2 and ICD-4: the TUI kit above the screen engine.
 * Themes, the event loop, windows, the command registry, key maps, menus,
 * the status line, dialogs and their controls, standard dialogs.
 *
 * The look is that of Microsoft's character-mode applications (Word 5.5,
 * Works, the DOS Shell): a menu bar on row 0, document windows between,
 * a status line on the last row, pull-down menus, modal dialogs with
 * shadows. A VT100 at 38,400 baud is the baseline (see gusscr.h).
 *
 * One thread, one event loop (design rule 8). Every action is a named
 * command (rule 9) reachable from a menu, a key and the command palette
 * (rule 10). Menus, dialogs, strings and key maps are resources compiled by
 * tools/grc.py from src/res/ *.grc into build/gen/gusres.[ch] (TK-11).
 */
#ifndef GUSTUI_H
#define GUSTUI_H

#include "gus.h"
#include "gusscr.h"

/* ================= themes (TK-12) ================= */
/* Roles: what a cell is for. A theme maps each role to a ScrAttr. */
enum {
    TR_DESKTOP, TR_MENUBAR, TR_MENUBAR_SEL, TR_MENUBAR_HOT,
    TR_MENU, TR_MENU_SEL, TR_MENU_HOT, TR_MENU_OFF, TR_MENU_FRAME,
    TR_FRAME, TR_FRAME_ACTIVE, TR_TITLE, TR_TITLE_ACTIVE,
    TR_TEXT, TR_TEXT_SEL, TR_TEXT_DIM, TR_TEXT_MARK,
    TR_DIALOG, TR_DIALOG_FRAME, TR_DIALOG_TITLE, TR_LABEL, TR_LABEL_HOT,
    TR_BUTTON, TR_BUTTON_FOCUS, TR_BUTTON_DEFAULT,
    TR_FIELD, TR_FIELD_FOCUS, TR_FIELD_SEL,
    TR_LIST, TR_LIST_SEL, TR_LIST_SEL_BLUR,
    TR_STATUS, TR_STATUS_KEY, TR_STATUS_MSG,
    TR_SCROLL, TR_SCROLL_THUMB, TR_SHADOW,
    TR_HELP, TR_HELP_LINK, TR_HELP_LINK_SEL, TR_HEADING,
    TR_ERROR, TR_PRESENCE, TR_TEXT_NOTE, TR_TEXT_INS, TR_TEXT_DEL,
    TR_TEXT_HEAD,               /* the cursor's cell of a selection */
    TR_TEXT_TAG,                /* the tags of Show Marks */
    TR_PRESENCE_AT,             /* a colleague's cursor; TR_PRESENCE: what he has
                                 * selected */
    TR_COUNT
};

ScrAttr tui_attr(int role);
/* Attribute for document text of a role with character attributes
 * (TUI_TA_* flags): bold is bold; italic is underline on monochrome and a
 * colour on colour screens; and so on, as the theme says. */
#define TUI_TA_BOLD 0x01
#define TUI_TA_ITALIC 0x02
#define TUI_TA_UNDER 0x04
#define TUI_TA_MONO 0x08
#define TUI_TA_DIM 0x10
#define TUI_TA_SEL 0x20         /* inside the selection */
#define TUI_TA_MARK 0x40        /* spelling or search mark */
#define TUI_TA_NOTE 0x80        /* text with a comment; a mark goes before */
#define TUI_TA_INS 0x100        /* text whose insertion is suggested, */
#define TUI_TA_DEL 0x200        /* or whose deletion is */
#define TUI_TA_LINK 0x400       /* as TR_HELP_LINK */
#define TUI_TA_HEAD 0x800       /* as TR_TEXT_HEAD, whatever else is set */
#define TUI_TA_TAG 0x1000       /* as TR_TEXT_TAG */
ScrAttr tui_text_attr(int flags);
/* Built-in themes: "mono" (default on tier 0), "blue" (default with
 * colour), "dark", "plain" (no shadows, for 19,200 baud). */
int tui_theme_set(const char *name);
const char *tui_theme_name(void);
/* 1 if frames may have shadows (TK-8: off at 19,200 baud and in "plain"). */
int tui_shadows(void);

/* ================= commands (ICD-4) =================
 * Commands are listed in src/res/ *.grc ("command" lines); grc.py numbers them
 * and generates CMD_* constants in gusres.h. A command has a dotted name
 * ("file.save"), a title for the palette and help, and takes at most one
 * string or number argument (for macros and the command line). */
typedef struct TuiArg {
    const char *str;            /* NULL if none */
    i32 num;
    u8 has_num;
} TuiArg;

#define TUI_CS_ENABLED 0x01
#define TUI_CS_CHECKED 0x02
#define TUI_CS_UNKNOWN 0x80     /* this handler does not know the command */

/* Handlers return GE_OK or an error after handling, or GE_UNSUPPORTED to
 * pass the command on. */
typedef int (*TuiCmdFn)(void *ctx, u16 cmd, const TuiArg *arg);
typedef u8 (*TuiCmdStateFn)(void *ctx, u16 cmd);

/* Registers an application-level handler (a module, Desk). Dispatch order:
 * the focused window's class, then handlers from the most recently added
 * to the first, then the kit's built-in commands. At most 16. */
int tui_cmd_handler(TuiCmdFn fn, TuiCmdStateFn state, void *ctx);
/* Runs a command now. arg may be NULL. GE_UNSUPPORTED if nobody took it. */
int tui_cmd(u16 cmd, const TuiArg *arg);
/* Usage statistics (AD-8, src/admin): NULL if the user has turned them off.
 * Called for each command of the user (n: which), at the end of a task that has
 * shown a progress box (n: ms it took), by app_open_in() around opening a file,
 * and at the end of the session. A typed letter calls nothing. */
enum { TUI_W_CMD, TUI_W_TASK, TUI_W_OPEN, TUI_W_OPENED, TUI_W_END };
typedef void (*TuiWatch)(int what, u32 n, const char *path);
extern TuiWatch tui_watch;
/* Queues a command to run from the event loop (safe from anywhere). */
void tui_cmd_post(u16 cmd, i32 num);
u8 tui_cmd_state(u16 cmd);
u16 tui_cmd_find(const char *name);         /* 0 if unknown */
/* "" if unknown. Valid as said at tui_str(). */
const char *tui_cmd_name(u16 cmd);
const char *tui_cmd_title(u16 cmd);
u16 tui_cmd_count(void);
/* Runs "name" or "name argument" as typed in the palette, a macro or the
 * command line. A numeric argument sets num, anything else str (quotes
 * optional). */
int tui_cmd_line(const char *line);

/* ================= key maps (TK-4, TK-5, TK-6) =================
 * A key map binds (context, key) to a command. Contexts are small numbers
 * from the resources (KC_GLOBAL = 0, KC_EDIT, KC_LIST, ...). Look-up tries
 * the focused window's context, one that this is in ("context KC_NOTE in
 * KC_EDIT") and then KC_GLOBAL. Built-in maps: "modern", the default, "classic",
 * the keys of before, "wordstar" and "lotus" (src/res/keymaps.grc). "modern" and
 * "classic" have a twin for terminals without Alt and F1 to F4 ("modernvt"),
 * which tui_keymap_set() takes by itself. "cua" and "vt100" are read as
 * "classic". A user map from <config>/keys.gk is laid over the built-in one. */
int tui_keymap_set(const char *name);
const char *tui_keymap_now(const char *name);    /* today's name of a map */
u16 tui_key_cmd(int context, u16 key);      /* 0 if unbound */
/* What Esc does outside menus and dialogs: it stands for Alt and waits for the
 * next key, or it leaves what the window is in: a selection, a filter, help.
 * TUI_ESC_AUTO: the first on terminals without Alt. There, Esc Esc is the
 * second. */
#define TUI_ESC_AUTO 0
#define TUI_ESC_FIRST 1
#define TUI_ESC_PLAIN 2
#ifdef GUS_PC_ONLY                          /* every PC has Alt */
#define tui_esc_first() 0
#define tui_esc_name() "Esc"
#else
void tui_esc_set(int mode);
int tui_esc_first(void);                    /* 1 if it waits for a key */
const char *tui_esc_name(void);             /* "Esc" or "Esc Esc", to leave */
#endif
/* The first key bound to a command in a context or globally, as text
 * ("Ctrl+B", "F10", "Esc B", "PF1"), for menus and help. Empty if none. */
void tui_key_label(u16 cmd, int context, char *buf, u16 size);
/* Key names as used in .gk files: parse and print. */
int tui_key_parse(const char *name, u16 *key);
void tui_key_name(u16 key, char *buf, u16 size);

/* ================= events ================= */
#define TUI_EV_KEY 1
#define TUI_EV_MOUSE 2
#define TUI_EV_FOCUS 3          /* the window became the active one */
#define TUI_EV_BLUR 4
#define TUI_EV_RESIZE 5         /* the window's size changed */
#define TUI_EV_TICK 6           /* about once a second, to every window that
                                 * was opened with TW_TICK; on DOS it may have
                                 * to be loaded for it. Some seconds after the
                                 * last event only once a minute, unless
                                 * tui_idle_in() is called */
#define TUI_EV_ESC 9            /* asked before Esc waits for the next key, as
                                 * it does where there is no Alt: a window that
                                 * needs Esc itself at once returns 1 */
#define TUI_EV_PEERS 10         /* colleagues in a shared document: docpres.h */
#define TUI_EV_SCROLL 11        /* the wheel, or a click on the scroll bar at the
                                 * right: (i16)key lines on, or back if it is
                                 * negative; the pointer is at x, y. 1: the view
                                 * went there and the cursor stayed. 0: lists
                                 * and the like get TUI_EV_MOUSE, or keys */
/* A character was typed that GUS does not have. tui_tag is the text that stands
 * for it, "{u+0141}" (guschar.h). A window whose keys go into a text puts it there
 * in one piece or not at all, and says so in tui_tag_did. */
#define TUI_EV_TAG 12
#define TUI_TAG_NOT 0           /* there is no text here */
#define TUI_TAG_IN 1
#define TUI_TAG_FULL 2          /* no room */
#define TUI_TAG_TOLD 3          /* not in, and the user knows why */
#define TUI_TAG_FILE 4          /* not in a name of a file */
#define TUI_TAG_SECRET 5        /* nor in a password */
extern char tui_tag[];
extern u8 tui_tag_did;
/* For a line that grows at its end: puts tui_tag behind s, which has room for size
 * bytes, and sets tui_tag_did. And takes the last character off, a tag whole. */
int tui_tag_add(char *s, u16 size);
void tui_tag_back(char *s);
#define TUI_EV_CHAR 7           /* a key that maps to no command and is a
                                 * printable character: key holds it */

typedef struct TuiEvent {
    u8 type;
    u8 mouse, button;
    u16 key;
    i16 x, y;                   /* mouse position in client coordinates */
} TuiEvent;
/* In lists a click selects a row and a double click opens it; a single one
 * chooses only where the list is there for nothing else (tui_pick(), the
 * programs on the home window). With SM_PRESS, and until the next one: not 0 if
 * it is the second of a double click in this row of the screen, 2 if that was at
 * the same place in the row (or a column beside it). */
#define TUI_TWICE_MS 500
extern u8 tui_twice;

/* ================= windows (TK-3) ================= */
typedef struct TuiWin TuiWin;

typedef struct TuiWinClass {
    const char *name;
    u8 key_context;             /* KC_* used for key look-up */
    u16 menu;                   /* MENU_* resource shown while active, 0 =
                                 * keep the application's default */
    /* Draws the client area. Only the part inside the current clip needs
     * drawing; use the tw_* calls (client coordinates). */
    void (*paint)(TuiWin *w);
    /* Returns 1 if the event was consumed. */
    int (*event)(TuiWin *w, const TuiEvent *ev);
    int (*command)(TuiWin *w, u16 cmd, const TuiArg *arg);
    u8 (*cmd_state)(TuiWin *w, u16 cmd);
    /* Asked before the window closes; return 0 to refuse (the class has
     * already asked the user about unsaved work). May be NULL. */
    int (*can_close)(TuiWin *w);
    void (*destroy)(TuiWin *w);
    /* Background work: called when no input is waiting. Do at most one
     * slice (20 ms) and return 1 if there is more to do. May be NULL. */
    int (*idle)(TuiWin *w);
} TuiWinClass;

#define TW_FRAME 0x0001         /* border with title */
#define TW_MOVABLE 0x0002
#define TW_SIZABLE 0x0004
#define TW_VSCROLL 0x0008       /* scroll bar in the right border */
#define TW_HSCROLL 0x0010
#define TW_ZOOMED 0x0020        /* fills the work area */
#define TW_DOC (TW_FRAME | TW_MOVABLE | TW_SIZABLE | TW_VSCROLL)
#define TW_POPUP 0x0040         /* shadow, stays on top, not in window list */
#define TW_NOCLOSE 0x0080
#define TW_TICK 0x0100          /* gets TUI_EV_TICK */

/* Opens a window (x, y, w, h are the outer rectangle; w = 0 means "place
 * and size it for me"). The window becomes active. NULL when out of
 * memory. */
TuiWin *tui_win_open(const TuiWinClass *cls, const char *title,
                     int x, int y, int w, int h, u16 flags, void *data);
/* A framed box that only shows something beside what is typed in w, and never gets
 * the keys: w goes on having them, and closes it. Its class may have an event() for
 * presses of the mouse in it. x and y are in the client area of w, for the corner of
 * the frame. */
TuiWin *tui_win_hint(const TuiWin *w, const TuiWinClass *cls, int x, int y,
                     int cw, int ch, void *data);
/* Asks can_close, then destroys. Returns 0 if the class refused. */
int tui_win_close(TuiWin *w);
void *tui_win_data(const TuiWin *w);
const TuiWinClass *tui_win_class(const TuiWin *w);
void tui_win_set_title(TuiWin *w, const char *title);
/* The same for a window that shows a document, and for all others that show it:
 * "REPORT.GW:2 (read only) - Survey of the Small Bridges". doc is any pointer
 * that only the windows of this document give. While there are several they
 * are numbered, each keeps its number until it is closed, and number and
 * "(read only)" are never cut. title may be NULL, "" or the name. */
void tui_win_caption(TuiWin *w, const void *doc, const char *name,
                     int read_only, const char *title);
const char *tui_win_title(const TuiWin *w);
/* Characters in the left border, one beside each of the n client rows: 0: the border,
 * with TUI_EDGE_MORE: there is more than that. NULL: none any more. Rows that differ
 * from the last call are painted. A window that fills the screen has no such border:
 * there they stand over its scroll bar. */
#define TUI_EDGE_MORE 0x80
void tui_win_edge(TuiWin *w, const u8 *marks, int n);
/* Client size in cells. */
int tui_win_width(const TuiWin *w);
int tui_win_height(const TuiWin *w);
/* Marks client cells as needing paint (h = 0: to the bottom; all zero: the
 * whole client area). Painting happens before the loop waits for input. */
void tui_win_invalidate(TuiWin *w, int x, int y, int cw, int ch);
/* Scrolls client rows y0..y1-1 up by n (n < 0 down) and invalidates the
 * rows exposed: tui_win_move() for all columns. */
void tui_win_scroll(TuiWin *w, int y0, int y1, int n);
/* The contents of a client area (cw or ch = 0: to the edge) move left by dx
 * columns and up by dy rows (negative: right, down). What is exposed is
 * invalidated; the rest needs no painting. For a list beside something else,
 * and for a grid that moves sideways. Say it whenever rows or columns only
 * move: most of a key that scrolls is making texts again that are on the
 * screen already. Where the window is as wide as the screen but for borders
 * and a scroll bar (up to 8 columns), a terminal scrolls by itself and gets
 * the exposed rows only; else it gets the cells that differ. Under another
 * window, and without a serial line if more than half of the area goes, all
 * of it is invalidated. */
void tui_win_move(TuiWin *w, int x, int y, int cw, int ch, int dx, int dy);
/* Gives client cells another attribute at once, without a call of paint():
 * the cell cursor of a grid, or the highlight of a list. Moving one takes two
 * calls, the old place and the new one, and sends little more than the
 * characters of both. paint() must draw the same from then on, as another
 * window may lie on the place: then it is called. Not inside paint(). */
void tui_win_recolor(TuiWin *w, int x, int y, int cw, int ch, ScrAttr a);
/* Invalidates client cells like tui_win_invalidate(), but they are painted
 * in idle time, from the top, some rows in each slice: as many as the time
 * the last one took allows (20 ms, but at least one row). A row is always
 * painted whole, so the screen shows new rows above old ones, never a mixture.
 * For large areas that no key waits for: the slide beside the list, the
 * events of a month. paint() must be able to draw some rows alone
 * (tw_dirty_rows()) at a cost that goes with their number; what it prepares
 * for all of them belongs into the window's idle() before this call. A part
 * that is moved, invalidated or whose window is closed meanwhile is taken care
 * of. Asking again for rows that wait, or for all of them, starts over. */
void tui_win_later(TuiWin *w, int x, int y, int cw, int ch);
/* 1 if some of that is still to be painted. */
int tui_win_waiting(const TuiWin *w);
/* Paints the next slice now; returns 1 if there is more to do. The loop does
 * this by itself; for benchmarks and tests. */
int tui_paint_slice(void);
/* Scroll bar state: position and range (max 0 hides the thumb). */
void tui_win_vscroll(TuiWin *w, u32 pos, u32 max);
void tui_win_hscroll(TuiWin *w, u32 pos, u32 max);
/* Cursor in client coordinates while this window is active (shape 0 hides
 * it). */
void tui_win_cursor(TuiWin *w, int x, int y, int shape);
void tui_win_activate(TuiWin *w);
TuiWin *tui_win_active(void);
/* Windows in z-order from the top; for the window list (DK-6). */
TuiWin *tui_win_first(void);
TuiWin *tui_win_next(const TuiWin *w);
/* 1 from when its class is told to destroy it: it takes no event any more. Closing the
 * document of a window can lead to events for all the others. */
int tui_win_going(const TuiWin *w);
int tui_win_count(void);
/* The area between menu bar and status line. */
void tui_work_area(ScrRect *r);

/* Client-coordinate drawing, clipped to the window's visible part. Valid
 * inside paint(). */
void tw_put(TuiWin *w, int x, int y, u8 ch, ScrAttr a);
int tw_puts(TuiWin *w, int x, int y, const char *s, ScrAttr a);
void tw_putn(TuiWin *w, int x, int y, const u8 *s, int n, ScrAttr a);
void tw_fill(TuiWin *w, int x, int y, int cw, int ch, u8 c, ScrAttr a);
void tw_recolor(TuiWin *w, int x, int y, int cw, int ch, ScrAttr a);
/* The client rows that need painting now: y0 inclusive, y1 exclusive. */
void tw_dirty_rows(TuiWin *w, int *y0, int *y1);
/* The same for columns. In all rows only these need painting. */
void tw_dirty_cols(TuiWin *w, int *x0, int *x1);

/* ================= linear mode (TK-15) =================
 * For screen readers and braille displays the kit writes lines below each other
 * instead of painting. Classes paint as always, into the virtual screen, which
 * nobody sees. The window that has the keys is asked with
 *     ev->type == TUI_EV_LINE, ev->key one of
 *     TUI_LN_HERE   after each update: call tui_line() with the line the user
 *                   is on. It must be cheap; nothing is written if it is the
 *                   same as before.
 *     TUI_LN_OPEN   once, when the window is new; its title has been told. Call
 *                   tui_say() for what he should hear first, or nothing.
 *     TUI_LN_ALL    app.read: tui_say() for each line of what the window shows,
 *                   then tui_said().
 *     TUI_LN_WHERE  app.where, not for popups: tui_say() for what the line does
 *                   not say of the place: the titles of row and column, the
 *                   month shown. The title comes before, the status line after.
 * A class that does not answer HERE is read off its painted cells: the row of
 * the cursor if it shows one, else the first cells painted in TR_LIST_SEL,
 * TR_TEXT_SEL or TR_BUTTON_FOCUS. For ALL its rows are read. This is enough for
 * texts and lists; what says something by its place (a cell of a table, a date
 * of a calendar, a bar of a chart) has to answer. */
extern u8 tui_linear;           /* set it before tui_init(NULL) to have it */
#define TUI_EV_LINE 8
#define TUI_LN_HERE 1
#define TUI_LN_OPEN 2
#define TUI_LN_ALL 3
#define TUI_LN_WHERE 4
/* The line, with the cursor before character `cursor` (-1: none, it ends the
 * line). The same id as the last time: the line has changed, and only the
 * difference is sent; another: a new line. Label before value: "B3: 42.00".
 * What is too long for a line, or has several (not ending in '\n'), is wrapped
 * if it has no cursor, and told whole whenever it changes; else the part with
 * the cursor is shown. */
void tui_line(const char *text, int cursor, u32 id);
/* Adds text of its own, wrapped: a heading, a message. Status messages are told
 * by the kit. Nothing outside linear mode. */
void tui_say(const char *text);
void tui_sayf(const char *fmt, ...);
void tui_said(void);
/* Tells rows y0 to y1 - 1 of the client area as they are painted: for texts that
 * are only looked at, the ones that scrolling has brought. */
void tui_say_rows(const TuiWin *w, int y0, int y1);
/* The same for a part of them: columns x0 to x1 - 1. */
void tui_say_cells(const TuiWin *w, int x0, int y0, int x1, int y1);
/* "label: value", also of several lines; nothing if there is no value. */
void tui_say_field(const char *label, const char *value);
/* The text of n cells without the blanks at its end; buf has n + 1 bytes. */
int tui_ln_cells(const ScrCell *c, int n, char *buf);
/* Takes out what only lines up columns: more than two blanks in a row. */
void tui_ln_squeeze(char *s);
/* "Friday 13 February 2026, today", for a line. */
void tui_ln_date(i32 day, char *buf, u16 size);

/* ================= the application loop ================= */
/* Starts the kit on a driver (NULL = choose: scr_drv_pc on DOS,
 * scr_drv_tty elsewhere), loads theme and key map defaults. */
int tui_init(const ScrDriver *drv);
void tui_shutdown(void);
/* Leaves the screen to another program and takes it back, repainting all.
 * If the terminal cannot be opened again the application quits. */
void tui_suspend(void);
int tui_resume(void);
/* Default menu bar (MENU_* resource) when the active window names none. */
void tui_set_menu(u16 menu);
/* Runs until tui_quit(). Returns the value given to tui_quit. */
int tui_run(void);
void tui_quit(int code);
/* Processes at most one event (waiting up to timeout_ms) and repaints.
 * Returns 1 if an event was handled, 0 on timeout. For tests and for
 * long foreground jobs that poll for Cancel. */
int tui_step(u16 timeout_ms);
/* Paints what is invalid and flushes the screen now. */
void tui_update(void);
/* Application-wide idle work, called like a window's idle(). At most 12.
 * Several users share a CMMC-68 (DR-19): these run only once nobody has typed
 * for OS_TTY_QUIET ms, or a second has passed while somebody types. A window's
 * idle() is called after each event, for what the user waits to see; it does
 * other work only if tui_quiet(). Who has nothing to do returns 0 without a
 * system call. */
int tui_idle_add(int (*fn)(void *ctx), void *ctx);
/* 1 if there was no input for OS_TTY_QUIET ms: what is to be shown when the
 * user pauses. Until then return 0; the call comes again. */
int tui_quiet(void);
u32 tui_still(void);            /* ms since the last key */
extern u8 tui_inputs;           /* counts keys, clicks and resizes */
#ifndef GUS_DOS
/* For an idle function with a step that is long and cannot be divided: 1 if no
 * key came for ms. If 0, return 0, too; the call comes again at that time. */
int tui_paused(u16 ms);
/* Background work whose code may not be in memory asks tui_resting() before it
 * begins and before each slice, and returns 0 if it is 0; the call comes again.
 * On DOS that is so until no key has come for TUI_REST_MS: the code would be
 * read from the disk while the user types, and would drive out that of his
 * window, which the next key had to read again. What he has asked for (saving,
 * printing, calculating) does not ask. */
#define tui_resting() 1
#else
#define TUI_REST_MS 2000
int tui_resting(void);
/* Called with 0 when such work begins after an event, and whenever all of it is
 * done with 1 until it returns 0: puts the code back that was in memory before, one overlay in each
 * call. Set by main(). */
extern int (*tui_rest_hook)(int back);
#endif
/* 1 if a window's idle() may do background work now. */
int tui_background(void);
/* os_ticks() for idle functions and events: it is read at most once for each
 * event and every few slices of idle work, so it may be some slices old. */
u32 tui_clock(void);
/* For idle functions that wait for a time: all are called again in ms, and a
 * tick comes if a second has passed since the last. A
 * session in which nothing happens gets a tick only once a minute after its
 * last event and sleeps in between. 0: at once, without waiting for a pause,
 * for work the user waits for. */
void tui_idle_in(u16 ms);

#ifndef GUS_DOS
/* Called when something other than a key has ended the wait (os_wake_add()): who waits
 * for a line and fetches from it in idle work takes it off there until then, or the wait
 * would end again and again while the user types. */
extern void (*tui_woken)(void);
#endif

/* ================= status line and messages ================= */
/* The last line shows one thing at a time (docs/phase2a/lastline.md): a hint
 * for the menu or the like that is open, else a message, else a note, else the
 * keys at the left and the fields at the right. */
/* The keys: "~F1~ Help  ~F10~ Menu". Text between tildes is drawn in
 * TR_STATUS_KEY. Two blanks are between keys; one that does not fit beside the
 * fields is left out. */
void tui_status_hint(const char *text);
/* For a window above a dialog in which the keys of a dialog do not work: with 0
 * the line is as without dialogs, and its hint shows. Returns what to set again
 * when it closes. */
int tui_status_dialogs(int n);
/* The fields, up to 99 characters: "3Par  12\n8 Col 7  \n9 Saved". Each begins
 * with its rank, a digit: if the screen is too narrow for all, those of the
 * lowest rank are left out, never rank 9. Ranks are those of section 4 of the
 * design: 2 page, 3 paragraph, 4 style, 5 line, 6 mode, 7 formatting,
 * 8 column, 9 state. Give each field a width of its own, with the blanks
 * before it: then a change repaints few cells. Text without '\n' is one field
 * that has no rank. A state in capitals, such as OFFLINE, is bold. */
void tui_status_info(const char *text);
/* A message, for a few seconds or until a key. One that begins with '!' (which
 * is not shown) stays until a key: what was asked for cannot be done. The text
 * is shown as it is, tildes included; "" takes a message away. */
void tui_status_msg(const char *text);
/* gus_fmt-style version. Tildes in fmt itself mark keys, as in a hint; those of
 * the values are shown. */
void tui_status_msgf(const char *fmt, ...);
/* After a message that nobody has asked for, such as a reminder: it stays for
 * two seconds even if the user goes on typing. */
void tui_status_hold(void);
/* After a message that is to be read, such as a reminder: it stays until a key
 * comes after two seconds at least, and after a pause in the typing. The key does
 * what it always does. tui_stays tells what became of the message. */
void tui_status_stay(void);
extern u8 tui_stays;
#define TUI_STAY_OFF 0          /* another one has taken its place */
#define TUI_STAY_ON 1
#define TUI_STAY_READ 2
/* As tui_status_hold() for one that he must not miss: that somebody has overwritten
 * what he wrote: bold, in the colours of an error. It opens no box. */
void tui_status_loud(void);
/* Something about the place of the cursor, such as a comment or the name of a
 * character: shown instead of the fields, until NULL is given. Call it in idle
 * time whenever the cursor has moved. Returns 0 if a message is in the way: try
 * again. TUI_NOTE_KEY before and behind a word shows it as a key. */
#define TUI_NOTE_KEY '\1'
int tui_status_note(const char *text);

/* ================= resources (TK-11) ================= */
/* Text of a STR_* resource, "" for one that is unknown. Pass it on or copy it
 * at once: it goes when about 1,000 more characters of resource texts have been
 * asked for, by whomever (on DOS they are not all in memory). The calls of this
 * header copy the texts they get if they need them for longer. */
const char *tui_str(u16 id);

/* ================= menus ================= */
/* Opens the menu bar for keyboard use (the "app.menu" command), or the
 * pull-down whose hot letter is given (Alt+letter). The menu runs modally
 * and executes the chosen command. */
void tui_menu_bar(int hot_letter);
/* A context menu (MENU_* resource whose first popup is used) at a screen
 * position; returns the command chosen (already executed) or 0. */
u16 tui_menu_popup(u16 menu, int x, int y);
/* The command app.context (Shift+F10, the right mouse button) opens the "Edit"
 * part of the window's menu at the cursor or the mouse. A window that has a
 * better one takes the command and calls tui_menu_popup() with this place. */
void tui_menu_place(int *x, int *y);

/* A menu in one line, with a line for what the highlighted item does: the
 * menus of 1-2-3. It lies on the rows y and y + 1 of the screen. One call is
 * one level: item() gives item i with its name (at most 15 letters) and
 * explanation, and returns 0 behind the last. Left, Right, Space, Home and End
 * move, Enter or the first letter of a name chooses.
 * Returns the item chosen, TUI_HM_BACK for Esc (to the level before) or
 * TUI_HM_LEAVE for the menu key or a click elsewhere. sel is the item to be
 * highlighted first. */
#define TUI_HM_BACK (-1)
#define TUI_HM_LEAVE (-2)
typedef int (*TuiHItemFn)(void *ctx, int i, char *name, u16 nsize, char *help,
                          u16 hsize);
int tui_hmenu(int y, TuiHItemFn item, void *ctx, int sel);

/* ---- over any window or dialog ---- */
/* Types a text where the keys go: into the field of the open dialog, else into
 * the active window, past the key maps. For accessories, after their own dialog
 * is closed. */
void tui_type(const char *text);
/* "{e'} e acute" for a character from 128 on. */
void tui_char_name(u8 c, char *buf, u16 size);
/* Asks for two signs and types the character that they make. */
void tui_compose(void);
/* 1 while a dialog or menu is open. */
int tui_in_modal(void);
/* fn is asked for each key in a dialog that has a command for all windows; it
 * returns 1 if it ran it. */
void tui_dlg_command(int (*fn)(u16 cmd));

/* ================= dialogs (TK-2) =================
 * A dialog is a DLG_* resource: a size, a title and controls, each with an
 * id (ID_* constants from the resource file; IDOK = 1, IDCANCEL = 2, IDYES,
 * IDNO, IDHELP are predefined). Controls: label, edit, check, radio, list,
 * combo, button, group (frame), text (multi-line static), progress, tabs,
 * tree, grid.
 * Tab / Shift+Tab (or arrow keys) move the focus, Alt+hot letter (Esc then
 * letter) jumps to a control, Enter presses the default button, Esc
 * cancels. */
typedef struct TuiDlg TuiDlg;

#define TUI_DM_INIT 1           /* before first paint: fill the controls */
#define TUI_DM_CHANGE 2         /* control `id` changed (edit text, check,
                                 * radio, list selection) */
#define TUI_DM_BUTTON 3         /* button `id` pressed; return 1 to keep the
                                 * dialog open (e.g. validation failed), 0 to
                                 * let it close with that id (buttons other
                                 * than OK/Cancel/Yes/No never close by
                                 * themselves: call tui_dlg_end) */
#define TUI_DM_ACTIVATE 4       /* Enter or double click on list `id` */
#define TUI_DM_TICK 5
#define TUI_DM_OPEN 6           /* tree: the selected row is to show what is */
#define TUI_DM_CLOSE 7          /* under it, or no longer: change the rows and
                                 * call tui_dlg_tree() again */
typedef int (*TuiDlgProc)(TuiDlg *d, int msg, int id, void *ctx);

/* Creates a dialog from a resource. NULL when out of memory. */
TuiDlg *tui_dlg_create(u16 res, TuiDlgProc proc, void *ctx);
/* Runs it modally; returns the id that ended it. The dialog stays valid
 * (to read its controls) until tui_dlg_free. */
int tui_dlg_run(TuiDlg *d);
void tui_dlg_end(TuiDlg *d, int id);
void tui_dlg_free(TuiDlg *d);

void tui_dlg_set_text(TuiDlg *d, int id, const char *s);
/* tui_dlg_set_text() for a label or check box whose words have no marked letter:
 * marks the first one that no other control has, and not O or C, which are OK
 * and Cancel. */
void tui_dlg_mark(TuiDlg *d, int id, const char *s);
void tui_dlg_get_text(TuiDlg *d, int id, char *buf, u16 size);
void tui_dlg_set_num(TuiDlg *d, int id, i32 v);
int tui_dlg_get_num(TuiDlg *d, int id, i32 *v);     /* 0 if not a number */
void tui_dlg_set_check(TuiDlg *d, int id, int on);
int tui_dlg_get_check(TuiDlg *d, int id);
/* Radio buttons: the group is the run of consecutive radio controls that
 * contains id; get returns the id of the selected one. */
void tui_dlg_set_radio(TuiDlg *d, int id);
int tui_dlg_get_radio(TuiDlg *d, int id);
void tui_dlg_enable(TuiDlg *d, int id, int on);
/* The text of a field is selected when it gets the focus, by any way, and by
 * this call also if it has it: typing replaces it. tui_dlg_focused() is the id of
 * the control that has it, 0: none. */
void tui_dlg_focus(TuiDlg *d, int id);
int tui_dlg_focused(const TuiDlg *d);
/* Lists and combos get their rows from a callback: text of row i into buf.
 * Call again to change the count; rows are re-read when painted. */
typedef void (*TuiListFn)(void *ctx, u16 row, char *buf, u16 size);
void tui_dlg_list(TuiDlg *d, int id, u16 count, TuiListFn fn, void *ctx);
void tui_dlg_set_sel(TuiDlg *d, int id, u16 row);
u16 tui_dlg_get_sel(TuiDlg *d, int id);
/* Tabs: which page is shown is a selection from 0, for the two calls above;
 * TUI_DM_CHANGE tells of a new one. Controls behind a "page N" line of the
 * resource are only there while page N is shown. Ctrl+PgUp and Ctrl+PgDn change
 * the page wherever the focus is.
 *
 * A tree is a list whose rows are indented and can be opened: node() gives the
 * depth of a row (0 to 31), with TUI_TREE_KIDS if there is something under it
 * and TUI_TREE_OPEN if that is shown, as the rows that follow. Right, + and
 * Left, - open and close, and go to the first child and to the parent. */
#define TUI_TREE_OPEN 0x40
#define TUI_TREE_KIDS 0x80
typedef u8 (*TuiTreeFn)(void *ctx, u16 row);
void tui_dlg_tree(TuiDlg *d, int id, u16 count, TuiListFn fn, TuiTreeFn node,
                  void *ctx);
/* Progress control: 0..1000. */
void tui_dlg_set_progress(TuiDlg *d, int id, u16 permille);
/* Repaints a control (after changing what its list callback returns). */
void tui_dlg_refresh(TuiDlg *d, int id);

/* ================= grids (TK-2) =================
 * Rows and columns of cells with a cell cursor, titles above the columns, and
 * typing into a cell: for tables in dialogs (control `grid`) and in windows.
 * The cells are the host's; the grid asks for the text of those it paints. */
#define TUI_GRID_TEXT 128       /* bytes of a cell that is typed into */
#define TUI_GRID_HEAD 0xFFFF    /* the row of titles, for cell() */
#define TUI_GRID_RIGHT 0x80     /* added to a width: numbers, at the right */

typedef struct TuiGridHost {
    /* Text of a cell. */
    void (*cell)(void *ctx, u16 row, u16 col, char *buf, u16 size);
    /* Cells a column is wide, 1 to 80, without the blank between columns. */
    u8 (*width)(void *ctx, u16 col);
    /* The user has given a cell another text. Not GE_OK: it is not taken, and
     * he goes on typing. NULL: cells cannot be changed here. */
    int (*change)(void *ctx, u16 row, u16 col, const char *text);
} TuiGridHost;

typedef struct TuiGrid {
    const TuiGridHost *host;    /* must stay */
    void *ctx;
    TuiWin *w;                  /* NULL while not shown */
    i16 x, y, cw, ch;           /* place in the client area, titles included */
    u16 rows, cols;
    u16 row, col;               /* the cell cursor */
    u16 top, left;              /* first row and column shown */
    u8 focus;                   /* it has the keys */
    char *edit;                 /* the text being typed, NULL: none is */
    u8 len, cur, from;          /* its length, cursor and first one shown */
    u8 whole;                   /* the next character replaces it */
} TuiGrid;

void tui_grid_init(TuiGrid *g, const TuiGridHost *host, void *ctx, u16 rows,
                   u16 cols);
/* Where it is, on which window; w NULL: nowhere. */
void tui_grid_place(TuiGrid *g, TuiWin *w, int x, int y, int cw, int ch);
/* The number of rows and columns is another: paints all of it again. */
void tui_grid_count(TuiGrid *g, u16 rows, u16 cols);
void tui_grid_focus(TuiGrid *g, int on);
/* From the window's paint(). */
void tui_grid_paint(TuiGrid *g);
/* A key or character: 1 if it was used. Moving: arrows, Tab, Home, End, PgUp,
 * PgDn, Ctrl with these. Enter and F2 change the text of a cell, a character
 * replaces it, Del clears it; then Enter, Tab, Up and Down take it, Esc does
 * not. Without change() Enter is not used. */
int tui_grid_key(TuiGrid *g, u16 key);
/* For TUI_EV_TAG: a dialog does it itself. */
void tui_grid_tag(TuiGrid *g);
/* From event(), for a press, a movement or the wheel; 2 for a second press on
 * the cell cursor. */
int tui_grid_mouse(TuiGrid *g, const TuiEvent *ev);
void tui_grid_go(TuiGrid *g, u16 row, u16 col);
/* A cell shows something else, or a row (col 0xFFFF). */
void tui_grid_damage(TuiGrid *g, u16 row, u16 col);
/* Ends typing: 1 if the text was taken or there was none. */
int tui_grid_done(TuiGrid *g, int accept);
/* In a dialog: gives the control its cells; the grid, to be asked for its
 * cursor. TUI_DM_CHANGE: the cursor moved; TUI_DM_ACTIVATE: Enter or a double
 * click on a cell that cannot be changed. */
TuiGrid *tui_dlg_grid(TuiDlg *d, int id, const TuiGridHost *host, void *ctx,
                      u16 rows, u16 cols);

/* ---- standard dialogs ---- */
#define TUI_MB_OK 0
#define TUI_MB_OKCANCEL 1
#define TUI_MB_YESNO 2
#define TUI_MB_YESNOCANCEL 3
#define TUI_MB_ERROR 0x10       /* error colours, bell */
/* Shows a message (text may contain '\n'); returns IDOK, IDCANCEL, IDYES
 * or IDNO. */
int tui_msgbox(const char *title, const char *text, int flags);
int tui_msgboxf(const char *title, int flags, const char *fmt, ...);
/* The message for a GE_* status, as an error box: "Cannot <what>: <why>". */
void tui_error(const char *what, int status);
/* One-line text prompt; returns IDOK or IDCANCEL. */
int tui_prompt(const char *title, const char *label, char *buf, u16 size);
/* The same for the name of a file, or a command: characters that GUS does not
 * have are refused there, not entered as {u+0141}. */
int tui_prompt_file(const char *title, const char *label, char *buf, u16 size);
/* File dialog: directory tree navigation, file list filtered by extension
 * list ("gw;txt;md", NULL = all), a name field. path holds the initial
 * directory or file on entry and the choice on IDOK. */
#define TUI_FD_OPEN 0
#define TUI_FD_SAVE 1           /* confirms overwriting */
#define TUI_FD_DIR 2            /* choose a directory */
/* DOS: the resources of src/res/NAME.grc are in a file that is not there: its texts
 * are "" and its commands have no name from now on. */
void tui_res_drop(const char *name);
/* The dialog shows the titles of documents: title(path, buf, size), which
 * returns 0 if there is none. And it makes a name that DOS takes of any other
 * that is typed to save: name(path, size, dir, typed, ext), a GE_* code. Set by
 * the session; NULL: without. */
void tui_file_names(int (*title)(const char *, char *, u16),
                    int (*name)(char *, u16, const char *, const char *,
                                const char *));
/* The clipboard for the fields of dialogs, set by the session: put() takes n
 * bytes of text, get() gives up to size - 1 bytes of one line, "" for none.
 * NULL: the fields have none. */
void tui_field_clip(void (*put)(const char *s, u16 n),
                    void (*get)(char *buf, u16 size));
int tui_file_dialog(const char *title, char *path, u16 size,
                    const char *exts, int mode);

/* The export dialog, the same in every program: that to save a file with a list of
 * types. The type decides what is written, whatever the name is. What is offered
 * is a string "pdf;ps;md" of extensions; their names are in STR_X_TYPES. */
#define TUI_EXP_TYPES 12        /* at most */
#define TUI_XO_ROWS 1           /* options, each shown for its types only: */
#define TUI_XO_WIDTH 2          /* csv tsv: all; txt: width */
#define TUI_XO_SMALL 4          /* pdf: small */
#define TUI_XO_VIEW 8           /* every type: view, a line of views */
#define TUI_XO_FORM 16          /* pdf ps pcl prn: form, a line of forms */
#define TUI_XO_CHARS 64         /* csv tsv txt md: io_text_no, always there */
#define TUI_XO_DOTS 32          /* bmp pbm pcx xbm: dots, see PrDrawing.size */
typedef struct TuiExport {
    u16 title, types;           /* STR_*; the title is that of the dialog */
    u16 note;                   /* STR_* beside the types, 0: none */
    u16 views, forms;           /* STR_*, or 0 */
    u8 opts;                    /* TUI_XO_* that the program has */
    /* What is chosen at first, and then by the user. */
    u8 all, small, view, form, dots, width;
    u16 type;                   /* number in types */
    char ext[5];                /* and its extension, set with IDOK */
} TuiExport;
/* path: as for tui_file_dialog(); its extension becomes that of the type. */
int tui_export_dialog(TuiExport *x, char *path, u16 size);
/* Picks one of n strings, which must stay (tui_str() does not); returns the
 * index or -1. */
int tui_pick(const char *title, const char *const *items, int n, int sel);
/* A month from which the user chooses a day with the arrow keys or the mouse.
 * *day (days since 1970, gusdate.h) is highlighted first; GUS_DAY_NONE:
 * today. title NULL: "Date". Returns 1 if a day was chosen, else *day stays. */
int tui_date_pick(const char *title, i32 *day);
/* Reads a date as it is typed (tui_dread.c), the same for all fields:
 *     1980-03-12, 1980/3/12        the year first
 *     12 March 1980, 12-Mar-80, March 12, 1980     three letters are enough
 *     12.3.1980                    with points the day is first
 *     12/3/1980                    in the order of tui_date_dmy
 *     today, tomorrow, +7          from today
 * The year may be missing: this one (12-29 is month and day, 29.12. the other way
 * round). Of two digits 00 to 29 are 2000 to 2029, 30 to 99 are 1930 to 1999.
 * Returns 1, or 0 for anything else; blanks around it do not count. */
int tui_date_read(const char *s, i32 today, i32 *day);
/* 1: 12/3 is the 12th of March, 0: the 3rd of December. The setting
 * "date.order" is dmy or mdy, which is the default. */
extern u8 tui_date_dmy;
/* Names of a month (1 to 12) and a weekday (0 = Sunday), cut to size - 1
 * letters: size 4 gives "Jan", "Mon". */
void tui_month_name(int month, char *buf, u16 size);
void tui_wday_name(int wday, char *buf, u16 size);
/* The weekday that weeks begin on, 1 (Monday) if nobody has said so. */
void tui_week_set(int wday);
int tui_week_begin(void);
/* The day it is here, in local time. */
i32 tui_today(void);
/* The command palette (TK-7): type part of a command's name or title,
 * choose, run. */
void tui_palette(void);
/* Progress for foreground tasks (L3): begin shows a box after 300 ms, or not at
 * all if the rest will take less than a second; the bar moves at most four times
 * a second. What reads or writes a file: app_tell_begin() in app_int.h.
 * update returns GE_CANCEL once the user pressed Esc. Other keys typed under
 * the box (up to 64) are kept, and go in order to the window that was active at
 * the beginning, once the loop runs again. If then a dialog or another window
 * is there instead, they are dropped and the status line says so: a key must
 * not land where the user did not mean it to. */
void tui_progress_begin(const char *title, const char *text);
int tui_progress_update(u16 permille);
/* Another text, such as how much has come; it shows with the next update. */
void tui_progress_text(const char *text);
void tui_progress_end(void);

/* ================= help (TK-10) ================= */
/* Opens the help viewer at a topic of <lib>/gus.hlp ("write.find"), or at
 * the contents for NULL. Topics are plain text with [[topic|links]]. */
void tui_help(const char *topic);
/* Sets the topic that app.help opens until it is changed, NULL = the topic
 * named like the active window's class (in a dialog: "dialogs"). The string
 * is not copied. Returns the topic set before, to be put back. */
const char *tui_help_context(const char *topic);

/* ================= macros (TK-13) ================= */
/* Recording stores every command executed (and typed characters as
 * "type" commands) as text lines. */
int tui_macro_record(const char *path);     /* starts; GE_BUSY if running */
void tui_macro_stop(void);
int tui_macro_recording(void);
/* Plays a macro file: one command line per line, '#' comments. */
int tui_macro_play(const char *path);

#endif
