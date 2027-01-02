/* wrext.h -- private to Write: files that come after its first set.
 *
 *   wrbuild.c   building a text from front to back
 *   wrchars.c   other character sets
 *   wrrtf.c     RTF, reading               wrrtfo.c  writing (WR-32)
 *   wrtex.c     LaTeX, writing             wrtroff.c troff, writing (WR-32)
 *   wrmerge.c   mail merge: the texts      wrmdata.c   the data
 *   wrmprint.c  printing them, labels      wrmui.c     the dialogs (WR-26)
 *   wrchart.c   charts in a document       wrlink.c  links to a workbook
 *   wrlinkc.c   its cells                  wrlinku.c the dialog (WR-27)
 *   wrthes.c    the dialog of the thesaurus (WR-28)
 *   wrstyle.c   the style checker          wrstyleu.c  its dialogs, report
 *   wrbook.c    books of chapter files (WR-31)
 *   wrtmpl.c    templates (WR-19)
 *
 *   wrxcmd.c    their commands (src/res/writex.grc)
 *
 * Included by wr_int.h. */
#ifndef WREXT_H
#define WREXT_H

/* Constants in the code segment of their overlay section on DOS. Read them BY
 * INDEX in the file that has them, never through a pointer: the segment moves
 * (see pr_int.h). */
#ifdef GUS_DOS
#define WR_CODE __based(__segname("_CODE"))
#else
#define WR_CODE
#endif

/* ================= wrbuild.c ================= */
/* Characters go to the end of a new document. Errors stick in rc; what comes
 * after one does nothing. */
typedef struct WrBld {
    TxDoc *d;
    u16 n, attr;                /* characters waiting in buf, and theirs */
    int rc;
    u8 buf[256];
} WrBld;
int wr_bld_begin(WrBld *b);
/* Without '\n'. */
void wr_bld_text(WrBld *b, const u8 *s, u16 n, u16 attr);
void wr_bld_str(WrBld *b, const char *s, u16 attr);
void wr_bld_para(WrBld *b, u16 pattr);          /* ends the paragraph */
/* Id of a style, made if it is new; TXS_P if there is no room for it. */
u16 wr_bld_style(WrBld *b, const char *name);
/* Characters from .. to-1 of another document, styles by name. */
void wr_bld_copy(WrBld *b, const TxDoc *src, u32 from, u32 to);
/* The properties of src but those that belong to its file. */
void wr_bld_props(WrBld *b, const TxDoc *src);
/* The paragraph attribute of src as it is in b: the style by its name. */
u16 wr_bld_pattr(WrBld *b, const TxDoc *src, u16 pattr);
/* Cells of a row: this parts them. */
void wr_bld_cell(WrBld *b, u16 attr);
/* 1 if characters wait or the last one is no paragraph mark. */
int wr_bld_open(const WrBld *b);
/* The document; an unfinished paragraph becomes one of style p. After an
 * error (rc: the caller's) it is freed and that returned. */
int wr_bld_end(WrBld *b, int rc, TxDoc **out);

/* ---- small things several of the files need ---- */
/* A row of a table? */
#define WR_IS_ROW(style) ((style) == TXS_TR || (style) == TXS_TH)
/* What stands behind `key=` in a list "a=b|c=d", without regard to capitals.
 * Returns 0 if it is not there. */
int wr_pair(const char *list, const char *key, char *buf, u16 size);
/* The path of a file that a document names, from the place of the document;
 * and the shortest name for a file that is found again that way. */
int wr_rel_path(char *buf, u16 size, const char *doc, const char *file);
const char *wr_rel_name(const char *doc, const char *file);
/* Length of the footnote or field (bit: TXA_*) at from, which does not go
 * beyond `to`. */
u16 wr_part(const TxStore *t, u32 from, u32 to, u16 bit);
/* tx_run() for a file of another kind: a piece ends at no part of a tag, {u+0141}.
 * *skip characters are not for it: of the mark \c{u+0141} that a document has from
 * elsewhere, only the tag. */
u16 wr_run(const TxStore *t, u32 from, u8 *buf, u16 n, u16 *attr, u16 *skip);
/* Sets a property of an open document unless it has this value; "" removes
 * it. join as for wr_apply(). */
int wr_set_prop(WrDoc *d, const char *key, const char *value, int *join);
/* 1 if the paragraph at pos has the style of this name. */
int wr_para_is(const TxDoc *tx, u32 pos, const char *style);
/* Next paragraph of that style at or behind *pos; 0: no more. */
int wr_para_next(const TxDoc *tx, const char *style, u32 *pos);
/* Reads the text of the paragraph at pos, cut to size - 1 bytes; returns its
 * full length. */
u32 wr_para_text(const TxDoc *tx, u32 pos, char *buf, u16 size);

