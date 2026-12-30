/* wrsetup.c -- the page setup dialog (WR-5). Everything it sets is a
 * property of the document, changed by operations as one undo step. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define SPEC_MAX 200

static const char *const papers[] = { "a4", "letter", "legal", "a5" };
#define NPAPERS 4               /* row NPAPERS: a size of its own */

static const u16 margin_id[4] = {
    ID_WR_M_TOP, ID_WR_M_BOTTOM, ID_WR_M_LEFT, ID_WR_M_RIGHT
};
static const char *const margin_key[4] = { "top", "bottom", "left", "right" };
static const u16 head_id[3] = { ID_WR_H_LEFT, ID_WR_H_MID, ID_WR_H_RIGHT };
static const u16 foot_id[3] = { ID_WR_F_LEFT, ID_WR_F_MID, ID_WR_F_RIGHT };

typedef struct Setup {
    PrPage page;                /* what the dialog says */
    char old[SPEC_MAX];         /* canonical specification before */
    char spec[SPEC_MAX];
    u8 custom;                  /* the paper has no name */
    PrPage test;                /* for the check of a margin */
} Setup;

/* Value of key in a specification as pr_page_format writes it. Returns 0
 * if it is not there. */
static int value_of(const char *spec, const char *key, char *buf, u16 size)
{
    const char *p;
    u16 n = (u16)strlen(key), k;

    for (p = spec; (p = strchr(p, ' ')) != NULL; ) {
        p++;
        if (strncmp(p, key, n) == 0 && p[n] == '=') {
            p += n + 1;
            for (k = 0; p[k] && p[k] != ' ' && k < size - 1; k++)
                buf[k] = p[k];
            buf[k] = 0;
            return 1;
        }
    }
    return 0;
}

int wr_page_word(const char *spec, const char *word)
{
    const u16 n = (u16)strlen(word);

    while (spec != NULL && *spec) {
        while (*spec == ' ')
            spec++;
        if (gus_strnicmp(spec, word, n) == 0 &&
            (spec[n] == ' ' || spec[n] == 0))
            return 1;
        while (*spec && *spec != ' ')
            spec++;
    }
    return 0;
}

static void paper_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, row < NPAPERS ? papers[row] : tui_str(STR_WR_CUSTOM),
                size);
}

static void put_page(TuiDlg *d, Setup *s)
{
    char v[24];
    u16 i, n;

    pr_page_format(&s->page, s->old, SPEC_MAX);
    s->custom = (u8)value_of(s->old, "width", v, sizeof v);
    for (i = 0; i < NPAPERS; i++) {
        n = (u16)strlen(papers[i]);
        if (!s->custom && strncmp(s->old, papers[i], n) == 0 &&
            (s->old[n] == ' ' || s->old[n] == 0))
            break;
    }
    tui_dlg_list(d, ID_WR_PAPER, (u16)(NPAPERS + s->custom), paper_row, NULL);
    tui_dlg_set_sel(d, ID_WR_PAPER, i);
    tui_dlg_set_radio(d, s->page.landscape ? ID_WR_LANDSCAPE
                                           : ID_WR_PORTRAIT);
    for (i = 0; i < 4; i++) {
        if (!value_of(s->old, margin_key[i], v, sizeof v))
            (void)value_of(s->old, "margins", v, sizeof v);
        tui_dlg_set_text(d, margin_id[i], v);
    }
    tui_dlg_set_num(d, ID_WR_FIRST, s->page.first_page);
    tui_dlg_set_check(d, ID_WR_HYPHEN, s->page.type & PR_TYPE_HYPHEN);
    tui_dlg_set_check(d, ID_WR_KERN, s->page.type & PR_TYPE_KERN);
    for (i = 0; i < 3; i++) {
        tui_dlg_set_text(d, head_id[i], s->page.header[i]);
        tui_dlg_set_text(d, foot_id[i], s->page.footer[i]);
    }
}

/* Adds " key=value" of the old specification to the new one. */
static void keep_key(Setup *s, const char *key)
{
    char v[24];
    u16 n = (u16)strlen(s->spec);

    if (value_of(s->old, key, v, sizeof v))
        gus_fmt(s->spec + n, (u16)(SPEC_MAX - n), " %s=%s", key, v);
}

/* Says what is wrong with a field and goes there. */
static int wrong(TuiDlg *d, int id, u16 msg)
{
    tui_msgbox(tui_str(STR_WR_SETUP), tui_str(msg), TUI_MB_OK);
    tui_dlg_focus(d, id);
    return 1;
}

/* Reads the controls into the specification. Returns 1, having told the
 * user, if something is wrong. */
