/* ntcmd.c -- the commands of the window. */
#include "nt_int.h"
#include "wr_int.h"             /* wr_me */
#include "gusdesk.h"
#include "gusres.h"
#include <string.h>

/* ================= after writing ================= */

u16 nt_written(Notes *n, const char *path, int known)
{
    const u16 id = nt_reread(&n->book, os_path_base(path));

    if (known)
        nt_book_know(&n->book);
    nt_list_changed(n);
    return id;
}

int nt_show_new(Notes *n, const char *path)
{
    int rc = nt_select(n, os_path_base(path));

    if (n->outline) {                   /* it is empty: for writing */
        nt_out_close(n);
        n->outline = 0;
        nt_damage_note(n);
    }
    if (rc != GE_OK || !nt_show(n, 1))
        return rc;
    nt_focus(n, NT_EDIT);
    ed_goto(n->v, tx_len(n->tx->text) - 1);
    return GE_OK;
}

/* ================= notes ================= */

static int new_note(Notes *n, const char *title)
{
    char buf[NT_TITLE], path[GUS_PATH_MAX];
    int rc, known;

    buf[0] = 0;
    if (title != NULL)
        gus_strlcpy(buf, title, sizeof buf);
    else if (tui_prompt(tui_str(STR_NT_NEW), tui_str(STR_NT_NEW_LABEL), buf,
                        sizeof buf) != IDOK)
        return GE_CANCEL;
    if (!nt_leave(n))
        return GE_CANCEL;
    known = nt_book_known(&n->book);
    rc = nt_create(n->book.dir, buf, NULL, NULL, path, sizeof path);
    if (rc != GE_OK) {
        nt_error(STR_NT_CANNOT_MAKE, buf, rc);
        return rc;
    }
    if (nt_written(n, path, known) == NT_NONE) {
        nt_error(STR_NT_CANNOT_MAKE, buf, GE_TOOBIG);
        return GE_TOOBIG;
    }
    return nt_show_new(n, path);
}

/* A text of the highlighted note. 0: there is no note. */
static int of_sel(const Notes *n, int what, char *buf, u16 size)
{
    if (nt_str(&n->book, n->sel, what, buf, size) == GE_OK)
        return 1;
    tui_status_msg(tui_str(STR_NT_NO_NOTE));
    return 0;
}

static int delete_note(Notes *n)
{
    char path[GUS_PATH_MAX], side[GUS_PATH_MAX], title[NT_TITLE];
    DocLockInfo lock;
    const u16 id = n->sel;
    int rc, known;

    if (!of_sel(n, NT_S_TITLE, title, sizeof title))
        return GE_NOTFOUND;
    if (tui_msgboxf(tui_str(STR_NT_DELETE), TUI_MB_YESNO,
                    tui_str(STR_NT_ASK_DELETE), title) != IDYES)
        return GE_CANCEL;
    /* What was changed goes into the trash with it. */
    if (n->id == id && !nt_leave(n))
        return GE_CANCEL;
    nt_keep_end(n);
    rc = nt_path(&n->book, id, path, sizeof path);
    if (rc == GE_OK && doc_lock_query(path, &lock) == GE_OK && !lock.stale)
        rc = GE_LOCKED;
    known = nt_book_known(&n->book);
    if (rc == GE_OK)
        rc = app_trash(path);
    if (rc != GE_OK) {
        nt_error(STR_CANNOT_DELETE, title, rc);
        n->behind = 1;
        return rc;
    }
    if (os_path_sidecar(side, sizeof side, path, 'j') == GE_OK)
        os_remove(side);
    if (known)
        nt_book_know(&n->book);
    nt_drop(&n->book, id);
    n->sel = NT_NONE;
    nt_focus(n, NT_LIST);
    nt_damage_note(n);
    nt_list_changed(n);
    tui_status_msgf(tui_str(STR_NT_DELETED), title);
    return GE_OK;
}

