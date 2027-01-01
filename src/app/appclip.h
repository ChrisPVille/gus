/* appclip.h -- the clipboard (DK-8): one for all modules, with a history that
 * the sessions of a user share.
 *
 * A CLIP is one thing that was cut or copied, in one or more FORMS, each of
 * them a run of bytes. Who copies gives the richest form he has and plain text;
 * who pastes asks for the forms he can use, the best first.
 *
 *   CLIP_TEXT     plain text, one byte a character, lines ended by '\n'
 *   CLIP_RICH     text with styles and marks: a .gw file (docs/formats/gw.md)
 *   CLIP_CELLS    a range of cells, see below
 *   CLIP_RECORDS  records: vCard or iCalendar, as BEGIN:VCARD or
 *                 BEGIN:VCALENDAR in the first line says
 *
 * COPYING, at once:
 *     rc = app_clip_begin("cards", CLIP_RECORDS);
 *     app_clip_add(p, n); ...
 *     app_clip_form(CLIP_TEXT); app_clip_add(p, n); ...
 *     rc = app_clip_end();          the first error; then nothing has changed
 * or later, for what takes long to write or is mostly pasted where it came
 * from:
 *     serial = app_clip_offer("calc", CLIP_CELLS | CLIP_TEXT, render, ctx);
 * render() writes a form with app_clip_add() when somebody wants it, when the
 * user pauses, or before the next clip, in pieces of 20 ms. What it reads must
 * not change before: keep a copy, or call app_clip_settle() first.
 *
 * PASTING:
 *     if (app_clip_serial() == serial) ... it is still my own clip
 *     if (app_clip_want(CLIP_RICH) == GE_OK) read it with app_clip_read(0, ...)
 *     else if (app_clip_want(CLIP_TEXT) == GE_OK) ...
 *
 * HISTORY. Clip 0 is the current one, 1 the one before, up to CLIP_KEEP. Older
 * and large ones are in files in <config>/clip (docs/formats/gcb.md). Other
 * sessions of the user see a clip there some moments after it was made, and a
 * later session finds it. On DOS clips are written when the session ends, or
 * when they would take too much memory.
 *
 * CELLS. Lines of text, fields parted by tabs. The first is
 *     cells <TAB> 1 <TAB> ROWS <TAB> COLUMNS <TAB> ORIGIN
 * where ORIGIN is where the first cell was, "B7". Then a line for each cell
 * that is not empty, by rows, and in a row by columns, both from 0:
 *     ROW <TAB> COLUMN <TAB> KIND <TAB> VALUE <TAB> FORMULA <TAB> FORMAT
 * KIND is n (number, in decimal with a point), t (text), b (TRUE or FALSE), e
 * (an error, "#DIV/0!") or - (only a format). FORMULA is as it was typed there,
 * with its '=', or empty; references are as seen from ORIGIN. FORMAT is what
 * Calc's files have behind a cell (docs/formats/gc.md), or empty. In a field
 * \t, \n and \\ stand for a tab, a line end and a backslash. app_cells_line()
 * takes a line apart. */
#ifndef APPCLIP_H
#define APPCLIP_H

#include "gus.h"
#include "gusio.h"

#define CLIP_TEXT 0x01
#define CLIP_RICH 0x02
#define CLIP_CELLS 0x04
#define CLIP_RECORDS 0x08
#define CLIP_FORMS 4

#define CLIP_KEEP 9             /* clips in the history with the current one */
#define CLIP_FIRST 60           /* bytes of the first line with its NUL */
#define CLIP_MAX 1000000UL      /* bytes of a clip in all its forms */

/* ---- copying ---- */
/* from: the name of the module, at most 7 letters. */
int app_clip_begin(const char *from, int form);
int app_clip_form(int form);
int app_clip_add(const void *p, u16 n);
int app_clip_end(void);
void app_clip_giveup(void);
/* All of it for a piece of plain text. */
int app_clip_put_text(const char *from, const void *text, u16 n);

/* Writes piece number `piece` of a form, from 0, with app_clip_add(). GE_BUSY:
 * there are more; GE_OK: that was the last; an error: the form is left out.
 * Forms are asked for one after the other, never two at a time. */
