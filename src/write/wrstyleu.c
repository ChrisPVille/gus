/* wrstyleu.c -- the style checker (WR-28) as the user sees it: the measures,
 * the remarks one after the other, and both as a report. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define REMARKS 500             /* in a report */
#define TEXT 80

static struct {                 /* kept while the program runs */
    u8 kinds;
    u8 limit;
} last = { WR_SR_PHRASE | WR_SR_PASSIVE | WR_SR_LONG | WR_SR_DOUBLE, 30 };

/* ================= in words ================= */

/* "12.4" or "31.0 %" */
static void value_text(const WrStyle *m, int what, char *buf, u16 size)
{
    const i32 v = wr_style_value(m, what), a = v < 0 ? -v : v;

    gus_fmt(buf, size, "%s%ld.%ld%s", v < 0 ? "-" : "", (long)(a / 10),
            (long)(a % 10), what >= WR_SV_SHORT ? " %" : "");
}

static void value_row(void *ctx, u16 row, char *buf, u16 size)
{
    char v[20];

    value_text((const WrStyle *)ctx, (int)row, v, sizeof v);
    gus_fmt(buf, size, "%-27s %8s", tui_str((u16)(STR_WR_SV_KINCAID + row)),
            v);
}

/* The text of the remark's place, cut. */
static void place_text(const TxDoc *tx, const WrRemark *f, char *buf)
{
    u32 n = f->to - f->from;
    u16 k;

    k = tx_read(tx->text, f->from, (u8 *)buf,
                (u16)GUS_MIN(n, (u32)(TEXT - 4)));
    buf[k] = 0;
    if (n > k)
        strcpy(buf + k, "...");
}

static void remark_text(const TxDoc *tx, const WrRemark *f, char *buf,
                        u16 size)
{
    char s[TEXT];

    place_text(tx, f, s);
    switch (f->kind) {
    case WR_SR_LONG:
        gus_fmt(buf, size, tui_str(STR_WR_SR_LONG), (unsigned)f->words);
        break;
    case WR_SR_PASSIVE:
        gus_fmt(buf, size, tui_str(STR_WR_SR_PASSIVE), s);
        break;
    case WR_SR_DOUBLE:
        gus_fmt(buf, size, tui_str(STR_WR_SR_DOUBLE), s);
        break;
    default:
        if (f->hint[0] == '?')
            gus_fmt(buf, size, tui_str(STR_WR_SR_ADVICE), s, f->hint + 1);
        else if (f->hint[0] == 0)
            gus_fmt(buf, size, tui_str(STR_WR_SR_OMIT), s);
        else
            gus_fmt(buf, size, tui_str(STR_WR_SR_SAY), s, f->hint);
        break;
    }
}

/* What could stand there instead: 1, or 0 if there is only advice. */
static int proposal(const TxDoc *tx, const WrRemark *f, char *buf, u16 size)
{
    char *p;

    buf[0] = 0;
    if (f->kind == WR_SR_DOUBLE) {
        place_text(tx, f, buf);
        p = strchr(buf, ' ');
        if (p != NULL)
            *p = 0;
        return p != NULL;
    }
    if (f->kind != WR_SR_PHRASE || f->hint[0] == '?')
        return 0;
    gus_strlcpy(buf, f->hint, size);
    if (gus_isupper(tx_char(tx->text, f->from)))
        buf[0] = (char)gus_toupper((u8)buf[0]);
    return 1;
}

/* ================= one after the other ================= */

static int remark_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    if (msg != TUI_DM_BUTTON || id != ID_WR_ST_CHANGE)
        return 0;
    tui_dlg_end(d, id);
    return 1;
}

/* The line around the place, which may be hidden behind the dialog. */
static void show_around(TuiDlg *d, const TxDoc *tx, const WrRemark *f)
{
    char buf[63];
    u32 from = tx_para_start(tx->text, f->from);
    const u32 end = tx_para_end(tx->text, f->from);
    u16 k = 0;

    if (f->from > from + 24) {
        from = f->from - 20;
        while (from < f->from && tx_char(tx->text, from - 1) != ' ')
            from++;
        k = gus_strlcpy(buf, "... ", sizeof buf);
    }
    k = (u16)(k + tx_read(tx->text, from, (u8 *)buf + k,
                          (u16)GUS_MIN(end - from,
                                       (u32)(sizeof buf - 1 - k))));
    buf[k] = 0;
    tui_dlg_set_text(d, ID_WR_ST_AROUND, buf);
}

