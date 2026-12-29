/* edclip.c -- the clipboard, and putting in parts of documents.
 *
 * The contents are a private text document. Its last paragraph mark, which
 * every text has, is not part of them. */
#include "ed_int.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define PIECE 256

static TxDoc *clip;             /* NULL: empty */
static u8 plain;                /* paragraphs have no style of their own */

/* ================= contents ================= */

void ed_clip_clear(void)
{
    tx_doc_free(clip);
    clip = NULL;
}

u32 ed_clip_len(void)
{
    return clip != NULL ? tx_len(clip->text) - 1 : 0;
}

u16 ed_clip_text(u32 pos, u8 *buf, u16 n)
{
    u32 len = ed_clip_len();

    if (pos >= len)
        return 0;
    return tx_read(clip->text, pos, buf, (u16)GUS_MIN(n, len - pos));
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

static int store(TxDoc *d, int is_plain)
{
    ed_clip_clear();
    clip = d;
    plain = (u8)is_plain;
    return GE_OK;
}

int ed_clip_copy(const TxDoc *src, u32 from, u32 to)
{
    static u8 buf[PIECE];
    TxDoc *d;
    u32 at = 0;
    u16 n, attr;
    int rc;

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
    if (rc == GE_OK)
        return store(d, 0);
    tx_doc_free(d);
    return rc;
}

int ed_clip_set_text(const u8 *text, u16 n)
{
    TxDoc *d;
    const u8 *p;
    u32 at = 0;
    u16 k;
    int rc = tx_doc_new(&d);

    while (rc == GE_OK && n > 0) {
        p = (const u8 *)memchr(text, '\n', n);
        k = *text == '\n' ? (u16)1 : p != NULL ? (u16)(p - text) : n;
        k = (u16)GUS_MIN(k, TX_CHUNK);
        rc = tx_insert(d->text, at, text, k, 0);
        at += k;
        text += k;
        n = (u16)(n - k);
    }
    if (rc == GE_OK)
        return store(d, 1);
    tx_doc_free(d);
    return rc;
}

/* ================= putting in ================= */

/* Puts in characters of src. Paragraphs get the attribute like instead of
 * their own if like_place is set. */
static int insert_part(EdView *v, const TxDoc *src, u32 from, u32 to,
                       int like_place)
{
    static u8 buf[PIECE];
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
    like = (u16)(tx_para_attr(v->t, v->cur) & ~TXP_BREAK);
    ed_ins_begin(&in, v);
    in.rc = rc;
    while (in.rc == GE_OK && from < to) {
        n = tx_run(src->text, from, buf, (u16)GUS_MIN(to - from, PIECE),
                   &attr);
        if (n == 0)
            break;
        if (buf[0] == '\n')
            attr = like_place ? like : map_style(v->tx, src, attr);
        ed_ins_add(&in, buf, n, attr);
        from += n;
    }
    return ed_ins_end(&in);
}

int ed_insert_doc_fragment(EdView *v, const TxDoc *src, u32 from, u32 to)
{
    return src == v->tx ? GE_RANGE : insert_part(v, src, from, to, 0);
}

int ed_paste(EdView *v)
{
    if (ed_clip_len() == 0) {
        tui_status_msg(tui_str(STR_ED_CLIP_EMPTY));
        return GE_NOTFOUND;
    }
    return insert_part(v, clip, 0, ed_clip_len(), plain);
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
    else if (v->extend) {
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
    (void)ed_get_selection(v, &from, &to);
    return ed_delete_range(v, from, to);
}
