/* cdmain.c -- Cards as a module of the session: the window of an address
 * book, with the list on the left and the highlighted card on the right.
 *
 * On a serial line moving the highlight sends only the two names: the card
 * and the count follow when the user pauses. */
#include "appclip.h"
#include "cd_int.h"
#include "gusedit.h"
#include "apppeers.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WIDE 64                 /* a narrower window has no room for a card */
#define HEAD 1                  /* rows above the list: what is shown */

CdWin *cd_wins;

static int create(void **m)
{
    return rec_type_create(m, tui_str(STR_CD_SCHEMA));
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CD_SCHEMA));
}

const DocType cd_type = { "cards", "grf", create, load, REC_TYPE_REST };

/* ================= places and painting ================= */

/* Width of the list; *right is the column of the card, 0 without one. */
static int list_width(const CdWin *w, int *right)
{
    int width = tui_win_width(w->win), left = width * 3 / 5;

    *right = width >= WIDE ? left + 2 : 0;
    return width >= WIDE ? left : width;
}

static void layout(CdWin *w)
{
    int right, n = list_width(w, &right);

    rec_list_place(&w->list, 0, HEAD, n, tui_win_height(w->win) - HEAD);
    tui_win_invalidate(w->win, 0, 0, 0, 0);
}

static void hint(const CdWin *w)
{
    static const u16 cmds[] = {
        CMD_CARDS_EDIT, CMD_CARDS_ADD, CMD_CARDS_DELETE, CMD_CARDS_FIND,
        CMD_CARDS_CATEGORY
    };
    char key[GUS_COUNT(cmds)][12], buf[120];
    u16 i;

    for (i = 0; i < GUS_COUNT(cmds); i++)
        tui_key_label(cmds[i], KC_CARDS, key[i], sizeof key[i]);
    if (w->finding || w->find[0] || w->tag[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_CD_HINT_FIND), key[0],
                tui_esc_name());
    else
        gus_fmt(buf, sizeof buf, tui_str(STR_CD_HINT), key[0], key[1], key[2],
                key[3], key[4]);
    tui_status_hint(buf);
}

static void put_cursor(CdWin *w)
{
    char buf[80];

    if (!w->finding) {
        rec_list_cursor(&w->list);
        return;
    }
    gus_fmt(buf, sizeof buf, tui_str(STR_CD_FIND), w->find);
    tui_win_cursor(w->win, (int)strlen(buf), 0, 1);
}

static void paint_head(CdWin *w)
{
    char buf[120], key[12];
    int n, k, width = tui_win_width(w->win);

    buf[0] = 0;
    if (w->finding || w->find[0])
        gus_fmt(buf, sizeof buf, tui_str(STR_CD_FIND), w->find);
    if (w->tag[0]) {
        gus_strlcat(buf, buf[0] ? "   " : "", sizeof buf);
        n = (int)strlen(buf);
        gus_fmt(buf + n, (u16)(sizeof buf - n), tui_str(STR_CD_SHOWN),
                w->tag);
    }
    if (buf[0] == 0)
        gus_strlcpy(buf, tui_str(STR_CD_ALL), sizeof buf);
    n = GUS_MIN((int)strlen(buf), width);
    tw_putn(w->win, 0, 0, (const u8 *)buf, n, tui_attr(TR_TEXT));
    tw_fill(w->win, n, 0, width - n, 1, ' ', tui_attr(TR_TEXT));
    if (!w->find[0] && !w->tag[0])
        return;
    /* At the right, where it stays while one types. */
    tui_key_label(CMD_CARDS_ALL, KC_CARDS, key, sizeof key);
    k = (int)gus_fmt(buf, sizeof buf, tui_str(STR_CD_CLEAR), key);
    if (key[0] && n + 2 + k <= width)
        tw_puts(w->win, width - k, 0, buf, tui_attr(TR_TEXT_DIM));
}

static void paint(TuiWin *win)
{
    CdWin *w = (CdWin *)tui_win_data(win);
    int x0, x1, y0, y1, right, n = list_width(w, &right);
    int h = tui_win_height(win) - HEAD;

    tw_dirty_rows(win, &y0, &y1);
    tw_dirty_cols(win, &x0, &x1);
    if (y0 < HEAD)
        paint_head(w);
    rec_list_paint(&w->list);
    if (right == 0 || x1 <= n)
        return;
    tw_fill(win, n, HEAD, 1, h, SG_VLINE, tui_attr(TR_TEXT_DIM));
    tw_fill(win, n + 1, HEAD, 1, h, ' ', tui_attr(TR_TEXT));
    if (rec_list_at(&w->list) != REC_NONE &&
        cd_is_group(w->book->set, &w->map, rec_list_at(&w->list)))
        cd_group_paint(w, rec_list_at(&w->list), right, HEAD,
                       tui_win_width(win) - right, h);
    else
        rec_detail_paint(win, w->book->set, rec_list_at(&w->list), right,
                         HEAD, tui_win_width(win) - right, h);
}

