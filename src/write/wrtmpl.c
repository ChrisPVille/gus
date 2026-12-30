/* wrtmpl.c -- templates (WR-19): documents that new ones begin as. Those of
 * GUS lie in tmpl/ of the installation, the user's own in tmpl/ beside his
 * settings; one of his hides one of GUS with the same file name. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define COUNT 40                /* templates offered */
#define TITLE 48

typedef struct Tmpl {
    char title[TITLE];
    char file[OS_NAME_MAX];
    u8 own;
} Tmpl;

/* ================= where they are ================= */

static int dir_of(int own, char *dir, u16 size)
{
    char root[GUS_PATH_MAX];
    int rc = own ? os_dir_config(root, sizeof root)
                 : os_dir_lib(root, sizeof root);

    return rc != GE_OK ? rc : os_path_join(dir, size, root, "tmpl");
}

static int path_of(const Tmpl *t, char *path, u16 size)
{
    char dir[GUS_PATH_MAX];
    int rc = dir_of(t->own, dir, sizeof dir);

    return rc != GE_OK ? rc : os_path_join(path, size, dir, t->file);
}

/* Adds one, in the order of the titles, unless its file is there already. */
static u16 add(Tmpl *all, u16 n, const char *file, int own)
{
    char path[GUS_PATH_MAX];
    Tmpl *t = all + n;
    Tmpl one;
    u16 i;

    if (n == COUNT || gus_stricmp(os_path_ext(file), "gw") != 0)
        return n;
    for (i = 0; i < n; i++)
        if (gus_stricmp(all[i].file, file) == 0)
            return n;
    t->own = (u8)own;
    gus_strlcpy(t->file, file, sizeof t->file);
    if (path_of(t, path, sizeof path) != GE_OK)
        return n;
    wr_file_prop(path, "%template ", t->title, TITLE);
    if (t->title[0] == 0)
        wr_file_prop(path, "%title ", t->title, TITLE);
    if (t->title[0] == 0)
        gus_strlcpy(t->title, file, TITLE);
    one = *t;
    for (i = n; i > 0 && gus_stricmp(all[i - 1].title, one.title) > 0; i--)
        all[i] = all[i - 1];
    all[i] = one;
    return (u16)(n + 1);
}

/* Reads both directories; one that is missing has none. */
static u16 find_all(Tmpl *all)
{
    char dir[GUS_PATH_MAX];
    OsDir *d = (OsDir *)mem_palloc(sizeof *d);
    OsDirEnt e;
    u16 n = 0;
    int own;

    if (d == NULL)
        return 0;
    for (own = 1; own >= 0; own--) {
        if (dir_of(own, dir, sizeof dir) != GE_OK ||
            os_opendir(d, dir) != GE_OK)
            continue;
        while (os_readdir_quick(d, &e) == GE_OK)
            if (!e.is_dir)
                n = add(all, n, e.name, own);
        os_closedir(d);
    }
    mem_pfree(d);
    return n;
}

/* ================= a new document ================= */

/* A letter keeps the day it was begun, and who wrote it: the fields for both
 * become text. */
static int fix_fields(TxDoc *tx)
{
    TxStore *t = tx->text;
    char code[8], day[12], me[TXC_AUTHOR_MAX + 1];
    const char *s;
    u32 pos;
    u16 n, attr;
    int rc = GE_OK;

    wr_today(day);
    wr_me(me, sizeof me);
    for (pos = 0; pos < tx_len(t) && rc == GE_OK; pos += n) {
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        if (!(attr & TXA_FIELD) || tx_char(t, pos) == '\n')
            continue;
        n = wr_part(t, pos, tx_len(t), TXA_FIELD);
        code[tx_read(t, pos, (u8 *)code, (u16)GUS_MIN(n, 7))] = 0;
        s = n == 4 && strcmp(code, "date") == 0 ? day
            : n == 6 && strcmp(code, "author") == 0 && me[0] ? me : NULL;
        if (s == NULL)
            continue;
        rc = tx_delete(t, pos, n);
        n = (u16)strlen(s);
        if (rc == GE_OK)
            rc = tx_insert(t, pos, (const u8 *)s, n,
                           (u16)(attr & ~(TXA_FIELD | TXA_FIELD_1)));
    }
    return rc;
}

/* The paper of the settings in place of that of the template. */
static int fix_paper(TxDoc *tx)
{
    const char *paper = app_setting("paper", "a4");
    const char *p = tx_prop_get(tx, "page");
    char spec[200];

    if (p == NULL)
        return gus_stricmp(paper, "a4") == 0 ? GE_OK
                                             : tx_prop_set(tx, "page", paper);
    /* Margins and the like come after the paper. */
    if (gus_strnicmp(p, "a4", 2) != 0 || (p[2] != 0 && p[2] != ' '))
        return GE_OK;
    gus_fmt(spec, sizeof spec, "%s%s", paper, p + 2);
    return tx_prop_set(tx, "page", spec);
}

