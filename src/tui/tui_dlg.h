/* tui_dlg.h -- private to dialogs (tui_dlg.c), their controls (tui_ctl.c)
 * and the standard dialogs (tui_std.c, tui_file.c, tui_pal.c).
 *
 * A dialog and all state of its controls is one mem_palloc'd block:
 * TuiDlg, the Ctl array, then the text buffers. The window exists only
 * while the dialog is shown, so controls can be read afterwards.
 */
#ifndef TUI_DLG_H
#define TUI_DLG_H

#include "tui_int.h"

#define CS_OFF 0x01         /* disabled */
#define CS_HIDDEN 0x02
#define CS_ON 0x04          /* check or radio button is set */
#define CS_SELALL 0x08      /* field: typing replaces the text */
#define CS_AWAY 0x10        /* on another page of the tabs */
#define CS_GONE (CS_HIDDEN | CS_AWAY)

/* Rows of a list or of a combo's drop-down. */
typedef struct ListView {
    u16 count, sel, top;
    u8 w, h;                /* cells; the last column is the scroll bar */
} ListView;

typedef struct Ctl {
    u8 kind, flags;         /* RC_*, RCF_* */
    u8 st;                  /* CS_* */
    u8 hot;                 /* hot letter in lower case, 0 = none */
    u8 x, y, w, h;
    u16 id;
    u16 cap;                /* bytes at buf */
    char *buf;              /* text that can change, NULL = none */
    const char *text;       /* label or contents: a resource or buf */
    u16 max;                /* field: characters allowed */
    u16 len, cur, left;     /* field: length, cursor, first one shown */
    u16 permille;
    ListView lv;            /* tabs: count and sel are of the pages */
    u8 page;                /* of the tabs it is on, 0: on all */
    TuiListFn fn;
    TuiTreeFn node;         /* tree */
    void *ctx;              /* grid: its TuiGrid */
} Ctl;

struct TuiDlg {
    TuiModal m;             /* must be first */
    TuiDlgProc proc;
    void *ctx;
    TuiWin *win;            /* NULL while not shown */
    char title[TW_TITLE_MAX];
    void *res;              /* the resource it was made from, or NULL */
    int (*idle)(void *ctx); /* background work, like a window's */
    int result;
    u8 w, h;                /* outer size */
    u8 inited, ended;
    u8 error;               /* in error colours */
    u16 no;                 /* in the resources, 0: made at run time */
    u8 letter;              /* the menu key came: the next key is a letter */
    i16 n;                  /* controls */
    i16 focus;              /* -1 = none */
    i16 armed;              /* button or list the mouse went down on */
    u8 once;                /* a click on a row of a list chooses it */
    i16 link;               /* list moved by the arrow keys of a field */
    TuiWin *drop;           /* open drop-down list of the focused combo */
    ListView dlv;
    u32 click_at;           /* for double clicks */
    Ctl ctl[1];
};

/* ---- tui_dlg.c ---- */
/* tui_dlg_create() for a dialog made at run time: rd has the title, the outer
 * size and the count, ctl the controls. All is copied. */
TuiDlg *tui_dlg_build(const ResDlg *rd, const ResCtl *ctl, TuiDlgProc proc,
                      void *ctx);
int tui_dlg_index(const TuiDlg *d, int id);     /* -1 if unknown */
/* Before showing: title (copied); outer size; place of a control, w = 0 hides it. */
void tui_dlg_title(TuiDlg *d, const char *title);
void tui_dlg_size(TuiDlg *d, int w, int h);
void tui_dlg_place(TuiDlg *d, int id, int x, int y, int w, int h);
/* Shows a text without copying it. */
void tui_dlg_text_ref(TuiDlg *d, int id, const char *s);
/* Limits a field to n characters (no more than its max=). */
void tui_dlg_limit(TuiDlg *d, int id, u16 n);
/* Up, Down, PgUp and PgDn in a field move the selection of a list. */
void tui_dlg_link(TuiDlg *d, int list_id);
/* tui_dlg_list for rows that differ only from `from` on; selects the
 * first. */
void tui_dlg_list_from(TuiDlg *d, int id, u16 count, u16 from);
/* The list has more rows behind those it had; the selection stays. */
void tui_dlg_list_more(TuiDlg *d, int id, u16 count);
/* Opens the window; a passive one never gets the focus. 0 = no memory. */
int tui_dlg_show(TuiDlg *d, int passive);
void tui_dlg_hide(TuiDlg *d);
void tui_dlg_notify(TuiDlg *d, int msg, int i);     /* control by index */
/* Shows page n (from 0) of the tabs, which are control i. */
void tui_dlg_page(TuiDlg *d, int i, int n);

