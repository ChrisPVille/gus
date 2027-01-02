/* cabook.c -- a workbook, and what the formula core sees of it. */
#include "ca_int.h"
#include "ca_more.h"
#include "caop.h"
#include "ca_rule.h"
#include "gusos.h"

void ca_range_set(FmRange *r, u8 sheet, u16 r0, u16 c0, u16 r1, u16 c1)
{
    r->sheet = sheet;
    r->r0 = GUS_MIN(r0, r1);
    r->r1 = GUS_MAX(r0, r1);
    r->c0 = (u8)GUS_MIN(c0, c1);
    r->c1 = (u8)GUS_MAX(c0, c1);
}

int ca_range_same(const FmRange *a, const FmRange *b)
{
    return a->sheet == b->sheet && a->r0 == b->r0 && a->r1 == b->r1 &&
        a->c0 == b->c0 && a->c1 == b->c1;
}

/* ---- the host of the formulas ---- */

static int h_get(void *ctx, const FmCell *c, FmVal *v)
{
    CaBook *b = ctx;
    CaSheet *s = b->sheet[c->sheet];

    if (!s) {
        v->type = FMV_EMPTY;
        return FM_CLEAN;
    }
    if (b->rules != NULL && b->rules->as != NULL &&
        memcmp(c, &b->rules->as_at, sizeof *c) == 0) {
        *v = *b->rules->as;
        return FM_CLEAN;
    }
    return ca_st_get(&s->st, c->row, c->col, v);
}

static int h_stale(void *ctx, const FmRange *r, FmCell *at)
{
    CaBook *b = ctx;
    CaSheet *s = ca_sheet(b, r->sheet);
    FmRange some = *r;
    u8 flags;

    if (!s)
        return FM_END;
    if (r->r1 - at->row > 31)
        some.r1 = (u16)(at->row + 31);
    if (ca_st_next(&s->st, &some, at, CA_STALE, &flags))
        return FM_STALE;
    if (some.r1 == r->r1)
        return FM_END;
    at->row = (u16)(some.r1 + 1);
    at->col = r->c0;
    return ca_st_next(&s->st, r, at, CA_ANY, &flags) ? FM_CLEAN : FM_END;
}

static int h_next(void *ctx, const FmRange *r, FmCell *at, FmVal *v)
{
    CaBook *b = ctx;
    CaSheet *s = b->sheet[r->sheet];
    const CaRules *t = b->rules;
    const FmCell from = *at;
    int rc = s ? ca_st_fetch(&s->st, r, at, v) : FM_END;

    /* A value that is only tried stands before the one that was found, or in
     * its place. */
    if (t != NULL && t->as != NULL && t->as_at.sheet == r->sheet &&
        t->as_at.row >= r->r0 && t->as_at.row <= r->r1 &&
        t->as_at.col >= r->c0 && t->as_at.col <= r->c1 &&
        (t->as_at.row > from.row ||
         (t->as_at.row == from.row && t->as_at.col >= from.col)) &&
        (rc == FM_END || t->as_at.row < at->row ||
         (t->as_at.row == at->row && t->as_at.col <= at->col))) {
        *at = t->as_at;
        *v = *t->as;
        rc = FM_CLEAN;
    }
    return rc;
}

static int h_sheet_find(void *ctx, const char *name, u16 len)
{
    return ca_sheet_find(ctx, name, len);
}

static void h_sheet_name(void *ctx, u8 sheet, char *buf)
{
    CaBook *b = ctx;

    buf[0] = 0;
    if (b->sheet[sheet])
        strcpy(buf, b->sheet[sheet]->name);
}

static i32 h_name_find(void *ctx, const char *name, u16 len)
{
    return ca_name_find(ctx, name, len);
}

static void h_name_text(void *ctx, u16 id, char *buf)
{
    CaName *n = ca_name(ctx, id);

    strcpy(buf, n ? n->name : "?");
}