static int get_page(TuiDlg *d, Setup *s)
{
    PrPage *test = &s->test;
    char v[24];
    i32 first;
    u16 i, n, sel = tui_dlg_get_sel(d, ID_WR_PAPER);

    gus_strlcpy(s->spec, papers[sel < NPAPERS ? sel : 0], SPEC_MAX);
    if (sel >= NPAPERS) {
        keep_key(s, "width");
        keep_key(s, "height");
    }
    if (tui_dlg_get_radio(d, ID_WR_PORTRAIT) == ID_WR_LANDSCAPE)
        gus_strlcat(s->spec, " landscape", SPEC_MAX);
    for (i = 0; i < 4; i++) {
        tui_dlg_get_text(d, margin_id[i], v, 14);
        n = (u16)strlen(v);
        while (n > 0 && v[n - 1] == ' ')
            v[--n] = 0;
        if (n > 0 && gus_isdigit((u8)v[n - 1]))
            gus_strlcat(v, "mm", sizeof v);
        n = (u16)strlen(s->spec);
        gus_fmt(s->spec + n, (u16)(SPEC_MAX - n), " %s=%s", margin_key[i], v);
        if (strchr(v, ' ') != NULL ||
            pr_page_parse(test, s->spec + n) != 0)
            return wrong(d, margin_id[i], STR_WR_BAD_MARGIN);
    }
    if (!tui_dlg_get_num(d, ID_WR_FIRST, &first) || first < 0 ||
        first > 9999)
        return wrong(d, ID_WR_FIRST, STR_WR_BAD_FIRST);
    keep_key(s, "header");
    keep_key(s, "footer");
    keep_key(s, "cpi");
    keep_key(s, "lpi");
    if (tui_dlg_get_check(d, ID_WR_HYPHEN))
        gus_strlcat(s->spec, " hyphen", SPEC_MAX);
    if (tui_dlg_get_check(d, ID_WR_KERN))
        gus_strlcat(s->spec, " kern", SPEC_MAX);
    n = (u16)strlen(s->spec);
    gus_fmt(s->spec + n, (u16)(SPEC_MAX - n), " first=%d", (int)first);
    (void)pr_page_parse(&s->page, s->spec);
    if (s->page.width - s->page.left - s->page.right < PR_INCH(1) ||
        s->page.height - s->page.top - s->page.bottom < PR_INCH(1))
        return wrong(d, ID_WR_M_TOP, STR_WR_NO_ROOM);
    for (i = 0; i < 3; i++) {
        tui_dlg_get_text(d, head_id[i], s->page.header[i],
                         sizeof s->page.header[i]);
        tui_dlg_get_text(d, foot_id[i], s->page.footer[i],
                         sizeof s->page.footer[i]);
        /* The bar separates the parts in the file. */
        if (i < 2 && strchr(s->page.header[i], '|') != NULL)
            return wrong(d, head_id[i], STR_WR_BAR);
        if (i < 2 && strchr(s->page.footer[i], '|') != NULL)
            return wrong(d, foot_id[i], STR_WR_BAR);
    }
    return 0;
}

static int setup_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    return msg == TUI_DM_BUTTON && id == IDOK && get_page(d, (Setup *)ctx);
}

/* ================= into the document ================= */

/* Sets a property unless it has this value; "" removes it. */
static int set_prop(WrDoc *d, const char *key, const char *value, int *join)
{
    static u8 op[300];
    const char *old = tx_prop_get(d->tx, key);

    if (strcmp(old != NULL ? old : "", value) == 0)
        return GE_OK;
    return wr_apply(d, op, tx_op_prop(op, sizeof op, key, value), join);
}

/* A header or footer as "left|centre|right". What a document without the
 * property has anyway is not written into it. */
static int set_parts(WrDoc *d, const char *key, char part[3][48],
                     const char *dflt, int *join)
{
    char v[150];

    gus_fmt(v, sizeof v, "%s|%s|%s", part[0], part[1], part[2]);
    if (tx_prop_get(d->tx, key) == NULL && strcmp(v, dflt) == 0)
        return GE_OK;
    return set_prop(d, key, v, join);
}

static int store(WrDoc *d, Setup *s, const char *title)
{
    int join = 0, rc = GE_OK;

    pr_page_format(&s->page, s->spec, SPEC_MAX);
    if (strcmp(s->spec, s->old) != 0)
        rc = set_prop(d, "page", s->spec, &join);
    if (rc == GE_OK)
        rc = set_parts(d, "header", s->page.header, "||", &join);
    if (rc == GE_OK)
        rc = set_parts(d, "footer", s->page.footer, "|&p|", &join);
    if (rc == GE_OK)
        rc = set_prop(d, "title", title, &join);
    doc_undo_break(d->doc);
    return rc;
}

void wr_page_setup(WrWin *w)
{
    char title[256];
    Setup *s;
    TuiDlg *d;
    const char *topic, *old;
    int id, rc = GE_NOMEM;

    if (!wr_can_edit(w))
        return;
    s = (Setup *)mem_pcalloc(sizeof *s);
    d = s != NULL ? tui_dlg_create(DLG_WR_SETUP, setup_proc, s) : NULL;
    if (d != NULL) {
        (void)gss_page_setup(w->d->tx, &s->page, NULL);
        put_page(d, s);
        old = tx_prop_get(w->d->tx, "title");
        tui_dlg_set_text(d, ID_WR_TITLE, old != NULL ? old : "");
        topic = tui_help_context("write.page");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        tui_dlg_get_text(d, ID_WR_TITLE, title, sizeof title);
        rc = id == IDOK ? store(w->d, s, title) : GE_OK;
    }
    tui_dlg_free(d);
    mem_pfree(s);
    if (rc != GE_OK)
        wr_error(STR_WR_CANNOT_SETUP, "", rc);
}
