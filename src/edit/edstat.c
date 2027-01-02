/* edstat.c -- the fields of the last line for an editor view: place, style,
 * formatting, mode and state (docs/phase2a/lastline.md). Runs in the idle
 * time after each movement of the cursor. */
#include "ed_int.h"
#include "gusapp.h"
#include "docpres.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

void ed_stat(EdView *v, EdStat *s)
{
    ed_info(v, &s->in);
    s->sel = (u8)ed_selection_ends(v, &s->first, &s->last);
    if (!s->sel) {
        s->first.pos = s->in.pos;
        s->first.para = s->in.para;
        s->first.para_pos = s->in.para_pos;
        s->first.line = s->in.line;
        s->first.col = s->in.col;
        s->last = s->first;
    } else {
        s->in.pattr = tx_para_attr(v->t, s->first.pos);
    }
    s->page[0] = 0;
}

int ed_range_text(char *buf, u32 from, u32 to, int both)
{
    int n = gus_utoa(from, buf);

    if (both || from != to) {
        buf[n++] = '-';
        n += gus_utoa(to, buf + n);
    }
    return n;
}

void ed_letters(u16 attr, char *buf)
{
    static const u16 bit[] = {
        TXA_BOLD, TXA_ITALIC, TXA_UNDER, TXA_MONO, TXA_STRIKE
    };
    u16 i;
    char *p = buf;

    for (i = 0; i < GUS_COUNT(bit); i++)
        if (attr & bit[i])
            *p++ = "biutx"[i];
    if (attr & (TXA_SUPER | TXA_SUB)) {
        if (p > buf)
            *p++ = ' ';
        *p++ = 's';
        *p++ = attr & TXA_SUPER ? 'u' : 's';
    }
    *p = 0;
}

const char *ed_mode_word(const EdInfo *in)
{
    return in->read_only ? "" :
        tui_str((u16)(STR_ED_INS + in->overtype + 2 * in->suggest));
}

const char *ed_state_word(EdView *v)
{
    const char key = APP_STATE_KEY(v->doc);

    if (v->state_key != key) {
        v->state_key = key;
        gus_strlcpy(v->state, app_state(v->doc, 0), sizeof v->state);
    }
    return v->state;
}

/* What the paragraph is, or the special text in it, in width characters. */
static void style_text(const EdView *v, const EdInfo *in, char *buf, int width)
{
    const u16 id = (u16)(in->pattr & TXP_STYLE);
    const char *s;
    int row = (int)id, n;

    if (in->attr & TXA_NOTE)
        row = TXS_USER;
    else if (in->attr & TXA_FIELD)
        row = TXS_USER + 1;
    else if (id >= TXS_USER)
        row = -1;
    s = row < 0 ? tx_style_name(v->tx, id) : tui_str(STR_ED_STYLES);
    for (; row > 0; s++)
        row -= *s == '\n';
    for (n = 0; s != NULL && s[n] && s[n] != '\n' && n < width; n++)
        buf[n] = s[n];
    if (n == width && s[n] && s[n] != '\n')
        buf[n - 1] = '>';
    buf[n] = 0;
}

#define PLACE 32                /* cells of page, paragraph, line and column */

void ed_stat_show(EdView *v, const EdStat *s)
{
    char buf[100], para[24], line[12], col[12], style[16], what[10];
    const int wide = scr_cols() >= 100 ? 15 : 10;
    int n = 5 + 4 + 5, page = (int)strlen(s->page);     /* " Par  Ln  Col " */
    u16 at = 0;

    n += GUS_MAX(ed_range_text(para, s->first.para + 1, s->last.para + 1, 0), 3);
    n += GUS_MAX(ed_range_text(line, s->first.line + 1UL, s->last.line + 1UL,
                               s->first.para != s->last.para), 2);
    n += GUS_MAX(ed_range_text(col, s->first.col + 1UL, s->last.col + 1UL,
                               s->sel), 7);
    style_text(v, &s->in, style, wide);
    ed_letters(s->in.attr, what);
    if (doc_pres_any)
        ed_peers_stat(v->doc, what);
    page = GUS_MAX(page, 3) + 3;
    if (!s->no_page && n + page <= PLACE) {
        at = gus_fmt(buf, sizeof buf, tui_str(STR_ED_PAGE), s->page);
        n += page;
    }
    gus_fmt(buf + at, (u16)(sizeof buf - at), tui_str(STR_ED_FIELDS), para,
            line, col, s->no_page ? 0 : GUS_MAX(PLACE + (at == 0) - n, 0), "", wide, style,
            what, tui_macro_recording() ? tui_str(STR_ED_REC)
            : ed_mode_word(&s->in), ed_state_word(v));
    tui_status_info(buf);
}
