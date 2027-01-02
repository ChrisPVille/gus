/* cadlg.c -- the dialogs of Calc: find and replace, go to, number formats,
 * column width, sorting, names, sheets, page setup, printing. */
#include "guschar.h"
#include "ca_ui.h"
#include "ca_rule.h"
#include "gusres.h"

/* Runs a dialog with its page of help. */
int ca_dlg_run(TuiDlg *d, const char *topic)
{
    const char *was = tui_help_context(topic);
    int id = tui_dlg_run(d);

    tui_help_context(was);
    return id;
}

TuiDlg *ca_dlg_make(u16 res, TuiDlgProc proc, void *ctx)
{
    TuiDlg *d = tui_dlg_create(res, proc, ctx);

    if (d == NULL)
        tui_error(tui_str(STR_CA_CANNOT_ASK), GE_NOMEM);
    return d;
}

void ca_refuse(u16 text)
{
    tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(text), TUI_MB_OK);
}

static int button_ends(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    if (msg == TUI_DM_BUTTON && id != IDOK && id != IDCANCEL)
        tui_dlg_end(d, id);
    return 0;
}

/* ================= find ================= */

typedef struct Look {
    char what[81], with[81];
    u8 flags;                   /* FL_* */
} Look;
static Look *look;              /* NULL until something is looked for */

#define FL_CASE 1
#define FL_WHOLE 2              /* all of the cell */

void ca_find_reset(void)
{
    look = NULL;                /* it went with the memory of the last session */
}

/* Makes `look` if it is not there; 0: there is no memory, and the user knows. */
static int have_look(void)
{
    if (look == NULL) {
        look = (Look *)app_kept(KEPT_CALC_FIND, sizeof *look, tui_str(STR_CA_FIND));
        if (look != NULL)
            memset(look, 0, sizeof *look);
    }
    return look != NULL;
}

/* Where the text is in s from `from` on, or -1. */
static int match(const char *s, u16 from)
{
    const u16 n = (u16)strlen(look->what), len = (u16)strlen(s);
    u16 i;

    if (n == 0 || from + n > len || ((look->flags & FL_WHOLE) && len != n))
        return -1;
    for (i = from; i + n <= len; i++)
        if ((look->flags & FL_CASE ? memcmp(s + i, look->what, n)
             : gus_strnicmp(s + i, look->what, n)) == 0 &&
            !ch_tag_cut((const u8 *)s, len, i, (u16)(i + n)))
            return (int)i;
    return -1;
}

/* What is typed in a cell, and what it shows. */
static int cell_matches(CaBook *b, const FmCell *at)
{
    char *const buf = ca_room->find_text;
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell c;

    if (ca_hidden(s, at->row))
        return 0;
    (void)ca_st_read(&s->st, at->row, at->col, &c);
    if (c.v.type == FMV_TEXT && !(c.flags & CE_CODE)) {
        memcpy(buf, c.v.u.t, c.v.len);
        buf[c.v.len] = 0;
        return match(buf, 0) >= 0;
    }
    ca_edit_text(b, at, &c, buf);
    if (match(buf, 0) >= 0 && !ca_secret(b, at))
        return 1;
    (void)ca_st_value(&s->st, at->row, at->col, &c);
    (void)ca_show(b, s, at->col, &c, 0, buf, FM_TEXT_MAX + 1, NULL);
    return match(buf, 0) >= 0;
}

/* The next cell from *at on in the rows of r. GE_NOTFOUND, GE_CANCEL. */
static int find_in(CaBook *b, const FmRange *r, FmCell *at)
{
    CaStore *s = &ca_sheet(b, r->sheet)->st;
    u16 n = 0;
    u8 flags;
    int rc = GE_NOTFOUND;

    while (at->row <= r->r1 && ca_st_next(s, r, at, CA_FILLED, &flags)) {
        if (cell_matches(b, at)) {
            rc = GE_OK;
            break;
        }
        if (at->col < r->c1) {
            at->col++;
        } else {
            at->col = r->c0;
            at->row++;
        }
        if (++n % 32 == 0 && tui_progress_update(0) != GE_OK) {
            rc = GE_CANCEL;
            break;
        }
    }
    return rc;
}

