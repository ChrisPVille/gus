/* shconv.c -- import and export as text (SH-5, SH-13).
 *
 * A Write document or a Markdown file is an outline: its headings are the
 * slides, what is below them the bullets. If it has one heading 1, which then
 * is the title of the whole, the slides are the headings 2. */
#include "sh_int.h"
#include "app_int.h"
#include <string.h>

#define FILE_BUF 4096U
#define RUN 256U
#define SPOKEN 100              /* a longer paragraph is for the speaker */

/* Text being appended to a new document. */
typedef struct Out {
    TxDoc *tx;
    u32 at;                     /* before its final mark */
    u8 begun;                   /* it has a paragraph */
    int rc;
} Out;

static int style(const Out *o, const char *name)
{
    const int id = tx_style_id(o->tx, name, 1);

    return id < 0 ? TXS_P : id;
}

static void begin(Out *o)
{
    o->rc = tx_doc_new(&o->tx);
    o->at = 0;
    o->begun = 0;
}

static void put_bytes(Out *o, const u8 *s, u16 n, u16 attr)
{
    if (o->rc == GE_OK)
        o->rc = tx_insert(o->tx->text, o->at, s, n, attr);
    if (o->rc == GE_OK)
        o->at += n;
}

/* Appends the paragraph from .. end of another text with this attribute;
 * before: text to go in front of it. */
static void put_para(Out *o, const TxDoc *from, const ShPara *p, u16 pattr,
                     const char *before)
{
    static u8 buf[RUN];
    u32 pos = p->from;
    u16 n, attr;

    if (o->begun && o->rc == GE_OK) {
        /* The mark of the paragraph before; the final one goes on. */
        o->rc = tx_insert(o->tx->text, o->at, (const u8 *)"\n", 1,
                          tx_attr(o->tx->text, o->at));
        o->at++;
    }
    o->begun = 1;
    if (before != NULL)
        put_bytes(o, (const u8 *)before, (u16)strlen(before), 0);
    while (pos < p->end && o->rc == GE_OK) {
        n = tx_run(from->text, pos, buf,
                   (u16)GUS_MIN(p->end - pos, (u32)RUN), &attr);
        if (n == 0)
            break;
        put_bytes(o, buf, n, attr);
        pos += n;
    }
    if (o->rc == GE_OK)
        o->rc = tx_set_pattr(o->tx->text, o->at, 1, 0xFFFF, pattr);
}

static int finish(Out *o, TxDoc **out)
{
    if (o->rc != GE_OK && o->tx != NULL) {
        tx_doc_free(o->tx);
        o->tx = NULL;
    }
    *out = o->tx;
    return o->rc;
}

/* The next paragraph; its style is in the attribute. */
static int next(const TxDoc *tx, u32 *pos, ShPara *p)
{
    if (*pos >= tx_len(tx->text))
        return 0;
    p->from = *pos;
    p->end = tx_para_end(tx->text, *pos);
    p->attr = tx_attr(tx->text, p->end);
    *pos = p->end + 1;
    return 1;
}

static void copy_prop(Out *o, const TxDoc *from, const char *key)
{
    const char *v = tx_prop_get(from, key);

    if (v != NULL && o->rc == GE_OK)
        o->rc = tx_prop_set(o->tx, key, v);
}

/* ================= text to deck ================= */

typedef struct Import {
    Out o;
    const TxDoc *tx;
    u8 titled;                  /* one heading 1 above all others */
    u8 depth;                   /* of the last heading below a slide's */
    u8 slide;                   /* there is one */
    u8 speaking;                /* what follows are notes */
    u8 seen;                    /* what the slide holds: */
    u32 title;                  /* position of the mark of its title */
} Import;

#define SEEN_TABLE 1
#define SEEN_QUOTE 2
#define SEEN_CODE 4
#define SEEN_TEXT 8
#define SEEN_OTHER 16

/* 1 if the text has one heading 1, headings 2, and no title. */
static int one_title(const TxDoc *tx)
{
    ShPara p;
    u32 pos = 0;
    u16 h1 = 0, h2 = 0, id;

    while (next(tx, &pos, &p)) {
        id = p.attr & TXP_STYLE;
        if (id == TXS_TITLE)
            return 0;
        h1 = (u16)(h1 + (id == TXS_H1));
        h2 = (u16)(h2 + (id == TXS_H2));
    }
    return h1 == 1 && h2 > 0;
}

