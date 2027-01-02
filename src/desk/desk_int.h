/* desk_int.h -- private to Desk and its tests. */
#ifndef DESK_INT_H
#define DESK_INT_H

#include "gusdesk.h"
#include "gusos.h"
#include "gusmem.h"
#include "guscore.h"

/* ================= a pane's listing (dkpane.c) =================
 * The entries lie in one gusmem block in the order they were read; a second
 * block holds their offsets in the order they are shown. Reading goes in
 * slices, each entry being put in its place, so that the listing can be
 * shown and used at any time. The tree uses the same structure: its entries
 * are the directories shown, each with its depth. */
#define DK_MAX 1000             /* entries of a pane */
#define DK_DEPTH 24             /* levels of the tree */

#define DKF_DIR 0x01
#define DKF_TAG 0x02
#define DKF_OPEN 0x04           /* tree: its branch is shown */
#define DKF_UP 0x08             /* the ".." entry */
#define DKF_PART 0x10           /* size and time are not known yet */
#define DKF_SEEN 0x20           /* dk_pane_unseen has given it */

typedef struct DkEnt {
    u32 size, mtime;
    u8 flags, depth;
    char name[OS_NAME_MAX];
} DkEnt;

enum { DK_BY_NAME, DK_BY_EXT, DK_BY_SIZE, DK_BY_DATE };

typedef struct DkPane {
    char dir[GUS_PATH_MAX];     /* shown; for the tree the root */
    MemH ents, index;
    u16 used, cap;              /* bytes in ents */
    u16 count, ntag;
    u16 cur, top, rows;         /* highlighted, first shown, rows shown */
    u16 lo, hi;                 /* entries of the directory being read */
    u8 sort, tree, hidden;
    u8 more;                    /* not all entries fit */
    u8 reading;
    u8 level;                   /* depth of the entries being read */
    u8 anchored;                /* cur stays with its entry */
    u8 resort;                  /* to be sorted when all are known */
    u16 parts;                  /* entries with DKF_PART */
    u16 low;                    /* entries before it are as last painted */
    char want[OS_NAME_MAX];     /* to be highlighted when it comes */
    u16 instead;                /* the place highlighted if it does not */
    char goal[GUS_PATH_MAX];    /* tree: what is left of the way to it */
    OsDir od;
} DkPane;

int dk_pane_init(DkPane *p);
void dk_pane_free(DkPane *p);
/* Shows a directory (full path) as a list and highlights an entry (NULL =
 * the first). Reads for a moment; the rest is left to dk_pane_slice. If the
 * directory cannot be opened the pane stays as it is. */
int dk_pane_list(DkPane *p, const char *dir, const char *want);
/* Shows the directory `from` lists, without reading it again. Returns 0 if
 * that is not possible: it is still being read, or there is no memory. */
int dk_pane_copy(DkPane *p, const DkPane *from);
/* Shows the tree opened down to a directory. */
int dk_pane_tree(DkPane *p, const char *dir);
/* Reads for about ms milliseconds. Returns 1 if there is more to read. */
int dk_pane_slice(DkPane *p, u16 ms);
void dk_pane_finish(DkPane *p);
/* The names come first, sizes and times (a system call each) when there is
 * nothing else to do, those of the rows shown before others. Works for about
 * ms milliseconds if p->parts is not 0. *first is the first row shown that
 * is complete now; returns how many are. If the entries were waiting to be
 * sorted by size or time, that is done after the last one. */
int dk_pane_details(DkPane *p, u16 ms, u16 *first);
/* The next file on the screen that this has not given before: its place, or -1. */
int dk_pane_unseen(DkPane *p);
/* Reads the size and time of this file again. Its row on the screen, or -1. */
int dk_pane_again(DkPane *p, const char *name);
/* Reads the same again; the highlight stays, or goes to `want`. */
int dk_pane_refresh(DkPane *p, const char *want);
void dk_pane_get(const DkPane *p, u16 i, DkEnt *e);
/* Local date when an entry was changed: only year, month and day. */
void dk_pane_date(DkPane *p, u16 i, GusDate *d);
/* Full path of an entry; for ".." the parent directory. */
int dk_pane_path(const DkPane *p, u16 i, char *buf, u16 size);
/* The directory commands work in: the one listed, or the one highlighted
 * in the tree. */
