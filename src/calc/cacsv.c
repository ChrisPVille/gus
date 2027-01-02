/* cacsv.c -- comma- and tab-separated values, in and out.
 *
 * Reading: fields are parted by the separator; one that begins with a
 * quotation mark goes to the closing mark, with "" for a mark inside, and may
 * hold separators and line ends. What a field holds is what typing it would
 * give (fm_entry), except that only "=" begins a formula, so that a phone
 * number like -(030) is not taken for one; inside quotation marks nothing
 * is a formula. Rows and columns that do not fit are left out, and texts are
 * cut at 255 bytes. */
#include "ca_int.h"
#include "ca_rule.h"

#define field (ca_room->csv_field)

typedef struct Csv {
    IoRd *r;
    int sep;
    u16 n;                      /* bytes in field */
    u8 quoted;
} Csv;

/* Reads a field. Returns the character that ended it: the separator, '\n',
 * or -1 at the end of the file. */
static int read_field(Csv *c)
{
    int ch = io_getc(c->r), in = 0;

    c->n = 0;
    c->quoted = 0;
    if (ch == '"') {
        in = c->quoted = 1;
        ch = io_getc(c->r);
    }
    for (;; ch = io_getc(c->r)) {
        if (in) {
            if (ch < 0)
                break;
            if (ch == '"') {
                if (io_peek(c->r) != '"') {
                    in = 0;
                    continue;
                }
                (void)io_getc(c->r);
            } else if (ch == '\r' && io_peek(c->r) == '\n') {
                continue;
            }
        } else if (ch < 0 || ch == '\n' || ch == c->sep) {
            break;
        } else if (ch == '\r') {
            if (io_peek(c->r) == '\n')
                continue;
            ch = '\n';                  /* old Macintosh files */
            break;
        }
        if (ch == 0)
            ch = ' ';
        if (c->n < FM_SRC_MAX - 1)
            field[c->n++] = (char)ch;
    }
    field[c->n] = 0;
    return ch;
}

/* The separator: the one of , ; and tab that is in the first line most
 * often, outside quotation marks. */
static int find_sep(IoRd *r)
{
    static const char seps[] = ",;\t";
    u16 n[3], i, k;
    int in = 0, best = 0;
    u8 c;

    n[0] = n[1] = n[2] = 0;
    (void)io_peek(r);
    for (i = r->pos; i < r->len; i++) {
        c = r->data[i];
        if (c == '"')
            in = !in;
        else if (!in && (c == '\n' || c == '\r'))
            break;
        else if (!in)
            for (k = 0; k < 3; k++)
                n[k] = (u16)(n[k] + (c == (u8)seps[k]));
    }
    for (k = 1; k < 3; k++)
        if (n[k] > n[best])
            best = k;
    return seps[best];
}

/* What the field in hand is, as a cell. */
static void to_cell(CaBook *b, const FmCell *at, const Csv *c, CaCell *cell)
{
    u8 *const code = ca_room->csv_code;
    const char *fmt = NULL;
    int kind, look;

    memset(cell, 0, sizeof *cell);
    kind = fm_entry(&b->host, field, &cell->v, &fmt);
    if (kind == FM_ENT_EMPTY && c->n == 0) {
        cell->v.type = FMV_EMPTY;
        return;
    }
    if (kind == FM_ENT_FORMULA && field[0] == '=' && !c->quoted) {
        memset(&cell->v, 0, sizeof cell->v);
        if (fm_compile(&b->host, at, field, code, &cell->clen, NULL) ==
            GE_OK) {
            cell->flags = CE_FORMULA | CE_STALE;
            cell->code = code;
            return;
        }
    }
    /* Many programs put numbers into quotation marks, too; but 007 there is
     * no number. */
    if (c->quoted && field[0] == '0' && gus_isdigit((u8)field[1]))
        kind = FM_ENT_TEXT;
    if (kind != FM_ENT_VALUE) {
        cell->clen = 0;
        memset(&cell->v, 0, sizeof cell->v);
        cell->v.type = FMV_TEXT;
        cell->v.u.t = field;
        cell->v.len = GUS_MIN(c->n, FM_TEXT_MAX);
        return;
    }
    if (fmt) {
        look = ca_look_with(b, 0, fmt, 0, 0);
        if (look > 0)
            cell->look = (u16)look;
    }
}

/* A column of a new sheet becomes wide enough for the number *c. */
static void fit(CaBook *b, CaSheet *s, u16 col, const CaCell *c, u16 typed)
{
    CaCol k;
    u16 n;

    ca_col_get(s, col, &k);
    if (k.width && typed < k.width)
        return;                         /* as most are: another date, say */
    n = ca_need_width(b, s, col, c);
    if (n > (k.width ? k.width : CA_WIDTH)) {
        k.width = (u8)GUS_MIN(n, CA_WIDTH_MAX);
        (void)ca_col_set(s, col, &k);   /* no memory: it stays as it is */
    }
}

