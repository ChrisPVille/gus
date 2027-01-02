/* tui_int.h -- private to the TUI kit (src/tui/tui_*.c) and its tests:
 * resource access, window internals, modal loops, label drawing.
 *
 * ================= compiled resources =================
 * tools/grc.py compiles src/res/ into tables (tui_grc.h) and gusres.h with their
 * constants. Numbers of commands, strings, menus and dialogs start at 1; 0
 * means none.
 *
 * HELP, the file gus.hlp in the library directory. Numbers are big-endian.
 *   0   8 bytes  "GUSHLP2\n"
 *   8   u16      number of topics
 *   10  u16      index of the contents topic
 *   12  u16      number of places
 *   14           index, sorted by name, HLP_ENTRY bytes for each topic:
 *                  name padded with NULs to HLP_NAME bytes (at least one),
 *                  u32 file offset, u16 length of the topic
 *   behind it    places, sorted by what they are for, HLP_PLACE bytes each:
 *                  u16 number of a command, or HLP_DIALOG + that of a dialog,
 *                  u16 index of the topic, u16 offset of a line in the text;
 *                  a command may have several, in order of preference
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

/* A text is valid as said at tui_str() in gustui.h; what a ResItem points to
 * until two other menus have been asked for. */

/* Help line of a command, "" if it has none. */
const char *tui_cmd_help(u16 cmd);
/* 1 if the palette should ask for an argument. */
int tui_cmd_takes_arg(u16 cmd);
/* The i-th command, from 0, in the order of their names. */
u16 tui_cmd_by_name(u16 i);     /* i < tui_cmd_named() */
u16 tui_cmd_named(void);
/* Name of a key context but KC_GLOBAL, "" for one that is unknown. */
const char *tui_res_context(u16 kc);
/* Frees what is kept in memory; it is loaded again when needed. */
void tui_res_free(void);

typedef struct ResItem {
    const char *label;      /* with '&'; "" for a separator */
    u16 cmd;                /* 0 for a separator or nested popup */
    const char *arg;        /* argument, "" = none */
    u16 sub;                /* popup number of a nested popup */
    u8 is_sub;
} ResItem;

/* Popups in a menu's bar (0 for menu 0 or an unknown one). */
int tui_res_menu_count(u16 menu);
/* Popup i of the bar: returns its popup number and sets *label. */
u16 tui_res_menu_popup(u16 menu, int i, const char **label);
int tui_res_popup_count(u16 menu, u16 popup);
void tui_res_popup_item(u16 menu, u16 popup, int i, ResItem *it);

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
#define RC_TABS 11          /* the label: "&One|T&wo" */
#define RC_TREE 12
#define RC_GRID 13
/* Control flags. */
#define RCF_DEFAULT 0x01    /* button pressed by Enter */
#define RCF_NUM 0x02        /* edit: digits only */
#define RCF_PASSWORD 0x04   /* edit: shows stars */
#define RCF_EDIT 0x08       /* combo: the user may type */
#define RCF_FILE 0x20       /* edit: the name of a file, a printer or the like:
                             * no {u+0141} */
#define RCF_WITH 0x10       /* goes with the marked control before it in its
                             * row, whose letter reaches it, too */

typedef struct ResDlg {
    const char *title;
    u8 w, h;                /* outer size */
    u16 count;              /* controls */
    const u8 *blob;         /* for tui_res_ctl */
    void *mem;              /* mem_pfree() it when the texts are done with */
} ResDlg;

typedef struct ResCtl {
    u8 kind, flags;
    u16 id;                 /* 0 = none */
    u8 x, y, w, h;          /* in the client area */
    u16 max;
    const char *label;      /* with '&' */
    u8 page;                /* of the tabs, 0: on all */
} ResCtl;

/* Returns 0 for an unknown dialog, or without memory. */
int tui_res_dlg(u16 dlg, ResDlg *d);
void tui_res_ctl(const ResDlg *d, u16 i, ResCtl *c);

/* ---- help file (tui_hlp.c) ---- */
#define HLP_MAGIC "GUSHLP2\n"
#define HLP_HEAD 14
#define HLP_NAME 32
#define HLP_ENTRY (HLP_NAME + 6)
#define HLP_PLACE 6
#define HLP_DIALOG 0x8000
#define HLP_LINK 1
#define HLP_SHOWN 2
#define HLP_ENDLINK 3
/* Finds a topic (NULL = the contents) in an open help file. Returns GE_OK
 * with the place of its title and text, GE_NOTFOUND, GE_FORMAT or GE_IO. */