static int h_name_get(void *ctx, u16 id, FmVal *v, FmRange *r)
{
    CaBook *b = ctx;
    CaName *n = ca_name(b, id);

    if (n && n->set && b->sheet[n->r.sheet]) {
        *r = n->r;
        return FM_NAME_RANGE;
    }
    v->type = FMV_ERR;
    v->err = FME_NAME;
    v->len = 0;
    return FM_NAME_VALUE;
}

static u16 h_code(void *ctx, const FmCell *c, u8 *buf)
{
    CaBook *b = ctx;
    CaSheet *s = b->sheet[c->sheet];

    return s ? ca_st_formula(&s->st, c->row, c->col, buf) : 0;
}

static void h_store(void *ctx, const FmCell *c, const FmVal *v)
{
    CaBook *b = ctx;
    CaSheet *s = b->sheet[c->sheet];
    FmRange r;
    FmVal e;
    CaCell was;
    int rc, other = 0;

    if (!s)
        return;
    if (b->rekind || b->poor)
        other = ca_kind_again(b, c);
    if (b->keep && !b->keep->lost && ca_st_value(&s->st, c->row, c->col, &was))
        ca_keep_put(b, c, &was.v);
    rc = ca_st_result(&s->st, c->row, c->col, v);
    if (rc == CA_SAME && !other)
        return;                         /* nothing to show */
    if (b->rules != NULL && b->rules->wide)
        ca_rules_values(b);
    if (rc < 0) {
        b->full = 1;
        memset(&e, 0, sizeof e);
        e.type = FMV_ERR;
        e.err = FME_VALUE;
        (void)ca_st_result(&s->st, c->row, c->col, &e);
    }
    if (b->touched) {
        ca_range_set(&r, c->sheet, c->row, c->col, c->row, c->col);
        b->touched(b->touched_ctx, &r, 0);
    }
}

static void h_state(void *ctx, const FmCell *c, int state)
{
    CaBook *b = ctx;

    if (b->sheet[c->sheet])
        ca_st_state(&b->sheet[c->sheet]->st, c->row, c->col, state);
}

static u16 h_mark(void *ctx, const FmRange *r)
{
    CaBook *b = ctx;

    return b->sheet[r->sheet] ? ca_st_mark(&b->sheet[r->sheet]->st, r) : 0;
}

static int h_hidden(void *ctx, u8 sheet, u16 row)
{
    const CaSheet *s = ca_sheet(ctx, sheet);

    return s == NULL ? 0 : ca_filtered(s, row) ? FM_HID_FILTER
        : ca_folded(s, row) ? FM_HID_USER : 0;
}

/* ---- life ---- */

CaRoom *ca_room;

static void room_leave(void)
{
    if (--ca_room->books == 0) {
        mem_pfree(ca_room);
        ca_room = NULL;
    }
}

int ca_book_new(CaBook **out)
{
    CaBook *b;
    FmHost *h;

    *out = NULL;
    if (ca_room == NULL)
        ca_room = mem_pcalloc(sizeof(CaRoom));
    if (ca_room == NULL)
        return GE_NOMEM;
    ca_room->books++;
    *out = b = mem_pcalloc(sizeof(CaBook));
    if (!b) {
        room_leave();
        return GE_NOMEM;
    }
    h = &b->host;
    h->ctx = b;
    h->get = h_get;
    h->next = h_next;
    h->stale = h_stale;
    h->sheet_find = h_sheet_find;
    h->sheet_name = h_sheet_name;
    h->name_find = h_name_find;
    h->name_text = h_name_text;
    h->name_get = h_name_get;
    h->code = h_code;
    h->store = h_store;
    h->state = h_state;
    h->mark = h_mark;
    h->hidden = h_hidden;
    h->lacked = &b->lite;
#ifdef GUS_FULL
    ca_func_add();
#endif
    ca_calc_clock(b);
    b->nlooks = 1;
    return GE_OK;
}