/* The first column is the whole name. */
static void cell(void *ctx, RecNo no, int col, char *buf, u16 size)
{
    const CdWin *w = (const CdWin *)ctx;

    if (col == 0)
        cd_sort_name(w->book->set, &w->map, no, buf, size);
    else
        rec_get(w->book->set, no, w->list.col[col].field, buf, size);
}

/* The card on the right is of another record now. */
static void moved(void *ctx)
{
    CdWin *w = (CdWin *)ctx;

    w->due = 1;
}

static void show_details(CdWin *w)
{
    char buf[60], what[16], people[APP_MARKS];
    int right;

    w->due = 0;
    (void)list_width(w, &right);
    if (right)
        tui_win_invalidate(w->win, right, HEAD, tui_win_width(w->win) - right,
                           tui_win_height(w->win) - HEAD);
    w->sign = (char)rec_book_sign(w->book);
    if (tui_win_active() != w->win)
        return;
    gus_fmt(what, sizeof what, tui_str(STR_CD_COUNT),
            (unsigned)rec_view_count(w->view),
            (unsigned)rec_count(w->book->set));
    app_marks(w->book->doc, people);
    gus_fmt(buf, sizeof buf, tui_str(STR_REC_FIELDS), what, people,
            app_state(w->book->doc, w->sign));
    tui_status_info(buf);
}

/* ================= what is shown ================= */

static void apply_filter(CdWin *w)
{
    RecFilter f;

    memset(&f, 0, sizeof f);
    if (w->find[0])
        cd_find_test(&f, w->book->set, w->find);
    if (w->tag[0])
        rec_filter_add(&f, REC_TAGGED, w->map.f[CF_CAT], w->tag);
    (void)rec_book_did(w->book, rec_view_filter(w->view, &f));
    tui_win_invalidate(w->win, 0, 0, 0, HEAD);
    put_cursor(w);
    if (!w->finding && tui_win_active() == w->win)
        hint(w);
}

static void find_mode(CdWin *w, int on)
{
    if (w->finding == on)
        return;
    w->finding = (u8)on;
    if (tui_win_active() == w->win)
        hint(w);
    tui_win_invalidate(w->win, 0, 0, 0, HEAD);
    put_cursor(w);
}

/* A key while the text to be found is typed. Returns 0 if it has another
 * use. */
static int find_key(CdWin *w, u16 key)
{
    u16 n = (u16)strlen(w->find);

    if (key == SK_BKSP) {
        if (n == 0) {
            find_mode(w, 0);
            return 1;
        }
        tui_tag_back(w->find);
    } else if (key >= ' ' && key < 256 && n < sizeof w->find - 1) {
        w->find[n] = (char)key;
        w->find[n + 1] = 0;
    } else {
        return 0;
    }
    apply_filter(w);
    return 1;
}

static void show_all(CdWin *w)
{
    w->find[0] = w->tag[0] = 0;
    w->finding = 0;
    apply_filter(w);
}

#define TAGS_MAX 40

static void choose_tag(CdWin *w)
{
    const char *item[TAGS_MAX + 1];
    char all[40];
    char *buf = (char *)mem_palloc(1000), *p;
    int n = 1, i;

    if (buf == NULL) {
        (void)rec_book_did(w->book, GE_NOMEM);
        return;
    }
    rec_tags(w->book->set, w->map.f[CF_CAT], buf, 1000);
    gus_strlcpy(all, tui_str(STR_CD_ALL_TAGS), sizeof all);
    item[0] = all;
    for (p = buf; *p && n <= TAGS_MAX; n++) {
        item[n] = p;
        while (*p && *p != '\n')
            p++;
        if (*p)
            *p++ = 0;
    }
    i = tui_pick(tui_str(STR_CD_CATEGORY), item, n, 0);
    if (i >= 0) {
        gus_strlcpy(w->tag, i ? item[i] : "", sizeof w->tag);
        apply_filter(w);
    }
    mem_pfree(buf);
}

