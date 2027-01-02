/* wrrtf.c -- reading RTF 1.x (WR-32). What Write has no form for is skipped,
 * its text kept where there is any: a file of any program or a damaged one
 * gives a document or an error, never harm. docs/formats/rtf.md says what is
 * read as what. */
#include "wr_int.h"
#include <string.h>

/* On the CMMC-68 only: the program for DOS has no room for these texts. */
#ifndef GUS_DOS

/* ================= words ================= */

/* Control words that mean something here. */
#define WORDS(X) \
    X(ANSI, "ansi") X(MAC, "mac") X(PC, "pc") X(PCA, "pca") \
    X(ANSICPG, "ansicpg") X(U, "u") X(UC, "uc") X(BIN, "bin") \
    X(FONTTBL, "fonttbl") X(STYLESHEET, "stylesheet") X(INFO, "info") \
    X(TITLE, "title") X(AUTHOR, "author") X(HEADER, "header") \
    X(HEADERR, "headerr") X(FOOTER, "footer") X(FOOTERR, "footerr") \
    X(FOOTNOTE, "footnote") X(LISTTEXT, "listtext") X(PNTEXT, "pntext") \
    X(FLDINST, "fldinst") X(FLDRSLT, "fldrslt") X(PN, "pn") \
    X(COLORTBL, "colortbl") X(PICT, "pict") X(OBJECT, "object") \
    X(HEADERL, "headerl") X(HEADERF, "headerf") X(FOOTERL, "footerl") \
    X(FOOTERF, "footerf") X(FTNSEP, "ftnsep") X(FTNSEPC, "ftnsepc") \
    X(FTNCN, "ftncn") X(XE, "xe") X(TC, "tc") X(PNTXTA, "pntxta") \
    X(PNTXTB, "pntxtb") X(FILETBL, "filetbl") X(SHPRSLT, "shprslt") \
    X(CS, "cs") X(TS, "ts") X(DS, "ds") \
    X(S, "s") X(F, "f") X(FMODERN, "fmodern") X(FPRQ, "fprq") \
    X(PLAIN, "plain") X(B, "b") X(I, "i") X(STRIKE, "strike") \
    X(SUPER, "super") X(SUB, "sub") X(NOSUPERSUB, "nosupersub") \
    X(V, "v") X(DELETED, "deleted") X(UL, "ul") X(ULNONE, "ulnone") \
    X(ULW, "ulw") X(ULD, "uld") X(ULDB, "uldb") X(ULDASH, "uldash") \
    X(ULTH, "ulth") X(ULWAVE, "ulwave") \
    X(PARD, "pard") X(PAR, "par") X(LINE, "line") X(TAB, "tab") \
    X(QL, "ql") X(QC, "qc") X(QR, "qr") X(QJ, "qj") X(KEEPN, "keepn") \
    X(PAGEBB, "pagebb") X(PAGE, "page") X(SECT, "sect") \
    X(SBKNONE, "sbknone") X(SECTD, "sectd") \
    X(LS, "ls") X(ILVL, "ilvl") X(PNLVL, "pnlvl") \
    X(PNLVLBLT, "pnlvlblt") X(PNLVLBODY, "pnlvlbody") \
    X(INTBL, "intbl") X(TROWD, "trowd") X(TRHDR, "trhdr") \
    X(CELL, "cell") X(ROW, "row") X(NESTCELL, "nestcell") \
    X(NESTROW, "nestrow") \
    X(EMDASH, "emdash") X(ENDASH, "endash") X(BULLET, "bullet") \
    X(LQUOTE, "lquote") X(RQUOTE, "rquote") X(LDBLQUOTE, "ldblquote") \
    X(RDBLQUOTE, "rdblquote") X(EMSPACE, "emspace") X(ENSPACE, "enspace") \
    X(CHPGN, "chpgn") X(CHDATE, "chdate") \
    X(PAPERW, "paperw") X(PAPERH, "paperh") X(MARGL, "margl") \
    X(MARGR, "margr") X(MARGT, "margt") X(MARGB, "margb") \
    X(LANDSCAPE, "landscape") X(PGNSTART, "pgnstart") \
    X(HEADERY, "headery") X(FOOTERY, "footery")
#define AS_ID(id, name) W_##id,
#define AS_NAME(id, name) name,
enum { WORDS(AS_ID) W_COUNT };
#define WORD_MAX 12
static const char words[W_COUNT][WORD_MAX] = { WORDS(AS_NAME) };

