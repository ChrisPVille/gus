/* nttmpl.c -- notes made from templates (NT-7), journal pages (NT-6) and the
 * notes of a meeting (CL-15).
 *
 * A template is a note in the notebook "template": its paragraphs are copied
 * with their styles and marks, and {names} are replaced. Those that come with
 * GUS are put there as files when they are used first, so that the user finds
 * them where he can change them. */
#include "nt_int.h"
#include "app_int.h"            /* app_module_use */
#include "wr_int.h"             /* wr_me, wr_read_file */
#include "gusdate.h"
#include "gusres.h"
#include <string.h>

#define PIECE 200               /* bytes of an insertion */
#define NAMES 40                /* templates offered */

typedef struct Fill {           /* what a {name} becomes */
    const char *name;
    const char *text;
    u8 lines;                   /* a paragraph for each line */
} Fill;

typedef struct Make {
    Doc *d;
    int rc;
    u16 attr;                   /* of what is in buf */
    u16 n;
    u8 buf[PIECE];
    Fill fill[9];
    u16 end;                    /* the style of the paragraph just ended: its
                                 * mark is written when another one begins, as
                                 * the last mark is there already */
    u8 pending;
    int line;                   /* of the texts with several */
    u8 used, had;               /* in this paragraph: a text with lines; one
                                 * that is not empty */
} Make;

/* ================= writing ================= */

static u32 last(Doc *d)
{
    return tx_len(((const TxDoc *)doc_model(d))->text) - 1;
}

static void put(Make *m, const u8 *s, u16 n, u16 attr)
{
    u8 op[PIECE + 40];
    u16 len;

    if (m->pending && n > 0) {
        m->pending = 0;
        put(m, (const u8 *)"\n", 1, m->end);
    }
    if (m->rc != GE_OK || n == 0)
        return;
    len = tx_op_insert(op, sizeof op, last(m->d), s, n, attr);
    m->rc = len ? doc_apply(m->d, op, len, DOC_JOIN) : GE_TOOBIG;
}

static void flush(Make *m)
{
    put(m, m->buf, m->n, m->attr);
    m->n = 0;
}

static void add(Make *m, int c, u16 attr)
{
    if (m->n == PIECE || (m->n > 0 && attr != m->attr))
        flush(m);
    m->attr = attr;
    m->buf[m->n++] = (u8)c;
}

static void end_para(Make *m, u16 attr)
{
    flush(m);
    if (m->pending) {                   /* this one is empty */
        m->pending = 0;
        put(m, (const u8 *)"\n", 1, m->end);
    }
    m->pending = 1;
    m->end = attr;
}

static void end_all(Make *m)
{
    u8 op[24];
    u16 len;

    if (m->pending && m->rc == GE_OK) {
        len = tx_op_pattr(op, sizeof op, last(m->d), 1, TXP_STYLE,
                          m->end & TXP_STYLE);
        m->rc = doc_apply(m->d, op, len, DOC_JOIN);
    }
    m->pending = 0;
}

/* ================= filling in ================= */

/* Line i of a text, n bytes; NULL: there is none. */
static const char *line_of(const char *s, int i, u16 *n)
{
    for (; i > 0 && s != NULL; i--) {
        s = strchr(s, '\n');
        if (s != NULL)
            s++;
    }
    if (s == NULL || *s == 0)
        return NULL;
    *n = (u16)strcspn(s, "\r\n");
    return s;
}

/* The {name} at s; NULL: it is no such. */
static const Fill *name_at(const Make *m, const char *s, u16 n)
{
    u16 k;
    int i;

    for (i = 0; m->fill[i].name != NULL; i++) {
        k = (u16)strlen(m->fill[i].name);
        if (n >= k + 2U && s[k + 1] == '}' &&
            strncmp(s + 1, m->fill[i].name, k) == 0)
            return &m->fill[i];
    }
    return NULL;
}

/* The bytes of a name at `at` that stands for nothing, 0: there is no such. In a
 * list like "{date}, {time}, {place}" the comma in front goes with it, or that
 * behind it if it is the first. */