int dk_pane_dir(const DkPane *p, char *buf, u16 size);
void dk_pane_tag(DkPane *p, u16 i, int on);
/* By size or time it may have to wait for them: then p->resort is set. */
void dk_pane_sort(DkPane *p, int mode);
/* Moves the highlight; keeps it on the screen. Returns 1 if the first row
 * changed. */
int dk_pane_go(DkPane *p, i32 row);
int dk_pane_fit(DkPane *p);
/* Next entry after `from` whose name starts with these letters, -1 = none. */
int dk_pane_find(const DkPane *p, const char *prefix, u16 from);
/* Tree: opens or closes the branch of an entry. */
int dk_pane_expand(DkPane *p, u16 i);
void dk_pane_collapse(DkPane *p, u16 i);
u16 dk_pane_parent(const DkPane *p, u16 i);     /* tree: i if none */

/* ================= paths (dkops.c) ================= */
/* Full path of what was typed, seen from dir: "." and ".." are resolved. */
int dk_resolve(char *buf, u16 size, const char *dir, const char *typed);
/* Cuts the last element off a full path. Returns it, NULL at the root. */
const char *dk_cut_last(char *path);
/* 1 if the path cannot be cut further ("/" or "C:/"). */
int dk_is_root(const char *path);

/* ================= operations on files (dkops.c) =================
 * Each asks what it needs to know, tells the user what failed and returns 1
 * if directories may have changed. from is the pane worked in, to the
 * other one. */
int dk_op_copy(DkPane *from, const DkPane *to, int move);
int dk_op_delete(DkPane *p);
/* These set name to the entry to be highlighted then. */
int dk_op_rename(DkPane *p, char *name, u16 size);
int dk_op_mkdir(DkPane *p, char *name, u16 size);
void dk_op_info(DkPane *p);

/* Archives and DOS floppies (dkpack.c): CMD_PACK_*, and CMD_SYNC_EXPORT. p shows a list. Returns 1
 * if directories may have changed. */
int dk_pack_command(u16 cmd, DkPane *p);

/* ================= windows ================= */
int dk_home_open(void);
/* The time that gives the date in the home window; for tests. */
extern u32 (*dk_now)(void);
/* The version the home window names; tests have one that stays. */
extern const char *dk_version;
/* How many days ahead it shows tasks (the setting desk.days). */
int dk_days(void);
/* dir NULL: where the user's documents are, or with desk.trash the trash. */
int dk_files_open(const char *dir);
/* 1 while a pane is not complete; for tests and benchmarks. */
int dk_files_busy(void);
void dk_settings(void);
/* 1 while files are being searched; for tests. */
int dk_search_busy(void);
/* Runs a shell command on the whole screen. */
int dk_run(const char *cmd);
/* Waits for a key after a command; tests put their own here. */
extern void (*dk_wait_key)(void);

/* The hint line: fmt has a %s for the key of each command (at most 6, 0
 * ends the list). */
void dk_hint(u16 fmt, int context, const u16 *cmds);
/* The same text, into buf. */
void dk_keys(char *buf, u16 size, u16 fmt, int context, const u16 *cmds);
/* Row i of a text of several lines. */
void dk_line(const char *text, int i, char *buf, u16 size);
/* An attribute with the colours of one role and the monochrome look of
 * another. */
ScrAttr dk_attr(int color_role, int mono_role);
/* Draws a text in a field of w cells; what does not fit is cut with an
 * ellipsis. Returns the cells the text takes. */
int dk_cell(TuiWin *w, int x, int y, int width, const char *s, ScrAttr text,
            ScrAttr rest);

/* Runs a dialog with a help topic; the id that ended it. */
int dk_dialog(u16 res, TuiDlgProc proc, void *ctx, const char *topic);

/* ================= a window with a list (dklist.c) =================
 * The host's class is DK_LIST_CLASS: its name is the help topic. */