/* Number of a word, W_COUNT if it is unknown. */
static int find_word(const char *s)
{
    int i;
    u16 k;

    for (i = 0; i < W_COUNT; i++) {
        for (k = 0; k < WORD_MAX && words[i][k] == s[k] && s[k]; k++)
            ;
        if (k < WORD_MAX && words[i][k] == 0 && s[k] == 0)
            break;
    }
    return i;
}

/* ================= state ================= */

/* Where text goes. */
#define D_BODY 0
#define D_NOTE 1
#define D_SKIP 2                /* nowhere, and words mean nothing */
#define D_INFO 3                /* nowhere */
#define D_FONTS 4
#define D_STYLES 5              /* from here on into acc */
#define D_TITLE 6
#define D_AUTHOR 7
#define D_HEADER 8
#define D_FOOTER 9
#define D_LISTTEXT 10
#define D_FLDINST 11            /* into inst */
#define D_PN 12

#define DEPTH 64                /* groups; what is in deeper ones is skipped */
#define ACC 160
#define INST 100

#define AL_LEFT 1
#define AL_CENTER 2
#define AL_RIGHT 3
#define AL_FULL 4

typedef struct Group {          /* what a '}' brings back */
    u8 dest, uc;
    u8 hidden;                  /* V, DELETED */
    u8 align;                   /* AL_*, 0: not said */
    u8 keep, pagebb, intbl, ilvl;
    u16 style;                  /* number in the file */
    u16 ls;                     /* list it belongs to */
    u16 font;
    u16 attr;                   /* TXA_* */
} Group;

typedef struct Style {
    u16 no;
    u16 attr;                   /* what its text has anyway */
    u8 align, keep, pagebb;     /* and its paragraphs */
    char name[TXS_NAME_MAX];
} Style;

typedef struct Rtf {
    IoRd *r;
    WrBld b;
    Group g;
    u16 depth, over;            /* groups open; those too deep */
    u16 skip;                   /* characters that stand for a \u */
    u16 half;                   /* the \u before was half of a character */
    u8 star;                    /* "\*" was just read */
    u8 brk;                     /* the next paragraph starts a page */
    u8 list;                    /* TXS_LI or TXS_OL: this paragraph's */
    u8 sbknone;
    u8 trhdr;
    u8 noresult;                /* the field has been put already */
    u8 done;                    /* acc has its first line */
    u16 cells, tabs;            /* of this row: ended, and parted by tabs */
    int cp;
    u16 nstyles;
    PrPage page;
    u8 mono[32];                /* fonts with one width, a bit each */
    char acc[ACC], inst[INST];
    char head[2][ACC];
    Group stack[DEPTH];
    Style st[TXS_MAX];
} Rtf;

static const Style *style_of(const Rtf *z)
{
    u16 i;

    for (i = 0; i < z->nstyles; i++)
        if (z->st[i].no == z->g.style)
            return &z->st[i];
    return NULL;
}

/* ================= text ================= */

static void add(char *buf, u16 size, const char *s)
{
    if (strlen(buf) + strlen(s) < size)
        gus_strlcat(buf, s, size);
}

/* Text into the document. */
static void put_body(Rtf *z, const char *s, u16 attr)
{
    const Style *st = style_of(z);

    if (*s == 0)
        return;
    if (st != NULL)
        attr &= (u16)~st->attr;
    if (z->g.intbl && z->trhdr)
        attr &= (u16)~TXA_BOLD;
    while (z->tabs < z->cells) {
        wr_bld_cell(&z->b, 0);
        z->tabs++;
    }
    wr_bld_str(&z->b, s, attr);
}

/* A piece of text, to wherever it goes now. */
static void put(Rtf *z, const char *s)
{
    const Group *g = &z->g;

    if (g->dest == D_FLDINST) {
        add(z->inst, sizeof z->inst, s);
        return;
    }
    if (g->hidden)
        return;
    if (g->dest == D_NOTE) {
        /* The blank behind the mark of the note is not its text. */
        if (z->done && (*s == ' ' || *s == '\t'))
            return;
        put_body(z, *s == '\t' ? " " : s,
                 (u16)(g->attr | TXA_NOTE | (z->done ? TXA_NOTE_1 : 0)));
        z->done = 0;
    } else if (g->dest == D_BODY) {
        put_body(z, *s == '\t' && g->intbl ? " " : s, g->attr);
    } else if (g->dest >= D_STYLES && !z->done) {
        add(z->acc, sizeof z->acc, s);
    }
}