static u16 nothing_at(const Make *m, const TxStore *t, u32 at, int first)
{
    char s[14];
    const u16 n = tx_read(t, at, (u8 *)s, sizeof s);
    u16 skip = 0, k;
    const Fill *f;

    if (n > 2 && s[0] == ',' && s[1] == ' ')
        skip = 2;
    if (n <= skip || s[skip] != '{')
        return 0;
    f = name_at(m, s + skip, (u16)(n - skip));
    if (f == NULL || f->lines || (f->text != NULL && f->text[0]))
        return 0;
    k = (u16)(skip + strlen(f->name) + 2);
    if (first && n >= k + 2 && s[k] == ',' && s[k + 1] == ' ')
        k += 2;
    return k;
}

/* Copies a paragraph of the template once. */
static void copy_para(Make *m, const TxStore *t, u32 at, u32 end)
{
    char ahead[12];
    const Fill *f;
    const char *s;
    u16 attr, n;
    int first = 1;

    while (at < end && m->rc == GE_OK) {
        n = nothing_at(m, t, at, first);
        at += n;
        if (n > 0)
            continue;
        first = 0;
        attr = tx_attr(t, at);
        ahead[0] = (char)tx_char(t, at);
        if (ahead[0] == '{') {
            n = tx_read(t, at, (u8 *)ahead, sizeof ahead);
            f = name_at(m, ahead, n);
            if (f != NULL) {
                s = f->text;
                n = s != NULL ? (u16)strlen(s) : (u16)0;
                if (f->lines) {
                    m->used = 1;
                    s = line_of(s, m->line, &n);
                    if (s != NULL)
                        m->had = 1;
                    else
                        n = 0;
                }
                for (; n > 0; n--, s++)
                    add(m, *s, attr);
                at += strlen(f->name) + 2;
                continue;
            }
        }
        add(m, ahead[0], attr);
        at++;
    }
}

/* The {names} of a paragraph: 0: it has none, 1: all of them stand for
 * nothing, 2: there is something to fill in. */
static int names_in(const Make *m, const TxStore *t, u32 at, u32 end)
{
    char ahead[12];
    const Fill *f;
    int got = 0;

    for (; at < end; at++) {
        if (tx_char(t, at) != '{')
            continue;
        f = name_at(m, ahead, tx_read(t, at, (u8 *)ahead, sizeof ahead));
        if (f != NULL && f->text != NULL && f->text[0])
            return 2;
        if (f != NULL)
            got = 1;
    }
    return got;
}

static void copy_all(Make *m, const TxStore *t)
{
    u32 at, end;
    u16 attr, n = 0, k;
    const u32 len = tx_len(t);

    for (at = 0; at < len && m->rc == GE_OK; at = end + 1) {
        end = tx_para_end(t, at);
        if (names_in(m, t, at, end) == 1)
            continue;
        attr = tx_attr(t, end);
        m->line = 0;
        do {
            m->used = m->had = 0;
            copy_para(m, t, at, end);
            m->line++;
            for (k = 0; m->used && m->fill[k].name != NULL; k++)
                if (m->fill[k].lines && line_of(m->fill[k].text, m->line, &n))
                    m->had = 2;
            end_para(m, attr);
        } while (m->used && m->had == 2 && m->rc == GE_OK);
    }
    end_all(m);
}

/* ================= those that come with GUS ================= */

/* Writes a text of the resources as a note: "# ", "## " and "- " begin
 * headings and items. */
