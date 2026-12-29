/* ntfile.c -- the files of notes: notebooks, names, creating a note and
 * changing its title and properties. */
#include "nt_int.h"
#include "wr_int.h"             /* wr_reason */
#include "gusres.h"
#include <string.h>

/* ================= messages ================= */

const char *nt_reason(int status)
{
    return wr_reason(status);
}

void nt_error(u16 verb, const char *name, int status)
{
    char what[NT_TITLE + 60];

    gus_fmt(what, sizeof what, tui_str(verb), name);
    tui_error(what, status);
}

/* ================= notebooks ================= */

static int make_dir(const char *path)
{
    const int rc = os_mkdir(path);

    return rc == GE_EXISTS ? GE_OK : rc;
}

int nt_root(char *buf, u16 size)
{
    char given[GUS_PATH_MAX], data[GUS_PATH_MAX];
    int rc = os_dir_data(given, sizeof given);

    if (rc == GE_OK)
        rc = os_path_abs(data, sizeof data, given);
    if (rc == GE_OK)
        rc = os_path_join(buf, size, data, "notes");
    return rc == GE_OK ? make_dir(buf) : rc;
}

const char *nt_book_name(void)
{
    return app_setting("notes.book", "general");
}

int nt_book_dir(char *buf, u16 size, const char *book)
{
    char root[GUS_PATH_MAX];
    int rc = nt_root(root, sizeof root);

    if (book == NULL)
        book = nt_book_name();
    /* One directory, not a way out of here. */
    if (*book == 0 || *book == '.' || strpbrk(book, "/\\:") != NULL)
        return GE_RANGE;
    if (rc == GE_OK)
        rc = os_path_join(buf, size, root, book);
    return rc == GE_OK ? make_dir(buf) : rc;
}

int nt_free_name(char *path, u16 size, const char *dir, const char *title)
{
    char name[16], num[12];
    OsStat st;
    u16 n = 0, no;
    int rc, d = 0;

    for (; *title && n < 8; title++)
        if (gus_isalnum((u8)*title))
            name[n++] = (char)gus_tolower((u8)*title);
    if (n == 0) {
        strcpy(name, "note");
        n = 4;
    }
    for (no = 2; no < 10000; no++) {
        strcpy(name + GUS_MIN(n, 8 - d), d ? num : "");
        strcat(name, ".gw");
        rc = os_path_join(path, size, dir, name);
        if (rc != GE_OK)
            return rc;
        rc = os_stat(path, &st);
        if (rc == GE_NOTFOUND)
            return GE_OK;
        if (rc != GE_OK)
            return rc;
        d = gus_utoa(no, num);
    }
    return GE_EXISTS;
}

/* ================= changing a note ================= */

/* The styles that are not built in, as in Write. */
static const char *style_get(void *model, int i)
{
    return tx_style_name((const TxDoc *)model, TXS_USER + i);
}

static int style_set(void *model, int i, const char *name)
{
    return tx_style_renumber((TxDoc *)model, TXS_USER + i, name);
}

int nt_doc_open(Doc **out, const char *path, int flags, DocOpenInfo *info)
{
    static const DocNames names = { style_get, style_set };

    doc_type_names(ed_doctype_write.name, &names);
    return doc_open(out, &ed_doctype_write, path, flags, info);
}

static const TxStore *text_of(Doc *d)
{
    return ((const TxDoc *)doc_model(d))->text;
}

static int put_run(Doc *d, u32 pos, const char *s, u16 n, u16 attr)
{
    u8 op[300];
    const u16 len = tx_op_insert(op, sizeof op, pos, (const u8 *)s, n, attr);

    return len ? doc_apply(d, op, len, DOC_JOIN) : GE_TOOBIG;
}

int nt_append(Doc *d, const char *text, u16 n)
{
    u16 k;
    int rc = GE_OK;

    while (n > 0 && rc == GE_OK) {
        for (k = 0; k < n && k < 240 && text[k] != '\n'; k++)
            ;
        if (k == 0) {
            rc = put_run(d, tx_len(text_of(d)) - 1, "\n", 1, TXS_P);
            k = 1;
        } else if (k > 1 || (u8)text[0] >= ' ' || text[0] == '\t') {
            rc = put_run(d, tx_len(text_of(d)) - 1, text, k, 0);
        }                       /* a CR alone goes */
        text += k;
        n = (u16)(n - k);
    }
    return rc;
}

int nt_set_title(Doc *d, const char *title)
{
    const TxStore *t = text_of(d);
    u32 a = 0, e;
    u8 op[40];
    int rc = GE_OK;

    while ((e = tx_para_end(t, a)) == a && a + 1 < tx_len(t))
        a++;
    if (e == a)
        a = e = 0;              /* all is empty */
    doc_undo_break(d);
    if (*title)
        rc = put_run(d, a, title, (u16)strlen(title), 0);
    e += (u32)strlen(title);
    a += (u32)strlen(title);
    while (rc == GE_OK && e > a) {
        const u32 n = GUS_MIN(e - a, TX_OP_SPAN);

        rc = doc_apply(d, op, tx_op_delete(op, sizeof op, a, n), DOC_JOIN);
        e -= n;
    }
    doc_undo_break(d);
    return rc;
}

int nt_set_prop(Doc *d, const char *key, const char *value)
{
    u8 op[300];
    const u16 n = tx_op_prop(op, sizeof op, key, value);

    return n ? doc_apply(d, op, n, 0) : GE_TOOBIG;
}

void nt_clean_tags(char *tags)
{
    char *from = tags, *to = tags, *p;
    char after;
    u16 n;

    for (;;) {
        while (*from == ' ' || *from == ',' || *from == ';' || *from == '#')
            from++;
        if (*from == 0)
            break;
        for (n = 0; from[n] && strchr(" ,;", from[n]) == NULL; n++)
            ;
        after = from[n];        /* it may be written over */
        for (p = tags; p < to; p = strchr(p, ' ') + 1)
            if (gus_strnicmp(p, from, n) == 0 && p[n] == ' ')
                break;
        if (p >= to) {
            memmove(to, from, n);
            to += n;
            *to++ = ' ';
        }
        if (after == 0)
            break;
        from += n + 1;
    }
    if (to > tags)
        to--;
    *to = 0;
}

/* ================= creating ================= */

int nt_create(const char *dir, const char *title, const char *text,
              const char *tags, char *path, u16 size)
{
    char clean[NT_TAGS];
    Doc *d;
    int rc = nt_free_name(path, size, dir, title);

    if (rc == GE_OK)
        rc = nt_doc_open(&d, path, DOC_CREATE | DOC_NOJOURNAL, NULL);
    if (rc != GE_OK)
        return rc;
    rc = put_run(d, 0, title, (u16)strlen(title), 0);
    if (rc == GE_OK)
        rc = put_run(d, tx_len(text_of(d)) - 1, "\n", 1, TXS_H1);
    if (rc == GE_OK && text != NULL)
        rc = nt_append(d, text, (u16)strlen(text));
    if (rc == GE_OK && tags != NULL) {
        gus_strlcpy(clean, tags, sizeof clean);
        nt_clean_tags(clean);
        if (clean[0])
            rc = nt_set_prop(d, "tags", clean);
    }
    /* The paper of a new document is that of the settings, as in Write. */
    if (rc == GE_OK &&
        gus_stricmp(app_setting("paper", "a4"), "a4") != 0)
        rc = nt_set_prop(d, "page", app_setting("paper", "a4"));
    if (rc == GE_OK)
        rc = doc_save(d);
    doc_close(d);
    return rc;
}
