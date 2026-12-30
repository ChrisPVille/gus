/* wrsug.c -- suggest mode (WR-14) in Write: switching it on, who the user is,
 * and the document as if all suggestions were accepted or none made, to look
 * at, to print and to export. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

/* ================= who the user is ================= */

void wr_me(char *buf, u16 size)
{
    const char *s = app_setting("user.name", "");

    if (*s != 0)
        gus_strlcpy(buf, s, size);
    else if (os_user_name(buf, size) == GE_TOOBIG)
        buf[size - 1] = 0;
}

/* The setting is for the user himself; those of others are the first letters
 * of the words of their names. */
void wr_initials(char *buf, u16 size, const char *author)
{
    char me[TXC_AUTHOR_MAX + 1];
    const char *s = app_setting("user.initials", "");
    u16 n = 0;
    int in = 0;

    wr_me(me, sizeof me);
    if (*s != 0 && strcmp(me, author) == 0) {
        gus_strlcpy(buf, s, size);
        return;
    }
    if (strchr(author, ' ') == NULL) {  /* one name says more as it is */
        gus_strlcpy(buf, author, size);
        return;
    }
    for (; *author && n < size - 1; author++) {
        if (*author != ' ' && *author != '.' && *author != '-') {
            if (!in)
                buf[n++] = *author;
            in = 1;
        } else {
            in = 0;
        }
    }
    buf[n] = 0;
}

/* ================= the mode ================= */

int wr_suggest(WrWin *w)
{
    char me[TXC_AUTHOR_MAX + 1];
    WrDoc *d = w->d;

    if (!wr_can_edit(w))
        return GE_PERM;
    wr_me(me, sizeof me);
    d->suggest = (u8)!d->suggest;
    for (w = wr_wins; w != NULL; w = w->next)
        if (w->d == d)
            ed_set_suggest(w->v, d->suggest ? me : NULL);
    wr_status_due(d);
    tui_status_msg(tui_str(d->suggest ? STR_WR_SUG_ON : STR_WR_SUG_OFF));
    return GE_OK;
}

/* ================= other views ================= */

int wr_viewed(TxDoc **out, const TxDoc *tx, int view, int spell,
              int (*fn)(u16 permille))
{
    static const char *const marks[4] = { "{++", "++}", "{--", "--}" };
    int rc = tx_doc_copy(out, tx, fn);

    if (rc != GE_OK)
        return rc;
    rc = tx_sug_view(*out, tx, view);
    if (rc == GE_OK && view == TXV_SHOWN && spell)
        rc = tx_sug_spell(*out, marks);
    if (rc != GE_OK) {
        tx_doc_free(*out);
        *out = NULL;
    }
    return rc;
}

int wr_view_as(WrWin *w, int view)
{
    char name[OS_NAME_MAX];
    WrDoc *d;
    WrWin *n;
    TxDoc *tx;
    u32 pos;
    int rc;

    if (tx_sug_count(w->d->tx) == 0) {
        tui_status_msg(tui_str(STR_ED_NO_SUG));
        return GE_NOTFOUND;
    }
    wr_doc_name(w->d, name, sizeof name);
    tui_progress_begin(name, tui_str(STR_WR_COPYING));
    rc = wr_viewed(&tx, w->d->tx, view, 0, tui_progress_update);
    tui_progress_end();
    if (rc == GE_OK)
        rc = wr_doc_adopt_as(&d, w->d->kind, tx, "", DOC_READONLY);
    if (rc != GE_OK) {
        if (rc != GE_CANCEL)
            wr_error(STR_WR_CANNOT_VIEW, name, rc);
        return rc;
    }
    d->number = 0;
    gus_fmt(d->source, sizeof d->source, tui_str(view == TXV_ACCEPTED ?
            STR_WR_VIEW_ACCEPTED : STR_WR_VIEW_ORIGINAL), name);
    pos = ed_pos(w->v);
    rc = wr_win_open(d, &n);
    if (rc != GE_OK) {
        wr_doc_release(d);
        tui_error(tui_str(STR_WR_CANNOT_WINDOW), rc);
        return rc;
    }
    ed_goto(n->v, GUS_MIN(pos, tx_len(d->tx->text) - 1));
    return GE_OK;
}

/* ================= in the list and the status line ================= */

/* What a format suggestion did: `mask` are the attributes, and those in
 * `back` were there before. */
static void format_words(char *buf, u16 size, const TxDoc *tx,
                         const TxComment *c, u16 mask, u16 back, int marks)
{
    static const u16 bit[] = {
        TXA_BOLD, TXA_ITALIC, TXA_UNDER, TXA_MONO, TXA_SUPER, TXA_SUB,
        TXA_STRIKE
    };
    const char *s = tui_str(STR_WR_ATTRS), *e;
    char word[24];
    u16 i, n;

    buf[0] = 0;
    if (marks) {
        s = mask & TXP_STYLE ? tx_style_name(tx, tx_attr(tx->text, c->to - 1) &
                                             TXP_STYLE) : NULL;
        gus_strlcpy(buf, s != NULL ? s : tui_str(STR_WR_SUG_PARA), size);
        return;
    }
    s = strchr(s, '\n');        /* the first is "any" */
    for (i = 0; i < GUS_COUNT(bit) && s != NULL; i++, s = e) {
        s++;
        e = strchr(s, '\n');
        if (!(mask & bit[i]))
            continue;
        n = (u16)(e != NULL ? (u16)(e - s) : strlen(s));
        gus_strlcpy(word, s, GUS_MIN((u16)(n + 1), (u16)sizeof word));
        if (buf[0])
            gus_strlcat(buf, ", ", size);
        if (back & bit[i])
            gus_strlcat(buf, tui_str(STR_WR_SUG_NOT), size);
        gus_strlcat(buf, word, size);
    }
}

void wr_sug_words(char *buf, u16 size, TxDoc *tx, const TxComment *c)
{
    char text[60];
    u16 n = 0, mask, back, i;
    int marks;

    if (c->flags & TXC_FMT) {
        text[0] = 0;
        if (tx_sug_format_of(tx, c->text, &mask, &back, &marks))
            format_words(text, sizeof text, tx, c, mask, back, marks);
        gus_fmt(buf, size, tui_str(STR_WR_SUG_FMT), text);
        return;
    }
    n = tx_read(tx->text, c->from, (u8 *)text,
                (u16)GUS_MIN(c->to - c->from, (u32)sizeof text - 1));
    text[n] = 0;
    for (i = 0; i < n; i++)
        if (text[i] == '\n' || text[i] == '\t')
            text[i] = ' ';
    if (c->to - c->from > n)
        memcpy(text + n - 3, "...", 3);
    gus_fmt(buf, size, tui_str(c->flags & TXC_INS ? STR_WR_SUG_INS
                                                  : STR_WR_SUG_DEL), text);
}