/* A field, by the code Write has for it. */
static void put_field(Rtf *z, const char *code)
{
    const u8 dest = z->g.dest;
    char sign[3];

    if (dest == D_HEADER || dest == D_FOOTER) {
        sign[0] = '&';
        sign[1] = strcmp(code, "pages") == 0 ? 'P' : code[0];
        sign[2] = 0;
        if (code[0] != 'm')
            put(z, sign);
    } else if ((dest == D_BODY || dest == D_NOTE) && !z->g.hidden) {
        put_body(z, code, (u16)(z->g.attr | TXA_FIELD | TXA_FIELD_1 |
                                (dest == D_NOTE ? TXA_NOTE : 0) |
                                (dest == D_NOTE && z->done ? TXA_NOTE_1
                                                           : 0)));
        if (dest == D_NOTE)
            z->done = 0;
    }
}

/* ================= paragraphs ================= */

static u16 para_align(const Rtf *z, const Style *st)
{
    const u8 al = z->g.align, own = st != NULL ? st->align : 0;

    if (al == own || al == 0 || al == AL_FULL || (al == AL_LEFT && own == 0))
        return 0;
    return al == AL_CENTER ? TXP_ALIGN_CENTER
           : al == AL_RIGHT ? TXP_ALIGN_RIGHT : TXP_ALIGN_LEFT;
}

/* The style of a paragraph; a list makes an item of one that has none. */
static u16 para_style(Rtf *z, const Style *st)
{
    u16 id = st != NULL ? wr_bld_style(&z->b, st->name) : TXS_P;

    if (id == TXS_P && (z->list || z->g.ls))
        id = (u16)((z->list ? z->list : TXS_LI) + GUS_MIN(z->g.ilvl, 2));
    return id;
}

static void end_para(Rtf *z)
{
    const Style *st = style_of(z);
    u16 a = (u16)(para_style(z, st) | para_align(z, st));

    if (z->g.keep && (st == NULL || !st->keep))
        a |= TXP_KEEP;
    if ((z->g.pagebb && (st == NULL || !st->pagebb)) || z->brk)
        a |= TXP_BREAK;
    z->brk = z->list = 0;
    z->cells = z->tabs = 0;
    wr_bld_para(&z->b, a);
}

static void end_row(Rtf *z)
{
    if (z->cells == 0)
        return;
    while (z->tabs + 1 < z->cells) {
        wr_bld_cell(&z->b, 0);
        z->tabs++;
    }
    wr_bld_para(&z->b, (u16)((z->trhdr ? TXS_TH : TXS_TR) |
                             (z->brk ? TXP_BREAK : 0)));
    z->brk = z->list = 0;
    z->cells = z->tabs = 0;
}

/* What ends a line, by where it stands. */
static void line_end(Rtf *z)
{
    switch (z->g.dest) {
    case D_BODY:
        if (z->g.intbl)
            put(z, " ");
        else
            end_para(z);
        break;
    case D_NOTE:
        put(z, " ");
        break;
    case D_HEADER:
    case D_FOOTER:
        if (z->acc[0])
            z->done = 1;
        break;
    }
}

/* ================= what a group collected ================= */

/* A style's name as Write has it: that of a built-in one, or letters, digits
 * and hyphens. */
static void style_name(char *to, const char *s)
{
    static const char *const known[][2] = {
        { "normal", "p" }, { "body-text", "p" }, { "text-body", "p" },
        { "default", "p" }, { "footnote-text", "p" }, { "footnote", "p" },
        { "standard", "p" }, { "list-paragraph", "p" },
        { "default-style", "p" },
        { "heading-1", "h1" }, { "heading-2", "h2" }, { "heading-3", "h3" },
        { "heading-4", "h4" }, { "heading-5", "h4" }, { "heading-6", "h4" },
        { "list-bullet", "li" }, { "list-bullet-2", "li2" },
        { "list-bullet-3", "li3" }, { "list-number", "ol" },
        { "list-number-2", "ol2" }, { "list-number-3", "ol3" },
        { "quotations", "quote" }, { "block-text", "quote" },
        { "preformatted-t", "code" }, { "preformatted-te", "code" },
        { "html-preformatt", "code" }, { "plain-text", "code" }
    };
    u16 n = 0, i;
    char c;

    for (; *s && *s != ',' && n < TXS_NAME_MAX - 1; s++) {
        c = (char)gus_tolower((u8)*s);
        if (gus_isalnum((u8)c) || c == '_')
            to[n++] = c;
        else if (n > 0 && to[n - 1] != '-')
            to[n++] = '-';
    }
    while (n > 0 && to[n - 1] == '-')
        n--;
    to[n] = 0;
    for (i = 0; i < GUS_COUNT(known); i++)
        if (strcmp(to, known[i][0]) == 0)
            strcpy(to, known[i][1]);
    if (n == 0)
        strcpy(to, "p");
}

