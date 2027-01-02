/* pr_int.h -- private declarations shared by the print core's files.
 *
 *   pr_metrics.c  generated width tables     pr_font.c   font queries
 *   pr_chars.c    characters in the sets of printers
 *   pr_kern.c     kerning, with the generated pr_kerns.h
 *   pr_hyph.c     hyphenation, with the generated pr_hytab.c
 *   pr_page.c     page setup                 pr_out.c    numbers, strings
 *   pr_table.c    widths of table columns from the contents
 *   pr_para.c     pulls paragraphs, breaks lines, builds line records
 *   pr_fill.c     fills pages and columns with the records
 *   pr_sect.c     sections, columns of equal height, pages of destinations
 *   pr_job.c      queues, output of a record, the job
 *   pr_mark.c     links, outline, pictures: what only some drivers have
 *   pr_ps.c pr_pdf.c pr_pcl.c pr_text.c pr_escp.c pr_cells.c    drivers
 *   pr_pdfx.c     PDF links and outline       pr_zip.c   PDF compression
 *   pr_grid.c     the page of characters of pr_text.c and pr_escp.c
 */
#ifndef PR_INT_H
#define PR_INT_H

#include "gusprint.h"
#include "gusmem.h"

#define PR_BULLET 0x95

/* ---- fonts ---- */
#define PR_NWIDTHS 119          /* codes 32..126, then the other widths that
                                 * characters from 128 on have, and 0 */
extern const u8 pr_high[128];   /* the entries of those: pr_metrics.c */
extern u8 pr_low[32];           /* those of pr_letters(); 0: no character */
/* The entry of a character in what pr_widths() gives. */
#define PR_COL(c) ((u8)((c) - 32) < 95 ? (u8)((c) - 32) \
                   : (c) >= 128 ? pr_high[(c) - 128] : pr_low[(c) & 31])

typedef struct PrFont {
    const char *name;
    u16 ascent, descent;
} PrFont;

extern const PrFont pr_fonts[PR_NFONTS];

/* Widths of the characters, by PR_COL. Good until two other fonts have been
 * asked for: on DOS the tables are in the code segment of their overlay and
 * are copied. The build host does the same, for its tests. */
const u16 *pr_widths(int font);
#ifdef GUS_DOS
#define PR_CODE __based(__segname("_CODE"))
#else
#define PR_CODE
#endif
#if defined GUS_DOS || defined GUS_HOST
#define PR_COPY_TABLES 1
#endif
#ifdef PR_COPY_TABLES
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

/* Who made a file, in its head. */
#define PR_MAKER "GUS " GUS_VERSION_STR

/* Writes a PR_CODE array of characters of the same file: read by index on DOS, see
 * pr_ps.c. */
#ifdef GUS_DOS
#define PR_PUT_CODE(w, s) do { \
        u16 pc_i; \
        for (pc_i = 0; (s)[pc_i] != 0; pc_i++) \
            io_putc(w, (s)[pc_i]); \
    } while (0)
#else
#define PR_PUT_CODE(w, s) io_puts(w, s)
#endif

/* ---- character sets (pr_chars.c) ---- */
/* The character of a set (PR_CS_*, not UTF-8) for one of the suite's: 0 if it
 * has none; pr_char_in gives what stands for it then. Control characters are
 * blanks. */
#define PR_CS_WIN 0x40          /* Windows Latin 1 of PCL printers */
u8 pr_char_has(int set, u8 c);
u8 pr_char_in(int set, u8 c);
void pr_put_char(IoWr *w, int set, u8 c);       /* PR_CS_UTF8, too */
u8 pr_text_set(void);           /* PR_CS_* of the plain text driver */
u8 pr_char_pdfdoc(u8 c);        /* in titles and the outline of a PDF file */

/* ---- letters for tags (pr_out.c) ----
 * A tag like {u+0141} in a text for a PDF file, if the fonts there have the letter:
 * the first of its bytes becomes a free code from 1 to 31, the others PR_SKIP, which
 * has no width and is not written. So all places in the text stay what they were.
 * There are 25 codes, for one job at a time; what finds none stays a tag. */
#define PR_SKIP 8
void pr_letters(const PrOut *o, u8 *s, u16 n);
u16 pr_letter(u8 c);            /* the Unicode number for such a code, or 0 */
void pr_letters_end(const PrOut *o);