/* ================= wrchars.c ================= */
/* A Unicode character as text of GUS: itself, one like it, or a tag such as
 * {u+0159}, which io_tags counts. buf: WR_CHAR bytes. */
#define WR_CHAR 12
void wr_latin(u32 code, char *buf);
/* The same for a character of a code page: 437, 850, WR_CP_MAC, others are
 * taken for 1252. */
#define WR_CP_MAC 10000
#ifndef GUS_DOS
void wr_cp_latin(int cp, u8 c, char *buf);

/* ================= formats (WR-32) =================
 * Not on DOS, whose program has no room for their texts (docs/spec.md: the filters
 * for RTF, TeX and troff are the CMMC-68's). */
int wr_rtf_load(TxDoc **out, IoRd *r);
int wr_rtf_save(const TxDoc *tx, IoWr *w, int crlf);
int wr_tex_save(const TxDoc *tx, IoWr *w, int crlf);
int wr_troff_save(const TxDoc *tx, IoWr *w, int crlf);
#endif

/* ================= mail merge: the data (wrmdata.c, WR-26) =================
 * Records with fields that have names: a book of Cards or another record file,
 * or a CSV file whose first line has the names. A kind of source more -- a
 * table of Base, when there is one -- is one more WrSrcKind in the list
 * there. */
#define WR_FIELDS 64
#define WR_ROWS 8000U
typedef struct WrSource WrSource;
typedef struct WrSrcKind {
    /* GE_UNSUPPORTED: the file is not of this kind. */
    int (*open)(WrSource *s, const char *path);
    /* Text of a field, its lines ended by '\n', cut to size - 1. */
    void (*get)(WrSource *s, u16 row, u16 field, char *buf, u16 size);
    /* NULL, or picks rows by a field that only this kind knows: writes them to
     * row[] and returns their number, -1 if it does not know the field. */
    i16 (*pick)(WrSource *s, const char *field, const char *text, u16 *row);
    void (*close)(WrSource *s);
} WrSrcKind;

struct WrSource {
    const WrSrcKind *kind;
    void *data;                 /* of the kind */
    char *names;                /* of the fields, each with its NUL */
    u16 at[WR_FIELDS];          /* where each begins */
    u16 nfields, used;          /* bytes of names[] */
    u16 all, rows;              /* rows there are, and wanted */
    MemH pick;                  /* u16[]: the rows that are wanted, 0: all */
    const char *text;           /* looked for: rows is not all yet */
    u16 field, next;            /* where, and in which row */
    u8 shown;                   /* only what a window of Cards shows is there */
    char path[GUS_PATH_MAX];
};
/* GE_FORMAT: a file of another kind. */
int wr_src_open(WrSource **out, const char *path);
void wr_src_close(WrSource *s);
const char *wr_src_name(const WrSource *s, u16 field);  /* NULL past the end */
int wr_src_field(const WrSource *s, const char *name);  /* -1: none */
/* row: 0 .. rows-1. */
void wr_src_get(WrSource *s, u16 row, u16 field, char *buf, u16 size);
/* Only the records that have the text in this field; "" for all. In a book of
 * Cards the field "group" picks the people of a group (CD-5). GE_NOTFOUND: no
 * such field. */
int wr_src_where(WrSource *s, const char *field, const char *text);
/* The same in idle time: pick begins, then more() works for ms milliseconds
 * (0: to the end) and returns 1 while there is more to do. text has to stay
 * where it is until then. */
int wr_src_pick(WrSource *s, const char *field, const char *text);
int wr_src_more(WrSource *s, u16 ms);

/* ================= mail merge: the texts (wrmerge.c) ================= */
/* The field code "merge NAME" stands for a field of the data. */
#define WR_MERGE "merge "
/* Appends the text for one record. A value of several lines makes several
 * paragraphs; a paragraph of nothing but fields that are all empty is left
 * out. brk: it starts a page. */
void wr_merge_add(WrBld *b, const TxDoc *form, WrSource *s, u16 row, int brk);
/* The text for one record, or for all, each on a new page. */
int wr_merge_one(TxDoc **out, const TxDoc *form, WrSource *s, u16 row);
int wr_merge_all(TxDoc **out, const TxDoc *form, WrSource *s,
                 int (*fn)(u16 permille));
/* Looks for a field of the form that the data lacks: 1 with its name in buf.
 * 0: there is none; -1: the form has no fields. */
int wr_merge_check(const TxDoc *form, const WrSource *s, char *buf, u16 size);

/* ================= printing them (wrmprint.c) ================= */
#define WR_MP_LETTERS 0
#define WR_MP_LABELS 1
#define WR_MP_ENVELOPES 2
typedef struct WrMergeOut {
    u8 kind;                    /* WR_MP_* */
    u8 across, down;            /* labels on a sheet */
    u8 envelope;                /* rec_envelope() */
} WrMergeOut;
/* A job that makes one text after the other. The form is copied; s belongs to
 * the job from here on, also after an error. path: of the form, or "". */