/* Shows a remark. IDOK: go on; ID_WR_ST_CHANGE with the new text in `to`. */
static int ask(WrWin *w, const WrRemark *f, char *to)
{
    TuiDlg *d;
    char says[200];
    const char *topic;
    int id, can;

    ed_select(w->v, f->from, f->to);
    tui_update();
    d = tui_dlg_create(DLG_WR_REMARK, remark_proc, NULL);
    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return IDCANCEL;
    }
    remark_text(w->d->tx, f, says, sizeof says);
    tui_dlg_set_text(d, ID_WR_ST_SAYS, says);
    show_around(d, w->d->tx, f);
    /* A long sentence does not fit into the field. */
    can = f->kind != WR_SR_LONG && !doc_read_only(w->d->doc) &&
          f->to - f->from < TEXT - 4;
    if (!proposal(w->d->tx, f, to, TEXT) && can)
        place_text(w->d->tx, f, to);
    tui_dlg_set_text(d, ID_WR_ST_TO, to);
    tui_dlg_enable(d, ID_WR_ST_TO, can);
    tui_dlg_enable(d, ID_WR_ST_CHANGE, can);
    topic = tui_help_context("write.style");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_WR_ST_TO, to, TEXT);
    tui_dlg_free(d);
    return id;
}

/* Puts the text in place; with nothing in it a blank goes, too. Returns the
 * change in length. */
static i32 change(WrWin *w, const WrRemark *f, const char *to, int *rc)
{
    const TxStore *t = w->d->tx->text;
    u32 end = f->to;
    const u16 n = (u16)strlen(to);

    if (n == 0 && tx_char(t, end) == ' ')
        end++;
    ed_select(w->v, f->from, end);
    *rc = ed_replace_selection(w->v, (const u8 *)to, n, ED_ATTR_KEEP);
    return *rc == GE_OK ? (i32)n - (i32)(end - f->from) : 0;
}

static int next_remark(const TxDoc *tx, u32 *pos, u32 to,
                       const WrStyleLook *k, WrRemark *f)
{
    int rc;

    tui_progress_begin(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_WORKING));
    rc = wr_style_next(tx, pos, to, k, f, tui_progress_update);
    tui_progress_end();
    return rc;
}

/* From the cursor on, or through what is selected. */
static int step_through(WrWin *w, u32 from, u32 to, int some)
{
    WrStyleLook k;
    WrRemark f;
    char text[TEXT];
    u32 pos = some ? from : ed_pos(w->v), begin = some ? from : pos;
    i32 delta;
    int rc, id, around = 0;

    k.kinds = last.kinds;
    k.limit = last.limit;
    for (;;) {
        rc = next_remark(w->d->tx, &pos, to, &k, &f);
        if (rc == GE_NOTFOUND && !around && begin > from) {
            if (tui_msgbox(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_WRAP),
                           TUI_MB_YESNO) != IDYES)
                return GE_OK;
            around = 1;
            pos = from;
            to = begin;
            continue;
        }
        if (rc != GE_OK)
            break;
        id = ask(w, &f, text);
        if (id == ID_WR_ST_CHANGE) {
            delta = change(w, &f, text, &rc);
            if (rc != GE_OK)
                return rc;      /* the editor said why */
            pos = (u32)((i32)f.to + delta);
            to = (u32)((i32)to + delta);
        } else if (id != IDOK) {
            return GE_OK;
        }
    }
    if (rc == GE_NOTFOUND) {
        tui_msgbox(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_DONE), TUI_MB_OK);
        rc = GE_OK;
    } else if (rc != GE_CANCEL) {
        tui_error(tui_str(STR_WR_CHECKER), rc);
    }
    return rc;
}

/* ================= the report ================= */

static void put_line(WrBld *b, const char *s, u16 style)
{
    wr_bld_str(b, s, 0);
    wr_bld_para(b, style);
}

static void put_values(WrBld *b, const WrStyle *m)
{
    char v[20];
    int i;

    wr_bld_str(b, tui_str(STR_WR_ST_MEASURE), 0);
    wr_bld_cell(b, 0);
    put_line(b, tui_str(STR_WR_ST_VALUE), TXS_TH);
    for (i = 0; i < WR_SV_COUNT; i++) {
        value_text(m, i, v, sizeof v);
        wr_bld_str(b, tui_str((u16)(STR_WR_SV_KINCAID + i)), 0);
        wr_bld_cell(b, 0);
        put_line(b, v, TXS_TR);
    }
}

static int put_remarks(WrBld *b, const TxDoc *tx, u32 from, u32 to)
{
    WrStyleLook k;
    WrRemark f;
    char line[220];
    u16 n;
    int rc = GE_OK;

    k.kinds = last.kinds;
    k.limit = last.limit;
    for (n = 0; n < REMARKS && b->rc == GE_OK; n++) {
        rc = wr_style_next(tx, &from, to, &k, &f, tui_progress_update);
        if (rc != GE_OK)
            break;
        if (n == 0)
            put_line(b, tui_str(STR_WR_ST_REMARKS), TXS_H2);
        gus_fmt(line, sizeof line, tui_str(STR_WR_ST_PAGE),
                (unsigned long)tx_para_index(tx->text, f.from) + 1);
        remark_text(tx, &f, line + strlen(line),
                    (u16)(sizeof line - strlen(line)));
        put_line(b, line, TXS_LI);
    }
    if (n == REMARKS) {
        gus_fmt(line, sizeof line, tui_str(STR_WR_ST_MORE), (unsigned)n);
        put_line(b, line, TXS_P);
    }
    return rc == GE_NOTFOUND ? GE_OK : rc;
}

