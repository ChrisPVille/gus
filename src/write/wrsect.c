/* wrsect.c -- sections (WR-23) and pictures (WR-30): the words of their
 * paragraphs and the dialogs. A section is
 *
 *     start=here cols=2 gutter=5.0mm line=0.5pt balance=1 restart=1
 *
 * then behind TABs, each may be missing, a page setup, a header and a footer. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define NPAPERS 4

typedef struct Dlg {
    WrSect s;
    PrPage page;                /* to begin with, and to check */
    char spec[SECT_PAGE_MAX];
    char text[600];             /* the result */
} Dlg;

#ifdef GUS_FULL
static const u16 margin_id[4] = {
    ID_WR_S_TOP, ID_WR_S_BOTTOM, ID_WR_S_LEFT, ID_WR_S_RIGHT
};
static const u16 head_id[3] = { ID_WR_SH_LEFT, ID_WR_SH_MID, ID_WR_SH_RIGHT };
static const u16 foot_id[3] = { ID_WR_SF_LEFT, ID_WR_SF_MID, ID_WR_SF_RIGHT };
#endif

/* ================= words ================= */

static PrLen points(const char *words, const char *key)
{
    char v[16];
    i32 n;

    if (!tx_word_get(words, key, v, sizeof v) || (n = tx_length(v)) < 0)
        return 0;
    return (PrLen)n * 2835L / 10;
}

static int number(const char *words, const char *key, int most)
{
    char v[8];
    i32 n;

    if (!tx_word_get(words, key, v, sizeof v) || !gus_atoi(v, &n) || n < 0)
        return 0;
    return (int)GUS_MIN(n, (i32)most);
}

void wr_sect_read(const TxDoc *tx, u32 pos, WrSect *s)
{
    char words[100], v[8], *line = (char *)mem_palloc(SECT_PAGE_MAX);

    memset(s, 0, sizeof *s);
    if (line == NULL)
        return;
    (void)wr_object_part(tx, pos, 0, words, sizeof words);
    if (tx_word_get(words, "start", v, sizeof v))
        s->sec.start = (u8)(strcmp(v, "here") == 0 ? PR_SEC_HERE
                            : strcmp(v, "odd") == 0 ? PR_SEC_ODD
                            : strcmp(v, "even") == 0 ? PR_SEC_EVEN
                            : PR_SEC_PAGE);
    s->sec.cols = (u8)number(words, "cols", PR_SEC_COLS);
    s->sec.balance = (u8)number(words, "balance", 1);
    s->first = (u16)number(words, "restart", 9999);
    s->sec.restart = (u8)(s->first != 0);
    s->sec.gutter = points(words, "gutter");
    s->sec.line = points(words, "line");
    if (wr_object_part(tx, pos, 1, s->page, sizeof s->page))
        s->has_page = (u8)(s->page[0] != 0);
    if (wr_object_part(tx, pos, 2, line, SECT_PAGE_MAX)) {
        s->has_head = 1;
        gss_head_parts(s->header, line);
        if (wr_object_part(tx, pos, 3, line, SECT_PAGE_MAX))
            gss_head_parts(s->footer, line);
    }
    mem_pfree(line);
}

/* The page setup that holds at pos: that of the document and of the sections
 * before it. */
void wr_page_here(const TxDoc *tx, u32 pos, PrPage *page)
{
    WrSect *s = (WrSect *)mem_palloc(sizeof *s);
    u32 at = 0;

    (void)gss_page_setup(tx, page, NULL);
    while (s != NULL && wr_para_next(tx, "section", &at) && at < pos) {
        wr_sect_read(tx, at, s);
        if (s->has_page) {
            char (*keep)[48] = s->has_head ? NULL : page->header;

            if (keep != NULL) {         /* they go on */
                memcpy(s->header, page->header, sizeof s->header);
                memcpy(s->footer, page->footer, sizeof s->footer);
            }
            (void)pr_page_parse(page, s->page);
            s->has_head = 1;
        }
        if (s->has_head) {
            memcpy(page->header, s->header, sizeof page->header);
            memcpy(page->footer, s->footer, sizeof page->footer);
        }
        at = tx_para_end(tx->text, at) + 1;
    }
    mem_pfree(s);
}

#ifdef GUS_FULL
/* ================= the dialog of a section ================= */

static void paper_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, row == 0 ? "a4" : row == 1 ? "letter" : row == 2 ? "legal"
                : "a5", size);
}

static void start_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str(row == 0 ? STR_WR_SECT_PAGE
                             : row == 1 ? STR_WR_SECT_HERE
                             : row == 2 ? STR_WR_SECT_ODD : STR_WR_SECT_EVEN),
                size);
}

