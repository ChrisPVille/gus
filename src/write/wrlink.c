/* wrlink.c -- live links (WR-27): brings the tables and charts of a document
 * that come from a workbook up to date. What cannot be read keeps its last
 * values, and the caller is told. */
#include "wr_int.h"
#include "guschart.h"
#include <string.h>

#define CELL 200                /* bytes of a cell */
#define TABLE_ROWS 500

typedef struct Refresh {
    WrDoc *d;                   /* NULL: only tx */
    TxDoc *tx;
    const char *path;
    int join;
    u8 changed;                 /* what is at hand now */
    u8 *op;                     /* OP bytes */
    char *line;                 /* LINE bytes */
    char *was;
    WrLinkInfo *info;
    WrCells *cells;             /* the file read last: several links are */
    char file[GUS_PATH_MAX];    /* often to the same */
    int rc;                     /* of opening that */
} Refresh;

#define OP 4600
#define LINE WR_CHART_MAX

/* ================= words in a table's definition =================
 * They are parted by blanks: a blank in one is %20. */

static void unquote(char *s)
{
    char *to = s;

    for (; *s; s++) {
        if (s[0] == '%' && s[1] == '2' && (s[2] == '0' || s[2] == '5')) {
            *to++ = (char)(s[2] == '0' ? ' ' : '%');
            s += 2;
        } else {
            *to++ = *s;
        }
    }
    *to = 0;
}

int wr_word_get(const char *def, const char *key, char *buf, u16 size)
{
    if (!tx_word_get(def, key, buf, size)) {
        buf[0] = 0;
        return 0;
    }
    unquote(buf);
    return 1;
}

int wr_word_set(char *def, u16 size, const char *key, const char *value)
{
    char quoted[GUS_PATH_MAX];
    u16 k = 0;

    for (; *value && k < sizeof quoted - 4; value++) {
        if (*value == ' ' || *value == '%') {
            strcpy(quoted + k, *value == ' ' ? "%20" : "%25");
            k += 3;
        } else {
            quoted[k++] = *value;
        }
    }
    quoted[k] = 0;
    return tx_word_set(def, size, key, quoted);
}

/* ================= changes ================= */

static int apply(Refresh *r, u16 n)
{
    r->changed = 1;
    if (n == 0)
        return GE_TOOBIG;
    return r->d != NULL ? wr_apply(r->d, r->op, n, &r->join)
                        : tx_op_apply(r->tx, r->op, n);
}

/* Puts text in place of the characters from .. to-1 of a paragraph, which
 * keeps the look of its first one. */
static int put_text(Refresh *r, u32 from, u32 to, const char *s)
{
    const TxStore *t = r->tx->text;
    const u16 n = (u16)strlen(s);
    const u16 attr = from < to ? tx_attr(t, from) : 0;
    int rc = GE_OK;

    if (to - from == n && (n == 0 ||
        (tx_read(t, from, (u8 *)r->was, n) == n &&
         memcmp(r->was, s, n) == 0)))
        return rc;
    if (to > from)
        rc = apply(r, tx_op_delete(r->op, OP, from, to - from));
    if (rc == GE_OK && n > 0)
        rc = apply(r, tx_op_insert(r->op, OP, from, (const u8 *)s, n,
                                   (u16)(attr & ~TXA_FIRST)));
    return rc;
}

/* ================= tables ================= */

/* Row i of the cells as a line of the document. */
static int make_row(Refresh *r, u16 i, u16 cols)
{
    char cell[CELL];
    u16 k;

    r->line[0] = 0;
    for (k = 0; k < cols; k++) {
        wr_cells_text(r->cells, i, k, cell, sizeof cell);
        if (k > 0)
            gus_strlcat(r->line, "\t", LINE);
        if (gus_strlcat(r->line, cell, LINE) >= LINE)
            return GE_TOOBIG;
    }
    return GE_OK;
}

/* Fills the row at pos. Cell by cell, so that each keeps its look, unless
 * there are more or fewer now. */
static int fill_row(Refresh *r, u32 pos, u16 i, u16 cols)
{
    const TxStore *t = r->tx->text;
    char cell[CELL];
    u32 from, to;
    u16 k;
    int rc;

    if (tx_row_cells(t, pos) != cols) {
        rc = make_row(r, i, cols);
        return rc != GE_OK ? rc : put_text(r, pos, tx_para_end(t, pos),
                                           r->line);
    }
    for (k = 0, rc = GE_OK; k < cols && rc == GE_OK; k++) {
        wr_cells_text(r->cells, i, k, cell, sizeof cell);
        (void)tx_cell_pos(t, pos, k, &from, &to);
        rc = put_text(r, from, to, cell);
    }
    return rc;
}