/* All cells before the cursor, and the last one that matches. */
static int find_back(CaBook *b, const FmRange *r, FmCell *at)
{
    FmRange part = *r;
    FmCell c, last;
    int found = 0, rc;

    for (;;) {                  /* 16 rows at a time, from the end */
        part.r0 = (u16)(part.r1 - r->r0 > 15 ? part.r1 - 15 : r->r0);
        c.sheet = r->sheet;
        c.row = part.r0;
        c.col = r->c0;
        while ((rc = find_in(b, &part, &c)) == GE_OK) {
            if (c.row > at->row || (c.row == at->row && c.col >= at->col))
                break;
            last = c;
            found = 1;
            if (c.col < r->c1) {
                c.col++;
            } else {
                c.col = r->c0;
                c.row++;
            }
        }
        if (found) {
            *at = last;
            return GE_OK;
        }
        if (rc == GE_CANCEL)
            return rc;
        if (part.r0 == r->r0)
            return GE_NOTFOUND;
        part.r1 = (u16)(part.r0 - 1);
    }
}

int ca_find_again(CaWin *w, int back)
{
    CaBook *b = w->d->b;
    FmRange r;
    FmCell at;
    int rc, pass;

    if (look == NULL || look->what[0] == 0)
        return ca_dialog(w, CMD_EDIT_FIND, NULL);
    if (!ca_st_used(&ca_sheet(b, w->sheet)->st, CA_FILLED, &r))
        rc = GE_NOTFOUND;
    else {
        r.sheet = w->sheet;
        tui_progress_begin(tui_str(STR_CA_FIND), tui_str(STR_CA_SEARCHING));
        for (pass = 0, rc = GE_NOTFOUND; pass < 2 && rc == GE_NOTFOUND;
             pass++) {
            ca_cell_at(w, &at);
            if (back) {
                if (pass || at.row > r.r1) {
                    at.row = r.r1;
                    at.col = FM_COLS - 1;
                }
                rc = find_back(b, &r, &at);
            } else {
                if (pass || at.row < r.r0) {
                    at.row = r.r0;
                    at.col = r.c0;
                } else if (at.col < r.c1) {
                    at.col++;
                } else {
                    at.col = r.c0;
                    at.row++;
                }
                rc = find_in(b, &r, &at);
            }
        }
        tui_progress_end();
    }
    if (rc == GE_OK)
        ca_goto(w, at.row, at.col, 0);
    else
        tui_status_msgf(tui_str(rc == GE_CANCEL ? STR_CA_CANCELLED
                                : STR_CA_NOT_FOUND), look->what);
    return rc;
}

/* Puts the other text into one cell. Returns 1 if it could. */
static int replace_in(CaWin *w, CaEdit *e, const FmCell *at)
{
    char *const from = ca_room->find_from, *const to = ca_room->find_to;
    CaBook *b = w->d->b;
    const u16 n = (u16)strlen(look->what), m = (u16)strlen(look->with);
    CaCell c;
    u16 k = 0, i = 0;
    int p;

    (void)ca_st_read(&ca_sheet(b, at->sheet)->st, at->row, at->col, &c);
    ca_edit_text(b, at, &c, from);
    if (match(from, 0) < 0)
        return 0;                       /* only what it shows matches */
    while ((p = match(from, i)) >= 0) {
        if (k + (p - (int)i) + m + strlen(from + p) >= FM_SRC_MAX)
            return 0;
        memcpy(to + k, from + i, (u16)(p - (int)i));
        k = (u16)(k + p - (int)i);
        memcpy(to + k, look->with, m);
        k = (u16)(k + m);
        i = (u16)(p + n);
    }
    gus_strlcpy(to + k, from + i, (u16)(FM_SRC_MAX - k));
    return ca_type(e, at, to, NULL) == GE_OK;
}

static int replace(CaWin *w, int all)
{
    CaBook *b = w->d->b;
    FmRange r;
    FmCell at;
    CaEdit e;
    u16 done = 0, step = 0;
    int id, rc;

    if (!ca_st_used(&ca_sheet(b, w->sheet)->st, CA_FILLED, &r))
        ca_range_set(&r, w->sheet, 1, 0, 0, 0);
    r.sheet = w->sheet;
    if (w->sel)
        ca_sel(w, &r);
    at.sheet = w->sheet;
    at.row = r.r0;
    at.col = r.c0;
    ca_begin(&e, w->d->doc);
    if (all)
        tui_progress_begin(tui_str(STR_CA_FIND), tui_str(STR_CA_SEARCHING));
    while (at.row <= r.r1 && (rc = find_in(b, &r, &at)) == GE_OK) {
        id = IDYES;
        if (!all) {
            ca_goto(w, at.row, at.col, 0);
            tui_update();
            id = tui_msgbox(tui_str(STR_CA_REPLACE),
                            tui_str(STR_CA_REPLACE_ASK), TUI_MB_YESNOCANCEL);
            if (id != IDYES && id != IDNO)
                break;
        }
        if (id == IDYES) {
            done = (u16)(done + replace_in(w, &e, &at));
            ca_flush(&e);
        }
        if (e.rc != GE_OK || (all && ++step % 16 == 0 &&
                              tui_progress_update(0) != GE_OK))
            break;
        if (at.col < r.c1) {
            at.col++;
        } else {
            at.col = r.c0;
            at.row++;
        }
    }
    if (all)
        tui_progress_end();
    rc = ca_changed_rc(w, ca_end(&e));
    if (rc == GE_OK)
        app_undo_msgf(tui_str(STR_CA_REPLACED), (unsigned)done);
    return rc;
}

