/* cacmd.c -- the commands on cells, sheets and files; the clipboard. */
#include "ca_ui.h"
#include "gusedit.h"
#include "appclip.h"
#include "ca_rule.h"
#include "ca_more.h"
#include "gusres.h"

int ca_changed_rc(CaWin *w, int rc)
{
    doc_undo_break(w->d->doc);
    if (ca_array_told(rc))
        return rc;
    if (rc == GE_TOOBIG)
        tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(STR_CA_NO_ROOM),
                   TUI_MB_OK | TUI_MB_ERROR);
    else if (rc == CA_RC_NO_NUMBER)
        tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(STR_CA_NO_NUMBER),
                   TUI_MB_OK);
    else if (rc == GE_PERM && !doc_read_only(w->d->doc))
        tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(STR_CA_PROTECTED),
                   TUI_MB_OK);
    else if (rc != GE_OK)
        app_doc_error(w->d->doc, tui_str(STR_CA_CANNOT_CHANGE), rc);
    return rc;
}

/* A range as long and as wide as what is on its sheet: a whole column has
 * 8,192 rows. Returns 0 if there is nothing in it. */
static int trim(CaWin *w, FmRange *r)
{
    CaSheet *s = ca_sheet(w->d->b, r->sheet);
    FmRange u;

    if (!ca_st_used(&s->st, CA_ANY, &u) || u.r0 > r->r1 || u.r1 < r->r0 ||
        u.c0 > r->c1 || u.c1 < r->c0)
        return 0;
    r->r1 = GUS_MIN(r->r1, GUS_MAX(u.r1, r->r0));
    r->c1 = GUS_MIN(r->c1, GUS_MAX(u.c1, r->c0));
    return 1;
}

/* ================= the clipboard =================
 * The cells as they were, for Calc; everybody else gets them from the clipboard
 * of the session as text or as cells, written when that is wanted. If
 * the clip there is another one, it is that which is pasted. */

static struct {
    CaStore st;
    FmRange r;
    CaDoc *d;                   /* NULL: closed since */
    u32 rev;                    /* of the document, for a cut */
    u32 serial;                 /* of the clip */
    u8 on, cut;
} clip;

static int ours(void)
{
    return clip.on && clip.serial == app_clip_serial();
}

static int give(void *ctx, int form, u16 row)
{
    return clip.d == NULL ? GE_NOTFOUND
                          : ca_clip_give(clip.d->b, &clip.st, &clip.r, form,
                                         row);
}

void ca_clip_free(void)
{
    app_clip_settle(&clip);
    if (clip.on)
        ca_st_free(&clip.st);
    memset(&clip, 0, sizeof clip);
}

void ca_clip_closed(const CaDoc *d)
{
    if (clip.d == d) {
        app_clip_settle(&clip);
        clip.d = NULL;
        clip.cut = 0;
    }
}

static int copy(CaWin *w, int cut)
{
    CaBook *b = w->d->b;
    CaStore *s = &ca_sheet(b, w->sheet)->st;
    FmRange r;
    const CaSheet *sheet = ca_sheet(b, w->sheet);
    FmCell at;
    CaCell c;
    int rc = GE_OK;
    u16 gone = 0, row;
    u8 flags;
    char key[12];

    ca_compile_all(b);
    ca_sel(w, &r);
    ca_clip_free();
    if (!trim(w, &r)) {
        r.r1 = r.r0;
        r.c1 = r.c0;
    }
    ca_st_init(&clip.st);
    clip.on = 1;
    at.sheet = r.sheet;
    at.row = row = r.r0;
    at.col = r.c0;
    while (rc == GE_OK && at.row <= r.r1 &&
           ca_st_next(s, &r, &at, CA_ANY, &flags)) {
        /* Rows that are hidden are left out, unless all is to move. */
        for (; !cut && row < at.row; row++)
            gone = (u16)(gone + ca_hidden(sheet, row));
        if (!cut && ca_hidden(sheet, at.row)) {
            if (at.row == r.r1)
                break;
            at.row++;
            at.col = r.c0;
            continue;
        }
        if (ca_st_kind(s, at.row, at.col) == FMK_UNKNOWN)
            (void)ca_kind_find(b, &at);         /* to paste the value as it */
        (void)ca_st_read(s, at.row, at.col, &c);    /* shows */
        if (ca_secret(b, &at)) {
            c.flags = 0;
            c.clen = 0;
        }
        rc = ca_st_write(&clip.st, (u16)(at.row - r.r0 - gone),
                         (u16)(at.col - r.c0), &c);
        if (at.col < r.c1) {
            at.col++;
        } else {
            at.col = r.c0;
            at.row++;
        }
    }
    if (rc != GE_OK) {
        ca_clip_free();
        tui_error(tui_str(STR_CA_CANNOT_COPY), rc);
        return rc;
    }
    if (!cut)
        r.r1 = (u16)(r.r0 + GUS_MAX(ca_rows_shown(sheet, r.r0, r.r1), 1) - 1);
    clip.r = r;
    clip.d = w->d;
    clip.rev = doc_revision(w->d->doc);
    clip.cut = (u8)cut;
    clip.serial = app_clip_offer("calc", CLIP_CELLS | CLIP_TEXT, give, &clip);
    tui_key_label(CMD_EDIT_PASTE, KC_CALC, key, sizeof key);
    tui_status_msgf(tui_str(cut ? STR_CA_CUT : STR_CA_COPIED), key);
    return GE_OK;
}

