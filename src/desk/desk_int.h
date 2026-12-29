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

/* ================= windows ================= */
int dk_home_open(void);
/* The time that gives the date in the home window; for tests. */
extern u32 (*dk_now)(void);
/* dir NULL: where the user's documents are. */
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
/* Row i of a text of several lines. */
void dk_line(const char *text, int i, char *buf, u16 size);
/* An attribute with the colours of one role and the monochrome look of
 * another. */
ScrAttr dk_attr(int color_role, int mono_role);
/* Draws a text in a field of w cells; what does not fit is cut with an
 * ellipsis. Returns the cells the text takes. */
int dk_cell(TuiWin *w, int x, int y, int width, const char *s, ScrAttr text,
            ScrAttr rest);

#endif