static int make_built(const char *dir, const char *name, u16 res)
{
    char path[GUS_PATH_MAX];
    char *text = (char *)mem_palloc(700);
    Make *m = (Make *)mem_pcalloc(sizeof *m);
    const char *s;
    u16 style, n;
    int rc = GE_NOMEM;

    if (text != NULL && m != NULL) {
        gus_strlcpy(text, tui_str(res), 700);
        rc = nt_free_name(path, sizeof path, dir, name);
        if (rc == GE_OK)
            rc = nt_doc_open(&m->d, path, DOC_CREATE | DOC_NOJOURNAL, NULL);
        if (rc == GE_OK) {
            for (s = text; *s; s += *s == '\n') {
                style = TXS_P;
                if (strncmp(s, "# ", 2) == 0)
                    style = TXS_H1;
                else if (strncmp(s, "## ", 3) == 0)
                    style = TXS_H2;
                else if (strncmp(s, "- ", 2) == 0)
                    style = TXS_LI;
                s += style == TXS_H2 ? 3 : style != TXS_P ? 2 : 0;
                n = (u16)strcspn(s, "\n");
                put(m, (const u8 *)s, n, 0);
                end_para(m, style);
                s += n;
            }
            end_all(m);
            if (m->rc == GE_OK)
                m->rc = nt_set_prop(m->d, "tags", name);
            rc = m->rc == GE_OK ? doc_save(m->d) : m->rc;
            doc_close(m->d);
        }
    }
    mem_pfree(m);
    mem_pfree(text);
    return rc;
}

static const struct {
    const char *name;
    const char *file;           /* 8.3 */
    u16 text;
} built[] = {
    { "meeting", "meeting.gw", STR_NT_T_MEETING },
    { "journal", "journal.gw", STR_NT_T_JOURNAL },
    { "project", "project.gw", STR_NT_T_PROJECT }
};

/* The directory of the templates, with those of GUS in it if it is new. */
static int template_dir(char *dir, u16 size)
{
    char root[GUS_PATH_MAX];
    OsStat st;
    u16 i;
    int rc = nt_root(root, sizeof root);

    if (rc == GE_OK)
        rc = os_path_join(dir, size, root, "template");
    if (rc != GE_OK || os_stat(dir, &st) == GE_OK)
        return rc;
    rc = nt_book_dir(dir, size, "template");
    for (i = 0; i < GUS_COUNT(built) && rc == GE_OK; i++)
        rc = make_built(dir, built[i].name, built[i].text);
    return rc;
}

/* The file of a template: by its file name, which is made of its title. */
static int template_path(const char *tmpl, char *path, u16 size)
{
    char dir[GUS_PATH_MAX];
    OsStat st;
    u16 i;
    int rc = template_dir(dir, sizeof dir);

    if (rc == GE_OK)
        rc = os_path_join(path, size, dir, tmpl);
    if (rc != GE_OK || os_stat(path, &st) == GE_OK)
        return rc;
    for (i = 0; i < GUS_COUNT(built); i++)
        if (strcmp(tmpl, built[i].file) == 0) {
            /* The user has deleted it: that of GUS again. */
            rc = make_built(dir, built[i].name, built[i].text);
            return rc;
        }
    return GE_NOTFOUND;
}

/* ================= a new note ================= */

static void set_fill(Make *m, int i, const char *name, const char *text,
                     int lines)
{
    m->fill[i].name = name;
    m->fill[i].text = text;
    m->fill[i].lines = (u8)lines;
}

