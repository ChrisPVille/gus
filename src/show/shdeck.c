/* shdeck.c -- a text as a deck: the document type, what each paragraph is,
 * and the list of slides.
 *
 * THE LIST has the number of the paragraph that starts each slide, not its
 * position, so that typing within paragraphs does not touch it. Operations
 * that may have changed paragraph marks are only noted: from where to where
 * the text is another one. The list is put right when somebody asks, or in
 * idle time. */
#include "sh_int.h"
#include "app_int.h"
#include <string.h>

typedef struct ShEntry {
    u16 para;
    u8 layout, titled;
} ShEntry;

#define ENTRIES 32U             /* the list grows by so many */
#define PATCH 32U               /* most slides that are put in at once */

/* ================= styles ================= */

static const u8 builtin[TXS_USER] = {
    SK_P, SK_SLIDE | SL_BULLETS,        /* p h1 */
    SK_LI, SK_LI | 0x10, SK_LI | 0x20,  /* h2 h3 h4 */
    SK_LI, SK_LI | 0x10, SK_LI | 0x20, SK_OL, SK_OL | 0x10, SK_OL | 0x20,
    SK_QUOTE, SK_CODE, SK_CAPTION, SK_SLIDE | SL_TITLE, SK_TR, SK_TH
};

/* In the order of SL_*. */
static const char layouts[SL_COUNT][13] = {
    "slide", "slide-title", "slide-two", "slide-table", "slide-chart",
    "slide-quote", "slide-code"
};

const char *sh_layout_style(int layout)
{
    return layouts[layout];
}

/* CONTRACT NOTE: a layout this version does not know ("slide-photo") is a
 * slide with bullets, so that a newer deck can be shown. */
static u8 kind_of(const char *name)
{
    u8 i;

    if (strncmp(name, "slide", 5) == 0 && (name[5] == 0 || name[5] == '-')) {
        for (i = 0; i < SL_COUNT; i++)
            if (strcmp(name, layouts[i]) == 0)
                return (u8)(SK_SLIDE | i);
        return SK_SLIDE;
    }
    return (u8)(strcmp(name, "note") == 0 ? SK_NOTE
                : strcmp(name, "object") == 0 ? SK_OBJECT : SK_P);
}

u8 sh_kind(ShDeck *k, u16 pattr)
{
    const u8 id = (u8)(pattr & TXP_STYLE);
    const char *name;

    if (id < TXS_USER)
        return builtin[id];
    for (; k->nkinds <= id; k->nkinds++) {
        name = tx_style_name(k->tx, k->nkinds);
        if (name == NULL)
            return SK_P;
        k->kind[k->nkinds] = kind_of(name);
    }
    return k->kind[id];
}

/* ================= the document type ================= */

/* Styles that every deck knows, so that commands can use them. */
int sh_add_styles(TxDoc *tx)
{
    int i, rc = GE_OK;

    for (i = 0; i < SL_COUNT && rc >= 0; i++)
        rc = tx_style_id(tx, layouts[i], 1);
    if (rc >= 0)
        rc = tx_style_id(tx, "note", 1);
    if (rc >= 0)
        rc = tx_style_id(tx, "object", 1);
    return rc < 0 ? rc : GE_OK;
}

int sh_new_deck(TxDoc **out)
{
    int rc = tx_doc_new(out);

    if (rc != GE_OK)
        return rc;
    rc = sh_add_styles(*out);
    if (rc == GE_OK)
        rc = tx_set_pattr((*out)->text, 0, 1, TXP_STYLE,
                          (u16)tx_style_id(*out, layouts[SL_TITLE], 0));
    if (rc != GE_OK) {
        tx_doc_free(*out);
        *out = NULL;
    }
    return rc;
}

int sh_read_deck(TxDoc **out, IoRd *r)
{
    int rc = tx_gw_load_as(out, r, "show");

    /* A deck may have so many styles of its own that these do not fit. */
    if (rc == GE_OK && sh_add_styles(*out) == GE_NOMEM) {
        tx_doc_free(*out);
        *out = NULL;
        rc = GE_NOMEM;
    }
    return rc;
}

static int type_create(void **model)
{
    TxDoc *tx = NULL;
    int rc = sh_new_deck(&tx);

    *model = tx;
    return rc;
}

static int type_load(void **model, IoRd *r)
{
    TxDoc *tx = NULL;
    int rc = sh_read_deck(&tx, r);

    *model = tx;
    return rc;
}

static int type_save(void *model, IoWr *w, int crlf)
{
    return tx_gw_save_as((const TxDoc *)model, w, crlf, "show");
}

static void type_destroy(void *model)
{
    tx_doc_free((TxDoc *)model);
}