/* The end of a paste: how much it was and what it is over is said, as it may not
 * be what the user meant to do, or not where. */
static int pasted(CaWin *w, int rc, const FmRange *out, u32 lost)
{
    const unsigned rows = (unsigned)(out->r1 - out->r0 + 1);
    const unsigned cols = (unsigned)(out->c1 - out->c0 + 1);
    char size[24];

    if (rc == GE_OK)
        ca_select(w, out);
    (void)ca_changed_rc(w, rc);
    if (rc != GE_OK)
        return rc;
    gus_fmt(size, sizeof size, tui_str((u16)(rows == 1 && cols == 1
            ? STR_CA_PASTED_ONE : STR_CA_PASTED_SIZE)), rows, cols);
    app_undo_msgf(tui_str((u16)(lost > 0 ? STR_CA_PASTED_OVER : STR_CA_PASTED)),
                  size, (unsigned long)lost);
    return rc;
}

/* Cells of another session, or of earlier. */
static int paste_cells(CaWin *w, int values)
{
    FmRange out;
    FmCell at;
    CaEdit e;
    int rc;

    ca_cell_at(w, &at);
    ca_range_set(&out, w->sheet, at.row, at.col, at.row, at.col);
    ca_begin(&e, w->d->doc);
    (void)ca_clip_take(&e, &at, values, &out);
    rc = ca_end(&e);
    return pasted(w, rc, &out, e.lost);
}

/* Text from elsewhere. */
static int paste_text(CaWin *w)
{
    u32 n = ed_clip_len();
    u8 *buf;
    IoRd r;
    FmCell at;
    FmRange out;
    CaEdit e;
    int rc;

    if (n == 0) {
        tui_status_msg(tui_str(STR_CA_CLIP_EMPTY));
        return GE_NOTFOUND;
    }
    if (n > 32000)
        return ca_changed_rc(w, GE_TOOBIG);
    buf = mem_palloc((u16)n);
    if (buf == NULL)
        return ca_changed_rc(w, GE_NOMEM);
    n = ed_clip_text(0, buf, (u16)n);
    io_rd_mem(&r, buf, (u16)n);
    ca_cell_at(w, &at);
    ca_range_set(&out, w->sheet, at.row, at.col, at.row, at.col);
    ca_begin(&e, w->d->doc);
    (void)ca_tsv_paste(&e, &at, &r, &out);
    rc = ca_end(&e);
    mem_pfree(buf);
    return pasted(w, rc, &out, e.lost);
}

/* The cells of the clipboard, once, with their first at *to. */
static void put_block(CaWin *w, CaEdit *e, const FmCell *to, int values)
{
    char look[CA_LOOK_MAX];
    CaBook *b = w->d->b;
    const int other = clip.d != w->d;
    FmRange all;
    FmCell at, from, dest;
    CaCell c;
    int k, uses;
    u8 flags;

    ca_range_set(&all, 0, 0, 0, (u16)(clip.r.r1 - clip.r.r0),
                 (u16)(clip.r.c1 - clip.r.c0));
    at.sheet = 0;
    at.row = 0;
    at.col = 0;
    while (e->rc == GE_OK && at.row <= all.r1 &&
           ca_st_next(&clip.st, &all, &at, CA_ANY, &flags)) {
        (void)ca_st_read(&clip.st, at.row, at.col, &c);
        from.sheet = clip.r.sheet;
        from.row = (u16)(clip.r.r0 + at.row);
        from.col = (u8)(clip.r.c0 + at.col);
        dest.sheet = to->sheet;
        dest.row = (u16)(to->row + at.row);
        dest.col = (u8)(to->col + at.col);
        if (other && c.look) {
            k = clip.d == NULL ? 0
                : ca_look(b, look, ca_look_text(clip.d->b, c.look, look));
            c.look = (u16)GUS_MAX(k, 0);
        }
        if (values && clip.d != NULL && c.kind > FMK_PLAIN &&
            ca_look_get(b, c.look)->general) {
            k = ca_look_with(b, c.look, ca_kind_text(clip.d->b, c.kind), 0, 0);
            c.look = (u16)GUS_MAX(k, 0);
        }
        uses = c.clen ? fm_code_uses(c.code, c.clen) : 0;
        if (values || (other && (uses & (FM_USES_NAMES | FM_USES_SHEETS)))) {
            c.flags = 0;                /* as it was calculated last */
            c.clen = 0;
        }
        ca_copy(e, &c, &from, &dest);
        if (at.col < all.c1) {
            at.col++;
        } else {
            at.col = 0;
            at.row++;
        }
    }
}

