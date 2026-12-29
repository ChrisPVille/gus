/* tui_int.h -- private to the TUI kit (src/tui/tui_*.c) and its tests:
 * resource access, window internals, modal loops, label drawing.
 *
 * ================= compiled resources =================
 * tools/grc.py writes gusres.c, tables of native u16 values, and gusres.h
 * with their constants. Numbers of commands, strings, menus and dialogs
 * start at 1; 0 means none.
 *
 * TEXT is kept once in up to four pools gr_text0..3 of NUL-terminated
 * strings at even offsets. A text reference is pool << 14 | offset / 2;
 * 0 is the empty string.
 *
 *   gr_cmds[3 * (cmd - 1)]     name, title, help line (references)
 *   gr_cmd_sorted[]            command numbers in the order of their names
 *   gr_cmd_arg[cmd - 1]        1 if the palette should ask for an argument
 *   gr_contexts[kc]            name of a key context
 *   gr_strings[str - 1]        text
 *
 * KEY MAPS, gr_maps[]: bindings with inheritance resolved, sorted by
 * context and key.
 *   ctx[kc] .. ctx[kc + 1]     range of bindings of a context
 *   ents[2 * i]                key code (SK_*)
 *   ents[2 * i + 1]            command; or 0x8000 | j for a command with an
 *                              argument: gr_key_args[2 * j] is the command,
 *                              gr_key_args[2 * j + 1] the argument's text
 *   pref[]                     the bindings sorted by command, those to be
 *                              shown in menus first
 *
 * MENUS, gr_menu_data[] (u16): a menu starts at gr_menus[menu - 1]:
 *   count, then for each popup: label, offset of the popup
 * and a popup is
 *   count, then for each line three values:
 *     label, command, argument text (0 = none)
 *     label, 0, offset of the nested popup
 *     0, 0, 0                  separator
 *
 * DIALOGS, gr_dlg_data[] (u16): a dialog starts at gr_dlgs[dlg - 1]:
 *   title, width << 8 | height (outer size), number of controls,
 *   then for each control six values:
 *     kind << 8 | flags        RC_*, RCF_*
 *     id                       0 for "-"
 *     x << 8 | y               in the client area
 *     width << 8 | height
 *     max                      of edit and combo, else 0
 *     label
 *
 * HELP, the file gus.hlp in the library directory. Numbers are big-endian.
 *   0   8 bytes  "GUSHLP1\n"
 *   8   u16      number of topics
 *   10  u16      index of the contents topic
 *   12           index, sorted by name, HLP_ENTRY bytes for each topic:
 *                  name padded with NULs to HLP_NAME bytes (at least one),
 *                  u32 file offset, u16 length of the topic
 * A topic is its title and '\n', then text lines, each ended by '\n'. A
 * line that starts with a space is shown as it is; any other is a paragraph
 * to be wrapped; paragraphs are separated by empty lines. A link is
 * HLP_LINK topic-name HLP_SHOWN shown-text HLP_ENDLINK.
 */
#ifndef TUI_INT_H
#define TUI_INT_H

#include "gus.h"
#include "gusos.h"
#include "gustui.h"

/* ================= resources (tui_res.c) ================= */

const char *tui_res_text(u16 ref);
/* Help line of a command, "" if it has none. */
const char *tui_cmd_help(u16 cmd);

typedef struct ResItem {
    const char *label;      /* with '&'; "" for a separator */
    u16 cmd;                /* 0 for a separator or nested popup */
    u16 arg;                /* argument text reference, 0 = none */
    u16 sub;                /* popup number of a nested popup */
    u8 is_sub;
} ResItem;

/* Popups in a menu's bar (0 for menu 0 or an unknown one). */
int tui_res_menu_count(u16 menu);
/* Popup i of the bar: returns its popup number and sets *label. */
u16 tui_res_menu_popup(u16 menu, int i, const char **label);
int tui_res_popup_count(u16 popup);
void tui_res_popup_item(u16 popup, int i, ResItem *it);

/* Control kinds. */
#define RC_LABEL 1
#define RC_TEXT 2
#define RC_EDIT 3
#define RC_CHECK 4
#define RC_RADIO 5
#define RC_LIST 6
#define RC_COMBO 7
#define RC_GROUP 8
#define RC_PROGRESS 9
#define RC_BUTTON 10
/* Control flags. */
#define RCF_DEFAULT 0x01    /* button pressed by Enter */
#define RCF_NUM 0x02        /* edit: digits only */
#define RCF_PASSWORD 0x04   /* edit: shows stars */
#define RCF_EDIT 0x08       /* combo: the user may type */