static int find_dialog(CaWin *w, int with)
{
    TuiDlg *d;
    int id;

    if (!have_look())
        return GE_NOMEM;
    d = ca_dlg_make((u16)(with ? DLG_CA_REPLACE : DLG_CA_FIND), button_ends, NULL);
    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_set_text(d, ID_CA_WHAT, look->what);
    tui_dlg_set_check(d, ID_CA_CASE, look->flags & FL_CASE);
    tui_dlg_set_check(d, ID_CA_WHOLE, look->flags & FL_WHOLE);
    if (with)
        tui_dlg_set_text(d, ID_CA_WITH, look->with);
    id = ca_dlg_run(d, "calc.find");
    if (id == IDOK || id == ID_CA_ALL) {
        tui_dlg_get_text(d, ID_CA_WHAT, look->what, sizeof look->what);
        if (with)
            tui_dlg_get_text(d, ID_CA_WITH, look->with, sizeof look->with);
        look->flags = (u8)((tui_dlg_get_check(d, ID_CA_CASE) ? FL_CASE : 0) |
                          (tui_dlg_get_check(d, ID_CA_WHOLE) ? FL_WHOLE
                                                             : 0));
    }
    tui_dlg_free(d);
    if ((id != IDOK && id != ID_CA_ALL) || look->what[0] == 0)
        return GE_CANCEL;
    return with ? replace(w, id == ID_CA_ALL) : ca_find_again(w, 0);
}

/* ================= go to, width, format ================= */

static int go_to(CaWin *w, const TuiArg *arg)
{
    char buf[80];
    FmRange r;

    gus_strlcpy(buf, arg != NULL && arg->str != NULL ? arg->str : "",
                sizeof buf);
    if (buf[0] == 0 && tui_prompt(tui_str(STR_CA_GOTO),
                                  tui_str(STR_CA_GOTO_WHAT), buf,
                                  sizeof buf) != IDOK)
        return GE_CANCEL;
    if (ca_range_parse(w->d->b, buf, w->sheet, &r) != GE_OK) {
        tui_status_msgf(tui_str(STR_CA_NO_PLACE), buf);
        return GE_NOTFOUND;
    }
    ca_select(w, &r);
    return GE_OK;
}

#ifdef GUS_FULL
/* Links to cells (gusapp.h): "Sheet!B7:C9", or a name. */
int ca_go_pos(const char *pos)
{
    CaWin *w = (CaWin *)tui_win_data(tui_win_active());
    FmRange r;

    if (w->mode != CM_READY && !ca_line_accept(w))
        return GE_CANCEL;               /* the user has to finish the entry */
    if (ca_range_parse(w->d->b, pos, w->sheet, &r) != GE_OK)
        return GE_NOTFOUND;
    ca_select(w, &r);
    return GE_OK;
}

static int copy_link(const CaWin *w)
{
    const char *path = doc_path(w->d->doc);
    char pos[APP_POS_MAX], label[APP_LABEL_MAX];
    FmRange r;

    ca_sel(w, &r);
    (void)ca_range_text(w->d->b, &r, 1, 0, pos, sizeof pos);
    gus_fmt(label, sizeof label, "%s %s", os_path_base(path), pos);
    return app_link_copy(path, pos, label);
}
#endif

static int width_dialog(CaWin *w, const TuiArg *arg)
{
    char buf[8];
    i32 v;

    if (arg->has_num) {
        v = arg->num;
    } else {
        gus_utoa(ca_col_width(ca_sheet(w->d->b, w->sheet), w->col), buf);
        if (tui_prompt(tui_str(STR_CA_WIDTH), tui_str(STR_CA_WIDTH_WHAT), buf,
                       sizeof buf) != IDOK)
            return GE_CANCEL;
        if (gus_atoi(buf, &v) != (int)strlen(buf) || buf[0] == 0)
            v = 0;
    }
    if (v < 1 || v > CA_WIDTH_MAX) {
        ca_refuse(STR_CA_BAD_WIDTH);
        return GE_RANGE;
    }
    return ca_set_width(w, (u16)v);
}