/* The name of a style is complete. */
static void add_style(Rtf *z)
{
    const Group *g = &z->g;
    const char *s = z->acc;
    Style *st;

    while (*s == ' ')
        s++;
    if (z->nstyles < TXS_MAX && *s) {
        st = &z->st[z->nstyles++];
        st->no = g->style;
        st->attr = g->attr;
        st->align = g->align;
        st->keep = g->keep;
        st->pagebb = g->pagebb;
        style_name(st->name, s);
    }
    z->acc[0] = 0;
}

/* A header or footer: its tabs part left, centre and right. */
static void add_head(Rtf *z, char *to)
{
    const char *s = z->acc;
    const u8 al = z->g.align;
    const int parts = strchr(s, '\t') != NULL;
    u16 n = 0, bars = 0;

    while (*s == ' ')
        s++;
    if (!parts && *s && (al == AL_CENTER || al == AL_RIGHT))
        while (bars < (al == AL_CENTER ? 1 : 2)) {
            to[n++] = '|';
            bars++;
        }
    for (; *s && n < ACC - 3; s++)
        if (*s == '\t' && bars < 2) {
            to[n++] = '|';
            bars++;
        } else {
            to[n++] = (char)(*s == '\t' ? ' ' : *s == '|' ? '/' : *s);
        }
    while (bars++ < 2)
        to[n++] = '|';
    to[n] = 0;
}

/* "1." or "a)" numbers, anything else is a bullet. */
static u8 list_kind(const char *s)
{
    while (*s == ' ' || *s == '(')
        s++;
    if (gus_isdigit((u8)*s))
        return TXS_OL;
    if (!gus_isalpha((u8)*s))
        return TXS_LI;
    while (gus_isalpha((u8)*s))
        s++;
    return *s == '.' || *s == ')' ? TXS_OL : TXS_LI;
}

/* Reads a word of a field's instruction, in quotes or not. */
static const char *inst_word(const char *s, char *to, u16 size)
{
    u16 n = 0;
    int quoted;

    while (*s == ' ')
        s++;
    quoted = *s == '"';
    if (quoted)
        s++;
    for (; *s && *s != (quoted ? '"' : ' '); s++)
        if (n < size - 1 && *s != '{' && *s != '}')
            to[n++] = *s;
    to[n] = 0;
    return *s ? s + 1 : s;
}

/* The instruction of a field: one that Write has takes the place of what the
 * file says it showed. */
static void end_inst(Rtf *z)
{
    static const char *const own[][2] = {
        { "PAGE", "page" }, { "NUMPAGES", "pages" }, { "DATE", "date" },
        { "TIME", "date" }, { "TITLE", "title" }
    };
    char word[24], code[60];
    const char *s = inst_word(z->inst, word, sizeof word);
    u16 i;

    z->inst[0] = 0;
    if (gus_stricmp(word, "MERGEFIELD") == 0) {
        strcpy(code, "merge ");
        (void)inst_word(s, code + 6, sizeof code - 6);
        if (code[6]) {
            put_field(z, code);
            z->noresult = 1;
        }
        return;
    }
    for (i = 0; i < GUS_COUNT(own); i++)
        if (gus_stricmp(word, own[i][0]) == 0) {
            put_field(z, own[i][1]);
            z->noresult = 1;
        }
}

/* A group that had a destination of its own ends. g is that of the group, and
 * z->g already what holds behind it. */
static void end_dest(Rtf *z, const Group *g)
{
    const Group outer = z->g;

    switch (g->dest) {
    case D_NOTE:
        z->done = 0;
        return;
    case D_FLDINST:
        end_inst(z);
        return;
    case D_LISTTEXT:
        z->list = list_kind(z->acc);
        break;
    case D_TITLE:
        z->b.rc = z->b.rc != GE_OK || !z->acc[0] ? z->b.rc
                  : tx_prop_set(z->b.d, "title", z->acc);
        break;
    case D_AUTHOR:
        z->b.rc = z->b.rc != GE_OK || !z->acc[0] ? z->b.rc
                  : tx_prop_set(z->b.d, "author", z->acc);
        break;
    case D_HEADER:
    case D_FOOTER:
        z->g = *g;
        add_head(z, z->head[g->dest - D_HEADER]);
        z->g = outer;
        break;
    default:
        return;
    }
    z->acc[0] = 0;
    z->done = 0;
}