static int rename_note(Notes *n, const char *title)
{
    char old[NT_TITLE], buf[NT_TITLE];
    u16 id, row;
    int rc, count = 0;

    if (!of_sel(n, NT_S_TITLE, old, sizeof old))
        return GE_NOTFOUND;
    gus_strlcpy(buf, title != NULL ? title : old, sizeof buf);
    if (title == NULL &&
        tui_prompt(tui_str(STR_NT_RENAME), tui_str(STR_NT_NEW_LABEL), buf,
                   sizeof buf) != IDOK)
        return GE_CANCEL;
    if (buf[0] == 0 || strcmp(buf, old) == 0)
        return GE_CANCEL;
    if (!nt_need_write(n))
        return GE_PERM;
    rc = nt_set_title(n->doc, buf);
    if (rc == GE_OK)
        rc = nt_save(n);
    else
        nt_error(STR_CANNOT_RENAME, old, rc);
    if (rc != GE_OK)
        return rc;
    for (row = 0; (row = nt_linking(&n->book, nt_hash(old), row,
                                    &id)) != NT_NONE; row++)
        count++;
    if (count > 0 && gus_stricmp(buf, old) != 0 &&
        tui_msgboxf(tui_str(STR_NT_RENAME), TUI_MB_YESNO,
                    tui_str(STR_NT_ASK_RELINK), count) == IDYES)
        nt_relink(n, old, buf);
    return GE_OK;
}

static int set_prop(Notes *n, const char *key, const char *value)
{
    int rc;

    if (!nt_need_write(n))
        return GE_PERM;
    rc = nt_set_prop(n->doc, key, value);
    if (rc != GE_OK) {
        nt_error(STR_WR_CANNOT_SAVE, "", rc);
        return rc;
    }
    rc = nt_save(n);
    nt_damage_note(n);
    return rc;
}

static int set_tags(Notes *n, const char *tags)
{
    char old[NT_TAGS], buf[NT_TAGS];

    if (!of_sel(n, NT_S_TAGS, old, sizeof old))
        return GE_NOTFOUND;
    gus_strlcpy(buf, tags != NULL ? tags : old, sizeof buf);
    if (tags == NULL &&
        tui_prompt(tui_str(STR_NT_TAGS_TITLE), tui_str(STR_NT_TAGS_LABEL),
                   buf, sizeof buf) != IDOK)
        return GE_CANCEL;
    nt_clean_tags(buf);
    return strcmp(buf, old) != 0 ? set_prop(n, "tags", buf) : GE_OK;
}

static int toggle_pin(Notes *n)
{
    const int flags = nt_flags(&n->book, n->sel, NULL);

    if (flags >= 0)
        return set_prop(n, "pin", flags & NTF_PIN ? "" : "1");
    tui_status_msg(tui_str(STR_NT_NO_NOTE));
    return GE_NOTFOUND;
}

/* ================= notebooks ================= */

int nt_switch_book(Notes *n, const char *book)
{
    NtBook *b;                  /* until it is sure that it works */
    char dir[GUS_PATH_MAX];
    int rc = nt_book_dir(dir, sizeof dir, book);

    if (rc == GE_OK && strcmp(dir, n->book.dir) == 0)
        return GE_OK;
    if (rc == GE_OK && !nt_leave(n))
        return GE_CANCEL;
    b = (NtBook *)mem_palloc(sizeof *b);
    if (rc == GE_OK)
        rc = b != NULL ? nt_book_open(b, dir, n->book.sort) : GE_NOMEM;
    if (rc != GE_OK) {
        mem_pfree(b);
        nt_error(STR_CANNOT_OPEN, book, rc);
        return rc;
    }
    /* A stream holds the address of its buffer, not of itself. */
    nt_texts_end(n);
    nt_book_close(&n->book);
    n->book = *b;
    mem_pfree(b);
    app_setting_set("notes.book", book);
    n->sel = n->bad = NT_NONE;
    n->cur = n->top = 0;
    n->want[0] = 0;
    nt_focus(n, NT_LIST);
    nt_book_slice(&n->book, 8);
    nt_list_changed(n);
    tui_win_invalidate(n->win, 0, 0, 0, 0);
    return GE_OK;
}

#define BOOKS 40