typedef struct DkList DkList;
typedef struct DkListHost {
    const TuiWinClass *cls;
    u16 hint;                   /* STR_* for the status line, 0: none */
    const u16 *hint_keys;       /* as dk_hint() wants them */
    const u16 *commands;        /* what command() knows while there are rows, up
                                 * to a 0: for menus */
    void (*head)(DkList *l, char *buf, u16 size);
    /* The text of a row; returns its role (TR_TEXT, ...). Or the row is
     * painted by the host at y of the window. */
    int (*row)(DkList *l, u16 i, char *buf, u16 size);
    void (*paint)(DkList *l, u16 i, int y, int width);
    int (*command)(DkList *l, u16 cmd);     /* CMD_DESK_SELECT: Enter */
    /* A slice of work while busy is set: 1 if there is more now. */
    int (*idle)(DkList *l);
    void (*destroy)(DkList *l);             /* frees ctx */
} DkListHost;
struct DkList {
    TuiWin *win;
    const DkListHost *host;
    void *ctx;
    u16 count, cur, top;
    u8 busy;
};
/* NULL, and the user knows, if there is no memory. */
DkList *dk_list_open(const DkListHost *host, void *ctx, const char *title);
void dk_list_go(DkList *l, i32 i);
void dk_list_count(DkList *l, u16 n);   /* there are more rows, or fewer */
void dk_list_refresh(DkList *l);
void dk_list_head(DkList *l);
void dk_list_paint(TuiWin *w);
int dk_list_event(TuiWin *w, const TuiEvent *ev);
int dk_list_command(TuiWin *w, u16 cmd, const TuiArg *arg);
u8 dk_list_state(TuiWin *w, u16 cmd);
void dk_list_destroy(TuiWin *w);
int dk_list_idle(TuiWin *w);
#define DK_LIST_CLASS(name, menu) { \
    name, KC_DKLIST, menu, dk_list_paint, dk_list_event, dk_list_command, \
    dk_list_state, NULL, dk_list_destroy, dk_list_idle }

/* ================= the print queue, notifications (dkqueue.c) ============ */
typedef struct DkJob {
    char rank[8], owner[12];
    u32 number, size;
    char file[40];
} DkJob;
/* A line of what lpq prints, which it changes. *kind is 0 at first and then
 * says how the columns lie. 1: a job. */
int dk_lpq_line(char *line, int *kind, DkJob *j);
int dk_queue(void);
int dk_notices(void);

/* ================= who changed what (dkact.c) ================= */
/* A document, or a directory with all below it; NULL: the user's documents. */
int dk_activity(const char *path);

/* ================= two documents side by side (dkcmp.c) ================= */
/* Opens the window. b NULL: asks for the other file. */
int dk_compare(const char *a, const char *b);
/* Asks for a version of the file at path and compares them. */
int dk_compare_version(const char *path);

/* ================= locks, and how long versions stay (dkkeep.c) ========== */
/* Asks before it takes over the lock of a document. */
int dk_unlock(const char *path);
void dk_keep_settings(void);
/* The policy: whether a version of this time is kept, if the one kept before it
 * is of the time `kept` (0: there is none). Asked from the oldest on. */
int dk_keep_version(u32 now, u32 kept, u32 time);
u32 dk_keep_bytes(void);        /* of a journal, unless its document says */
void dk_keep_apply(void);       /* tells the document service */

/* ================= the search index (dkindex.c) ================= */
int dk_index(void);
#ifdef GUS_FULL
void dk_index_use(void);        /* the settings, for the searches from now on */
#endif
/* Has the modules teach the search their files (dksearch.c). */
void dk_find_types(void);

/* The commands of src/res/deskx.grc: from a list with the pane worked in, or with
 * p NULL from anywhere. GE_UNSUPPORTED: none of them. *changed (may be NULL):
 * directories may have. */
int dk_more_command(u16 cmd, const char *arg, DkPane *p, int *changed);
u8 dk_more_state(u16 cmd, const DkPane *p);

#endif