static int type_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                         u16 *outlen)
{
    return tx_op_complete((const TxDoc *)model, op, n, out, cap, outlen);
}

static int type_apply(void *model, const u8 *op, u16 n)
{
    return tx_op_apply((TxDoc *)model, op, n);
}

static void type_set_rev(void *model, u32 rev)
{
    ed_doctype_write.set_rev(model, rev);
}

static u32 type_get_rev(void *model)
{
    return ed_doctype_write.get_rev(model);
}

static const char *style_get(void *model, int i)
{
    return tx_style_name((const TxDoc *)model, TXS_USER + i);
}

static int style_set(void *model, int i, const char *name)
{
    return tx_style_renumber((TxDoc *)model, TXS_USER + i, name);
}

static const DocNames style_names = { style_get, style_set };

/* Saving in steps: the text may change between two of them. */
static void steps_begin(void *model, void *state, int crlf)
{
    (void)model;
    ((TxGwStep *)state)->crlf = (u8)crlf;
}

static int steps_step(void *model, void *state, IoWr *w, u16 bytes)
{
    return tx_gw_step((const TxDoc *)model, (TxGwStep *)state, w, bytes,
                      "show");
}

static const DocSteps type_steps = { steps_begin, steps_step, NULL };

const DocType sh_doctype = {
    "show", "gs", type_create, type_load, type_save, type_destroy,
    type_complete, type_apply, tx_op_invert, type_set_rev, type_get_rev,
    &style_names, tx_op_join, &type_steps, tx_op_transform, tx_op_bare,
    tx_doc_checksum, 0, &tx_co
};

/* ================= the list of slides ================= */

void sh_deck_init(ShDeck *k, const TxDoc *tx)
{
    memset(k, 0, sizeof *k);
    k->tx = tx;
    k->nkinds = TXS_USER;
    k->stale = SH_NEVER;
}

void sh_deck_free(ShDeck *k)
{
    mem_free(k->list);
    k->list = 0;
    k->n = k->cap = 0;
    k->next = k->paras = 0;
    k->done = 0;
}

/* Whether an operation may have changed paragraph marks: looks for bytes that
 * such a change must have. It can be wrong the other way, which only costs
 * looking at the text again. */
static int may_touch_marks(const u8 *op, u16 n)
{
    const u8 *p = op, *end = op + n;

    if (p < end && *p == TXO_RETAIN) {
        do
            p++;
        while (p < end && (*p & 0x80));
        p++;
    }
    for (; p < end; p++)
        if (*p == '\n' || *p == TXO_PATTR || *p == TXO_PATTR_F ||
            *p == TXO_DELETE)
            return 1;
    return 0;
}

void sh_deck_op(ShDeck *k, const u8 *op, u16 n)
{
    u32 from, to, rest;

    if (!tx_op_extent(op, n, &from, &to) ||
        (k->stale == SH_NEVER && !may_touch_marks(op, n)))
        return;
    rest = tx_len(k->tx->text);
    rest = to < rest ? rest - to : 0;
    if (k->stale == SH_NEVER) {
        k->stale = from;
        k->tail = rest;
    } else {
        k->stale = GUS_MIN(k->stale, from);
        k->tail = GUS_MIN(k->tail, rest);
    }
}

/* Index of the first of the n entries with a paragraph number >= para. */
static u16 entry_at(const ShEntry *e, u16 n, u32 para)
{
    u16 lo = 0, mid;

    while (lo < n) {
        mid = (u16)((lo + n) / 2);
        if (e[mid].para < para)
            lo = (u16)(mid + 1);
        else
            n = mid;
    }
    return lo;
}

/* Makes room for n slides. */
static int room_for(ShDeck *k, u16 n)
{
    const u16 cap = (u16)((n + ENTRIES - 1) / ENTRIES * ENTRIES);

    if (n > SH_MAX_SLIDES)
        return 0;
    if (n <= k->cap)
        return 1;
    if (k->list == 0)
        k->list = mem_alloc((u16)(cap * sizeof(ShEntry)));
    else if (mem_resize(k->list, (u16)(cap * sizeof(ShEntry))) != GE_OK)
        return 0;
    if (k->list == 0)
        return 0;
    k->cap = cap;
    return 1;
}

/* Fills in the entry of a paragraph. */
static void set_entry(ShEntry *e, u32 para, u8 kind)
{
    e->para = (u16)para;
    e->titled = (u8)((kind & SK_SLIDE) != 0);
    e->layout = (u8)(e->titled ? SK_LAYOUT(kind) : SL_BULLETS);
}

/* Looks at the paragraphs para .. to-1 and puts their slides in the place of
 * those that were there; those behind them only get other numbers. 0 if there
 * are too many. */