/* The group's text goes elsewhere from here on. */
static void begin_dest(Rtf *z, u8 dest)
{
    const u8 now = z->g.dest;

    /* No destination in one that collects text. */
    if (now >= D_STYLES && dest != D_FLDINST && dest != D_SKIP)
        dest = D_SKIP;
    if (now == D_NOTE && dest != D_FLDINST && dest != D_SKIP)
        dest = D_SKIP;
    z->g.dest = dest;
    if (dest == D_FLDINST) {
        z->inst[0] = 0;
        z->noresult = 0;
    } else if (dest == D_NOTE) {
        z->done = 1;            /* nothing of it yet */
        z->g.attr = 0;
        z->g.align = 0;
        z->g.style = 0xFFFFU;
    } else if (dest >= D_STYLES) {
        z->acc[0] = 0;
        z->done = 0;
        if (dest != D_LISTTEXT) {
            z->g.align = 0;
            z->g.attr = 0;
        }
    }
}

/* ================= groups ================= */

static void open_group(Rtf *z)
{
    z->skip = 0;
    if (z->depth == DEPTH) {
        z->over++;
        return;
    }
    z->stack[z->depth++] = z->g;
}

static void close_group(Rtf *z)
{
    Group g = z->g;

    z->skip = 0;
    z->star = 0;
    if (z->over > 0) {
        z->over--;
        return;
    }
    if (z->depth == 0)
        return;
    if (g.dest == D_STYLES && z->acc[0])
        add_style(z);
    z->g = z->stack[--z->depth];
    if (g.dest != z->g.dest)
        end_dest(z, &g);
}

/* ================= control words ================= */

/* Destinations. Returns 0 if w is none. */
static int dest_word(Rtf *z, int w)
{
    static const u8 dest[] = {  /* W_FONTTBL to W_PN */
        D_FONTS, D_STYLES, D_INFO, D_TITLE, D_AUTHOR, D_HEADER, D_HEADER,
        D_FOOTER, D_FOOTER, D_NOTE, D_LISTTEXT, D_LISTTEXT, D_FLDINST
    };

    if (w >= W_FONTTBL && w <= W_FLDINST) {
        if ((w == W_TITLE || w == W_AUTHOR) && z->g.dest != D_INFO)
            return 1;
        begin_dest(z, dest[w - W_FONTTBL]);
    } else if (w == W_FLDRSLT) {
        if (z->noresult)
            z->g.dest = D_SKIP;
        z->noresult = 0;
    } else if (w == W_PN) {
        if (z->g.dest == D_BODY)
            z->g.dest = D_PN;
    } else if (w >= W_COLORTBL && w <= W_SHPRSLT) {
        z->g.dest = D_SKIP;
    } else if (w >= W_CS && w <= W_DS) {
        if (z->g.dest == D_STYLES)
            z->g.dest = D_SKIP;
    } else {
        return 0;
    }
    return 1;
}

static void set_attr(Rtf *z, u16 bit, int on)
{
    z->g.attr = (u16)(on ? z->g.attr | bit : z->g.attr & ~bit);
}

/* Formats of characters. n is 1 if the word had no number. */
static int char_word(Rtf *z, int w, i32 n)
{
    Group *g = &z->g;
    const int on = n != 0;

    switch (w) {
    case W_PLAIN:
        g->attr = 0;
        g->hidden = 0;
        break;
    case W_B:
        set_attr(z, TXA_BOLD, on);
        break;
    case W_I:
        set_attr(z, TXA_ITALIC, on);
        break;
    case W_STRIKE:
        set_attr(z, TXA_STRIKE, on);
        break;
    case W_SUPER:
        set_attr(z, TXA_SUB, 0);
        set_attr(z, TXA_SUPER, on);
        break;
    case W_SUB:
        set_attr(z, TXA_SUPER, 0);
        set_attr(z, TXA_SUB, on);
        break;
    case W_NOSUPERSUB:
        set_attr(z, TXA_SUPER | TXA_SUB, 0);
        break;
    case W_V:
    case W_DELETED:
        g->hidden = (u8)on;
        break;
    case W_ULNONE:
        set_attr(z, TXA_UNDER, 0);
        break;
    case W_UL:
    case W_ULW:
    case W_ULD:
    case W_ULDB:
    case W_ULDASH:
    case W_ULTH:
    case W_ULWAVE:
        set_attr(z, TXA_UNDER, on);
        break;
    case W_F:
        g->font = (u16)(n & 255);
        if (g->dest != D_FONTS)
            set_attr(z, TXA_MONO,
                     z->mono[g->font >> 3] >> (g->font & 7) & 1);
        break;
    case W_FMODERN:
    case W_FPRQ:
        if (g->dest == D_FONTS && n == 1)
            z->mono[g->font >> 3] |= (u8)(1 << (g->font & 7));
        break;
    default:
        return 0;
    }
    return 1;
}

