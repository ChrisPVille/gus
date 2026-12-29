/* wrconv.c -- formats (WR-8): reading and writing them, copying documents. */
#include "wr_int.h"
#include <string.h>

#define FILE_BUF 4096U
#define COPY_RUN 512U

static const struct {
    const char *name, *ext;
} formats[] = {
    { "", "" }, { "gw", "gw" }, { "txt", "txt" }, { "md", "md" },
    { "ps", "ps" }, { "pdf", "pdf" }, { "text", "prn" },
    { "pcl", "pcl" }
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

int wr_format_of(const char *path)
{
    const char *ext = os_path_ext(path);
    u16 i;

    for (i = 1; i < GUS_COUNT(formats); i++)
        if (gus_stricmp(ext, formats[i].ext) == 0)
            return (int)i;
    return WF_GW;
}

int wr_read(TxDoc **out, IoRd *r, int fmt, int reflow)
{
    *out = NULL;
    switch (fmt) {
    case WF_GW:
        return tx_gw_load(out, r);
    case WF_TXT:
        return tx_txt_load(out, r, reflow);
    case WF_MD:
        return tx_md_load(out, r);
    }
    return GE_UNSUPPORTED;
}

int wr_read_file(TxDoc **out, const char *path, int fmt, int reflow)
{
    OsFile f = os_open(path, OS_RD);
    IoRd r;
    void *model;
    u8 *buf;
    int rc;

    *out = NULL;
    if (f < 0)
        return f;
    if (fmt == WF_GW) {
        /* The file may lack what was saved a moment ago. */
        os_close(f);
        rc = doc_read(&model, &ed_doctype_write, path);
        *out = (TxDoc *)model;
        return rc;
    }
    buf = (u8 *)mem_palloc(FILE_BUF);
    if (buf == NULL) {
        os_close(f);
        return GE_NOMEM;
    }
    io_rd_file(&r, f, buf, FILE_BUF);
    rc = wr_read(out, &r, fmt, reflow);
    mem_pfree(buf);
    os_close(f);
    return rc;
}

int wr_write(const TxDoc *tx, IoWr *w, int fmt, int width)
{
    int crlf = os_names_83(), rc;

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
    default:
        return GE_UNSUPPORTED;
    }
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
    rc = wr_write(tx, &w, fmt, width);
    mem_pfree(buf);
    rc2 = os_close(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    return rc;
}

/* ================= copying ================= */

static int copy_head(TxDoc *to, const TxDoc *tx)
{
    int i, rc = GE_OK;

    for (i = TXS_USER; i < tx_style_count(tx) && rc >= 0; i++)
        rc = tx_style_id(to, tx_style_name(tx, i), 1);
    for (i = 0; i < tx_prop_count(tx) && rc >= 0; i++)
        rc = tx_prop_set(to, tx_prop_key(tx, i), tx_prop_value(tx, i));
    return rc < 0 ? rc : GE_OK;
}

/* The records of suggestions, for the bars beside changed formats. */
static int copy_suggested(TxDoc *to, const TxDoc *tx)
{
    static u8 op[160];
    TxComment c;
    int i, rc = GE_OK;

    if (tx_sug_count(tx) == 0)
        return GE_OK;
    for (i = 0; rc == GE_OK && tx_cmt_get(tx, i, &c) == GE_OK; i++)
        if ((c.flags & TXC_SUG) && c.from != c.to)
            rc = tx_op_apply(to, op, tx_op_cmt(op, sizeof op, &c));
    return rc;
}

int wr_copy(TxDoc **out, const TxDoc *tx, int (*fn)(u16 permille))
{
    static u8 buf[COPY_RUN];
    TxDoc *to;
    const u32 last = tx_len(tx->text) - 1;
    u32 pos = 0;
    u16 n, attr, k = 0;
    int rc = tx_doc_new(&to);

    *out = NULL;
    if (rc != GE_OK)
        return rc;
    rc = copy_head(to, tx);
    while (rc == GE_OK && pos < last) {
        n = tx_run(tx->text, pos, buf, COPY_RUN, &attr);
        rc = tx_insert(to->text, pos, buf, n, attr);
        pos += n;
        if (fn != NULL && (++k & 31) == 0 && rc == GE_OK)
            rc = fn((u16)(pos / (last / 1000 + 1)));
    }
    if (rc == GE_OK)
        rc = tx_set_pattr(to->text, last, 1, 0xFFFF, tx_attr(tx->text, last));
    if (rc == GE_OK)
        rc = copy_suggested(to, tx);
    if (rc != GE_OK) {
        tx_doc_free(to);
        return rc;
    }
    *out = to;
    return GE_OK;
}