static int patch(ShDeck *k, u32 para, u32 to, i32 delta)
{
    const TxStore *t = k->tx->text;
    ShEntry fresh[PATCH], *e;
    u32 pos = tx_para_pos(t, para), p;
    u16 n = 0, i, j;
    u8 kind;

    if (to - para > 8 * PATCH)
        return 0;
    for (p = para; p < to; p++, pos++) {
        pos = tx_para_end(t, pos);
        kind = sh_kind(k, tx_attr(t, pos));
        if (!(kind & SK_SLIDE) && p > 0)
            continue;
        if (n == PATCH)
            return 0;
        set_entry(&fresh[n++], p, kind);
    }
    e = (ShEntry *)mem_lock(k->list);
    i = entry_at(e, k->n, para);
    j = entry_at(e, k->n, (u32)((i32)to - delta));
    mem_unlock(k->list);
    if (!room_for(k, (u16)(k->n - (j - i) + n)))
        return 0;
    e = (ShEntry *)mem_lock(k->list);
    if (i + n != j)
        memmove(e + i + n, e + j, (u16)((k->n - j) * sizeof *e));
    memcpy(e + i, fresh, (u16)(n * sizeof *e));
    k->n = (u16)(k->n - (j - i) + n);
    for (i = (u16)(i + n); delta != 0 && i < k->n; i++)
        e[i].para = (u16)(e[i].para + delta);
    mem_unlock(k->list);
    return 1;
}

/* Puts the list right after changes, or drops what is old of it. */
static void sync(ShDeck *k)
{
    const TxStore *t = k->tx->text;
    const u32 len = tx_len(t);
    u32 para, to, all;
    i32 delta;

    if (k->stale == SH_NEVER)
        return;
    para = tx_para_index(t, GUS_MIN(k->stale, len - 1));
    k->stale = SH_NEVER;
    if (k->done && k->paras > 0) {
        all = tx_para_count(t);
        to = k->tail > 0 ? tx_para_index(t, len - k->tail) : all;
        delta = (i32)(all - k->paras);
        /* The first paragraph is a slide whatever it is: look at the one that
         * was the first, and at the one that is it now. */
        if (para == 0)
            to = GUS_MAX(to, delta > 0 ? (u32)delta + 1 : 1);
        if (all <= 0xFFFFUL && patch(k, para, to, delta)) {
            k->next = k->paras = all;
            return;
        }
    }
    if (para >= k->next)
        return;
    k->next = para;
    k->done = 0;
    k->paras = 0;
    if (k->n > 0) {
        k->n = entry_at((const ShEntry *)mem_lock(k->list), k->n, para);
        mem_unlock(k->list);
    }
}

/* Appends a slide. 0 if there is no room: the list ends there. */
static int add(ShDeck *k, u32 para, u8 kind)
{
    if (para > 0xFFFFUL || !room_for(k, (u16)(k->n + 1)))
        return 0;
    set_entry((ShEntry *)mem_lock(k->list) + k->n++, para, kind);
    mem_unlock(k->list);
    return 1;
}

int sh_deck_slice(ShDeck *k, u16 paras)
{
    const TxStore *t = k->tx->text;
    const u32 len = tx_len(t);
    u32 pos;
    u8 kind;

    sync(k);
    if (k->done)
        return 0;
    pos = tx_para_pos(t, k->next);
    if (k->next > 0 && pos >= len)
        paras = 0;
    for (; paras > 0; paras--) {
        pos = tx_para_end(t, pos);
        kind = sh_kind(k, tx_attr(t, pos));
        if (((kind & SK_SLIDE) || k->n == 0) && !add(k, k->next, kind)) {
            k->done = 1;
            return 0;
        }
        k->next++;
        if (++pos >= len) {
            k->done = 1;
            k->paras = k->next;
            return 0;
        }
    }
    return !k->done;
}

u16 sh_count(ShDeck *k)
{
    while (sh_deck_slice(k, 1000))
        ;
    return (u16)(k->n ? k->n : 1);
}

void sh_slide(ShDeck *k, u16 no, ShSlide *s)
{
    const TxStore *t = k->tx->text;
    const u16 n = sh_count(k);
    const ShEntry *e;
    u32 next = 0;

    memset(s, 0, sizeof *s);
    s->no = (u16)(no < n ? no : n - 1);
    s->to = tx_len(t);
    if (k->n > 0) {
        e = (const ShEntry *)mem_lock(k->list) + s->no;
        s->para = e->para;
        s->layout = e->layout;
        s->titled = e->titled;
        if (s->no + 1 < k->n)
            next = e[1].para;
        mem_unlock(k->list);
    }
    s->from = s->body = tx_para_pos(t, s->para);
    if (s->titled)
        s->body = tx_para_end(t, s->from) + 1;
    if (next)
        s->to = tx_para_pos(t, next);
}

