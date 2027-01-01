/* pr_eps.c -- PostScript pictures (PR-17): finds the bounding box of an EPS
 * file and copies the file into PostScript output, between the commands that
 * Adobe's EPSF specification asks for (BE and EE of the prolog in pr_ps.c).
 *
 * A file as DOS programs write it begins with a table of where its PostScript
 * and its preview are; only the PostScript is used. */
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"
#include <string.h>

#define LINE_MAX_LEN 80
#define HEAD_LINES 300          /* comments looked at */
#define TAIL 4096UL             /* bytes at the end, for "(atend)" */
#define COPY_BUF 1024U

struct PrEpsCopy {
    OsFile f;
    u32 left;                   /* bytes of PostScript to be copied */
    u8 any;                     /* some of them have been */
    u8 last;                    /* the last one that was */
    u8 buf[COPY_BUF];
};

/* Little-endian 32 bits. */
static u32 le32(const u8 *p)
{
    return ((u32)p[3] << 24) | ((u32)p[2] << 16) | ((u16)(p[1] << 8)) | p[0];
}

/* Opens a file and finds where its PostScript is. */
static int open_eps(const char *path, OsFile *f, u32 *start, u32 *len)
{
    u8 head[12];
    i32 end;
    i16 n;

    *f = os_open(path, OS_RD);
    if (*f < 0)
        return *f;
    n = os_read(*f, head, sizeof head);
    end = os_seek(*f, 0, OS_SEEK_END);
    *start = 0;
    *len = end > 0 ? (u32)end : 0;
    if (n == (i16)sizeof head && head[0] == 0xC5 && head[1] == 0xD0 &&
        head[2] == 0xD3 && head[3] == 0xC6) {
        *start = le32(head + 4);
        *len = le32(head + 8);
    }
    if (end <= 0 || *start >= (u32)end || *len > (u32)end - *start ||
        os_seek(*f, (i32)*start, OS_SEEK_SET) < 0) {
        os_close(*f);
        return end < 0 ? GE_IO : GE_FORMAT;
    }
    return GE_OK;
}

/* A line that ends with CR, LF or both, cut to the buffer. Returns 0 at the
 * end of the file. */
static int get_line(IoRd *r, char *line)
{
    u16 n = 0;
    int c;

    c = io_getc(r);
    if (c < 0)
        return 0;
    for (; c >= 0 && c != '\n' && c != '\r'; c = io_getc(r))
        if (n + 1 < LINE_MAX_LEN && c != 4)
            line[n++] = (char)c;
    line[n] = 0;
    if (c == '\r' && io_peek(r) == '\n')
        (void)io_getc(r);
    return 1;
}

/* A number with decimals, in thousandths. Returns what follows, or NULL. */
static const char *number(const char *s, PrLen *v)
{
    u32 n = 0;
    int minus, digits = 0, dec = -1;

    while (*s == ' ' || *s == '\t')
        s++;
    minus = *s == '-';
    if (*s == '-' || *s == '+')
        s++;
    for (; gus_isdigit((u8)*s) || (*s == '.' && dec < 0); s++) {
        if (*s == '.') {
            dec = 0;
            continue;
        }
        digits++;
        if (dec == 3)
            continue;
        if (dec < 0 && n > 99999UL)
            return NULL;
        n = n * 10 + (u32)(*s - '0');
        if (dec >= 0)
            dec++;
    }
    for (dec = GUS_MAX(dec, 0); dec < 3; dec++)
        n *= 10;
    if (digits == 0 || n > 100000000UL)
        return NULL;
    *v = minus ? -(PrLen)n : (PrLen)n;
    return s;
}

/* Reads "%%BoundingBox: ..." . 1: it is, 0: another line, -1: "(atend)". */
static int box_line(const char *line, PrEps *e)
{
    PrEps b;

    if (strncmp(line, "%%BoundingBox:", 14) != 0)
        return 0;
    line += 14;
    if (gus_strstr(line, "(atend)", 1) != NULL)
        return -1;
    line = number(line, &b.x0);
    if (line != NULL)
        line = number(line, &b.y0);
    if (line != NULL)
        line = number(line, &b.x1);
    if (line != NULL)
        line = number(line, &b.y1);
    if (line == NULL || b.x1 - b.x0 < 100 || b.y1 - b.y0 < 100)
        return 0;
    *e = b;
    return 1;
}

typedef struct Look {
    u8 buf[256];
    char line[LINE_MAX_LEN];
} Look;

/* Finds the box of a file whose PostScript has len bytes from start on, where
 * the file is. */
