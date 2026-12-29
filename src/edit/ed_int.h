/* ed_int.h -- private to the editor view and its tests.
 *
 *   eddoc.c    the document type
 *   edview.c   creating views, following the document, cursor and selection
 *   edrows.c   the visible lines: wrapping, scrolling, updating after edits
 *   edpaint.c  painting them
 *   edmove.c   moving the cursor
 *   edtext.c   changing the text
 *   edclip.c   the clipboard
 *   edcmd.c    commands and events
 */
#ifndef ED_INT_H
#define ED_INT_H

#include "gusedit.h"

/* ---- the visible lines ---- */
#define ER_START 0x01       /* first line of a paragraph */
#define ER_BREAK 0x02       /* no text: the page break before a paragraph */
#define ER_NONE 0x04        /* no text: below the end of the document */
#define ER_KIND (ER_START | ER_BREAK | ER_NONE)
#define ER_END 0x08         /* the paragraph ends here */

typedef struct EdRow {
    u32 pos;                /* first character */
    u16 pattr;              /* of its paragraph */
    u16 num;                /* number of a numbered paragraph (START) */
    u8 flags;
    u8 left;                /* cell where the text starts */
    u8 cells;               /* cells of the text without blanks at its end */
    u8 plain;               /* seen to have no tabs: one cell a character */
} EdRow;

/* A line above the screen: its position and kind in one number. */
#define UP_START 0x40000000UL
#define UP_BREAK 0x80000000UL
#define UP_POS 0x00FFFFFFUL
#define UPS 32

#define NO_LINE 0xFFFFU     /* top_line is not known */

/* Kinds of typing that go on in one undo step. */
#define BU_NONE 0
#define BU_TYPE 1
#define BU_BACK 2
#define BU_DEL 3

struct EdView {
    Doc *doc;
    TxDoc *tx;
    TxStore *t;
    const GssSheet *sheet;
    EdHooks hooks;
    TuiWin *w;              /* NULL until placed */
    i16 x, y;               /* place in the client area */
    i16 h;                  /* lines */
    i16 cw;                 /* columns */
    i16 width;              /* columns of text */
    /* h + 1 rows. The last is the line below the screen, of which only pos,
     * pattr and the kind are valid. */
    EdRow *row;
    EdRow *spare;           /* as many again, for updating */
    u32 cur, anchor;        /* the same: no selection */
    i16 cy, cx;             /* cursor cell in the view; cy < 0: not known or
                             * not visible */
    i16 edit_x;             /* during an operation: cell where it changes the
                             * text, -1 = not known */
    i16 goal;               /* column vertical movement aims at, -1 = cx */
    u16 top_line;           /* line of row 0 in its paragraph, or NO_LINE */
    u32 up[UPS];            /* lines above row 0, the nearest first */
    u8 up_cells[UPS];       /* EdRow.cells of these */
    u8 nup;
    u32 lines;              /* paragraphs, to see when marks come or go */
    u8 stale;               /* rows are out of date but for row[0].pos */
    u8 ops;                 /* operations since the last painting */
    u8 hold;                /* a long change is going on: do not lay out */
    u8 self;                /* the operation is this view's own ... */
    u32 target;             /* ... and leaves the cursor here */
    u8 undoing;             /* 1 while doc_undo runs, 2 when text changed */
    u32 undo_at;            /* where it changed attributes */
    /* typing */
    u8 read_only, overtype, extend, show_marks;
    u8 bar;                 /* the scroll bar is out of date */
    u8 changes;             /* ED_CH_* */
    u8 joined;              /* the next operation joins the undo step */
    u8 join_next;
    u8 burst, burst_n;      /* BU_*, characters so far */
    u8 quiet;               /* ticks without typing */
    u8 blank;               /* the last character typed was a blank */
    u32 burst_rev;          /* document revision after it */
    u16 tattr;              /* attribute for typing */
    u8 tattr_ok;            /* tattr is valid */
    /* styles by id, looked up when first needed */
    const GssScreen *screen[TXS_MAX];
    u8 list[TXS_MAX];       /* marker << 4 | level, 0 = no list */
};