/* A length in points * 1000 as a text in millimetres. */
static void put_mm(TuiDlg *d, int id, PrLen n)
{
    char v[16];
    const u32 mm = (u32)(n * 2 + 283) / 567;    /* tenths */

    gus_fmt(v, sizeof v, "%lu.%lumm", (unsigned long)(mm / 10),
            (unsigned long)(mm % 10));
    tui_dlg_set_text(d, id, v);
}

static void enable(TuiDlg *d)
{
    const int page = tui_dlg_get_check(d, ID_WR_S_PAGE);
    const int head = tui_dlg_get_check(d, ID_WR_S_HEAD);
    int i;

    tui_dlg_enable(d, ID_WR_S_PAPER, page);
    tui_dlg_enable(d, ID_WR_S_WIDE, page);
    for (i = 0; i < 4; i++)
        tui_dlg_enable(d, margin_id[i], page);
    for (i = 0; i < 3; i++) {
        tui_dlg_enable(d, head_id[i], head);
        tui_dlg_enable(d, foot_id[i], head);
    }
    tui_dlg_enable(d, ID_WR_S_FIRST, tui_dlg_get_check(d, ID_WR_S_RESTART));
}

static void put_section(TuiDlg *d, Dlg *k)
{
    char v[SECT_PAGE_MAX], name[8];
    u16 i, n;

    tui_dlg_list(d, ID_WR_S_START, 4, start_row, NULL);
    tui_dlg_set_sel(d, ID_WR_S_START, k->s.sec.start);
    tui_dlg_set_num(d, ID_WR_S_COLS, GUS_MAX(k->s.sec.cols, 1));
    put_mm(d, ID_WR_S_GUTTER, k->s.sec.gutter ? k->s.sec.gutter : PR_PT(18));
    tui_dlg_set_check(d, ID_WR_S_LINE, k->s.sec.line != 0);
    tui_dlg_set_check(d, ID_WR_S_BALANCE, k->s.sec.balance);
    tui_dlg_set_check(d, ID_WR_S_RESTART, k->s.first != 0);
    tui_dlg_set_num(d, ID_WR_S_FIRST, GUS_MAX(k->s.first, 1));
    tui_dlg_set_check(d, ID_WR_S_PAGE, k->s.has_page);
    tui_dlg_set_check(d, ID_WR_S_HEAD, k->s.has_head);
    tui_dlg_list(d, ID_WR_S_PAPER, NPAPERS, paper_row, NULL);
    pr_page_format(&k->page, v, sizeof v);
    for (i = NPAPERS - 1; i > 0; i--) {
        paper_row(NULL, i, name, sizeof name);
        n = (u16)strlen(name);
        if (strncmp(v, name, n) == 0 && (v[n] == 0 || v[n] == ' '))
            break;
    }
    tui_dlg_set_sel(d, ID_WR_S_PAPER, i);
    tui_dlg_set_check(d, ID_WR_S_WIDE, k->page.landscape);
    put_mm(d, ID_WR_S_TOP, k->page.top);
    put_mm(d, ID_WR_S_BOTTOM, k->page.bottom);
    put_mm(d, ID_WR_S_LEFT, k->page.left);
    put_mm(d, ID_WR_S_RIGHT, k->page.right);
    for (i = 0; i < 3; i++) {
        tui_dlg_set_text(d, head_id[i], k->s.has_head ? k->s.header[i]
                                                      : k->page.header[i]);
        tui_dlg_set_text(d, foot_id[i], k->s.has_head ? k->s.footer[i]
                                                      : k->page.footer[i]);
    }
    enable(d);
}

static int wrong(TuiDlg *d, int id, u16 msg)
{
    tui_msgbox(tui_str(STR_WR_SECTION), tui_str(msg), TUI_MB_OK);
    tui_dlg_focus(d, id);
    return 1;
}

/* The page setup that the controls describe. Returns 1 if one is wrong. */
static int get_paper(TuiDlg *d, Dlg *k)
{
    char v[16];
    u16 i, n;

    paper_row(NULL, tui_dlg_get_sel(d, ID_WR_S_PAPER), k->spec,
              sizeof k->spec);
    if (tui_dlg_get_check(d, ID_WR_S_WIDE))
        gus_strlcat(k->spec, " landscape", sizeof k->spec);
    for (i = 0; i < 4; i++) {
        tui_dlg_get_text(d, margin_id[i], v, 14);
        n = (u16)strlen(v);
        if (n > 0 && gus_isdigit((u8)v[n - 1]))
            gus_strlcat(v, "mm", sizeof v);
        if (tx_length(v) < 0)
            return wrong(d, margin_id[i], STR_WR_BAD_MARGIN);
        n = (u16)strlen(k->spec);
        gus_fmt(k->spec + n, (u16)(sizeof k->spec - n), " %s=%s",
                i == 0 ? "top" : i == 1 ? "bottom" : i == 2 ? "left" : "right",
                v);
    }
    (void)pr_page_parse(&k->page, k->spec);
    if (k->page.width - k->page.left - k->page.right < PR_INCH(1) ||
        k->page.height - k->page.top - k->page.bottom < PR_INCH(1))
        return wrong(d, ID_WR_S_TOP, STR_WR_NO_ROOM);
    return 0;
}