static int paste(CaWin *w, int values)
{
    FmRange to, both;
    FmCell at;
    CaEdit e;
    u16 rows, cols, i, k, nr, nc;
    int rc;

    if (!ca_can_edit(w))
        return GE_PERM;
    if (!ours())
        return app_clip_want(CLIP_CELLS) == GE_OK ? paste_cells(w, values)
                                                  : paste_text(w);
    ca_sel(w, &to);
    rows = (u16)(clip.r.r1 - clip.r.r0 + 1);
    cols = (u16)(clip.r.c1 - clip.r.c0 + 1);
    /* A larger selection is filled if it is a multiple; one cell with it all. */
    nr = (u16)(to.r1 - to.r0 + 1);
    nc = (u16)(to.c1 - to.c0 + 1);
    if (w->whole || nr % rows || nc % cols || clip.cut) {
        nr = rows;
        nc = cols;
    }
    if (to.r0 + (u32)nr > FM_ROWS || to.c0 + nc > FM_COLS)
        return ca_changed_rc(w, GE_TOOBIG);
    to.r1 = (u16)(to.r0 + nr - 1);
    to.c1 = (u8)(to.c0 + nc - 1);
    at.sheet = w->sheet;
    at.row = to.r0;
    at.col = to.c0;
    ca_begin(&e, w->d->doc);
    e.lost = ca_clip_filled(w->d->b, &to);
    if (clip.cut && !values && clip.d == w->d &&
        clip.rev == doc_revision(w->d->doc)) {
        /* Those that move themselves are not lost. */
        both.sheet = to.sheet;
        both.r0 = GUS_MAX(to.r0, clip.r.r0);
        both.c0 = GUS_MAX(to.c0, clip.r.c0);
        both.r1 = GUS_MIN(to.r1, clip.r.r1);
        both.c1 = GUS_MIN(to.c1, clip.r.c1);
        if (to.sheet == clip.r.sheet && both.r0 <= both.r1 &&
            both.c0 <= both.c1)
            e.lost -= ca_clip_filled(w->d->b, &both);
        ca_move(&e, &clip.r, &at);
        rc = ca_end(&e);
        if (rc == GE_OK)
            ca_clip_free();
    } else {
        ca_clear(&e, &to, CA_CONTENT | (values ? 0 : CA_LOOKS_TOO));
        for (i = 0; i < nr; i = (u16)(i + rows))
            for (k = 0; k < nc; k = (u16)(k + cols)) {
                at.row = (u16)(to.r0 + i);
                at.col = (u8)(to.c0 + k);
                put_block(w, &e, &at, values);
            }
        rc = ca_end(&e);
        clip.cut = 0;
    }
    return pasted(w, rc, &to, e.lost);
}

/* ================= changes ================= */

static int undo(CaWin *w, int redo)
{
    const FmRange *l = &w->d->last;
    int rc;

    tui_progress_begin(tui_str(redo ? STR_CA_REDO : STR_CA_UNDO),
                       tui_str(STR_CA_WORKING));
    rc = redo ? doc_redo(w->d->doc) : doc_undo(w->d->doc);
    tui_progress_end();

    if (rc == GE_NOTFOUND) {
        tui_status_msg(tui_str(redo ? STR_CA_NO_REDO : STR_CA_NO_UNDO));
        return rc;
    }
    if (rc != GE_OK)
        return ca_changed_rc(w, rc);
    /* Show where. */
    if (ca_sheet(w->d->b, l->sheet) != NULL) {
        if (l->sheet != w->sheet)
            ca_sheet_to(w, l->sheet);
        ca_goto(w, l->r0, l->c0, 0);
    }
    return rc;
}

static int fill(CaWin *w, int right)
{
    FmRange r;
    CaEdit e;

    ca_sel(w, &r);
    if (w->whole)
        (void)trim(w, &r);
    /* One cell is filled from its neighbour. */
    if (r.r0 == r.r1 && !right && r.r0 > 0)
        r.r0--;
    if (r.c0 == r.c1 && right && r.c0 > 0)
        r.c0--;
    ca_begin(&e, w->d->doc);
    ca_fill(&e, &r, right);
    return ca_changed_rc(w, ca_end(&e));
}

/* Numbers that go on as the first two do; from one, by 1. */
static int fill_series(CaWin *w)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    FmRange r;
    FmCell at;
    CaCell a, b;
    CaEdit e;
    FmNum x, step, y;
    u16 i, n;
    int down, bad;

    ca_sel(w, &r);
    if (w->whole)
        (void)trim(w, &r);
    down = r.r1 > r.r0;
    n = (u16)(down ? r.r1 - r.r0 + 1 : r.c1 - r.c0 + 1);
    (void)ca_st_value(&s->st, r.r0, r.c0, &a);
    (void)ca_st_value(&s->st, (u16)(r.r0 + down), (u16)(r.c0 + !down), &b);
    if (n < 2 || (a.v.type != FMV_INT && a.v.type != FMV_NUM)) {
        tui_status_msg(tui_str(STR_CA_SERIES));
        return GE_RANGE;
    }
    x = a.v.u.n;
    if (a.v.type == FMV_INT)
        fm_from_i32(&x, a.v.u.i);
    fm_from_i32(&step, 1);
    if (b.v.type == FMV_INT || b.v.type == FMV_NUM) {
        y = b.v.u.n;
        if (b.v.type == FMV_INT)
            fm_from_i32(&y, b.v.u.i);
        if (fm_sub(&step, &y, &x))
            return ca_changed_rc(w, GE_RANGE);
    }
    ca_begin(&e, w->d->doc);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    for (i = 1, bad = 0; i < n && !bad; i++) {
        /* first + i * step: errors do not add up */
        fm_from_i32(&y, i);
        bad = fm_mul(&y, &y, &step) || fm_add(&y, &y, &x);
        at.row = (u16)(r.r0 + (down ? i : 0));
        at.col = (u8)(r.c0 + (down ? 0 : i));
        (void)ca_st_value(&s->st, at.row, at.col, &b);
        a.flags = 0;
        a.clen = 0;
        a.look = b.look ? b.look : a.look;
        fm_val_set(&a.v, &y);
        if (!bad)
            ca_put(&e, &at, &a);
    }
    return ca_changed_rc(w, ca_end(&e));
}