void ca_book_free(CaBook *b)
{
    CaProp *p;
    u16 i;

    if (!b)
        return;
    b->touched = NULL;
    ca_rules_free(b);
    if (b->grants != NULL)
        ca_grant_end(b);
    fm_calc_free(b->calc);
    fm_deps_free(b->deps);
    for (i = 0; i < CA_SHEETS; i++)
        if (b->sheet[i]) {
            ca_st_free(&b->sheet[i]->st);
            mem_free(b->sheet[i]->cols);
            mem_pfree(b->sheet[i]->hide);
            mem_pfree(b->sheet[i]);
        }
    for (i = 1; i < b->nlooks; i++)
        mem_pfree(b->look[i >> 6][i & 63].text);
    for (i = 0; i < GUS_COUNT(b->look); i++)
        mem_pfree(b->look[i]);
    for (i = 0; i < GUS_COUNT(b->name); i++)
        mem_pfree(b->name[i]);
    while ((p = b->props) != NULL) {
        b->props = p->next;
        mem_pfree(p);
    }
    ca_keep_end(b);
    ca_save_end(b);
    if (ca_room->aside_of == b)
        ca_aside_clear();
    mem_pfree(b);
    room_leave();
}

/* ---- sheets ---- */

CaSheet *ca_sheet(const CaBook *b, u8 id)
{
    return id < CA_SHEETS ? b->sheet[id] : NULL;
}

int ca_sheet_find(const CaBook *b, const char *name, u16 len)
{
    int i;

    for (i = 0; i < CA_SHEETS; i++)
        if (b->sheet[i] && gus_strnicmp(b->sheet[i]->name, name, len) == 0 &&
            b->sheet[i]->name[len] == 0)
            return i;
    return -1;
}

int ca_sheet_place(const CaBook *b, u8 id)
{
    int i;

    for (i = 0; i < b->nsheets; i++)
        if (b->order[i] == id)
            return i;
    return -1;
}

int ca_sheet_free_id(const CaBook *b)
{
    int i;

    if (b->grants != NULL) {
        i = (int)ca_grant_take(b, CA_GRANT_SHEET);
        return i >= 0 && i < CA_SHEETS && !b->sheet[i] ? i : -1;
    }
    for (i = 0; i < CA_SHEETS; i++)
        if (!b->sheet[i])
            return i;
    return -1;
}

int ca_sheet_make(CaBook *b, u8 id, const char *name, u8 place)
{
    CaSheet *s;

    if (id >= CA_SHEETS || b->sheet[id])
        return GE_RANGE;
    s = mem_pcalloc(sizeof(CaSheet));
    if (!s)
        return GE_NOMEM;
    gus_strlcpy(s->name, name, sizeof s->name);
    ca_st_init(&s->st);
    b->sheet[id] = s;
    if (place > b->nsheets)
        place = b->nsheets;
    memmove(b->order + place + 1, b->order + place,
            (u16)(b->nsheets - place));
    b->order[place] = id;
    b->nsheets++;
    return GE_OK;
}

void ca_sheet_drop(CaBook *b, u8 id)
{
    CaSheet *s = ca_sheet(b, id);
    int place = ca_sheet_place(b, id);

    if (!s || place < 0)
        return;
    ca_st_free(&s->st);
    mem_free(s->cols);
    mem_pfree(s->hide);
    mem_pfree(s);
    b->sheet[id] = NULL;
    b->nsheets--;
    memmove(b->order + place, b->order + place + 1,
            (u16)(b->nsheets - place));
}

int ca_link_is(const char *name)
{
    const char *p = strchr(name, ']');

    return name[0] == '[' && p != NULL && p > name + 1 && p[1] != 0;
}

int ca_sheet_name_ok(const char *name)
{
    u16 i, n = (u16)strlen(name);

    if (n == 0 || n > FM_NAME_MAX || name[0] == '\'' ||
        name[n - 1] == '\'' || name[0] == ' ' || name[n - 1] == ' ')
        return 0;
    i = 0;
    if (ca_link_is(name))       /* [file.gc]Sheet: of another workbook */
        while (name[i++] != ']')
            if ((u8)name[i] < 32 || strchr("[*?!'\"", name[i]))
                return 0;
    for (; i < n; i++)
        if ((u8)name[i] < 32 || strchr("[]*?/\\", name[i]))
            return 0;
    return 1;
}

