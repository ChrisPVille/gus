/* caimpdb.c -- reading and writing dBase III files (CA-19): the fields C, N,
 * F, D and L. The first row of the sheet has the names of the fields. */
#include "ca_int.h"
#include "ca_more.h"
#include "gusos.h"

#ifndef GUS_DOS

#define FIELDS 128
#define REC_MAX 4000

typedef struct DbfField {
    char name[11];
    char type;
    u8 len, dec;
    u16 at;                     /* in the record */
} DbfField;

typedef struct Dbf {
    DbfField f[FIELDS];
    u16 n;
    u8 rec[REC_MAX + 1];
    char text[FM_TEXT_MAX + 1];
} Dbf;

/* The language byte in the header, as Visual FoxPro and others write it. */
#define LANG_437 0x01
#define LANG_850 0x02
#define LANG_1252 0x03

static i32 digits(const u8 *p, u16 n)
{
    i32 v = 0;

    for (; n > 0; n--, p++) {
        if (!gus_isdigit(*p))
            return -1;
        v = v * 10 + *p - '0';
    }
    return v;
}

static void to_cell(CaBook *b, Dbf *d, const DbfField *f, int cp, CaCell *c)
{
    const u8 *p = d->rec + f->at;
    u16 n = f->len, i;
    i32 y, m, day;
    FmNum x;

    memset(c, 0, sizeof *c);
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == 0))
        n--;
    if (f->type != 'C')
        while (n > 0 && *p == ' ') {
            p++;
            n--;
        }
    if (n == 0)
        return;
    if (f->type == 'D' && n == 8) {
        y = digits(p, 4);
        m = digits(p + 4, 2);
        day = digits(p + 6, 2);
        if (y >= 1900 && m >= 1 && m <= 12 && day >= 1 &&
            day <= gus_days_in_month((int)y, (int)m)) {
            c->v.type = FMV_INT;
            c->v.u.i = gus_days_from_civil((int)y, (int)m, (int)day)
                + FM_DAY_1970;
            c->look = ca_imp_look(b, "yyyy-mm-dd", FM_ALIGN_AUTO);
            return;
        }
    }
    if (f->type == 'L') {
        if (strchr("TtYyFfNn", *p) == NULL)
            return;                     /* '?': not known */
        c->v.type = FMV_BOOL;
        c->v.err = (u8)(strchr("TtYy", *p) != NULL);
        return;
    }
    if ((f->type == 'N' || f->type == 'F') &&
        fm_num_parse((const char *)p, n, &x) == (int)n) {
        fm_val_set(&c->v, &x);
        if (f->dec > 0 && f->dec <= 15) {
            char fmt[20];

            strcpy(fmt, "0.");
            for (i = 0; i < f->dec; i++)
                fmt[2 + i] = '0';
            fmt[2 + i] = 0;
            c->look = ca_imp_look(b, fmt, FM_ALIGN_AUTO);
        }
        return;
    }
    n = (u16)GUS_MIN(n, FM_TEXT_MAX);
    for (i = 0; i < n; i++) {
        u8 ch = cp < 0 ? p[i] : ca_cp_in(cp, p[i]);

        d->text[i] = (char)(ch < ' ' ? ' ' : ch);
    }
    ca_imp_text(c, d->text, n);
}

int ca_dbf_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im)
{
    Dbf *d = mem_pcalloc(sizeof *d);
    u8 h[32];
    CaCell c;
    u32 records, row = 1, k;
    u16 head, size, at = 1, i, got = 32;
    int rc, ch, cp;

    if (d == NULL)
        return GE_NOMEM;
    rc = io_read(r, h, 32);
    records = (u32)h[4] | (u32)h[5] << 8 | (u32)h[6] << 16 | (u32)h[7] << 24;
    head = (u16)(h[8] | h[9] << 8);
    size = (u16)(h[10] | h[11] << 8);
    /* 3; with memos 0x83, 0xF5; FoxPro 0x30. dBase II (2) is another file. */
    if (rc != GE_OK || !((h[0] & 7) == 3 || h[0] == 0x30 || h[0] == 0xF5) ||
        head < 65 || size < 2 || size > REC_MAX) {
        mem_pfree(d);
        return rc == GE_NOMEM ? rc : GE_FORMAT;
    }
    cp = h[29] == LANG_437 || h[29] == 0 ? CA_CP_437
        : h[29] == LANG_850 ? CA_CP_850 : -1;
    /* the fields, 32 bytes each, up to a CR */
    while (got + 32 <= head && (ch = io_peek(r)) >= 0 && ch != 0x0D) {
        if (io_read(r, h, 32) != GE_OK)
            break;
        got = (u16)(got + 32);
        if (d->n == FIELDS || at + h[16] > size) {
            im->lost++;
            at = (u16)GUS_MIN((u32)at + h[16], REC_MAX);
            continue;
        }
        memcpy(d->f[d->n].name, h, 10);
        d->f[d->n].type = (char)h[11];
        d->f[d->n].len = h[16];
        d->f[d->n].dec = h[17];
        /* long texts of Clipper and FoxPro have the length in both bytes */
        if (h[11] == 'C')
            d->f[d->n].dec = 0;
        d->f[d->n].at = at;
        at = (u16)(at + h[16]);
        d->n++;
    }
    for (; got < head; got++)
        if (io_getc(r) < 0)
            break;
    if (d->n == 0)
        rc = GE_FORMAT;
    for (i = 0; i < d->n && rc == GE_OK; i++) {
        memset(&c, 0, sizeof c);
        ca_imp_text(&c, d->f[i].name, (u16)strlen(d->f[i].name));
        rc = ca_imp_cell(b, sheet, im, 0, i, &c);
        /* A date has 8 digits there and 10 characters here. */
        ca_imp_width(b, sheet, i, (u32)GUS_MIN(GUS_MAX(
                     d->f[i].type == 'D' ? 10 : d->f[i].len,
                     strlen(d->f[i].name)), 40) + 1);
    }
    for (k = 0; k < records && rc == GE_OK; k++) {
        if (io_peek(r) == 0x1A || io_read(r, d->rec, size) != GE_OK)
            break;                      /* fewer than it says */
        if (d->rec[0] == '*')
            continue;                   /* deleted */
        if (row >= FM_ROWS) {
            im->lost += records - k;
            break;
        }
        for (i = 0; i < d->n && rc == GE_OK; i++) {
            to_cell(b, d, &d->f[i], cp, &c);
            rc = ca_imp_cell(b, sheet, im, row, i, &c);
        }
        row++;
    }
    mem_pfree(d);
    return rc;
}

