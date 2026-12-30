/* wrlinku.c -- the commands for tables and charts from a workbook (WR-27). */
#include "wr_int.h"
#include "guschart.h"
#include "gusres.h"
#include <string.h>

static const char *const kinds[] = { "bar", "line", "scatter", "pie" };

typedef struct Ask {
    WrWin *w;
    u32 at;                     /* the link at the cursor, */
    int kind;                   /* WR_LINK_*, 0: none */
    WrCells *cells;             /* the workbook in the field */
    char file[GUS_PATH_MAX];
    char sheet[40], range[80], title[64], chart[12];
    char words[WR_CHART_MAX];
} Ask;

/* ================= refreshing ================= */

static int refresh(WrDoc *d, WrLinkInfo *info)
{
    int rc;

    if (doc_read_only(d->doc) || d->kind != &wr_kind ||
        !wr_has_links(d->tx)) {
        memset(info, 0, sizeof *info);
        return GE_OK;
    }
    rc = wr_links_update(d, d->tx, doc_path(d->doc), info);
    tui_update();
    if (rc != GE_OK)
        tui_error(tui_str(STR_WR_LINK), rc);
    else if (info->failed)
        tui_msgboxf(tui_str(STR_WR_LINK), TUI_MB_OK, tui_str(STR_WR_L_FAILED),
                    (unsigned)info->failed, (unsigned)info->links, info->bad,
                    wr_reason(info->rc));
    return rc;
}

void wr_links_opened(WrDoc *d)
{
    WrLinkInfo info;

    (void)refresh(d, &info);
}

int wr_links_refresh(WrWin *w)
{
    WrLinkInfo info;
    int rc;

    if (!wr_can_edit(w))
        return GE_PERM;
    rc = refresh(w->d, &info);
    if (rc == GE_OK && info.links == 0)
        tui_status_msg(tui_str(STR_WR_L_NONE));
    else if (rc == GE_OK && info.failed == 0)
        tui_status_msgf(tui_str(STR_WR_L_DONE), (unsigned)info.links,
                        (unsigned)info.changed);
    return rc;
}

/* ================= the link at the cursor ================= */

static void find_link(Ask *k)
{
    const TxDoc *tx = k->w->d->tx;
    TxTable t;
    u32 pos = tx_para_start(tx->text, ed_pos(k->w->v));
    char *words = k->words;

    if (tx_table_at(tx, pos, &t))
        pos = t.def;
    k->kind = wr_link_file(tx, pos, k->file, sizeof k->file);
    if (k->kind == 0)
        return;
    k->at = pos;
    (void)wr_para_text(tx, pos, words, sizeof k->words);
    if (k->kind == WR_LINK_TABLE) {
        (void)wr_word_get(words, "sheet", k->sheet, sizeof k->sheet);
        (void)wr_word_get(words, "range", k->range, sizeof k->range);
        return;
    }
    (void)wr_chart_word(words + 6, "sheet", k->sheet, sizeof k->sheet);
    (void)wr_chart_word(words + 6, "range", k->range, sizeof k->range);
    (void)wr_chart_word(words + 6, "title", k->title, sizeof k->title);
    (void)wr_chart_word(words + 6, "kind", k->chart, sizeof k->chart);
}

/* ================= writing it ================= */

static int copy_look(Ask *k, char *buf, u16 size)
{
    static const char *const ours[] = {
        "link", "sheet", "range", "kind", "title", "labels", "names", "x"
    };
    const char *s = k->words + 6;
    char key[16], val[CH_TEXT];
    u16 i;
    int rc;

    /* Words that the dialog does not ask for stay: scale, axis titles. The
     * numbers are read again. */
    while (k->kind == WR_LINK_CHART &&
           (rc = ch_next(&s, key, sizeof key, val, sizeof val)) != 0) {
        if (rc < 0 && rc != GE_TOOBIG)
            break;
        for (i = 0; i < GUS_COUNT(ours) && strcmp(ours[i], key) != 0; i++)
            ;
        if (rc == 1 && i == GUS_COUNT(ours) &&
            !(key[0] == 'v' && gus_isdigit((u8)key[1])) &&
            ch_put(buf, size, key, val) != GE_OK)
            return GE_TOOBIG;
    }
    return GE_OK;
}

static int chart_words(Ask *k, const char *file, char *buf, u16 size)
{
    int rc;

    strcpy(buf, "chart");
    rc = ch_put(buf, size, "link", file);
    if (rc == GE_OK && k->sheet[0])
        rc = ch_put(buf, size, "sheet", k->sheet);
    if (rc == GE_OK)
        rc = ch_put(buf, size, "range", k->range);
    if (rc == GE_OK)
        rc = ch_put(buf, size, "kind", k->chart);
    if (rc == GE_OK && k->title[0])
        rc = ch_put(buf, size, "title", k->title);
    return rc == GE_OK ? copy_look(k, buf, size) : rc;
}