static int clear(CaWin *w, int what)
{
    FmRange r;
    CaEdit e;

    ca_sel(w, &r);
    ca_begin(&e, w->d->doc);
    ca_clear(&e, &r, what);
    return ca_changed_rc(w, ca_end(&e));
}

/* Rows or columns, as many as are selected. */
static int insert(CaWin *w, int cols, int del)
{
    FmRange r;
    CaEdit e;

    ca_sel(w, &r);
    if (w->whole & (cols ? CW_ROWS : CW_COLS)) {
        tui_status_msg(tui_str(STR_CA_ALL_SEL));
        return GE_RANGE;
    }
    ca_begin(&e, w->d->doc);
    ca_shift(&e, r.sheet, cols, del, cols ? r.c0 : r.r0,
             (u16)(cols ? r.c1 - r.c0 + 1 : r.r1 - r.r0 + 1));
    return ca_changed_rc(w, ca_end(&e));
}

static int format(CaWin *w, const char *fmt, u8 mask, u8 bits)
{
    FmRange r;
    CaEdit e;

    ca_sel(w, &r);
    ca_begin(&e, w->d->doc);
    ca_format(&e, &r, fmt, mask, bits);
    return ca_changed_rc(w, ca_end(&e));
}

static u8 bits_here(const CaWin *w)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    CaCell c;

    (void)ca_st_value(&s->st, w->row, w->col, &c);
    return ca_look_get(w->d->b, ca_look_at(s, w->col, c.look))->bits;
}

/* The width the longest text of each selected column needs. */
static int best_width(CaWin *w)
{
    char *const buf = ca_room->cmd_text;
    CaBook *b = w->d->b;
    CaSheet *s = ca_sheet(b, w->sheet);
    FmRange r, one;
    FmCell at;
    CaCell c;
    CaCol col;
    CaEdit e;
    u16 k, n, most;
    u8 flags;

    ca_sel(w, &r);
    r.r0 = 0;
    r.r1 = FM_ROWS - 1;
    if (!trim(w, &r))
        return GE_OK;
    ca_begin(&e, w->d->doc);
    for (k = r.c0; k <= r.c1; k++) {
        one = r;
        one.c0 = one.c1 = (u8)k;
        at.sheet = r.sheet;
        at.row = 0;
        at.col = (u8)k;
        for (most = 0; at.row <= one.r1 &&
                 ca_st_next(&s->st, &one, &at, CA_FILLED, &flags); at.row++) {
            (void)ca_st_value(&s->st, at.row, k, &c);
            n = ca_show(b, s, k, &c, 0, buf, FM_TEXT_MAX + 1, NULL);
            most = GUS_MAX(most, n);
        }
        if (most == 0)
            continue;
        ca_col_get(s, k, &col);
        col.width = (u8)GUS_MIN(most + 1, CA_WIDTH_MAX);
        ca_col(&e, r.sheet, k, &col);
    }
    return ca_changed_rc(w, ca_end(&e));
}

int ca_set_width(CaWin *w, u16 width)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    FmRange r;
    CaCol col;
    CaEdit e;
    u16 k;

    ca_sel(w, &r);
    ca_begin(&e, w->d->doc);
    for (k = r.c0; k <= r.c1; k++) {
        ca_col_get(s, k, &col);
        col.width = (u8)width;
        ca_col(&e, r.sheet, k, &col);
    }
    return ca_changed_rc(w, ca_end(&e));
}

/* ================= sheets ================= */

static int sheet_step(CaWin *w, int by)
{
    const CaBook *b = w->d->b;
    int at = ca_sheet_place(b, w->sheet) + by;

    if (at < 0 || at >= b->nsheets) {
        tui_status_msg(tui_str(STR_CA_NO_SHEET));
        return GE_NOTFOUND;
    }
    ca_sheet_to(w, b->order[at]);
    return GE_OK;
}

static int sheet_new(CaWin *w)
{
    CaBook *b = w->d->b;
    char name[FM_NAME_MAX + 1];
    int id = ca_sheet_free_id(b), rc;
    u16 n = b->nsheets;
    CaEdit e;

    if (id < 0)
        return ca_changed_rc(w, ca_no_number(b));
    do
        gus_fmt(name, sizeof name, tui_str(STR_CA_SHEET), (unsigned)++n);
    while (ca_sheet_find(b, name, (u16)strlen(name)) >= 0);
    ca_begin(&e, w->d->doc);
    ca_set_sheet(&e, (u8)id, name, ca_sheet_place(b, w->sheet) + 1);
    rc = ca_end(&e);
    if (rc == GE_OK)
        ca_sheet_to(w, (u8)id);
    return ca_changed_rc(w, rc);
}

