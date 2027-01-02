/* calink.c -- cells of other workbooks, and results of queries (CA-25). See
 * ca_more.h. The cells of another workbook lie in a sheet of this one, so the
 * formula core, the file and undo know nothing of links. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "caop.h"
#include "gusos.h"
#include "gustui.h"

#define AREAS 60                /* parts of a sheet that formulas read */
#define SOURCES 4

/* ================= sheets for links ================= */

int ca_link_sheets(CaEdit *e, const char *text, u16 *made)
{
    char name[FM_NAME_MAX + 1], val[GUS_PATH_MAX + 20];
    const char *p = text;
    char *q;
    u16 n;
    int quoted, id, in_text = 0;

    *made = 0;
    for (; *p != 0 && e->rc == GE_OK; p++) {
        if (*p == '"')
            in_text = !in_text;
        if (in_text || *p != '[')
            continue;
        quoted = p > text && p[-1] == '\'';
        for (n = 0; p[n] != 0 && p[n] != '!'; n++)
            ;
        if (p[n] != '!')
            break;
        if (quoted && n > 0 && p[n - 1] == '\'')
            n--;
        if (n > FM_NAME_MAX)
            return GE_TOOBIG;
        memcpy(name, p, n);
        name[n] = 0;
        p += n;
        if (!ca_link_is(name) || ca_sheet_find(e->b, name, n) >= 0)
            continue;
        if (!ca_sheet_name_ok(name))
            return GE_FORMAT;
        id = ca_sheet_free_id(e->b);
        if (id < 0)
            return ca_no_number(e->b);
        ca_set_sheet(e, (u8)id, name, e->b->nsheets);
        q = strchr(name, ']');
        *q = 0;
        val[0] = 0;
        ca_tool_word(val, sizeof val, "path", name + 1);
        ca_set_prop(e, (u8)id, "link", val);
        ca_protect_text(val, "");
        ca_set_prop(e, (u8)id, "protect", val);
        ++*made;
    }
    return e->rc;
}

/* The file of a sheet; relative to the folder of this workbook. */
static int path_of(CaBook *b, u8 sheet, const char *home, char *buf)
{
    char name[GUS_PATH_MAX], dir[GUS_PATH_MAX];
    const char *prop = ca_prop(b, sheet, "link");
    u16 n;

    if (prop == NULL || !ca_word(prop, "path", name, sizeof name) || !name[0])
        return GE_NOTFOUND;
    if (*home == 0 || name[0] == '/' || name[0] == '\\' || name[1] == ':')
        return gus_strlcpy(buf, name, GUS_PATH_MAX) < GUS_PATH_MAX
            ? GE_OK : GE_TOOBIG;
    n = (u16)(os_path_base(home) - home);
    if (n == 0)
        return gus_strlcpy(buf, name, GUS_PATH_MAX) < GUS_PATH_MAX
            ? GE_OK : GE_TOOBIG;
    if (n >= sizeof dir)
        return GE_TOOBIG;
    memcpy(dir, home, n);
    dir[n > 1 && dir[n - 2] != ':' ? n - 1 : n] = 0;
    return os_path_join(buf, GUS_PATH_MAX, dir, name);
}

/* ================= what is needed ================= */

typedef struct Need {
    FmRange r[AREAS];
    u8 n;
} Need;

static int inside(const FmRange *r, const FmRange *in)
{
    return r->r0 >= in->r0 && r->r1 <= in->r1 && r->c0 >= in->c0 &&
        r->c1 <= in->c1;
}

static void need(Need *w, const FmRange *r)
{
    u8 i;

    for (i = 0; i < w->n; i++)
        if (inside(r, &w->r[i]))
            return;
    if (ca_area_add(w->r, &w->n, AREAS, r))
        return;
    /* too many: one around all of them */
    for (i = 1; i < w->n; i++) {
        w->r[0].r0 = GUS_MIN(w->r[0].r0, w->r[i].r0);
        w->r[0].c0 = GUS_MIN(w->r[0].c0, w->r[i].c0);
        w->r[0].r1 = GUS_MAX(w->r[0].r1, w->r[i].r1);
        w->r[0].c1 = GUS_MAX(w->r[0].c1, w->r[i].c1);
    }
    w->n = 1;
    if (!inside(r, &w->r[0]))
        need(w, r);
}