static const char *const formats[] = {
    "General", "0", "0.00", "#,##0", "#,##0.00", "$#,##0.00", "0%", "0.00%",
    "0.00E+00", "yyyy-mm-dd", "d mmm yyyy", "m/d/yy", "h:mm", "h:mm:ss",
    "#,##0.00;[-]#,##0.00", "@"
};

typedef struct Fmt {
    CaBook *b;
    FmVal v;                    /* for the example */
} Fmt;

static void format_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, formats[row], size);
}

static int format_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const Fmt *f = ctx;
    char code[CA_LOOK_MAX], buf[40];

    if (msg == TUI_DM_CHANGE && id == ID_CA_FORMATS)
        tui_dlg_set_text(d, ID_CA_CODE,
                         formats[tui_dlg_get_sel(d, ID_CA_FORMATS)]);
    if (msg == TUI_DM_INIT || msg == TUI_DM_CHANGE) {
        tui_dlg_get_text(d, ID_CA_CODE, code, sizeof code);
        buf[0] = 0;
        if (fm_format_ok(code))
            (void)fm_format(&f->v, code, 28, buf, sizeof buf, NULL);
        tui_dlg_set_text(d, ID_CA_EXAMPLE, buf);
    }
    if (msg == TUI_DM_BUTTON && id == IDOK) {
        tui_dlg_get_text(d, ID_CA_CODE, code, sizeof code);
        if (!fm_format_ok(code)) {
            ca_refuse(STR_CA_BAD_FORMAT);
            tui_dlg_focus(d, ID_CA_CODE);
            return 1;
        }
    }
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    return 0;
}

static int format_dialog(CaWin *w)
{
    char code[CA_LOOK_MAX];
    CaBook *b = w->d->b;
    CaSheet *s = ca_sheet(b, w->sheet);
    const CaLook *l;
    const char *now;
    TuiArg arg;
    TuiDlg *d;
    CaCell c;
    Fmt f;
    int id;
    u16 i;

    (void)ca_st_value(&s->st, w->row, w->col, &c);
    l = ca_look_get(b, ca_look_at(s, w->col, c.look));
    now = l->general ? formats[0] : l->text;
    if (*ca_format_at(b, s, w->col, &c))
        now = ca_format_at(b, s, w->col, &c);       /* as its formula says */
    f.b = b;
    f.v = c.v;
    if (c.v.type != FMV_NUM && c.v.type != FMV_INT) {
        (void)fm_num_parse("1234.5", 6, &f.v.u.n);
        f.v.type = FMV_NUM;
    }
    d = ca_dlg_make(DLG_CA_FORMAT, format_proc, &f);
    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_list(d, ID_CA_FORMATS, GUS_COUNT(formats), format_row, NULL);
    for (i = 0; i < GUS_COUNT(formats); i++)
        if (strcmp(formats[i], now) == 0)
            tui_dlg_set_sel(d, ID_CA_FORMATS, i);
    tui_dlg_set_text(d, ID_CA_CODE, now);
    id = ca_dlg_run(d, "calc.format");
    tui_dlg_get_text(d, ID_CA_CODE, code, sizeof code);
    tui_dlg_free(d);
    if (id != IDOK)
        return GE_CANCEL;
    memset(&arg, 0, sizeof arg);
    arg.str = code;
    return ca_command(w, CMD_CALC_USEFORMAT, &arg);
}

/* ================= sort ================= */

/* A column by its letters; -1 if it is none. */
int ca_column_of(const char *s)
{
    int c;

    if (!gus_isalpha(*s))
        return -1;
    c = gus_tolower(*s++) - 'a';
    if (gus_isalpha(*s))
        c = (c + 1) * 26 + gus_tolower(*s++) - 'a';
    return *s || c >= FM_COLS ? -1 : c;
}

static const int key_id[] = { ID_CA_KEY1, ID_CA_KEY2, ID_CA_KEY3 };
static const int down_id[] = { ID_CA_DOWN1, ID_CA_DOWN2, ID_CA_DOWN3 };

typedef struct Sort {
    CaSort s;
    FmRange r;
} Sort;