/* ---- kerning (pr_kern.c) ---- */
/* What the pairs in a string add to its width, in 1/1000 of the size; n at
 * most 255. */
i16 pr_kern_sum(int font, const u8 *s, u16 n);
/* Number of characters up to and with the first one that is kerned with the
 * next, and by how much; n with *k = 0 if there is none. */
u16 pr_kern_next(int font, const u8 *s, u16 n, int *k);

/* ---- hyphenation (pr_hyph.c, pr_hytab.c) ---- */
#define PR_HYPH_SIZE 19105U     /* of all tables */
#define PR_HY_ROOT 0
#define PR_HY_HEADS 1
#define PR_HY_LISTS 2
#define PR_HY_WORDS 3
#define PR_HY_TRIE 4
#define PR_HY_PARTS 5

typedef struct PrHyTab {        /* see tools/mkhyph.py */
    const u16 *root, *heads;
    const u8 *lists, *words, *trie;
} PrHyTab;

#ifdef PR_COPY_TABLES
/* Copies the tables to `to`, PR_HYPH_SIZE bytes; at[] says where each is. */
void pr_hytab_copy(u8 *to, u16 *at);
#define PR_HY_PART(part, table) \
        at[part] = n; \
        memcpy(to + n, table, sizeof table); \
        n = (u16)(n + sizeof table);
#define PR_HYTAB_FN(trie, root, heads, lists, words) \
    void pr_hytab_copy(u8 *to, u16 *at) \
    { \
        u16 n = 0; \
        PR_HY_PART(PR_HY_ROOT, root) \
        PR_HY_PART(PR_HY_HEADS, heads) \
        PR_HY_PART(PR_HY_LISTS, lists) \
        PR_HY_PART(PR_HY_WORDS, words) \
        PR_HY_PART(PR_HY_TRIE, trie) \
    }
#else
void pr_hytab_get(PrHyTab *t);
#define PR_HYTAB_FN(t_, r_, h_, l_, w_) \
    void pr_hytab_get(PrHyTab *t) \
    { \
        t->trie = t_; \
        t->root = r_; \
        t->heads = h_; \
        t->lists = l_; \
        t->words = w_; \
    }
#endif

/* w * size / 1000 without overflow, for w up to 4,000,000. */
PrLen pr_scale(u32 w, PrLen size);
/* a * b / c for lengths up to 14,400 points, c > 0; to four digits. */
PrLen pr_ratio(PrLen a, PrLen b, PrLen c);

/* ---- output helpers for PostScript and PDF ---- */
/* Writes v / 1000 with up to three decimals into buf (16 bytes), without a
 * terminator. Returns the length. */
u16 pr_fix(char *buf, PrLen v);
/* Writes pr_fix(v) and a space. */
void pr_put_fix(IoWr *w, PrLen v);
/* Writes "(text)" with escapes, in the encoding of the fonts: that of the suite.
 * Codes without a character become '?', control characters spaces. */
void pr_put_string(IoWr *w, const u8 *s, u16 n);
/* The same for a title in a PDF file, in PDFDocEncoding. */
void pr_put_doc_string(IoWr *w, const u8 *s, u16 n);

/* The same into buf for a string of up to PR_SHORT plain characters.
 * Returns the length, or 0 if pr_put_string has to be used. */
#define PR_SHORT 40
u16 pr_short_string(char *buf, const u8 *s, u16 n);

/* Makes *h (0: not there yet) hold at least need entries of unit bytes, at
 * most cap; new ones are 0. *have is what it holds now. */
int pr_grow(MemH *h, u16 *have, u16 need, u16 cap, u16 unit);

/* ---- what only some drivers have ----
 * o->x is set by begin_doc; so it is there behind the drivers that modules put
 * before one of these to leave out pages. */
typedef struct PrEpsCopy PrEpsCopy;
typedef struct PrEpsAt {
    PrEps box;
    PrLen x, y, w, h;           /* where it goes */
} PrEpsAt;

#define PR_M_DEST 0             /* id, x0, y0 */
#define PR_M_LINK 1             /* id, the rectangle */
#define PR_M_HEAD 2             /* id is the level; y0, text */
#define PR_LEVELS 9
#define PR_HEAD_MAX 100         /* bytes of a heading */
typedef struct PrMark {
    u8 kind;
    u16 id;
    PrLen x0, y0, x1, y1;
    const u8 *text;
    u16 len;
} PrMark;