u16 sh_slide_at(ShDeck *k, u32 pos)
{
    const u32 para = tx_para_index(k->tx->text, pos);
    const ShEntry *e;
    u16 lo = 0, hi = sh_count(k), mid;

    if (k->n == 0)
        return 0;
    e = (const ShEntry *)mem_lock(k->list);
    while (hi - lo > 1) {
        mid = (u16)((lo + hi) / 2);
        if (e[mid].para <= para)
            lo = mid;
        else
            hi = mid;
    }
    mem_unlock(k->list);
    return lo;
}

/* ================= reading ================= */

int sh_para(ShDeck *k, u32 *pos, u32 to, ShPara *p)
{
    if (*pos >= to)
        return 0;
    p->from = *pos;
    p->end = tx_para_end(k->tx->text, *pos);
    p->attr = tx_attr(k->tx->text, p->end);
    p->kind = sh_kind(k, p->attr);
    *pos = p->end + 1;
    return 1;
}

u16 sh_title(ShDeck *k, const ShSlide *s, char *buf, u16 size)
{
    u16 n = 0, i;

    if (s->titled) {
        n = (u16)GUS_MIN(s->body - 1 - s->from, (u32)size - 1);
        n = tx_read(k->tx->text, s->from, (u8 *)buf, n);
        for (i = 0; i < n; i++)
            if (buf[i] == '\t')
                buf[i] = ' ';
    }
    buf[n] = 0;
    return n;
}

u16 sh_title_no(ShDeck *k, u16 no, char *buf, u16 size)
{
    const TxStore *t = k->tx->text;
    ShSlide s;
    const ShEntry *e;

    memset(&s, 0, sizeof s);
    if (no < sh_count(k) && k->n > 0) {
        e = (const ShEntry *)mem_lock(k->list) + no;
        s.para = e->para;
        s.titled = e->titled;
        mem_unlock(k->list);
    }
    if (s.titled) {
        s.from = tx_para_pos(t, s.para);
        s.body = tx_para_end(t, s.from) + 1;
    }
    return sh_title(k, &s, buf, size);
}

int sh_stepwise(ShDeck *k, const ShSlide *s)
{
    const char *v = tx_prop_get(k->tx, "reveal");

    if (s->layout == SL_TITLE || s->layout == SL_QUOTE)
        return 0;
    if (v != NULL && strcmp(v, "all") == 0)
        return 0;
    return !s->titled || !SH_TOGETHER(tx_attr(k->tx->text, s->body - 1));
}

/* ================= objects ================= */

static const ShObjType *types[SH_OBJ_TYPES];

int show_object_type(const ShObjType *t)
{
    u16 i;

    for (i = 0; i < SH_OBJ_TYPES && types[i] != NULL; i++)
        if (strcmp(types[i]->name, t->name) == 0)
            return GE_EXISTS;
    if (i == SH_OBJ_TYPES)
        return GE_TOOBIG;
    types[i] = t;
    return GE_OK;
}

void sh_objects_refresh(void)
{
    u16 i;

    for (i = 0; i < SH_OBJ_TYPES && types[i] != NULL; i++)
        if (types[i]->refresh != NULL)
            types[i]->refresh();
}

static const ShObjType *type_of(const char *name, u16 len)
{
    u16 i;

    for (i = 0; i < SH_OBJ_TYPES && types[i] != NULL; i++)
        if (strlen(types[i]->name) == len &&
            strncmp(types[i]->name, name, len) == 0)
            return types[i];
    return NULL;
}

const ShObjType *sh_object(const TxDoc *tx, const ShPara *p, char *buf,
                           u16 size, ShObject *ob)
{
    /* Which module draws a type: it registers it when it is first used. */
    static const struct { char type[8], module[8]; } owner[] = {
        { "chart", "calc" }
    };
    const ShObjType *t;
    const GusModule *m;
    u16 n = (u16)GUS_MIN(p->end - p->from, (u32)size - 1), i, k;

    n = tx_read(tx->text, p->from, (u8 *)buf, n);
    buf[n] = 0;
    for (k = 0; buf[k] && buf[k] != ' '; k++)
        ;
    ob->args = buf + k + (buf[k] == ' ');
    t = type_of(buf, k);
    for (i = 0; t == NULL && i < GUS_COUNT(owner); i++)
        if (strlen(owner[i].type) == k &&
            strncmp(owner[i].type, buf, k) == 0) {
            m = app_module(owner[i].module);
            if (m != NULL && app_module_use(m) == GE_OK)
                t = type_of(buf, k);
        }
    return t;
}
