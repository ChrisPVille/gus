/* wrthes.c -- the dialog of the thesaurus (WR-28). */
#include "wr_int.h"
#include "gusthes.h"
#include "gusres.h"
#include <string.h>

typedef struct Look {
    char word[TH_WORD_MAX + 1];     /* in the field */
    char found[TH_WORD_MAX + 1];    /* what the senses are of */
    ThSense s[TH_SENSES];
    int n;
    u16 sense;                      /* the one that is shown */
    u8 capital, all;                /* how the word in the text begins, or it
                                     * is all in capitals */
} Look;

static int is_letter(int c)
{
    return gus_isalpha((u8)c) || c >= 0xC0 || c == '\'';
}

/* The word at the cursor or in front of it, or what is selected if it is
 * short. 0: there is none. */
static int word_at(const WrWin *w, u32 *from, u32 *to)
{
    const TxStore *t = w->d->tx->text;
    u32 a, b;

    if (ed_get_selection(w->v, from, to))
        return *to - *from <= TH_WORD_MAX &&
               tx_para_end(t, *from) >= *to;
    a = b = ed_pos(w->v);
    while (a > 0 && is_letter(tx_char(t, a - 1)))
        a--;
    while (is_letter(tx_char(t, b)))
        b++;
    *from = a;
    *to = b;
    return b > a && b - a <= TH_WORD_MAX;
}

/* ================= the lists ================= */

/* "noun  garden, plot, yard" */
static void sense_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Look *k = (const Look *)ctx;
    char item[TH_WORD_MAX + 1];
    u16 i;
    u8 kind;

    buf[0] = 0;
    if ((int)row >= k->n)
        return;
    gus_strlcpy(buf, tui_str((u16)(STR_WR_TH_NONE + k->s[row].pos)), size);
    for (i = 0; i < 3 && th_item(&k->s[row], i, item, &kind); i++) {
        gus_strlcat(buf, i > 0 ? ", " : " ", size);
        gus_strlcat(buf, item, size);
    }
}

static void item_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Look *k = (const Look *)ctx;
    char item[TH_WORD_MAX + 1];
    u8 kind;

    buf[0] = 0;
    if ((int)k->sense >= k->n || !th_item(&k->s[k->sense], row, item, &kind))
        return;
    if (kind == TH_SAME)
        gus_strlcpy(buf, item, size);
    else
        gus_fmt(buf, size, "%s %s", item,
                tui_str((u16)(STR_WR_TH_OPPOSITE + kind - TH_OPPOSITE)));
}

/* What the bar is on goes into the field, with capitals as in the text. */
static void take_item(TuiDlg *d, const Look *k)
{
    char item[TH_WORD_MAX + 1];
    u8 kind;
    u16 i;

    if ((int)k->sense >= k->n ||
        !th_item(&k->s[k->sense], tui_dlg_get_sel(d, ID_WR_TH_WORDS), item,
                 &kind))
        return;
    for (i = 0; item[i] && (k->all || (k->capital && i == 0)); i++)
        item[i] = (char)gus_toupper((u8)item[i]);
    tui_dlg_set_text(d, ID_WR_TH_TO, item);
}

static void show_sense(TuiDlg *d, Look *k, u16 sense)
{
    k->sense = sense;
    tui_dlg_list(d, ID_WR_TH_WORDS, (u16)((int)sense < k->n
                 ? k->s[sense].n : 0), item_row, k);
}

static void look_up(TuiDlg *d, Look *k)
{
    char what[80];

    k->n = th_find(k->word, k->found, k->s, TH_SENSES);
    if (k->n < 0) {
        tui_error(tui_str(STR_WR_TH_CANNOT), k->n);
        k->n = 0;
    }
    if (k->n > 0)
        gus_fmt(what, sizeof what, tui_str(STR_WR_TH_FOUND), k->found);
    else
        gus_fmt(what, sizeof what, tui_str(STR_WR_TH_UNKNOWN), k->word);
    tui_dlg_set_text(d, ID_WR_TH_WHAT, what);
    tui_dlg_list(d, ID_WR_TH_SENSES, (u16)k->n, sense_row, k);
    show_sense(d, k, 0);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Look *k = (Look *)ctx;

    if (msg == TUI_DM_CHANGE && id == ID_WR_TH_SENSES) {
        show_sense(d, k, tui_dlg_get_sel(d, ID_WR_TH_SENSES));
    } else if (msg == TUI_DM_CHANGE && id == ID_WR_TH_WORDS) {
        take_item(d, k);
    } else if (msg == TUI_DM_ACTIVATE && id == ID_WR_TH_SENSES) {
        tui_dlg_focus(d, ID_WR_TH_WORDS);
        take_item(d, k);
        return 1;
    } else if (msg == TUI_DM_ACTIVATE && id == ID_WR_TH_WORDS) {
        take_item(d, k);
        tui_dlg_end(d, IDOK);
        return 1;
    } else if (msg == TUI_DM_BUTTON && id == ID_WR_TH_LOOKUP) {
        tui_dlg_get_text(d, ID_WR_TH_TO, k->word, sizeof k->word);
        look_up(d, k);
        tui_dlg_focus(d, ID_WR_TH_SENSES);
        return 1;
    }
    return 0;
}

/* ================= the command ================= */

static int ask(Look *k, int edit)
{
    TuiDlg *d = tui_dlg_create(DLG_WR_THES, proc, k);
    const char *topic;
    int id;

    if (d == NULL)
        return GE_NOMEM;
    look_up(d, k);
    tui_dlg_set_text(d, ID_WR_TH_TO, k->word);
    tui_dlg_enable(d, IDOK, edit);
    if (k->n > 0)
        tui_dlg_focus(d, ID_WR_TH_SENSES);
    topic = tui_help_context("write.thesaurus");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_WR_TH_TO, k->word, sizeof k->word);
    tui_dlg_free(d);
    return id == IDOK ? GE_OK : GE_CANCEL;
}

int wr_thesaurus(WrWin *w)
{
    Look *k;
    char old[TH_WORD_MAX + 1];
    u32 from, to;
    int rc = th_open("english", NULL), some;

    if (rc != GE_OK) {
        if (rc == GE_NOTFOUND)
            tui_msgbox(tui_str(STR_WR_THES), tui_str(STR_WR_TH_NOFILE),
                       TUI_MB_OK);
        else
            tui_error(tui_str(STR_WR_TH_CANNOT), rc);
        return rc;
    }
    k = (Look *)mem_pcalloc(sizeof *k);
    if (k != NULL) {
        some = word_at(w, &from, &to);
        if (some)
            k->word[tx_read(w->d->tx->text, from, (u8 *)k->word,
                            (u16)(to - from))] = 0;
        strcpy(old, k->word);
        k->capital = (u8)(gus_isupper((u8)old[0]) != 0);
        k->all = (u8)(k->capital && gus_isupper((u8)old[1]));
        rc = ask(k, !doc_read_only(w->d->doc));
        if (rc == GE_OK && k->word[0] != 0 && strcmp(old, k->word) != 0) {
            if (some)
                ed_select(w->v, from, to);
            rc = ed_replace_selection(w->v, (const u8 *)k->word,
                                      (u16)strlen(k->word), ED_ATTR_KEEP);
        }
        mem_pfree(k);
    } else {
        rc = GE_NOMEM;
        tui_error(tui_str(STR_WR_CANNOT_ASK), rc);
    }
    th_close();
    return rc;
}
