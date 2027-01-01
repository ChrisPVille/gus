/* edclip.c -- the clipboard as the editor sees it, and putting in parts of
 * documents.
 *
 * What is copied here is kept as a private text document, and offered to the
 * clipboard of the session (appclip.h) as rich and as plain text: these are
 * written when the user pauses or somebody asks. What others have put there
 * becomes such a document when it is pasted. Its last paragraph mark, which
 * every text has, is not part of the contents; it holds the attribute of the
 * paragraph the end was copied from. */
#include "ed_int.h"
#include "appclip.h"
#include "gusmem.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define PIECE 256
#define PARA (TXP_MASK & ~TXP_BREAK & ~TXP_SUG)
#define KEEP_LEN 8192           /* longer ones are not kept twice */

static TxDoc *clip;             /* NULL: not at hand, or empty */
static u8 plain;                /* paragraphs have no style of their own */
static u8 rows;                 /* a table made of cells */
static u32 serial;              /* the clip of the session that it is */
static TxGwStep step;           /* writing it as rich text */

/* ================= contents ================= */

static void forget(void)
{
    app_clip_settle(&clip);     /* it is still to be written */
    tx_doc_free(clip);
    clip = NULL;
}

void ed_clip_clear(void)
{
    (void)app_clip_drop(-1);
    tx_doc_free(clip);
    clip = NULL;
    app_clip_forget();
}

/* Writes a piece of the rich form. A paragraph can be longer than the room for
 * it: then again with more. */
static int give_rich(u16 piece)
{
    static const u16 room[3] = { 4096, 16000, 32000 };
    TxGwStep before;
    IoWr w;
    u8 *buf;
    int k, rc = GE_TOOBIG;

    if (piece == 0)
        memset(&step, 0, sizeof step);
    before = step;
    for (k = 0; k < 3 && rc == GE_TOOBIG; k++) {
        step = before;
        buf = (u8 *)mem_palloc(room[k]);
        if (buf == NULL)
            return GE_NOMEM;
        io_wr_mem(&w, buf, room[k]);
        rc = tx_gw_step(clip, &step, &w, 1500, "write");
        if (io_wr_err(&w) != GE_OK)
            rc = io_wr_err(&w);
        if (rc == GE_OK || rc == GE_BUSY)
            (void)app_clip_add(buf, w.len);
        mem_pfree(buf);
    }
    return rc;
}

static int give(void *ctx, int form, u16 piece)
{
    u8 buf[PIECE];
    u32 at = (u32)piece * PIECE * 4, len;
    u16 n, k;

    if (clip == NULL)
        return GE_NOTFOUND;
    if (form == CLIP_RICH)
        return give_rich(piece);
    len = tx_len(clip->text) - 1;
    for (k = 0; k < 4 && at < len; k++, at += n) {
        n = tx_read(clip->text, at, buf, (u16)GUS_MIN(PIECE, len - at));
        (void)app_clip_add(buf, n);
    }
    return at < len ? GE_BUSY : GE_OK;
}

/* Plain text at a place: a paragraph mark is an insertion of its own. */
static int add_lines(TxDoc *d, u32 at, const u8 *text, u16 n)
{
    const u8 *p;
    u16 k;
    int rc = GE_OK;

    for (; rc == GE_OK && n > 0; n = (u16)(n - k)) {
        p = (const u8 *)memchr(text, '\n', n);
        k = *text == '\n' ? (u16)1 : p != NULL ? (u16)(p - text) : n;
        rc = tx_insert(d->text, at, text, k, 0);
        at += k;
        text += k;
    }
    return rc;
}

/* Makes a document of what another module or session has copied. */
static int fetch(void)
{
    IoRd *r;
    TxDoc *d = NULL;
    char line[PIECE];
    u32 at = 0;
    i16 n;
    int rc;

    if (app_clip_want(CLIP_RICH) == GE_OK) {
        r = app_clip_rd(CLIP_RICH, &rc);
        if (r != NULL)
            r->chars = IO_CH_RAW;       /* one byte a character */
        if (r != NULL)
            rc = tx_gw_load(&d, r);
        app_clip_rd_end(r);
        if (rc == GE_OK) {
            clip = d;
            plain = 0;
            rows = (u8)(app_clip_len(0, CLIP_CELLS) != 0);
            return GE_OK;
        }
    }
    rc = app_clip_want(CLIP_TEXT);
    if (rc == GE_OK)
        rc = tx_doc_new(&d);
    while (rc == GE_OK &&
           (n = app_clip_read(0, CLIP_TEXT, at, line, sizeof line)) != 0) {
        rc = n < 0 ? n : at + (u16)n > ED_CLIP_MAX ? GE_TOOBIG
             : add_lines(d, at, (u8 *)line, (u16)n);
        at += (u16)GUS_MAX(n, 0);
    }
    if (rc != GE_OK) {
        tx_doc_free(d);
        return rc;
    }
    clip = d;
    plain = 1;
    rows = 0;
    return GE_OK;
}