/* Each may be NULL. They do nothing while no page is open: one that has been
 * left out by a driver of a module before this one. */
typedef struct PrDriverX {
    /* Frees what the driver keeps outside of o->state. */
    void (*drop)(PrOut *o);
    int (*mark)(PrOut *o, const PrMark *m);
    /* Begins a picture; *copy is to be stepped and freed. */
    int (*eps)(PrOut *o, const char *path, const PrEpsAt *at,
               PrEpsCopy **copy);
    /* Text with `each` added to every space in it. For drivers without it the
     * words of justified lines come one by one. */
    int (*spread)(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n, PrLen each);
} PrDriverX;

/* Begins a picture, or draws a frame if the driver has none or the file cannot
 * be read: then *copy is NULL. */
int pr_eps_begin(PrOut *o, const char *path, const PrEpsAt *at,
                 PrEpsCopy **copy);
int pr_eps_ps(PrOut *o, const char *path, const PrEpsAt *at,
              PrEpsCopy **copy);
/* Copies up to 1 KB. GE_BUSY: there is more. */
int pr_eps_step(PrOut *o, PrEpsCopy *c);
void pr_eps_free(PrEpsCopy *c);

/* ---- PDF: compression (pr_zip.c) ---- */
#define PR_ZIP_WINDOW 4096U
#define PR_ZIP_HASH 1024U
#define PR_ZIP_ROOM 2048U       /* what may be written between two feeds */
#define PR_ZIP_PIECE 192U       /* and what is worth compressing */
typedef struct PrZip {
    IoWr in;                    /* write to this */
    IoWr *to;
    u32 a, b;                   /* Adler-32 */
    u32 bits;
    u16 done;                   /* bytes of buf that are compressed */
    u8 nbits, nout;
    u8 out[64];
    u8 code[144];               /* of literals, reversed */
    u16 head[PR_ZIP_HASH];      /* last place with this hash, + 1 */
    u8 buf[2 * PR_ZIP_WINDOW];
} PrZip;
PrZip *pr_zip_new(IoWr *to);    /* freed with mem_pfree */
void pr_zip_begin(PrZip *z);    /* a new stream */
int pr_zip_feed(PrZip *z);
int pr_zip_end(PrZip *z);

/* ---- PDF: links and outline (pr_pdfx.c) ---- */
typedef struct PrArray {
    MemH h;
    u16 have, n;
} PrArray;
typedef struct PrPdfX {
    PrArray link, dest, head, text;
    u16 linked;                 /* links of the page that are written */
    u8 level;                   /* of the last heading */
    u8 outlined;
    u16 last[PR_LEVELS + 1];    /* heading of each level */
    u16 next[PR_LEVELS + 2], final[PR_LEVELS + 2], count[PR_LEVELS + 2];
    u16 at;
    u16 root, dests;            /* objects, 0: none */
} PrPdfX;
void pr_pdfx_free(PrPdfX *x);
int pr_pdfx_mark(PrPdfX *x, const PrMark *m, u16 page, PrLen height);
/* For the page object. GE_BUSY: there are more than `most`. */
int pr_pdfx_links(PrOut *o, PrPdfX *x, u16 most);
/* Writes `most` objects at the end of the file, from object *count on, which
 * goes up. GE_BUSY: there is more. */
int pr_pdfx_end(PrOut *o, PrPdfX *x, u16 *count, u16 most);
void pr_pdfx_catalog(PrOut *o, const PrPdfX *x);
/* pr_pdf.c: records where object n starts and writes its first line. */
int pr_pdf_obj(PrOut *o, u16 n);
u16 pr_pdf_page_obj(u16 page);

