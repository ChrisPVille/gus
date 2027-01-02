/* ed_int.h -- private to the editor view and its tests.
 *
 *   eddoc.c    the document type
 *   edview.c   creating views, following the document, cursor and selection
 *   edrows.c   the visible lines: wrapping, scrolling, updating after edits
 *   edpaint.c  painting them
 *   edtable.c  tables and objects: laying out and painting them
 *   edcell.c   tables: moving between cells, changing them
 *   edmove.c   moving the cursor
 *   edtext.c   changing the text
 *   edsug.c    suggest mode
 *   edrev.c    going through suggestions and settling them
 *   edclip.c   the clipboard
 *   edcmd.c    commands and events
 *   edstat.c   the fields of the last line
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
#define ER_TALL 0x10        /* a line of a table or an object: edtable.c */

typedef struct EdRow {
    u32 pos;                /* first character */
    u16 pattr;              /* of its paragraph */
    u16 num;                /* number of a numbered paragraph (START) */
    u8 flags;
    u8 left;                /* cell where the text starts */
    u8 cells;               /* cells of the text without blanks at its end */
    u8 plain;               /* seen to have no tabs: one cell a character */
    u8 sub;                 /* TALL: number of the line in its paragraph; pos
                             * is where that starts */
    u8 high;                /* and of how many */
} EdRow;

#define ED_SUBS 63          /* most lines of a tall paragraph */

/* Kinds of tall paragraphs. */
#define ED_ROW 1            /* a row of a table */
#define ED_DEF 2            /* the definition of a table */
#define ED_OBJECT 3         /* EdHooks.object */

/* The columns of a table on the screen. */
typedef struct EdTab {
    u32 from, to;           /* that of these characters; to = 0: none */
    i16 width;              /* for a view this wide */
    u8 n;                   /* columns; 0: a definition without rows */
    u8 pad;                 /* blanks beside the text of a cell */
    u8 x[TX_COLS + 1];      /* cells with the lines between them */
    u8 align[TX_COLS];      /* as in TxTable */
} EdTab;

/* A line above the screen: its position and kind in one number. */
#define UP_START 0x40000000UL
#define UP_BREAK 0x80000000UL
#define UP_POS 0x00FFFFFFUL
#define UP_SUB(key) ((u8)((key) >> 24 & 63))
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
    u32 top_para;           /* number of that paragraph */
    u8 top_ok;              /* it is known */
    EdPlace away;            /* the end of the selection without the cursor */
    u8 away_ok;              /* it is known */
    char state_key;         /* ed_state_word() */
    char state[11];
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
    /* suggest mode */
    u8 suggest;
    u8 no_sug;              /* see ed_no_suggestions() */
    u16 sug_link;           /* the deletion made in this step, which what is
                             * put in replaces */
    u16 sug_made;           /* the insertion made or extended last */
    char author[TXC_AUTHOR_MAX + 1];
    /* styles by id, looked up when first needed */
    const GssScreen *screen[TXS_MAX];
    u8 list[TXS_MAX];       /* marker << 4 | level, 0 = no list */
    u8 tall[TXS_MAX];       /* ED_ROW ..., 0 = running text */
    EdTab *tab;             /* NULL: not needed yet */
};

/* What is needed while one line is painted (edpaint.c). */
#define ED_MARKS 8          /* marked ranges in one line */
typedef struct EdLine {
    EdView *v;
    TuiWin *w;
    int y;                  /* in the client area */
    int x;                  /* cell reached, from the left of the view */
    int from, end;          /* cells that need painting */
    u8 tabs;                /* a tab was met, or a tag */
    u8 tags;                /* show them; then `was`: the attributes of the
                             * character before, 0 at the beginning */
    u16 was;
    int col;                /* the same in the line's text */
    int style;              /* TUI_TA_* of the paragraph style */
    u8 upper;
    u32 s0, s1;             /* selection */
    EdMark mark[ED_MARKS];
    const EdMark *next, *last;  /* marks not passed yet */
} EdLine;
void ed_put(EdLine *l, const u8 *s, int n, ScrAttr a);
void ed_fill(EdLine *l, int n, u8 ch, ScrAttr a);
/* The characters from .. to-1, as far as there is room; returns where it
 * stopped. The marks are those of the last call of ed_ask_marks. */
