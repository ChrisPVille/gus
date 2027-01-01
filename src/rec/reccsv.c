/* reccsv.c -- tables as CSV text (RFC 4180), as spreadsheets write it. */
#include "rec_int.h"
#include "gusos.h"
#include <string.h>

/* ================= writing ================= */

static void put_value(IoWr *w, const char *s)
{
    const char *p;
    int quote = *s == ' ';

    for (p = s; *p; p++)
        quote |= *p == ',' || *p == '"' || *p == '\n' || *p == '\r' ||
            (*p == ' ' && p[1] == 0);
    if (!quote) {
        io_puts(w, s);
        return;
    }
    io_putc(w, '"');
    for (; *s; s++) {
        if (*s == '"')
            io_putc(w, '"');
        io_putc(w, *s);
    }
    io_putc(w, '"');
}

int rec_csv_write(RecView *v, IoWr *w, int crlf)
{
    const RecSet *s = rec_view_set(v);
    char *buf = (char *)mem_palloc(REC_SIZE_MAX + 1);
    const char *nl = crlf ? "\r\n" : "\n";
    int f, n = rec_field_count(s);
    u16 row;

    if (buf == NULL)
        return GE_NOMEM;
    io_wr_export(w);
    rec_view_finish(v);
    for (f = 0; f < n; f++) {
        if (f > 0)
            io_putc(w, ',');
        put_value(w, rec_field_info(s, f)->name);
    }
    io_puts(w, nl);
    for (row = 0; row < rec_view_count(v) && w->err == GE_OK; row++) {
        for (f = 0; f < n; f++) {
            if (f > 0)
                io_putc(w, ',');
            rec_get(s, rec_view_at(v, row), f, buf, REC_SIZE_MAX + 1);
            put_value(w, buf);
        }
        io_puts(w, nl);
    }
    mem_pfree(buf);
    return io_wr_err(w);
}

/* ================= reading ================= */

#define COLUMNS 64

typedef struct Csv {
    IoRd *r;
    char *buf;                  /* REC_TEXT_MAX + 1 bytes: a value */
    i8 field[COLUMNS];          /* of the columns, -1: none */
    u8 cols;
} Csv;

/* The bytes of a value that need no thought and are in the buffer of the
 * stream. */
static u16 plain_run(IoRd *r, int quoted, char *out, u16 room)
{
    const u8 *p = r->data + r->pos;
    u16 n = (u16)GUS_MIN(room, (u16)(r->len - r->pos)), k;
    u8 ch;

    for (k = 0; k < n; k++) {
        ch = *p++;
        if (ch == '"' || ch < ' ' || (ch == ',' && !quoted))
            break;
        *out++ = (char)ch;
    }
    r->pos = (u16)(r->pos + k);
    return k;
}

/* Reads a value; *end is what ended it: ',', '\n' or -1 at the end of the
 * file. Too long a value is an error: it is not cut. */
static int read_value(Csv *c, int *end)
{
    IoRd *r = c->r;
    u16 n = 0;
    int ch, quoted = 0;

    if (io_peek(r) == '"') {
        quoted = 1;
        (void)io_getc(r);
    }
    for (;;) {
        n = (u16)(n + plain_run(r, quoted, c->buf + n,
                                (u16)(REC_TEXT_MAX - n)));
        ch = io_getc(r);
        if (quoted && ch == '"') {
            if (io_peek(r) != '"') {
                quoted = 0;
                continue;
            }
            (void)io_getc(r);
        } else if (ch < 0 || (!quoted && (ch == ',' || ch == '\n'))) {
            break;
        } else if (ch == '\r' || ch == 0) {
            continue;
        }
        if (n >= REC_TEXT_MAX)
            return GE_TOOBIG;
        c->buf[n++] = (char)ch;
    }
    c->buf[n] = 0;
    *end = ch;
    return io_rd_err(r);
}

static int field_named(const RecSet *s, const char *name)
{
    int f;

    for (f = 0; f < rec_field_count(s); f++)
        if (gus_stricmp(rec_field_info(s, f)->name, name) == 0 ||
            gus_stricmp(rec_field_info(s, f)->label, name) == 0)
            return f;
    return -1;
}

/* The first line: which field a column is for. */
static int read_names(Csv *c, const RecSet *s, u16 *unknown)
{
    int end = ',', rc, f, some = 0;
    const char *name;

    while (end == ',') {
        rc = read_value(c, &end);
        if (rc != GE_OK)
            return rc;
        name = c->buf;
        /* Some programs begin the file with a byte order mark. */
        if (c->cols == 0 && strncmp(name, "\xEF\xBB\xBF", 3) == 0)
            name += name[3] == '"' ? 4 : 3;
        f = field_named(s, name);
        if (c->cols < COLUMNS)
            c->field[c->cols++] = (i8)f;
        if (f >= 0)
            some = 1;
        else
            ++*unknown;
    }
    return some ? GE_OK : GE_FORMAT;
}

/* One line into the draft; *any: it is not blank. */
static int read_row(Csv *c, const RecSet *s, RecDraft *r, i32 today, int *any)
{
    int end = ',', rc = GE_OK, f;
    u16 col;

    for (col = 0; end == ',' && rc == GE_OK; col++) {
        rc = read_value(c, &end);
        f = col < c->cols ? c->field[col] : -1;
        if (rc != GE_OK || f < 0 || c->buf[0] == 0)
            continue;
        *any = 1;
        if (rec_check(rec_field_info(s, f), c->buf, today, c->buf,
                      REC_TEXT_MAX + 1) == GE_OK)
            rc = rec_draft_set(r, f, c->buf);
    }
    return rc;
}

int rec_csv_read(Doc *d, IoRd *r, u16 *added, u16 *unknown, RecStepFn step,
                 void *ctx)
{
    const RecSet *s = rec_of(d);
    RecDraft *draft = NULL;
    RecBulk *bulk = NULL;
    i32 today = (i32)(os_time() / 86400UL);
    int rc, any, end;
    u32 id;
    Csv c;

    *added = *unknown = 0;
    memset(&c, 0, sizeof c);
    c.r = r;
    c.buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (c.buf == NULL)
        return GE_NOMEM;
    io_rd_import(r);
    rc = read_names(&c, s, unknown);
    if (rc == GE_OK)
        rc = rec_draft_new(&draft, s, REC_NONE);
    if (rc == GE_OK)
        rc = rec_bulk_new(&bulk, d);
    while (rc == GE_OK && io_peek(r) >= 0) {
        any = 0;
        rec_draft_clear(draft);
        rc = read_row(&c, s, draft, today, &any);
        if (rc == GE_OK && any)
            rc = rec_bulk_add(bulk, draft, 0, &id);
        if (rc == GE_OK && any)
            ++*added;
        if (rc == GE_OK && step != NULL)
            rc = step(ctx, *added);
    }
    if (rc == GE_OK)
        rc = io_rd_err(r);
    if (bulk != NULL) {                 /* those there are count already */
        end = rec_bulk_flush(bulk);
        rc = rc == GE_OK ? end : rc;
    }
    rec_bulk_free(bulk);
    rec_draft_free(draft);
    mem_pfree(c.buf);
    return rc;
}