static int sheet_rename(CaWin *w, const char *name)
{
    char buf[FM_NAME_MAX + 1];
    CaBook *b = w->d->b;
    CaEdit e;
    int k;

    gus_strlcpy(buf, name != NULL ? name : ca_sheet(b, w->sheet)->name,
                sizeof buf);
    if (name == NULL && tui_prompt(tui_str(STR_CA_RENAME),
                                   tui_str(STR_CA_NAME), buf,
                                   sizeof buf) != IDOK)
        return GE_CANCEL;
    k = ca_sheet_find(b, buf, (u16)strlen(buf));
    if (!ca_sheet_name_ok(buf) || (k >= 0 && k != w->sheet)) {
        tui_msgbox(tui_str(STR_CA_RENAME), tui_str(STR_CA_BAD_SHEET),
                   TUI_MB_OK);
        return GE_FORMAT;
    }
    ca_begin(&e, w->d->doc);
    ca_set_sheet(&e, w->sheet, buf, ca_sheet_place(b, w->sheet));
    k = ca_changed_rc(w, ca_end(&e));
    w->due = 2;
    return k;
}

static int sheet_delete(CaWin *w)
{
    CaBook *b = w->d->b;
    const CaSheet *s = ca_sheet(b, w->sheet);
    int at = ca_sheet_place(b, w->sheet), rc;
    u8 id = w->sheet;
    CaEdit e;

    if (b->nsheets < 2) {
        tui_status_msg(tui_str(STR_CA_LAST_SHEET));
        return GE_RANGE;
    }
    if (s->st.cells &&
        tui_msgboxf(tui_str(STR_CA_CALCNAME), TUI_MB_YESNO,
                    tui_str(STR_CA_ASK_DELETE), s->name) != IDYES)
        return GE_CANCEL;
    ca_sheet_to(w, b->order[at ? at - 1 : 1]);
    ca_begin(&e, w->d->doc);
    ca_set_sheet(&e, id, NULL, -1);
    rc = ca_end(&e);
    if (rc != GE_OK)
        ca_sheet_to(w, id);
    return ca_changed_rc(w, rc);
}

static int sheet_move(CaWin *w, int by)
{
    CaBook *b = w->d->b;
    int at = ca_sheet_place(b, w->sheet) + by;
    CaEdit e;

    if (at < 0 || at >= b->nsheets)
        return sheet_step(w, by);
    ca_begin(&e, w->d->doc);
    ca_set_sheet(&e, w->sheet, NULL, at);
    at = ca_changed_rc(w, ca_end(&e));
    w->due = 2;
    return at;
}

static int freeze(CaWin *w)
{
    CaBook *b = w->d->b;
    char buf[16];
    CaEdit e;
    const int was = ca_prop(b, w->sheet, "freeze") != NULL;

    if (!was && ((w->row == 0 && w->col == 0) || w->row > 15 ||
                 w->col > 15)) {
        tui_status_msg(tui_str(STR_CA_FREEZE));
        return GE_RANGE;
    }
    gus_fmt(buf, sizeof buf, "%u %u", (unsigned)w->row, (unsigned)w->col);
    ca_begin(&e, w->d->doc);
    ca_set_prop(&e, w->sheet, "freeze", was ? NULL : buf);
    w->due = 2;
    return ca_changed_rc(w, ca_end(&e));
}

static int print_area(CaWin *w)
{
    char buf[24];
    FmRange r;
    CaEdit e;
    const int clear_it = !w->sel;

    ca_sel(w, &r);
    (void)ca_range_text(w->d->b, &r, 0, 0, buf, sizeof buf);
    ca_begin(&e, w->d->doc);
    ca_set_prop(&e, w->sheet, "print", clear_it ? NULL : buf);
    tui_status_msg(tui_str(clear_it ? STR_CA_AREA_ALL : STR_CA_AREA_SET));
    return ca_changed_rc(w, ca_end(&e));
}

/* =SUM( of the numbers above, or else at the left. */
static int sum(CaWin *w)
{
    CaStore *s = &ca_sheet(w->d->b, w->sheet)->st;
    CaCell c;
    char buf[24];
    u16 a, n;
    int left;

#define NUM(r, k) (ca_st_value(s, r, k, &c), \
                   c.v.type == FMV_INT || c.v.type == FMV_NUM || \
                   (c.flags & CE_CODE))
    for (a = w->row; a > 0 && NUM((u16)(a - 1), w->col); a--)
        ;
    left = a == w->row;
    if (left)
        for (a = w->col; a > 0 && NUM(w->row, (u16)(a - 1)); a--)
            ;
#undef NUM
    if (a == (left ? w->col : w->row)) {
        tui_status_msg(tui_str(STR_CA_NO_SUM));
        return GE_NOTFOUND;
    }
    n = (u16)fm_col_name(left ? a : w->col, buf);
    n = (u16)(n + gus_utoa((left ? w->row : a) + 1UL, buf + n));
    buf[n++] = ':';
    n = (u16)(n + fm_col_name((u16)(w->col - left), buf + n));
    n = (u16)(n + gus_utoa(w->row + (left ? 1UL : 0UL), buf + n));
    ca_line_begin(w, CM_ENTER, '=');
    if (w->mode == CM_READY)
        return GE_PERM;
    ca_line_insert(w, "SUM(", 4);
    ca_line_insert(w, buf, n);
    ca_line_insert(w, ")", 1);
    return GE_OK;
}

/* ================= files ================= */