static void choose_sort(CdWin *w)
{
    static const u8 by[] = { CF_NAME, CF_ORG, CF_CITY, CF_POSTCODE, CF_CAT,
                             CF_BDAY };
    const char *item[GUS_COUNT(by) + CD_CUSTOM];
    u8 field[GUS_COUNT(by) + CD_CUSTOM];
    RecSort o;
    int k, n, f;

    for (n = 0; n < (int)GUS_COUNT(by) + CD_CUSTOM; n++) {
        f = n < (int)GUS_COUNT(by) ? w->map.f[by[n]]
            : cd_custom(w->book->set, &w->map, n - (int)GUS_COUNT(by));
        if (f < 0)
            break;
        field[n] = (u8)f;
        item[n] = rec_field_info(w->book->set, f)->label;
    }
    k = tui_pick(tui_str(STR_CD_SORT), item, n, 0);
    if (k < 0)
        return;
    memset(&o, 0, sizeof o);
    if (k > 0)
        o.field[o.n++] = field[k];
    o.field[o.n++] = w->map.f[CF_NAME];
    o.field[o.n++] = w->map.f[CF_GIVEN];
    (void)rec_book_did(w->book, rec_view_sort(w->view, &o));
    /* The column beside the name shows what it is sorted by. */
    w->list.col[1].field = k > 1 ? field[k] : w->map.f[CF_ORG];
    rec_list_damage(&w->list);
}

/* ================= changes ================= */

/* Refuses the form without a name. */
static int check(void *ctx, RecDraft *r)
{
    const CdWin *w = (const CdWin *)ctx;

    if (cd_complete(r, &w->map))
        return 1;
    tui_msgbox(tui_str(STR_CD_CARD), tui_str(STR_CD_NO_NAME), TUI_MB_OK);
    return 0;
}

#define AS_IS 0
#define AS_NEW 1

/* The form for the highlighted contact, a copy of it (AS_NEW), or with no =
 * REC_NONE for a new one. */
static void edit(CdWin *w, RecNo no, int how)
{
    RecDraft *r;
    RecForm f;
    u32 id = 0;
    int rc;

    if (doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return;
    }
    rc = rec_draft_new(&r, w->book->set, no);
    if (rc == GE_OK) {
        if (how == AS_NEW)
            rec_draft_as_new(r);
        /* A new contact belongs to the category that is shown. */
        if (no == REC_NONE && w->tag[0])
            (void)rec_draft_set(r, w->map.f[CF_CAT], w->tag);
        memset(&f, 0, sizeof f);
        f.title = tui_str(no == REC_NONE || how == AS_NEW ? STR_CD_NEW_CARD
                          : STR_CD_CARD);
        f.topic = "cards.edit";
        f.first = w->map.f[CF_NAME];
        f.ctx = w;
        f.check = check;
        f.doc = w->book->doc;
        if (rec_form_run(&f, r) == IDOK)
            rc = rec_draft_commit(w->book->doc, r, 0, &id);
        rec_draft_free(r);
    }
    if (rec_book_did(w->book, rc) == GE_OK && id != 0)
        (void)rec_list_show(&w->list, id);
}

/* A contact or a group. */
static void edit_any(CdWin *w, RecNo no)
{
    if (no != REC_NONE && cd_is_group(w->book->set, &w->map, no))
        (void)cd_group_edit(w, no);
    else
        edit(w, no, AS_IS);
}

static void new_group(CdWin *w)
{
    const u32 id = cd_group_edit(w, REC_NONE);

    if (id != 0)
        (void)rec_list_show(&w->list, id);
}

static void edit_notes(CdWin *w, RecNo no)
{
    char *text;
    u32 id = rec_id(w->book->set, no);
    int rc = GE_OK;

    text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (text == NULL) {
        rc = GE_NOMEM;
    } else if (doc_read_only(w->book->doc)) {
        rc = GE_PERM;
    } else {
        rec_get(w->book->set, no, w->map.f[CF_NOTE], text, REC_TEXT_MAX + 1);
        if (rec_memo_edit(rec_field_info(w->book->set,
                                         w->map.f[CF_NOTE])->label, text,
                          REC_TEXT_MAX + 1) == IDOK)
            rc = rec_set(w->book->doc, id, w->map.f[CF_NOTE], text, 0);
    }
    mem_pfree(text);
    (void)rec_book_did(w->book, rc);
}

static void delete_card(CdWin *w, RecNo no)
{
    char name[60];
    int rc;

    cd_name(w->book->set, &w->map, no, name, sizeof name);
    rc = rec_delete(w->book->doc, rec_id(w->book->set, no), 0);
    if (rec_book_did(w->book, rc) != GE_OK)
        return;
    app_undo_msgf(tui_str(STR_CD_DELETED), name);
}

/* Puts the address on the clipboard, to be pasted into a letter, and the whole
 * contact for another address book. */
