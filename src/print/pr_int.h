/* pr_int.h -- private declarations shared by the print core's files.
 *
 *   pr_metrics.c  generated width tables     pr_font.c   font queries
 *   pr_page.c     page setup                 pr_out.c    numbers, strings
 *   pr_para.c     pulls paragraphs, breaks lines, builds line records
 *   pr_job.c      fills pages with the records, runs the job
 *   pr_ps.c pr_pdf.c pr_pcl.c pr_text.c pr_cells.c    drivers
 */
#ifndef PR_INT_H
#define PR_INT_H

#include "gusprint.h"
#include "gusmem.h"

#define PR_BULLET 0x95

/* ---- fonts ---- */
#define PR_NWIDTHS 95           /* codes 32..126 */

typedef struct PrFont {
    const char *name;
    u16 ascent, descent;
} PrFont;

extern const PrFont pr_fonts[PR_NFONTS];

/* Widths of the characters from 32 on. Good until two other fonts have been
 * asked for: on DOS the tables are in the code segment of their overlay and
 * are copied. The build host does the same, for its tests. */
const u16 *pr_widths(int font);
#ifdef GUS_DOS
#define PR_CODE __based(__segname("_CODE"))
#else
#define PR_CODE
#endif
#if defined GUS_DOS || defined GUS_HOST
#define PR_WIDTHS_FN(table) \
    const u16 *pr_widths(int font) \
    { \
        static u16 held[3][PR_NWIDTHS]; \
        static u8 no[3];        /* font + 1 */ \
        static u8 last; \
        u16 i; \
        for (i = 0; i < 3 && no[i] != font + 1; i++) \
            ; \
        if (i < 3) { \
            last = (u8)i; \
            return held[i]; \
        } \
        last = (u8)((last + 1) % 3); \
        no[last] = (u8)(font + 1); \
        for (i = 0; i < PR_NWIDTHS; i++) \
            held[last][i] = table[font][i]; \
        return held[last]; \
    }
#else
#define PR_WIDTHS_FN(table) \
    const u16 *pr_widths(int font) \
    { \
        return table[font]; \
    }
#endif

/* w * size / 1000 without overflow, for w up to 4,000,000. */
PrLen pr_scale(u32 w, PrLen size);

/* ---- output helpers for PostScript and PDF ---- */
/* Writes v / 1000 with up to three decimals into buf (16 bytes), without a
 * terminator. Returns the length. */
u16 pr_fix(char *buf, PrLen v);
/* Writes pr_fix(v) and a space. */
void pr_put_fix(IoWr *w, PrLen v);
/* Writes "(text)" with escapes; bytes that no font shows become spaces. */
void pr_put_string(IoWr *w, const u8 *s, u16 n);

/* The same into buf for a string of up to PR_SHORT plain characters.
 * Returns the length, or 0 if pr_put_string has to be used. */
#define PR_SHORT 40
u16 pr_short_string(char *buf, const u8 *s, u16 n);

/* Frees what the PDF driver keeps outside o->state. */
void pr_pdf_drop(PrOut *o);

/* ---- fixed-pitch grid ---- */
#define PR_CELL_W 7200L
#define PR_CELL_H 12000L
/* The margins on it. */
#define GRID_LEFT(x) (((x) + PR_CELL_W / 2) / PR_CELL_W * PR_CELL_W)
#define GRID_RIGHT(x) ((x) / PR_CELL_W * PR_CELL_W)

/* ---- the job ----
 * The caps below, the job itself and the PDF state add up to 47 KB. */
#define PR_TEXT_CAP 16384U      /* paragraph text; longer ones are split */
#define PR_RUN_MAX 512U
#define PR_RUNS_CAP 512U        /* runs of a paragraph; more split it, too */
#define PR_QUEUE_CAP 12288U     /* lines waiting for their page */
#define PR_NOTES_CAP 7168U      /* footnote lines of the page */
#define PR_HEAD_CAP 2560U       /* table header rows kept for repetition */
#define PR_MAX_PIECES 128       /* words on one line */
#define PR_NSTYLES 4

/* A run in the paragraph buffer; it ends where the next one starts. */
typedef struct PrRunRec {
    u16 off;
    u16 flags;
    u16 num;                    /* footnote number of PR_R_NOTE runs */
} PrRunRec;

/* A run's flags resolved to numbers. */
typedef struct PrStyle {
    u16 flags;
    u8 font;
    PrLen size;
    u16 pt, frac;               /* size / 1000 and the rest */
    PrLen dy;                   /* baseline shift, positive is down */
    PrLen space;                /* width of a space */
} PrStyle;

/* A word, or the part of a word within one run. */
#define PR_P_TEXT 0
#define PR_P_NOTE 1             /* footnote number */
#define PR_P_PAGE 2             /* fields */
#define PR_P_PAGES 3
#define PR_P_DATE 4
#define PR_P_TITLE 5

typedef struct PrPiece {
    PrLen x, w;                 /* natural position on the line, width */
    u16 off, len;
    u16 run;
    u16 spaces;                 /* spaces before it */
    u8 kind;
    u8 tab;                     /* a tab comes before it */
} PrPiece;

typedef struct PrCur {          /* a position in the paragraph */
    u16 run, off;
} PrCur;

/* A cell of a table row; other paragraphs are laid out as one cell. */
typedef struct PrCell {
    PrCur cur;
    u16 end;
    u16 from;                   /* start of the current line */
    PrLen x, w;                 /* where the text goes */
    u8 done;
} PrCell;

/* A laid-out line in the queue: this header and then its operations. The
 * operations have absolute x and y relative to the top of the line. */