/* ================= writing ================= */

static void put16(IoWr *w, u16 v)
{
    io_putc(w, v & 255);
    io_putc(w, v >> 8);
}

/* A name that dBase takes: letters, digits, _; different from those before. */
static void field_name(Dbf *d, u16 k, const CaCell *c)
{
    char *s = d->f[k].name;
    u16 i, n = 0;
    int same, tries;
    char no[6];

    for (i = 0; c->v.type == FMV_TEXT && i < c->v.len && n < 10; i++) {
        if (gus_isalnum((u8)c->v.u.t[i]) && (u8)c->v.u.t[i] < 128)
            s[n++] = (char)gus_toupper((u8)c->v.u.t[i]);
        else if (n > 0)
            s[n++] = '_';
    }
    while (n > 0 && s[n - 1] == '_')
        n--;
    s[n] = 0;
    if (n == 0 || !gus_isalpha((u8)s[0])) {
        gus_fmt(s, 11, "FIELD%u", (unsigned)(k + 1));
        n = (u16)strlen(s);
    }
    for (tries = 2; ; tries++) {
        for (i = 0, same = 0; i < k; i++)
            same |= strcmp(d->f[i].name, s) == 0;
        if (!same)
            return;
        gus_fmt(no, sizeof no, "%d", tries);
        i = (u16)strlen(no);
        strcpy(s + GUS_MIN(n, 10 - i), no);
    }
}

/* The type and the size a column needs. */
static void measure(CaBook *b, Dbf *d, const FmRange *r, u16 k)
{
    CaSheet *s = b->sheet[r->sheet];
    DbfField *f = &d->f[k];
    FmRange one = *r;
    FmCell at;
    CaCell c;
    const CaLook *l;
    char num[64], *p;
    u16 n, whole = 0, after = 0, texts = 0;
    int bools = 0, dates = 0, nums = 0;
    u8 flags;

    one.r0++;
    one.c0 = one.c1 = (u8)(r->c0 + k);
    at.sheet = r->sheet;
    at.row = one.r0;
    at.col = one.c0;
    for (; at.row <= one.r1 &&
             ca_st_next(&s->st, &one, &at, CA_FILLED, &flags); at.row++) {
        (void)ca_st_value(&s->st, at.row, at.col, &c);
        l = ca_look_get(b, ca_look_at(s, at.col, c.look));
        n = fm_format(&c.v, "", 0, num, sizeof num, NULL);
        texts = (u16)GUS_MAX(texts, c.v.type == FMV_TEXT ? c.v.len : n);
        if (c.v.type == FMV_BOOL) {
            bools++;
        } else if (c.v.type == FMV_INT || c.v.type == FMV_NUM) {
            if (!l->general && c.v.type == FMV_INT && c.v.u.i > 0 &&
                (strchr(l->text, 'y') != NULL || strchr(l->text, 'd') != NULL))
                dates++;
            else
                nums++;
            if (strchr(num, 'E') != NULL)
                nums = -30000;          /* it needs its text */
            p = strchr(num, '.');
            whole = (u16)GUS_MAX(whole, p != NULL ? p - num : n);
            if (p != NULL)
                after = (u16)GUS_MAX(after, strlen(p) - 1);
        } else if (c.v.type != FMV_EMPTY) {
            nums = -30000;
        }
    }
    f->dec = 0;
    if (nums > 0 && dates == 0 && bools == 0) {
        f->type = 'N';
        f->dec = (u8)GUS_MIN(after, 15);
        f->len = (u8)(whole + (f->dec ? f->dec + 1 : 0));
    } else if (nums == 0 && dates > 0 && bools == 0) {
        f->type = 'D';
        f->len = 8;
    } else if (nums == 0 && dates == 0 && bools > 0) {
        f->type = 'L';
        f->len = 1;
    } else {
        f->type = 'C';
        f->len = (u8)GUS_MIN(GUS_MAX(texts, 1), 254);
    }
}

