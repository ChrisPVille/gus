/* wrmdata.c -- the data of a mail merge (WR-26): books of Cards and other
 * record files, and CSV files. */
#include "cd_int.h"             /* before wr_int.h: the names of fields */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define NAMES 1200U             /* bytes for the names of the fields */

/* ================= what all kinds share ================= */

static int add_name(WrSource *s, const char *name)
{
    const u16 n = (u16)(strlen(name) + 1);

    if (s->nfields == WR_FIELDS || s->used + n > NAMES)
        return GE_TOOBIG;
    memcpy(s->names + s->used, name, n);
    s->at[s->nfields++] = s->used;
    s->used = (u16)(s->used + n);
    return GE_OK;
}

const char *wr_src_name(const WrSource *s, u16 field)
{
    return field < s->nfields ? s->names + s->at[field] : NULL;
}

int wr_src_field(const WrSource *s, const char *name)
{
    u16 i;

    for (i = 0; i < s->nfields; i++)
        if (gus_stricmp(s->names + s->at[i], name) == 0)
            return (int)i;
    return -1;
}

/* ================= record files ================= */

/* Fields that a book of Cards has besides its own. */
#define X_PERSON 0              /* "Ada Lovelace" */
#define X_ADDRESS 1             /* lines of the postal address */

typedef struct Records {
    RecBook *book;              /* NULL: a model of its own */
    RecSet *set;
    CdMap map;
    u8 cards;
    u8 n, no[REC_FIELDS];       /* fields that are not hidden */
    MemH ids;                   /* u32[]: of the rows. The records can move
                                 * while a job runs */
} Records;

/* A record file of any schema. */
static char any_schema[40];

static int any_load(void **m, IoRd *r)
{
    return rec_type_load(m, r, any_schema);
}

static int any_create(void **m)
{
    return rec_type_create(m, any_schema);
}

static const DocType any_type = {
    "records", "grf", any_create, any_load, REC_TYPE_REST
};

static int open_set(Records *d, const char *path, const char *schema)
{
    void *model;
    int rc;

    d->cards = (u8)(strcmp(schema, "cards") == 0);
    if (d->cards || rec_book_find(path) != NULL) {
        rc = rec_book_peek(&d->book, &cd_type, path);
        if (rc == GE_OK)
            d->set = d->book->set;
        return rc;
    }
    gus_fmt(any_schema, sizeof any_schema, "%%schema %s\n", schema);
    rc = rec_doc_read(&model, &any_type, path);
    if (rc == GE_OK)
        d->set = (RecSet *)model;
    return rc;
}

static int record_names(WrSource *s, Records *d)
{
    const RecField *f;
    int i, n = rec_field_count(d->set), rc = GE_OK;

    for (i = 0; i < n && rc == GE_OK; i++) {
        f = rec_field_info(d->set, i);
        if (rec_hidden(f))
            continue;
        d->no[d->n++] = (u8)i;
        rc = add_name(s, f->name);
    }
    if (d->cards && rc == GE_OK) {
        cd_map(&d->map, d->set);
        rc = add_name(s, tui_str(STR_WR_M_PERSON));
        if (rc == GE_OK)
            rc = add_name(s, tui_str(STR_WR_M_ADDRESS));
    }
    return rc;
}

/* The ids of the rows of a view; groups are nobody to write to. */
static int take_rows(WrSource *s, Records *d, RecView *v)
{
    u32 *id;
    u16 i, n;
    RecNo no;

    rec_view_finish(v);
    n = rec_view_count(v);
    d->ids = mem_alloc((u16)(GUS_MAX(n, 1) * sizeof(u32)));
    if (d->ids == 0)
        return GE_NOMEM;
    id = (u32 *)mem_lock(d->ids);
    for (i = 0; i < n; i++) {
        no = rec_view_at(v, i);
        if (no != REC_NONE &&
            !(d->cards && cd_is_group(d->set, &d->map, no)))
            id[s->all++] = rec_id(d->set, no);
    }
    mem_unlock(d->ids);
    return GE_OK;
}

/* What a window of Cards shows, in its order, is what the user means. */
static int all_rows(WrSource *s, Records *d)
{
    RecView *v;
    CdWin *w;
    int rc;

    for (w = d->book != NULL && d->cards ? cd_wins : NULL; w != NULL;
         w = w->next)
        if (w->book == d->book) {
            s->shown = (u8)(w->find[0] || w->tag[0]);
            return take_rows(s, d, w->view);
        }
    rc = rec_view_new(&v, d->set, NULL);
    if (rc == GE_OK) {
        rc = take_rows(s, d, v);
        rec_view_free(v);
    }
    return rc;
}