/* Formats of paragraphs. */
static int para_word(Rtf *z, int w, i32 n)
{
    Group *g = &z->g;

    switch (w) {
    case W_PARD:
        g->align = g->keep = g->pagebb = g->intbl = g->ilvl = 0;
        g->ls = 0;
        if (g->dest != D_NOTE)
            g->style = 0;
        break;
    case W_S:
        if (g->dest != D_NOTE)
            g->style = (u16)n;
        break;
    case W_QL:
    case W_QC:
    case W_QR:
    case W_QJ:
        g->align = (u8)(w - W_QL + AL_LEFT);
        break;
    case W_KEEPN:
        g->keep = (u8)(n != 0);
        break;
    case W_PAGEBB:
        g->pagebb = (u8)(n != 0);
        break;
    case W_LS:
        g->ls = (u16)n;
        break;
    case W_ILVL:
        g->ilvl = (u8)(n < 0 ? 0 : n > 8 ? 8 : n);
        break;
    case W_PNLVL:
        /* The body of a list paragraph counts from 1. */
        z->stack[z->depth > 0 ? z->depth - 1 : 0].ilvl =
            (u8)(n < 1 ? 0 : n > 8 ? 8 : n - 1);
        break;
    case W_PNLVLBLT:
        z->list = TXS_LI;
        break;
    case W_PNLVLBODY:
        z->list = TXS_OL;
        break;
    case W_INTBL:
        g->intbl = (u8)(n != 0);
        break;
    default:
        return 0;
    }
    return 1;
}

/* Words that are in the text itself. */
static int text_word(Rtf *z, int w)
{
    static const u16 code[] = {     /* W_EMDASH to W_ENSPACE */
        0x2014, 0x2013, 0x2022, 0x2018, 0x2019, 0x201C, 0x201D, ' ', ' '
    };
    const int body = z->g.dest == D_BODY;
    char buf[WR_CHAR];

    switch (w) {
    case W_PAR:
    case W_LINE:
        line_end(z);
        break;
    case W_TAB:
        put(z, "\t");
        break;
    case W_PAGE:
    case W_SECT:
        if (!body)
            break;
        if (wr_bld_open(&z->b) && z->cells == 0)
            end_para(z);
        z->brk = (u8)(w == W_PAGE || !z->sbknone);
        break;
    case W_SECTD:
        z->sbknone = 0;
        break;
    case W_SBKNONE:
        z->sbknone = 1;
        z->brk = 0;
        break;
    case W_TROWD:
        if (body) {
            if (z->cells == 0 && wr_bld_open(&z->b) && !z->g.intbl)
                end_para(z);
            z->trhdr = 0;
        }
        break;
    case W_TRHDR:
        z->trhdr = 1;
        break;
    case W_CELL:
        if (body && z->cells < 200)
            z->cells++;
        break;
    case W_ROW:
        if (body)
            end_row(z);
        break;
    case W_NESTCELL:
    case W_NESTROW:
        put(z, " ");
        break;
    case W_CHPGN:
        put_field(z, "page");
        break;
    case W_CHDATE:
        put_field(z, "date");
        break;
    default:
        if (w < W_EMDASH || w > W_ENSPACE)
            return 0;
        wr_latin(code[w - W_EMDASH], buf);
        put(z, buf);
    }
    return 1;
}

/* Twips as thousandths of a point: those of a tenth of a millimetre exactly. */
static PrLen from_twips(i32 n)
{
    PrLen v, mm;

    if (n < 0 || n > 288000L)
        return 0;
    v = n * 50;
    mm = (v * 10 + 1417) / 2835 * 2835 / 10;
    return v % 9000 != 0 && mm - v <= 50 && v - mm <= 50 ? mm : v;
}

static int page_word(Rtf *z, int w, i32 n)
{
    PrPage *p = &z->page;
    const PrLen v = from_twips(n);

    switch (w) {
    case W_PAPERW:
        p->width = v;
        break;
    case W_PAPERH:
        p->height = v;
        break;
    case W_MARGL:
        p->left = v;
        break;
    case W_MARGR:
        p->right = v;
        break;
    case W_MARGT:
        p->top = v;
        break;
    case W_MARGB:
        p->bottom = v;
        break;
    case W_HEADERY:
        p->header_y = v;
        break;
    case W_FOOTERY:
        p->footer_y = v;
        break;
    case W_LANDSCAPE:
        p->landscape = 1;
        break;
    case W_PGNSTART:
        if (n >= 0 && n <= 32767)
            p->first_page = (i16)n;
        break;
    default:
        return 0;
    }
    return 1;
}