/* The slide is complete: a layout that suits what it holds. */
static void end_slide(Import *im)
{
    const int layout = im->seen == SEEN_TABLE ? SL_TABLE
        : im->seen == SEEN_CODE ? SL_CODE
        : im->seen == SEEN_QUOTE || im->seen == (SEEN_QUOTE | SEEN_TEXT)
        ? SL_QUOTE : SL_BULLETS;

    if (im->slide == 1 && layout != SL_BULLETS && im->o.rc == GE_OK)
        im->o.rc = tx_set_pattr(im->o.tx->text, im->title, 1, TXP_STYLE,
                                (u16)style(&im->o, sh_layout_style(layout)));
    im->seen = 0;
}

static void new_slide(Import *im, const ShPara *p, int layout)
{
    end_slide(im);
    im->slide = (u8)(layout == SL_BULLETS ? 1 : 2);
    im->speaking = im->depth = 0;
    put_para(&im->o, im->tx, p,
             (u16)style(&im->o, sh_layout_style(layout)), NULL);
    im->title = im->o.at;
}

static void put_heading(Import *im, const ShPara *p, int level)
{
    level -= im->titled;
    if (level < 0) {
        new_slide(im, p, SL_TITLE);
    } else if (level == 0) {
        new_slide(im, p, SL_BULLETS);
    } else {
        im->depth = (u8)GUS_MIN(level, 3);
        im->speaking = 0;
        im->seen |= SEEN_OTHER;
        put_para(&im->o, im->tx, p, (u16)(TXS_LI + im->depth - 1), NULL);
    }
}

/* A list item, below the headings that have become bullets. */
static void put_item(Import *im, const ShPara *p, int first, int level)
{
    im->seen |= SEEN_OTHER;
    put_para(&im->o, im->tx, p,
             (u16)(first + GUS_MIN(level + im->depth, 2)), NULL);
}

/* Prose: short text stays on the slide, the rest is for the speaker. */
static void put_prose(Import *im, const ShPara *p)
{
    static const char *const words[] = { "Note:", "Notes:" };
    ShPara q = *p;
    char buf[8];
    u16 i, n = tx_read(im->tx->text, p->from, (u8 *)buf, 7), len;

    buf[n] = 0;
    if (p->end == p->from)
        return;
    for (i = 0; i < GUS_COUNT(words); i++) {
        len = (u16)strlen(words[i]);
        if (p->end - p->from >= len && strncmp(buf, words[i], len) == 0) {
            im->speaking = 1;
            q.from += len;
            while (q.from < q.end && tx_char(im->tx->text, q.from) == ' ')
                q.from++;
        }
    }
    if (im->speaking || p->end - p->from > SPOKEN) {
        if (q.from < q.end)
            put_para(&im->o, im->tx, &q, (u16)style(&im->o, "note"), NULL);
        return;
    }
    im->seen |= SEEN_TEXT;
    put_para(&im->o, im->tx, p, TXS_P, NULL);
}

static void import_para(Import *im, const ShPara *p)
{
    const u16 id = p->attr & TXP_STYLE;

    if (id == TXS_TITLE) {
        new_slide(im, p, SL_TITLE);
    } else if (id >= TXS_H1 && id <= TXS_H4) {
        put_heading(im, p, id - TXS_H1);
    } else if (id >= TXS_LI && id <= TXS_LI3) {
        put_item(im, p, TXS_LI, id - TXS_LI);
    } else if (id >= TXS_OL && id <= TXS_OL3) {
        put_item(im, p, TXS_OL, id - TXS_OL);
    } else if (id == TXS_P) {
        put_prose(im, p);
    } else {
        im->seen |= (u8)(id == TXS_TR || id == TXS_TH || id == TXS_CAPTION
                         ? SEEN_TABLE : id == TXS_QUOTE ? SEEN_QUOTE
                         : id == TXS_CODE ? SEEN_CODE : SEEN_OTHER);
        put_para(&im->o, im->tx, p, id < TXS_USER ? id
                 : (u16)style(&im->o, tx_style_name(im->tx, id)), NULL);
    }
}

