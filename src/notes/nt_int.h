/* nt_int.h -- private to Notes and its tests.
 *
 *   ntscan.c   what the list shows of a note, read from its file
 *   ntindex.c  the notes of a notebook in memory, and their cache file
 *   ntfile.c   notebooks and note files: names, creating, changing
 *   ntmain.c   the module: commands that work everywhere, quick capture
 *   ntwin.c    the window: panes, input, painting, idle work
 *   ntnote.c   the note shown: opening, saving when it is left
 *   ntkeep.c   notes that were left until their files are complete
 *   ntcmd.c    commands on notes
 *   ntlink.c   links between notes
 *   nttext.c   the filter in the texts, choosing a note to link to
 *   ntout.c    the outline of a note
 *   ntexp.c    export and printing
 *   nttmpl.c   templates, journal pages, meeting notes
 *   ntcheck.c  checklists, in step with the tasks of Plan
 *   ntpub.c    a notebook as HTML pages
 *   ntbatch.c  use from the command line
 */
#ifndef NT_INT_H
#define NT_INT_H

#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusio.h"
#include "gusos.h"
#include "gusdoc.h"
#include "gustext.h"
#include "gusstyle.h"
#include "gusedit.h"
#include "gustui.h"
#include "gusapp.h"
#include "gusnotes.h"

/* ================= what the list knows of a note ================= */

#define NT_TITLE 64             /* bytes with NUL */
#define NT_TAGS 80
#define NT_LINKS 32             /* different links that are remembered */
#define NT_BUF 4096U            /* for reading files */

#define NTF_PIN 0x01

typedef struct NtInfo {
    u32 size, mtime;            /* of the file when it was read */
    u8 flags;                   /* NTF_* */
    u8 nlink;
    char name[OS_NAME_MAX];     /* of the file */
    char title[NT_TITLE], tags[NT_TAGS];
    u32 link[NT_LINKS];         /* nt_hash of the titles linked to */
} NtInfo;

/* Of a title, whatever its case. */
u32 nt_hash(const char *title);
/* Reads a file; size, mtime and name are the caller's. buf: NT_BUF bytes, on
 * an even address.
 * Of a long one, links beyond the first 64 KB are not seen. */
int nt_scan(const char *path, NtInfo *info, u8 *buf);
/* The same from a document: what its file will say. */
void nt_scan_text(const TxDoc *d, NtInfo *info);

/* ================= a notebook in memory (ntindex.c) =================
 * The list comes at once from a cache file in the notebook's directory,
 * written in the order it was shown. Then, in idle time, the directory is
 * read: files that are new or have another size or time than the cache says
 * are read again, those that are gone are dropped. The cache never holds
 * anything that is not in the notes; without it all of them are read. */

#define NT_MAX 1000             /* notes in a notebook */
#define NT_NONE 0xFFFFU

enum { NT_BY_DATE, NT_BY_TITLE };
/* The filter in the texts of the notes (nttext.c): to be begun, going on, or
 * nothing more to do. */
enum { NT_T_NEW, NT_T_ON, NT_T_DONE };

typedef struct NtBook {
    char dir[GUS_PATH_MAX];
    /* Notes have numbers, which stay; free ones have no record. */
    MemH ids;                   /* NtId[NT_MAX] */
    MemH order;                 /* u16[NT_MAX]: numbers as they are shown */
    MemH view;                  /* u16[NT_MAX]: those the filter lets pass */
    u16 top_id;                 /* numbers from here on were never used */
    u16 n, nview;
    u16 tested;                 /* notes of order the filter has seen */
    u16 low;                    /* rows before it are as they were when the
                                 * user of this set it to NT_NONE */
    char filter[40];            /* "": all notes */
    u8 sort;
    u8 state;                   /* what the next slice does */
    u8 dirty;                   /* the cache file is out of date */
    u8 wait;                    /* it is not to be written yet */
    u8 full;                    /* there are more notes than NT_MAX */
    u8 more;                    /* the slice changed what is shown */
    u8 other;                   /* the cache has another order */
    u8 texts;                   /* NT_T_* */
    u16 nhit;                   /* notes found by their texts */
    OsFile f;                   /* the cache being read or written */
    IoRd r;
    IoWr w;
    u16 at;                     /* the note being written */
    OsDir od;
    u8 dir_open;
    u32 dir_time;               /* of the directory when it was read */
    u8 *buf;                    /* NT_BUF bytes, those of f while it is open */
    NtInfo rec;                 /* the note being read or written */
    char line[600];             /* one of the cache that is not in buf */
} NtBook;

