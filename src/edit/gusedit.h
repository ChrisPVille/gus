/* gusedit.h -- the rich-text editor view shared by Write, Notes, Show's
 * outline, mail and comments: the text document type, the view, the
 * clipboard.
 *
 * WHO DOES WHAT
 * The HOST (a module) owns the window class, the document (gusdoc) and the
 * style sheet (gusstyle). It creates one EdView for each window onto a
 * document, gives it a rectangle of the window's client area and passes on
 * what the window gets:
 *
 *     paint      ed_paint          (the host paints what is around the view)
 *     event      ed_event          (first the host's own, e.g. rulers)
 *     command    ed_command        GE_UNSUPPORTED: not the editor's
 *     cmd_state  ed_cmd_state
 *     idle       ed_idle           moves the scroll bar, among others
 *     destroy    ed_free, then doc_close
 *
 * and calls ed_place() for TUI_EV_RESIZE. Use KC_EDIT as the key context.
 * The commands are listed in src/res/edit.grc and src/res/core.grc.
 *
 * Every change of the text is an operation given to doc_apply(). The view
 * listens to its document: whoever changes it (this view, another one, undo,
 * a remote author), cursor, selection and screen follow. A host may apply
 * operations of its own at any time. A document has at most 8 listeners.
 *
 * LAYOUT
 * The view wraps with tx_wrap_line() at its width less one: the last column
 * is kept free for the cursor and the paragraph mark at the end of a full
 * line. It remembers the visible lines only. No call walks the document;
 * calls that say so walk the paragraph they concern.
 *
 * HOW THINGS LOOK
 * Paragraph styles as the GssSheet says (indent, prefix, bold, centred ...).
 * Numbers of `ol` items count back over at most 200 paragraphs; in a longer
 * list, numbers may be too low after a jump. Every character takes one cell,
 * as tx_wrap_line() counts them, so nothing can be added around a run:
 * footnotes are shown where they stand, dim and underlined; field codes in
 * the colours of a mark; unknown marks dim. Tables are drawn as a grid, their
 * cells wrap (edtable.c); Tab goes from cell to cell. A page break is a
 * line of its own, which the cursor passes over. Suggested insertions and
 * deletions have looks of their own, and lines with any suggestion a bar in
 * the last column.
 */
#ifndef GUSEDIT_H
#define GUSEDIT_H

#include "gus.h"
#include "gusdoc.h"
#include "gustext.h"
#include "gusstyle.h"
#include "gustui.h"

/* The type of text documents (".gw") for doc_open(). doc_model() of such a
 * document is a TxDoc. */
extern const DocType ed_doctype_write;

typedef struct EdView EdView;

/* ================= hooks ================= */

/* What changed, for EdHooks.changed and ed_changes(). */
#define ED_CH_TEXT 0x01         /* the document, by whomever */
#define ED_CH_CURSOR 0x02       /* cursor or selection */
#define ED_CH_MODE 0x04         /* overtype, extend, typing attribute */
#define ED_CH_UNDO 0x08         /* undo or redo is done: what there is to show
                                 * of it does not wait for a pause */

typedef struct EdMark {         /* characters from .. to-1 */
    u32 from, to;
    u8 note;                    /* 1: shown with TUI_TA_NOTE, a comment; or */
} EdMark;
#define ED_MARK_LINK 2          /* as links are in the help */

/* All may be NULL. */
typedef struct EdHooks {
    void *ctx;
    /* Called after a change. On the keystroke path, also inside
     * doc_apply(): only take notes here and work in idle(). */
    void (*changed)(void *ctx, EdView *v, int what);
    /* Asked while a line is painted: ranges to show with TUI_TA_MARK
     * (spelling, search hits) or TUI_TA_NOTE that touch from .. to-1. Puts at
     * most max into out with all members set, ascending and not overlapping,
     * and returns their number. Must be
     * quick (look up what idle work has found) and must not change the
     * document. After the answer changed call ed_marks_changed(). */
    int (*marks)(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                 int max);
    /* Paragraphs of some styles are OBJECTS: their text is not for the user,
     * who sees lines that the host makes of it. Returns how many (at most 63)
     * the paragraph at pos has, 0 for a style that is none, and puts number
     * `line` into buf (SG_* are possible). With buf NULL it only counts; it
     * is asked once for each style with pos 0, which then may be no paragraph
     * of that style. Must be quick. With line -1 the user types at an empty
     * one: 0 if the style is none any more (after ed_set_sheet()). */
    int (*object)(void *ctx, EdView *v, const char *style, u32 pos, int line,
                  char *buf, u16 size);
    /* What a cell of a table, from .. to-1, shows whose text begins with '='.
     * Asked while a line is painted, unless the cursor is in the cell. If this
     * is NULL the formula is shown. */
    void (*cell)(void *ctx, EdView *v, u32 from, u32 to, char *buf, u16 size);
} EdHooks;