typedef int (*AppClipRender)(void *ctx, int form, u16 piece);
/* Returns the number of the clip, 0 if there is no memory. */
u32 app_clip_offer(const char *from, int forms, AppClipRender fn, void *ctx);
/* Has all forms of an offered clip written now if ctx is the one it was offered
 * with (NULL: whoever offered it). */
void app_clip_settle(const void *ctx);

/* ---- pasting ---- */
/* The number of the current clip, 0: there is none. It changes with every new
 * one, also with one from another session. */
u32 app_clip_serial(void);
/* Sees to it that the current clip has this form, by a converter if need be.
 * GE_OK, GE_NOTFOUND: it cannot be had, or an error. */
int app_clip_want(int form);
/* 1 if app_clip_want() would probably succeed: for menus. */
int app_clip_can(int form);
/* Bytes in a form of clip i, 0 if it lacks that. */
u32 app_clip_len(int i, int form);
/* Reads up to n bytes from pos; the count, or an error. */
i16 app_clip_read(int i, int form, u32 pos, void *buf, u16 n);
/* Opens a stream on a form of clip 0, for the readers of formats; NULL with an
 * error in *status. app_clip_rd_end() frees it. */
IoRd *app_clip_rd(int form, int *status);
void app_clip_rd_end(IoRd *r);          /* NULL is ignored */

/* ---- history ---- */
typedef struct AppClipInfo {
    u32 serial;
    u32 time;                   /* UTC */
    u32 len;                    /* bytes of its text, or of its first form */
    u8 forms;                   /* CLIP_* it has or is offered in */
    char from[8];               /* the module */
    char first[CLIP_FIRST];     /* the beginning of its text, in one line */
} AppClipInfo;
/* Looks for clips of other sessions, too. */
int app_clip_count(void);
int app_clip_info(int i, AppClipInfo *info);
/* Makes clip i the current one; its place in the history is the first then. */
int app_clip_use(int i);
/* Forgets one clip, or all of them (i < 0), on the disk too. */
int app_clip_drop(int i);

/* ---- converters ---- */
/* Reads form `from` of clip 0 and writes `to` with app_clip_add(). */
typedef int (*AppClipConv)(void);
/* At most 8; of several for the same form the first that works counts. Built
 * in: cells and records to text, cells to a rich table, in which they are as
 * their text form has them: who copies cells gives that as they look. */
int app_clip_conv_add(int from, int to, AppClipConv fn);

/* ---- cells ---- */
typedef struct AppCell {
    u16 row, col;
    char kind;
    const char *value, *formula, *format;   /* in the line; "" if missing */
} AppCell;
/* Takes a line without its '\n' apart, in place. GE_FORMAT. */
int app_cells_line(char *line, AppCell *c);
/* The numbers of the first line. GE_FORMAT; GE_VERSION: a later one. */
int app_cells_head(char *line, u16 *rows, u16 *cols, const char **origin);
/* Adds a field to the clip being written, with \t, \n and \\ for what cannot be
 * in it, and `end` behind it. */
int app_cells_field(const char *s, u16 n, int end);
/* Reads a line of a form of clip 0 at *pos, and moves that behind it. The
 * length, GE_EOF, or GE_TOOBIG: the rest was passed over. */
i16 app_clip_line(int form, u32 *pos, char *buf, u16 size);

/* ---- the session ----
 * Until app_clip_open() everything stays in memory, at most 64 KB a clip. */
void app_clip_open(void);
/* For tui_field_clip(): a line of text goes there, and the first one comes. */
void app_clip_line_put(const char *s, u16 n);
void app_clip_line_get(char *buf, u16 size);
/* Idle work: writes what is offered and what is not on the disk yet. Returns 1
 * if there is more. */
int app_clip_idle(void *ctx);
/* The end of the session: writes what is not on the disk, frees the memory. */
void app_clip_close(void);
/* Frees the memory and writes nothing: for tests, before mem_shutdown(). */
void app_clip_forget(void);

#endif