/* ---- columns ---- */

void ca_col_get(const CaSheet *s, u16 col, CaCol *c)
{
    const CaCol *t;

    memset(c, 0, sizeof *c);
    if (s->cols) {
        t = mem_lock(s->cols);
        *c = t[col];
        mem_unlock(s->cols);
    }
}

int ca_col_set(CaSheet *s, u16 col, const CaCol *c)
{
    CaCol *t;

    if (!s->cols) {
        if (c->look == 0 && c->width == 0)
            return GE_OK;
        s->cols = mem_calloc((u16)(FM_COLS * sizeof(CaCol)));
        if (!s->cols)
            return GE_NOMEM;
    }
    t = mem_lock(s->cols);
    t[col] = *c;
    mem_unlock(s->cols);
    return GE_OK;
}

u16 ca_col_width(const CaSheet *s, u16 col)
{
    CaCol c;

    if (!s->cols)
        return CA_WIDTH;
    ca_col_get(s, col, &c);
    return c.width ? c.width : CA_WIDTH;
}

u16 ca_look_at(CaSheet *s, u16 col, u16 own)
{
    CaCol c;

    if (own || !s->cols)
        return own;
    ca_col_get(s, col, &c);
    return c.look;
}

/* ---- looks ---- */

static const char *const style_words[] = {
    "left", "right", "center", "bold", "unlocked", "hidden"
};
#define WORDS 6

/* The bit of a word of a style, or 0. */
static u8 style_bit(const char *s, u16 n)
{
    u16 i;

    for (i = 0; i < WORDS; i++)
        if (strlen(style_words[i]) == n && memcmp(style_words[i], s, n) == 0)
            return (u8)(i < 3 ? i + 1 : CL_BOLD << (i - 3));
    return 0;
}

/* Goes through the words of a style; ends at a tab or a NUL. Returns the
 * length of the word at *s, 0 at the end. */
static u16 style_word(const char **s)
{
    u16 n = 0;

    while (**s == ' ')
        (*s)++;
    while ((u8)(*s)[n] > ' ')
        n++;
    return n;
}

static u8 style_bits(const char *s)
{
    u8 bits = 0, bit;
    u16 n;

    while ((n = style_word(&s)) > 0) {
        bit = style_bit(s, n);
        if (bit & CL_ALIGN)
            bits &= (u8)~CL_ALIGN;
        bits |= bit;
        s += n;
    }
    return bits;
}

const CaLook *ca_look_get(const CaBook *b, u16 look)
{
    static const CaLook plain = { NULL, "", 0, 1, 0, 0 };

    if (look == 0 || look >= b->nlooks)
        return &plain;
    return &b->look[look >> 6][look & 63];
}

u16 ca_look_text(const CaBook *b, u16 look, char *buf)
{
    const CaLook *l = ca_look_get(b, look);
    u16 n;

    buf[0] = 0;
    if (!l->text)
        return 0;
    n = gus_strlcpy(buf, l->text, CA_LOOK_MAX);
    if (l->style[0]) {
        buf[n++] = '\t';
        n = (u16)(n + gus_strlcpy(buf + n, l->style, (u16)(CA_LOOK_MAX - n)));
    }
    return n;
}