void ca_bad_key(int field)
{
    const char *p = tui_str(STR_CA_KEYS);
    char name[40], buf[120];
    u16 n;

    for (; field > 0; p++)
        field -= *p == '\n';
    for (n = 0; p[n] && p[n] != '\n' && n + 1U < sizeof name; n++)
        name[n] = p[n];
    name[n] = 0;
    gus_fmt(buf, sizeof buf, tui_str(STR_CA_BAD_KEY), name);
    tui_msgbox(tui_str(STR_CA_CALCNAME), buf, TUI_MB_OK);
}

static int sort_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Sort *s = ctx;
    char buf[8];
    int i, c;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    s->s.keys = 0;
    for (i = 0; i < 3; i++) {
        tui_dlg_get_text(d, key_id[i], buf, sizeof buf);
        if (buf[strspn(buf, " ")] == 0)
            continue;
        c = ca_column_of(buf);
        if (c < s->r.c0 || c > s->r.c1) {
            ca_bad_key(i);
            tui_dlg_focus(d, key_id[i]);
            return 1;
        }
        s->s.key[s->s.keys] = (u16)c;
        s->s.down[s->s.keys++] = (u8)tui_dlg_get_check(d, down_id[i]);
    }
    return s->s.keys == 0;
}

static int row_filled(CaStore *st, const FmRange *in, u16 row)
{
    FmRange r = *in;
    FmCell at;
    u8 flags;

    r.r0 = r.r1 = at.row = row;
    at.sheet = r.sheet;
    at.col = r.c0;
    return ca_st_next(st, &r, &at, CA_FILLED, &flags);
}

/* The rows around the cursor that have something in them. */
void ca_block(CaWin *w, FmRange *r)
{
    CaStore *st = &ca_sheet(w->d->b, w->sheet)->st;
    FmRange u;

    ca_sel(w, r);
    if (w->sel || !ca_st_used(st, CA_FILLED, &u))
        return;
    r->c0 = u.c0;
    r->c1 = u.c1;
    while (r->r0 > u.r0 && row_filled(st, r, (u16)(r->r0 - 1)))
        r->r0--;
    while (r->r1 < u.r1 && row_filled(st, r, (u16)(r->r1 + 1)))
        r->r1++;
}

/* 1 if the first row looks like titles: texts over other things. */
int ca_has_titles(CaWin *w, const FmRange *r)
{
    CaStore *st = &ca_sheet(w->d->b, w->sheet)->st;
    CaCell a, b;
    u16 k;
    int differ = 0;

    for (k = r->c0; k <= r->c1; k++) {
        (void)ca_st_value(st, r->r0, k, &a);
        if (a.v.type != FMV_TEXT && a.v.type != FMV_EMPTY)
            return 0;
        (void)ca_st_value(st, (u16)(r->r0 + 1), k, &b);
        differ |= a.v.type == FMV_TEXT && b.v.type != FMV_TEXT;
    }
    return differ;
}

static int sort_dialog(CaWin *w)
{
    char text[FM_NAME_MAX + 30];
    char buf[4];
    Sort s;
    TuiDlg *d;
    int id, rc;

    memset(&s, 0, sizeof s);
    ca_block(w, &s.r);
    if (s.r.r0 == s.r.r1) {
        tui_status_msg(tui_str(STR_CA_SORT_ROWS));
        return GE_RANGE;
    }
    d = ca_dlg_make(DLG_CA_SORT, sort_proc, &s);
    if (d == NULL)
        return GE_NOMEM;
    (void)ca_range_text(w->d->b, &s.r, 0, 0, text, sizeof text);
    tui_dlg_set_text(d, ID_CA_RANGE, text);
    (void)fm_col_name(w->col >= s.r.c0 && w->col <= s.r.c1 ? w->col
                      : s.r.c0, buf);
    tui_dlg_set_text(d, ID_CA_KEY1, buf);
    tui_dlg_set_check(d, ID_CA_TITLED, ca_has_titles(w, &s.r));
    id = ca_dlg_run(d, "calc.sort");
    if (id == IDOK && tui_dlg_get_check(d, ID_CA_TITLED))
        s.r.r0++;
    tui_dlg_free(d);
    if (id != IDOK)
        return GE_CANCEL;
    tui_status_msg(tui_str(STR_CA_SORTING));
    tui_update();
    tui_progress_begin(tui_str(STR_CA_SORT), tui_str(STR_CA_SORTING));
    rc = ca_sort(w->d->doc, &s.r, &s.s);
    tui_progress_end();
    if (rc == GE_CANCEL) {
        tui_status_msg(tui_str(STR_CA_CANCELLED));
        return rc;
    }
    if (rc == GE_EXISTS) {
        ca_refuse(STR_CA_SORT_GROUPS);
        return rc;
    }
    if (rc == GE_FORMAT) {
        ca_refuse(STR_CA_SORT_REFS);
        return rc;
    }
    if (rc == GE_OK)
        app_undo_msgf(tui_str(STR_CA_SORTED));
    return ca_changed_rc(w, rc);
}