/* The parts of a sheet that names and formulas of the others refer to. */
static void find_needs(CaBook *b, u8 id, Need *w)
{
    FmRange all, r;
    FmCell at;
    CaCell c;
    u16 i, pos;
    u8 flags, s;

    w->n = 0;
    for (i = 0; i < b->nnames; i++)
        if (ca_name(b, i)->set && ca_name(b, i)->r.sheet == id)
            need(w, &ca_name(b, i)->r);
    for (s = 0; s < CA_SHEETS; s++) {
        if (b->sheet[s] == NULL || b->sheet[s]->st.formulas == 0)
            continue;
        ca_range_set(&all, s, 0, 0, FM_ROWS - 1, FM_COLS - 1);
        at.sheet = s;
        at.row = 0;
        at.col = 0;
        while (at.row < FM_ROWS &&
               ca_st_next(&b->sheet[s]->st, &all, &at, CA_FORMULAS, &flags)) {
            (void)ca_st_read(&b->sheet[s]->st, at.row, at.col, &c);
            pos = 0;
            while ((c.flags & CE_FORMULA) &&
                   fm_code_refs(&b->host, &at, c.code, c.clen, &pos, &r))
                if (r.sheet == id)
                    need(w, &r);
            if (at.col < FM_COLS - 1) {
                at.col++;
            } else {
                at.col = 0;
                at.row++;
            }
        }
    }
}

/* ================= reading ================= */

/* Goes through the filled cells of r in st. */
static int next(CaStore *st, const FmRange *r, FmCell *at)
{
    u8 flags;

    return at->row <= r->r1 && ca_st_next(st, r, at, CA_FILLED, &flags);
}

static void step(const FmRange *r, FmCell *at)
{
    if (at->col < r->c1) {
        at->col++;
    } else {
        at->col = r->c0;
        at->row++;
    }
}