static int file_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    char *const path = ca_room->cmd_path;

    switch (cmd) {
    case CMD_FILE_NEW:
        return app_new("calc");
    case CMD_FILE_OPEN:
        if (arg->str != NULL)
            return app_open(arg->str);
        ca_doc_path_for(w->d, path, GUS_PATH_MAX, "gc");
        if (tui_file_dialog(tui_str(STR_CA_OPEN), path, GUS_PATH_MAX,
                            CA_OPENS, TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        return app_open(path);
    case CMD_FILE_CLOSE:
        return tui_cmd(CMD_WINDOW_CLOSE, NULL);
    case CMD_FILE_SAVE:
        return ca_doc_save(w->d);
    case CMD_FILE_SAVEAS:
        return ca_doc_save_as(w->d, arg->str);
    case CMD_FILE_TITLE:
        if (app_doc_title_ask(w->d->doc) == GE_OK)
            ca_titles(w->d);
        return GE_OK;
    case CMD_FILE_IMPORT:
        if (arg->str != NULL)
            return ca_import(arg->str);
        ca_doc_path_for(w->d, path, GUS_PATH_MAX, "csv");
        if (tui_file_dialog(tui_str(STR_CA_IMPORT), path, GUS_PATH_MAX,
                            CA_IMPORTS, TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        return ca_import(path);
    case CMD_FILE_EXPORT:
        return ca_export(w, arg->str);
    }
    return GE_UNSUPPORTED;
}

/* ================= all commands ================= */

/* Those that change the workbook. */
static int edits(u16 cmd)
{
    static const u16 list[] = {
        CMD_EDIT_CUT, CMD_EDIT_PASTE, CMD_EDIT_UNDO, CMD_EDIT_REDO,
        CMD_EDIT_DELETE, CMD_EDIT_BACKSPACE, CMD_EDIT_REPLACE,
        CMD_CALC_EDIT, CMD_CALC_SUM, CMD_CALC_PASTEVALUES,
        CMD_CALC_FILL_DOWN, CMD_CALC_FILL_RIGHT, CMD_CALC_FILL_SERIES,
        CMD_CALC_CLEAR_ALL, CMD_CALC_CLEAR_FORMAT, CMD_CALC_INSERT,
        CMD_CALC_DELETE, CMD_CALC_INSERT_ROWS,
        CMD_CALC_INSERT_COLS, CMD_CALC_DELETE_ROWS, CMD_CALC_DELETE_COLS,
        CMD_CALC_FORMAT, CMD_CALC_USEFORMAT, CMD_TEXT_BOLD, CMD_PARA_LEFT,
        CMD_PARA_CENTER, CMD_PARA_RIGHT, CMD_PARA_ALIGN, CMD_CALC_WIDTH,
        CMD_CALC_BESTWIDTH, CMD_CALC_SHEET_NEW, CMD_CALC_SHEET_RENAME,
        CMD_CALC_SHEET_DELETE, CMD_CALC_SHEET_LEFT, CMD_CALC_SHEET_RIGHT,
        CMD_CALC_SORT, CMD_CALC_NAMES, CMD_CALC_MANUAL, CMD_CALC_FREEZE,
        CMD_CALC_PRINTAREA, CMD_FILE_PAGESETUP, CMD_CALC_CHART_NEW,
        CMD_CALC_NOTE_DELETE, CMD_CALC_VALIDATION, CMD_CALC_CHOOSE,
        CMD_CALC_LOCKED, CMD_CALC_HIDEFORMULA, CMD_CALC_PROTECT,
        CMD_CALC_FILTER, CMD_CALC_FILTER_COLUMN, CMD_CALC_FILTER_AGAIN,
        CMD_CALC_SUBTOTALS, CMD_CALC_SUBTOTALS_REMOVE, CMD_CALC_FOLD,
        CMD_CALC_FOLD_ALL, CMD_CALC_FOLD_NONE, CMD_CALC_CONDITIONAL,
        CMD_FILE_SAVEVERSION
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(list); i++)
        if (list[i] == cmd)
            return 1;
    return 0;
}

/* While an entry is typed. Returns 0 if the entry is to be finished first. */
static int while_typing(CaWin *w, u16 cmd)
{
    u8 buf[128];
    u16 n, i;

    switch (cmd) {
    case CMD_CALC_EDIT:
        w->mode = (u8)(w->mode == CM_EDIT ? CM_ENTER : CM_EDIT);
        w->due |= 1;
        return 1;
    case CMD_CALC_ABS:
        ca_line_abs(w);
        return 1;
    case CMD_CALC_CHOOSE:               /* in a formula from the helper's list */
        if (w->text[0] != '=' || tui_linear)
            return 0;
        w->fh_shut = 0;                 /* also what Esc has closed */
        ca_fhelp_idle(w);
        if (w->fhelp == NULL)
            scr_bell();
        return 1;
    case CMD_EDIT_PASTE:
        n = ed_clip_text(0, buf, sizeof buf);
        for (i = 0; i < n && buf[i] != '\n'; i++)
            if (buf[i] < ' ')
                buf[i] = ' ';
        ca_line_insert(w, (const char *)buf, i);
        return 1;
    }
    return 0;
}

int ca_command(CaWin *w, u16 cmd, const TuiArg *arg)
{
    CaBook *b = w->d->b;
    CaWin *n;
    FmRange r;
    CaEdit e;
    int rc = ca_more_command(w, cmd, arg);

    if (rc != GE_UNSUPPORTED)
        return rc;
    if (w->mode != CM_READY) {
        if (while_typing(w, cmd))
            return GE_OK;
        if (ca_cmd_state(w, cmd) == TUI_CS_UNKNOWN)
            return GE_UNSUPPORTED;      /* not ours: a menu, the clock */
        if (!ca_line_accept(w))
            return GE_OK;
        if (ca_move_command(w, cmd))
            return GE_OK;
    }
    if (edits(cmd) && !ca_can_edit(w))
        return GE_PERM;
    rc = file_command(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = ca_dialog(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = ca_note_command(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = ca_filt_command(w, cmd, arg);
#ifdef GUS_FULL
    if (rc == GE_UNSUPPORTED)
        rc = ca_vers_command(w, cmd, arg);
#endif
    if (rc != GE_UNSUPPORTED)
        return rc;
    switch (cmd) {
    case CMD_EDIT_UNDO:
        return undo(w, 0);
    case CMD_EDIT_REDO:
        return undo(w, 1);
    case CMD_EDIT_CUT:
        return copy(w, 1);
    case CMD_EDIT_COPY:
        return copy(w, 0);
    case CMD_EDIT_PASTE:
        return paste(w, 0);
    case CMD_CALC_PASTEVALUES:
        return paste(w, 1);
    case CMD_EDIT_DELETE:
    case CMD_EDIT_BACKSPACE:
        return clear(w, CA_CONTENT);
    case CMD_CALC_CLEAR_ALL:
        return clear(w, CA_CONTENT | CA_LOOKS_TOO);
    case CMD_CALC_CLEAR_FORMAT:
        return clear(w, CA_LOOKS_TOO);
    case CMD_EDIT_SELECTALL:
        ca_range_set(&r, w->sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        ca_select(w, &r);
        return GE_OK;
    case CMD_CALC_SELECT_ROW:
        ca_sel(w, &r);
        ca_range_set(&r, w->sheet, r.r0, 0, r.r1, FM_COLS - 1);
        ca_select(w, &r);
        return GE_OK;
    case CMD_CALC_SELECT_COL:
        ca_sel(w, &r);
        ca_range_set(&r, w->sheet, 0, r.c0, FM_ROWS - 1, r.c1);
        ca_select(w, &r);
        return GE_OK;
    case CMD_EDIT_EXTEND:
        w->extend = !w->extend;
        w->due |= 1;
        return GE_OK;
    case CMD_EDIT_FINDNEXT:
        return ca_find_again(w, 0);
    case CMD_EDIT_FINDPREV:
        return ca_find_again(w, 1);
    case CMD_VIEW_NEWWINDOW:
        rc = ca_win_open(w->d, &n);
        if (rc != GE_OK) {
            tui_error(tui_str(STR_CA_CANNOT_WINDOW), rc);
            return rc;
        }
        ca_sheet_to(n, w->sheet);
        ca_goto(n, w->row, w->col, 0);
        app_view_msg(w->d->doc, w->win);
        return rc;
    case CMD_CALC_EDIT:
        ca_line_begin(w, CM_EDIT, 0);
        return GE_OK;
    case CMD_CALC_ABS:
        tui_status_msg(tui_str(STR_CA_NO_REF));
        return GE_OK;
    case CMD_CALC_SUM:
        return sum(w);
    case CMD_CALC_NOW:
        ca_calc_all(b);
        ca_status_due(w->d);
        return GE_OK;
    case CMD_CALC_MANUAL:
        ca_begin(&e, w->d->doc);
        ca_set_prop(&e, CA_BOOK, "calc", b->manual ? NULL : "manual");
        return ca_changed_rc(w, ca_end(&e));
    case CMD_CALC_FILL_DOWN:
        return fill(w, 0);
    case CMD_CALC_FILL_RIGHT:
        return fill(w, 1);
    case CMD_CALC_FILL_SERIES:
        return fill_series(w);
    case CMD_CALC_INSERT:
        return insert(w, w->whole & CW_COLS, 0);
    case CMD_CALC_DELETE:
        return insert(w, w->whole & CW_COLS, 1);
    case CMD_CALC_INSERT_ROWS:
        return insert(w, 0, 0);
    case CMD_CALC_INSERT_COLS:
        return insert(w, 1, 0);
    case CMD_CALC_DELETE_ROWS:
        return insert(w, 0, 1);
    case CMD_CALC_DELETE_COLS:
        return insert(w, 1, 1);
    case CMD_CALC_USEFORMAT:
        if (arg->str == NULL || !fm_format_ok(arg->str))
            return GE_FORMAT;
        return format(w, arg->str, 0, 0);
    case CMD_TEXT_BOLD:
        return format(w, NULL, CL_BOLD, bits_here(w) & CL_BOLD ? 0
                                                               : CL_BOLD);
    case CMD_PARA_LEFT:
        return format(w, NULL, CL_ALIGN, FM_ALIGN_LEFT);
    case CMD_PARA_CENTER:
        return format(w, NULL, CL_ALIGN, FM_ALIGN_CENTER);
    case CMD_PARA_RIGHT:
        return format(w, NULL, CL_ALIGN, FM_ALIGN_RIGHT);
    case CMD_PARA_ALIGN:
        return format(w, NULL, CL_ALIGN, FM_ALIGN_AUTO);
    case CMD_CALC_BESTWIDTH:
        return best_width(w);
    case CMD_CALC_SHEET_NEXT:
        return sheet_step(w, 1);
    case CMD_CALC_SHEET_PREV:
        return sheet_step(w, -1);
    case CMD_CALC_SHEET_NEW:
        return sheet_new(w);
    case CMD_CALC_SHEET_RENAME:
        return sheet_rename(w, arg->str);
    case CMD_CALC_SHEET_DELETE:
        return sheet_delete(w);
    case CMD_CALC_SHEET_LEFT:
        return sheet_move(w, -1);
    case CMD_CALC_SHEET_RIGHT:
        return sheet_move(w, 1);
    case CMD_CALC_FREEZE:
        return freeze(w);
    case CMD_CALC_SPLIT:
        return ca_split(w);
    case CMD_CALC_PANE:
        return ca_pane_next(w);
    case CMD_CALC_LOCKED:
        return format(w, NULL, CL_UNLOCKED,
                      bits_here(w) & CL_UNLOCKED ? 0 : CL_UNLOCKED);
    case CMD_CALC_HIDEFORMULA:
        return format(w, NULL, CL_HIDDEN,
                      bits_here(w) & CL_HIDDEN ? 0 : CL_HIDDEN);
    case CMD_CALC_PRINTAREA:
        return print_area(w);
    case CMD_CALC_CHART_NEW:
        return ca_chart_new(w, arg != NULL ? arg->str : NULL);
    case CMD_CALC_CHART_LIST:
        return ca_chart_list(w);
    }
    return GE_UNSUPPORTED;
}

u8 ca_cmd_state(CaWin *w, u16 cmd)
{
    const CaBook *b = w->d->b;
    const Doc *doc = w->d->doc;
    const int edit = !doc_read_only(doc);
    int on = 1, check = 0;
    const int more = ca_more_state(w, cmd);

    if (more >= 0)
        return (u8)(edit ? more : 0);
    switch (cmd) {
    case CMD_EDIT_UNDO:
        on = doc_can_undo(doc);
        break;
    case CMD_EDIT_REDO:
        on = doc_can_redo(doc);
        break;
    case CMD_FILE_SAVE:
        on = edit && (w->d->number || doc_modified(doc));
        break;
    case CMD_CALC_MANUAL:
        check = b->manual;
        break;
    case CMD_CALC_FREEZE:
        check = w->frow || w->fcol;
        break;
    case CMD_TEXT_BOLD:
        check = bits_here(w) & CL_BOLD;
        break;
    case CMD_CALC_LOCKED:
        check = !(bits_here(w) & CL_UNLOCKED);
        break;
    case CMD_CALC_HIDEFORMULA:
        check = bits_here(w) & CL_HIDDEN;
        break;
    case CMD_CALC_PROTECT:
        check = ca_prop(b, w->sheet, "protect") != NULL;
        break;
    case CMD_CALC_FILTER:
        check = ca_prop(b, w->sheet, "filter") != NULL;
        break;
    case CMD_CALC_MARKS:
        check = w->marks;
        break;
    case CMD_CALC_SPLIT:
        check = w->split;
        break;
    case CMD_CALC_PANE:
        on = w->split;
        break;
    case CMD_CALC_SHEET_DELETE:
        on = b->nsheets > 1;
        break;
    case CMD_CALC_ABS:
        on = w->mode != CM_READY;
        break;
    case CMD_FILE_NEW:
    case CMD_FILE_OPEN:
    case CMD_FILE_CLOSE:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_TITLE:
    case CMD_FILE_IMPORT:
    case CMD_FILE_EXPORT:
    case CMD_FILE_PRINT:
    case CMD_VIEW_NEWWINDOW:
    case CMD_EDIT_COPY:
    case CMD_EDIT_SELECTALL:
    case CMD_EDIT_EXTEND:
    case CMD_EDIT_FIND:
    case CMD_EDIT_FINDNEXT:
    case CMD_EDIT_FINDPREV:
    case CMD_EDIT_GOTO:
#ifdef GUS_FULL
    case CMD_LINK_COPY:
#endif
    case CMD_CALC_SELECT_ROW:
    case CMD_CALC_SELECT_COL:
    case CMD_CALC_NOW:
    case CMD_CALC_SHEET_NEXT:
    case CMD_CALC_SHEET_PREV:
    case CMD_CALC_SHEET_LIST:
    case CMD_CALC_CHART_LIST:
    case CMD_CALC_NOTE:
    case CMD_CALC_NOTE_LIST:
    case CMD_CALC_HISTORY:
    case CMD_FILE_VERSIONS:
        break;
    default:
        if (!edits(cmd))
            return (u8)((cmd >= CMD_EDIT_LEFT &&
                         cmd <= CMD_EDIT_SELECT_BOTTOM) ||
                        cmd == CMD_EDIT_PARAUP || cmd == CMD_EDIT_PARADOWN ||
                        cmd == CMD_EDIT_SELECT_PARAUP ||
                        cmd == CMD_EDIT_SELECT_PARADOWN
                        ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
    }
    if (edits(cmd))
        on = on && edit;
    return (u8)((on ? TUI_CS_ENABLED : 0) | (check ? TUI_CS_CHECKED : 0));
}
