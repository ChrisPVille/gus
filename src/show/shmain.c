/* shmain.c -- Show as a module of the session: opening decks, templates,
 * import. */
#include "sh_int.h"
#include "app_int.h"
#include "gusres.h"
#include <string.h>

/* ================= opening ================= */

static int open_new(void)
{
    WrDoc *d = NULL;
    int rc = wr_doc_open_as(&d, &sh_kind_deck, NULL, 0, NULL);

    return wr_show(d, rc, tui_str(STR_SH_NEW), NULL);
}

int sh_open(const char *path)
{
    static DocOpenInfo info;
    WrDoc *d = NULL;
    int rc;

    if (path == NULL)
        return open_new();
    d = wr_doc_find(path);
    if (d != NULL) {
        tui_win_activate(wr_win_of(d)->win);
        return GE_OK;
    }
    rc = wr_doc_open_as(&d, &sh_kind_deck, path, 0, &info);
    if (rc == GE_NOTFOUND) {
        if (tui_msgboxf(tui_str(STR_SH_OPEN), TUI_MB_YESNO,
                        tui_str(STR_SH_CREATE), os_path_base(path)) != IDYES)
            return GE_CANCEL;
        rc = wr_doc_open_as(&d, &sh_kind_deck, path, DOC_CREATE, &info);
    }
    return wr_show(d, rc, os_path_base(path), &info);
}

/* An untitled deck with what is in a file; source: where it came from, or
 * "". */
static int make_from(const char *path, int fmt, int remember)
{
    char abs[GUS_PATH_MAX];
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc == GE_OK) {
        app_tell_begin(tui_str(STR_DOC_OPEN), tui_str(STR_DOC_READING),
                       app_file_size(abs));
        rc = sh_read_file(&tx, abs, fmt);
        app_tell_end();
    }
    if (rc == GE_OK)
        rc = wr_doc_adopt_as(&d, &sh_kind_deck, tx, remember ? abs : "", 0);
    rc = wr_show(d, rc, os_path_base(path), NULL);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_SH_IMPORTED), os_path_base(path));
    app_import_tags();
    return rc;
}

int sh_import(const char *path)
{
    return make_from(path, sh_format_of(path), 1);
}

int sh_template(const char *path)
{
    return make_from(path, WF_DECK, 0);
}

/* ================= the module ================= */

#ifndef GUS_DOS
static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    (void)arg;
    return cmd == CMD_SHOW_FOLLOW ? sh_follow() : GE_UNSUPPORTED;
}

static u8 cmd_state(void *ctx, u16 cmd)
{
    (void)ctx;
    return (u8)(cmd == CMD_SHOW_FOLLOW ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}
#endif

/* Journals, print jobs, searching and leaving are Write's. */
static int init(void)
{
    int rc = app_module_use(&write_module);

    doc_type_add(&sh_doctype);
#ifdef GUS_FULL
    (void)app_go_set("show", sh_go_pos);
    (void)show_object_type(&sh_table_type);
#endif
#ifndef GUS_DOS
    if (rc == GE_OK)
        rc = tui_cmd_handler(command, cmd_state, NULL);
#endif
    return rc;
}

/* The title in the header lines of a deck, or "". */
static void read_title(const char *path, char *buf, u16 size)
{
    u8 b[256];
    char line[100];
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    int more;

    buf[0] = 0;
    if (f < 0)
        return;
    io_rd_file(&r, f, b, sizeof b);
    do {
        if (io_get_line(&r, line, sizeof line, &more) < 0 || line[0] != '%')
            break;
        if (strncmp(line, "%title ", 7) == 0)
            gus_strlcpy(buf, line + 7, size);
    } while (buf[0] == 0);
    os_close(f);
}

static int describe(const char *path, char *buf, u16 size)
{
    char title[64];
    OsStat st;
    int rc = os_stat(path, &st), large;

    if (rc != GE_OK)
        return rc;
    large = st.size >= 10240;
    read_title(path, title, sizeof title);
    gus_fmt(buf, size, tui_str(title[0] ? STR_SH_DESCRIBE_T
                                        : STR_SH_DESCRIBE),
            (unsigned long)(large ? (st.size + 1023) / 1024 : st.size),
            tui_str(large ? STR_WR_KB : STR_WR_BYTES), title);
    return GE_OK;
}

const GusModule show_module = {
    "show", "Show", "gs;gt", init, sh_open, sh_batch, describe
};