int wr_mjob_new(void **out, const TxDoc *form, const char *path, WrSource *s,
                const WrMergeOut *how);
int wr_mjob_begin(void *job, const PrDriver *drv, IoWr *w);
int wr_mjob_step(void *job, u16 units);
u16 wr_mjob_pages(const void *job);
void wr_mjob_free(void *job);

/* ================= the dialogs (wrmui.c) ================= */
int wr_merge_dialog(WrWin *w);
/* Puts a field at the cursor; NULL: the user chooses. */
int wr_merge_field(WrWin *w, const char *name);


/* ================= templates (wrtmpl.c, WR-19) ================= */
/* A new document, without a name, like the one in a file; NULL: the user
 * chooses a template or a file. */
int wr_template(const char *path);
/* The document becomes a template of the user's; NULL: asks for its name. */
int wr_template_save(WrWin *w, const char *name);

/* ================= books of chapter files (wrbook.c, WR-31) ================= */
#ifdef GUS_FULL
int wr_is_book(const TxDoc *tx);
/* The book as one text with the properties of the master, each chapter on a new
 * page. path: of the master. An error with a chapter puts its name into bad,
 * others "". */
int wr_book_build(TxDoc **out, const TxDoc *master, const char *path,
                  int view, char *bad, u16 size);
/* What is printed or exported of an open document: the book, or for others
 * what wr_viewed() gives. GE_CANCEL: stopped, or the user was told what is
 * wrong. */
int wr_out_copy(TxDoc **out, const WrDoc *d, int view, int spell,
                int (*fn)(u16 permille));
int wr_book_dialog(WrWin *w);
int wr_book_show(WrWin *w);     /* the whole as a new document */
#else
#define wr_is_book(tx) 0
#define wr_out_copy(out, d, view, spell, fn) wr_viewed(out, (d)->tx, view, spell, fn)
#endif

/* ================= the thesaurus (wrthes.c, WR-28) ================= */
int wr_thesaurus(WrWin *w);

/* ================= commands (wrxcmd.c) ================= */
/* The commands of writex.grc; GE_UNSUPPORTED and TUI_CS_UNKNOWN for others. */
int wr_ext_command(WrWin *w, u16 cmd, const TuiArg *arg);
u8 wr_ext_state(WrWin *w, u16 cmd);

/* ================= the style checker (wrstyle.c, WR-28) ================= */
#define WR_ST_LENGTHS 80        /* longer sentences count as these */
typedef struct WrStyle {
    u32 letters, words, sounds;     /* sounds: syllables */
    u32 big;                    /* words of more than 6 letters */
    u32 hard;                   /* of more than 2 syllables */
    u32 nouns;                  /* in -tion, -ment, -ence, -ance */
    u32 be;                     /* forms of "be" */
    u32 sentences, questions, passives, paras;
    u16 shortest, longest;      /* words of a sentence */
    u16 of_length[WR_ST_LENGTHS];
} WrStyle;
/* Measures from .. to-1. GE_CANCEL. */
int wr_style_measure(const TxDoc *tx, u32 from, u32 to, WrStyle *m,
                     int (*fn)(u16 permille));
/* What follows from the measures, in tenths, from WR_SV_SHORT on in tenths of a
 * percent. */
#define WR_SV_KINCAID 0         /* school years: the first three */
#define WR_SV_ARI 1
#define WR_SV_COLEMAN 2
#define WR_SV_FLESCH 3          /* 0 .. 100, easy */
#define WR_SV_FOG 4
#define WR_SV_LIX 5
#define WR_SV_SMOG 6
#define WR_SV_WORDLEN 7
#define WR_SV_SOUNDS 8          /* syllables of a word */
#define WR_SV_SENTLEN 9
#define WR_SV_SHORT 10          /* sentences 5 words below the average */
#define WR_SV_LONG 11           /* 10 above it */
#define WR_SV_QUESTIONS 12
#define WR_SV_PASSIVES 13
#define WR_SV_BE 14
#define WR_SV_NOUNS 15
#define WR_SV_COUNT 16
i32 wr_style_value(const WrStyle *m, int what);

/* Kinds of remarks, one bit each. */
#define WR_SR_PHRASE 1          /* wordy or misused: english.phr */
#define WR_SR_PASSIVE 2
#define WR_SR_LONG 4            /* a sentence of more words than the limit */
#define WR_SR_DOUBLE 8          /* the the */
typedef struct WrStyleLook {
    u8 kinds;
    u16 limit;
} WrStyleLook;
typedef struct WrRemark {
    u32 from, to;
    u8 kind;
    u16 words;                  /* of the long sentence */
    const char *hint;           /* of the phrase: what to say instead, "": leave
                                 * it out, "?...": advice. Until
                                 * wr_style_end() */
} WrRemark;
/* Reads the phrases: english.phr of the installation and personal.phr beside
 * the settings. Without them (GE_NOTFOUND) the other kinds work. */
