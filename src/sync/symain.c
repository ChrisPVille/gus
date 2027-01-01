/* symain.c -- packets for another machine: the dialogs, and gus sync without a
 * screen. */
#include "sy_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define SUMMARY 3000U
#define ROW 76

void sy_line(IoWr *sum, u16 fmt, const char *name, unsigned n)
{
    char buf[160];

    gus_fmt(buf, sizeof buf, tui_str(fmt), name, n);
    io_puts(sum, buf);
    io_putc(sum, '\n');
}

/* ================= what a packet holds, for gus dump ================= */

static int dump_records(IoRd *r, IoWr *w, char *line)
{
    u32 a, b, c, d;
    int k, i, rc = GE_OK;

    while (sy_get_text(r, line, SY_LINE) == GE_OK && line[0])
        io_printf(w, "  %s\n", line);
    while (rc == GE_OK && (k = io_getc(r)) > 0) {
        rc = io_get_varint(r, &a);
        if (rc == GE_OK)
            rc = io_get_varint(r, &b);
        if (rc == GE_OK)
            rc = sy_get32(r, &c);
        io_printf(w, "  %c @%lu there @%lu %08lx", k, (unsigned long)a,
                  (unsigned long)b, (unsigned long)c);
        if (rc == GE_OK && k == 'A') {
            rc = sy_get32(r, &d);
            io_printf(w, " %08lx", (unsigned long)d);
        } else if (rc == GE_OK && k == 'S') {
            rc = io_get_varint(r, &d);
            io_putc(w, ' ');
            for (; rc == GE_OK && d > 0; d--) {
                i = io_getc(r);
                if (i < 0)
                    rc = GE_FORMAT;
                else if (i == '\t')
                    io_puts(w, " | ");
                else
                    io_putc(w, i);
            }
        } else if (k != 'D') {
            rc = GE_FORMAT;
        }
        io_putc(w, '\n');
    }
    return rc;
}

int sync_dump(const char *path, IoWr *w)
{
    char *line = (char *)mem_palloc(SY_LINE);
    u8 *io = (u8 *)mem_palloc(SY_IO);
    OsFile f = line != NULL && io != NULL ? os_open(path, OS_RD) : GE_NOMEM;
    SyncIn in;
    IoRd r;
    u32 id, seq, seen, size;
    int rc = f < 0 ? (int)f : GE_OK, kind = 0, i;

    if (rc == GE_OK) {
        io_rd_file(&r, f, io, SY_IO);
        rc = sy_read_head(&r, &in);
    }
    if (rc == GE_OK)
        io_printf(w, "packet from %s to %s, time %lu, documents %u\n",
                  in.from, in.to, (unsigned long)in.time, (unsigned)in.docs);
    while (rc == GE_OK && (kind = io_getc(&r)) != 'E') {
        if (kind != 'R' && kind != 'F') {
            rc = GE_FORMAT;
            break;
        }
        rc = sy_get_text(&r, line, OS_NAME_MAX);
        io_printf(w, "%s ", line);
        if (rc == GE_OK)
            rc = sy_get_text(&r, line, OS_NAME_MAX);
        if (rc == GE_OK)
            rc = sy_get32(&r, &id);
        if (rc == GE_OK)
            rc = io_get_varint(&r, &seq);
        if (rc == GE_OK)
            rc = io_get_varint(&r, &seen);
        if (rc != GE_OK)
            break;
        io_printf(w, "%s id %08lx packet %lu, has merged %lu%s\n", line,
                  (unsigned long)id, (unsigned long)seq, (unsigned long)seen,
                  io_getc(&r) ? ", complete" : "");
        if (kind == 'R') {
            rc = dump_records(&r, w, line);
            continue;
        }
        rc = sy_get32(&r, &id);
        if (rc == GE_OK)
            rc = sy_get32(&r, &seen);
        size = 0;
        i = io_getc(&r);
        if (rc == GE_OK && i > 0) {
            i = io_getc(&r);
            rc = io_get_varint(&r, &size);
        }
        io_printf(w, "  %08lx instead of %08lx, %lu bytes%s\n",
                  (unsigned long)id, (unsigned long)seen, (unsigned long)size,
                  i > 0 ? " of text" : "");
        for (; rc == GE_OK && size > 0; size--)
            if (io_getc(&r) < 0)
                rc = GE_FORMAT;
    }
    if (rc == GE_OK && io_wr_err(w) == GE_OK) {
        rc = sync_look(path, &in);
        io_printf(w, rc == GE_OK ? "complete\n" : "DAMAGED\n");
    }
    if (f >= 0)
        os_close(f);
    mem_pfree(io);
    mem_pfree(line);
    return rc;
}

