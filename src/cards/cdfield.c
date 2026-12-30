/* cdfield.c -- fields that the user adds to his address book (CD-8). They are
 * %field lines of the file like all others, so that forms, sorting, finding and
 * CSV need nothing to know them. */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

static int known(const CdMap *m, int f)
{
    int i;

    for (i = 0; i < CF_COUNT; i++)
        if (m->f[i] == f)
            return 1;
    return 0;
}

int cd_custom(const RecSet *s, const CdMap *m, int i)
{
    int f;

    /* Those of the schema need not be the first ones. */
    for (f = 0; f < rec_field_count(s); f++)
        if (!known(m, f) && !rec_hidden(rec_field_info(s, f)) && i-- == 0)
            return f;
    return -1;
}

/* ================= finding ================= */

void cd_find_test(RecFilter *f, const RecSet *s, const char *text)
{
    const char *colon = strchr(text, ':');
    const RecField *r;
    u16 n = colon != NULL ? (u16)(colon - text) : 0;
    int i;

    for (i = 0; n > 1 && i < rec_field_count(s); i++) {
        r = rec_field_info(s, i);
        if (rec_hidden(r) || (gus_strnicmp(r->label, text, n) != 0 &&
                              gus_strnicmp(r->name, text, n) != 0))
            continue;
        for (text = colon + 1; *text == ' '; text++)
            ;
        if (*text)
            rec_filter_add(f, REC_HAS, i, text);
        else
            rec_filter_add(f, REC_EMPTY | REC_NOT, i, NULL);
        return;
    }
    rec_filter_add(f, REC_HAS, REC_ANY, text);
}

/* ================= defining fields ================= */

/* The kinds offered, in the order of STR_CD_KINDS. */
static const char *const types[] = {
    "text", "memo", "int", "date", "bool", "choice"
};
#define CHOICE 5

typedef struct Field {
    char label[32];
    char words[120];            /* of a choice, "red, green" */
    char kinds[120];            /* STR_CD_KINDS */
    int type;
    u8 fixed;                   /* the field is there: its kind stays */
    u8 drop;                    /* "Remove" was pressed */
} Field;

static void kind_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *p = ((const Field *)ctx)->kinds;
    u16 n;

    for (; row > 0 && *p; p++)
        row = (u16)(row - (*p == '|'));
    for (n = 0; p[n] && p[n] != '|' && n + 1U < size; n++)
        buf[n] = p[n];
    buf[n] = 0;
}

static int field_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Field *f = (Field *)ctx;

    if (msg == TUI_DM_INIT) {
        tui_dlg_set_text(d, ID_CD_FLD_LABEL, f->label);
        tui_dlg_list(d, ID_CD_FLD_KIND, GUS_COUNT(types), kind_row, f);
        tui_dlg_set_sel(d, ID_CD_FLD_KIND, (u16)f->type);
        tui_dlg_set_text(d, ID_CD_FLD_WORDS, f->words);
        tui_dlg_enable(d, ID_CD_FLD_KIND, !f->fixed);
        tui_dlg_enable(d, ID_CD_FLD_REMOVE, f->fixed);
    }
    if (msg == TUI_DM_INIT || msg == TUI_DM_CHANGE) {
        f->type = (int)tui_dlg_get_sel(d, ID_CD_FLD_KIND);
        tui_dlg_enable(d, ID_CD_FLD_WORDS, f->type == CHOICE);
    }
    if (msg != TUI_DM_BUTTON)
        return 0;
    if (id == ID_CD_FLD_REMOVE) {
        f->drop = 1;
        tui_dlg_end(d, IDOK);
        return 1;
    }
    if (id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_CD_FLD_LABEL, f->label, sizeof f->label);
    tui_dlg_get_text(d, ID_CD_FLD_WORDS, f->words, sizeof f->words);
    while (f->label[0] == '-' || f->label[0] == ' ')
        memmove(f->label, f->label + 1, strlen(f->label));
    if (f->label[0] && (f->type != CHOICE || f->words[0]))
        return 0;
    tui_msgbox(d->title, tui_str(f->label[0] ? STR_CD_NO_WORDS
                                 : STR_CD_NO_LABEL), TUI_MB_OK);
    return 1;
}

/* "red, green " as the argument of a choice: "red|green". What would end the
 * argument is left out. */
static void to_args(const char *words, char *buf, u16 size)
{
    u16 n = 0;

    for (; *words && n + 1U < size; words++) {
        if (*words == ',' || *words == '|' || *words == ';') {
            while (n > 0 && buf[n - 1] == ' ')
                n--;
            if (n > 0 && buf[n - 1] != '|')
                buf[n++] = '|';
        } else if (*words != '(' && *words != ')' &&
                   (*words != ' ' || (n > 0 && buf[n - 1] != '|'))) {
            buf[n++] = *words;
        }
    }
    while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '|'))
        n--;
    buf[n] = 0;
}