typedef struct ResDlg {
    const char *title;
    u8 w, h;                /* outer size */
    u16 count;              /* controls */
    const u16 *ctl;         /* for tui_res_ctl */
} ResDlg;

typedef struct ResCtl {
    u8 kind, flags;
    u16 id;                 /* 0 = none */
    u8 x, y, w, h;          /* in the client area */
    u16 max;
    const char *label;      /* with '&' */
} ResCtl;

/* Returns 0 for an unknown dialog. */
int tui_res_dlg(u16 dlg, ResDlg *d);
void tui_res_ctl(const ResDlg *d, u16 i, ResCtl *c);

/* ---- help file (tui_hlp.c) ---- */
#define HLP_MAGIC "GUSHLP1\n"
#define HLP_HEAD 12
#define HLP_NAME 32
#define HLP_ENTRY (HLP_NAME + 6)
#define HLP_LINK 1
#define HLP_SHOWN 2
#define HLP_ENDLINK 3
/* Finds a topic (NULL = the contents) in an open help file. Returns GE_OK
 * with the place of its title and text, GE_NOTFOUND, GE_FORMAT or GE_IO. */
int tui_hlp_find(OsFile f, const char *name, u32 *offset, u16 *len);

/* ================= labels with a hot letter ================= */

/* Cells a label takes ('&' marks the hot letter, "&&" is '&'). */
int tui_label_len(const char *s);
/* Its hot letter in lower case, 0 if none. */
int tui_label_hot(const char *s);
/* Draws it in client coordinates of w, or with w NULL on the screen, inside
 * the current clip. Returns its length. */
int tui_label_draw(TuiWin *w, int x, int y, const char *s, ScrAttr a,
                   ScrAttr hot);

/* ================= commands and keys ================= */

/* Runs a command with an argument given as text ("" or NULL = none): a
 * number if it looks like one, else a string. */
int tui_cmd_text(u16 cmd, const char *arg);
/* The same for a key or menu: tells the user if nobody took it. */
void tui_cmd_user(u16 cmd, const char *arg);
/* Runs the queued commands. Returns how many. */
int tui_cmd_run_posted(void);
void tui_cmd_reset(void);

/* Command bound to a key in a context or globally, 0 if none; *arg is its
 * argument text ("" if none). */
u16 tui_key_lookup(int context, u16 key, const char **arg);
/* tui_key_label for a command with an argument text. */
void tui_key_label_arg(u16 cmd, const char *arg, int context, char *buf,
                       u16 size);
/* Key as compared in key maps: Alt+letter in lower case. */
u16 tui_key_norm(u16 key);
/* Loads <config>/keys.gk, if there is one. Returns the number of the first
 * line that is wrong, 0 if all are right. */
int tui_keys_load(void);
void tui_keys_free(void);

/* ================= windows ================= */

#define TW_TITLE_MAX 40
#define TWI_PASSIVE 0x8000  /* flag: never becomes active (menus) */
#define TW_MAX 24           /* windows in all; bounds painting recursion */

struct TuiWin {
    TuiWin *next;           /* the one below */
    const TuiWinClass *cls;
    void *data;
    u16 flags;
    i16 x, y, w, h;         /* outer rectangle, may reach off the screen */
    i16 rx, ry, rw, rh;     /* the same before zooming */
    ScrRect vis;            /* part on the screen, or in the work area */
    ScrRect client;         /* client area, not cut to the screen */
    u32 vpos, vmax, hpos, hmax;
    i16 vthumb, hthumb;     /* offset in the track, -1 = none */
    i16 cx, cy;             /* cursor in the client area */
    u8 cshape;
    char title[TW_TITLE_MAX];
};

/* Top of the z-order, popups included. */
extern TuiWin *tui_wins;
/* Changes whenever a window opens, closes or changes its place in the
 * z-order: whoever walks the list while calling windows must stop then. */
extern u16 tui_win_gen;

/* tui_win_open without making the window active. */
TuiWin *tui_win_create(const TuiWinClass *cls, const char *title, int x,
                       int y, int w, int h, u16 flags, void *data);