int nt_from_template(const char *dir, const char *title, const char *tmpl,
                     const NotesFill *fill, char *path, u16 size)
{
    static const NotesFill none;
    char from[GUS_PATH_MAX], today[12], me[TXC_AUTHOR_MAX + 1];
    Make *m = (Make *)mem_pcalloc(sizeof *m);
    const char *tags;
    TxDoc *tx = NULL;
    int rc = m != NULL ? template_path(tmpl, from, sizeof from) : GE_NOMEM;

    if (rc == GE_OK)
        rc = wr_read_file(&tx, from, WF_GW, 0);
    if (rc == GE_OK)
        rc = nt_free_name(path, size, dir, title);
    if (rc == GE_OK)
        rc = nt_doc_open(&m->d, path, DOC_CREATE | DOC_NOJOURNAL, NULL);
    if (rc != GE_OK) {
        tx_doc_free(tx);
        mem_pfree(m);
        return rc;
    }
    if (fill == NULL)
        fill = &none;
    gus_date_text(today, tui_today());
    wr_me(me, sizeof me);
    set_fill(m, 0, "title", title, 0);
    set_fill(m, 1, "date", fill->date != NULL ? fill->date : today, 0);
    set_fill(m, 2, "time", fill->time, 0);
    set_fill(m, 3, "place", fill->place, 0);
    set_fill(m, 4, "link", fill->link, 0);
    set_fill(m, 5, "user", me, 0);
    set_fill(m, 6, "people", fill->people, 1);
    set_fill(m, 7, "agenda", fill->agenda, 1);
    copy_all(m, tx->text);
    rc = m->rc;
    /* A heading of plain words is the name of the template. */
    if (rc == GE_OK && !names_in(m, tx->text, 0, tx_para_end(tx->text, 0)))
        rc = nt_set_title(m->d, title);
    tags = tx_prop_get(tx, "tags");
    if (rc == GE_OK && tags != NULL && *tags)
        rc = nt_set_prop(m->d, "tags", tags);
    if (rc == GE_OK && gus_stricmp(app_setting("paper", "a4"), "a4") != 0)
        rc = nt_set_prop(m->d, "page", app_setting("paper", "a4"));
    if (rc == GE_OK)
        rc = doc_save(m->d);
    if (rc == GE_OK)
        doc_close(m->d);
    else
        doc_discard(m->d);
    tx_doc_free(tx);
    mem_pfree(m);
    return rc;
}

/* Shows a page that may just have been made, with the cursor at its end if it
 * was. */
static int show(const char *path, int fresh)
{
    int rc = app_module_use(&notes_module);

    if (rc == GE_OK && fresh && nt_now != NULL)
        nt_book_refresh(&nt_now->book, 1);
    if (rc == GE_OK)
        rc = nt_open(path);
    if (rc == GE_OK && fresh && nt_now != NULL && nt_now->doc != NULL)
        ed_goto(nt_now->v, last(nt_now->doc));
    return rc;
}

/* The page with a title in a notebook: made if it is not there. */
static int page(const char *book, const char *title, const char *tmpl,
                const NotesFill *fill)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX];
    NtBook *b = NULL;
    int rc = nt_book_dir(dir, sizeof dir, book), fresh = 0;
    u16 id = NT_NONE;

    if (rc == GE_OK && nt_now != NULL && strcmp(nt_now->book.dir, dir) == 0) {
        nt_book_finish(&nt_now->book);
        id = nt_id_titled(&nt_now->book, title);
        if (id != NT_NONE)
            rc = nt_path(&nt_now->book, id, path, sizeof path);
    } else if (rc == GE_OK) {
        b = (NtBook *)mem_palloc(sizeof *b);
        rc = b != NULL ? nt_book_open(b, dir, NT_BY_DATE) : GE_NOMEM;
        if (rc == GE_OK) {
            nt_book_finish(b);
            id = nt_id_titled(b, title);
            if (id != NT_NONE)
                rc = nt_path(b, id, path, sizeof path);
            nt_book_close(b);
        }
        mem_pfree(b);
    }
    if (rc == GE_OK && id == NT_NONE) {
        fresh = 1;
        rc = nt_from_template(dir, title, tmpl, fill, path, sizeof path);
    }
    if (rc != GE_OK) {
        nt_error(STR_NT_CANNOT_MAKE, title, rc);
        return GE_CANCEL;
    }
    return show(path, fresh);
}

int notes_page(const char *title, const char *tmpl, const NotesFill *fill)
{
    char file[14];
    int rc = app_module_use(&notes_module);

    if (rc != GE_OK)
        return rc;
    gus_strlcpy(file, tmpl, 9);
    gus_strlcat(file, ".gw", sizeof file);
    return page(strcmp(tmpl, "meeting") == 0 ? "meetings" : NULL, title, file,
                fill);
}

/* ================= the journal ================= */