static void unicode(Rtf *z, i32 n)
{
    char buf[WR_CHAR];
    u32 code = n < 0 ? (u32)(n + 65536L) : (u32)n;

    z->skip = z->g.uc;
    if ((code & 0xFC00UL) == 0xD800UL) {
        z->half = (u16)code;    /* the first half of a rare character */
        return;
    }
    if ((code & 0xFC00UL) == 0xDC00UL && z->half != 0)
        code = 0x10000UL + ((u32)(z->half & 0x3FF) << 10) + (code & 0x3FF);
    z->half = 0;
    wr_latin(code, buf);
    put(z, buf);
}

/* n: its number, `has` if there was one. */
static void do_word(Rtf *z, const char *name, i32 n, int has)
{
    const int w = find_word(name), star = z->star;

    z->star = 0;
    if (w == W_BIN) {           /* whatever it is in */
        while (has && n-- > 0 && io_getc(z->r) >= 0)
            ;
        return;
    }
    if (z->over > 0 || z->g.dest == D_SKIP)
        return;
    if (star && (w < W_FONTTBL || w > W_PN)) {
        z->g.dest = D_SKIP;
        return;
    }
    if (z->skip > 0) {
        z->skip--;
        return;
    }
    if (dest_word(z, w))
        return;
    if (!has)
        n = w == W_S || w == W_F || w == W_LS || w == W_ILVL ? 0 : 1;
    switch (w) {
    case W_ANSI:
        z->cp = 1252;
        return;
    case W_MAC:
        z->cp = WR_CP_MAC;
        return;
    case W_PC:
        z->cp = 437;
        return;
    case W_PCA:
        z->cp = 850;
        return;
    case W_ANSICPG:
        z->cp = n > 0 && n < 32767 ? (int)n : 1252;
        return;
    case W_U:
        unicode(z, n);
        return;
    case W_UC:
        z->g.uc = (u8)(n < 0 ? 0 : n > 20 ? 20 : n);
        return;
    }
    if (!char_word(z, w, n) && !para_word(z, w, n) && !text_word(z, w))
        (void)page_word(z, w, n);
}

/* ================= the reader ================= */

static void do_char(Rtf *z, u8 c)
{
    char buf[WR_CHAR];

    z->star = 0;
    if (z->over > 0 || z->g.dest == D_SKIP)
        return;
    if (z->skip > 0) {
        z->skip--;
        return;
    }
    if (c == ';' && z->g.dest == D_STYLES) {
        add_style(z);
        return;
    }
    if (c == '\t') {
        put(z, "\t");
        return;
    }
    wr_cp_latin(z->cp, c, buf);
    if (c == '&' && (z->g.dest == D_HEADER || z->g.dest == D_FOOTER))
        strcpy(buf, "&&");
    if (z->g.dest == D_NOTE && buf[0] == '\n')
        return;
    put(z, buf);
}

static int hex(int c)
{
    return gus_isdigit(c) ? c - '0' : gus_isxdigit(c)
           ? gus_tolower(c) - 'a' + 10 : -1;
}

static void do_hex(Rtf *z)
{
    int a = hex(io_peek(z->r)), b;

    if (a < 0)
        return;
    (void)io_getc(z->r);
    b = hex(io_peek(z->r));
    if (b < 0)
        return;
    (void)io_getc(z->r);
    if (a * 16 + b >= 32)
        do_char(z, (u8)(a * 16 + b));
}

/* Reads a control word whose first letter is c. */
static void read_word(Rtf *z, int c)
{
    char name[34];
    u16 n = 0;
    i32 v = 0;
    int has = 0, minus = 0;

    do {
        if (n < sizeof name - 1)
            name[n++] = (char)c;
        (void)io_getc(z->r);
        c = io_peek(z->r);
    } while (c >= 0 && gus_isalpha(c));
    name[n] = 0;
    if (c == '-') {
        minus = 1;
        (void)io_getc(z->r);
        c = io_peek(z->r);
    }
    while (c >= 0 && gus_isdigit(c)) {
        has = 1;
        if (v < 100000000L)
            v = v * 10 + (c - '0');
        (void)io_getc(z->r);
        c = io_peek(z->r);
    }
    if (c == ' ')
        (void)io_getc(z->r);
    do_word(z, name, minus ? -v : v, has);
}