int nt_book_open(NtBook *b, const char *dir, int sort);
void nt_book_close(NtBook *b);
/* Works for about ms milliseconds. NT_MORE: there is more to do; NT_CHANGED:
 * what is shown has changed. */
#define NT_MORE 1
#define NT_CHANGED 2
int nt_book_slice(NtBook *b, u16 ms);
int nt_book_busy(const NtBook *b);      /* 1 if a slice has work to do */
/* All that is left to do, but the cache file. */
void nt_book_finish(NtBook *b);
/* 1 while notes may still be missing from the list. */
int nt_book_loading(const NtBook *b);
/* Reads the directory again if it was changed since; always if must. */
void nt_book_refresh(NtBook *b, int must);
/* Around a change of our own to a file: 1 if nobody else has changed the
 * directory; then the change is known, too. */
int nt_book_known(const NtBook *b);
void nt_book_know(NtBook *b);
int nt_book_save(NtBook *b);            /* the cache, now */

u16 nt_id_of(const NtBook *b, const char *name);    /* NT_NONE */
/* The note with a title, whatever its case, or the file name; NT_NONE. */
u16 nt_id_titled(const NtBook *b, const char *title);
int nt_get(const NtBook *b, u16 id, NtInfo *info);
/* One text of a note; "" and GE_NOTFOUND if there is no such note. */
enum { NT_S_NAME, NT_S_TITLE, NT_S_TAGS };  /* without a title: the name */
int nt_str(const NtBook *b, u16 id, int what, char *buf, u16 size);
/* Its flags, and its time if mtime is not NULL; -1: no such note. */
int nt_flags(const NtBook *b, u16 id, u32 *mtime);
/* Puts a note in its place, a new one if there is none with that name.
 * Returns its number, or NT_NONE if there is no room. */
u16 nt_put(NtBook *b, const NtInfo *info);
void nt_drop(NtBook *b, u16 id);
/* Reads the file again after it was written. */
u16 nt_reread(NtBook *b, const char *name);
/* Takes what d says for its note, whose file has the old contents for a while:
 * the directory is not asked about it until nt_complete(). done: 0 if the
 * file could not be completed. */
u16 nt_pending(NtBook *b, const char *name, const TxDoc *d);
void nt_complete(NtBook *b, const char *name, int done);

/* Rows of the list. */
u16 nt_rows(const NtBook *b);
u16 nt_row(const NtBook *b, u16 row);   /* its note */
u16 nt_row_of(const NtBook *b, u16 id); /* NT_NONE if it is not shown */
/* Words that must be in title or tags; one with # must be a tag. Takes
 * effect in the next slices. */
void nt_filter(NtBook *b, const char *text);
/* The file's text has the words: the note goes behind those whose titles have
 * them, unless a tag is missing. 1: the rows have changed. */
int nt_hit(NtBook *b, const char *name);
/* What is left of that at once. 1: the rows may have changed. */
int nt_filter_finish(NtBook *b);
void nt_sort(NtBook *b, int sort);
/* Row from `from` on that links to the title with this hash; NT_NONE. Goes
 * by the order without the filter; *id is the note. */
u16 nt_linking(const NtBook *b, u32 hash, u16 from, u16 *id);

/* ================= files (ntfile.c) ================= */

/* <data>/notes, created if missing. */
int nt_root(char *buf, u16 size);
/* The directory of a notebook, created if missing; NULL: the one in use. */
int nt_book_dir(char *buf, u16 size, const char *book);
const char *nt_book_name(void);         /* the one in use */
/* A free file name for a title, 8.3. */
int nt_free_name(char *path, u16 size, const char *dir, const char *title);
/* Makes a note in a directory. text NULL: an empty paragraph. */
int nt_create(const char *dir, const char *title, const char *text,
              const char *tags, char *path, u16 size);
/* Appends text whose lines end with '\n' to the last paragraph. */
int nt_append(Doc *d, const char *text, u16 n);
/* Replaces the first paragraph that is not empty. */
int nt_set_title(Doc *d, const char *title);
int nt_set_prop(Doc *d, const char *key, const char *value);
/* Tags as they are kept: separated by one blank, without #, none twice. */
void nt_clean_tags(char *tags);
void nt_error(u16 verb, const char *name, int status);
const char *nt_reason(int status);
/* The names of a text's styles, for its journal; see doc_type_names. */
int nt_doc_open(Doc **out, const char *path, int flags, DocOpenInfo *info);

/* ================= the window (ntwin.c) ================= */