int wr_style_begin(void);
void wr_style_end(void);
/* Finds the next remark at or behind *pos, and sets *pos behind it. GE_OK,
 * GE_NOTFOUND, GE_CANCEL. */
int wr_style_next(const TxDoc *tx, u32 *pos, u32 to, const WrStyleLook *k,
                  WrRemark *f, int (*fn)(u16 permille));

/* ================= its dialogs (wrstyleu.c) ================= */
int wr_style_dialog(WrWin *w);

/* ================= charts in a document (wrchart.c, WR-27) ================= */
#define WR_OBJECT "object"      /* the style: "chart key=value ..." */
#define WR_CHART_MAX 3000       /* bytes of its text */
int wr_is_chart(const TxDoc *tx, u32 pos);
/* Its title, or "Chart". */
void wr_chart_title(const TxDoc *tx, u32 pos, char *buf, u16 size);
/* A copy for files that have no objects (wrstruc.h): "[Chart: title]" for a
 * chart, "[...]" with its words for a picture, the others are left out. *out is NULL if there is nothing of it. */
int wr_plain(TxDoc **out, const TxDoc *tx);
/* For the hook `object` of the editor; and when no window is left. */
int wr_chart_line(WrWin *w, u32 pos, int line, char *buf, u16 size);
int wr_chart_ln(WrWin *w, u16 what);     /* TUI_LN_*; not on DOS */
/* The charts of a print job; NULL if the text has none. */
struct WrDraws;
#ifdef GUS_FULL
void wr_chart_end(void);
int wr_draws_new(struct WrDraws **out, const TxDoc *tx);
void wr_draws_free(struct WrDraws *k);
/* Makes p the drawing if the paragraph at `at` is a chart: 1, 0 or GE_NOMEM. */
int wr_draw_para(struct WrDraws *k, const TxDoc *tx, const PrPage *page,
                 u32 at, PrPara *p);
#else
#define wr_chart_end() ((void)0)
#endif

/* ================= where linked cells are (wrlinkc.c, WR-27) =================
 * A workbook of Calc. A query of Base, when there is one, is another file
 * behind the same functions. */
typedef struct WrCells WrCells;
/* GE_FORMAT: a file of another kind; GE_UNSUPPORTED: Calc is not there. */
int wr_cells_open(WrCells **out, const char *path);
void wr_cells_close(WrCells *c);
const char *wr_cells_sheet(const WrCells *c, u16 i);    /* NULL past the end */
/* The range that the next two are about; sheet "": the first one. */
int wr_cells_range(WrCells *c, const char *sheet, const char *range,
                   u16 *rows, u16 *cols);
void wr_cells_text(WrCells *c, u16 row, u16 col, char *buf, u16 size);
/* Appends the words with the numbers: labels, names, x, v1 to v6. `words` says
 * what kind of chart is wanted. */
#define WR_LIST_LABELS 100
#define WR_LIST_NAMES 101
int wr_cells_chart(WrCells *c, const char *words, char *buf, u16 size);

/* ================= links (wrlink.c) ================= */
#define WR_LINK_TABLE 1
#define WR_LINK_CHART 2
typedef struct WrLinkInfo {
    u16 links, changed, failed;
    char bad[OS_NAME_MAX];      /* the first that failed, */
    int rc;                     /* and why */
} WrLinkInfo;
/* Which kind of link the paragraph at pos is, and to what file; 0: none. A
 * table's is the paragraph in front of its rows. */
int wr_link_file(const TxDoc *tx, u32 pos, char *buf, u16 size);
int wr_has_links(const TxDoc *tx);
/* Reads the cells again. With d (whose text tx is) as one undo step, else
 * straight into the text. path: where the names of the files start. An error
 * is one of memory; others are in *info. */
int wr_links_update(WrDoc *d, TxDoc *tx, const char *path, WrLinkInfo *info);
/* Words of a table's definition, blanks in them quoted; and of a chart. */
int wr_word_get(const char *def, const char *key, char *buf, u16 size);
int wr_word_set(char *def, u16 size, const char *key, const char *value);
int wr_chart_word(const char *words, const char *want, char *buf, u16 size);

/* ================= their commands (wrlinku.c) ================= */
int wr_link_dialog(WrWin *w);
int wr_links_refresh(WrWin *w);
/* After opening and before printing: only what went wrong is told. */
#ifdef GUS_FULL
void wr_links_opened(WrDoc *d);
#else
#define wr_links_opened(d) ((void)0)
#endif

#endif