int tui_hlp_find(OsFile f, const char *name, u32 *offset, u16 *len);
/* The place for a command or a dialog (HLP_DIALOG + number): the topic,
 * name[HLP_NAME], and where the line begins behind its title. Of several the
 * one of the program `prog` ("calc" has calc and calc.*), else the first. */
int tui_hlp_place(OsFile f, u16 what, const char *prog, char *name, u16 *at);
/* For the printed manual (src/app/appman.c): opens the help file; the number of
 * topics, or an error; topic i of the index, name[HLP_NAME]. */
OsFile tui_hlp_open(void);
int tui_hlp_count(OsFile f);
int tui_hlp_entry(OsFile f, u16 i, char *name, u32 *offset, u16 *len);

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
/* 1 if the key begins a sequence of two (tui_key_lookup() finds nothing for
 * it); then the command of the two together. */
int tui_key_prefix(int context, u16 key);
u16 tui_key_second(int context, u16 first, u16 key, const char **arg);
/* Key as compared in key maps: Alt+letter in lower case. */
u16 tui_key_norm(u16 key);
/* One line of a key map as in keys.gk, which it changes. GE_OK, or why not:
 * GE_FORMAT a wrong number of words, GE_NOTFOUND the context, GE_RANGE the
 * key, GE_UNSUPPORTED the command. With b NULL nothing is said about it. */
typedef struct TuiKeyLine {
    u16 context;
    u16 first, key;         /* first: 0 for a key alone */
    u16 cmd;                /* 0: the key does nothing */
    const char *arg;
} TuiKeyLine;
int tui_key_line(char *line, TuiKeyLine *b);    /* GE_EOF: an empty one */
#define TUI_KEYS_MAX 128        /* keys that a user's map can have */
#define TUI_KEYS_LINE 120       /* bytes of a line of it, with the NUL */
/* "Ctrl+K S" of a sequence, or a key alone (first 0), as it is typed here. */
void tui_key_pair_name(u16 first, u16 key, char *buf, u16 size);
/* The built-in maps: name of map i, "" behind the last; binding k of it, sorted
 * by context, 0 behind the last. Loads that map. */
const char *tui_keymap_name(u16 i);
int tui_keymap_entry(u16 i, u16 k, TuiKeyLine *b);
/* Loads <config>/keys.gk, if there is one. Returns the number of the first
 * line that is wrong, 0 if all are right. */
int tui_keys_load(void);
void tui_keys_free(void);
/* Frees the compiled map in memory. */
void tui_keymap_free(void);

/* ================= windows ================= */

#define TW_TITLE_MAX 40         /* of a box */
#define TW_CAPTION_MAX 128      /* of a window: a screen may be that wide */
#define TWI_PASSIVE 0x8000  /* flag: never becomes active (menus) */
#define TWI_FLAT 0x4000     /* flag: a popup without a shadow */
#define TWI_GOING 0x1000    /* flag: its class is freeing what belongs to it */
#define TWI_SAID 0x2000     /* flag: linear mode has told of it */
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
    /* The windows of a document are numbered: see tui_win_caption(). */
    const void *doc;        /* which it shows, NULL: none */
    u8 no;                  /* number among its windows */
    u8 name_n, no_n, ro_n;  /* characters of title: the name, the number if it
                             * is shown, "(read only)"; the rest may be cut */
    u8 edge_n;
    u8 *edge;               /* tui_win_edge(): edge_n of them, or NULL */
    char title[TW_CAPTION_MAX];
};

/* Top of the z-order, popups included. */
extern TuiWin *tui_wins;
/* Changes whenever a window opens, closes or changes its place in the
 * z-order: whoever walks the list while calling windows must stop then. */
extern u16 tui_win_gen;

/* The title, or what of it fits into max cells: first the end is cut, then the
 * name, each with '>' at the place, the marks between them never if there is
 * room for any. buf: TW_CAPTION_MAX bytes. */
void tui_title_fit(const TuiWin *w, int max, char *buf);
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
/* That window, or the active one. */
TuiWin *tui_win_keys(void);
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
int tui_rect_inside(const ScrRect *a, const ScrRect *b);    /* a in b */
/* 1 if the union of the two is a rectangle. */
int tui_rect_joins(const ScrRect *a, const ScrRect *b);
void tui_rect_unite(ScrRect *a, const ScrRect *b);
/* Marks a screen area for repainting in every window and the background. */
void tui_damage(const ScrRect *r);
/* Marks an area only as far as w is visible in it; w NULL stands for the
 * background: desktop, menu bar and status line. */