/* ================= names and sheets ================= */

typedef struct Names {
    CaWin *w;
    u16 id[CA_NAMES];
    u16 n;
} Names;

static void name_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Names *l = ctx;
    const CaName *n = ca_name(l->w->d->b, l->id[row]);
    char range[FM_NAME_MAX + 30];

    (void)ca_range_text(l->w->d->b, &n->r, 1, 1, range, sizeof range);
    gus_fmt(buf, size, "%-16s %s", n->name, range);
}

static void names_fill(TuiDlg *d, Names *l)
{
    const CaBook *b = l->w->d->b;
    u16 i;

    for (i = l->n = 0; i < b->nnames; i++)
        if (ca_name(b, i)->set)
            l->id[l->n++] = i;
    tui_dlg_list(d, ID_CA_NAMES, l->n, name_row, l);
}

/* Shows the chosen name in the fields. */
static void names_show(TuiDlg *d, const Names *l)
{
    const CaBook *b = l->w->d->b;
    const CaName *n;
    char range[FM_NAME_MAX + 30];

    if (l->n == 0)
        return;
    n = ca_name(b, l->id[tui_dlg_get_sel(d, ID_CA_NAMES)]);
    (void)ca_range_text(b, &n->r, 1, 0, range, sizeof range);
    tui_dlg_set_text(d, ID_CA_NAME, n->name);
    tui_dlg_set_text(d, ID_CA_REFERS, range);
}

static int names_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Names *l = ctx;
    CaBook *b = l->w->d->b;
    char name[FM_NAME_MAX + 1], range[FM_NAME_MAX + 30];
    FmRange r;
    CaEdit e;
    int k;

    if ((msg == TUI_DM_CHANGE || msg == TUI_DM_ACTIVATE) &&
        id == ID_CA_NAMES)
        names_show(d, l);
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, ID_CA_GONAME);
    if (msg != TUI_DM_BUTTON || (id != ID_CA_ADD && id != ID_CA_DROP)) {
        if (msg == TUI_DM_BUTTON && id == ID_CA_GONAME && l->n > 0)
            tui_dlg_end(d, id);
        return 0;
    }
    tui_dlg_get_text(d, ID_CA_NAME, name, sizeof name);
    tui_dlg_get_text(d, ID_CA_REFERS, range, sizeof range);
    k = ca_name_find(b, name, (u16)strlen(name));
    if (doc_read_only(l->w->d->doc) || (id == ID_CA_DROP && k < 0))
        return 1;
    if (id == ID_CA_ADD) {
        if (!ca_name_ok(name)) {
            ca_refuse(STR_CA_BAD_NAME);
            tui_dlg_focus(d, ID_CA_NAME);
            return 1;
        }
        if (ca_range_parse(b, range, l->w->sheet, &r) != GE_OK) {
            ca_refuse(STR_CA_BAD_RANGE);
            tui_dlg_focus(d, ID_CA_REFERS);
            return 1;
        }
    }
    ca_begin(&e, l->w->d->doc);
    ca_set_name(&e, k < 0 ? ca_name_free_id(b) : (u16)k, name,
                id == ID_CA_ADD ? &r : NULL);
    (void)ca_changed_rc(l->w, ca_end(&e));
    names_fill(d, l);
    return 1;
}

static int names_dialog(CaWin *w)
{
    char range[FM_NAME_MAX + 30];
    Names *l = mem_palloc(sizeof *l);
    TuiDlg *d;
    FmRange r;
    int id;

    if (l == NULL)
        return ca_changed_rc(w, GE_NOMEM);
    l->w = w;
    d = ca_dlg_make(DLG_CA_NAMES, names_proc, l);
    if (d == NULL) {
        mem_pfree(l);
        return GE_NOMEM;
    }
    names_fill(d, l);
    ca_sel(w, &r);
    (void)ca_range_text(w->d->b, &r, 1, 0, range, sizeof range);
    tui_dlg_set_text(d, ID_CA_REFERS, range);
    id = ca_dlg_run(d, "calc.names");
    if (id == ID_CA_GONAME && l->n > 0) {
        r = ca_name(w->d->b, l->id[tui_dlg_get_sel(d, ID_CA_NAMES)])->r;
        ca_select(w, &r);
    }
    tui_dlg_free(d);
    mem_pfree(l);
    return GE_OK;
}