int ca_look(CaBook *b, const char *text, u16 len)
{
    const char *tab;
    CaLook *l;
    u16 i, fmt, rest;

    while (len > 0 && text[len - 1] == '\t')
        len--;
    if (len == 0)
        return 0;
    if (len >= CA_LOOK_MAX)
        return GE_TOOBIG;
    for (fmt = 0; fmt < len && text[fmt] != '\t'; fmt++)
        ;
    rest = (u16)(fmt < len ? len - fmt - 1 : 0);
    tab = text + (fmt < len ? fmt + 1 : len);
    for (i = 1; i < b->nlooks; i++) {
        l = &b->look[i >> 6][i & 63];
        if (strncmp(l->text, text, fmt) == 0 && l->text[fmt] == 0 &&
            strncmp(l->style, tab, rest) == 0 && l->style[rest] == 0) {
            l->used = 1;
            return i;
        }
    }
    if (i == CA_LOOKS)
        return GE_NOMEM;
    if (!b->look[i >> 6]) {
        b->look[i >> 6] = mem_pcalloc((u16)(64 * sizeof(CaLook)));
        if (!b->look[i >> 6])
            return GE_NOMEM;
    }
    l = &b->look[i >> 6][i & 63];
    l->text = mem_palloc((u16)(len + 2));
    if (!l->text)
        return GE_NOMEM;
    memcpy(l->text, text, fmt);
    l->text[fmt] = 0;
    if (rest)
        memcpy(l->text + fmt + 1, tab, rest);
    l->text[fmt + 1 + rest] = 0;
    l->style = l->text + fmt + 1;
    l->used = 1;
    l->bits = style_bits(l->style);
    l->general = (u8)(l->text[0] == 0 ||
                      gus_stricmp(l->text, "General") == 0);
    b->nlooks++;
    return i;
}

int ca_look_with(CaBook *b, u16 look, const char *fmt, u8 mask, u8 bits)
{
    const CaLook *l = ca_look_get(b, look);
    char buf[CA_LOOK_MAX];
    const char *s = l->style;
    u16 n, k;
    u8 bit, i;
    int any = 0;

    bits = (u8)((l->bits & ~mask) | (bits & mask));
    n = gus_strlcpy(buf, fmt ? fmt : l->text ? l->text : "", CA_LOOK_MAX);
    if (n + strlen(s) + 40 >= CA_LOOK_MAX)
        return GE_TOOBIG;
    buf[n++] = '\t';
    for (i = 0; i < WORDS; i++)
        if (i < 3 ? (bits & CL_ALIGN) == i + 1
                  : (bits & CL_BOLD << (i - 3)) != 0) {
            if (any)
                buf[n++] = ' ';
            any = 1;
            strcpy(buf + n, style_words[i]);
            n = (u16)(n + strlen(style_words[i]));
        }
    while ((k = style_word(&s)) > 0) {      /* words that are not known */
        bit = style_bit(s, k);
        if (bit == 0) {
            if (any)
                buf[n++] = ' ';
            any = 1;
            memcpy(buf + n, s, k);
            n = (u16)(n + k);
        }
        s += k;
    }
    buf[n] = 0;
    n = (u16)(n + gus_strlcpy(buf + n, s, (u16)(CA_LOOK_MAX - n)));
    return ca_look(b, buf, n);
}

/* ---- names ---- */

CaName *ca_name(const CaBook *b, u16 id)
{
    return id < b->nnames ? &b->name[id >> 4][id & 15] : NULL;
}

int ca_name_find(const CaBook *b, const char *name, u16 len)
{
    const CaName *n;
    u16 i;

    if (len > FM_NAME_MAX)
        return -1;
    for (i = 0; i < b->nnames; i++) {
        n = &b->name[i >> 4][i & 15];
        if (gus_toupper((u8)n->name[0]) == gus_toupper((u8)name[0]) &&
            gus_strnicmp(n->name, name, len) == 0 && n->name[len] == 0)
            return i;
    }
    return -1;
}

int ca_name_make(CaBook *b, u16 id)
{
    u16 i;

    if (id >= CA_NAMES)
        return GE_RANGE;
    while ((i = b->nnames) <= id) {
        if (!b->name[i >> 4]) {
            b->name[i >> 4] = mem_pcalloc((u16)(16 * sizeof(CaName)));
            if (!b->name[i >> 4])
                return GE_NOMEM;
        }
        memset(&b->name[i >> 4][i & 15], 0, sizeof(CaName));
        b->nnames++;
    }
    return GE_OK;
}