u32 ed_paint_range(EdLine *l, u32 from, u32 to);
void ed_ask_marks(EdLine *l, u32 from, u32 to);

/* edtable.c */
u8 ed_tall(EdView *v, u16 pattr);
u8 ed_tall_kind(EdView *v, u16 id, const GssScreen *s);
/* Lines of a paragraph pos .. end. */
int ed_tall_height(EdView *v, u32 pos, u32 end, u16 pattr);
/* The line of paragraph `row` in which pos is; its cell in that; and the
 * place at cell x of a line. */
int ed_tall_sub(EdView *v, u32 row, u16 pattr, u32 pos);
int ed_tall_col(EdView *v, const EdRow *r, u32 pos);
u32 ed_tall_pos(EdView *v, const EdRow *r, int x);
int ed_cell(EdView *v, u32 pos, u32 *from, u32 *to);
void ed_paint_tall(EdLine *l, const EdRow *r);
/* The columns are not known any more; positions behind from moved. */
void ed_tab_drop(EdView *v);
void ed_tab_shift(EdView *v, u32 from, i32 delta);

/* edrows.c */
const GssScreen *ed_screen(EdView *v, u16 pattr);
u8 ed_list_kind(EdView *v, u16 pattr);  /* marker << 4 | level, 0 = none */
int ed_text_left(EdView *v, u16 pattr, int first);
int ed_align(EdView *v, u16 pattr);     /* TXP_ALIGN_* */
int ed_row_at(EdView *v, u32 pos);      /* -1: not visible */
/* The same, but a row that is just above or below the screen has its number;
 * ED_AWAY if that is not known. */
#define ED_AWAY 0x7FFF
int ed_row_where(EdView *v, u32 pos);
/* 1 if row y or its tall paragraph goes on behind from. */
int ed_reaches(const EdView *v, int y, u32 from);
int ed_col(EdView *v, int y, u32 pos);    /* cell of pos in row y */
u16 ed_text_col(EdView *v, const EdRow *r, u32 pos); /* without left and tags */
u32 ed_pos_at(EdView *v, int y, int x);
void ed_inval_rows(EdView *v, int y0, int y1);
void ed_inval_range(EdView *v, u32 from, u32 to);
/* A place on the screen or not; that may lay out its paragraph. */
void ed_find_place(EdView *v, u32 pos, EdPlace *p);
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
/* Number, start and line of a place in row y, which is visible. */
void ed_row_place(EdView *v, int y, EdPlace *p);
/* Follow a change of the document: a character put in or taken out (0: not
 * possible the quick way), or from .. to-1 (new positions) changed with the
 * length growing by delta; marks: paragraph marks are concerned. */
int ed_rows_insert(EdView *v, u32 pos, u8 ch);
int ed_rows_delete(EdView *v, u32 pos, u8 ch);
void ed_rows_change(EdView *v, u32 from, u32 to, i32 delta, int marks);
void ed_go_stale(EdView *v);
/* 1 if a line of a tall paragraph is on the screen, or just below it: what it
 * looks like depends on the paragraphs around it. */
int ed_any_tall(EdView *v);
/* The tall paragraph at pos changed from there to `to`, no marks among it, and
 * is longer by delta: it may have another height now. Returns 0 if it is not
 * visible. */
int ed_tall_change(EdView *v, u32 pos, u32 to, i32 delta);
/* For tests: 1 if the rows are what laying out from row 0 gives. */
int ed_rows_check(EdView *v);

/* edview.c */
void ed_note(EdView *v, int what);
/* Moves the cursor, extending the selection or ending it. */
void ed_move(EdView *v, u32 pos, int extend);
u32 ed_last(const EdView *v);           /* position of the final mark */

/* edtag.c: lines with tags, only while marks are shown */
u32 ed_tag_wrap(const EdView *v, u32 from, u16 first_width, u16 width,
                u16 *cells);
int ed_tag_cells(const EdView *v, u32 from, u32 to, int room);
u32 ed_tag_pos(const EdView *v, u32 from, u32 last, int x);
int ed_tag_same(const EdView *v, u32 pos);
void ed_tag_paint(EdLine *l, u16 attr, int flags);

/* edmove.c */
int ed_move_command(EdView *v, u16 cmd);
/* TUI_EV_MOUSE and TUI_EV_SCROLL. */
int ed_mouse(EdView *v, const TuiEvent *ev);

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