static int by_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static int pick_book(Notes *n)
{
    char root[GUS_PATH_MAX], name[16], other[40];
    char (*books)[OS_NAME_MAX];
    const char *item[BOOKS + 1];
    OsDir d;
    OsDirEnt e;
    int count = 0, i, sel = 0, rc = nt_root(root, sizeof root);

    books = (char (*)[OS_NAME_MAX])mem_palloc(BOOKS * OS_NAME_MAX);
    if (books == NULL)
        return GE_NOMEM;
    if (rc == GE_OK)
        rc = os_opendir(&d, root);
    if (rc == GE_OK) {
        while (count < BOOKS && os_readdir_quick(&d, &e) == GE_OK)
            if (e.is_dir && e.name[0] != '.')
                strcpy(books[count++], e.name);
        os_closedir(&d);
        gus_sort(books, (u16)count, OS_NAME_MAX, by_name);
    }
    for (i = 0; i < count; i++) {
        item[i] = books[i];
        if (strcmp(books[i], os_path_base(n->book.dir)) == 0)
            sel = i;
    }
    gus_strlcpy(other, tui_str(STR_NT_NEW_BOOK), sizeof other);
    item[count] = other;
    i = tui_pick(tui_str(STR_NT_BOOKS), item, count + 1, sel);
    if (i == count) {
        name[0] = 0;
        rc = tui_prompt_file(tui_str(STR_NT_NEW_BOOK),
                             tui_str(STR_NT_BOOK_LABEL), name, 9) == IDOK && name[0]
            ? nt_switch_book(n, name) : GE_CANCEL;
    } else {
        rc = i >= 0 ? nt_switch_book(n, books[i]) : GE_CANCEL;
    }
    mem_pfree(books);
    return rc;
}

/* ================= finding in the note ================= */

static int find_again(Notes *n, int back)
{
    u32 a, b, from;
    int rc, turn;

    if (n->doc == NULL || n->find_text[0] == 0)
        return GE_NOTFOUND;
    if (tx_find_init(&n->find, n->find_text,
                     (u16)(TXF_NOCASE | TXF_NODEL |
                           (back ? TXF_BACK : 0))) != GE_OK)
        return GE_TOOBIG;
    from = ed_pos(n->v);
    if (ed_get_selection(n->v, &a, &b))
        from = back ? a : b;
    for (turn = 0; turn < 2; turn++) {
        tx_find_start(&n->find, from);
        while ((rc = tx_find_next(&n->find, n->tx->text, 20000UL)) ==
               GE_BUSY)
            ;
        if (rc == GE_OK) {
            ed_select(n->v, n->find.pos, n->find.pos + n->find.len);
            if (turn > 0)
                tui_status_msg(tui_str(STR_NT_WRAPPED));
            return GE_OK;
        }
        from = back ? tx_len(n->tx->text) : 0;
    }
    tui_status_msgf(tui_str(STR_ED_NOT_FOUND), n->find_text);
    return GE_NOTFOUND;
}

static int find(Notes *n, const char *text)
{
    if (text != NULL)
        gus_strlcpy(n->find_text, text, sizeof n->find_text);
    else if (tui_prompt(tui_str(STR_WR_FIND), tui_str(STR_NT_FIND_LABEL),
                        n->find_text, sizeof n->find_text) != IDOK)
        return GE_CANCEL;
    return find_again(n, 0);
}

static int go_para(Notes *n, const char *arg)
{
    i32 no;

    if (n->doc == NULL || arg == NULL || gus_strnicmp(arg, "par ", 4) != 0 ||
        gus_atoi(arg + 4, &no) == 0 || no < 1)
        return GE_RANGE;
    ed_goto(n->v, tx_para_pos(n->tx->text, (u32)no - 1));
    return GE_OK;
}

/* ================= panes ================= */

static int enter_text(Notes *n)
{
    if (n->sel == NT_NONE)
        return GE_NOTFOUND;
    if (n->outline) {
        if (nt_show(n, 0))
            nt_focus(n, NT_OUTLINE);
        return GE_OK;
    }
    if (nt_show(n, 1))
        nt_focus(n, NT_EDIT);
    return GE_OK;
}

static int toggle_outline(Notes *n)
{
    int rc = GE_OK;

    if (n->sel == NT_NONE || !nt_show(n, 0))
        return GE_NOTFOUND;
    if (n->outline) {
        nt_out_close(n);
        n->outline = 0;
        if (n->focus == NT_OUTLINE)
            enter_text(n);
    } else {
        rc = nt_out_open(n);
        if (rc != GE_OK) {
            nt_error(STR_CANNOT_OPEN, tui_str(STR_NT_OUTLINE), rc);
            return rc;
        }
        n->outline = 1;
        nt_focus(n, NT_OUTLINE);
    }
    nt_damage_note(n);
    return rc;
}