#define PR_REC_LINE 0
#define PR_REC_NOTE 1           /* footnote line of the line before it */
#define PR_REC_BREAK 2

#define PR_F_HARD 0x01          /* no page break before: widow control, rows */
#define PR_F_KEEP 0x02          /* no page break before: keep with next */
#define PR_F_FORCE 0x04         /* page break before */
#define PR_F_ROW 0x08
#define PR_F_HEAD 0x10          /* header row */
#define PR_F_TABLE 0x20         /* first line of a table */
#define PR_F_DOWN 0x40          /* has a rule below */

typedef struct PrRec {
    u16 size;                   /* bytes including the operations */
    u8 kind, flags;
    PrLen gap;                  /* space above, dropped at a page top */
    PrLen up;                   /* height taken by the rule above */
    PrLen height;
    u32 para, off;
} PrRec;

#define PR_OP_TEXT 0
#define PR_OP_PAGE 1            /* text is the page number */
#define PR_OP_RULE 2
#define PR_OP_UP 3              /* rule left out below another one */
#define PR_OP_DRAW 4            /* a PrDrawOp follows, alone in its record */

typedef struct PrOp {
    u8 kind, font;
    u16 len;                    /* text bytes that follow, padded to 4 */
    PrLen x, y;
    PrLen size;                 /* of the font; thickness of a rule */
    PrLen x1, y1;               /* end of a rule; text: absent */
} PrOp;
typedef struct PrDrawOp {
    int (*fn)(void *ctx, u16 arg, PrOut *o, PrLen x, PrLen y, PrLen w,
              PrLen h);
    void *ctx;
    PrLen w, h;
    u16 arg;
} PrDrawOp;
#define PR_OP_TEXT_SIZE 16U
#define PR_OP_RULE_SIZE 24U
#define PR_PAD4(n) ((u16)(((n) + 3U) & ~3U))

/* A byte queue in a memory block that grows up to cap. */
typedef struct PrBuf {
    MemH h;
    u16 size, cap;              /* now, at most */
    u16 head, tail;
} PrBuf;

struct PrJob {
    PrOut out;
    PrSource src;
    PrLineFn fn;                /* page map */
    void *fn_ctx;
    int err;                    /* GE_BUSY while running */
    u8 flags;
    u8 fixed;                   /* grid layout */
    u8 pass;
    u8 quiet;                   /* no driver calls */
    u8 begun;                   /* begin_doc has run */

    PrLen left, right, top, bottom;     /* body */

    /* pr_para.c: the current paragraph */
    PrPara para;
    u32 para_no, para_base;     /* index; offset of the buffer in it */
    MemH text, runs;
    u16 text_size, runs_size;   /* allocated bytes, records */
    u16 text_len, nruns;
    u8 active;                  /* lines are left */
    u8 split;                   /* the paragraph goes on after this part */
    u8 in_table;
    u8 keep_prev;               /* the last paragraph wants this one */
    u8 ncells;
    u16 line_no;
    PrLen base;                 /* baseline below the top of a line */
    PrLen after;                /* space owed to the last paragraph */
    PrLen edge[PR_MAX_COLS + 1];        /* column edges of a row */
    PrCell cell[PR_MAX_COLS];
    PrStyle style[PR_NSTYLES];
    u8 nstyles, style_next;
    u16 note_no;                /* last footnote number */
    /* footnotes of the current line being laid out */
    u8 noting;
    u8 note_cell;
    u8 note_first;
    u16 note_run;
    u16 note_num;
    PrCur note_cur;
    u16 note_end;
    PrLen note_size, note_leading;
    u8 note_font;
    u8 has_notes;               /* the paragraph has footnotes */
    u8 bar;                     /* the line being built has PR_R_BAR */
    u8 *qp;                     /* the queue, locked for the open record */
    u16 rec_at;                 /* queue offset of the open record */
    u16 last_rec;               /* ... of the last line */

    PrPiece piece[PR_MAX_PIECES + 1];
    u16 npieces;

    /* pr_job.c */
    PrBuf q, notes, head;
    u8 check;                   /* a group of lines may be complete */
    u8 flush;                   /* end of document */
    u8 squeeze;                 /* queue full: send off all before sq_end */
    u16 sq_end;
    u16 emit_left;              /* lines of the group being output */
    u8 forced;                  /* the group is too big for a page */
    u8 page_open, page_ending, note_rule;
    u8 below;                   /* the last line had a rule below */
    u8 head_row;                /* the last line belonged to a header row */
    u8 heading;                 /* repeating header rows */
    u16 body_lines;             /* on this page */
    u16 pages, total_pages;
    PrLen y;
    u16 page_notes;             /* note lines given to this page */
    u16 notes_split;            /* offset in notes of the first other one */
    PrLen notes_h, notes_y;
    PrLen head_h;
};

/* pr_job.c: byte queues. Makes room for n bytes at the tail; GE_TOOBIG if
 * there is none. May move the contents down: the job's offsets into j->q
 * are adjusted. */
int pr_buf_room(PrJob *j, PrBuf *b, u16 n);
/* Number that &p and "page" show for the page being filled. */
u16 pr_page_no(const PrJob *j);

/* pr_para.c */
/* Pulls the next paragraph. GE_EOF at the end of the document. */
int pr_para_next(PrJob *j);
/* Lays out one line, or one line of a footnote of the last line, into the
 * queue. GE_TOOBIG if the queue is full: nothing has changed. */
int pr_para_line(PrJob *j);
int pr_note_line(PrJob *j);

#endif