u16 ca_name_free_id(const CaBook *b)
{
    return b->grants != NULL ? ca_grant_take(b, CA_GRANT_NAME) : b->nnames;
}

int ca_name_ok(const char *name)
{
    u16 i, n = (u16)strlen(name);
    FmCell c;

    if (n == 0 || n > FM_NAME_MAX ||
        !(gus_isalpha((u8)name[0]) || name[0] == '_'))
        return 0;
    for (i = 1; i < n; i++)
        if (!gus_isalnum((u8)name[i]) && name[i] != '_' && name[i] != '.')
            return 0;
    c.sheet = 0;
    return fm_cell_parse(name, n, &c) != (int)n &&
        gus_stricmp(name, "TRUE") != 0 && gus_stricmp(name, "FALSE") != 0;
}

/* ---- properties ---- */

static CaProp **prop_at(CaBook *b, u8 sheet, const char *key)
{
    CaProp **p;

    for (p = &b->props; *p; p = &(*p)->next)
        if ((*p)->sheet == sheet && strcmp((*p)->key, key) == 0)
            break;
    return p;
}

const char *ca_prop(const CaBook *b, u8 sheet, const char *key)
{
    const CaProp *p;

    for (p = b->props; p; p = p->next)
        if (p->sheet == sheet && strcmp(p->key, key) == 0)
            return p->value;
    return NULL;
}

int ca_prop_set(CaBook *b, u8 sheet, const char *key, const char *value)
{
    CaProp **at = prop_at(b, sheet, key), *p = NULL;
    u16 k = (u16)strlen(key), v;
    int rc;

    while (value && k == 0 && *at)      /* raw lines: one more */
        at = &(*at)->next;

    if (sheet != CA_BOOK) {
        rc = ca_hide_set(b, sheet, key, value);
        if (rc != GE_OK)
            return rc;
    }
    if (value) {
        v = (u16)strlen(value);
        p = mem_palloc((u16)(sizeof(CaProp) + k + v + 1));
        if (!p)
            return GE_NOMEM;
        p->next = *at ? (*at)->next : NULL;     /* at the end if it is new */
        p->sheet = sheet;
        strcpy(p->key, key);
        p->value = p->key + k + 1;
        strcpy(p->value, value);
    }
    if (*at) {
        CaProp *old = *at;

        *at = p ? p : old->next;
        mem_pfree(old);
    } else if (p) {
        *at = p;
    }
    if (sheet == CA_BOOK && strcmp(key, "calc") == 0)
        b->manual = (u8)(value && strcmp(value, "manual") == 0);
    if (sheet != CA_BOOK)
        ca_rules_set(b, sheet, key, value);
    return GE_OK;
}

/* ---- text ---- */

/* 1 if one of the characters of set is in s. */
static int has(const char *s, const char *set)
{
    for (; *s; s++)
        if (strchr(set, *s))
            return 1;
    return 0;
}

int ca_misread(CaBook *b, const char *s)
{
    const char *t = s;
    const char *f;
    FmVal v;

    if (s[0] == '{' && s[1] == '=')
        return 1;               /* an array formula */
    while (gus_isalpha((u8)*t) || *t == ' ')
        t++;
    if (*t == 0 && gus_isalpha((u8)*s) && gus_stricmp(s, "true") != 0 &&
        gus_stricmp(s, "false") != 0)
        return 0;               /* words: the usual case */
    return *s == '\'' || fm_entry(&b->host, s, &v, &f) != FM_ENT_TEXT;
}