/* A notebook for each year keeps the lists short: "days2026/20261229.gw". */
static int journal_place(i32 day, char *dir, char *path, char *title)
{
    char book[12], name[16];
    int y, m, d, rc;

    gus_civil_from_days(day, &y, &m, &d);
    gus_date_text(title, day);
    gus_fmt(book, sizeof book, "days%04d", y);
    gus_fmt(name, sizeof name, "%04d%02d%02d.gw", y, m, d);
    rc = nt_root(path, GUS_PATH_MAX);
    if (rc == GE_OK)
        rc = os_path_join(dir, GUS_PATH_MAX, path, book);
    return rc == GE_OK ? os_path_join(path, GUS_PATH_MAX, dir, name) : rc;
}

int notes_journal_path(i32 day, char *path, u16 size)
{
    char dir[GUS_PATH_MAX], full[GUS_PATH_MAX], title[12];
    OsStat st;
    int rc = journal_place(day, dir, full, title);

    if (rc == GE_OK)
        rc = os_stat(full, &st);
    if (rc == GE_OK && gus_strlcpy(path, full, size) >= size)
        rc = GE_TOOBIG;
    return rc;
}

int notes_journal(i32 day)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], title[12];
    OsStat st;
    int rc = app_module_use(&notes_module), fresh = 0;

    if (rc == GE_OK)
        rc = journal_place(day, dir, path, title);
    if (rc == GE_OK && os_stat(path, &st) != GE_OK) {
        fresh = 1;
        rc = os_mkdir(dir);
        if (rc == GE_OK || rc == GE_EXISTS)
            rc = nt_from_template(dir, title, "journal.gw", NULL, path,
                                  sizeof path);
    }
    if (rc != GE_OK) {
        nt_error(STR_NT_CANNOT_MAKE, title, rc);
        return rc;
    }
    return show(path, fresh);
}

/* ================= choosing one ================= */

int nt_template_pick(Notes *n)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], title[NT_TITLE];
    char (*name)[NT_TITLE], (*file)[OS_NAME_MAX];
    const char *item[NAMES];
    NtBook *b = (NtBook *)mem_palloc(sizeof *b);
    int count = 0, i = -1, known, rc = template_dir(dir, sizeof dir);
    u16 row;

    name = (char (*)[NT_TITLE])mem_palloc(NAMES * NT_TITLE);
    file = (char (*)[OS_NAME_MAX])mem_palloc(NAMES * OS_NAME_MAX);
    if (b == NULL || name == NULL || file == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK)
        rc = nt_book_open(b, dir, NT_BY_TITLE);
    if (rc == GE_OK) {
        nt_book_finish(b);
        for (row = 0; row < b->n && count < NAMES; row++) {
            nt_str(b, nt_row(b, row), NT_S_NAME, file[count], OS_NAME_MAX);
            nt_str(b, nt_row(b, row), NT_S_TITLE, name[count], NT_TITLE);
            /* "{title}" says nothing: the tag of it, or the file. */
            if (name[count][0] == '{' || name[count][0] == 0)
                nt_str(b, nt_row(b, row), NT_S_TAGS, name[count], NT_TITLE);
            if (name[count][0] == 0)
                gus_strlcpy(name[count], file[count], NT_TITLE);
            item[count] = name[count];
            count++;
        }
        nt_book_close(b);
        i = tui_pick(tui_str(STR_NT_TEMPLATE), item, count, 0);
    }
    title[0] = 0;
    if (i >= 0 && (tui_prompt(tui_str(STR_NT_TEMPLATE),
                              tui_str(STR_NT_NEW_LABEL), title,
                              sizeof title) != IDOK || title[0] == 0 ||
                   !nt_leave(n)))
        i = -1;
    if (rc == GE_OK && i >= 0) {
        known = nt_book_known(&n->book);
        rc = nt_from_template(n->book.dir, title, file[i], NULL, path,
                              sizeof path);
        if (rc == GE_OK) {
            nt_written(n, path, known);
            rc = nt_show_new(n, path);
            i = 0;
        }
    }
    mem_pfree(file);
    mem_pfree(name);
    mem_pfree(b);
    if (rc != GE_OK)
        nt_error(STR_NT_CANNOT_MAKE, title, rc);
    return rc != GE_OK ? rc : i < 0 ? GE_CANCEL : GE_OK;
}