static void put_field(CaBook *b, const DbfField *f, const CaCell *c, IoWr *w)
{
    char buf[64], fmt[20];
    const char *s = buf;
    u16 n = 0, i;
    int y, m, d;

    (void)b;
    if (f->type == 'D') {
        if (c->v.type == FMV_INT) {
            gus_civil_from_days(c->v.u.i - FM_DAY_1970, &y, &m, &d);
            n = gus_fmt(buf, sizeof buf, "%04d%02d%02d", y, m, d);
        }
    } else if (f->type == 'L') {
        buf[n++] = (char)(c->v.type != FMV_BOOL ? '?' : c->v.err ? 'T' : 'F');
    } else if (f->type == 'N') {
        if (c->v.type == FMV_INT || c->v.type == FMV_NUM) {
            strcpy(fmt, f->dec ? "0." : "0");
            for (i = 0; i < f->dec; i++)
                fmt[2 + i] = '0';
            if (f->dec)
                fmt[2 + i] = 0;
            n = fm_format(&c->v, fmt, 0, buf, sizeof buf, NULL);
        }
        for (i = n; i < f->len; i++)    /* at the right */
            io_putc(w, ' ');
    } else if (c->v.type == FMV_TEXT) {
        s = c->v.u.t;
        n = (u16)GUS_MIN(c->v.len, f->len);
        for (i = 0; i < n; i++)
            io_putc(w, ca_cp_out(CA_CP_850, (u8)s[i]));
        for (; i < f->len; i++)
            io_putc(w, ' ');
        return;
    } else if (c->v.type != FMV_EMPTY) {
        n = fm_format(&c->v, "", 0, buf, sizeof buf, NULL);
    }
    n = (u16)GUS_MIN(n, f->len);
    io_write(w, s, n);
    for (; f->type != 'N' && n < f->len; n++)
        io_putc(w, ' ');
}

int ca_dbf_save(CaBook *b, u8 sheet, const FmRange *r, IoWr *w)
{
    Dbf *d;
    CaSheet *s = b->sheet[sheet];
    CaCell c;
    const u16 fields = (u16)(r->c1 - r->c0 + 1);
    u32 size = 1, records = (u32)(r->r1 - r->r0);
    u16 k, i, row;
    u8 zero[32], h[12];
    GusDate now;
    u32 t = os_time();

    if (fields > FIELDS)
        return GE_TOOBIG;
    d = mem_pcalloc(sizeof *d);
    if (d == NULL)
        return GE_NOMEM;
    for (k = 0; k < fields; k++) {
        (void)ca_st_value(&s->st, r->r0, (u16)(r->c0 + k), &c);
        field_name(d, k, &c);
        measure(b, d, r, k);
        size += d->f[k].len;
    }
    if (size > REC_MAX) {
        mem_pfree(d);
        return GE_TOOBIG;
    }
    memset(zero, 0, sizeof zero);
    gus_date_from_time(t + (u32)os_tz_offset(t), &now);
    h[0] = 3;
    h[1] = (u8)(now.year - 1900);
    h[2] = (u8)now.month;
    h[3] = (u8)now.day;
    for (i = 0; i < 4; i++)
        h[4 + i] = (u8)(records >> 8 * i);
    io_write(w, h, 8);
    put16(w, (u16)(33 + 32 * fields));
    put16(w, (u16)size);
    io_write(w, zero, 17);
    io_putc(w, LANG_850);
    io_write(w, zero, 2);
    for (k = 0; k < fields; k++) {
        io_write(w, d->f[k].name, (u16)strlen(d->f[k].name));
        io_write(w, zero, (u16)(11 - strlen(d->f[k].name)));
        io_putc(w, d->f[k].type);
        io_write(w, zero, 4);
        io_putc(w, d->f[k].len);
        io_putc(w, d->f[k].dec);
        io_write(w, zero, 14);
    }
    io_putc(w, 0x0D);
    for (row = (u16)(r->r0 + 1); row <= r->r1; row++) {
        io_putc(w, ' ');
        for (k = 0; k < fields; k++) {
            (void)ca_st_value(&s->st, row, (u16)(r->c0 + k), &c);
            put_field(b, &d->f[k], &c, w);
        }
    }
    io_putc(w, 0x1A);
    mem_pfree(d);
    return GE_OK;
}

#else
typedef int ca_dbf_none;
#endif
