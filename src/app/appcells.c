/* appcells.c -- the clipboard: streams, the lines of cells, the converters
 * that are always there. */
#include "clip_int.h"
#include <string.h>

/* ================= streams ================= */

#define MEM_READ 30000U
#define FILE_BUF 1024U

typedef struct ClipRd {
    IoRd r;                     /* first: the caller has only this */
    char tmp[GUS_PATH_MAX];     /* "": none */
    u8 *buf;
} ClipRd;

/* Copies a form too long for one block into a file for the reader. */
static int to_file(ClipRd *c, int form)
{
    u32 pos = 0;
    i16 n;
    OsFile f;
    int rc = os_tmp_name(c->tmp, sizeof c->tmp);

    if (rc != GE_OK) {
        c->tmp[0] = 0;
        return rc;
    }
    f = os_open(c->tmp, OS_RDWR | OS_CREATE | OS_EXCL);
    if (f < 0) {
        c->tmp[0] = 0;
        return f;
    }
    while ((n = app_clip_read(0, form, pos, c->buf, FILE_BUF)) > 0) {
        if (os_write(f, c->buf, (u16)n) != n) {
            os_close(f);
            return GE_IO;
        }
        pos += (u16)n;
    }
    if (os_seek(f, 0, OS_SEEK_SET) != 0)
        n = GE_IO;
    if (n < 0) {
        os_close(f);
        return n;
    }
    io_rd_file(&c->r, f, c->buf, FILE_BUF);
    return GE_OK;
}

IoRd *app_clip_rd(int form, int *status)
{
    ClipRd *c = (ClipRd *)mem_pcalloc(sizeof *c);
    u32 len = app_clip_len(0, form);
    i16 n;
    int rc = GE_NOMEM;

    if (c != NULL) {
        c->r.f = -1;
        c->buf = (u8 *)mem_palloc(len <= MEM_READ ? (u16)(len + 1)
                                                  : (u16)FILE_BUF);
        if (c->buf != NULL && len <= MEM_READ) {
            n = app_clip_read(0, form, 0, c->buf, (u16)len);
            rc = n < 0 ? n : (u32)n == len ? GE_OK : GE_IO;
            io_rd_mem(&c->r, c->buf, (u16)GUS_MAX(n, 0));
        } else if (c->buf != NULL) {
            rc = to_file(c, form);
        }
    }
    *status = rc;
    if (rc == GE_OK)
        return &c->r;
    if (c != NULL)
        app_clip_rd_end(&c->r);
    return NULL;
}

void app_clip_rd_end(IoRd *r)
{
    ClipRd *c = (ClipRd *)(void *)r;

    if (c == NULL)
        return;
    if (c->r.f >= 0)
        os_close(c->r.f);
    if (c->tmp[0])
        os_remove(c->tmp);
    mem_pfree(c->buf);
    mem_pfree(c);
}

i16 app_clip_line(int form, u32 *pos, char *buf, u16 size)
{
    i16 n = app_clip_read(0, form, *pos, buf, (u16)(size - 1));
    char *end;
    u32 at;

    if (n <= 0)
        return n < 0 ? n : GE_EOF;
    end = (char *)memchr(buf, '\n', (u16)n);
    if (end != NULL) {
        *end = 0;
        *pos += (u32)(end - buf) + 1;
        return (i16)(end - buf);
    }
    buf[n] = 0;
    at = *pos + (u16)n;
    if (at >= app_clip_len(0, form)) {
        *pos = at;
        return n;               /* the last one, without its end */
    }
    /* Over the rest. */
    while ((n = app_clip_read(0, form, at, buf, (u16)(size - 1))) > 0) {
        end = (char *)memchr(buf, '\n', (u16)n);
        if (end != NULL) {
            at += (u32)(end - buf) + 1;
            break;
        }
        at += (u16)n;
    }
    *pos = at;
    buf[0] = 0;
    return GE_TOOBIG;
}

/* ================= cells ================= */

/* Cuts the next field off and puts in what \t, \n and \\ stand for. */
static char *field(char **line)
{
    char *s = *line, *p = s, *to = s;

    for (; *p && *p != '\t'; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            *to++ = (char)(*p == 't' ? '\t' : *p == 'n' ? '\n' : *p);
        } else {
            *to++ = *p;
        }
    }
    *line = *p ? p + 1 : p;
    *to = 0;
    return s;
}

static int number(const char *s, u16 *v)
{
    i32 n;

    if (gus_atoi(s, &n) <= 0 || n < 0 || n > 65535L)
        return GE_FORMAT;
    *v = (u16)n;
    return GE_OK;
}

int app_cells_line(char *line, AppCell *c)
{
    const char *row = field(&line), *col = field(&line), *kind = field(&line);

    c->kind = *kind;
    c->value = field(&line);
    c->formula = field(&line);
    c->format = field(&line);
    if (number(row, &c->row) != GE_OK || number(col, &c->col) != GE_OK ||
        *kind == 0 || strchr("ntbe-", *kind) == NULL)
        return GE_FORMAT;
    return GE_OK;
}

int app_cells_head(char *line, u16 *rows, u16 *cols, const char **origin)
{
    const char *word = field(&line), *version = field(&line);
    const char *r = field(&line), *c = field(&line);

    *origin = field(&line);
    if (strcmp(word, "cells") != 0)
        return GE_FORMAT;
    if (strcmp(version, "1") != 0)
        return GE_VERSION;
    if (number(r, rows) != GE_OK || number(c, cols) != GE_OK || *rows == 0 ||
        *cols == 0)
        return GE_FORMAT;
    return GE_OK;
}