static int look_for_box(Look *k, OsFile f, u32 start, u32 len, PrEps *e)
{
    IoRd r;
    u16 n;
    int found = 0;

    io_rd_file(&r, f, k->buf, sizeof k->buf);
    if (!get_line(&r, k->line) || strncmp(k->line, "%!", 2) != 0)
        return io_rd_err(&r) != GE_OK ? io_rd_err(&r) : GE_FORMAT;
    for (n = 0; n < HEAD_LINES && found == 0 && get_line(&r, k->line) &&
         k->line[0] == '%'; n++) {
        found = box_line(k->line, e);
        if (strncmp(k->line, "%%EndComments", 13) == 0)
            break;
    }
    if (found < 0) {
        found = 0;
        if (len > TAIL)
            start += len - TAIL;
        if (os_seek(f, (i32)start, OS_SEEK_SET) < 0)
            return GE_IO;
        io_rd_file(&r, f, k->buf, sizeof k->buf);
        while (get_line(&r, k->line))   /* the last one counts */
            if (box_line(k->line, e) > 0)
                found = 1;
    }
    if (io_rd_err(&r) != GE_OK)
        return io_rd_err(&r);
    return found > 0 ? GE_OK : GE_FORMAT;
}

int pr_eps_info(const char *path, PrEps *e)
{
    OsFile f;
    Look *k;
    u32 start, len;
    int rc = open_eps(path, &f, &start, &len);

    if (rc != GE_OK)
        return rc;
    k = (Look *)mem_palloc(sizeof *k);
    rc = k != NULL ? look_for_box(k, f, start, len, e) : GE_NOMEM;
    mem_pfree(k);
    os_close(f);
    return rc;
}

/* ---- PostScript output ---- */

static void put_name(IoWr *w, const char *path)
{
    const char *s = os_path_base(path);
    u16 n;

    for (n = 0; *s != 0 && n < 60; s++, n++)
        io_putc(w, (u8)*s > 32 && (u8)*s < 127 ? *s : '_');
}

int pr_eps_ps(PrOut *o, const char *path, const PrEpsAt *at,
              PrEpsCopy **copy)
{
    PrEpsCopy *c = (PrEpsCopy *)mem_palloc(sizeof *c);
    const PrEps *b = &at->box;
    IoWr *w = o->w;
    u32 start;
    int rc;

    if (c == NULL)
        return GE_NOMEM;
    rc = open_eps(path, &c->f, &start, &c->left);
    if (rc != GE_OK) {
        mem_pfree(c);
        return rc;
    }
    c->any = c->last = 0;
    /* To its place, scaled, with the corner of the box as origin. */
    io_puts(w, "BE\n");
    pr_put_fix(w, at->x);
    pr_put_fix(w, o->page->height - at->y - at->h);
    IO_PUT_CODE(w, "translate ");
    pr_put_fix(w, at->w);
    pr_put_fix(w, b->x1 - b->x0);
    io_puts(w, "div ");
    pr_put_fix(w, at->h);
    pr_put_fix(w, b->y1 - b->y0);
    IO_PUT_CODE(w, "div scale ");
    pr_put_fix(w, -b->x0);
    pr_put_fix(w, -b->y0);
    IO_PUT_CODE(w, "translate\n");
    pr_put_fix(w, b->x0);
    pr_put_fix(w, b->y0);
    io_puts(w, "moveto ");
    pr_put_fix(w, b->x1);
    pr_put_fix(w, b->y0);
    io_puts(w, "lineto ");
    pr_put_fix(w, b->x1);
    pr_put_fix(w, b->y1);
    io_puts(w, "lineto ");
    pr_put_fix(w, b->x0);
    pr_put_fix(w, b->y1);
    IO_PUT_CODE(w, "lineto closepath clip newpath\n%%BeginDocument: ");
    put_name(w, path);
    io_putc(w, '\n');
    *copy = c;
    return GE_OK;
}

int pr_eps_step(PrOut *o, PrEpsCopy *c)
{
    u16 n = (u16)GUS_MIN(c->left, (u32)COPY_BUF);
    u8 *p = c->buf;
    i16 got = n > 0 ? os_read(c->f, p, n) : 0;

    if (got < 0)
        return got;
    c->left -= (u32)got;
    if (got < (i16)n)
        c->left = 0;
    /* A Ctrl+D at the ends would end the job at the printer. */
    while (got > 0 && !c->any && *p == 4) {
        p++;
        got--;
    }
    while (got > 0 && c->left == 0 && p[got - 1] == 4)
        got--;
    if (got > 0) {
        c->any = 1;
        c->last = p[got - 1];
        io_write(o->w, p, (u16)got);
    }
    if (io_wr_err(o->w) != GE_OK || c->left > 0)
        return io_wr_err(o->w) != GE_OK ? io_wr_err(o->w) : GE_BUSY;
    if (c->last != '\n')
        io_putc(o->w, '\n');
    IO_PUT_CODE(o->w, "%%EndDocument\nEE\n");
    return io_wr_err(o->w);
}

void pr_eps_free(PrEpsCopy *c)
{
    if (c == NULL)
        return;
    os_close(c->f);
    mem_pfree(c);
}