/* What a template says about itself is not for the documents made from it. */
static int make_new(TxDoc *tx)
{
    char me[TXC_AUTHOR_MAX + 1];
    int rc = GE_OK;

    if (tx_prop_get(tx, "template") != NULL) {
        rc = tx_prop_set(tx, "template", NULL);
        if (rc == GE_OK)
            rc = fix_paper(tx);
        if (rc == GE_OK)
            rc = fix_fields(tx);
        if (rc == GE_OK && tx_prop_get(tx, "author") == NULL) {
            wr_me(me, sizeof me);
            rc = tx_prop_set(tx, "author", me);
        }
    }
    if (rc == GE_OK && tx_prop_get(tx, "rev") != NULL)
        rc = tx_prop_set(tx, "rev", NULL);
    return rc;
}

static int from_file(const char *path)
{
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc = wr_read_file(&tx, path, WF_GW, 0);

    if (rc == GE_OK) {
        rc = make_new(tx);
        if (rc != GE_OK)
            tx_doc_free(tx);
    }
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, "", 0);
    return wr_show(d, rc, os_path_base(path), NULL);
}

static int browse(char *path)
{
    gus_strlcpy(path, app_setting("home.dir", "."), GUS_PATH_MAX);
    return tui_file_dialog(tui_str(STR_WR_TEMPLATE), path, GUS_PATH_MAX, "gw",
                           TUI_FD_OPEN) == IDOK ? GE_OK : GE_CANCEL;
}

int wr_template(const char *path)
{
    char buf[GUS_PATH_MAX], other[40];
    const char *item[COUNT + 1];
    Tmpl *all;
    u16 n, i;
    int k, rc;

    if (path != NULL)
        return from_file(path);
    all = (Tmpl *)mem_palloc((u16)(COUNT * sizeof *all));
    if (all == NULL)
        return GE_NOMEM;
    n = find_all(all);
    for (i = 0; i < n; i++)
        item[i] = all[i].title;
    gus_strlcpy(other, tui_str(STR_WR_T_OTHER), sizeof other);
    item[n] = other;
    k = tui_pick(tui_str(STR_WR_TEMPLATE), item, (int)n + 1, 0);
    rc = k < 0 ? GE_CANCEL : k == (int)n ? browse(buf)
                                         : path_of(all + k, buf, sizeof buf);
    mem_pfree(all);
    return rc == GE_OK ? from_file(buf) : rc;
}

/* ================= saving one ================= */

/* A file for a template of this title: that of the one there is, if the user
 * wants it replaced, or a new one. */
static int file_for(const char *title, char *path, u16 size)
{
    char dir[GUS_PATH_MAX];
    Tmpl *all = (Tmpl *)mem_palloc((u16)(COUNT * sizeof *all));
    u16 n, i;
    int rc = GE_NOTFOUND;

    if (all == NULL)
        return GE_NOMEM;
    n = find_all(all);
    for (i = 0; i < n && rc == GE_NOTFOUND; i++)
        if (all[i].own && gus_stricmp(all[i].title, title) == 0)
            rc = tui_msgboxf(tui_str(STR_WR_T_SAVE), TUI_MB_YESNO,
                             tui_str(STR_WR_T_REPLACE), title) == IDYES
                ? path_of(all + i, path, size) : GE_CANCEL;
    mem_pfree(all);
    if (rc != GE_NOTFOUND)
        return rc;
    rc = dir_of(1, dir, sizeof dir);
    if (rc == GE_OK) {
        rc = os_mkdir(dir);
        if (rc == GE_EXISTS)
            rc = GE_OK;
    }
    return rc != GE_OK ? rc : app_name_83(path, size, dir, title, "gw");
}

/* The new file is complete before it takes the place of an old one. */
static int write_as(const TxDoc *tx, const char *title, const char *path)
{
    char temp[GUS_PATH_MAX];
    TxDoc *copy;
    int rc = wr_viewed(&copy, tx, TXV_ACCEPTED, 0, NULL);

    if (rc != GE_OK)
        return rc;
    gus_strlcpy(temp, path, sizeof temp);       /* memo.g~ */
    temp[strlen(temp) - 1] = '~';
    rc = tx_prop_set(copy, "template", title);
    if (rc == GE_OK && tx_prop_get(copy, "rev") != NULL)
        rc = tx_prop_set(copy, "rev", NULL);
    if (rc == GE_OK)
        rc = wr_write_file(copy, temp, WF_GW, 0);
    if (rc == GE_OK) {
        rc = os_rename(temp, path);
        if (rc != GE_OK)
            (void)os_remove(temp);
    }
    tx_doc_free(copy);
    return rc;
}

int wr_template_save(WrWin *w, const char *name)
{
    char title[TITLE], path[GUS_PATH_MAX];
    int rc;

    if (name != NULL) {
        gus_strlcpy(title, name, sizeof title);
    } else {
        app_doc_title(w->d->doc, title, sizeof title);
        if (tui_prompt(tui_str(STR_WR_T_SAVE), tui_str(STR_WR_T_NAME), title,
                       sizeof title) != IDOK || title[0] == 0)
            return GE_CANCEL;
    }
    rc = file_for(title, path, sizeof path);
    if (rc == GE_OK)
        rc = write_as(w->d->tx, title, path);
    if (rc == GE_CANCEL)
        return rc;
    if (rc != GE_OK)
        wr_error(STR_WR_CANNOT_SAVE, title, rc);
    else
        tui_status_msgf(tui_str(STR_WR_T_SAVED), title);
    return rc;
}