static int table_words(Ask *k, const char *file, char *buf, u16 size)
{
    buf[0] = 0;
    if (k->kind == WR_LINK_TABLE)       /* widths and rules stay */
        gus_strlcpy(buf, k->words, size);
    return wr_word_set(buf, size, "link", file) &&
           wr_word_set(buf, size, "range", k->range) &&
           (k->sheet[0] ? wr_word_set(buf, size, "sheet", k->sheet)
                        : (tx_word_set(buf, size, "sheet", NULL), 1))
        ? GE_OK : GE_TOOBIG;
}

/* Puts the new words in place of those at k->at: as operations, because the
 * editor protects the text of an object. */
static int change(Ask *k, const char *words)
{
    const u32 end = tx_para_end(k->w->d->tx->text, k->at);
    const u16 n = (u16)strlen(words);
    u8 *op = (u8 *)mem_palloc(WR_CHART_MAX + 100);
    int join = 0, rc = GE_OK;

    if (op == NULL)
        return GE_NOMEM;
    if (end > k->at)
        rc = wr_apply(k->w->d, op, tx_op_delete(op, WR_CHART_MAX + 100, k->at,
                                                end - k->at), &join);
    if (rc == GE_OK)
        rc = wr_apply(k->w->d, op, tx_op_insert(op, WR_CHART_MAX + 100, k->at,
                                                (const u8 *)words, n, 0),
                      &join);
    mem_pfree(op);
    ed_goto(k->w->v, k->at);
    return rc;
}

/* A new one behind the paragraph with the cursor. */
static int insert(Ask *k, const char *words, int table)
{
    const TxStore *t = k->w->d->tx->text;
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    TxDoc *src;
    TxTable at;
    u32 pos = ed_pos(k->w->v), end;
    int rc = b != NULL ? wr_bld_begin(b) : GE_NOMEM;

    if (rc != GE_OK) {
        mem_pfree(b);
        return rc;
    }
    /* Behind a table, not in it. */
    end = tx_table_at(k->w->d->tx, pos, &at) ? at.to
                                             : tx_para_end(t, pos) + 1;
    wr_bld_str(b, words, 0);
    wr_bld_para(b, wr_bld_style(b, table ? "table" : WR_OBJECT));
    if (table) {                /* the refresh fills it */
        wr_bld_cell(b, 0);
        wr_bld_para(b, TXS_TH);
    }
    wr_bld_para(b, TXS_P);      /* where the user goes on */
    rc = wr_bld_end(b, GE_OK, &src);
    mem_pfree(b);
    if (rc != GE_OK)
        return rc;
    if (end >= tx_len(t)) {     /* there is nothing behind it */
        ed_goto(k->w->v, tx_len(t) - 1);
        rc = ed_replace_selection(k->w->v, (const u8 *)"\n", 1,
                                  ED_ATTR_KEEP);
        ed_join_next(k->w->v);
        end = tx_len(t) - 1;
    }
    if (rc == GE_OK) {
        ed_goto(k->w->v, end);
        /* Without the mark of the last paragraph if one is there. */
        rc = ed_insert_doc_fragment(k->w->v, src, 0, tx_len(src->text));
        k->at = end;
    }
    tx_doc_free(src);
    return rc;
}

static int write_link(Ask *k, int table)
{
    char *words = (char *)mem_palloc(WR_CHART_MAX);
    const char *file = wr_rel_name(doc_path(k->w->d->doc), k->file);
    WrLinkInfo info;
    int rc = GE_NOMEM;

    if (words != NULL)
        rc = table ? table_words(k, file, words, WR_CHART_MAX)
                   : chart_words(k, file, words, WR_CHART_MAX);
    if (rc == GE_OK)
        rc = k->kind == (table ? WR_LINK_TABLE : WR_LINK_CHART)
            ? change(k, words) : insert(k, words, table);
    mem_pfree(words);
    if (rc == GE_OK)
        rc = refresh(k->w->d, &info);
    return rc;
}

/* ================= the dialog ================= */

static void sheet_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Ask *k = (const Ask *)ctx;
    const char *s = row > 0 && k->cells != NULL
        ? wr_cells_sheet(k->cells, (u16)(row - 1)) : NULL;

    gus_strlcpy(buf, row == 0 ? tui_str(STR_WR_L_FIRST) : s != NULL ? s : "",
                size);
}

static void kind_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, row < GUS_COUNT(kinds) ? kinds[row] : "", size);
}