static int list_command(Notes *n, u16 cmd)
{
    const int page = GUS_MAX(tui_win_height(n->win) - 2, 1);
    int rc;

    switch (cmd) {
    case CMD_EDIT_UP:
        nt_go(n, (i32)n->cur - 1);
        return GE_OK;
    case CMD_EDIT_DOWN:
        nt_go(n, (i32)n->cur + 1);
        return GE_OK;
    case CMD_EDIT_PAGEUP:
        nt_go(n, (i32)n->cur - page);
        return GE_OK;
    case CMD_EDIT_PAGEDOWN:
        nt_go(n, (i32)n->cur + page);
        return GE_OK;
    case CMD_EDIT_TOP:
        nt_go(n, 0);
        return GE_OK;
    case CMD_EDIT_BOTTOM:
        nt_go(n, NT_MAX);
        return GE_OK;
    case CMD_NOTES_SELECT:
        if (n->book.filter[0] && nt_rows(&n->book) == 0) {
            rc = nt_none_there(n);
            if (nt_rows(&n->book) == 0)
                return rc;
        }
        return enter_text(n);
    }
    return GE_UNSUPPORTED;
}

/* ================= dispatch ================= */

/* Goes on in all notes until it is switched off. */
static int toggle_suggest(Notes *n)
{
    char me[TXC_AUTHOR_MAX + 1];

    n->suggest = (u8)!n->suggest;
    wr_me(me, sizeof me);
    if (n->v != NULL)
        ed_set_suggest(n->v, n->suggest ? me : NULL);
    n->due = 1;
    tui_status_msg(tui_str(n->suggest ? STR_WR_SUG_ON : STR_WR_SUG_OFF));
    return GE_OK;
}

static int own_command(Notes *n, u16 cmd, const TuiArg *arg)
{
    char title[NT_TITLE];
    int rc;

    switch (cmd) {
    case CMD_FILE_NEW:
    case CMD_NOTES_NEW:
        return new_note(n, cmd == CMD_NOTES_NEW ? arg->str : NULL);
    case CMD_NOTES_DELETE:
        return delete_note(n);
    case CMD_NOTES_RENAME:
        return rename_note(n, arg->str);
    case CMD_NOTES_TAGS:
        return set_tags(n, arg->str);
    case CMD_NOTES_PIN:
        return toggle_pin(n);
    case CMD_NOTES_BOOK:
        return arg->str != NULL ? nt_switch_book(n, arg->str)
                                : pick_book(n);
    case CMD_NOTES_SORT:
        nt_sort(&n->book, n->book.sort == NT_BY_DATE ? NT_BY_TITLE
                                                     : NT_BY_DATE);
        app_setting_set("notes.sort",
                        n->book.sort == NT_BY_TITLE ? "title" : "date");
        n->book.low = 0;
        nt_list_changed(n);
        return GE_OK;
    case CMD_NOTES_REFRESH:
        nt_book_refresh(&n->book, 1);
        return GE_OK;
    case CMD_NOTES_UNFILTER:
        nt_unfilter(n);
        return GE_OK;
    case CMD_NOTES_OTHER:
        if (n->focus == NT_LIST)
            return enter_text(n);
        n->hide = 0;
        nt_focus(n, NT_LIST);
        nt_layout(n);
        return GE_OK;
    case CMD_NOTES_LIST:
        n->hide = (u8)!n->hide;
        if (n->hide && n->focus == NT_LIST && enter_text(n) != GE_OK)
            n->hide = 0;
        nt_layout(n);
        return GE_OK;
    case CMD_NOTES_OUTLINE:
        return toggle_outline(n);
    case CMD_NOTES_FOLLOW:
        return nt_follow(n);
    case CMD_NOTES_LINKS:
        return nt_backlinks(n);
    case CMD_NOTES_LINK:
        return nt_insert_link(n, arg->str);
#ifdef GUS_FULL
    case CMD_LINK_COPY:
        return nt_copy_link(n);
    case CMD_NOTES_CHECK:
        return nt_tick(n);
    case CMD_NOTES_TASK:
        return nt_make_task(n);
    case CMD_NOTES_TEMPLATE:
        return nt_template_pick(n);
    case CMD_NOTES_PUBLISH:
        return nt_publish_ask(n, arg->str);
#endif
    case CMD_NOTES_SEARCH:
        return desk_search(n->book.dir, arg->str);
    case CMD_FILE_SAVE:
        rc = nt_save(n);
        if (rc == GE_OK && n->doc != NULL) {
            nt_str(&n->book, n->id, NT_S_TITLE, title, sizeof title);
            tui_status_msgf(tui_str(STR_NT_SAVED), title);
        }
        return rc;
    case CMD_FILE_CLOSE:
        return tui_cmd(CMD_WINDOW_CLOSE, NULL);
    case CMD_FILE_EXPORT:
    case CMD_NOTES_EXPORT:
    case CMD_NOTES_EXPORTALL:
        return nt_export(n, arg->str, cmd == CMD_NOTES_EXPORTALL);
    case CMD_FILE_PRINT:
        return nt_print(n);
    case CMD_EDIT_FIND:
        return find(n, arg->str);
    case CMD_EDIT_FINDNEXT:
        return find_again(n, 0);
    case CMD_EDIT_FINDPREV:
        return find_again(n, 1);
    case CMD_EDIT_GOTO:
        return go_para(n, arg->str);
    case CMD_SUG_MODE:
        return toggle_suggest(n);
    case CMD_NOTE_NEXT:
    case CMD_NOTE_PREV:
        if (n->focus != NT_EDIT || n->doc == NULL)
            return GE_UNSUPPORTED;
        return ed_review_step(n->v, cmd == CMD_NOTE_PREV);
    }
    return GE_UNSUPPORTED;
}