enum { NT_LIST, NT_EDIT, NT_OUTLINE };  /* where the input goes */

typedef struct NtLine {         /* a paragraph in the outline */
    u8 level;
    u8 flags;
} NtLine;

typedef struct NtSave {         /* what the user knows of a save */
    u8 on;                      /* the file is not complete */
    i8 err;
} NtSave;

#define NT_KEPT 2

typedef struct NtKept {         /* a note that was left (ntkeep.c) */
    Doc *doc;
    u32 tick_at;
    NtSave save;
} NtKept;

typedef struct Notes {
    TuiWin *win;
    NtBook book;
    u16 sel;                    /* the highlighted note, NT_NONE */
    u16 cur, top;               /* its row, the first row shown */
    u16 bad;                    /* a note that could not be shown */
    u8 focus;                   /* NT_LIST ... */
    u8 outline;                 /* the note is shown as an outline */
    u8 hide;                    /* no list */
    u8 away;                    /* another window was active */
    u8 behind;                  /* the note shown is not the one highlighted */
    char want[OS_NAME_MAX];     /* to be highlighted when it is read */
    i32 today;                  /* for the dates */
    /* the note shown (ntnote.c) */
    Doc *doc;                   /* NULL: none */
    TxDoc *tx;
    EdView *v;
    GssSheet *own;              /* its own style sheet */
    GssSheet *sheet;            /* that of all others */
    u16 id;
    u8 write;                   /* it can be changed */
    NtSave save;
    u8 suggest;                 /* changes are only suggested, in all notes */
    u8 typed, pause, due;       /* status line, as in Write */
    u32 tick_at;
    NtKept kept[NT_KEPT];       /* the oldest first */
    u8 nkept;
    u8 ahead;                   /* next step of nt_ahead(), 0: none */
    i8 dir;                     /* the way the highlight went last */
    char back[100];             /* titles of the notes that link to it */
    u8 back_due;                /* 1: find them; 2: show the links at link_at */
    struct Find *seek;          /* the filter in the texts, NULL: none */
    u32 link_at;                /* a change, for the links */
    u8 check;                   /* look at the tasks of its checklist */
    u32 check_at;               /* here */
    TxFind find;                /* edit.find */
    char find_text[64];
    /* the outline (ntout.c) */
    MemH line;                  /* NtLine[] */
    u16 nline, lcur, ltop;
} Notes;

extern Notes *nt_now;           /* NULL: the window is not open */
extern u32 (*nt_clock)(void);   /* today is taken from it; for tests */

int nt_open(const char *path);
/* Changes where the input goes. */
void nt_focus(Notes *n, int focus);
void nt_layout(Notes *n);
/* Highlights a row, or a note; the note follows in idle time. */
void nt_go(Notes *n, i32 row);
int nt_select(Notes *n, const char *name);
/* The list has changed: keeps the highlight on its note. */
void nt_list_changed(Notes *n);
/* Shows all notes again. */
void nt_unfilter(Notes *n);
void nt_damage_note(Notes *n);          /* the right pane */
void nt_damage_foot(Notes *n);
/* The rectangle of the note's text. */
void nt_text_rect(const Notes *n, int *x, int *y, int *w, int *h);
int nt_list_width(const Notes *n);
/* A text in w cells, cut with an ellipsis. */
void nt_cell(Notes *n, int x, int y, int w, const char *s, ScrAttr a,
             ScrAttr rest);

/* ================= the note shown (ntnote.c) ================= */

/* Shows the highlighted note; write: to change it. 0 if it cannot be, or
 * the one before cannot be left. */
int nt_show(Notes *n, int write);
/* Saves the note and closes it. 0: that failed and the user stays. */
int nt_leave(Notes *n);
/* In idle time: the note shown follows the highlight, a slice at a time. */
void nt_catch_up(Notes *n);
int nt_save(Notes *n);
/* Makes sure the note can be changed; says so if not. */
int nt_need_write(Notes *n);
int nt_note_idle(Notes *n);             /* 1 while there is more to do */
/* EdHooks.marks: the links. */
int nt_link_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                  int max);

/* ================= notes that were left (ntkeep.c) ================= */

/* Keeps a document with write access until its file is complete. */
void nt_keep(Notes *n, Doc *d);
/* Gives it back to be shown again; NULL if there is none with this path. */
Doc *nt_keep_take(Notes *n, const char *path, NtSave *save);
/* Completes the files and closes the documents now: before anything that
 * reads the files itself or needs their locks. */