/* Reads the workbook in the field; its sheets go into the list. */
static int take_file(TuiDlg *d, Ask *k, int quiet)
{
    char path[GUS_PATH_MAX], name[GUS_PATH_MAX];
    const char *s;
    u16 n, sel = 0;
    int rc;

    wr_cells_close(k->cells);
    k->cells = NULL;
    tui_dlg_get_text(d, ID_WR_L_FILE, name, sizeof name);
    if (name[0] == 0) {
        if (!quiet)
            tui_msgbox(tui_str(STR_WR_LINK), tui_str(STR_WR_L_NOFILE),
                       TUI_MB_OK);
        return 0;
    }
    rc = wr_rel_path(path, sizeof path, doc_path(k->w->d->doc), name);
    if (rc == GE_OK)
        rc = wr_cells_open(&k->cells, path);
    if (rc != GE_OK) {
        if (!quiet)
            wr_error(STR_WR_L_CANNOT, os_path_base(name), rc);
        return 0;
    }
    gus_strlcpy(k->file, path, sizeof k->file);
    for (n = 0; (s = wr_cells_sheet(k->cells, n)) != NULL; n++)
        if (gus_stricmp(s, k->sheet) == 0)
            sel = (u16)(n + 1);
    tui_dlg_list(d, ID_WR_L_SHEET, (u16)(n + 1), sheet_row, k);
    tui_dlg_set_sel(d, ID_WR_L_SHEET, sel);
    return 1;
}

static void browse(TuiDlg *d, Ask *k)
{
    char path[GUS_PATH_MAX];

    wr_doc_path_for(k->w->d, path, sizeof path, "gc");
    if (tui_file_dialog(tui_str(STR_WR_LINK), path, sizeof path, "gc",
                        TUI_FD_OPEN) != IDOK)
        return;
    k->sheet[0] = 0;
    tui_dlg_set_text(d, ID_WR_L_FILE,
                     wr_rel_name(doc_path(k->w->d->doc), path));
    if (take_file(d, k, 0))
        tui_dlg_focus(d, ID_WR_L_RANGE);
}

/* Everything the dialog has, if it is possible. */
static int take(TuiDlg *d, Ask *k)
{
    u16 row, rows, cols;

    row = tui_dlg_get_sel(d, ID_WR_L_SHEET);
    if (row > 0 && k->cells != NULL)
        gus_strlcpy(k->sheet, wr_cells_sheet(k->cells, (u16)(row - 1)),
                    sizeof k->sheet);
    else
        k->sheet[0] = 0;
    if (!take_file(d, k, 0))
        return 0;
    tui_dlg_get_text(d, ID_WR_L_RANGE, k->range, sizeof k->range);
    tui_dlg_get_text(d, ID_WR_L_TITLE, k->title, sizeof k->title);
    gus_strlcpy(k->chart, kinds[GUS_MIN(tui_dlg_get_sel(d, ID_WR_L_KIND),
                                        GUS_COUNT(kinds) - 1)],
                sizeof k->chart);
    if (wr_cells_range(k->cells, k->sheet, k->range, &rows, &cols) !=
        GE_OK) {
        tui_msgbox(tui_str(STR_WR_LINK), tui_str(STR_WR_L_NORANGE),
                   TUI_MB_OK);
        tui_dlg_focus(d, ID_WR_L_RANGE);
        return 0;
    }
    return 1;
}

static int link_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Ask *k = (Ask *)ctx;

    if (msg == TUI_DM_CHANGE && (id == ID_WR_L_KIND || id == ID_WR_L_TITLE))
        tui_dlg_set_radio(d, ID_WR_L_CHART);
    if (msg != TUI_DM_BUTTON || id == IDCANCEL)
        return 0;
    if (id == ID_WR_L_BROWSE) {
        browse(d, k);
        return 1;
    }
    return !take(d, k);
}

/* Fills in what the link at the cursor says, or nothing. */
static void show(TuiDlg *d, Ask *k)
{
    u16 i;

    tui_dlg_list(d, ID_WR_L_KIND, GUS_COUNT(kinds), kind_row, NULL);
    for (i = 0; i < GUS_COUNT(kinds); i++)
        if (strcmp(kinds[i], k->chart) == 0)
            tui_dlg_set_sel(d, ID_WR_L_KIND, i);
    tui_dlg_list(d, ID_WR_L_SHEET, 1, sheet_row, k);
    tui_dlg_set_text(d, ID_WR_L_RANGE, k->range);
    tui_dlg_set_text(d, ID_WR_L_TITLE, k->title);
    tui_dlg_set_radio(d, k->kind == WR_LINK_CHART ? ID_WR_L_CHART
                                                  : ID_WR_L_TABLE);
    if (k->kind != 0) {
        tui_dlg_set_text(d, ID_WR_L_FILE, k->file);
        (void)take_file(d, k, 1);
    }
}

int wr_link_dialog(WrWin *w)
{
    Ask *k;
    TuiDlg *d;
    const char *topic;
    int id = IDCANCEL, table = 1, rc = GE_CANCEL;

    if (!wr_can_edit(w))
        return GE_PERM;
    k = (Ask *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_LINK, link_proc, k) : NULL;
    if (d != NULL) {
        k->w = w;
        find_link(k);
        show(d, k);
        topic = tui_help_context("write.links");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        table = tui_dlg_get_radio(d, ID_WR_L_TABLE) == ID_WR_L_TABLE;
        tui_dlg_free(d);
        wr_cells_close(k->cells);
    } else {
        rc = GE_NOMEM;
    }
    if (id == IDOK)
        rc = write_link(k, table);
    mem_pfree(k);
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_WR_LINK), rc);
    return rc;
}
