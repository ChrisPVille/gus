/* ntexp.c -- export of a note or a notebook (NT-10), printing through
 * Write. */
#include "nt_int.h"
#include "wr_int.h"             /* formats and printing are Write's */
#include "gusres.h"
#include "guschar.h"
#include <string.h>

#define BUF 4096U
#define LINE 400

int nt_export_note(const char *from, const char *to, int fmt)
{
    TxDoc *tx;
    int rc = wr_read_file(&tx, from, WF_GW, 0);

    if (rc != GE_OK)
        return rc;
    rc = wr_write_file(tx, to, fmt, 0);
    tx_doc_free(tx);
    return rc;
}

/* Copies the text of a .gw file without its header. */
static int copy_body(const char *path, IoWr *w)
{
    char line[LINE];
    u8 *buf = (u8 *)mem_palloc(BUF);
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    i16 n;
    int more = 0, start = 1, head = 1;

    if (buf == NULL || f < 0) {
        mem_pfree(buf);
        if (f >= 0)
            os_close(f);
        return buf == NULL ? GE_NOMEM : f;
    }
    io_rd_file(&r, f, buf, BUF);
    io_rd_chars(&r, IO_CH_KEEP, 0);
    while ((n = io_get_line(&r, line, sizeof line, &more)) >= 0 ||
           n == GE_TOOBIG) {
        if (start && line[0] != '%')
            head = 0;
        if (!head) {
            io_puts(w, line);
            if (!more) {
                if (os_names_83())
                    io_putc(w, '\r');
                io_putc(w, '\n');
            }
        }
        start = !more;
    }
    os_close(f);
    mem_pfree(buf);
    n = (i16)io_rd_err(&r);
    return n != GE_OK ? n : io_wr_err(w);
}

/* The same of a note whose file is not complete: another session has just
 * saved it, or the machine stopped before it was. */
static int save_body(const char *path, IoWr *w)
{
    TxGwStep s;
    TxDoc *tx;
    int rc = wr_read_file(&tx, path, WF_GW, 0);

    if (rc != GE_OK)
        return rc;
    memset(&s, 0, sizeof s);
    s.started = 1;              /* without the header */
    s.crlf = (u8)os_names_83();
    do
        rc = tx_gw_step(tx, &s, w, BUF, "write");
    while (rc == GE_BUSY);
    tx_doc_free(tx);
    return rc;
}

int nt_export_book(NtBook *b, IoWr *w, int fmt, int (*progress)(u16 permille))
{
    char path[GUS_PATH_MAX];
    TxDoc *tx;
    u16 i;
    int rc = GE_OK;

    nt_book_finish(b);
    nt_filter(b, "");
    if (fmt == WF_GW)
        io_printf(w, os_names_83() ? "%%gus write 1\r\n%%title %s\r\n"
                                   : "%%gus write 1\n%%title %s\n",
                  os_path_base(b->dir));
    /* It does not say so: a file without the line reads the same. */
    if (fmt == WF_GW && w->f >= 0)
        io_wr_chars(w, CH_UTF8);
    for (i = 0; i < b->n && rc == GE_OK; i++) {
        if (progress != NULL &&
            progress((u16)((u32)i * 1000 / b->n)) != GE_OK)
            return GE_CANCEL;
        rc = nt_path(b, nt_row(b, i), path, sizeof path);
        if (rc != GE_OK)
            break;
        if (fmt == WF_GW) {
            rc = doc_settle(path);
            rc = rc == GE_OK ? copy_body(path, w) : save_body(path, w);
            continue;
        }
        rc = wr_read_file(&tx, path, WF_GW, 0);
        if (rc != GE_OK)
            break;
        if (i > 0)
            io_puts(w, os_names_83() ? "\r\n" : "\n");
        rc = wr_write(tx, w, fmt, 0);
        tx_doc_free(tx);
    }
    return rc;
}

static int book_to_file(Notes *n, const char *path, int fmt)
{
    u8 *buf = (u8 *)mem_palloc(BUF);
    OsFile f;
    IoWr w;
    int rc, rc2;

    if (buf == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    io_wr_file(&w, f, buf, BUF);
    tui_progress_begin(tui_str(STR_WR_EXPORT), os_path_base(path));
    rc = nt_export_book(&n->book, &w, fmt, tui_progress_update);
    tui_progress_end();
    if (rc == GE_OK)
        rc = io_flush(&w);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    mem_pfree(buf);
    return rc;
}

int nt_export(Notes *n, const char *path, int all)
{
    static u8 last;             /* the same type in both */
    char buf[GUS_PATH_MAX], name[20], from[GUS_PATH_MAX];
    TuiExport x;
    int rc, fmt;

    if (n->sel == NT_NONE)
        return GE_NOTFOUND;
    if (nt_save(n) != GE_OK)
        return GE_IO;
    if (path == NULL) {
        nt_path(&n->book, n->sel, from, sizeof from);
        gus_strlcpy(name, os_path_base(all ? n->book.dir : from), 9);
        name[strcspn(name, ".")] = 0;
        strcat(name, ".md");
        rc = os_path_join(buf, sizeof buf, app_start_dir(),
                          name);
        memset(&x, 0, sizeof x);
        x.title = all ? STR_NT_EXPORT_ALL : STR_NT_EXPORT;
        x.types = all ? STR_NT_X_ALL : STR_NT_X_TYPES;
        x.type = last;
        if (rc != GE_OK || tui_export_dialog(&x, buf, sizeof buf) != IDOK)
            return GE_CANCEL;
        last = (u8)x.type;
        path = buf;
        fmt = wr_format_by(x.ext);
    } else {
        fmt = wr_format_of(path);
    }
    if (fmt >= WF_PS && !all) { /* in the background, which tells */
        rc = nt_path(&n->book, n->sel, from, sizeof from);
        if (rc == GE_OK)
            rc = wr_export_file(from, path, fmt);
        if (rc != GE_OK && rc != GE_CANCEL)
            nt_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
        return rc;
    }
    if (fmt != WF_GW && fmt != WF_TXT && fmt != WF_MD)
        rc = GE_UNSUPPORTED;
    else if (all)
        rc = book_to_file(n, path, fmt);
    else if ((rc = nt_path(&n->book, n->sel, from, sizeof from)) == GE_OK)
        rc = nt_export_note(from, path, fmt);
    if (all) {
        n->book.low = 0;        /* the filter is gone */
        nt_list_changed(n);
    }
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_NT_EXPORTED), os_path_base(path));
    else if (rc != GE_CANCEL)
        nt_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
    return rc;
}

int nt_print(Notes *n)
{
    char path[GUS_PATH_MAX];
    int rc = nt_path(&n->book, n->sel, path, sizeof path);

    if (rc != GE_OK)
        return rc;
    if (nt_save(n) != GE_OK)
        return GE_IO;
    rc = wr_print_file(path);
    if (rc != GE_OK)
        nt_error(STR_WR_CANNOT_PRINT, os_path_base(path), rc);
    return rc;
}