int app_cells_field(const char *s, u16 n, int end)
{
    char out[2], tail = (char)end;
    u16 from = 0, i;

    for (i = 0; i < n; i++) {
        if (s[i] != '\t' && s[i] != '\n' && s[i] != '\\')
            continue;
        (void)app_clip_add(s + from, (u16)(i - from));
        out[0] = '\\';
        out[1] = (char)(s[i] == '\t' ? 't' : s[i] == '\n' ? 'n' : '\\');
        (void)app_clip_add(out, 2);
        from = (u16)(i + 1);
    }
    (void)app_clip_add(s + from, (u16)(n - from));
    return app_clip_add(&tail, 1);
}

/* ================= converters ================= */

#define LINE 2048

/* The text of a cell in a text form: line ends and tabs become blanks. In rich
 * text braces and backslashes get a backslash. */
static void put_value(const char *s, int rich)
{
    char out[64];
    u16 n = 0;

    for (; *s; s++) {
        if (n + 2 > (u16)sizeof out) {
            (void)app_clip_add(out, n);
            n = 0;
        }
        if (rich && strchr("\\{}", *s) != NULL)
            out[n++] = '\\';
        out[n++] = (char)((u8)*s < ' ' ? ' ' : *s);
    }
    (void)app_clip_add(out, n);
}

/* Cells as lines, each row with all of its columns. */
static int cells_to(int rich)
{
    static const char tag[] = "@tr ";
    char *line = (char *)mem_palloc(LINE);
    const char *origin;
    AppCell c;
    u32 pos = 0;
    u16 rows, cols, row = 0, col = 0;
    i16 n;
    int rc = GE_FORMAT;

    if (line == NULL)
        return GE_NOMEM;
    if (app_clip_line(CLIP_CELLS, &pos, line, LINE) > 0)
        rc = app_cells_head(line, &rows, &cols, &origin);
    if (rc == GE_OK && rich && rows == 1 && cols == 1)
        rc = GE_NOTFOUND;       /* a word, not a table */
    if (rc == GE_OK && rich) {
        (void)app_clip_add("%gus write 1\n", 13);
        (void)app_clip_add(tag, 4);
    }
    while (rc == GE_OK) {
        n = app_clip_line(CLIP_CELLS, &pos, line, LINE);
        if (n == GE_TOOBIG)
            continue;
        if (n < 0 && n != GE_EOF) {
            rc = n;
            break;
        }
        c.row = rows;           /* the end */
        c.col = 0;
        if (n >= 0 && (app_cells_line(line, &c) != GE_OK || c.row < row ||
                       c.row >= rows || c.col >= cols ||
                       (c.row == row && c.col < col)))
            continue;
        for (; row < c.row && app_clip_add("", 0) == GE_OK; row++) {
            for (; col + 1 < cols; col++)
                (void)app_clip_add("\t", 1);
            (void)app_clip_add("\n", 1);
            if (rich && row + 1 < rows)
                (void)app_clip_add(tag, 4);
            col = 0;
        }
        rc = app_clip_add("", 0);
        if (n == GE_EOF)
            break;
        for (; col < c.col; col++)
            (void)app_clip_add("\t", 1);
        if (c.kind != '-')
            put_value(c.value, rich);
    }
    if (rc == GE_OK && rich)
        rc = app_clip_add("@p\n", 3);
    mem_pfree(line);
    return rc;
}

int clip_cells_text(void)
{
    return cells_to(0);
}

/* A table of the lines of the text form, which has the cells as they look. */
static int text_to_rich(void)
{
    char in[64], out[140];
    u32 pos = 0;
    u16 i, k;
    i16 n;

    (void)app_clip_add("%gus write 1\n@tr ", 17);
    while ((n = app_clip_read(0, CLIP_TEXT, pos, in, sizeof in)) > 0) {
        pos += (u16)n;
        for (i = k = 0; i < (u16)n; i++) {
            if (k + 6 > (u16)sizeof out) {
                (void)app_clip_add(out, k);
                k = 0;
            }
            if (strchr("\\{}", in[i]) != NULL)
                out[k++] = '\\';
            out[k++] = in[i];
            if (in[i] == '\n' &&
                (i + 1U < (u16)n || pos < app_clip_len(0, CLIP_TEXT))) {
                memcpy(out + k, "@tr ", 4);
                k = (u16)(k + 4);
            }
        }
        if (app_clip_add(out, k) != GE_OK)
            break;
    }
    return n < 0 ? n : app_clip_add("@p\n", 3);
}

int clip_cells_rich(void)
{
    char line[80];
    const char *origin;
    u32 pos = 0;
    u16 rows, cols;

    if (app_clip_len(0, CLIP_TEXT) == 0)
        return cells_to(1);
    if (app_clip_line(CLIP_CELLS, &pos, line, sizeof line) <= 0 ||
        app_cells_head(line, &rows, &cols, &origin) != GE_OK)
        return GE_FORMAT;
    if (rows == 1 && cols == 1)
        return GE_NOTFOUND;     /* a word, not a table */
    return text_to_rich();
}

/* Records are lines of text as they are. */
int clip_records_text(void)
{
    char buf[128];
    u32 pos = 0;
    i16 n;
    u16 i, k;

    while ((n = app_clip_read(0, CLIP_RECORDS, pos, buf, sizeof buf)) > 0) {
        pos += (u16)n;
        for (i = k = 0; i < (u16)n; i++)
            if (buf[i] != '\r')
                buf[k++] = buf[i];
        if (app_clip_add(buf, k) != GE_OK)
            break;
    }
    return n < 0 ? n : GE_OK;
}