static void copy_address(CdWin *w, RecNo no)
{
    const u16 size = 20000;
    u8 *card = (u8 *)mem_palloc(size);
    IoWr out;
    int rc;
    char buf[400];
    u16 n = 0;
    int i;

    for (i = 0; n + 80U < sizeof buf &&
         cd_address(w->book->set, &w->map, no, i, buf + n, 79); i++) {
        n = (u16)(n + strlen(buf + n));
        buf[n++] = '\n';
    }
    rc = app_clip_begin("cards", CLIP_TEXT);
    (void)app_clip_add(buf, n);
    if (card != NULL) {
        io_wr_mem(&out, card, size);
        if (cd_vcard_one(w->book->set, no, &out) == GE_OK) {
            (void)app_clip_form(CLIP_RECORDS);
            (void)app_clip_add(card, out.len);
        }
        mem_pfree(card);
    }
    if (rc == GE_OK)
        rc = app_clip_end();
    if (rec_book_did(w->book, rc) == GE_OK)
        tui_status_msg(tui_str(STR_CD_COPIED));
}

/* Contacts that were copied here, in another book or session. */
static void paste(CdWin *w)
{
    IoRd *r = NULL;
    u16 added = 0;
    int rc = app_clip_want(CLIP_RECORDS);

    if (rc == GE_OK)
        r = app_clip_rd(CLIP_RECORDS, &rc);
    if (r != NULL) {
        rc = cd_vcard_read(w->book->doc, r, &added, NULL, NULL);
        app_clip_rd_end(r);
        if (rec_book_did(w->book, rc) != GE_OK)
            return;
    }
    if (added == 0)
        tui_status_msg(tui_str(STR_CD_NO_CARDS));
    else
        app_undo_msgf(tui_str(STR_CD_PASTED), added);
}

/* Has Term dial one of the numbers of the contact. */
static void dial(CdWin *w, RecNo no)
{
    static const u8 fields[] = { CF_PHONE, CF_HOME, CF_MOBILE };
    const GusModule *term = app_module("term");
    char text[GUS_COUNT(fields)][60], *item[GUS_COUNT(fields)];
    char number[40];
    u16 len[GUS_COUNT(fields)];
    TuiArg arg;
    int i, n = 0;

    for (i = 0; i < (int)GUS_COUNT(fields); i++) {
        rec_get(w->book->set, no, w->map.f[fields[i]], number, sizeof number);
        if (number[0] == 0)
            continue;
        gus_fmt(text[n], sizeof text[n], "%s  %s", number,
                rec_field_info(w->book->set, w->map.f[fields[i]])->label);
        len[n] = (u16)strlen(number);
        item[n] = text[n];
        n++;
    }
    if (n == 0) {
        tui_status_msg(tui_str(STR_CD_NO_PHONE));
        return;
    }
    i = n == 1 ? 0 : tui_pick(tui_str(STR_CD_DIAL),
                              (const char *const *)item, n, 0);
    if (i < 0)
        return;
    text[i][len[i]] = 0;
    memset(&arg, 0, sizeof arg);
    arg.str = text[i];
    if (term != NULL)
        (void)app_module_use(term);
    (void)tui_cmd(CMD_TERM_CALL, &arg);
}

/* The user's own card: the sender on envelopes and of invitations. */
static void this_is_me(CdWin *w, RecNo no)
{
    char own[GUS_PATH_MAX], id[12], name[60];
    int rc = rec_default_path(own, sizeof own, tui_str(STR_CD_FILE));

    if (rc != GE_OK || rec_book_find(own) != w->book) {
        tui_status_msg(tui_str(STR_CD_ME_WHERE));
        return;
    }
    gus_utoa(rec_id(w->book->set, no), id);
    rc = app_setting_set("cards.me", id);
    cd_name(w->book->set, &w->map, no, name, sizeof name);
    if (rc != GE_OK)
        tui_error(tui_str(STR_CD_CARD), rc);
    else
        tui_status_msgf(tui_str(STR_CD_ME), name);
}

#ifdef GUS_FULL
static void copy_link(CdWin *w, RecNo no)
{
    char id[12], name[60];

    gus_utoa(rec_id(w->book->set, no), id);
    cd_name(w->book->set, &w->map, no, name, sizeof name);
    (void)app_link_copy(doc_path(w->book->doc), id, name);
}
#endif

/* ================= files ================= */