/* Makes the needed cells of sheet id those of `from`; NULL: errors. */
static void fill(CaEdit *e, u8 id, CaStore *from, const Need *w)
{
    CaStore *st = &e->b->sheet[id]->st;
    FmRange all, r;
    FmCell at;
    CaCell c;
    u8 i;

    ca_range_set(&all, id, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    at.sheet = id;
    at.row = 0;
    at.col = 0;
    while (from != NULL && e->rc == GE_OK && next(st, &all, &at)) {
        ca_range_set(&r, id, at.row, at.col, at.row, at.col);
        for (i = 0; i < w->n && !inside(&r, &w->r[i]); i++)
            ;
        if (i == w->n || !ca_st_value(from, at.row, at.col, &c) ||
            c.v.type == FMV_EMPTY) {
            memset(&c, 0, sizeof c);
            ca_put(e, &at, &c);
        }
        step(&all, &at);
    }
    for (i = 0; i < w->n; i++) {
        r = w->r[i];
        at.sheet = id;
        at.row = r.r0;
        at.col = r.c0;
        while (e->rc == GE_OK && from != NULL && next(from, &r, &at)) {
            (void)ca_st_value(from, at.row, at.col, &c);
            at.sheet = id;
            c.flags = 0;
            c.clen = 0;
            c.code = NULL;
            c.look = 0;
            ca_put(e, &at, &c);
            step(&r, &at);
        }
        if (from != NULL)
            continue;
        memset(&c, 0, sizeof c);
        c.v.type = FMV_ERR;
        c.v.err = FME_REF;
        if ((u32)(r.r1 - r.r0 + 1U) * (u16)(r.c1 - r.c0 + 1U) > 500)
            r.r1 = r.r0, r.c1 = r.c0;   /* one is enough for a sum */
        for (at.row = r.r0; at.row <= r.r1; at.row++)
            for (at.col = r.c0; ; at.col++) {
                ca_put(e, &at, &c);
                if (at.col == r.c1)
                    break;
            }
    }
    ca_flush(e);
}

static int same_file(CaBook *b, u8 id, const char *path, const char *home,
                     char *buf)
{
    return path_of(b, id, home, buf) == GE_OK && strcmp(path, buf) == 0;
}

int ca_link_refresh(CaEdit *e, const char *home, u16 *read, u16 *missing)
{
    CaBook *b = e->b, *other;
    char *path, *buf, num[12];
    const char *name, *prop;
    u8 seen[CA_SHEETS], id, k;
    const u8 force = e->force;
    void *model;
    OsStat st;
    Need *w;
    int rc, from, was;

    *read = *missing = 0;
    for (id = 0; id < CA_SHEETS; id++)
        if (b->sheet[id] != NULL && ca_prop(b, id, "link") != NULL)
            break;
    if (id == CA_SHEETS || e->rc != GE_OK)
        return e->rc;
    path = mem_palloc(3 * GUS_PATH_MAX);
    w = mem_palloc(sizeof *w);
    if (path == NULL || w == NULL) {
        mem_pfree(path);
        mem_pfree(w);
        return e->rc = GE_NOMEM;
    }
    buf = path + GUS_PATH_MAX;
    memset(seen, 0, sizeof seen);
    e->force = 1;
    ca_compile_all(b);
    for (id = 0; id < CA_SHEETS && e->rc == GE_OK; id++) {
        if (seen[id] || b->sheet[id] == NULL ||
            path_of(b, id, home, path) != GE_OK)
            continue;
        if (tui_progress_update((u16)(id * 1000U / CA_SHEETS)) != GE_OK) {
            e->rc = GE_CANCEL;
            break;
        }
        model = NULL;
        memset(&st, 0, sizeof st);
        rc = os_stat(path, &st);
        if (rc == GE_OK && st.is_dir)
            rc = GE_FORMAT;
        if (rc == GE_OK)
            rc = doc_read(&model, &ca_doctype, path);
        other = model;
        if (rc == GE_OK)
            while (ca_calc_slice(other, 0, 0))
                ;
        ++*(rc == GE_OK ? read : missing);
        /* all sheets of this file at once */
        for (k = id; k < CA_SHEETS && e->rc == GE_OK; k++) {
            if (seen[k] || b->sheet[k] == NULL ||
                !same_file(b, k, path, home, buf))
                continue;
            seen[k] = 1;
            find_needs(b, k, w);
            if (w->n == 0) {            /* nobody asks any more */
                ca_set_sheet(e, k, NULL, -1);
                continue;
            }
            name = strchr(b->sheet[k]->name, ']');
            name = name != NULL ? name + 1 : "";
            from = rc == GE_OK
                ? ca_sheet_find(other, name, (u16)strlen(name)) : -1;
            prop = ca_prop(b, k, "link");
            was = ca_word(prop, "read", num, sizeof num);
            if (from < 0) {
                if (rc == GE_OK)
                    ++*missing;
                if (!was)
                    fill(e, k, NULL, w);
                continue;
            }
            fill(e, k, &other->sheet[from]->st, w);
            (void)ca_word(prop, "path", buf + GUS_PATH_MAX / 2,
                          GUS_PATH_MAX / 2);
            buf[0] = 0;
            ca_tool_word(buf, GUS_PATH_MAX / 2, "path",
                         buf + GUS_PATH_MAX / 2);
            gus_utoa(os_time(), num);
            ca_tool_word(buf, GUS_PATH_MAX / 2, "read", num);
            gus_utoa(st.mtime, num);
            ca_tool_word(buf, GUS_PATH_MAX / 2, "file", num);
            ca_set_prop(e, k, "link", buf);
        }
        if (other != NULL)
            ca_book_free(other);
    }
    e->force = force;
    mem_pfree(path);
    mem_pfree(w);
    return e->rc;
}

int ca_link_old(CaBook *b, const char *home)
{
    char path[GUS_PATH_MAX], num[12];
    const char *prop;
    OsStat st;
    i32 v;
    u8 id;

    for (id = 0; id < CA_SHEETS; id++) {
        if (b->sheet[id] == NULL ||
            (prop = ca_prop(b, id, "link")) == NULL ||
            path_of(b, id, home, path) != GE_OK ||
            os_stat(path, &st) != GE_OK)
            continue;
        if (!ca_word(prop, "file", num, sizeof num) ||
            gus_atoi(num, &v) <= 0 || (u32)v != st.mtime)
            return 1;
    }
    return 0;
}

/* ================= queries ================= */

static const CaQuerySrc *sources[SOURCES];

int ca_query_add(const CaQuerySrc *s)
{
    u16 i;

    for (i = 0; i < SOURCES; i++)
        if (sources[i] == NULL || strcmp(sources[i]->name, s->name) == 0) {
            sources[i] = s;
            return GE_OK;
        }
    return GE_TOOBIG;
}

/* 1 if a cell that is not in *was is there. */
static int taken(CaBook *b, const FmCell *at, const FmRange *was)
{
    CaCell c;

    if (was->sheet == at->sheet && at->row >= was->r0 && at->row <= was->r1 &&
        at->col >= was->c0 && at->col <= was->c1)
        return 0;
    return ca_st_value(&b->sheet[at->sheet]->st, at->row, at->col, &c) &&
        (c.v.type != FMV_EMPTY || (c.flags & CE_CODE));
}

static int ask(CaEdit *e, const FmCell *to, const char *source,
               const char *text, u16 no, const FmRange *was)
{
    const CaQuerySrc *q = NULL;
    char *buf, key[16];
    void *state = NULL;
    FmRange r;
    FmCell at;
    CaCell c;
    u16 cols = 0, row = 0, k;
    int rc = GE_OK;

    for (k = 0; k < SOURCES && sources[k] != NULL; k++)
        if (strcmp(sources[k]->name, source) == 0)
            q = sources[k];
    if (q == NULL)
        return GE_NOTFOUND;
    if (ca_sheet(e->b, to->sheet) == NULL)
        return GE_RANGE;
    buf = mem_palloc(CA_TOOL_MAX);
    if (buf == NULL)
        return GE_NOMEM;
    rc = q->open(&state, text, &cols);
    if (rc == GE_OK && (cols == 0 || to->col + cols > FM_COLS))
        rc = GE_TOOBIG;
    if (rc == GE_OK && was->sheet != 255)
        ca_clear(e, was, CA_CONTENT);
    ca_flush(e);
    while (rc == GE_OK && e->rc == GE_OK) {
        if (row > 0) {
            rc = q->next(state);
            if (rc != 1)
                break;
            rc = GE_OK;
        }
        if (to->row + row >= FM_ROWS) {
            rc = GE_TOOBIG;
            break;
        }
        at.sheet = to->sheet;
        at.row = (u16)(to->row + row);
        for (k = 0; k < cols && rc == GE_OK; k++) {
            at.col = (u8)(to->col + k);
            if (taken(e->b, &at, was))
                rc = GE_EXISTS;
            (void)ca_st_value(&e->b->sheet[at.sheet]->st, at.row, at.col, &c);
            memset(&c.v, 0, sizeof c.v);
            c.flags = 0;
            c.clen = 0;
            c.code = NULL;
            if (row == 0) {
                q->title(state, k, buf, FM_TEXT_MAX + 1);
                c.v.type = FMV_TEXT;
                c.v.u.t = buf;
                c.v.len = (u16)strlen(buf);
            } else {
                q->value(state, k, &c.v, buf);
            }
            if (rc == GE_OK)
                ca_put(e, &at, &c);
        }
        row++;
    }
    if (state != NULL)
        q->close(state);
    if (rc == GE_OK && row > 0) {
        buf[0] = 0;
        ca_tool_word(buf, CA_TOOL_MAX, "source", source);
        ca_tool_word(buf, CA_TOOL_MAX, "text", text);
        ca_range_set(&r, to->sheet, to->row, to->col, to->row, to->col);
        ca_tool_range(e->b, buf, CA_TOOL_MAX, "to", &r);
        ca_range_set(&r, to->sheet, to->row, to->col,
                     (u16)(to->row + row - 1), (u16)(to->col + cols - 1));
        ca_tool_range(e->b, buf, CA_TOOL_MAX, "was", &r);
        ca_tool_key(key, "query", no);
        ca_set_prop(e, to->sheet, key, buf);
    }
    mem_pfree(buf);
    return rc;
}

int ca_query_put(CaEdit *e, const FmCell *to, const char *source,
                 const char *text)
{
    FmRange none;
    const u16 no = e->rc == GE_OK ? ca_tool_new(e->b, to->sheet, "query") : 0;
    int rc;

    if (no == CA_NO_NUMBER)
        e->rc = CA_RC_NO_NUMBER;
    if (e->rc != GE_OK)
        return e->rc;
    memset(&none, 0, sizeof none);
    none.sheet = 255;
    rc = ask(e, to, source, text, no, &none);
    if (e->rc == GE_OK)
        e->rc = rc;
    return e->rc;
}

/* A source that is not there leaves the range as it is. */
int ca_query_refresh(CaEdit *e, u16 *done)
{
    char key[16], source[16], *text;
    const char *prop;
    FmRange r, was;
    FmCell to;
    u16 no;
    u8 s;
    int rc;

    *done = 0;
    text = mem_palloc(CA_TOOL_MAX);
    if (text == NULL)
        return GE_NOMEM;
    for (s = 0; s < CA_SHEETS && e->rc == GE_OK; s++)
        for (no = 0; e->rc == GE_OK && ca_sheet(e->b, s) != NULL &&
                 (no = ca_tool_next(e->b, s, "query", no)) != 0; ) {
            ca_tool_key(key, "query", no);
            prop = ca_prop(e->b, s, key);
            if (ca_tool_get(e->b, s, prop, "to", &r) != GE_OK ||
                !ca_word(prop, "source", source, sizeof source))
                continue;
            if (ca_tool_get(e->b, s, prop, "was", &was) != GE_OK)
                was.sheet = 255;
            (void)ca_word(prop, "text", text, CA_TOOL_MAX);
            to.sheet = r.sheet;
            to.row = r.r0;
            to.col = r.c0;
            rc = ask(e, &to, source, text, no, &was);
            if (rc == GE_OK)
                ++*done;
            else if (rc != GE_NOTFOUND && e->rc == GE_OK)
                e->rc = rc;
        }
    mem_pfree(text);
    return e->rc;
}