/* edrows.c */
const GssScreen *ed_screen(EdView *v, u16 pattr);
u8 ed_list_kind(EdView *v, u16 pattr);  /* marker << 4 | level, 0 = none */
int ed_text_left(EdView *v, u16 pattr, int first);
int ed_align(EdView *v, u16 pattr);     /* TXP_ALIGN_* */
int ed_row_at(const EdView *v, u32 pos);        /* -1: not visible */
int ed_col(EdView *v, int y, u32 pos);    /* cell of pos in row y */
u32 ed_pos_at(EdView *v, int y, int x);
void ed_inval_rows(EdView *v, int y0, int y1);
void ed_inval_range(EdView *v, u32 from, u32 to);
/* Brings rows up to date if they are stale. */
void ed_fix(EdView *v);
/* Lays out from a line that contains pos as the top one. */
void ed_rebuild(EdView *v, u32 pos);
/* Scrolls by n lines (n < 0: towards the beginning); returns how many. */
int ed_scroll(EdView *v, int n);
/* Scrolls until the cursor is visible, and places it. */
void ed_reveal(EdView *v);
/* Finds and shows the cursor if it is visible, without scrolling. */
void ed_locate(EdView *v);
void ed_put_cursor(EdView *v);
u16 ed_top_line(EdView *v);
/* Follow a change of the document: a character put in or taken out (0: not
 * possible the quick way), or from .. to-1 (new positions) changed with the
 * length growing by delta; marks: paragraph marks are concerned. */
int ed_rows_insert(EdView *v, u32 pos, u8 ch);
int ed_rows_delete(EdView *v, u32 pos, u8 ch);
void ed_rows_change(EdView *v, u32 from, u32 to, i32 delta, int marks);
void ed_go_stale(EdView *v);
/* For tests: 1 if the rows are what laying out from row 0 gives. */
int ed_rows_check(EdView *v);

/* edview.c */
void ed_note(EdView *v, int what);
/* Moves the cursor, extending the selection or ending it. */
void ed_move(EdView *v, u32 pos, int extend);
u32 ed_last(const EdView *v);           /* position of the final mark */

/* edmove.c */
int ed_move_command(EdView *v, u16 cmd);
void ed_mouse(EdView *v, const TuiEvent *ev);

/* edtext.c */
int ed_can_edit(EdView *v);             /* says so if not */
int ed_type(EdView *v, u8 ch);
int ed_newline(EdView *v);
int ed_backspace(EdView *v);
int ed_delete(EdView *v);
int ed_delete_range(EdView *v, u32 from, u32 to);   /* its own step */
int ed_plain(EdView *v);
u16 ed_typing_attr(EdView *v);
int ed_error(int rc);                   /* tells the user, returns rc */

/* Putting in text in pieces, as one undo step. */
typedef struct EdIns {
    EdView *v;
    u32 pos;                /* where the pieces go */
    u16 added;              /* characters in the operation so far */
    u16 len;                /* its length in bytes */
    u8 brk;                 /* the paragraph has a page break: it belongs to
                             * the first of the paragraphs it becomes */
    u8 marks;               /* paragraph marks were put in */
    int rc;
} EdIns;
void ed_ins_begin(EdIns *in, EdView *v);
/* A run without '\n', or exactly "\n" with a paragraph attribute. */
void ed_ins_add(EdIns *in, const u8 *text, u16 n, u16 attr);
int ed_ins_end(EdIns *in);
/* Starts an undo step, removing the selection. */
int ed_step(EdView *v);

/* edclip.c */
int ed_cut(EdView *v);
int ed_copy(EdView *v);
int ed_paste(EdView *v);

#endif