void nt_keep_end(Notes *n);
int nt_keep_idle(Notes *n);             /* 1 while there is more to do */
/* Follows a save: brings the list up to date when the file is complete, and
 * tells of an error once. */
void nt_save_watch(Notes *n, const Doc *d, NtSave *s);
/* Has the system find the files of the next note in the list. 1: more. */
int nt_ahead(Notes *n);

/* ================= finding notes (nttext.c) ================= */

/* The next slice of looking in the texts; now: do not wait for a pause. 1:
 * there is more. */
int nt_texts_slice(Notes *n, int now);
void nt_texts_end(Notes *n);
/* Enter with no note in the list: waits for one, else Find in Files. */
int nt_none_there(Notes *n);
/* Puts a link to a title at the cursor; NULL: around the selection, or to a
 * note that is chosen. */
int nt_insert_link(Notes *n, const char *title);

/* ================= commands (ntcmd.c, ntlink.c, ntexp.c) ================= */

int nt_command(Notes *n, u16 cmd, const TuiArg *arg);
u8 nt_cmd_state(Notes *n, u16 cmd);
int nt_switch_book(Notes *n, const char *book);
/* A new note is shown: rereads it and goes into its last paragraph. */
int nt_show_new(Notes *n, const char *path);
/* Something in the notebook is written by a command. known: what
 * nt_book_known said before. */
u16 nt_written(Notes *n, const char *path, int known);

/* The link at the cursor, or the nearest one after it in the paragraph. */
int nt_link_at(const TxStore *t, u32 pos, char *title, u16 size);
int nt_follow(Notes *n);
int nt_go_titled(Notes *n, const char *title);
int nt_backlinks(Notes *n);             /* lets the user choose one */
void nt_find_back(Notes *n);            /* does what back_due says */
/* Changes [[from]] to [[to]] in all notes. Returns how many were changed. */
int nt_relink(Notes *n, const char *from, const char *to);

int nt_export(Notes *n, const char *path, int all);
/* The path of a note. */
int nt_path(const NtBook *b, u16 id, char *path, u16 size);
/* Writes one note, or all of a notebook one after the other, to a file.
 * fmt: WF_* of wr_int.h. */
int nt_export_note(const char *from, const char *to, int fmt);
int nt_export_book(NtBook *b, IoWr *w, int fmt,
                   int (*progress)(u16 permille));
int nt_print(Notes *n);
/* Copies a link to the note, and in its text to the heading above the
 * cursor. */
int nt_copy_link(Notes *n);
/* Goes to a position in the note shown (AppGoFn). */
int nt_go_pos(const char *pos);

/* ---- nttmpl.c ---- */
/* Makes a note from a template in a notebook directory. */
int nt_from_template(const char *dir, const char *title, const char *tmpl,
                     const NotesFill *fill, char *path, u16 size);
int nt_template_pick(Notes *n);         /* notes.template */

/* ---- ntcheck.c ---- */
/* Ticks the paragraph with the cursor, or gives it a box. */
int nt_tick(Notes *n);
/* Makes the paragraph a task in Plan that the box follows. */
int nt_make_task(Notes *n);
/* Looks at some paragraphs more: 1: there is more to do. When all are seen the
 * boxes show what Plan has. */
int nt_check_slice(Notes *n);
/* The paragraphs of a text whose box has a task, and whether that is done:
 * for pages made of notes that are not shown. */
u16 nt_boxes(const TxStore *t, u32 *at, u8 *done, u16 max);

/* ---- ntpub.c ---- */
/* Writes all notes as pages to a directory, which is made if missing. *lost:
 * links to files that could not be copied, for want of room in a path or among
 * the copies, or as they cannot be read; the pages only have their text. */
int nt_publish(NtBook *b, const char *dir, int (*progress)(u16 permille),
               u16 *files, u16 *lost);
int nt_publish_ask(Notes *n, const char *dir);

/* ================= the outline (ntout.c) ================= */

int nt_out_open(Notes *n);
void nt_out_close(Notes *n);
void nt_out_paint(Notes *n, int y0, int y1);
int nt_out_command(Notes *n, u16 cmd);  /* GE_UNSUPPORTED: not its own */
void nt_out_click(Notes *n, int y);
void nt_out_cursor(Notes *n);
/* The text was changed from outside (undo). */
void nt_out_changed(Notes *n);
/* Changes the level of the paragraph at pos, a heading or a list item. */
int nt_level(Notes *n, u32 pos, int in);

/* ================= the module (ntmain.c, ntbatch.c) ================= */

int nt_capture(const char *text);
int nt_batch(int argc, char **argv);

#endif