/* ================= the view ================= */

/* Creates a view of a document of type ed_doctype_write with the cursor at
 * its beginning. The sheet must live as long as the view. The view does
 * nothing visible until ed_place(). GE_NOMEM. */
int ed_new(EdView **out, Doc *d, const GssSheet *sheet);
/* Frees the view; the document stays open. NULL is ignored. */
void ed_free(EdView *v);
void ed_set_hooks(EdView *v, const EdHooks *hooks);     /* copied */
/* Gives the view its window and rectangle (client coordinates). Scrolling
 * uses the terminal's scroll region only if the view is as wide as the
 * client area. On GE_NOMEM the old place stays. Keeps the cursor visible if
 * it was. */
int ed_place(EdView *v, TuiWin *w, int x, int y, int width, int height);
/* Another sheet, or the same one after it was changed. */
void ed_set_sheet(EdView *v, const GssSheet *sheet);
/* Refuses edits even if the document could be changed. Views of a document
 * opened read-only always do. */
void ed_set_read_only(EdView *v, int on);

/* ---- for the window class ---- */
void ed_paint(EdView *v);
int ed_event(EdView *v, const TuiEvent *ev);
int ed_command(EdView *v, u16 cmd, const TuiArg *arg);
u8 ed_cmd_state(EdView *v, u16 cmd);
int ed_idle(EdView *v);
/* TUI_EV_PEERS, see apppeers.h. *due = 1 when the last line says something else. */
int ed_peers(EdView *v, int what, u8 *due);

/* ---- where the user is ---- */
typedef struct EdInfo {
    u32 pos;                    /* character offset of the cursor */
    u32 len;                    /* length of the text */
    u32 para;                   /* paragraph number, from 0 */
    u32 para_pos;               /* first character of the paragraph */
    u16 line;                   /* screen line in the paragraph, from 0 */
    u16 col;                    /* cell in the line's text, from 0 */
    u16 pattr;                  /* paragraph attribute: style id and flags */
    u16 attr;                   /* attribute typed text will get */
    u8 overtype, extend, read_only;
    u8 suggest;                 /* suggest mode is on */
    u32 sel_from, sel_to;       /* equal: nothing selected */
} EdInfo;
/* About 12,000 cycles, and meant for idle time: it looks at the lines on the
 * screen, not at the text. The first call after a jump or a change above the
 * screen counts paragraph marks (up to 60,000 more) and may wrap the part of
 * the top line's paragraph above it. */
void ed_info(EdView *v, EdInfo *info);
/* The place of a character, counted as in EdInfo. */
typedef struct EdPlace {
    u32 pos, para, para_pos;
    u16 line, col;
} EdPlace;
/* The first and the last character of the selection, whichever end the cursor
 * is at; returns 0 if nothing is selected. The end away from the cursor is
 * remembered until the text or the layout changes. If it was never on the
 * screen when asked for, its paragraph is wrapped up to it once. */
int ed_selection_ends(EdView *v, EdPlace *first, EdPlace *last);
/* ---- the last line ----
 * The fields of a window with a view: fill in, set the page, show. */
typedef struct EdStat {
    EdInfo in;
    EdPlace first, last;        /* ends of the selection, or the cursor */
    u8 sel;                     /* something is selected */
    u8 no_page;                 /* the host sets it: it has no pages */
    char page[12];              /* or the page: "3", "3-4", "" not known */
} EdStat;
void ed_stat(EdView *v, EdStat *s);
void ed_stat_show(EdView *v, const EdStat *s);
/* Parts of it, for a host with fields of its own. The letters of TXA_* bits,
 * "biutx su" at most (9 bytes); the word for the mode; "3", or "3-4" if they
 * differ or `both` is set, and its length. */
void ed_letters(u16 attr, char *buf);
const char *ed_mode_word(const EdInfo *in);
/* app_state() of the document, kept in the view. */
const char *ed_state_word(EdView *v);
int ed_range_text(char *buf, u32 from, u32 to, int both);
/* The ED_CH_* bits collected since the last call: an alternative to the
 * `changed` hook for hosts that update a status line in idle(). */
int ed_changes(EdView *v);

u32 ed_pos(const EdView *v);
/* Moves the cursor, ends the selection and shows the place. */
void ed_goto(EdView *v, u32 pos);
/* Selects from .. to-1 with the cursor at `to` (to < from: cursor in
 * front). */
void ed_select(EdView *v, u32 from, u32 to);
/* Returns 1 if something is selected, and its range either way. */
int ed_get_selection(const EdView *v, u32 *from, u32 *to);
/* The answers of the marks hook changed in this range. */
void ed_marks_changed(EdView *v, u32 from, u32 to);
/* Shows paragraph marks and tabs. */
void ed_show_marks(EdView *v, int on);

