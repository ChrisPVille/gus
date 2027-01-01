/* wrconv.c -- formats (WR-8): reading and writing them. */
#include "wr_int.h"
#include "app_int.h"
#include <string.h>

#define FILE_BUF 4096U

static const struct {
    const char *name, *ext;
} formats[] = {
    { "", "" }, { "gw", "gw" }, { "txt", "txt" }, { "md", "md" },
    { "rtf", "rtf" }, { "tex", "tex" }, { "troff", "tr" },
    { "ps", "ps" }, { "pdf", "pdf" }, { "text", "prn" },
    { "pcl", "pcl" }, { "fx", "prn" }, { "lq", "prn" }
};

int wr_format(const char *name)
{
    u16 i;

    for (i = 1; i < GUS_COUNT(formats); i++)
        if (gus_stricmp(name, formats[i].name) == 0)
            return (int)i;
    return WF_NONE;
}

const char *wr_format_ext(int fmt)
{
    return formats[fmt].ext;
}

int wr_format_by(const char *ext)
{
    u16 i;

    for (i = 1; i < GUS_COUNT(formats); i++)
        if (gus_stricmp(ext, formats[i].ext) == 0)
            return (int)i;
    return WF_GW;
}

int wr_format_of(const char *path)
{
    return wr_format_by(os_path_ext(path));
}

int wr_read(TxDoc **out, IoRd *r, int fmt, int reflow)
{
    *out = NULL;
    io_tags = 0;
    switch (fmt) {
    case WF_GW:
        return tx_gw_load(out, r);
    case WF_TXT:
        return tx_txt_load(out, r, reflow);
    case WF_MD:
        return tx_md_load(out, r);
#ifndef GUS_DOS
    case WF_RTF:
        return wr_rtf_load(out, r);
#endif
    }
    return GE_UNSUPPORTED;
}

int wr_read_file(TxDoc **out, const char *path, int fmt, int reflow)
{
    OsFile f;
    IoRd r;
    void *model;
    u8 *buf;
    int rc;

    *out = NULL;
    if (fmt == WF_GW) {
        /* The file may lack what was saved a moment ago, or its name. */
        rc = doc_read(&model, &ed_doctype_write, path);
        *out = (TxDoc *)model;
        return rc;
    }
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    buf = (u8 *)mem_palloc(FILE_BUF);
    if (buf == NULL) {
        os_close(f);
        return GE_NOMEM;
    }
    io_rd_file(&r, f, buf, FILE_BUF);
    r.tell = app_tell;
    rc = wr_read(out, &r, fmt, reflow);
    if (io_rd_err(&r) == GE_CANCEL) {   /* half a text is none */
        if (rc == GE_OK)
            tx_doc_free(*out);
        *out = NULL;
        rc = GE_CANCEL;
    }
    mem_pfree(buf);
    os_close(f);
    return rc;
}

static int write_as(const TxDoc *tx, IoWr *w, int fmt, int width)
{
    const int crlf = os_names_83();
    int rc;

    switch (fmt) {
    case WF_GW:
        rc = tx_gw_save(tx, w, crlf);
        break;
    case WF_TXT:
        rc = tx_txt_save(tx, w, width, crlf);
        break;
    case WF_MD:
        rc = tx_md_save(tx, w, crlf);
        break;
#ifndef GUS_DOS
    case WF_RTF:
        rc = wr_rtf_save(tx, w, crlf);
        break;
    case WF_TEX:
        rc = wr_tex_save(tx, w, crlf);
        break;
    case WF_TROFF:
        rc = wr_troff_save(tx, w, crlf);
        break;
#endif
    default:
        return GE_UNSUPPORTED;
    }
    return rc;
}

int wr_write(const TxDoc *tx, IoWr *w, int fmt, int width)
{
    TxDoc *plain = NULL, *values = NULL;
    int rc = GE_OK;

    if (fmt != WF_GW) {
        rc = wr_resolved(&values, tx);
        if (values != NULL)
            tx = values;
        if (rc == GE_OK)
            rc = wr_plain(&plain, tx);
    }
    if (rc == GE_OK)
        rc = write_as(plain != NULL ? plain : tx, w, fmt, width);
    if (values != NULL)
        tx_doc_free(values);
    if (plain != NULL)
        tx_doc_free(plain);
    return rc != GE_OK ? rc : io_flush(w);
}

int wr_write_file(const TxDoc *tx, const char *path, int fmt, int width)
{
    u8 *buf = (u8 *)mem_palloc(FILE_BUF);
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
    io_wr_file(&w, f, buf, FILE_BUF);
    w.tell = app_tell;
    rc = wr_write(tx, &w, fmt, width);
    mem_pfree(buf);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    return rc;
}