/* ---- a page of characters (pr_grid.c) ---- */
#define PR_GRID_COLS 240
#define PR_GRID_BLOCKS 64
#define PR_G_BOLD 0x01
#define PR_G_ITALIC 0x02
#define PR_G_UNDER 0x04
#define PR_G_STRIKE 0x08
#define PR_G_WIDE 0x10
#define PR_G_ACROSS 0x20        /* rules */
#define PR_G_DOWN 0x40
#define PR_G_HALF 0x80          /* second half of a wide character */
typedef struct PrGrid {
    MemH block[PR_GRID_BLOCKS];
    PrLen cw, ch;
    u16 rows, used;
    u8 cols;
    u8 wide;                    /* the printer has double width */
    int err;
    u8 set;                     /* PR_CS_* for pr_grid_masked */
    u8 sign[PR_GRID_COLS];      /* the row of the last pr_grid_row */
} PrGrid;
void pr_grid_begin(PrGrid *g, const PrPage *p);
void pr_grid_clear(PrGrid *g);
int pr_grid_text(PrGrid *g, PrLen x, PrLen y, int font, PrLen size,
                 const u8 *t, u16 n);
int pr_grid_rule(PrGrid *g, PrLen x0, PrLen y0, PrLen x1, PrLen y1);
/* Puts the characters of a row into g->sign and PR_G_* into look; lines: rules
 * as codes below 16, whose bits say where the line goes: left 1, right 2, up 4,
 * down 8. Returns the columns in use. */
u8 pr_grid_row(PrGrid *g, u16 row, u8 *look, int lines);
/* Writes n columns: ch, or with 0 the character, where look a is set. */
void pr_grid_masked(IoWr *w, const PrGrid *g, const u8 *look, u8 n, u8 a,
                    u8 ch);

/* The usual cell, 10 cpi by 6 lpi. */
#define PR_CELL_W 7200L
#define PR_CELL_H 12000L
#define PR_CELL_PAD PR_PT(4)    /* beside the rules between columns */

/* ---- the job ----
 * The caps below, the job itself and the PDF state without compression add up
 * to 48 KB; compression takes 11 KB more, columns of equal height 16 KB, and
 * hyphenation on DOS 19 KB. */
#define PR_TEXT_CAP 16384U      /* paragraph text; longer ones are split */
#define PR_RUN_MAX 512U
#define PR_RUNS_CAP 512U        /* runs of a paragraph; more split it, too */
#define PR_QUEUE_CAP 12288U     /* lines waiting for their page */
#define PR_QUEUE_HOLD 28672U    /* a page of columns to be made even */
#define PR_NOTES_CAP 7168U      /* footnote lines of the page */
#define PR_HEAD_CAP 2560U       /* table header rows kept for repetition */
#define PR_MAX_PIECES 128       /* words on one line */
#define PR_NSTYLES 4