static int report(WrWin *w, const WrStyle *m, u32 from, u32 to)
{
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    char name[OS_NAME_MAX], line[120];
    WrDoc *d = NULL;
    TxDoc *tx = NULL;
    int rc = b != NULL ? wr_bld_begin(b) : GE_NOMEM;

    if (rc == GE_OK) {
        wr_doc_name(w->d, name, sizeof name);
        gus_fmt(line, sizeof line, tui_str(STR_WR_ST_TITLE), name);
        if (b->rc == GE_OK)
            b->rc = tx_prop_set(b->d, "title", line);
        if (b->rc == GE_OK)
            b->rc = tx_prop_set(b->d, "made", "style");
        put_line(b, line, TXS_H1);
        gus_fmt(line, sizeof line, tui_str(STR_WR_ST_TOTALS),
                (unsigned long)m->words, (unsigned long)m->sentences,
                (unsigned long)m->paras, (unsigned)m->shortest,
                (unsigned)m->longest);
        put_line(b, line, TXS_P);
        put_values(b, m);
        tui_progress_begin(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_WORKING));
        rc = put_remarks(b, w->d->tx, from, to);
        tui_progress_end();
        rc = wr_bld_end(b, rc, &tx);
    }
    mem_pfree(b);
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, "", 0);
    return rc == GE_CANCEL ? rc : wr_show(d, rc, tui_str(STR_WR_CHECKER), NULL);
}

/* ================= the dialog ================= */

static const struct {
    u16 id;
    u8 kind;
} box[] = {
    { ID_WR_ST_PHRASE, WR_SR_PHRASE }, { ID_WR_ST_PASSIVE, WR_SR_PASSIVE },
    { ID_WR_ST_DOUBLE, WR_SR_DOUBLE }, { ID_WR_ST_LONG, WR_SR_LONG }
};

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    i32 n;
    u16 i;

    (void)ctx;
    if (msg == TUI_DM_CHANGE && id == ID_WR_ST_WORDS)
        tui_dlg_set_check(d, ID_WR_ST_LONG, 1);
    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (!tui_dlg_get_num(d, ID_WR_ST_WORDS, &n) || n < 5 || n > 80) {
        tui_msgbox(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_LIMIT),
                   TUI_MB_OK);
        tui_dlg_focus(d, ID_WR_ST_WORDS);
        return 1;
    }
    last.limit = (u8)n;
    last.kinds = 0;
    for (i = 0; i < GUS_COUNT(box); i++)
        if (tui_dlg_get_check(d, box[i].id))
            last.kinds |= box[i].kind;
    tui_dlg_end(d, id);
    return 1;
}

static int show(WrStyle *m)
{
    TuiDlg *d = tui_dlg_create(DLG_WR_CHECKER, proc, NULL);
    char line[120];
    const char *topic;
    u16 i;
    int id;

    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return IDCANCEL;
    }
    gus_fmt(line, sizeof line, tui_str(STR_WR_ST_TOTALS),
            (unsigned long)m->words, (unsigned long)m->sentences,
            (unsigned long)m->paras, (unsigned)m->shortest,
            (unsigned)m->longest);
    tui_dlg_set_text(d, ID_WR_ST_WHAT, line);
    tui_dlg_list(d, ID_WR_ST_VALUES, WR_SV_COUNT, value_row, m);
    tui_dlg_set_num(d, ID_WR_ST_WORDS, last.limit);
    for (i = 0; i < GUS_COUNT(box); i++)
        tui_dlg_set_check(d, box[i].id, (last.kinds & box[i].kind) != 0);
    topic = tui_help_context("write.style");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    return id;
}

/* Measures and shows it; what the user wants then. */
int wr_style_dialog(WrWin *w)
{
    WrStyle *m = (WrStyle *)mem_palloc(sizeof *m);
    u32 from, to;
    const int some = ed_get_selection(w->v, &from, &to);
    int rc, id = IDCANCEL;

    if (m == NULL)
        return GE_NOMEM;
    if (!some) {
        from = 0;
        to = tx_len(w->d->tx->text);
    }
    tui_progress_begin(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_WORKING));
    rc = wr_style_measure(w->d->tx, from, to, m, tui_progress_update);
    tui_progress_end();
    if (rc == GE_OK && m->words == 0) {
        tui_msgbox(tui_str(STR_WR_CHECKER), tui_str(STR_WR_ST_NOTHING),
                   TUI_MB_OK);
        rc = GE_NOTFOUND;
    }
    if (rc == GE_OK)
        id = show(m);
    if (rc == GE_OK && id != IDCANCEL) {
        rc = wr_style_begin();
        if (rc == GE_NOTFOUND)
            rc = GE_OK;         /* without the phrases */
        if (rc == GE_OK)
            rc = id == IDOK ? step_through(w, from, to, some)
                            : report(w, m, from, to);
        wr_style_end();
    }
    mem_pfree(m);
    return rc;
}