/* ================= dialogs ================= */

typedef struct Summary {
    char *text;
    u16 rows;
} Summary;

static void summary_row(void *ctx, u16 row, char *buf, u16 size)
{
    const char *p = ((const Summary *)ctx)->text, *e;

    while (row-- > 0) {
        p = strchr(p, '\n');
        if (p == NULL)
            break;
        p++;
    }
    if (p == NULL)
        p = "";
    e = strchr(p, '\n');
    gus_strlcpy(buf, p, e != NULL ? (u16)GUS_MIN((u16)(e - p + 1), size)
                                  : size);
}

static int summary_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)id;
    if (msg == TUI_DM_INIT)
        tui_dlg_list(d, ID_SY_LIST, ((const Summary *)ctx)->rows, summary_row,
                     ctx);
    return 0;
}

/* Shows the lines of w, whose memory is text. */
static void show_summary(char *text, const IoWr *w)
{
    Summary s;
    TuiDlg *d;
    u16 i;

    text[GUS_MIN(w->len, SUMMARY - 1)] = 0;
    s.text = text;
    s.rows = 0;
    for (i = 0; text[i]; i++)
        s.rows = (u16)(s.rows + (text[i] == '\n'));
    d = tui_dlg_create(DLG_SY_SUMMARY, summary_proc, &s);
    if (d == NULL)
        return;
    tui_dlg_run(d);
    tui_dlg_free(d);
}

int sync_export_ask(const char *dir, const char *const *doc, int n)
{
    char peer[SY_NAME], path[GUS_PATH_MAX], name[16], *text;
    const char *topic = tui_help_context("sync");
    u32 size = 0;
    IoWr w;
    int rc = 0, i, k;

    gus_strlcpy(peer, app_setting("sync.peer", ""), sizeof peer);
    if (tui_prompt(tui_str(STR_SY_EXPORT), tui_str(STR_SY_FOR), peer,
                   sizeof peer) != IDOK || peer[0] == 0)
        goto done;
    for (i = k = 0; peer[i] && k < 8; i++)
        if (gus_isalnum((u8)peer[i]))
            name[k++] = (char)gus_tolower((u8)peer[i]);
    gus_strlcpy(name + k, k > 0 ? ".gsp" : "packet.gsp", (u16)(16 - k));
    if (os_path_join(path, sizeof path, dir, name) != GE_OK ||
        tui_file_dialog(tui_str(STR_SY_EXPORT), path, sizeof path, "gsp",
                        TUI_FD_SAVE) != IDOK || doc_finish_all() == GE_CANCEL)
        goto done;
    app_setting_set("sync.peer", peer);
    text = (char *)mem_palloc(SUMMARY);
    if (text == NULL) {
        tui_error(tui_str(STR_SY_EXPORT), GE_NOMEM);
        goto done;
    }
    io_wr_mem(&w, (u8 *)text, SUMMARY - 1);
    for (i = 0; i < n; i++)
        size += app_file_size(doc[i]);
    app_tell_begin(tui_str(STR_SY_EXPORT), tui_str(STR_SY_WORKING), size);
    sy_tell = app_tell;
    rc = sync_export(path, peer, doc, n, 0, &w);
    sy_tell = NULL;
    app_tell_end();
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_SY_MADE), peer, os_path_base(path));
    else if (rc != GE_CANCEL)
        tui_error(tui_str(STR_SY_EXPORT), rc);
    if (rc != GE_CANCEL)
        show_summary(text, &w);
    mem_pfree(text);
    rc = 1;