void ca_edit_text(CaBook *b, const FmCell *at, const CaCell *c, char *buf)
{
    CaSheet *s = ca_sheet(b, at->sheet);
    const char *fmt = "";
    const CaLook *l;
    u8 date;

    buf[0] = 0;
    if (c->flags & CE_SOURCE) {
        memcpy(buf, c->code, c->clen);
        buf[c->clen] = 0;
        return;
    }
    if (c->flags & CE_FORMULA) {
        if (fm_source(&b->host, at, c->code, c->clen, buf))
            buf[0] = 0;
        ca_array_show(b, at, buf);
        return;
    }
    if (c->v.type == FMV_TEXT) {

        /* what would be read as something else needs an apostrophe */
        memcpy(buf, c->v.u.t, c->v.len);
        buf[c->v.len] = 0;
        if (c->v.len == 0 || ca_misread(b, buf)) {
            memmove(buf + 1, buf, (u16)(c->v.len + 1));
            buf[0] = '\'';
        }
        return;
    }
    if (c->v.type == FMV_INT || c->v.type == FMV_NUM) {
        /* a date or a time is edited as it is written, not as a serial */
        l = ca_look_get(b, ca_look_at(s, at->col, c->look));
        if (!l->general) {
            date = (u8)(has(l->text, "yYdDhH") && !has(l->text, "#0"));
            if (date) {
                FmVal v;
                const char *f;
                u16 n;

                fmt = !has(l->text, "yYdD") ? "hh:mm:ss"
                    : has(l->text, "hH") ? "yyyy-mm-dd hh:mm:ss"
                    : "yyyy-mm-dd";
                n = fm_format(&c->v, fmt, 0, buf, 64, NULL);
                if (n && fm_entry(&b->host, buf, &v, &f) == FM_ENT_VALUE) {
                    FmNum x, y;

                    fm_val_num(&v, &x);
                    fm_val_num(&c->v, &y);
                    if (fm_cmp(&x, &y) == 0)
                        return;
                }
            }
        }
        if (c->v.type == FMV_INT)
            gus_itoa(c->v.u.i, buf);
        else
            fm_num_text(&c->v.u.n, buf);
        return;
    }
    if (c->v.type != FMV_EMPTY)
        fm_format(&c->v, "", 0, buf, 64, NULL);
}

const char *ca_format_at(CaBook *b, CaSheet *s, u16 col, const CaCell *c)
{
    const CaLook *l = ca_look_get(b, ca_look_at(s, col, c->look));

    if (!l->general)
        return l->text;
    if (!(c->flags & CE_FORMULA) || c->kind == FMK_PLAIN ||
        (c->v.type != FMV_INT && c->v.type != FMV_NUM) ||
        (l->text != NULL && l->text[0] != 0))
        return "";
    return ca_kind_format(b, s, col, c);
}

u16 ca_show(CaBook *b, CaSheet *s, u16 col, const CaCell *c, u16 width,
            char *buf, u16 size, u8 *align)
{
    const CaLook *l = ca_look_get(b, ca_look_at(s, col, c->look));
    const char *fmt = ca_format_at(b, s, col, c);
    u16 n;
    u8 a = FM_ALIGN_LEFT;

    if (c->v.type == FMV_EMPTY) {
        buf[0] = 0;
        n = 0;
        if ((c->flags & CE_SOURCE) && size > 1) {   /* its text for now */
            n = GUS_MIN(c->clen, (u16)(size - 1));
            memcpy(buf, c->code ? (const char *)c->code : "", c->code ? n : 0);
            if (!c->code)
                n = 0;
            buf[n] = 0;
        }
    } else if (c->v.type == FMV_TEXT && l->general) {
        n = GUS_MIN(c->v.len, (u16)(size - 1));
        memcpy(buf, c->v.u.t, n);
        buf[n] = 0;
#ifdef GUS_FULL
        if ((c->flags & CE_FORMULA) && n > 0 && (u8)buf[0] <= CA_SPARK_NONE)
            ca_spark_plain(buf, n);
#endif
    } else if (c->v.type == FMV_INT && fmt[0] == 0) {   /* most cells */
        n = (u16)(c->v.u.i >= 0 ? fm_utext((u32)c->v.u.i, buf)
                  : gus_itoa(c->v.u.i, buf));
        a = FM_ALIGN_RIGHT;
        if (width && n > width)
            n = fm_format(&c->v, "", width, buf, size, &a);
    } else {
        n = fm_format(&c->v, fmt, width, buf, size, &a);
        if (l->general && fmt[0] != 0 && buf[0] == '#' && buf[n - 1] == '#')
            n = fm_format(&c->v, "", width, buf, size, &a);     /* no room */
    }
    if (align != NULL)
        *align = (u8)(l->bits & CL_ALIGN ? l->bits & CL_ALIGN : a);
    return n;
}