/* Sees to it that `clip` is what is on the clipboard now. */
static int current(void)
{
    u32 now = app_clip_serial();
    int rc;

    if (clip != NULL && serial == now)
        return GE_OK;
    forget();
    if (now == 0)
        return GE_NOTFOUND;
    rc = fetch();
    serial = app_clip_serial();
    return rc;
}

u32 ed_clip_len(void)
{
    if (clip != NULL && serial == app_clip_serial())
        return tx_len(clip->text) - 1;
    return app_clip_want(CLIP_TEXT) == GE_OK ? app_clip_len(0, CLIP_TEXT) : 0;
}

u16 ed_clip_text(u32 pos, u8 *buf, u16 n)
{
    i16 got;

    if (app_clip_want(CLIP_TEXT) != GE_OK)
        return 0;
    got = app_clip_read(0, CLIP_TEXT, pos, buf, n);
    return (u16)GUS_MAX(got, 0);
}

/* Style id of document to for the paragraph attribute attr of from. */
static u16 map_style(TxDoc *to, const TxDoc *from, u16 attr)
{
    u16 id = (u16)(attr & TXP_STYLE);
    const char *name;
    int k;

    if (id < TXS_USER)
        return attr;
    name = tx_style_name(from, id);
    k = name != NULL ? tx_style_id(to, name, 1) : TXS_P;
    return (u16)((attr & ~TXP_STYLE) | (k < 0 ? TXS_P : k));
}

static int store(TxDoc *d)
{
    forget();
    clip = d;
    plain = rows = 0;
    serial = app_clip_offer("write", CLIP_RICH | CLIP_TEXT, give, &clip);
    return GE_OK;
}

/* Lets the suggestions about characters from .. to-1 of src follow these into
 * the copy d. */
static int copy_suggested(TxDoc *d, const TxDoc *src, u32 from, u32 to)
{
    u8 op[160];
    TxComment c;
    int i, rc = GE_OK;

    for (i = 0; rc == GE_OK && tx_cmt_get(src, i, &c) == GE_OK; i++) {
        if (!(c.flags & TXC_SUG) || c.from >= to || c.to <= from ||
            c.from == c.to)
            continue;
        c.from = c.from > from ? c.from - from : 0;
        c.to = GUS_MIN(c.to, to) - from;
        rc = tx_op_apply(d, op, tx_op_cmt(op, sizeof op, &c));
    }
    return rc;
}

int ed_clip_copy(const TxDoc *src, u32 from, u32 to)
{
    u8 buf[PIECE];
    TxDoc *d;
    u32 at = 0;
    u16 n, attr;
    int rc;
    const u16 last = tx_para_attr(src->text, to);

    if (to - from > ED_CLIP_MAX)
        return GE_TOOBIG;
    rc = tx_doc_new(&d);
    while (rc == GE_OK && from < to) {
        n = tx_run(src->text, from, buf, (u16)GUS_MIN(to - from, PIECE),
                   &attr);
        if (n == 0)
            break;
        if (buf[0] == '\n')
            attr = map_style(d, src, attr);
        rc = tx_insert(d->text, at, buf, n, attr);
        at += n;
        from += n;
    }
    if (rc == GE_OK && tx_sug_count(src) > 0)
        rc = copy_suggested(d, src, from - at, from);
    if (rc == GE_OK)
        rc = tx_op_apply(d, buf, tx_op_pattr(buf, sizeof buf, at, 1, PARA,
                                             map_style(d, src, last) & PARA));
    if (rc == GE_OK)
        return store(d);
    tx_doc_free(d);
    return rc;
}

int ed_clip_set_text(const u8 *text, u16 n)
{
    forget();
    return app_clip_put_text("text", text, n);
}

/* ================= putting in ================= */

/* The last of several paragraphs has no mark among the characters. If it comes
 * into an empty paragraph, that one gets its attribute: the last item of a
 * list stays one. In a paragraph with text only text is added to the end. */
static int set_last(EdView *v, const TxDoc *src, u32 from, u32 to)
{
    const u32 start = tx_para_start(src->text, to);
    u16 attr;

    if (start <= from || start == to ||
        ed_tall(v, tx_para_attr(v->t, v->cur)) ||
        tx_para_start(v->t, v->cur) != tx_para_end(v->t, v->cur))
        return GE_OK;
    attr = (u16)(map_style(v->tx, src, tx_para_attr(src->text, to)) & PARA);
    if ((tx_para_attr(v->t, v->cur) & PARA) == attr)
        return GE_OK;
    return ed_para_set(v, v->cur, PARA, attr);
}