int ca_csv_load(CaBook *b, u8 sheet, IoRd *r, int sep)
{
    CaSheet *s = ca_sheet(b, sheet);
    Csv c;
    CaCell cell;
    FmCell at;
    int end, rc = GE_OK;
    u32 lost = 0;

    if (!s)
        return GE_RANGE;
    c.r = r;
    io_rd_import(r);
    if (r->chars == 0 && io_peek(r) == 0xEF && r->len - r->pos >= 3)
        r->pos = (u16)(r->pos + 3);     /* a byte order mark */
    c.sep = sep ? sep : find_sep(r);
    at.sheet = sheet;
    at.row = 0;
    while (rc == GE_OK && io_peek(r) >= 0) {
        u16 col = 0;

        do {
            end = read_field(&c);
            if (col < FM_COLS && at.row < FM_ROWS) {
                at.col = (u8)col;
                to_cell(b, &at, &c, &cell);
                if (cell.v.type != FMV_EMPTY || cell.flags)
                    rc = ca_st_write(&s->st, at.row, col, &cell);
                if (cell.look)
                    fit(b, s, col, &cell, c.n);
            } else if (c.n) {
                lost++;
            }
            if (col < FM_COLS)
                col++;
        } while (rc == GE_OK && end == c.sep);
        if (at.row < FM_ROWS)
            at.row++;
    }
    if (rc == GE_OK)
        rc = io_rd_err(r);
    if (rc == GE_OK && lost)
        rc = GE_TOOBIG;             /* what fits is there */
    b->all = 1;
    b->clock = 1;
    return rc;
}

int ca_tsv_paste(CaEdit *e, const FmCell *to, IoRd *r, FmRange *out)
{
    Csv c;
    CaCell cell, old;
    FmCell at = *to;
    CaSheet *s = ca_sheet(e->b, to->sheet);
    u16 col, wide = 0;
    int end;

    if (!s)
        return GE_RANGE;
    c.r = r;
    c.sep = '\t';
    while (e->rc == GE_OK && io_peek(r) >= 0) {
        if (at.row >= FM_ROWS)
            return e->rc = GE_TOOBIG;
        col = to->col;
        do {
            int own;

            end = read_field(&c);
            if (col >= FM_COLS)
                return e->rc = GE_TOOBIG;
            at.col = (u8)col;
            to_cell(e->b, &at, &c, &cell);
            own = cell.look;
            (void)ca_st_value(&s->st, at.row, at.col, &old);
            e->lost += old.v.type != FMV_EMPTY || (old.flags & CE_CODE);
            if (own == 0)               /* the cell keeps its look */
                cell.look = old.look;
            ca_put(e, &at, &cell);
            if (own)
                ca_widen(e, &at, &cell);
            col++;
            wide = GUS_MAX(wide, col);
        } while (end == '\t' && e->rc == GE_OK);
        at.row++;
    }
    if (at.row > to->row && wide)
        ca_range_set(out, to->sheet, to->row, to->col, (u16)(at.row - 1),
                     (u16)(wide - 1));
    return e->rc;
}

/* quote: in any case. */
static void put_field(IoWr *w, const char *s, u16 n, int sep, int quote)
{
    u16 i;

    if (n > 0 && (s[0] == ' ' || s[n - 1] == ' '))
        quote = 1;

    for (i = 0; i < n && !quote; i++)
        quote = s[i] == '"' || s[i] == '\n' || s[i] == '\r' ||
            (u8)s[i] == (u8)sep;
    if (!quote) {
        io_write(w, s, n);
        return;
    }
    io_putc(w, '"');
    for (i = 0; i < n; i++) {
        if (s[i] == '"')
            io_putc(w, '"');
        io_putc(w, s[i]);
    }
    io_putc(w, '"');
}

int ca_csv_save(CaBook *b, u8 sheet, const FmRange *range, IoWr *w, int sep,
                int how)
{
    CaSheet *s = ca_sheet(b, sheet);
    FmRange r;
    FmCell at;
    CaCell c;
    u16 row, col, n;
    u8 flags, align;
    const int crlf = how & CA_CSV_CRLF, less = how & CA_CSV_SHOWN;

    if (!s)
        return GE_RANGE;
    io_wr_export(w);
    if (range) {
        r = *range;
    } else {
        if (!ca_st_used(&s->st, CA_FILLED, &r))
            return io_wr_err(w);
        r.sheet = sheet;
        r.r0 = 0;
        r.c0 = 0;
    }
    at.row = r.r0;
    at.col = r.c0;
    row = r.r0;
    col = r.c0;
    while (at.row <= r.r1 &&
           ca_st_next(&s->st, &r, &at, CA_FILLED, &flags)) {
        for (; row < at.row; row++, col = r.c0) {
            if (less && ca_hidden(s, row))
                continue;
            for (; col < r.c1; col++)       /* every row has all columns */
                io_putc(w, sep);
            io_puts(w, crlf ? "\r\n" : "\n");
        }
        if (less && ca_hidden(s, row)) {
            at.row++;
            at.col = r.c0;
            continue;
        }
        for (; col < at.col; col++)
            io_putc(w, sep);
        (void)ca_st_value(&s->st, row, col, &c);
        if (c.v.type == FMV_ERR && c.v.err == FME_LITE)
            c.v.err = FME_NAME;         /* other programs do not know #LITE! */
        n = ca_show(b, s, col, &c, 0, field, FM_TEXT_MAX + 1, &align);
        put_field(w, field, n, sep,
                  c.v.type == FMV_TEXT && n > 0 && ca_misread(b, field));
        if (at.col < r.c1) {
            at.col++;
        } else {
            at.col = r.c0;
            at.row++;
        }
    }
    for (; row <= r.r1; row++, col = r.c0) {
        if (less && ca_hidden(s, row))
            continue;
        for (; col < r.c1; col++)
            io_putc(w, sep);
        io_puts(w, crlf ? "\r\n" : "\n");
    }
    return io_wr_err(w);
}