/* A deck that has no title gets that of its title slide. */
static void name_deck(Import *im)
{
    ShDeck k;
    ShSlide s;
    static char buf[100];

    if (im->o.rc != GE_OK || tx_prop_get(im->o.tx, "title") != NULL)
        return;
    sh_deck_init(&k, im->o.tx);
    sh_slide(&k, 0, &s);
    if (s.layout == SL_TITLE && sh_title(&k, &s, buf, sizeof buf) > 0)
        im->o.rc = tx_prop_set(im->o.tx, "title", buf);
    sh_deck_free(&k);
}

int sh_from_text(TxDoc **out, const TxDoc *tx)
{
    Import im;
    ShPara p;
    u32 pos = 0;

    memset(&im, 0, sizeof im);
    im.tx = tx;
    im.titled = (u8)one_title(tx);
    begin(&im.o);
    copy_prop(&im.o, tx, "title");
    copy_prop(&im.o, tx, "author");
    copy_prop(&im.o, tx, "lang");
    while (im.o.rc == GE_OK && next(tx, &pos, &p))
        import_para(&im, &p);
    end_slide(&im);
    name_deck(&im);
    if (im.o.rc == GE_OK && sh_add_styles(im.o.tx) == GE_NOMEM)
        im.o.rc = GE_NOMEM;
    return finish(&im.o, out);
}

/* ================= deck to text ================= */

int sh_to_text(TxDoc **out, const TxDoc *deck)
{
    ShDeck k;
    Out o;
    ShPara p;
    u32 pos = 0;
    int first = 1, titled = 0;
    u16 id;

    sh_deck_init(&k, deck);
    begin(&o);
    copy_prop(&o, deck, "title");
    copy_prop(&o, deck, "author");
    while (o.rc == GE_OK && sh_para(&k, &pos, tx_len(deck->text), &p)) {
        id = p.attr & TXP_STYLE;
        if (p.kind & SK_SLIDE) {
            if (first && SK_LAYOUT(p.kind) == SL_TITLE)
                titled = 1;
            id = (u16)(titled && !first ? TXS_H2 : TXS_H1);
            first = 0;
        } else if (id >= TXS_USER) {
            id = TXS_P;
        }
        put_para(&o, deck, &p, id, p.kind == SK_NOTE ? "Note: " : NULL);
    }
    sh_deck_free(&k);
    return finish(&o, out);
}

/* ================= files ================= */

int sh_format_of(const char *path)
{
    const char *ext = os_path_ext(path);

    if (gus_stricmp(ext, "gs") == 0 || gus_stricmp(ext, "gt") == 0)
        return WF_DECK;
    return wr_format_of(path) == WF_MD ? WF_MD : WF_GW;
}

int sh_read(TxDoc **out, IoRd *r, int fmt)
{
    TxDoc *tx;
    int rc;

    *out = NULL;
    if (fmt == WF_DECK)
        return sh_read_deck(out, r);
    rc = wr_read(&tx, r, fmt, 1);
    if (rc != GE_OK)
        return rc;
    rc = sh_from_text(out, tx);
    tx_doc_free(tx);
    return rc;
}

int sh_read_file(TxDoc **out, const char *path, int fmt)
{
    OsFile f;
    IoRd r;
    void *model;
    u8 *buf;
    int rc = GE_NOMEM;

    *out = NULL;
    if (fmt == WF_DECK) {
        /* The file may lack what was saved a moment ago, or its name. */
        rc = doc_read(&model, &sh_doctype, path);
        *out = (TxDoc *)model;
        return rc;
    }
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    buf = (u8 *)mem_palloc(FILE_BUF);
    if (buf != NULL) {
        io_rd_file(&r, f, buf, FILE_BUF);
        r.tell = app_tell;
        rc = sh_read(out, &r, fmt);
        if (io_rd_err(&r) == GE_CANCEL) {
            if (rc == GE_OK)
                tx_doc_free(*out);
            *out = NULL;
            rc = GE_CANCEL;
        }
        mem_pfree(buf);
    }
    os_close(f);
    return rc;
}
