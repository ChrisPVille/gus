/* wrbook.c -- master documents (WR-31): a book is a document with paragraphs
 * of the style "chapter", each the name of a file. It is put together when it
 * is printed, exported or shown as a whole; the files stay as they are. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define STYLE "chapter"
#define CHAPTERS 100            /* in the dialog */

int wr_is_book(const TxDoc *tx)
{
    u32 pos = 0;

    return wr_para_next(tx, STYLE, &pos);
}

/* ================= putting it together ================= */

/* A chapter as the view has it. One that is open is taken as it is now. */
static int read_chapter(TxDoc **out, const char *path, int view)
{
    const WrDoc *open = wr_doc_find(path);
    WrLinkInfo info;
    TxDoc *tx;
    int rc;

    if (open != NULL)
        return wr_viewed(out, open->tx, view, 0, NULL);
    rc = wr_read_file(&tx, path, wr_format_of(path), 1);
    if (rc == GE_OK) {
        /* What cannot be read keeps its last values. */
        rc = wr_links_update(NULL, tx, path, &info);
        if (rc != GE_OK)
            tx_doc_free(tx);
    }
    if (rc != GE_OK)
        return rc;
    if (tx_sug_count(tx) == 0) {
        *out = tx;
        return GE_OK;
    }
    rc = wr_viewed(out, tx, view, 0, NULL);
    tx_doc_free(tx);
    return rc;
}

/* All of a chapter, from a new page on unless it is the first thing. */
static int add_chapter(WrBld *b, const char *path, int view, int brk)
{
    TxDoc *tx;
    u32 pos, end, len;
    int rc = read_chapter(&tx, path, view);

    if (rc != GE_OK)
        return rc;
    len = tx_len(tx->text);
    for (pos = 0; pos < len && b->rc == GE_OK; pos = end + 1) {
        end = tx_para_end(tx->text, pos);
        if (wr_para_is(tx, pos, STYLE))
            continue;           /* a book in a book is not looked into */
        wr_bld_copy(b, tx, pos, end);
        wr_bld_para(b, (u16)(wr_bld_pattr(b, tx, tx_attr(tx->text, end)) |
                             (brk ? TXP_BREAK : 0)));
        brk = 0;
    }
    tx_doc_free(tx);
    return b->rc;
}

/* Contents and index of the whole (WR-33) in place of what the files have. */
static int generate(TxDoc *tx, const char *path)
{
    GssSheet *sheet;
    int rc = wr_sheet_new(&sheet, &wr_kind, tx, "");

    if (rc == GE_OK) {
        rc = wr_generate_at(tx, sheet, path);
        gss_free(sheet);
    }
    return rc;
}

int wr_book_build(TxDoc **out, const TxDoc *master, const char *path,
                  int view, char *bad, u16 size)
{
    char name[GUS_PATH_MAX], file[GUS_PATH_MAX];
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    TxDoc *tx = NULL;
    u32 pos, end, len;
    int rc, brk = 0;

    *out = NULL;
    bad[0] = 0;
    if (b == NULL)
        return GE_NOMEM;
    rc = wr_viewed(&tx, master, view, 0, NULL);
    if (rc == GE_OK && (rc = wr_bld_begin(b)) != GE_OK)
        tx_doc_free(tx);
    if (rc != GE_OK) {
        mem_pfree(b);
        return rc;
    }
    wr_bld_props(b, tx);
    len = tx_len(tx->text);
    for (pos = 0; pos < len && rc == GE_OK && b->rc == GE_OK;
         pos = end + 1, brk = 1) {
        end = tx_para_end(tx->text, pos);
        if (!wr_para_is(tx, pos, STYLE)) {
            wr_bld_copy(b, tx, pos, end + 1);
            continue;
        }
        (void)wr_para_text(tx, pos, name, sizeof name);
        if (name[0] == 0)
            continue;
        rc = wr_rel_path(file, sizeof file, path, name);
        if (rc == GE_OK)
            rc = add_chapter(b, file, view, brk);
        if (rc != GE_OK)
            gus_strlcpy(bad, name, size);
    }
    tx_doc_free(tx);
    rc = wr_bld_end(b, rc, out);
    mem_pfree(b);
    if (rc == GE_OK && (rc = generate(*out, path)) != GE_OK) {
        tx_doc_free(*out);
        *out = NULL;
    }
    return rc;
}

int wr_out_copy(TxDoc **out, const WrDoc *d, int view, int spell,
                int (*fn)(u16 permille))
{
    char bad[OS_NAME_MAX];
    int rc;

    if (d->kind != &wr_kind || !wr_is_book(d->tx))
        return wr_viewed(out, d->tx, view, spell, fn);
    rc = wr_book_build(out, d->tx, doc_path(d->doc), view, bad, sizeof bad);
    if (rc == GE_OK || bad[0] == 0)
        return rc;
    tui_progress_end();
    wr_error(STR_WR_BK_CANNOT, bad, rc);
    return GE_CANCEL;           /* the user knows */
}