/* A run in the paragraph buffer; it ends where the next one starts. */
typedef struct PrRunRec {
    u16 off;
    u16 flags;
    u16 num;                    /* footnote number of PR_R_NOTE runs;
                                 * destination of a field "page:N" */
    u16 link;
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
#define PR_P_REF 6              /* page of a destination */

typedef struct PrPiece {
    PrLen x, w;                 /* natural position on the line, width */
    u16 off, len;
    u16 run;
    u16 spaces;                 /* spaces before it */
    u8 kind;
    u8 tab;                     /* a tab comes before it */
    u8 hyphen;                  /* w has room for one that is set after it */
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

#define PR_BAR_W 1000L          /* thickness of change bars; no table has rules
                                 * like that, see pr_cells.c */
/* A laid-out line in the queue: this header and then its operations. The
 * operations have absolute x and y relative to the top of the line. */
#define PR_REC_LINE 0
#define PR_REC_NOTE 1           /* footnote line of the line before it */
#define PR_REC_BREAK 2          /* page break */
#define PR_REC_COLUMN 3         /* column break */
#define PR_REC_SECTION 4        /* PrJob.next begins. No line is laid out
                                 * before that has happened */

#define PR_F_HARD 0x01          /* no page break before: widow control, rows */
#define PR_F_KEEP 0x02          /* no page break before: keep with next */
#define PR_F_FORCE 0x04         /* page break before */
#define PR_F_ROW 0x08
#define PR_F_HEAD 0x10          /* header row */
#define PR_F_TABLE 0x20         /* first line of a table */
#define PR_F_DOWN 0x40          /* has a rule below */
#define PR_F_COLUMN 0x80        /* column break before */

typedef struct PrRec {
    u16 size;                   /* bytes including the operations */
    u8 kind, flags;
    u16 dest;                   /* destination that begins here, 0: none */
    u16 spare;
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
#define PR_OP_WORD 5            /* text with y, font and size of the text
                                 * before it; these are not stored */
#define PR_OP_LINK 6            /* rectangle; size is the destination */
#define PR_OP_HEAD 7            /* text for the outline; font is the level */
#define PR_OP_EPS 8             /* a PrPicture follows; last in its record */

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
#define PR_OP_SPREAD 9          /* text; x1 is added to every space in it */
#define PR_OP_TEXT_SIZE 16U
#define PR_OP_WORD_SIZE 8U
#define PR_OP_RULE_SIZE 24U
#define PR_PAD4(n) ((u16)(((n) + 3U) & ~3U))

typedef struct PrPicture {      /* follows a PR_OP_EPS, up to the 0 */
    PrEpsAt at;
    char path[GUS_PATH_MAX];
} PrPicture;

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
    u8 fixed;                   /* fixed_pitch of the driver */
    u8 type;                    /* PR_TYPE_* */
    u8 kern;
    u8 marks;                   /* the driver has links */
    u8 spread;                  /* and stretches spaces */
    u8 pass;
    u8 quiet;                   /* no driver calls */
    u8 begun;                   /* begin_doc has run */

    PrLen cw, ch;               /* cell of a grid layout */
    PrLen left, right;          /* first column */
    PrLen top, bottom;          /* body of a page */

    /* pr_para.c: the current paragraph */
    PrPara para;
    u32 para_no, para_base;     /* index; offset of the buffer in it */
    MemH text, runs;
    u16 text_size, runs_size;   /* allocated bytes, records */
    u16 text_len, nruns;
    u8 fine;                    /* the caller wants the shortest steps: a line
                                 * may then be drawn in several ... */
    u16 drawn;                  /* ... and so much of it is done */
    u8 pulling;                 /* it is being read */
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
    u8 wide;                    /* the paragraph is in double width */
    u8 hyphens;                 /* it is hyphenated */
    u8 hyphened;                /* lines up to here that end so */
    u8 hy_open;                 /* 1: hyphenation is open, 2: cannot be */
    u8 hy_at[PR_HYPH_WORD + 8];
    PrLen bar_off;              /* change bars to the left of the text */
    PrLen sec_after;            /* space owed to the end of a section */
    PrLen op_size, op_y;        /* last text of the open record */
    u8 op_font;
    PrPicture pic;              /* of a PR_PARA_EPS */
    u8 *qp;                     /* the queue, locked for the open record */
    u16 rec_at;                 /* queue offset of the open record */
    u16 last_rec;               /* ... of the last line */

    PrPiece piece[PR_MAX_PIECES + 1];
    u16 npieces;

    /* pr_job.c */
    PrBuf q, notes, head;
    u8 flush;                   /* end of document */
    u16 pages, total_pages;
    u16 number;                 /* of this page, or of the next one */
    PrEpsCopy *eps;             /* being copied */

    /* pr_fill.c. A STRIP is the part of a page that a section takes; it has
     * one column or more. */
    u8 check;                   /* a group of lines may be complete */
    u8 squeeze;                 /* queue full: send off all before sq_end */
    u16 sq_end;
    u16 emit_left;              /* lines of the group being output */
    u8 forced;                  /* the group is too big for a column */
    u8 page_open;
    u8 ending;                  /* PR_END_* */
    u8 footed;                  /* the footer has been printed */
    u8 note_rule;
    u8 below;                   /* the last line had a rule below */
    u8 head_row;                /* the last line belonged to a header row */
    u8 heading;                 /* repeating header rows */
    u8 page_used;               /* something is on this page */
    u8 strip_over;              /* the page waits for the next section */
    u8 no_gap;                  /* columns of the strip begin without the
                                 * space above their first line */
    u8 cols, col;               /* columns of the section; this one */
    PrLen col_step;             /* from one to the next */
    PrLen col_line;             /* thickness of the line between them */
    PrLen col_top, limit;       /* of the strip */
    PrLen even;                 /* where its columns end but for the last */
    PrLen low;                  /* longest column yet */
    PrLen notes_max;            /* and most footnotes */
    u16 col_lines;              /* in this column */
    PrLen y;
    u16 page_notes;             /* note lines given to this column */
    u16 notes_split;            /* offset in notes of the first other one */
    PrLen notes_h, notes_y;
    PrLen head_h;

    /* pr_sect.c */
    const PrPage *first, *now, *next;   /* of the job, of this section, of the
                                         * one that waits; out.page is that of
                                         * the page being filled */
    PrPage *copy;               /* three of them, or NULL */
    PrSection sec;              /* the one that waits */
    u8 waiting;
    u8 renumber;                /* the next page is first_page of now */
    u8 balance;                 /* of this section */
    u8 hold;                    /* PR_HOLD_* */
    u16 held_to;                /* queue offset up to which held counts */
    PrLen held;                 /* height of the lines held */
    PrLen fit_lo, fit_hi;       /* bounds for the height of the columns */
    MemH dests;                 /* page number + 1 of each destination */
    u16 dests_size;
};

#define PR_END_COLUMN 1         /* the column is full */
#define PR_END_STRIP 2          /* the section ends, another one follows */
#define PR_END_PAGE 3

/* Lines of a strip whose columns are to be even stay in the queue until they
 * fill the page or are the last ones. */
#define PR_HOLD_OFF 0
#define PR_HOLD_ON 1
#define PR_HOLD_FIT 2           /* looking for the height */

/* pr_job.c: byte queues. Makes room for n bytes at the tail; GE_TOOBIG if
 * there is none. May move the contents down: the job's offsets into j->q
 * are adjusted. */
int pr_buf_room(PrJob *j, PrBuf *b, u16 n);
/* Moves the contents to the start. */
void pr_buf_slide(PrJob *j, PrBuf *b);
/* Appends size bytes at offset off of the queue to another buffer, which is
 * made if it is not there. */
int pr_buf_copy(PrJob *j, PrBuf *to, u16 off, u16 size);
/* Number that &p and "page" show for the page being filled. */
u16 pr_page_no(const PrJob *j);
#define pr_rec_at(q, off) ((const PrRec *)(const void *)((q) + (off)))
/* Performs the operations of a record whose top is at y in this column; up:
 * with the rule above. */
int pr_draw_rec(PrJob *j, const PrRec *r, PrLen y, int up);
/* The same in parts if j->fine is set: GE_BUSY while there is more. */
int pr_draw_part(PrJob *j, const PrRec *r, PrLen y, int up);
/* Runs begin_doc if it has not been. */
int pr_begin(PrJob *j);

/* pr_fill.c: one unit of work each. */
int pr_ending_step(PrJob *j);
int pr_heading_step(PrJob *j);
int pr_emit_line(PrJob *j);
/* Decides where the group at the head of the queue goes. */
int pr_decide(PrJob *j);
/* The queue is full: sends off everything before end. */
int pr_squeeze(PrJob *j, u16 end);
int pr_open_page(PrJob *j);
void pr_end_column(PrJob *j, int how);  /* PR_END_* */
/* Begins a strip at y on the page. */
void pr_begin_strip(PrJob *j, PrLen y);
/* Height of a line after the one before it. top: it is the first of a column;
 * below: the one before has a rule at its bottom. */
PrLen pr_advance(const PrRec *r, int top, int below);
#define PR_NOTE_SEP(j) ((j)->fixed ? (j)->ch : PR_PT(10))   /* between body
                                                             * and footnotes */

/* pr_sect.c */
/* Works out body and columns for section s (NULL: one column) of the page
 * j->now. */
int pr_set_body(PrJob *j, const PrSection *s);
int pr_section_take(PrJob *j, const PrSection *s);
/* The section at the head of the queue: ends what is before it, then begins
 * it. To be called until j->waiting is 0. */
int pr_section_begin(PrJob *j);
/* Work on the lines held. */
int pr_hold_step(PrJob *j);
u16 pr_dest_page(const PrJob *j, u16 dest);     /* + 1, 0: not known */
int pr_dest_here(PrJob *j, u16 dest);

/* pr_para.c */
/* Pulls the next paragraph. GE_EOF at the end of the document, GE_BUSY: call
 * again. */
int pr_para_next(PrJob *j);
/* Reads some of its text, while j->pulling is set. */
int pr_para_pull(PrJob *j);
/* Lays out one line, or one line of a footnote of the last line, into the
 * queue. GE_TOOBIG if the queue is full: nothing has changed. */
int pr_para_line(PrJob *j);
int pr_note_line(PrJob *j);

#endif