/* A name for the field that no other has: "x_shoesize". */
static void make_name(const RecSet *s, const char *label, char *name)
{
    u16 n = 2;
    int k;

    memcpy(name, "x_", 3);
    for (; *label && n < 12; label++)
        if (gus_isalnum((u8)*label))
            name[n++] = (char)gus_tolower((u8)*label);
    name[n] = 0;
    for (k = 2; n == 2 || rec_field(s, name) >= 0; k++) {
        gus_fmt(name + GUS_MIN(n, 12), 4, "%d", k);
        if (rec_field(s, name) < 0)
            break;
    }
}

/* Writes the definition of a field. field -1: a new one. */
static int define(CdWin *w, int field, const Field *f, const char *label)
{
    const RecSet *s = w->book->set;
    const RecField *old = field >= 0 ? rec_field_info(s, field) : NULL;
    char def[240], name[REC_NAME_MAX], args[130], type[16];

    if (old == NULL)
        make_name(s, f->label, name);
    else
        gus_strlcpy(name, old->name, sizeof name);
    args[0] = 0;
    gus_strlcpy(type, types[f->type], sizeof type);
    if (f->type == CHOICE)
        to_args(f->words, args, sizeof args);
    /* The kind of a field that is there stays, also one made by hand. */
    if (old != NULL && old->type != REC_T_CHOICE) {
        static const char *const all[] = {
            "text", "memo", "int", "date", "time", "stamp", "bool", "choice",
            "tags", "ref"
        };

        gus_strlcpy(type, all[old->type], sizeof type);
        gus_strlcpy(args, old->args, sizeof args);
    }
    gus_fmt(def, sizeof def, args[0] ? "%s %s(%s) %s" : "%s %s%s %s", name,
            type, args, label);
    return old == NULL ? rec_field_add(w->book->doc, def, 0)
        : rec_field_change(w->book->doc, field, def, 0);
}

static void edit_field(CdWin *w, int field)
{
    const RecField *r;
    char label[34];
    TuiDlg *d;
    Field *f = (Field *)mem_pcalloc(sizeof *f);
    char *p;
    int rc = GE_OK;

    d = f != NULL ? tui_dlg_create(DLG_CD_FIELD, field_proc, f) : NULL;
    if (d == NULL) {
        rc = GE_NOMEM;
    } else {
        gus_strlcpy(f->kinds, tui_str(STR_CD_KINDS), sizeof f->kinds);
        if (field >= 0) {
            r = rec_field_info(w->book->set, field);
            f->fixed = 1;
            gus_strlcpy(f->label, r->label, sizeof f->label);
            gus_strlcpy(f->words, r->args, sizeof f->words);
            for (p = f->words; *p; p++)
                if (*p == '|')
                    *p = ',';
            f->type = r->type == REC_T_MEMO ? 1 : r->type == REC_T_INT ? 2
                : r->type == REC_T_DATE ? 3 : r->type == REC_T_BOOL ? 4
                : r->type == REC_T_CHOICE ? CHOICE : 0;
        }
        if (tui_dlg_run(d) == IDOK) {
            if (f->drop)
                gus_strlcpy(label, "-", sizeof label);
            else
                label[0] = 0;
            gus_strlcat(label, f->label, sizeof label);
            rc = define(w, field, f, label);
        }
    }
    tui_dlg_free(d);
    mem_pfree(f);
    (void)rec_book_did(w->book, rc);
}

void cd_fields_dialog(CdWin *w)
{
    char text[CD_CUSTOM + 1][34];
    const char *item[CD_CUSTOM + 1];
    const char *topic = tui_help_context("cards.fields");
    int field[CD_CUSTOM + 1], n, i;

    if (doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return;
    }
    do {
        for (n = 0; n < CD_CUSTOM &&
             (field[n] = cd_custom(w->book->set, &w->map, n)) >= 0; n++) {
            gus_strlcpy(text[n], rec_field_info(w->book->set,
                                                field[n])->label,
                        sizeof text[n]);
            item[n] = text[n];
        }
        if (n < CD_CUSTOM) {
            gus_strlcpy(text[n], tui_str(STR_CD_NEW_FIELD), sizeof text[n]);
            item[n] = text[n];
            field[n++] = -1;
        }
        i = tui_pick(tui_str(STR_CD_FIELDS), item, n, 0);
        if (i >= 0)
            edit_field(w, field[i]);
    } while (i >= 0);
    tui_help_context(topic);
    rec_list_damage(&w->list);
    tui_win_invalidate(w->win, 0, 0, 0, 0);
}