/* Puts in characters of src. Paragraphs get the attribute like instead of
 * their own if like_place is set. */
static int insert_part(EdView *v, const TxDoc *src, u32 from, u32 to,
                       int like_place)
{
    u8 buf[PIECE];
    const u32 first = from;
    const int keep = !v->suggest && !v->no_sug && tx_sug_count(src) > 0;
    EdPaste at;
    EdIns in;
    u16 n, attr, like;
    int rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    to = GUS_MIN(to, tx_len(src->text));
    if (from >= to)
        return GE_OK;
    if (to - from > PIECE)
        v->hold = 1;
    rc = ed_step(v);
    like = (u16)(tx_para_attr(v->t, v->cur) & TXP_MASK & ~TXP_BREAK);
    if (rc == GE_OK && !like_place)
        rc = set_last(v, src, from, to);
    if (keep)
        ed_sug_paste_begin(v, &at);
    ed_ins_begin(&in, v);
    in.rc = rc;
    while (in.rc == GE_OK && from < to) {
        n = tx_run(src->text, from, buf, (u16)GUS_MIN(to - from, PIECE),
                   &attr);
        if (n == 0)
            break;
        /* Cells take text, not what is said about a table or an object. */
        if (in.cells && !like_place) {
            const u8 kind = ed_tall(v, map_style(v->tx, src,
                                    tx_para_attr(src->text, from)));

            if (kind == ED_DEF || kind == ED_OBJECT) {
                from = tx_para_end(src->text, from) + 1;
                continue;
            }
        }
        from += n;
        /* What is suggested becomes a suggestion of whoever puts it in; what
         * was to go does not come. */
        if ((v->suggest || v->no_sug) &&
            (attr & (buf[0] == '\n' ? TXP_SUG_DEL : TXA_SUG_DEL)))
            continue;
        if (v->no_sug)
            attr &= (u16)~(buf[0] == '\n' ? TXP_SUG : TXA_SUG);
        if (buf[0] == '\n')
            attr = like_place ? like : map_style(v->tx, src, attr);
        ed_ins_add(&in, buf, n, attr);
    }
    rc = ed_ins_end(&in);
    return rc == GE_OK && keep ? ed_sug_paste_end(v, &at, src, first, to)
                               : rc;
}

int ed_insert_doc_fragment(EdView *v, const TxDoc *src, u32 from, u32 to)
{
    return src == v->tx ? GE_RANGE : insert_part(v, src, from, to, 0);
}

/* 1 if what is on the clipboard begins with a whole row or object, which has to
 * be a paragraph of its own. */
static int whole_first(EdView *v)
{
    const u32 end = tx_para_end(clip->text, 0);

    return rows || (!plain && end < tx_len(clip->text) - 1 &&
                    ed_tall(v, map_style(v->tx, clip,
                                         tx_attr(clip->text, end))));
}

int ed_paste(EdView *v)
{
    int rc = current();

    if (rc == GE_NOTFOUND || (rc == GE_OK && tx_len(clip->text) < 2)) {
        tui_status_msg(tui_str(STR_ED_CLIP_EMPTY));
        return GE_NOTFOUND;
    }
    if (rc != GE_OK)
        return ed_error(rc);
    /* Rows of a table begin a paragraph. */
    if (tx_para_start(v->t, v->cur) != v->cur && ed_can_edit(v) &&
        !ed_tall(v, tx_para_attr(v->t, v->cur)) && whole_first(v)) {
        rc = ed_replace_selection(v, (const u8 *)"\n", 1, ED_ATTR_KEEP);
        if (rc != GE_OK)
            return rc;
        ed_join_next(v);
    }
    rc = insert_part(v, clip, 0, tx_len(clip->text) - 1, plain);
    if (tx_len(clip->text) > KEEP_LEN)
        forget();
    return rc;
}

/* ================= taking out ================= */

int ed_copy(EdView *v)
{
    u32 from, to;
    int rc;

    if (!ed_get_selection(v, &from, &to))
        return GE_NOTFOUND;
    rc = ed_clip_copy(v->tx, from, to);
    if (rc == GE_TOOBIG)
        tui_status_msg(tui_str(STR_ED_CLIP_BIG));
    else if (rc != GE_OK)
        (void)ed_error(rc);
    else
        tui_status_msg(tui_str(STR_ED_COPIED));
    if (rc == GE_OK && v->extend) {
        v->extend = 0;
        ed_note(v, ED_CH_MODE);
    }
    return rc;
}

int ed_cut(EdView *v)
{
    u32 from, to;
    int rc;

    if (!ed_can_edit(v))
        return GE_PERM;
    rc = ed_copy(v);
    if (rc != GE_OK)
        return rc;
    tui_status_msg("");         /* what is gone can be seen */
    (void)ed_get_selection(v, &from, &to);
    return ed_delete_range(v, from, to);
}