/* What follows a backslash. */
static void control(Rtf *z)
{
    const int c = io_peek(z->r);

    if (c < 0)
        return;
    if (gus_isalpha(c)) {
        read_word(z, c);
        return;
    }
    (void)io_getc(z->r);
    switch (c) {
    case '\'':
        do_hex(z);
        break;
    case '*':
        z->star = 1;
        break;
    case '~':
        do_char(z, ' ');
        break;
    case '_':
        do_char(z, '-');
        break;
    case '-':
    case '|':
    case ':':
        break;
    case '\n':
    case '\r':
        do_word(z, "par", 0, 0);
        break;
    default:
        do_char(z, (u8)c);
    }
}

/* ================= the document ================= */

/* The paper: one of those with a name if it is nearly that. */
static void take_paper(PrPage *p)
{
    static const char *const names[] = { "a4", "letter", "legal", "a5" };
    PrPage q;
    PrLen dw, dh;
    u16 i;

    if (p->width > p->height)
        p->landscape = 1;
    for (i = 0; i < GUS_COUNT(names); i++) {
        (void)pr_page_default(&q, names[i]);
        dw = (p->landscape ? p->height : p->width) - q.width;
        dh = (p->landscape ? p->width : p->height) - q.height;
        if (dw > -1000 && dw < 1000 && dh > -1000 && dh < 1000) {
            p->width = p->landscape ? q.height : q.width;
            p->height = p->landscape ? q.width : q.height;
            return;
        }
    }
    if (p->width < PR_PT(72) || p->height < PR_PT(72)) {
        (void)pr_page_default(&q, NULL);
        p->width = q.width;
        p->height = q.height;
        p->landscape = 0;
    }
}

static int set_props(Rtf *z)
{
    static const char *const key[2] = { "header", "footer" };
    static const char *const dflt[2] = { "||", "|&p|" };
    TxDoc *d = z->b.d;
    char spec[160];
    int i, rc;

    take_paper(&z->page);
    pr_page_format(&z->page, spec, sizeof spec);
    rc = tx_prop_set(d, "page", spec);
    for (i = 0; i < 2 && rc == GE_OK; i++) {
        if (z->head[i][0] == 0)
            strcpy(z->head[i], "||");
        if (strcmp(z->head[i], dflt[i]) != 0)
            rc = tx_prop_set(d, key[i], z->head[i]);
    }
    return rc;
}

static int read_all(Rtf *z)
{
    static const char start[] = "{\\rtf";
    int c;
    u16 i;

    for (i = 0; start[i]; i++)
        if (io_getc(z->r) != start[i])
            return GE_FORMAT;
    while (gus_isdigit(io_peek(z->r)))
        (void)io_getc(z->r);    /* the version */
    if (io_peek(z->r) == ' ')
        (void)io_getc(z->r);
    z->depth = 1;
    z->stack[0] = z->g;
    while ((c = io_getc(z->r)) >= 0 && z->b.rc == GE_OK && z->depth > 0) {
        if (c == '{')
            open_group(z);
        else if (c == '}')
            close_group(z);
        else if (c == '\\')
            control(z);
        else if (c != '\n' && c != '\r' && c != 0)
            do_char(z, (u8)c);
    }
    if (z->b.rc != GE_OK)
        return z->b.rc;
    end_row(z);
    if (wr_bld_open(&z->b))
        end_para(z);
    if (io_rd_err(z->r) != GE_OK)
        return io_rd_err(z->r);
    return z->b.rc != GE_OK ? z->b.rc : set_props(z);
}

int wr_rtf_load(TxDoc **out, IoRd *r)
{
    Rtf *z = (Rtf *)mem_pcalloc(sizeof *z);
    int rc;

    *out = NULL;
    if (z == NULL)
        return GE_NOMEM;
    z->r = r;
    z->cp = 1252;
    z->g.uc = 1;
    /* What a file has that says nothing: letter paper and its margins. */
    (void)pr_page_default(&z->page, "letter");
    z->page.left = z->page.right = from_twips(1800);
    z->page.top = z->page.bottom = from_twips(1440);
    z->page.header_y = z->page.footer_y = from_twips(720);
    rc = wr_bld_begin(&z->b);
    if (rc == GE_OK)
        rc = wr_bld_end(&z->b, read_all(z), out);
    mem_pfree(z);
    return rc;
}

#endif