static void import(CdWin *w)
{
    char *const path = (char *)app_kept(KEPT_CARDS_IN, GUS_PATH_MAX, tui_str(STR_CD_IMPORT));
    u16 added = 0, unknown = 0;
    OsFile f;
    int rc, fmt;

    if (path == NULL)
        return;
    if (doc_read_only(w->book->doc)) {
        (void)rec_book_did(w->book, GE_PERM);
        return;
    }
    if (path[0] == 0)
        gus_strlcpy(path, app_start_dir(), GUS_PATH_MAX);
    if (tui_file_dialog(tui_str(STR_CD_IMPORT), path, GUS_PATH_MAX, "vcf;csv",
                        TUI_FD_OPEN) != IDOK)
        return;
    fmt = cd_format(os_path_ext(path));
    f = os_open(path, OS_RD);
    if (f < 0) {
        rc = (int)f;
    } else {
        rc = fmt == CD_CSV || fmt == CD_VCF
            ? cd_import(w->book->doc, f, fmt, 1, &added, &unknown)
            : GE_UNSUPPORTED;
        os_close(f);
    }
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_CD_CANNOT_IMPORT), rc);
    if (unknown > 0)
        app_notifyf(tui_str(STR_CD_IMPORTED_BUT), (unsigned)added,
                        (unsigned)unknown);
    else if (added > 0)
        app_notifyf(tui_str(STR_CD_IMPORTED), (unsigned)added);
    app_import_tags();
}

/* Writes what is shown. */
static void export(CdWin *w)
{
    char *const path = (char *)app_kept(KEPT_CARDS_OUT, GUS_PATH_MAX, tui_str(STR_CD_EXPORT));
    static u8 last;
    TuiExport x;
    OsFile f;
    int rc, rc2;

    if (path == NULL)
        return;
    if (path[0] == 0)
        (void)os_path_join(path, GUS_PATH_MAX, app_start_dir(),
                           tui_str(STR_CD_EXPORT_NAME));
    memset(&x, 0, sizeof x);
    x.title = STR_CD_EXPORT;
    x.types = STR_CD_X_TYPES;
    x.type = last;
    if (tui_export_dialog(&x, path, GUS_PATH_MAX) != IDOK)
        return;
    last = (u8)x.type;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    rc = (int)f;
    if (f >= 0) {
        rc = cd_export(w->view, f, x.ext, REC_P_LIST, 1);
        rc2 = os_close_sync(f);
        if (rc == GE_OK)
            rc = rc2;
        if (rc != GE_OK)
            os_remove(path);
    }
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_CD_EXPORTED), os_path_base(path));
    else if (rc != GE_CANCEL)
        tui_error(tui_str(STR_CD_CANNOT_EXPORT), rc);
}

static void print(CdWin *w)
{
    static u8 kind, envelope;   /* as the last time */
    const char *topic = tui_help_context("cards.print");
    RecPrint p;
    CdPrint c;

    cd_print_setup(&p, &c, w->view, kind);
    p.envelope = envelope;
    rec_print_dialog(&p, 15);
    kind = p.kind;
    envelope = p.envelope;
    tui_help_context(topic);
}

/* Asks for the name of a new book. */
static void new_book(void)
{
    char path[GUS_PATH_MAX];

    if (rec_default_path(path, sizeof path, tui_str(STR_CD_NEW_FILE)) !=
        GE_OK ||
        tui_file_dialog(tui_str(STR_CD_NEW_BOOK), path, sizeof path, "grf",
                        TUI_FD_SAVE) != IDOK)
        return;
    (void)cd_open(path);
}

/* ================= the window ================= */

static void new_window(RecBook *b);

