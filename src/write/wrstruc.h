/* wrstruc.h -- private to Write: what gives a text its structure.
 *
 *   wrstruc.c   objects on the screen, commands
 *   wrlay.c     what paper needs to know of tables, sections, pictures,
 *               references and contents, given to the print core
 *   wrsect.c    sections (WR-23) and pictures (WR-30): words and dialogs
 *   wrtable.c   tables (WR-15): dialogs, sorting, text and tables
 *   wrform.c    formulas in the cells of tables
 *   wrfield.c   bookmarks, references (WR-18), contents and index (WR-33)
 *   wrmove.c    whole paragraphs: copying, moving
 *   wroutl.c    the outline view (WR-17)
 *
 * Some paragraphs are OBJECTS: their style says what they are and their text
 * holds words "key=value", then after TABs what may have blanks in it
 * (docs/formats/gw.md). Included by wr_int.h. */
#ifndef WRSTRUC_H
#define WRSTRUC_H

/* ================= objects ================= */
#define WO_NONE 0
#define WO_TABLE 1              /* settings of the table that follows */
#define WO_SECTION 2
#define WO_IMAGE 3
#define WO_TOC 4                /* contents follow: paragraphs toc1 .. toc4 */
#define WO_INDEX 5              /* an index begins, or with "end" ends */
#define WO_OBJECT 6             /* a chart (wrchart.c) */
#define WO_CHAPTER 7            /* a file (wrbook.c) */
int wr_object(const TxDoc *tx, u16 pattr);      /* WO_* */
/* Level 1 .. 4 of an entry of the contents, 0: it is none. */
int wr_toc_level(const TxDoc *tx, u16 pattr);
/* What the program writes itself and nobody spells: by its style; rows, items
 * and titles by where they stand. */
int wr_made_style(const TxDoc *tx, u16 pattr);
#ifdef GUS_FULL
int wr_made_para(const TxDoc *tx, u32 pos);
#endif
/* Part no (0: the words) of the object at pos. Returns 0 if it is not there. */
int wr_object_part(const TxDoc *tx, u32 pos, int no, char *buf, u16 size);
/* For EdHooks.object. */
int wr_object_line(void *ctx, EdView *v, const char *style, u32 pos, int line,
                   char *buf, u16 size);
/* Enter on an object: its dialog. Returns 0 if the cursor is at none. */
int wr_object_edit(WrWin *w);
/* The commands of src/res/struc.grc; GE_UNSUPPORTED, TUI_CS_UNKNOWN: another. */
int wr_struc_command(WrWin *w, u16 cmd, const TuiArg *arg);
u8 wr_struc_state(WrWin *w, u16 cmd);

/* ================= sections and pictures (wrsect.c) ================= */
#define SECT_PAGE_MAX 200
typedef struct WrSect {
    PrSection sec;              /* sec.page: not set here */
    u8 has_page;                /* page is a page setup of its own */
    u8 has_head;                /* so are header and footer */
    u16 first;                  /* number of its first page, 0: goes on */
    char page[SECT_PAGE_MAX];
    char header[3][48], footer[3][48];
} WrSect;
/* Of the paragraph at pos; NULL: a new one. */
void wr_sect_read(const TxDoc *tx, u32 pos, WrSect *s);
/* The page setup that holds in front of pos. */
void wr_page_here(const TxDoc *tx, u32 pos, PrPage *page);
void wr_section_dialog(WrWin *w, u32 pos, int is_new);
void wr_image_dialog(WrWin *w, u32 pos, int is_new);

/* ================= paper (wrlay.c) ================= */
struct WrLay;
int wr_lay_new(struct WrLay **out, struct WrLayout *l);
void wr_lay_free(struct WrLay *k);
/* Path of the document, that of a picture is relative to. */
void wr_layout_path(struct WrLayout *l, const char *path);
int wr_lay_para(void *layout, u32 at, u16 pattr, int step, PrPara *p);
u16 wr_lay_run(void *layout, u32 at, u16 attr, PrRun *r);
/* 1 if a paragraph is not printed: the source leaves it out. */
int wr_lay_skipped(const TxDoc *tx, u16 pattr);
/* Finds all that can be referred to. Returns 1 if numbers of pages stand in
 * the text, 0 or an error. Goes over the whole text. */
int wr_lay_scan(struct WrLayout *l);
/* What the job has met so far: numbers of pages; references. */
int wr_lay_numbers(const struct WrLayout *l);
int wr_lay_refs(const struct WrLayout *l);
/* 1 if nothing was met that depends on other parts of the text, or on the page
 * it is on: neither these nor notes, other fields, formulas. */
int wr_lay_plain(const struct WrLayout *l);