static void rec_close(WrSource *s)
{
    Records *d = (Records *)s->data;

    if (d->book != NULL)
        rec_book_release(d->book);
    else if (d->set != NULL)
        rec_type_destroy(d->set);
    mem_free(d->ids);
    mem_pfree(d);
}

static int rec_open_src(WrSource *s, const char *path)
{
    char schema[REC_NAME_MAX];
    Records *d;
    int rc = rec_file_schema(path, schema, sizeof schema);

    if (rc != GE_OK)
        return rc == GE_FORMAT ? GE_UNSUPPORTED : rc;
    d = (Records *)mem_pcalloc(sizeof *d);
    if (d == NULL)
        return GE_NOMEM;
    s->data = d;
    rc = open_set(d, path, schema);
    if (rc == GE_OK)
        rc = record_names(s, d);
    if (rc == GE_OK)
        rc = all_rows(s, d);
    if (rc != GE_OK)
        rec_close(s);
    return rc;
}

static RecNo record_at(const Records *d, u16 row)
{
    const u32 id = ((const u32 *)mem_lock(d->ids))[row];

    mem_unlock(d->ids);
    return rec_find(d->set, id);
}

static void address(const Records *d, RecNo no, char *buf, u16 size)
{
    char line[120];
    int i;

    for (i = 0; cd_address(d->set, &d->map, no, i, line, sizeof line); i++) {
        if (i > 0)
            gus_strlcat(buf, "\n", size);
        gus_strlcat(buf, line, size);
    }
}

static void rec_get_field(WrSource *s, u16 row, u16 field, char *buf,
                          u16 size)
{
    const Records *d = (const Records *)s->data;
    const RecNo no = record_at(d, row);
    char *p = buf;

    buf[0] = 0;
    if (no == REC_NONE)
        return;                 /* deleted in the meantime */
    if (field >= d->n) {
        if (field - d->n == X_PERSON)
            cd_name(d->set, &d->map, no, buf, size);
        else
            address(d, no, buf, size);
        return;
    }
    field = d->no[field];
    rec_get(d->set, no, field, buf, size);
    if (rec_field_info(d->set, field)->type == REC_T_REF) {
        while (gus_isdigit((u8)*p))     /* the id is for programs */
            p++;
        if (p > buf && *p == ' ')
            memmove(buf, p + 1, strlen(p + 1) + 1);
    }
}

/* The people of the group with this name, in the order of the rows. */
static i16 pick_group(WrSource *s, const char *field, const char *text,
                      u16 *row)
{
    const Records *d = (const Records *)s->data;
    char name[80];
    u32 *who;
    const u32 *id;
    u16 n = 0, i, k;
    i16 found = 0;
    RecNo no = REC_NONE;

    if (!d->cards || gus_stricmp(field, tui_str(STR_WR_M_GROUP)) != 0)
        return -1;
    who = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    if (who == NULL)
        return 0;
    while ((no = rec_next(d->set, no)) != REC_NONE) {
        if (!cd_is_group(d->set, &d->map, no))
            continue;
        cd_name(d->set, &d->map, no, name, sizeof name);
        if (gus_stricmp(name, text) == 0) {
            n = cd_people(d->set, &d->map, rec_id(d->set, no), who);
            break;
        }
    }
    id = (const u32 *)mem_lock(d->ids);
    for (i = 0; i < s->all; i++) {
        for (k = 0; k < n && who[k] != id[i]; k++)
            ;
        if (k < n)
            row[found++] = i;
    }
    mem_unlock(d->ids);
    mem_pfree(who);
    return found;
}

static const WrSrcKind records = {
    rec_open_src, rec_get_field, pick_group, rec_close
};

/* ================= CSV files ================= */

#define CSV_BUF 1024U
#define CSV_RECORD 6000U        /* bytes of the record at hand */

typedef struct Csv {
    OsFile f;
    IoRd r;
    MemH where;                 /* u32[]: where each record begins */
    u16 row;                    /* the one in text[], 0xFFFF: none */
    u16 n;                      /* its fields */
    u16 at[WR_FIELDS];
    u8 sep, utf8;
    u8 buf[CSV_BUF];
    char text[CSV_RECORD];
} Csv;

/* Reads a record from where the file is. Returns the number of its fields, 0
 * for an empty line, -1 at the end; what does not fit is left out. */