/* Closes without asking can_close. */
void tui_win_destroy(TuiWin *w);
/* Moves and sizes a window; sends TUI_EV_RESIZE if its size changed. */
void tui_win_place(TuiWin *w, int x, int y, int cw, int ch);
/* Sends an event to a window's class. Returns 1 if it was consumed. */
int tui_win_send(TuiWin *w, int type, u16 key);
/* Topmost window at a screen position, NULL if none. */
TuiWin *tui_win_at(int x, int y);
/* While set, the cursor of this window is shown, not the active one's. */
void tui_win_cursor_from(TuiWin *w);
/* The screen has a new size: fits all windows to it. */
void tui_win_screen_resized(void);
/* The built-in window.* commands. */
int tui_win_command(u16 cmd);
u8 tui_win_cmd_state(u16 cmd);
/* Mouse event not taken by a modal loop. */
void tui_win_mouse(const ScrEvent *ev);
void tui_win_close_all(void);

/* ---- painting (tui_paint.c) ---- */
/* Set when tui_update() has something to do. */
extern u8 tui_stale;
int tui_rect_cut(ScrRect *r, const ScrRect *a, const ScrRect *b);
/* Marks a screen area for repainting in every window and the background. */
void tui_damage(const ScrRect *r);
/* Marks an area only as far as w is visible in it; w NULL stands for the
 * background: desktop, menu bar and status line. */
void tui_damage_win(TuiWin *w, const ScrRect *r);
/* Asks only for the shadows in an area where the rest is up to date. */
void tui_damage_shade(const ScrRect *r);
/* Forgets the marks of a window that goes away. */
void tui_damage_drop(TuiWin *w);
void tui_damage_all(void);
/* The marks of w move up by n rows with its contents. */
void tui_damage_scroll(TuiWin *w, const ScrRect *band, int n);
/* The frame of w: all of it, or the bars in the right or bottom border. */
#define TF_ALL 0
#define TF_TITLE 1
#define TF_VBAR 2
#define TF_HBAR 3
void tui_damage_frame(TuiWin *w, int part);
/* Area of a popup's shadow: strip 0 on the right, 1 below. */
int tui_shadow_rect(const TuiWin *w, int strip, ScrRect *r);
/* Scroll bars, also those of list controls: offset of the thumb in a bar of
 * len cells (-1 = none), and drawing cell i of a bar of n cells on the
 * screen. */
i16 tui_bar_thumb(u32 pos, u32 max, int len);
void tui_bar_cell(int x, int y, int i, int n, int thumb, int vertical,
                  ScrAttr a);
/* Client and frame sizes: borders at left, top, right, bottom. */
void tui_win_borders(const TuiWin *w, int *l, int *t, int *r, int *b);

/* ================= the loop ================= */

/* A modal loop. The handler sees every event first (keys as delivered by
 * the screen layer) and returns 1 to consume it; others take their normal
 * way. SCR_EV_RESIZE is sent after the windows were fitted, and cannot be
 * consumed. The loop ends when done is set or the application quits. */
typedef struct TuiModal {
    int (*event)(struct TuiModal *m, const ScrEvent *ev);
    void *ctx;
    u8 done;
    struct TuiModal *outer;     /* set by tui_modal_run */
} TuiModal;
void tui_modal_run(TuiModal *m);
/* The innermost modal loop, NULL if none. */
TuiModal *tui_modal(void);
int tui_quitting(void);
/* Sends a key to the active window as if typed. */
void tui_key(u16 key);

/* ================= help and macros ================= */

/* Handles app.help: the topic set by tui_help_context, or dflt, or with
 * dflt NULL the one of the active window. */
void tui_help_here(const char *dflt);
/* 1 if there is help on this topic. */
int tui_help_has(const char *topic);
/* The built-in commands macro.*, type and key. */
int tui_macro_command(u16 cmd, const TuiArg *arg);
u8 tui_macro_cmd_state(u16 cmd);
/* While recording: around running a command (enter returns what leave
 * needs), and for a key the active window took as input. */
int tui_macro_enter(u16 cmd, const TuiArg *arg);
void tui_macro_leave(int token, u16 cmd, const TuiArg *arg, int status);
void tui_macro_key(u16 key);

/* ================= status line and menu bar ================= */

/* Text in place of the hint while it is not NULL (menus, modes). The text
 * is not copied. */
void tui_status_over(const char *text);
void tui_status_paint(void);
/* A key was pressed: removes a message. */
void tui_status_key(void);
void tui_status_tick(void);
void tui_status_reset(void);

void tui_menu_paint_bar(void);
/* Repaints the bar if another menu applies now. Called when the active
 * window or the default menu changes. */
void tui_menu_sync(void);
/* 1 if a title in the menu bar has this hot letter. */
int tui_menu_has_hot(int letter);
void tui_menu_click(const ScrEvent *ev);    /* on row 0 */
/* Lets the user choose a window (window.list). */
void tui_menu_windows(void);
void tui_menu_reset(void);

void tui_theme_default(void);

#endif