/* Another row behind the one whose mark is at end; it is no header. */
static int add_row(Refresh *r, u32 end)
{
    static const u8 mark[1] = { '\n' };
    const u16 pattr = tx_attr(r->tx->text, end);
    int rc = apply(r, tx_op_insert(r->op, OP, end, mark, 1, pattr));

    if (rc == GE_OK && (pattr & TXP_STYLE) != TXS_TR)
        rc = apply(r, tx_op_pattr(r->op, OP, end + 1, 1, TXP_STYLE, TXS_TR));
    return rc;
}

static int refresh_table(Refresh *r, u32 def, u16 rows, u16 cols)
{
    const TxStore *t = r->tx->text;
    TxTable *b = (TxTable *)mem_palloc(sizeof *b);
    u32 pos, end;
    u16 i;
    int rc = GE_OK;

    if (b == NULL)
        return GE_NOMEM;
    if (!tx_table_at(r->tx, def, b) || b->rows == 0)
        rc = GE_FORMAT;         /* its rows are gone */
    else if (rows > TABLE_ROWS || cols > TX_COLS)
        rc = GE_TOOBIG;
    pos = rc == GE_OK ? b->from : 0;
    for (i = 0; i < rows && rc == GE_OK; i++) {
        if (i >= b->rows)       /* pos is behind the last one */
            rc = add_row(r, pos - 1);
        if (rc == GE_OK)
            rc = fill_row(r, pos, i, cols);
        pos = tx_para_end(t, pos) + 1;
    }
    if (rc == GE_OK && b->rows > rows) {
        /* The rows that are left over go with the marks in front of them. */
        for (end = pos; i < b->rows; i++)
            end = tx_para_end(t, end) + 1;
        rc = apply(r, tx_op_delete(r->op, OP, pos - 1, end - pos));
    }
    mem_pfree(b);
    return rc;
}

/* ================= charts ================= */

/* 1 for the words that a refresh writes. */
static int is_number_word(const char *key)
{
    return strcmp(key, "labels") == 0 || strcmp(key, "names") == 0 ||
           strcmp(key, "x") == 0 ||
           (key[0] == 'v' && gus_isdigit((u8)key[1]) && key[2] == 0);
}

/* Copies the words of s but those with numbers into buf; with plain also not
 * those that say where they come from. */
static int copy_words(char *buf, u16 size, const char *s, int plain)
{
    char key[16], *val = (char *)mem_palloc(LINE);
    int rc = val != NULL ? 1 : GE_NOMEM;

    while (rc == 1) {
        rc = ch_next(&s, key, sizeof key, val, LINE);
        if (rc == 1 && !is_number_word(key) &&
            !(plain && (strcmp(key, "link") == 0 ||
                        strcmp(key, "sheet") == 0 ||
                        strcmp(key, "range") == 0)))
            rc = ch_put(buf, size, key, val) == GE_OK ? 1 : GE_TOOBIG;
    }
    mem_pfree(val);
    return rc;
}

int wr_chart_word(const char *words, const char *want, char *buf, u16 size)
{
    char key[16];
    int rc;

    buf[0] = 0;
    while ((rc = ch_next(&words, key, sizeof key, buf, size)) != 0) {
        if (rc == 1 && strcmp(key, want) == 0)
            return 1;
        if (rc < 0 && rc != GE_TOOBIG)
            break;
    }
    buf[0] = 0;
    return 0;
}

static int refresh_chart(Refresh *r, u32 pos)
{
    char *look = (char *)mem_palloc(CH_LINE);
    int rc = look != NULL ? GE_OK : GE_NOMEM;

    if (rc == GE_OK) {
        look[0] = 0;
        rc = copy_words(look, CH_LINE, r->was + 6, 1);
    }
    r->line[0] = 0;
    if (rc == GE_OK)
        rc = copy_words(r->line, LINE - 6, r->was + 6, 0);
    if (rc == GE_OK)
        rc = wr_cells_chart(r->cells, look, r->line, LINE - 6);
    mem_pfree(look);
    if (rc != GE_OK)
        return rc;
    memmove(r->line + 6, r->line, strlen(r->line) + 1);
    memcpy(r->line, "chart ", 6);
    return put_text(r, pos, tx_para_end(r->tx->text, pos), r->line);
}

/* ================= all of them ================= */