/* For edcell.c. The operation of len bytes in ed_op as part of the current
 * step, after which the cursor is at target. */
#define ED_OP_BUF 4096
extern u8 ed_op[ED_OP_BUF];
int ed_apply(EdView *v, u16 len, u32 target);
void ed_begin(EdView *v);               /* starts an undo step */
int ed_finish(EdView *v, int rc);       /* shows the result, tells errors */
int ed_remove_plain(EdView *v, u32 from, u32 to);
/* Gives the mark of the paragraph at pos a new attribute (all of TXP_MASK). */
int ed_set_mark(EdView *v, u32 pos, u16 attr);
void ed_put_at(EdView *v, u32 pos);     /* the cursor; edsug.c */

/* edcell.c */
u32 ed_snap(EdView *v, u32 pos, int on);
void ed_cell_moved(EdView *v, u32 was);
int ed_tab_cell(EdView *v, int on);
int ed_remove_range(EdView *v, u32 from, u32 to);
int ed_remove_para(EdView *v, u32 start);
int ed_delete_edge(EdView *v, int back, u32 *para);
int ed_put_para(EdView *v, u32 at, const u8 *text, u16 n, u16 pattr);
int ed_row_enter(EdView *v);
int ed_table_command(EdView *v, u16 cmd);

/* Putting in text in pieces, as one undo step. */
typedef struct EdIns {
    EdView *v;
    u32 pos;                /* where the pieces go */
    u16 added;              /* characters in the operation so far */
    u16 len;                /* its length in bytes */
    u8 brk;                 /* the paragraph has a page break: it belongs to
                             * the first of the paragraphs it becomes */
    u8 marks;               /* paragraph marks were put in */
    u8 cells;               /* it goes into cells of a table ... */
    u8 below;               /* ... next into the row below */
    u16 col;                /* ... from this column on */
    int rc;
} EdIns;
void ed_ins_cell(EdIns *in, u8 ch);     /* edcell.c */
void ed_ins_begin(EdIns *in, EdView *v);
/* A run without '\n', or exactly "\n" with a paragraph attribute. */
void ed_ins_add(EdIns *in, const u8 *text, u16 n, u16 attr);
int ed_ins_end(EdIns *in);
/* Starts an undo step, removing the selection. */
int ed_step(EdView *v);

/* edpeer.c: colleagues. Over row y, which was painted; TUI_EV_PEERS. */
void ed_peers_paint(EdLine *l);
/* Puts their letters behind those of ed_letters(), within 8 cells. */
void ed_peers_stat(const Doc *d, char *what);

/* edsug.c: for changes in suggest mode, as part of the current step */
void ed_sug_begin(EdView *v, TxSug *s);
/* Sets attributes of the paragraph at pos, or suggests it, in the current
 * step. */
int ed_para_set(EdView *v, u32 pos, u16 mask, u16 value);
/* Suggests to delete; the cursor goes to the end, or in front. */
int ed_sug_remove(EdView *v, u32 from, u32 to, int front);
/* The place behind (back: in front of) characters whose deletion is
 * suggested. */
u32 ed_sug_skip(const EdView *v, u32 pos, int back);
/* Overtyping: the next character that is still there is marked, and what is
 * typed goes in front of all those. */
int ed_sug_over(EdView *v);
int ed_sug_format(EdView *v, u32 from, u32 to, u16 mask, u16 value,
                  int on_marks);
/* Completes an operation that inserts, see tx_sug_claim(). */
u16 ed_sug_claim(EdView *v, u8 *op, u16 len, u16 cap, u32 pos, u16 n);
/* Around putting in text that has suggestions of its own directly. */
typedef struct EdPaste {
    u32 pos, from[8];
    u16 id[8];
    int n;
} EdPaste;
void ed_sug_paste_begin(EdView *v, EdPaste *p);
int ed_sug_paste_end(EdView *v, const EdPaste *p, const TxDoc *src, u32 from,
                     u32 to);

/* edrev.c: the commands sug.accept .. sug.rejectall */
int ed_review(EdView *v, u16 cmd, const char *arg);

/* edclip.c */
int ed_cut(EdView *v);
int ed_copy(EdView *v);
int ed_paste(EdView *v);

#endif