static u16 add_parts(TuiDlg *d, char *s, u16 size, const u16 *id)
{
    char part[48];
    char *p;
    u16 n = (u16)strlen(s);
    int i;

    for (i = 0; i < 3; i++) {
        tui_dlg_get_text(d, id[i], part, sizeof part);
        for (p = part; *p; p++)
            if (*p == '\t' || (*p == '|' && i < 2))
                *p = ' ';
        n = (u16)(n + gus_fmt(s + n, (u16)(size - n), "%s%s",
                              i == 0 ? "\t" : "|", part));
    }
    return n;
}

/* Makes the text of the object. Returns 1, having told the user, if something
 * is wrong. */
static int get_section(TuiDlg *d, Dlg *k)
{
    char v[16];
    const u16 start = tui_dlg_get_sel(d, ID_WR_S_START);
    const int page = tui_dlg_get_check(d, ID_WR_S_PAGE);
    const int head = tui_dlg_get_check(d, ID_WR_S_HEAD);
    i32 cols, first;
    u16 n;

    if (!tui_dlg_get_num(d, ID_WR_S_COLS, &cols) || cols < 1 ||
        cols > PR_SEC_COLS)
        return wrong(d, ID_WR_S_COLS, STR_WR_BAD_COLS);
    if (!tui_dlg_get_num(d, ID_WR_S_FIRST, &first) || first < 1 ||
        first > 9999)
        return wrong(d, ID_WR_S_FIRST, STR_WR_BAD_FIRST);
    n = gus_fmt(k->text, sizeof k->text, "start=%s", start == 0 ? "page"
                : start == 1 ? "here" : start == 2 ? "odd" : "even");
    if (cols > 1) {
        tui_dlg_get_text(d, ID_WR_S_GUTTER, v, 14);
        if (*v && gus_isdigit((u8)v[strlen(v) - 1]))
            gus_strlcat(v, "mm", sizeof v);
        if (tx_length(v) < 0)
            return wrong(d, ID_WR_S_GUTTER, STR_WR_BAD_MARGIN);
        n = (u16)(n + gus_fmt(k->text + n, (u16)(sizeof k->text - n),
                              " cols=%d gutter=%s%s%s", (int)cols, v,
                              tui_dlg_get_check(d, ID_WR_S_LINE)
                              ? " line=0.5mm" : "",
                              tui_dlg_get_check(d, ID_WR_S_BALANCE)
                              ? " balance=1" : ""));
    }
    if (tui_dlg_get_check(d, ID_WR_S_RESTART))
        n = (u16)(n + gus_fmt(k->text + n, (u16)(sizeof k->text - n),
                              " restart=%d", (int)first));
    if (page && get_paper(d, k))
        return 1;
    if (page || head)
        gus_fmt(k->text + n, (u16)(sizeof k->text - n), "\t%s",
                page ? k->spec : "");
    if (head) {
        (void)add_parts(d, k->text, sizeof k->text, head_id);
        (void)add_parts(d, k->text, sizeof k->text, foot_id);
    }
    return 0;
}

static int section_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    if (msg == TUI_DM_CHANGE)
        enable(d);
    return msg == TUI_DM_BUTTON && id == IDOK && get_section(d, (Dlg *)ctx);
}

void wr_section_dialog(WrWin *w, u32 pos, int is_new)
{
    Dlg *k;
    TuiDlg *d;
    const char *topic;
    int rc = GE_NOMEM, id;

    if (!wr_can_edit(w))
        return;
    k = (Dlg *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_SECTION, section_proc, k) : NULL;
    if (d != NULL) {
        if (!is_new)
            wr_sect_read(w->d->tx, pos, &k->s);
        wr_page_here(w->d->tx, is_new ? ed_pos(w->v)
                     : tx_para_end(w->d->tx->text, pos) + 1, &k->page);
        put_section(d, k);
        topic = tui_help_context("write.sections");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        rc = id != IDOK ? GE_OK
           : is_new ? ed_put_object(w->v, "section", k->text)
           : ed_set_object(w->v, pos, k->text);
    }
    tui_dlg_free(d);
    mem_pfree(k);
    if (rc == GE_NOMEM)
        tui_error(tui_str(STR_WR_CANNOT_SETUP), rc);
}

/* ================= pictures ================= */

typedef struct Pic {
    char path[GUS_PATH_MAX];
    char text[GUS_PATH_MAX + 60];
    const char *doc;
} Pic;