/* Opens the file of a link, unless it is the one at hand. */
static int open_cells(Refresh *r, const char *name)
{
    char path[GUS_PATH_MAX];
    int rc = wr_rel_path(path, sizeof path, r->path, name);

    if (rc != GE_OK)
        return rc;
    if (strcmp(path, r->file) != 0) {
        wr_cells_close(r->cells);
        gus_strlcpy(r->file, path, sizeof r->file);
        r->rc = wr_cells_open(&r->cells, path);
    }
    return r->rc;
}

/* The link of the paragraph at pos, whose text is in r->was. */
static int one_link(Refresh *r, u32 pos, int chart, const char *file)
{
    char sheet[40], range[80];
    u16 rows, cols;
    int rc = open_cells(r, file);

    if (rc != GE_OK)
        return rc;
    if (chart) {
        (void)wr_chart_word(r->was + 6, "sheet", sheet, sizeof sheet);
        (void)wr_chart_word(r->was + 6, "range", range, sizeof range);
    } else {
        (void)wr_word_get(r->was, "sheet", sheet, sizeof sheet);
        (void)wr_word_get(r->was, "range", range, sizeof range);
    }
    rc = wr_cells_range(r->cells, sheet, range, &rows, &cols);
    if (rc != GE_OK)
        return rc;
    return chart ? refresh_chart(r, pos) : refresh_table(r, pos, rows, cols);
}

int wr_link_file(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    char *s;
    int kind = 0;

    buf[0] = 0;
    if (wr_is_chart(tx, pos))
        kind = WR_LINK_CHART;
    else if (tx_is_table_def(tx, tx_para_attr(tx->text, pos)))
        kind = WR_LINK_TABLE;
    if (kind == 0)
        return 0;
    s = (char *)mem_palloc(WR_CHART_MAX);
    if (s == NULL)
        return 0;
    (void)wr_para_text(tx, pos, s, WR_CHART_MAX);
    if (!(kind == WR_LINK_CHART ? wr_chart_word(s + 6, "link", buf, size)
                                : wr_word_get(s, "link", buf, size)))
        kind = 0;
    mem_pfree(s);
    return kind;
}

/* Remembers the first link that failed. */
static void note_failure(Refresh *r, const char *file, int rc)
{
    WrLinkInfo *f = r->info;

    if (f->failed++ == 0) {
        gus_strlcpy(f->bad, os_path_base(file), sizeof f->bad);
        f->rc = rc;
    }
}

static int refresh_all(Refresh *r)
{
    const TxStore *t = r->tx->text;
    char name[GUS_PATH_MAX];
    u32 pos;
    int kind, rc;

    for (pos = 0; pos < tx_len(t); pos = tx_para_end(t, pos) + 1) {
        kind = wr_link_file(r->tx, pos, name, sizeof name);
        if (kind == 0)
            continue;
        r->info->links++;
        r->changed = 0;
        (void)wr_para_text(r->tx, pos, r->was, LINE);
        rc = one_link(r, pos, kind == WR_LINK_CHART, name);
        r->info->changed += r->changed;
        if (rc == GE_NOMEM)
            return rc;
        if (rc != GE_OK)
            note_failure(r, name, rc);
    }
    return GE_OK;
}

int wr_has_links(const TxDoc *tx)
{
    char name[GUS_PATH_MAX];
    u32 pos = 0;

    while (wr_para_next(tx, WR_OBJECT, &pos)) {
        if (wr_link_file(tx, pos, name, sizeof name))
            return 1;
        pos = tx_para_end(tx->text, pos) + 1;
    }
    for (pos = 0; wr_para_next(tx, "table", &pos);
         pos = tx_para_end(tx->text, pos) + 1)
        if (wr_link_file(tx, pos, name, sizeof name))
            return 1;
    return 0;
}

int wr_links_update(WrDoc *d, TxDoc *tx, const char *path, WrLinkInfo *info)
{
    Refresh *r;
    int rc = GE_NOMEM;

    memset(info, 0, sizeof *info);
    if (!wr_has_links(tx))
        return GE_OK;
    r = (Refresh *)mem_pcalloc(sizeof *r);
    if (r == NULL)
        return rc;
    r->d = d;
    r->tx = tx;
    r->path = path;
    r->info = info;
    r->op = (u8 *)mem_palloc(OP);
    r->line = (char *)mem_palloc(LINE);
    r->was = (char *)mem_palloc(LINE);
    if (r->op != NULL && r->line != NULL && r->was != NULL)
        rc = refresh_all(r);
    if (d != NULL)
        doc_undo_break(d->doc);
    wr_cells_close(r->cells);
    mem_pfree(r->was);
    mem_pfree(r->line);
    mem_pfree(r->op);
    mem_pfree(r);
    return rc;
}