/* Commands on the highlighted contact. */
static int on_card(CdWin *w, u16 cmd)
{
    RecNo no;

    switch (cmd) {
    case CMD_CARDS_EDIT:
    case CMD_CARDS_DUPLICATE:
    case CMD_CARDS_NOTES:
    case CMD_CARDS_DELETE:
    case CMD_CARDS_DIAL:
    case CMD_CARDS_TOGROUP:
    case CMD_CARDS_HISTORY:
    case CMD_CARDS_ME:
    case CMD_LINK_COPY:
    case CMD_EDIT_COPY:
        break;
    default:
        return GE_UNSUPPORTED;
    }
    no = rec_list_wait(&w->list);
    if (no == REC_NONE)
        scr_bell();
    else if (cmd == CMD_CARDS_EDIT)
        edit_any(w, no);
    else if (cmd == CMD_CARDS_DUPLICATE)
        edit(w, no, AS_NEW);
    else if (cmd == CMD_CARDS_NOTES)
        edit_notes(w, no);
    else if (cmd == CMD_CARDS_DELETE)
        delete_card(w, no);
    else if (cmd == CMD_CARDS_DIAL)
        dial(w, no);
    else if (cmd == CMD_CARDS_TOGROUP)
        cd_group_add(w, no);
#ifdef GUS_FULL
    else if (cmd == CMD_CARDS_HISTORY)
        cd_history(w, no);
    else if (cmd == CMD_LINK_COPY)
        copy_link(w, no);
#endif
    else if (cmd == CMD_CARDS_ME)
        this_is_me(w, no);
    else
        copy_address(w, no);
    return GE_OK;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    CdWin *w = (CdWin *)tui_win_data(win);

    if (w->finding && cmd == CMD_CARDS_EDIT) {
        if (w->find[0])
            find_mode(w, 0);            /* Enter ends the typing */
        else
            show_all(w);
        return GE_OK;
    }
    if (rec_list_command(&w->list, cmd) == GE_OK) {
        find_mode(w, 0);
        return GE_OK;
    }
    if (on_card(w, cmd) == GE_OK)
        return GE_OK;
    switch (cmd) {
    case CMD_CARDS_ADD:
        edit(w, REC_NONE, AS_IS);
        break;
    case CMD_CARDS_ADDGROUP:
        new_group(w);
        break;
    case CMD_CARDS_FIELDS:
        cd_fields_dialog(w);
        break;
#ifdef GUS_FULL
    case CMD_CARDS_MERGE:
        cd_dup_dialog(w);
        break;
#endif
    case CMD_CARDS_BOOKS:
        cd_books_dialog();
        break;
    case CMD_CARDS_FIND:
        if (arg != NULL && arg->str != NULL) {
            gus_strlcpy(w->find, arg->str, sizeof w->find);
            apply_filter(w);
        } else {
            /* Another text; Enter without one shows all. */
            if (!w->finding && w->find[0]) {
                w->find[0] = 0;
                apply_filter(w);
            }
            find_mode(w, 1);
        }
        break;
    case CMD_EDIT_PASTE:
        paste(w);
        break;
    case CMD_CARDS_ALL:
        show_all(w);
        break;
    case CMD_CARDS_CATEGORY:
        choose_tag(w);
        break;
    case CMD_CARDS_SORT:
        choose_sort(w);
        break;
    case CMD_CARDS_IMPORT:
        import(w);
        break;
    case CMD_CARDS_EXPORT:
        export(w);
        break;
    case CMD_FILE_NEW:
        new_book();
        break;
    case CMD_FILE_SAVE:
        (void)rec_book_save(w->book);
        moved(w);
        break;
    case CMD_FILE_TITLE:
        if (app_doc_title_ask(w->book->doc) == GE_OK)
            rec_book_caption(w->book, win);
        break;
    case CMD_FILE_SAVEAS:
        (void)rec_book_save_as(w->book);
        rec_book_caption(w->book, win);
        moved(w);
        break;
    case CMD_FILE_CLOSE:
        tui_win_close(win);
        break;
    case CMD_FILE_PRINT:
        print(w);
        break;
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
        (void)rec_list_show(&w->list,
                            rec_book_undo(w->book, cmd == CMD_EDIT_REDO));
        break;
    case CMD_VIEW_NEWWINDOW:
        w->book->uses++;
        new_window(w->book);
        app_view_msg(w->book->doc, w->win);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

static u8 state(TuiWin *win, u16 cmd)
{
    const CdWin *w = (const CdWin *)tui_win_data(win);
    const Doc *d = w->book->doc;
    int on;

    switch (cmd) {
    case CMD_CARDS_EDIT:
    case CMD_CARDS_DUPLICATE:
    case CMD_CARDS_NOTES:
    case CMD_CARDS_DELETE:
    case CMD_CARDS_TOGROUP:
        on = rec_list_at(&w->list) != REC_NONE && !doc_read_only(d);
        break;
    case CMD_CARDS_DIAL:
    case CMD_CARDS_HISTORY:
    case CMD_CARDS_ME:
    case CMD_LINK_COPY:
    case CMD_EDIT_COPY:
        on = rec_list_at(&w->list) != REC_NONE;
        break;
    case CMD_CARDS_ADD:
    case CMD_CARDS_ADDGROUP:
    case CMD_CARDS_FIELDS:
    case CMD_CARDS_MERGE:
    case CMD_CARDS_IMPORT:
        on = !doc_read_only(d);
        break;
    case CMD_EDIT_PASTE:
        on = !doc_read_only(d) && app_clip_can(CLIP_RECORDS);
        break;
    case CMD_FILE_SAVE:
        on = !doc_read_only(d);
        break;
    case CMD_EDIT_UNDO:
        on = doc_can_undo(d);
        break;
    case CMD_EDIT_REDO:
        on = doc_can_redo(d);
        break;
    case CMD_CARDS_FIND:
        return (u8)(TUI_CS_ENABLED | (w->find[0] ? TUI_CS_CHECKED : 0));
    case CMD_CARDS_CATEGORY:
        return (u8)(TUI_CS_ENABLED | (w->tag[0] ? TUI_CS_CHECKED : 0));
    case CMD_CARDS_ALL:
    case CMD_CARDS_BOOKS:
    case CMD_CARDS_SORT:
    case CMD_CARDS_EXPORT:
    case CMD_FILE_NEW:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_TITLE:
    case CMD_FILE_CLOSE:
    case CMD_FILE_PRINT:
    case CMD_VIEW_NEWWINDOW:
    case CMD_EDIT_UP:
    case CMD_EDIT_DOWN:
    case CMD_EDIT_PAGEUP:
    case CMD_EDIT_PAGEDOWN:
    case CMD_EDIT_TOP:
    case CMD_EDIT_BOTTOM:
        return TUI_CS_ENABLED;
    default:
        return TUI_CS_UNKNOWN;
    }
    return (u8)(on ? TUI_CS_ENABLED : 0);
}

/* Highlights a record; what hides it goes. 0: it is not there. */
static int show_rec(CdWin *w, u32 id)
{
    if (w->find[0] || w->tag[0] || w->finding)
        show_all(w);
    if (rec_list_show(&w->list, id))
        return 1;
    rec_view_finish(w->view);           /* it may be being sorted still */
    return rec_list_show(&w->list, id);
}

static int peers(CdWin *w, int what)
{
    const int mine = rec_peers(&w->list, 1, 0, what);

    if (what == DOC_PRES_LIST && app_peers.d == w->book->doc) {
        layout(w);
        moved(w);
    } else if (mine && what == PEERS_GO && app_peers.p->at.n >= 2) {
        (void)show_rec(w, app_peers.p->at.at[0]);
    }
    return mine;
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    CdWin *w = (CdWin *)tui_win_data(win);
    int r;

    if (w->view == NULL)
        return 0;                       /* the window is just opening */
    switch (ev->type) {
    case TUI_EV_FOCUS:
        hint(w);
        moved(w);
        return 0;
    case TUI_EV_BLUR:
        find_mode(w, 0);
        tui_status_hint("");
        tui_status_info("");
        return 0;
    case TUI_EV_RESIZE:
        layout(w);
        return 0;
    case TUI_EV_KEY:
        if (ev->key == SK_ESC && (w->finding || w->find[0] || w->tag[0])) {
            show_all(w);
            return 1;
        }
        if (ev->key == SK_BKSP && w->find[0])
            find_mode(w, 1);
        return w->finding && find_key(w, ev->key);
    case TUI_EV_CHAR:
        if (w->finding)
            return find_key(w, ev->key);
        break;
    case TUI_EV_TAG:
        if (w->finding && tui_tag_add(w->find, sizeof w->find))
            apply_filter(w);
        return 1;
    case TUI_EV_LINE:
        cd_ln(w, ev->key);
        return 0;
    case TUI_EV_PEERS:
        return peers(w, ev->key);
    }
    r = rec_list_event(&w->list, ev);
    if (r == REC_L_OPEN)
        edit_any(w, rec_list_at(&w->list));
    return r != 0;
}

static int idle(TuiWin *win)
{
    CdWin *w = (CdWin *)tui_win_data(win);

    if (rec_list_idle(&w->list)) {
        put_cursor(w);
        return 1;
    }
    if (!w->due && w->sign != rec_book_sign(w->book))
        w->due = 1;                 /* the file is written */
    if (!w->due)
        return 0;
    put_cursor(w);
    if (scr_caps()->baud && !tui_quiet())
        return 0;
    show_details(w);
    return 1;
}

static int can_close(TuiWin *win)
{
    return rec_book_ask(((CdWin *)tui_win_data(win))->book);
}

static void destroy(TuiWin *win)
{
    CdWin *w = (CdWin *)tui_win_data(win), **p;

    for (p = &cd_wins; *p != NULL && *p != w; p = &(*p)->next)
        ;
    if (*p != NULL)
        *p = w->next;
    rec_view_free(w->view);
    rec_book_release(w->book);
    mem_pfree(w);
}

static const TuiWinClass cards_class = {
    "cards", KC_CARDS, MENU_CARDS, paint, event, command, state, can_close,
    destroy, idle
};

/* Opens a window on a book and takes over one use of it: without memory the
 * book is released. */
static void new_window(RecBook *b)
{
    CdWin *w = (CdWin *)mem_pcalloc(sizeof *w);
    int rc = w != NULL ? GE_OK : GE_NOMEM;

    if (rc == GE_OK) {
        w->book = b;
        cd_map(&w->map, b->set);
        rc = rec_view_new(&w->view, b->set, NULL);
    }
    if (rc == GE_OK) {
        /* Its events are ignored until the list is set up. */
        RecView *v = w->view;

        w->view = NULL;
        w->win = tui_win_open(&cards_class, os_path_base(doc_path(b->doc)), 0,
                              0, 0, 0, TW_DOC | TW_ZOOMED, w);
        w->view = v;
        if (w->win == NULL) {
            rec_view_free(v);
            rc = GE_NOMEM;
        } else {
            rec_book_caption(b, w->win);
        }
    }
    if (rc != GE_OK) {
        mem_pfree(w);
        (void)rec_book_did(b, rc);
        rec_book_release(b);
        return;
    }
    rec_list_init(&w->list, w->win, w->view);
    w->list.ctx = w;
    w->list.doc = b->doc;
    w->list.cell = cell;
    w->list.moved = moved;
    w->list.ncols = 3;
    w->list.col[0].field = w->map.f[CF_NAME];
    w->list.col[1].field = w->map.f[CF_ORG];
    w->list.col[2].field = w->map.f[CF_PHONE];
    w->list.col[2].width = 13;
    w->next = cd_wins;
    cd_wins = w;
    layout(w);
    hint(w);
    moved(w);
}

int cd_open(const char *path)
{
    char own[GUS_PATH_MAX], schema[REC_NAME_MAX];
    const GusModule *m;
    RecBook *b;
    CdWin *w;
    OsStat st;
    int rc, own_new = 0;

    if (path == NULL) {
        rc = rec_default_path(own, sizeof own, tui_str(STR_CD_FILE));
        if (rc != GE_OK) {
            tui_error(tui_str(STR_CD_FILE), rc);
            return rc;
        }
        path = own;
        own_new = os_stat(path, &st) == GE_NOTFOUND;
    }
    b = rec_book_find(path);
    for (w = cd_wins; w != NULL; w = w->next)
        if (w->book == b) {
            tui_win_activate(w->win);
            return GE_OK;
        }
    /* The other personal tools have files of the same kind. */
    if (rec_file_schema(path, schema, sizeof schema) == GE_OK &&
        strcmp(schema, "cards") != 0) {
        m = app_module(schema);
        if (m == NULL || m == &cards_module) {
            tui_error(os_path_base(path), GE_UNSUPPORTED);
            return GE_UNSUPPORTED;
        }
        return app_open_in(m, path);
    }
    rc = rec_book_open(&b, &cd_type, path, 1);
    if (rc == GE_OK) {
        /* Other tools can find the user's own book from now on. */
        if (own_new && !doc_read_only(b->doc))
            (void)rec_book_did(b, doc_save(b->doc));
        new_window(b);
    }
    return rc;
}

/* Highlights a contact in the window that is active. */
static int show_id(u32 id)
{
    CdWin *w = tui_win_active() != NULL &&
        tui_win_class(tui_win_active()) == &cards_class
        ? (CdWin *)tui_win_data(tui_win_active()) : NULL;

    if (w == NULL || id == 0)
        return GE_OK;
    return show_rec(w, id) ? GE_OK : GE_NOTFOUND;
}

int cards_show(u32 id)
{
    int rc = app_module_use(&cards_module);

    if (rc == GE_OK)
        rc = cd_open(NULL);
    return rc == GE_OK ? show_id(id) : rc;
}

/* The position in a link is the id. */
static int go(const char *pos)
{
    i32 id;

    return gus_atoi(pos, &id) > 0 && id > 0 ? show_id((u32)id) : GE_NOTFOUND;
}

/* ================= the module ================= */

static int global(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd != CMD_CARDS_OPEN)
        return GE_UNSUPPORTED;
    return arg != NULL && arg->num > 0 ? cards_show((u32)arg->num)
        : app_new("cards");
}

static u8 global_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return cmd == CMD_CARDS_OPEN ? TUI_CS_ENABLED : TUI_CS_UNKNOWN;
}

static int init(void)
{
    int rc;

    cd_wins = NULL;
    doc_type_add(&cd_type);
    (void)app_go_set("cards", go);
    rc = rec_books_init();
    return rc == GE_OK ? tui_cmd_handler(global, global_state, NULL) : rc;
}

static int describe(const char *path, char *buf, u16 size)
{
    char schema[REC_NAME_MAX];
    OsStat st;
    int rc = os_stat(path, &st);

    if (rc == GE_OK)
        rc = rec_file_schema(path, schema, sizeof schema);
    if (rc == GE_OK)
        gus_fmt(buf, size, tui_str(STR_CD_DESCRIBE), schema,
                (unsigned long)((st.size + 1023) / 1024));
    return rc;
}

const GusModule cards_module = {
    "cards", "Cards", "grf", init, cd_open, cd_batch, describe
};