int nt_command(Notes *n, u16 cmd, const TuiArg *arg)
{
    int rc = GE_UNSUPPORTED;

    if (n->focus == NT_LIST) {
        /* What was typed counts, also when the key comes at once. */
        if (nt_filter_finish(&n->book))
            nt_list_changed(n);
        rc = list_command(n, cmd);
    } else if (n->doc != NULL && n->focus == NT_OUTLINE) {
        rc = nt_out_command(n, cmd);
    } else if (n->doc != NULL) {
        rc = ed_command(n->v, cmd, arg);
        if (rc == GE_UNSUPPORTED &&
            (cmd == CMD_PARA_PROMOTE || cmd == CMD_PARA_DEMOTE))
            rc = nt_level(n, ed_pos(n->v), cmd == CMD_PARA_DEMOTE);
    }
    return rc != GE_UNSUPPORTED ? rc : own_command(n, cmd, arg);
}

u8 nt_cmd_state(Notes *n, u16 cmd)
{
    const int note = n->sel != NT_NONE;
    int on = 1, check = 0;
    u8 s;

    if (n->focus == NT_EDIT && n->doc != NULL) {
        s = ed_cmd_state(n->v, cmd);
        if (!(s & TUI_CS_UNKNOWN))
            return s;
    }
    switch (cmd) {
    case CMD_FILE_SAVE:
        on = n->doc != NULL && doc_modified(n->doc);
        break;
    case CMD_NOTES_SELECT:
    case CMD_NOTES_DELETE:
    case CMD_NOTES_RENAME:
    case CMD_NOTES_TAGS:
    case CMD_NOTES_FOLLOW:
    case CMD_NOTES_LINKS:
#ifdef GUS_FULL
    case CMD_LINK_COPY:
    case CMD_NOTES_CHECK:
    case CMD_NOTES_TASK:
    case CMD_NOTES_PUBLISH:
#endif
    case CMD_FILE_EXPORT:
    case CMD_NOTES_EXPORT:
    case CMD_NOTES_EXPORTALL:
    case CMD_FILE_PRINT:
        on = note;
        break;
    case CMD_NOTES_PIN:
        on = note;
        check = nt_flags(&n->book, n->sel, NULL) == NTF_PIN;
        break;
    case CMD_SUG_MODE:
        check = n->suggest;
        break;
    case CMD_NOTE_NEXT:
    case CMD_NOTE_PREV:
    case CMD_NOTES_LINK:
        on = n->focus == NT_EDIT;
        break;
    case CMD_NOTES_SORT:
        check = n->book.sort == NT_BY_TITLE;
        break;
    case CMD_NOTES_LIST:
        check = !n->hide;
        break;
    case CMD_NOTES_OUTLINE:
        on = note;
        check = n->outline;
        break;
    case CMD_NOTES_UNFILTER:
        on = n->book.filter[0] != 0;
        break;
    case CMD_EDIT_FIND:
    case CMD_EDIT_FINDNEXT:
    case CMD_EDIT_FINDPREV:
        on = n->focus == NT_EDIT;
        break;
    case CMD_PARA_PROMOTE:
    case CMD_PARA_DEMOTE:
        on = n->focus != NT_LIST;
        break;
    case CMD_FILE_NEW:
    case CMD_FILE_CLOSE:
    case CMD_NOTES_NEW:
    case CMD_NOTES_TEMPLATE:
    case CMD_NOTES_BOOK:
    case CMD_NOTES_REFRESH:
    case CMD_NOTES_OTHER:
    case CMD_NOTES_SEARCH:
        break;
    default:
        return TUI_CS_UNKNOWN;
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) | (check ? TUI_CS_CHECKED : 0));
}