done:
    tui_help_context(topic);
    return rc;
}

static int import_ask(const char *path)
{
    char dir[GUS_PATH_MAX], label[100], day[11], *text;
    const char *topic;
    SyncIn in;
    GusDate t;
    IoWr w;
    int rc = sync_look(path, &in);

    if (rc != GE_OK) {
        tui_error(tui_str(STR_SY_IMPORT), rc);
        return GE_CANCEL;
    }
    topic = tui_help_context("sync");
    gus_date_from_time(in.time + (u32)os_tz_offset(in.time), &t);
    gus_fmt_date(day, &t);
    gus_fmt(label, sizeof label, tui_str(STR_SY_INTO), in.from, day);
    if (os_dir_data(dir, sizeof dir) != GE_OK)
        dir[0] = 0;
    (void)os_path_show(dir);
    text = (char *)mem_palloc(SUMMARY);
    if (text != NULL && tui_prompt(tui_str(STR_SY_IMPORT), label, dir,
                                   sizeof dir) == IDOK &&
        doc_finish_all() != GE_CANCEL) {
        io_wr_mem(&w, (u8 *)text, SUMMARY - 1);
        app_tell_begin(tui_str(STR_SY_IMPORT), tui_str(STR_SY_WORKING),
                       app_file_size(path));
        rc = sync_import(path, dir, &w);
        app_tell_end();
        if (rc != GE_OK && rc != GE_CANCEL && w.len == 0)
            tui_error(tui_str(STR_SY_IMPORT), rc);
        else if (rc == GE_OK)
            app_notifyf(tui_str(STR_SY_MERGED), in.from);
        if (rc != GE_CANCEL || w.len > 0)
            show_summary(text, &w);
    }
    mem_pfree(text);
    tui_help_context(topic);
    return GE_CANCEL;           /* no window */
}

/* ================= without a screen ================= */

static int complain(u16 fmt, const char *what, int status)
{
    char buf[160];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, tui_reason(status));
    gus_strlcat(buf, "\n", sizeof buf);
    os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

static int sync_batch(int argc, char **argv)
{
    const char *out = NULL, *in = NULL, *to = NULL, *dir = ".";
    u8 buf[128];
    IoWr w;
    int i, n = 0, all = 0, rc;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--export") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--import") == 0 && i + 1 < argc)
            in = argv[++i];
        else if (strcmp(argv[i], "--to") == 0 && i + 1 < argc)
            to = argv[++i];
        else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc)
            dir = argv[++i];
        else if (strcmp(argv[i], "--all") == 0)
            all = 1;
        else if (strncmp(argv[i], "--", 2) == 0)
            out = in = NULL, n = argc;
        else if (n < argc)
            argv[n++] = argv[i];
    }
    if ((out == NULL) == (in == NULL) || n >= argc ||
        (out != NULL && (to == NULL || n == 0 || strlen(to) >= SY_NAME)) ||
        (in != NULL && n > 0)) {
        out = tui_str(STR_SY_USAGE);
        i = argc == 2 && strcmp(argv[1], "--help") == 0;
        os_write(i ? OS_STDOUT : OS_STDERR, out, (u16)strlen(out));
        return !i;
    }
    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    rc = out != NULL ? sync_export(out, to, (const char *const *)argv, n, all,
                                   &w)
                     : sync_import(in, dir, &w);
    io_flush(&w);
    if (rc == GE_OK)
        return 0;
    return complain(STR_SY_CANNOT, out != NULL ? out : in, rc);
}

static int sync_init(void)
{
    return GE_OK;
}

const GusModule sync_module = {
    "sync", "Changes for another machine", ";gsp", sync_init, import_ask,
    sync_batch, NULL
};