/* Size of the file's own, to begin with. */
static void own_size(TuiDlg *d, Pic *k)
{
    char full[GUS_PATH_MAX];
    PrEps e;

    if (wr_rel_path(full, sizeof full, k->doc, k->path) != GE_OK ||
        pr_eps_info(full, &e) != GE_OK)
        return;
    put_mm(d, ID_WR_I_WIDTH, e.x1 - e.x0);
    put_mm(d, ID_WR_I_HEIGHT, e.y1 - e.y0);
}

static int get_image(TuiDlg *d, Pic *k)
{
    char w[16], h[16], full[GUS_PATH_MAX];
    PrEps e;

    tui_dlg_get_text(d, ID_WR_I_FILE, k->path, sizeof k->path);
    tui_dlg_get_text(d, ID_WR_I_WIDTH, w, 14);
    tui_dlg_get_text(d, ID_WR_I_HEIGHT, h, 14);
    if (k->path[0] == 0 || strchr(k->path, '\t') != NULL) {
        tui_msgbox(tui_str(STR_WR_IMAGE), tui_str(STR_WR_NO_IMAGE), TUI_MB_OK);
        tui_dlg_focus(d, ID_WR_I_FILE);
        return 1;
    }
    if (*w && gus_isdigit((u8)w[strlen(w) - 1]))
        gus_strlcat(w, "mm", sizeof w);
    if (*h && gus_isdigit((u8)h[strlen(h) - 1]))
        gus_strlcat(h, "mm", sizeof h);
    if ((*w && tx_length(w) < 1) || (*h && tx_length(h) < 1)) {
        tui_msgbox(tui_str(STR_WR_IMAGE), tui_str(STR_WR_BAD_MARGIN),
                   TUI_MB_OK);
        tui_dlg_focus(d, *w && tx_length(w) < 1 ? ID_WR_I_WIDTH
                                                : ID_WR_I_HEIGHT);
        return 1;
    }
    if (wr_rel_path(full, sizeof full, k->doc, k->path) != GE_OK ||
        pr_eps_info(full, &e) != GE_OK) {
        if (tui_msgbox(tui_str(STR_WR_IMAGE), tui_str(STR_WR_BAD_IMAGE),
                       TUI_MB_YESNO) != IDYES) {
            tui_dlg_focus(d, ID_WR_I_FILE);
            return 1;
        }
    }
    gus_fmt(k->text, sizeof k->text, "%s%s%s%s%s\t%s", *w ? "w=" : "", w,
            *w && *h ? " " : "", *h ? "h=" : "", h, k->path);
    return 0;
}

static int image_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Pic *k = (Pic *)ctx;

    if (msg == TUI_DM_BUTTON && id == ID_WR_I_BROWSE) {
        char path[GUS_PATH_MAX];

        if (wr_rel_path(path, sizeof path, k->doc, "") != GE_OK)
            path[0] = 0;
        if (tui_file_dialog(tui_str(STR_WR_IMAGE), path, sizeof path, "eps;ps",
                            TUI_FD_OPEN) == IDOK) {
            gus_strlcpy(k->path, wr_rel_name(k->doc, path), sizeof k->path);
            tui_dlg_set_text(d, ID_WR_I_FILE, k->path);
            own_size(d, k);
        }
        return 1;
    }
    return msg == TUI_DM_BUTTON && id == IDOK && get_image(d, k);
}

void wr_image_dialog(WrWin *w, u32 pos, int is_new)
{
    char words[80], v[16];
    Pic *k;
    TuiDlg *d;
    const char *topic;
    int rc = GE_NOMEM, id;

    if (!wr_can_edit(w))
        return;
    k = (Pic *)mem_pcalloc(sizeof *k);
    d = k != NULL ? tui_dlg_create(DLG_WR_IMAGE, image_proc, k) : NULL;
    if (d != NULL) {
        k->doc = doc_path(w->d->doc);
        if (!is_new) {
            (void)wr_object_part(w->d->tx, pos, 0, words, sizeof words);
            (void)wr_object_part(w->d->tx, pos, 1, k->path, sizeof k->path);
            tui_dlg_set_text(d, ID_WR_I_FILE, k->path);
            if (tx_word_get(words, "w", v, sizeof v))
                tui_dlg_set_text(d, ID_WR_I_WIDTH, v);
            if (tx_word_get(words, "h", v, sizeof v))
                tui_dlg_set_text(d, ID_WR_I_HEIGHT, v);
        }
        topic = tui_help_context("write.images");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        rc = id != IDOK ? GE_OK
           : is_new ? ed_put_object(w->v, "image", k->text)
           : ed_set_object(w->v, pos, k->text);
    }
    tui_dlg_free(d);
    mem_pfree(k);
    if (rc == GE_NOMEM)
        tui_error(tui_str(STR_WR_CANNOT_SETUP), rc);
}
#endif