void tui_damage_win(TuiWin *w, const ScrRect *r);
void tui_edge_paint(const TuiWin *w, const ScrRect *r);    /* tui_edge.c */
/* Asks only for the shadows in an area where the rest is up to date. */
void tui_damage_shade(const ScrRect *r);
/* Forgets the marks of a window that goes away. */
void tui_damage_drop(TuiWin *w);
void tui_damage_all(void);
/* The marks of w in an area move left by dx and up by dy with its contents. */
void tui_damage_move(TuiWin *w, const ScrRect *area, int dx, int dy);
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

/* ---- painting in slices (tui_slice.c) ---- */
/* Areas that wait: while there is one, idle time belongs to them. Ask this
 * before a call of the next two: on DOS they lie in an overlay. */
extern u8 tui_nlaters;
/* Areas inside r (client coordinates; NULL: all) of w need no painting
 * later. */
void tui_later_forget(const TuiWin *w, const ScrRect *r);
/* What waits to be painted moves with the contents of an area (on the
 * screen). */
void tui_later_move(TuiWin *w, const ScrRect *area, int dx, int dy);

/* ================= the loop ================= */

/* A modal loop. The handler sees every event first (keys as delivered by
 * the screen layer) and returns 1 to consume it; others take their normal
 * way. SCR_EV_RESIZE is sent after the windows were fitted, and cannot be
 * consumed. The loop ends when done is set or the application quits. */
typedef struct TuiModal {
    int (*event)(struct TuiModal *m, const ScrEvent *ev);
    void *ctx;
    u8 done;
    u8 tags;                    /* it takes SCR_EV_NOCHAR for a TUI_EV_TAG, */
    u8 through;                 /* or the window does, as it takes the keys */
    struct TuiModal *outer;     /* set by tui_modal_run */
} TuiModal;
void tui_modal_run(TuiModal *m);
/* The innermost modal loop, NULL if none. */
TuiModal *tui_modal(void);
int tui_quitting(void);
/* Sends a key to the active window as if typed. */
void tui_key(u16 key);
extern u8 tui_ctrl_w;           /* Ctrl+W, once Save, has closed a window */

/* For tests: makes as if the user had paused; 1 if nothing is left to paint and
 * all idle work has said since that it has nothing to do. */
int tui_settled(void);

/* The clock of tui_twice: os_ticks(), but in tests of double clicks, which a
 * slow machine may not manage within TUI_TWICE_MS. */
extern u32 (*tui_press_clock)(void);

/* ---- the progress box (tui_std.c) ---- */
/* Its clock: os_ticks(), but in the tests of its times. */
extern u32 (*tui_progress_clock)(void);

/* ---- keys that wait (tui_ahead.c) ---- */
/* Not 0 while there are any that can be handed out. Ask this
 * before a call of the others: on DOS they lie in an overlay. */
extern u8 tui_nahead;
/* The window that is to get them; NULL once it is closed. */
extern TuiWin *tui_ahead_win;
/* A task with a progress box begins: what is typed meanwhile is for the window
 * that is active now, in the loop that runs now. */
void tui_ahead_begin(void);
/* Keeps a key. Of more than 64 the rest is lost, and the user told. */
void tui_ahead_put(u16 key);
int tui_ahead_room(u16 n);      /* 0, and the user is told, if not so many go in */
/* The next one, as an event. Returns 0 if there is none (for now). If another
 * window or a dialog is there when the first is asked for, all are dropped and
 * the user is told so. */
int tui_ahead_next(ScrEvent *ev);
/* A box m opened by itself, in idle work, while the user was typing: until he
 * pauses, keys are kept for the window active before in the loop `outer`. They
 * wait until the box is closed. */
void tui_ahead_hold(const TuiModal *m, TuiModal *outer, TuiWin *active);
/* Set until that pause: a key is then offered to tui_ahead_keep(), which
 * returns 1 if it kept it. */
extern u8 tui_ahead_guard;
int tui_ahead_keep(u16 key);
void tui_ahead_closed(const TuiModal *m);
/* So long after the last key the user counts as typing (ms); 0 in tests whose
 * keys are for the box. */
extern u16 tui_typing_ms;

/* ================= help and macros ================= */

/* Handles app.help: the topic set by tui_help_context, or else the one of the
 * active window. */
void tui_help_here(void);
/* Help over a dialog, by its number in the resources (0: made at run time): its
 * own place, that of the command that runs, the topic that is set, or
 * "dialogs". */