static int read_record(Csv *c)
{
    u16 k = 0;
    int ch, quoted = 0, any = 0;

    c->n = 0;
    c->at[c->n++] = 0;
    while ((ch = io_getc(&c->r)) >= 0) {
        any = 1;
        if (ch >= 0x80)
            c->utf8 = 1;
        if (quoted) {
            if (ch != '"') {
                if (ch == '\r')
                    continue;
            } else if (io_peek(&c->r) == '"') {
                (void)io_getc(&c->r);
            } else {
                quoted = 0;
                continue;
            }
        } else if (ch == '"' && k == c->at[c->n - 1]) {
            quoted = 1;
            continue;
        } else if (ch == '\n') {
            break;
        } else if (ch == '\r') {
            continue;
        } else if (ch == c->sep) {
            if (k < CSV_RECORD - 1)
                c->text[k++] = 0;
            if (c->n < WR_FIELDS)
                c->at[c->n++] = k;
            continue;
        }
        if (k < CSV_RECORD - 1)
            c->text[k++] = (char)ch;
    }
    c->text[k] = 0;
    if (!any)
        return -1;
    return k == 0 && c->n == 1 ? 0 : (int)c->n;
}

/* UTF-8 as Latin-1, in place. Returns 0 and leaves the rest as it is if it
 * is none. */
static int from_utf8(char *s)
{
    const u8 *p = (const u8 *)s;
    char one[4];
    u32 code;
    u16 n, i;

    while (*p) {
        if (*p < 0x80) {
            *s++ = (char)*p++;
            continue;
        }
        n = (u16)(*p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : 1);
        code = *p & (0x3F >> n);
        for (i = 1; i <= n; i++) {
            if ((p[i] & 0xC0) != 0x80 || *p < 0xC2 || *p > 0xF4) {
                memmove(s, p, strlen((const char *)p) + 1);
                return 0;
            }
            code = code << 6 | (p[i] & 0x3F);
        }
        p += n + 1;
        wr_latin(code, one);
        for (i = 0; one[i] && s < (const char *)p; i++)
            *s++ = one[i];
    }
    *s = 0;
    return 1;
}

/* The character between fields is the one that the first line has most. */
static u8 separator(const char *line)
{
    static const char sign[] = ",;\t|";
    u16 i, n, most = 0;
    u8 best = ',';
    const char *p;

    for (i = 0; sign[i]; i++) {
        for (n = 0, p = line; *p && *p != '\n'; p++)
            n += *p == sign[i];
        if (n > most) {
            most = n;
            best = (u8)sign[i];
        }
    }
    return best;
}

static int seek_to(Csv *c, u32 at)
{
    if (os_seek(c->f, (i32)at, OS_SEEK_SET) != (i32)at)
        return GE_IO;
    io_rd_file(&c->r, c->f, c->buf, CSV_BUF);
    c->r.offset = at;
    return GE_OK;
}