static int sheet_list(CaWin *w)
{
    const CaBook *b = w->d->b;
    const char *name[CA_SHEETS];
    int i;

    for (i = 0; i < b->nsheets; i++)
        name[i] = ca_sheet(b, b->order[i])->name;
    i = tui_pick(tui_str(STR_CA_SHEETS), name, b->nsheets,
                 ca_sheet_place(b, w->sheet));
    if (i < 0)
        return GE_CANCEL;
    ca_sheet_to(w, b->order[i]);
    return GE_OK;
}

/* ================= pages ================= */

static const char *const papers[] = { "a4", "letter", "legal", "a5" };

static void paper_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, papers[row], size);
}

static int setup_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    CaWin *w = ctx;
    char buf[40];
    FmRange r;
    i32 mm;
    int i;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    for (i = 0; i < 2; i++) {
        id = i ? ID_CA_P_TITLES : ID_CA_P_AREA;
        tui_dlg_get_text(d, id, buf, sizeof buf);
        if (buf[0] && ca_range_parse(w->d->b, buf, w->sheet, &r) != GE_OK) {
            ca_refuse(STR_CA_BAD_RANGE);
            tui_dlg_focus(d, id);
            return 1;
        }
    }
    if (!tui_dlg_get_num(d, ID_CA_P_MARGIN, &mm)) {
        ca_refuse(STR_CA_BAD_MARGIN);
        tui_dlg_focus(d, ID_CA_P_MARGIN);
        return 1;
    }
    return 0;
}

/* Sets a property to the text of a field; an empty one takes it away. */
static void prop_from(CaEdit *e, CaWin *w, TuiDlg *d, int id,
                      const char *key)
{
    char buf[150];
    const char *was = ca_prop(w->d->b, w->sheet, key);

    tui_dlg_get_text(d, id, buf, sizeof buf);
    if (strcmp(buf, was != NULL ? was : "") != 0)
        ca_set_prop(e, w->sheet, key, buf[0] ? buf : NULL);
}

static void prop_into(CaWin *w, TuiDlg *d, int id, const char *key)
{
    const char *s = ca_prop(w->d->b, w->sheet, key);

    tui_dlg_set_text(d, id, s != NULL ? s : "");
}

static int page_setup(CaWin *w)
{
    PrPage *page = mem_palloc(sizeof *page);
    char *const spec = ca_room->page_spec;
    TuiDlg *d = ca_dlg_make(DLG_CA_SETUP, setup_proc, w);
    const char *lines = ca_prop(w->d->b, w->sheet, "lines");
    const char *paper;
    CaEdit e;
    i32 mm;
    char buf[32];
    int id, i, wide;
    u16 k;

    if (d == NULL || page == NULL) {
        mem_pfree(page);
        tui_dlg_free(d);
        return GE_NOMEM;
    }
    ca_page_setup(w->d->b, w->sheet, page);
    tui_dlg_list(d, ID_CA_P_PAPER, GUS_COUNT(papers), paper_row, NULL);
    pr_page_format(page, spec, sizeof ca_room->page_spec);
    for (i = 0; i < (int)GUS_COUNT(papers); i++) {
        k = (u16)strlen(papers[i]);
        if (memcmp(spec, papers[i], k) == 0)
            tui_dlg_set_sel(d, ID_CA_P_PAPER, (u16)i);
    }
    tui_dlg_set_radio(d, page->landscape ? ID_CA_P_WIDE : ID_CA_P_TALL);
    tui_dlg_set_num(d, ID_CA_P_MARGIN, (page->left + PR_MM(1) / 2) / PR_MM(1));
    prop_into(w, d, ID_CA_P_AREA, "print");
    prop_into(w, d, ID_CA_P_TITLES, "titles");
    prop_into(w, d, ID_CA_P_HEADER, "header");
    prop_into(w, d, ID_CA_P_FOOTER, "footer");
    if (lines == NULL)
        lines = "";
    tui_dlg_set_check(d, ID_CA_P_GRID, gus_strstr(lines, "grid", 0) != NULL);
    tui_dlg_set_check(d, ID_CA_P_HEADS,
                      gus_strstr(lines, "heads", 0) != NULL);
    tui_dlg_set_check(d, ID_CA_P_CHARTS,
                      gus_strstr(lines, "nocharts", 0) == NULL);
    tui_dlg_set_check(d, ID_CA_P_NOTES,
                      gus_strstr(lines, "notes", 0) != NULL);
    mem_pfree(page);
    id = ca_dlg_run(d, "calc.print");
    if (id == IDOK) {
        paper = papers[GUS_MIN(tui_dlg_get_sel(d, ID_CA_P_PAPER),
                               GUS_COUNT(papers) - 1)];
        wide = tui_dlg_get_radio(d, ID_CA_P_TALL) == ID_CA_P_WIDE;
        (void)tui_dlg_get_num(d, ID_CA_P_MARGIN, &mm);
        mm = GUS_MAX(GUS_MIN(mm, 60), 0);
        gus_fmt(spec, sizeof ca_room->page_spec, "%s%s margins=%ldmm", paper,
                wide ? " landscape" : "", (long)mm);
        ca_begin(&e, w->d->doc);
        ca_set_prop(&e, w->sheet, "page", spec);
        prop_from(&e, w, d, ID_CA_P_AREA, "print");
        prop_from(&e, w, d, ID_CA_P_TITLES, "titles");
        prop_from(&e, w, d, ID_CA_P_HEADER, "header");
        prop_from(&e, w, d, ID_CA_P_FOOTER, "footer");
        gus_fmt(buf, sizeof buf, "%s%s%s%s",
                tui_dlg_get_check(d, ID_CA_P_GRID) ? " grid" : "",
                tui_dlg_get_check(d, ID_CA_P_HEADS) ? " heads" : "",
                tui_dlg_get_check(d, ID_CA_P_CHARTS) ? "" : " nocharts",
                tui_dlg_get_check(d, ID_CA_P_NOTES) ? " notes" : "");
        ca_set_prop(&e, w->sheet, "lines", buf[0] ? buf + 1 : NULL);
        (void)ca_changed_rc(w, ca_end(&e));
    }
    tui_dlg_free(d);
    return id == IDOK ? GE_OK : GE_CANCEL;
}