static u16 put_corner(char *buf, u16 row, u16 col, int dollar)
{
    u16 n = 0;

    if (dollar)
        buf[n++] = '$';
    n = (u16)(n + fm_col_name(col, buf + n));
    if (dollar)
        buf[n++] = '$';
    return (u16)(n + gus_utoa((u32)row + 1, buf + n));
}

u16 ca_range_text(const CaBook *b, const FmRange *r, int sheet, int dollar,
                  char *buf, u16 size)
{
    char tmp[2 * FM_NAME_MAX + 32];
    const char *s;
    const CaSheet *sh = ca_sheet(b, r->sheet);
    u16 n = 0;
    int quote;

    if (sheet && sh) {
        quote = gus_isdigit((u8)sh->name[0]);
        for (s = sh->name; *s; s++)
            if (!gus_isalnum((u8)*s) && *s != '_' && *s != '.')
                quote = 1;
        if (!quote) {               /* A1 and the like */
            FmCell c;

            quote = fm_cell_parse(sh->name, (u16)strlen(sh->name), &c) > 0;
        }
        if (quote)
            tmp[n++] = '\'';
        for (s = sh->name; *s; s++) {
            if (*s == '\'')
                tmp[n++] = '\'';
            tmp[n++] = *s;
        }
        if (quote)
            tmp[n++] = '\'';
        tmp[n++] = '!';
    }
    n = (u16)(n + put_corner(tmp + n, r->r0, r->c0, dollar));
    if (r->r0 != r->r1 || r->c0 != r->c1) {
        tmp[n++] = ':';
        n = (u16)(n + put_corner(tmp + n, r->r1, r->c1, dollar));
    }
    return gus_strlcpy(buf, tmp, size);
}

int ca_range_parse(const CaBook *b, const char *s, u8 sheet, FmRange *r)
{
    char name[FM_NAME_MAX + 1];
    const char *p;
    FmCell a, c;
    u16 n = 0;
    int k, id;

    while (*s == ' ')
        s++;
    id = ca_name_find(b, s, (u16)strlen(s));
    if (id >= 0 && ca_name(b, (u16)id)->set) {
        *r = ca_name(b, (u16)id)->r;
        return GE_OK;
    }
    p = strrchr(s, '!');
    if (p) {
        if (*s == '\'') {
            for (s++; s < p && n < FM_NAME_MAX; s++) {
                if (*s == '\'' && *++s != '\'')
                    break;
                name[n++] = *s;
            }
        } else {
            for (; s < p && n < FM_NAME_MAX; s++)
                name[n++] = *s;
        }
        k = s == p ? ca_sheet_find(b, name, n) : -1;
        if (k < 0)
            return GE_FORMAT;
        sheet = (u8)k;
        s = p + 1;
    }
    k = fm_cell_parse(s, (u16)strlen(s), &a);
    if (k == 0)
        return GE_FORMAT;
    s += k;
    c = a;
    if (*s == ':' || (*s == '.' && s[1] == '.')) {
        s += *s == ':' ? 1 : 2;
        k = fm_cell_parse(s, (u16)strlen(s), &c);
        if (k == 0)
            return GE_FORMAT;
        s += k;
    }
    while (*s == ' ')
        s++;
    if (*s)
        return GE_FORMAT;
    ca_range_set(r, sheet, a.row, a.col, c.row, c.col);
    return GE_OK;
}