/* The names in the first line. A field without one is "field 3". */
static int csv_names(WrSource *s, Csv *c)
{
    char *p, spare[16];
    u16 i, n;
    int rc = GE_OK;
    i16 got = os_read(c->f, c->text, 1000);

    if (got <= 0)
        return got < 0 ? (int)got : GE_UNSUPPORTED;
    c->text[got] = 0;
    /* A text file has neither NUL nor the marks of the suite's files. */
    if (strlen(c->text) != (u16)got || strncmp(c->text, "%gus ", 5) == 0)
        return GE_UNSUPPORTED;
    c->sep = separator(c->text);
    n = strncmp(c->text, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    rc = seek_to(c, n);
    if (rc != GE_OK)
        return rc;
    if (read_record(c) <= 0)
        return GE_UNSUPPORTED;
    for (i = 0; i < c->n && rc == GE_OK; i++) {
        p = c->text + c->at[i];
        while (*p == ' ')
            p++;
        (void)from_utf8(p);
        for (n = (u16)strlen(p); n > 0 && p[n - 1] == ' '; )
            p[--n] = 0;
        /* The name goes into a field code, which is a word. */
        if (n > 40)
            p[40] = 0;
        gus_fmt(spare, sizeof spare, tui_str(STR_WR_M_FIELD),
                (unsigned)(i + 1));
        rc = add_name(s, *p ? p : spare);
    }
    return rc;
}

/* Finds where the records begin. */
static int csv_index(WrSource *s, Csv *c)
{
    u32 *where;
    u32 at;
    int n;

    c->where = mem_alloc((u16)(WR_ROWS * sizeof(u32)));
    if (c->where == 0)
        return GE_NOMEM;
    where = (u32 *)mem_lock(c->where);
    for (;;) {
        at = io_rd_tell(&c->r);
        n = read_record(c);
        if (n < 0 || s->all == WR_ROWS)
            break;
        if (n > 0)
            where[s->all++] = at;
    }
    mem_unlock(c->where);
    c->row = 0xFFFFU;
    return n >= 0 ? GE_TOOBIG : io_rd_err(&c->r);
}

static void csv_close(WrSource *s)
{
    Csv *c = (Csv *)s->data;

    if (c->f >= 0)
        os_close(c->f);
    mem_free(c->where);
    mem_pfree(c);
}

static int csv_open(WrSource *s, const char *path)
{
    Csv *c = (Csv *)mem_pcalloc(sizeof *c);
    int rc;

    if (c == NULL)
        return GE_NOMEM;
    s->data = c;
    c->f = os_open(path, OS_RD);
    rc = c->f < 0 ? (int)c->f : csv_names(s, c);
    if (rc == GE_OK)
        rc = csv_index(s, c);
    if (rc != GE_OK)
        csv_close(s);
    return rc;
}

static void csv_get(WrSource *s, u16 row, u16 field, char *buf, u16 size)
{
    Csv *c = (Csv *)s->data;
    u32 at;

    buf[0] = 0;
    if (c->row != row) {
        at = ((const u32 *)mem_lock(c->where))[row];
        mem_unlock(c->where);
        c->row = 0xFFFFU;
        if (seek_to(c, at) != GE_OK || read_record(c) <= 0)
            return;
        c->row = row;
    }
    if (field < c->n) {
        gus_strlcpy(buf, c->text + c->at[field], size);
        if (c->utf8)
            (void)from_utf8(buf);
    }
}

static const WrSrcKind csv = { csv_open, csv_get, NULL, csv_close };

/* ================= the source ================= */

/* Asked in this order. Base (Phase 4) goes in front of CSV, which takes any
 * text. */
static const WrSrcKind *const kinds[] = { &records, &csv };

int wr_src_open(WrSource **out, const char *path)
{
    WrSource *s = (WrSource *)mem_pcalloc(sizeof *s);
    int rc = GE_NOMEM;
    u16 i;

    *out = NULL;
    if (s == NULL)
        return rc;
    s->names = (char *)mem_palloc(NAMES);
    if (s->names != NULL)
        rc = os_path_abs(s->path, sizeof s->path, path);
    if (rc == GE_OK)
        rc = GE_UNSUPPORTED;
    for (i = 0; i < GUS_COUNT(kinds) && rc == GE_UNSUPPORTED; i++) {
        s->nfields = s->used = s->all = 0;
        rc = kinds[i]->open(s, s->path);
        s->kind = kinds[i];
    }
    if (rc != GE_OK) {
        mem_pfree(s->names);
        mem_pfree(s);
        return rc == GE_UNSUPPORTED ? GE_FORMAT : rc;
    }
    s->rows = s->all;
    *out = s;
    return GE_OK;
}

void wr_src_close(WrSource *s)
{
    if (s == NULL)
        return;
    s->kind->close(s);
    mem_free(s->pick);
    mem_pfree(s->names);
    mem_pfree(s);
}

void wr_src_get(WrSource *s, u16 row, u16 field, char *buf, u16 size)
{
    if (s->pick != 0) {
        row = ((const u16 *)mem_lock(s->pick))[row];
        mem_unlock(s->pick);
    }
    s->kind->get(s, row, field, buf, size);
}

int wr_src_more(WrSource *s, u16 ms)
{
    const u32 from = os_ticks();
    char *buf;
    u16 *row;

    if (s->text == NULL)
        return 0;
    buf = (char *)mem_palloc(1000);
    row = (u16 *)mem_lock(s->pick);
    while (buf != NULL && s->next < s->all) {
        s->kind->get(s, s->next, s->field, buf, 1000);
        if (gus_strstr(buf, s->text, 1) != NULL)    /* small letters, too */
            row[s->rows++] = s->next;
        s->next++;
        if (ms && os_ticks() - from >= ms)
            break;
    }
    mem_unlock(s->pick);
    if (buf == NULL || s->next == s->all)
        s->text = NULL;
    mem_pfree(buf);
    return s->text != NULL;
}

int wr_src_pick(WrSource *s, const char *field, const char *text)
{
    const int f = wr_src_field(s, field);
    i16 n = -1;

    mem_free(s->pick);
    s->pick = 0;
    s->text = NULL;
    s->rows = s->all;
    if (*text == 0 || s->all == 0)
        return GE_OK;
    s->pick = mem_alloc((u16)(s->all * sizeof(u16)));
    if (s->pick == 0)
        return GE_NOMEM;
    if (s->kind->pick != NULL) {
        n = s->kind->pick(s, field, text, (u16 *)mem_lock(s->pick));
        mem_unlock(s->pick);
    }
    if (n >= 0) {
        s->rows = (u16)n;
    } else if (f >= 0) {
        s->rows = s->next = 0;
        s->field = (u16)f;
        s->text = text;
    } else {
        mem_free(s->pick);
        s->pick = 0;
        return GE_NOTFOUND;
    }
    return GE_OK;
}

int wr_src_where(WrSource *s, const char *field, const char *text)
{
    const int rc = wr_src_pick(s, field, text);

    (void)wr_src_more(s, 0);
    return rc;
}