void tui_help_dialog(u16 dlg);
/* Help on a command: its place, or "menus". */
void tui_help_command(u16 cmd);
/* The command that runs, 0 if none (tui_cmd.c). */
extern u16 tui_cmd_now;
/* The built-in commands macro.*, type and key. */
int tui_macro_command(u16 cmd, const TuiArg *arg);
u8 tui_macro_cmd_state(u16 cmd);
/* While recording: around running a command (enter returns what leave
 * needs), and for a key the active window took as input. */
int tui_macro_enter(u16 cmd, const TuiArg *arg);
void tui_macro_leave(int token, u16 cmd, const TuiArg *arg, int status);
void tui_macro_key(u16 key);

/* ================= dates ================= */

/* What tui_today() gives, for tests that compare screens; GUS_DAY_NONE: the
 * day it is. */
extern i32 tui_day_fixed;

/* ---- characters above 127 (tui_chars.c) ---- */
/* One came that GUS cannot take: its Unicode number, or 0 for a byte that the
 * terminal should not send. */
void tui_no_char(u32 u);
void tui_no_char_ahead(u32 u);  /* under a progress box */
/* Tells of them, in the next pause; tui_no_chars: there are some. */
void tui_no_char_tell(void);
extern u8 tui_no_chars;
/* Shows the name of the character under the cursor; 0: takes it away. */
void tui_char_tell(u8 c);

/* ================= linear mode (tui_lin.c, TK-15) ================= */
/* All of this only while tui_linear is set: on DOS it lies in an overlay. */
/* At the end of tui_update(): tells what is new. */
void tui_lin_update(void);
/* The commands app.where and app.read; the second from any loop: 1 if the key
 * is one of theirs. app.where twice is app.read. */
void tui_lin_where(void);
void tui_lin_read(void);
int tui_lin_key(u16 key);
void tui_lin_end(void);
/* TUI_EV_LINE for a dialog and an open drop-down list. */
struct TuiDlg;
void tui_lin_dlg(struct TuiDlg *d, u16 what);
void tui_lin_drop(struct TuiDlg *d, u16 what);
/* The menu bar with no popup open: 1 if the user is there. */
#define TUI_LN_NONE 0           /* only asks */
int tui_menu_line(u16 what);
/* Adds the cell of the cursor to a line that has a label: "Column, row 3: text".
 * Returns the cursor in it while text is typed, else -1. */
int tui_grid_line(const TuiGrid *g, char *buf, u16 size);

/* ================= status line and menu bar ================= */

/* Text in place of the hint while it is not NULL (menus, modes). The text
 * is not copied. */
void tui_status_over(const char *text);
/* The same for the help of a menu item: fields far from it stay. */
#ifdef GUS_DOS
#define tui_status_menu(text) tui_status_over(text)
#else
void tui_status_menu(const char *text);
#endif
/* What is shown so, NULL if nothing; good until the next call. */
const char *tui_status_is_over(void);
/* The same for a text with what the user typed: tildes are shown. */
void tui_status_ask(const char *text);
/* A note like tui_status_note(), for the name of the character at the cursor: a
 * note of the window goes before it, and neither takes the other away. */
int tui_status_name(const char *text);
/* Whether such a name is shown. */
int tui_status_named(void);
void tui_status_paint(void);
/* A dialog opens or closes: its keys are shown meanwhile. */
void tui_status_dialog(int open);
/* A key was pressed: a message goes, as soon as the typing pauses. */
void tui_status_key(void);
/* In idle time: takes it away. */
void tui_status_idle(void);
void tui_status_tick(void);
/* 1 while a message is shown that ticks take away. */
int tui_status_timed(void);
/* 1 if there is a message since the last key. */
int tui_status_said(void);
extern char tui_stat_msg[];    /* that message */
void tui_status_reset(void);
/* The keys that the hint names may be others now. */
void tui_status_new_keys(void);

void tui_menu_paint_bar(void);
/* Repaints the bar if another menu applies now. Called when the active
 * window or the default menu changes. */
void tui_menu_sync(void);
/* 1 if a title in the menu bar has this hot letter. */
int tui_menu_has_hot(int letter);
void tui_menu_click(const ScrEvent *ev);    /* on row 0 */
/* The right button was pressed there and the window made nothing of it: runs
 * app.context. */
void tui_menu_context(int x, int y);
/* What app.context does unless the window or its module does it. */
void tui_menu_here(void);
/* Lets the user choose a window (window.list). */
void tui_menu_windows(void);
void tui_menu_reset(void);

void tui_theme_default(void);

#endif