/* ================= changes =================
 * Each call is one undo step, and refuses with GE_PERM and a message on the
 * status line in a read-only view. Errors are shown to the user there too;
 * the return value is for the host's own logic. After an error a long
 * change may be done in part; undo takes it back. */

/* Attribute value: as the text replaced or around it. */
#define ED_ATTR_KEEP 0xFFFFU
/* Types a character that GUS does not have, as its tag {u+0141}: whole. */
int ed_type_tag(EdView *v, const char *tag);

/* Replaces the selection (or inserts at the cursor), leaving the cursor
 * after the text. '\n' makes paragraphs like the current one. */
int ed_replace_selection(EdView *v, const u8 *text, u16 n, u16 attr);
/* The same with characters from .. to-1 of another document, with their
 * attributes and paragraph styles. src must not be the view's document. */
int ed_insert_doc_fragment(EdView *v, const TxDoc *src, u32 from, u32 to);
/* Joins the next change of this view to the undo step of the last one (for
 * replace-all and other compound commands). */
void ed_join_next(EdView *v);
/* Switches a character attribute (one TXA_* bit): on the selection, off if
 * all of it has it; without a selection, for what is typed next. */
int ed_toggle_attr(EdView *v, u16 bit);
/* Sets style, or alignment and other flags, of all paragraphs touched by
 * the selection. */
int ed_set_style(EdView *v, int style_id);
int ed_set_para(EdView *v, u16 mask, u16 value);
/* ---- tables (WR-15) ----
 * CMD_TABLE_ABOVE .. CMD_TABLE_DELETE and CMD_PARA_ABOVE of ed_command change
 * rows and columns. A new table in the place of an empty paragraph or behind
 * the current one; and other settings for a table of tx_table_at(). */
int ed_table_new(EdView *v, int rows, int cols);
int ed_table_set(EdView *v, const TxTable *t);
/* An object (EdHooks.object) in front of the paragraph of the cursor if that
 * is at its start, else behind it; and another text for one. */
int ed_put_object(EdView *v, const char *style, const char *text);
int ed_set_object(EdView *v, u32 pos, const char *text);
/* ---- suggest mode (WR-14) ----
 * While it is on, whatever the calls above and the user's typing change is
 * only suggested, by this author: see "suggestions" in gustext.h. What the
 * author himself has suggested to insert is edited directly. In overtype
 * mode the character passed over is suggested to be deleted. */
void ed_set_suggest(EdView *v, const char *author);     /* NULL: off */
int ed_suggesting(const EdView *v);
/* For documents that cannot have suggestions: what is pasted comes as if all
 * of its were accepted. */
void ed_no_suggestions(EdView *v);
/* Accepts or rejects a suggestion together with what it goes with, whether
 * the mode is on or not. Like the next two it is an undo step unless
 * ed_join_next() was called before, and moves the cursor with the text. */
int ed_settle(EdView *v, u16 id, int accept);
/* In suggest mode only: suggests text without '\n' in place of from .. to-1.
 * *end: where the search for more can go on. */
int ed_change_text(EdView *v, u32 from, u32 to, const u8 *text, u16 n,
                   u16 attr, u32 *end);
/* Sets attributes of the paragraph that contains pos, as the mode says. */
int ed_change_para(EdView *v, u32 pos, u16 mask, u16 value);
/* Accepts or rejects all suggestions of an author (NULL: of everyone), or
 * only those the selection touches, as one undo step. fn as for
 * tui_progress_update, may be NULL; if it stops this, what is done stays.
 * *count: how many. */
int ed_settle_all(EdView *v, const char *author, int selected, int accept,
                  int (*fn)(u16 permille), u16 *count);
/* Moves to the next comment or suggestion, or the one before, once around. */
int ed_review_step(EdView *v, int back);
/* Number of the suggestion at the cursor, 0: none. */
u16 ed_sug_here(EdView *v);
int ed_undo(EdView *v);         /* GE_NOTFOUND: nothing to undo */
int ed_redo(EdView *v);

/* ================= the clipboard =================
 * One for the program: up to ED_CLIP_MAX characters with attributes and
 * paragraph styles (by name, so that they survive between documents), in
 * working memory. */
#define ED_CLIP_MAX 65536UL

/* Copies characters from .. to-1. GE_TOOBIG, GE_NOMEM; the old contents are
 * lost only on success. */
int ed_clip_copy(const TxDoc *src, u32 from, u32 to);
/* Plain text from another module, lines ended by '\n'. Pasted, it takes the
 * style of the place. */
int ed_clip_set_text(const u8 *text, u16 n);
u32 ed_clip_len(void);          /* 0: empty */
/* Reads up to n characters from offset pos as plain text; returns the
 * count. */
u16 ed_clip_text(u32 pos, u8 *buf, u16 n);
/* Empties it and gives its memory back; call before mem_shutdown(). */
void ed_clip_clear(void);

#endif