static int print_dialog(CaWin *w)
{
    static char printer[61];
    TuiDlg *d = ca_dlg_make(DLG_CA_PRINT, NULL, NULL);
    i32 copies = 1;
    FmRange r;
    int id, fmt, sel;

    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_set_text(d, ID_CA_PRINTER, app_setting("printer", ""));
    fmt = ca_print_format();
    tui_dlg_set_radio(d, fmt == CF_TEXT ? ID_CA_AS_TEXT
                      : fmt == CF_PCL ? ID_CA_AS_PCL : ID_CA_AS_PS);
    tui_dlg_set_num(d, ID_CA_COPIES, 1);
    tui_dlg_set_check(d, ID_CA_SELONLY, w->sel);
    id = ca_dlg_run(d, "calc.print");
    tui_dlg_get_text(d, ID_CA_PRINTER, printer, sizeof printer);
    fmt = tui_dlg_get_radio(d, ID_CA_AS_PS);
    fmt = fmt == ID_CA_AS_TEXT ? CF_TEXT : fmt == ID_CA_AS_PCL ? CF_PCL
                                                               : CF_PS;
    (void)tui_dlg_get_num(d, ID_CA_COPIES, &copies);
    copies = GUS_MAX(GUS_MIN(copies, 99), 1);
    sel = tui_dlg_get_check(d, ID_CA_SELONLY);
    tui_dlg_free(d);
    if (id != IDOK)
        return GE_CANCEL;
    ca_sel(w, &r);
    return ca_print(w->d, w->sheet, sel ? &r : NULL, 0, NULL, fmt,
                    printer[0] ? printer : NULL, (int)copies);
}

/* ================= which ================= */

int ca_dialog(CaWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_EDIT_FIND:
        if (arg != NULL && arg->str != NULL) {
            if (!have_look())
                return GE_NOMEM;
            gus_strlcpy(look->what, arg->str, sizeof look->what);
            look->flags = 0;
            return ca_find_again(w, 0);
        }
        return find_dialog(w, 0);
    case CMD_EDIT_REPLACE:
        return find_dialog(w, 1);
    case CMD_EDIT_GOTO:
        return go_to(w, arg);
#ifdef GUS_FULL
    case CMD_LINK_COPY:
        return copy_link(w);
#endif
    case CMD_CALC_WIDTH:
        return width_dialog(w, arg);
    case CMD_CALC_FORMAT:
        return format_dialog(w);
    case CMD_CALC_SORT:
        return sort_dialog(w);
    case CMD_CALC_NAMES:
        return names_dialog(w);
    case CMD_CALC_SHEET_LIST:
        return sheet_list(w);
    case CMD_FILE_PAGESETUP:
        return page_setup(w);
    case CMD_FILE_PRINT:
        return print_dialog(w);
    }
    return GE_UNSUPPORTED;
}