int wr_book_show(WrWin *w)
{
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc;

    if (!wr_is_book(w->d->tx)) {
        tui_status_msg(tui_str(STR_WR_BK_NONE));
        return GE_NOTFOUND;
    }
    tui_progress_begin(tui_str(STR_WR_BOOK), tui_str(STR_WR_BK_WORKING));
    rc = wr_out_copy(&tx, w->d, TXV_SHOWN, 0, tui_progress_update);
    tui_progress_end();
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, "", 0);
    if (rc == GE_CANCEL)
        return rc;
    rc = wr_show(d, rc, tui_str(STR_WR_BOOK), NULL);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_WR_BK_MADE), os_path_base(doc_path(w->d->doc)));
    return rc;
}

/* ================= the chapters ================= */

typedef struct Book {
    WrWin *w;
    u32 at[CHAPTERS];           /* where their paragraphs begin */
    u16 n;
    char open[GUS_PATH_MAX];    /* to be opened when the dialog is closed */
} Book;

static void find_chapters(Book *k)
{
    const TxDoc *tx = k->w->d->tx;
    u32 pos = 0;

    k->n = 0;
    while (k->n < CHAPTERS && wr_para_next(tx, STYLE, &pos)) {
        k->at[k->n++] = pos;
        pos = tx_para_end(tx->text, pos) + 1;
    }
}

static int chapter_path(const Book *k, u16 row, char *path, u16 size)
{
    char name[GUS_PATH_MAX];

    (void)wr_para_text(k->w->d->tx, k->at[row], name, sizeof name);
    return wr_rel_path(path, size, doc_path(k->w->d->doc), name);
}

/* "3  mill.gw     The Mill", or that the file is missing. */
static void chapter_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Book *k = (const Book *)ctx;
    char name[OS_NAME_MAX], path[GUS_PATH_MAX], title[60];
    OsStat st;

    buf[0] = 0;
    if (row >= k->n)
        return;
    (void)wr_para_text(k->w->d->tx, k->at[row], name, sizeof name);
    title[0] = 0;
    if (chapter_path(k, row, path, sizeof path) != GE_OK ||
        os_stat(path, &st) != GE_OK)
        gus_strlcpy(title, tui_str(STR_WR_BK_MISSING), sizeof title);
    else
        (void)app_title(path, title, sizeof title);
    gus_fmt(buf, size, "%2u  %-20s %s", (unsigned)row + 1, name, title);
}

static void show_chapters(TuiDlg *d, Book *k, u16 sel)
{
    const int edit = !doc_read_only(k->w->d->doc);

    find_chapters(k);
    tui_dlg_list(d, ID_WR_BK_LIST, k->n, chapter_row, k);
    if (sel >= k->n && k->n > 0)
        sel = (u16)(k->n - 1);
    tui_dlg_set_sel(d, ID_WR_BK_LIST, sel);
    tui_dlg_enable(d, IDOK, k->n > 0);
    tui_dlg_enable(d, ID_WR_BK_WHOLE, k->n > 0);
    tui_dlg_enable(d, ID_WR_BK_ADD, edit && k->n < CHAPTERS);
    tui_dlg_enable(d, ID_WR_BK_REMOVE, edit && k->n > 0);
    tui_dlg_enable(d, ID_WR_BK_UP, edit && sel > 0);
    tui_dlg_enable(d, ID_WR_BK_DOWN, edit && sel + 1 < k->n);
}

/* Inserts a chapter paragraph at pos, which begins a paragraph. */
static int put_chapter(Book *k, u32 pos, const char *name)
{
    WrBld *b = (WrBld *)mem_palloc(sizeof *b);
    TxDoc *src;
    int rc = b != NULL ? wr_bld_begin(b) : GE_NOMEM;

    if (rc == GE_OK) {
        wr_bld_str(b, name, 0);
        wr_bld_para(b, wr_bld_style(b, STYLE));
        rc = wr_bld_end(b, GE_OK, &src);
    }
    mem_pfree(b);
    if (rc != GE_OK)
        return rc;
    ed_goto(k->w->v, pos);
    rc = ed_insert_doc_fragment(k->w->v, src, 0, tx_len(src->text));
    tx_doc_free(src);
    return rc;
}

/* Behind the chapter with the bar, or in place of the empty paragraph that a
 * new document is, or at its end. */