/* ---- tui_ctl.c ---- */
/* Paints what the clip of the dialog's window asks for. */
void tui_ctl_paint(TuiDlg *d);
/* Marks control i for painting. */
void tui_ctl_damage(TuiDlg *d, int i);
/* Puts the cursor where control d->focus wants it. */
void tui_ctl_cursor(TuiDlg *d);
/* 1 if letters typed at the control are its own. */
int tui_ctl_takes_letters(const Ctl *c);
/* 1 for a list and a tree. */
int tui_ctl_is_list(const Ctl *c);
/* The keys of a tree that open and close: 1 if used. */
int tui_ctl_tree_key(TuiDlg *d, int i, u16 key);
/* Name n of tabs: its length, *at where it begins. */
int tui_ctl_tab(const Ctl *c, int n, const char **at);
/* The page whose name is at cell x or has a hot letter; -1. */
int tui_ctl_tab_find(const Ctl *c, int x, int letter);
/* The grid of a control, put where the control is; NULL for others. */
TuiGrid *tui_ctl_grid(TuiDlg *d, int i);
/* 1 if the control is a field to type into. */
int tui_ctl_is_field(const Ctl *c);
/* Text of a row of a list or combo; valid until the next call. */
const char *tui_ctl_row(const Ctl *c, u16 row);
/* A field's text was replaced from outside. */
void tui_ctl_field_reset(TuiDlg *d, int i);
/* Keys, already translated by the caller. Return 1 if used. */
int tui_ctl_field_key(TuiDlg *d, int i, u16 key);
/* Puts tui_tag in: sets tui_tag_did. */
void tui_ctl_field_tag(TuiDlg *d, int i);
/* Cut, copy and paste, on the keys they have in texts. 1: it was one. */
int tui_ctl_field_clip(TuiDlg *d, int i, u16 key);
int tui_ctl_list_key(TuiDlg *d, int i, u16 key);
/* Selects a row and tells the dialog. */
void tui_ctl_list_go(TuiDlg *d, int i, u16 row);
/* Moves the first row so that the selected one shows. 1 if it moved. */
int tui_ctl_list_fit(ListView *v);
/* Mouse in client coordinates of the control. */
void tui_ctl_field_click(TuiDlg *d, int i, int x);
/* On a list: 1 if a row was hit and selected. */
int tui_ctl_list_click(TuiDlg *d, int i, int x, int y);
/* The drop-down list of combo i, which has the focus. */
void tui_ctl_drop_open(TuiDlg *d, int i);
void tui_ctl_drop_close(TuiDlg *d, int accept);
void tui_ctl_drop_key(TuiDlg *d, u16 key);
void tui_ctl_drop_mouse(TuiDlg *d, const ScrEvent *ev);

/* ---- tui_exp.c: what the export dialog has more than that for files ---- */
typedef struct TuiExpDlg TuiExpDlg;
TuiExpDlg *tui_exp_new(TuiExport *x);           /* mem_pfree() */
const char *tui_exp_exts(const TuiExpDlg *e);   /* all, "pdf;ps" */
const char *tui_exp_ext(const TuiExpDlg *e);    /* of the chosen type */
/* Fills the controls, when the field has its name. */
void tui_exp_begin(TuiExpDlg *e, TuiDlg *d);
/* Control id has changed: the name follows the type, the type the name. */
void tui_exp_change(TuiExpDlg *e, TuiDlg *d, int id);
/* Takes the options. 1: one is wrong, and the user knows. */
int tui_exp_done(TuiExpDlg *e, TuiDlg *d);

/* ---- tui_pal.c ---- */
/* Commands looked at in one slice; the tests take fewer. */
extern u16 tui_pal_slice;

/* ---- tui_std.c ---- */
/* Length of the first line of s when wrapped to width cells; *next is where
 * the rest starts, NULL if there is none. */
int tui_wrap(const char *s, int width, const char **next);
/* Why a GE_* status failed, in the user's words. */
const char *tui_reason(int status);
/* The directory of the file chosen last with tui_file_dialog, or set by who has
 * another to begin in; NULL: none yet. tui_file_at(NULL) forgets it. */
extern char *tui_file_last;
void tui_file_at(const char *dir);

#endif