/* A place that can be referred to: a heading or a bookmark. */
typedef struct WrTarget {
    u32 pos;                    /* the paragraph; of a bookmark its field */
    u16 hash;                   /* of its name */
    u16 notes;                  /* footnotes before it */
    u16 dest;                   /* its number as a destination */
    u8 level;                   /* of a heading with text, else 0 */
    u8 mark;                    /* a bookmark */
} WrTarget;
#define WR_TARGETS 2000
typedef struct WrTargets {
    MemH tab;                   /* WrTarget[] */
    u16 n;
    u8 pages;                   /* numbers of pages stand in the text */
    u8 refs;                    /* references do */
} WrTargets;
int wr_targets_find(WrTargets *t, const TxDoc *tx);
void wr_targets_free(WrTargets *t);
int wr_target_get(const WrTargets *t, u16 i, WrTarget *out);
/* The bookmark of that name; -1: there is none. */
int wr_target_named(const WrTargets *t, const TxDoc *tx, const char *name);
/* Text of a paragraph without notes and fields, cut to size - 1. */
u16 wr_plain_text(const TxDoc *tx, u32 pos, char *buf, u16 size);

/* ================= fields (wrfield.c) ================= */
#define FIELD_MAX 80            /* longest code */
#define WF_NONE 0
#define WF_AUTHOR 1             /* "author" */
#define WF_REF 2                /* "ref NAME": the text there */
#define WF_PAGEREF 3            /* "pageref NAME": its page */
#define WF_NOTEREF 4            /* "noteref NAME": number of the note there */
#define WF_MARK 5               /* "bm NAME": the place itself */
#define WF_ENTRY 6              /* "xe TERM" or "xe TERM:SUB": for the index */
/* Kind of a field code; *arg what stands behind its first word. */
int wr_field_kind(const char *code, const char **arg);
/* Reads the code of the field that contains pos; returns where it starts. */
u32 wr_field_code(const TxDoc *tx, u32 pos, char *buf, u16 size);
/* Who wrote the document: its property "author", else the user. */
void wr_author(const TxDoc *tx, char *buf, u16 size);
int wr_field_command(WrWin *w, u16 cmd, const TuiArg *arg);

/* Contents and index made anew in tx, which is no open document, before it is
 * printed. _at: path says where it is from, for the pictures in it. */
int wr_generate(TxDoc *tx, const GssSheet *sheet);
int wr_generate_at(TxDoc *tx, const GssSheet *sheet, const char *path);
/* A copy for files of other formats, with values for formulas and the text of
 * references; NULL if there is nothing of that in it. */
int wr_resolved(TxDoc **out, const TxDoc *tx);
/* Contents and index in the document of the window, as one undo step. */
int wr_update_fields(WrWin *w);

/* ================= tables (wrtable.c, wrform.c) ================= */
int wr_table_command(WrWin *w, u16 cmd, const TuiArg *arg);
void wr_table_dialog(WrWin *w);
/* Value of the formula in the cell from .. to-1 as a text: for EdHooks.cell. */
void wr_cell_value(void *ctx, EdView *v, u32 from, u32 to, char *buf,
                   u16 size);
/* Values of the formulas in the tables of a text. Each operation on it goes to
 * _op, after it was done. */
struct WrForms;
struct WrForms *wr_forms_new(const TxDoc *tx);
void wr_forms_free(struct WrForms *f);
void wr_forms_op(struct WrForms *f, const u8 *op, u16 n);
/* Puts the value of the formula in the cell at pos into buf; 0: it has none.
 * After a change of the table it is the old one unless `wait`. */
int wr_forms_value(struct WrForms *f, u32 pos, int wait, char *buf, u16 size);
/* Some work at tables that have changed: 1 there is more, 0 none is left, 2
 * the values of the table from .. to-1 are new. */
int wr_forms_slice(struct WrForms *f, u32 *from, u32 *to);
/* Puts the values in place of the formulas in a copy to be exported. */
int wr_forms_replace(TxDoc *tx);

/* ================= whole paragraphs (wrmove.c) ================= */
/* The paragraphs a .. b-1 and b .. end-1 change places, with their notes and
 * comments; mostly as one operation. */
int wr_swap_paras(WrDoc *d, u32 a, u32 b, u32 end, int *join);
/* Copies those from .. to-1 in front of the one at `at`, at <= from. */
int wr_copy_paras(WrDoc *d, u32 at, u32 from, u32 to, int *join);
/* The comments on them go `by` characters further on. */
int wr_take_comments(WrDoc *d, u32 from, u32 to, i32 by, int *join);
/* Deletes them. If that is all there was, an empty one of style `rest`
 * stays. */
int wr_remove_paras(WrDoc *d, u32 from, u32 to, u16 rest, int *join);

/* ================= the outline view (wroutl.c, WR-17) ================= */
int wr_outlining(const WrWin *w);
/* CMD_VIEW_OUTLINE, and all commands while it shows, before anybody else gets
 * them. */
int wr_outline_command(WrWin *w, u16 cmd, const TuiArg *arg);
int wr_outline_event(WrWin *w, const TuiEvent *ev);
void wr_outline_paint(WrWin *w);
int wr_outline_idle(WrWin *w);
/* Follows an operation, after it was done. */
void wr_outline_op(WrWin *w, const u8 *op, u16 n);
void wr_outline_close(WrWin *w);        /* back to the text */
void wr_outline_free(WrWin *w);
#endif