static int add(Book *k, u16 row)
{
    char path[GUS_PATH_MAX];
    const TxStore *t = k->w->d->tx->text;
    const char *doc = doc_path(k->w->d->doc);
    u32 pos = tx_len(t);
    int rc;

    wr_doc_path_for(k->w->d, path, sizeof path, "gw");
    if (tui_file_dialog(tui_str(STR_WR_BK_ADD), path, sizeof path,
                        "gw;md;txt", TUI_FD_OPEN) != IDOK)
        return GE_CANCEL;
    if (k->n > 0)
        pos = tx_para_end(t, k->at[row]) + 1;
    if (pos < tx_len(t))
        return put_chapter(k, pos, wr_rel_name(doc, path));
    /* Text ends with a paragraph, which keeps its mark. */
    pos--;
    if (pos > 0 && tx_char(t, pos - 1) != '\n') {
        ed_goto(k->w->v, pos);
        rc = ed_replace_selection(k->w->v, (const u8 *)"\n", 1, ED_ATTR_KEEP);
        if (rc != GE_OK)
            return rc;
        ed_join_next(k->w->v);
        pos++;
    }
    return put_chapter(k, pos, wr_rel_name(doc, path));
}

static int take_out(Book *k, u16 row)
{
    const TxStore *t = k->w->d->tx->text;
    u32 end = tx_para_end(t, k->at[row]) + 1;

    /* The last mark of the text has to stay. */
    ed_select(k->w->v, k->at[row], GUS_MIN(end, tx_len(t) - 1));
    return ed_replace_selection(k->w->v, (const u8 *)"", 0, ED_ATTR_KEEP);
}

/* Exchanges a chapter with the next one; what stands between stays there. */
static int swap(Book *k, u16 row)
{
    char a[GUS_PATH_MAX], b[GUS_PATH_MAX];
    const TxDoc *tx = k->w->d->tx;
    const u32 one = k->at[row], two = k->at[row + 1];
    int rc;

    (void)wr_para_text(tx, one, a, sizeof a);
    (void)wr_para_text(tx, two, b, sizeof b);
    ed_select(k->w->v, two, two + strlen(b));
    rc = ed_replace_selection(k->w->v, (const u8 *)a, (u16)strlen(a),
                              ED_ATTR_KEEP);
    if (rc != GE_OK)
        return rc;
    ed_join_next(k->w->v);
    ed_select(k->w->v, one, one + strlen(a));
    return ed_replace_selection(k->w->v, (const u8 *)b, (u16)strlen(b),
                                ED_ATTR_KEEP);
}

static int book_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Book *k = (Book *)ctx;
    u16 row = tui_dlg_get_sel(d, ID_WR_BK_LIST);

    if (msg == TUI_DM_ACTIVATE && k->n > 0) {
        tui_dlg_end(d, IDOK);
        return 1;
    }
    if (msg == TUI_DM_CHANGE && id == ID_WR_BK_LIST) {
        tui_dlg_enable(d, ID_WR_BK_UP, row > 0 &&
                       !doc_read_only(k->w->d->doc));
        tui_dlg_enable(d, ID_WR_BK_DOWN, row + 1 < k->n &&
                       !doc_read_only(k->w->d->doc));
    }
    if (msg != TUI_DM_BUTTON)
        return 0;
    switch (id) {
    case ID_WR_BK_ADD:
        if (add(k, row) == GE_OK)
            show_chapters(d, k, (u16)(k->n > 0 ? row + 1 : 0));
        return 1;
    case ID_WR_BK_REMOVE:
        (void)take_out(k, row);
        show_chapters(d, k, row);
        return 1;
    case ID_WR_BK_UP:
        (void)swap(k, (u16)(row - 1));
        show_chapters(d, k, (u16)(row - 1));
        return 1;
    case ID_WR_BK_DOWN:
        (void)swap(k, row);
        show_chapters(d, k, (u16)(row + 1));
        return 1;
    case ID_WR_BK_WHOLE:
        tui_dlg_end(d, id);
        return 1;
    }
    return 0;
}

int wr_book_dialog(WrWin *w)
{
    Book *k;
    TuiDlg *d;
    const char *topic;
    int id = IDCANCEL, rc = GE_NOMEM;

    /* Names of files are from the place of the book. */
    if (*doc_path(w->d->doc) == 0) {
        tui_msgbox(tui_str(STR_WR_BOOK), tui_str(STR_WR_BK_SAVE), TUI_MB_OK);
        rc = wr_doc_save(w->d);
        if (rc != GE_OK)
            return rc;
        rc = GE_NOMEM;
    }
    k = (Book *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_BOOK, book_proc, k) : NULL;
    if (d != NULL) {
        k->w = w;
        show_chapters(d, k, 0);
        topic = tui_help_context("write.book");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        rc = id == IDOK ? chapter_path(k, tui_dlg_get_sel(d, ID_WR_BK_LIST),
                                       k->open, sizeof k->open) : GE_OK;
        tui_dlg_free(d);
    } else {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
    }
    if (rc == GE_OK && id == IDOK)
        rc = app_open(k->open);
    mem_pfree(k);
    return rc == GE_OK && id == ID_WR_BK_WHOLE ? wr_book_show(w) : rc;
}
