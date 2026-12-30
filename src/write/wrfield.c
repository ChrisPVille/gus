/* wrfield.c -- fields (WR-18) and what is made of the text itself: contents,
 * bookmarks and references, the index (WR-33). Codes are the text of a field:
 *
 *     author               who wrote it
 *     bm NAME              a place, prints nothing
 *     ref NAME             the text of the paragraph with that place
 *     pageref NAME         the number of its page
 *     noteref NAME         the number of the footnote just before it
 *     xe TERM, xe TERM:SUB an entry for the index, prints nothing */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define TERM 64
#define ENTRIES 2500
#define ENTRY_LINE 300          /* a line of the index */
#define LISTED 1000             /* places to choose from */

int wr_field_kind(const char *code, const char **arg)
{
    u16 n;
    int kind = WF_NONE;

    for (n = 0; code[n] && code[n] != ' '; n++)
        ;
    if (n == 2 && memcmp(code, "bm", 2) == 0)
        kind = WF_MARK;
    else if (n == 2 && memcmp(code, "xe", 2) == 0)
        kind = WF_ENTRY;
    else if (n == 3 && memcmp(code, "ref", 3) == 0)
        kind = WF_REF;
    else if (n == 6 && memcmp(code, "author", 6) == 0)
        kind = WF_AUTHOR;
    else if (n == 7 && memcmp(code, "pageref", 7) == 0)
        kind = WF_PAGEREF;
    else if (n == 7 && memcmp(code, "noteref", 7) == 0)
        kind = WF_NOTEREF;
    while (code[n] == ' ')
        n++;
    *arg = code + n;
    return kind > WF_AUTHOR && code[n] == 0 ? WF_NONE : kind;
}

u32 wr_field_code(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    const u32 from = tx_part_start(tx->text, pos, TXA_FIELD);
    const u32 n = tx_part_end(tx->text, pos, TXA_FIELD) - from;

    buf[tx_read(tx->text, from, (u8 *)buf,
                (u16)GUS_MIN(n, (u32)size - 1))] = 0;
    return from;
}

void wr_author(const TxDoc *tx, char *buf, u16 size)
{
    const char *s = tx_prop_get(tx, "author");

    if (s != NULL && *s)
        gus_strlcpy(buf, s, size);
    else
        wr_me(buf, size);
}

u16 wr_plain_text(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    const u32 end = tx_para_end(tx->text, pos);
    u16 n, attr, used = 0, i;

    for (pos = tx_para_start(tx->text, pos); pos < end && used < size - 1;
         pos += n) {
        n = tx_run(tx->text, pos, (u8 *)buf + used,
                   (u16)GUS_MIN(end - pos, (u32)(size - 1 - used)), &attr);
        if (n == 0)
            break;
        if (attr & (TXA_NOTE | TXA_FIELD | TXA_SUG_DEL))
            continue;
        for (i = 0; i < n; i++)
            if (buf[used + i] == '\t')
                buf[used + i] = ' ';
        used = (u16)(used + n);
    }
    while (used > 0 && buf[used - 1] == ' ')
        used--;
    buf[used] = 0;
    return used;
}

/* ================= contents and index ================= */

typedef struct Entry {          /* of the index */
    u32 pos;                    /* the field */
    u16 page;
} Entry;

typedef struct Gen {
    TxDoc *tx;
    WrDoc *d;                   /* that has the table of pages */
    WrDoc *doc;                 /* the open document, NULL: a copy */
    int join;
    u32 at;                     /* the paragraph that comes next */
    int changed;
    MemH tab;                   /* Entry[] */
    u16 n;
    char a[FIELD_MAX], b[FIELD_MAX];
    char line[ENTRY_LINE];
    char old[ENTRY_LINE];
    u8 op[ENTRY_LINE + 40];
} Gen;

static int apply(Gen *g, u16 n)
{
    g->changed = 1;
    if (g->doc != NULL)
        return wr_apply(g->doc, g->op, n, &g->join);
    g->d->changes++;
    return n ? tx_op_apply(g->tx, g->op, n) : GE_TOOBIG;
}

/* 1 if the paragraph at g->at is one of the lines that are made: contents
 * (index = 0) or index. */
static int is_made(const Gen *g, int index)
{
    const char *s;

    if (g->at >= tx_len(g->tx->text))
        return 0;
    if (!index)
        return wr_toc_level(g->tx, tx_para_attr(g->tx->text, g->at)) > 0;
    s = tx_style_name(g->tx, tx_para_attr(g->tx->text, g->at) & TXP_STYLE);
    return s != NULL && (strcmp(s, "ix1") == 0 || strcmp(s, "ix2") == 0);
}

/* Takes out the paragraph at g->at, which is not the last one. */
static int drop_line(Gen *g)
{
    const u32 end = tx_para_end(g->tx->text, g->at) + 1;
    u32 n = GUS_MIN(end - g->at, TX_OP_SPAN);

    return end >= tx_len(g->tx->text) ? GE_EOF
        : apply(g, tx_op_delete(g->op, sizeof g->op, g->at, n));
}

/* The next line is g->line in this style: nothing happens if it is there. */
static int put_line(Gen *g, const char *style, int index)
{
    const int id = tx_style_id(g->tx, style, 1);
    const u16 n = (u16)strlen(g->line);
    u32 end;
    u16 len;
    int rc = GE_OK;

    if (id < 0)
        return id;
    if (is_made(g, index)) {
        end = tx_para_end(g->tx->text, g->at);
        if (end - g->at == n &&
            (tx_attr(g->tx->text, end) & TXP_STYLE) == (u16)id &&
            tx_read(g->tx->text, g->at, (u8 *)g->old, n) == n &&
            memcmp(g->old, g->line, n) == 0) {
            g->at = end + 1;
            return GE_OK;
        }
        rc = drop_line(g);
        if (rc == GE_EOF)
            rc = GE_OK;
    }
    if (rc != GE_OK)
        return rc;
    len = tx_op_insert(g->op, sizeof g->op, g->at,
                       n ? (const u8 *)g->line : (const u8 *)"\n",
                       (u16)(n ? n : 1), (u16)(n ? 0 : id));
    if (n > 0 && len > 0)
        len = tx_op_add_insert(g->op, len, sizeof g->op, (const u8 *)"\n", 1,
                               (u16)id);
    rc = apply(g, len);
    g->at += (u32)n + 1;
    return rc;
}

static int drop_rest(Gen *g, int index)
{
    int rc = GE_OK;

    while (rc == GE_OK && is_made(g, index))
        rc = drop_line(g);
    return rc == GE_EOF ? GE_OK : rc;
}

/* There is text behind an object that ends the document. */
static int need_after(Gen *g)
{
    const u32 last = tx_len(g->tx->text) - 1;
    int rc;

    if (g->at <= last)
        return GE_OK;
    rc = apply(g, tx_op_insert(g->op, sizeof g->op, last, (const u8 *)"\n", 1,
                               tx_attr(g->tx->text, last)));
    return rc != GE_OK ? rc
        : apply(g, tx_op_pattr(g->op, sizeof g->op, last + 1, 1, TXP_MASK,
                               TXS_P));
}

static u16 page_of(const Gen *g, u32 pos)
{
    const TxStore *t = g->tx->text;

    return wr_page_at(g->d, tx_para_index(t, pos), pos - tx_para_start(t, pos));
}

static int make_toc(Gen *g, u32 obj)
{
    WrTargets tg;
    WrTarget a;
    char v[8];
    i32 levels = 3;
    u32 len;
    u16 i, n;
    const u32 from = tx_para_end(g->tx->text, obj) + 1;
    int rc = wr_targets_find(&tg, g->tx);

    (void)wr_object_part(g->tx, obj, 0, g->line, sizeof g->line);
    if (!tx_word_get(g->line, "levels", v, sizeof v) || !gus_atoi(v, &levels) ||
        levels < 1 || levels > 4)
        levels = 3;
    g->at = from;
    if (rc == GE_OK)
        rc = need_after(g);
    for (i = 0; rc == GE_OK && wr_target_get(&tg, i, &a); i++) {
        if (a.level == 0 || (i32)a.level > levels)
            continue;
        n = wr_plain_text(g->tx, a.pos, g->line, 200);
        gus_fmt(g->line + n, (u16)(sizeof g->line - n), "\t%u",
                (unsigned)page_of(g, a.pos));
        gus_fmt(v, sizeof v, "toc%d", (int)a.level);
        len = tx_len(g->tx->text);
        rc = put_line(g, v, 0);
        /* What is behind the contents has moved. */
        for (n = i; n < tg.n && len != tx_len(g->tx->text); n++) {
            WrTarget *t = (WrTarget *)mem_lock(tg.tab) + n;

            if (t->pos >= from)
                t->pos = t->pos + tx_len(g->tx->text) - len;
            mem_unlock(tg.tab);
        }
    }
    if (rc == GE_OK)
        rc = drop_rest(g, 0);
    wr_targets_free(&tg);
    return rc;
}

/* ================= the index ================= */

/* Reads the term of an entry; returns what is behind its colon, or NULL. */
static char *read_term(const TxDoc *tx, u32 pos, char *buf)
{
    const char *arg;
    char *s;

    (void)wr_field_code(tx, pos, buf, FIELD_MAX);
    if (wr_field_kind(buf, &arg) != WF_ENTRY)
        arg = "";
    memmove(buf, arg, strlen(arg) + 1);
    s = strchr(buf, ':');
    if (s == NULL)
        return NULL;
    *s++ = 0;
    while (*s == ' ')
        s++;
    return *s ? s : NULL;
}

static int compare(Gen *g, const Entry *x, const Entry *y)
{
    const char *p = read_term(g->tx, x->pos, g->a);
    const char *q = read_term(g->tx, y->pos, g->b);
    int c = gus_stricmp(g->a, g->b);

    if (c == 0)
        c = strcmp(g->a, g->b);
    if (c == 0)
        c = p == NULL || q == NULL ? (p != NULL) - (q != NULL)
                                   : gus_stricmp(p, q);
    if (c == 0 && p != NULL && q != NULL)
        c = strcmp(p, q);
    if (c == 0)
        c = x->pos < y->pos ? -1 : x->pos > y->pos;
    return c;
}

/* All entries in g->tab, sorted. */
static int collect(Gen *g)
{
    const TxStore *t = g->tx->text;
    const u32 len = tx_len(t);
    Entry *e, x, y;
    const char *arg;
    u32 pos;
    u16 n, attr, cap = 64, gap, i, k;

    g->tab = mem_alloc((u16)(cap * sizeof(Entry)));
    g->n = 0;
    if (g->tab == 0)
        return GE_NOMEM;
    for (pos = 0; pos < len; pos += n) {
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        if (n == 0)
            break;
        if (!(attr & TXA_FIELD) || (attr & TXA_SUG_DEL) ||
            tx_part_start(t, pos, TXA_FIELD) != pos)
            continue;
        (void)wr_field_code(g->tx, pos, g->a, sizeof g->a);
        if (wr_field_kind(g->a, &arg) != WF_ENTRY)
            continue;
        if (g->n == cap) {
            if (cap >= ENTRIES)
                return GE_TOOBIG;
            cap = (u16)GUS_MIN(cap * 2, ENTRIES);
            if (mem_resize(g->tab, (u16)(cap * sizeof(Entry))) != GE_OK)
                return GE_NOMEM;
        }
        x.page = page_of(g, pos);
        x.pos = pos;
        ((Entry *)mem_lock(g->tab))[g->n++] = x;
        mem_unlock(g->tab);
    }
    /* Shell sort. The table stays unlocked while texts are read. */
    for (gap = (u16)(g->n / 2); gap > 0; gap /= 2)
        for (i = gap; i < g->n; i++) {
            x = ((Entry *)mem_lock(g->tab))[i];
            mem_unlock(g->tab);
            for (k = i; k >= gap; k = (u16)(k - gap)) {
                y = ((Entry *)mem_lock(g->tab))[k - gap];
                mem_unlock(g->tab);
                if (compare(g, &y, &x) <= 0)
                    break;
                ((Entry *)mem_lock(g->tab))[k] = y;
                mem_unlock(g->tab);
            }
            e = (Entry *)mem_lock(g->tab);
            e[k] = x;
            mem_unlock(g->tab);
        }
    return GE_OK;
}

/* ", 12" or ", 12-15" behind the line. */
static void add_pages(Gen *g, u16 a, u16 b)
{
    const u16 n = (u16)strlen(g->line);

    if (a != b)
        gus_fmt(g->line + n, (u16)(sizeof g->line - n), ", %u-%u",
                (unsigned)a, (unsigned)b);
    else if (a != 0)
        gus_fmt(g->line + n, (u16)(sizeof g->line - n), ", %u", (unsigned)a);
}

static int make_index(Gen *g, u32 obj)
{
    char term[FIELD_MAX], was[FIELD_MAX];
    Entry x, y;
    u32 end, len;
    const char *sub;
    char *s;
    u16 i, k, a, b, moved;
    int rc = collect(g), id;

    g->at = tx_para_end(g->tx->text, obj) + 1;
    if (rc == GE_OK)
        rc = need_after(g);
    was[0] = 0;
    for (i = 0; rc == GE_OK && i < g->n; i = k) {
        x = ((Entry *)mem_lock(g->tab))[i];
        mem_unlock(g->tab);
        s = read_term(g->tx, x.pos, term);
        sub = s;
        len = tx_len(g->tx->text);
        end = g->at;
        if (sub != NULL && strcmp(was, term) != 0) {
            /* Only parts of it have entries. */
            gus_strlcpy(g->line, term, sizeof g->line);
            rc = put_line(g, "ix1", 1);
        }
        strcpy(was, term);
        gus_strlcpy(g->line, sub != NULL ? sub : term, sizeof g->line);
        a = b = x.page;
        for (k = (u16)(i + 1); k < g->n; k++) {
            y = ((Entry *)mem_lock(g->tab))[k];
            mem_unlock(g->tab);
            s = read_term(g->tx, y.pos + 0, g->b);
            if (strcmp(term, g->b) != 0 || (s == NULL) != (sub == NULL) ||
                (s != NULL && strcmp(s, sub) != 0))
                break;
            if (y.page == b)
                continue;
            if (y.page != b + 1) {
                add_pages(g, a, b);
                a = y.page;
            }
            b = y.page;
        }
        add_pages(g, a, b);
        /* The entries that follow the index in the text move with it: their
         * places are corrected once a line is in. */
        if (rc == GE_OK)
            rc = put_line(g, sub != NULL ? "ix2" : "ix1", 1);
        for (moved = 0; moved < g->n && len != tx_len(g->tx->text); moved++) {
            Entry *e = (Entry *)mem_lock(g->tab) + moved;

            if (e->pos >= end)
                e->pos = e->pos + tx_len(g->tx->text) - len;
            mem_unlock(g->tab);
        }
    }
    if (rc == GE_OK)
        rc = drop_rest(g, 1);
    /* The end of its columns. */
    if (rc == GE_OK &&
        wr_object(g->tx, tx_para_attr(g->tx->text, g->at)) != WO_INDEX) {
        id = tx_style_id(g->tx, "index", 1);
        k = tx_op_insert(g->op, sizeof g->op, g->at, (const u8 *)"end", 3, 0);
        if (k > 0)
            k = tx_op_add_insert(g->op, k, sizeof g->op, (const u8 *)"\n", 1,
                                 (u16)id);
        rc = id < 0 ? id : apply(g, k);
    }
    mem_free(g->tab);
    g->tab = 0;
    return rc;
}

/* Goes over all of them once. */
static int make_all(Gen *g)
{
    u32 pos;
    int rc = GE_OK;

    for (pos = 0; rc == GE_OK && wr_para_next(g->tx, "toc", &pos);
         pos = g->at)
        rc = make_toc(g, pos);
    for (pos = 0; rc == GE_OK && wr_para_next(g->tx, "index", &pos); ) {
        (void)wr_object_part(g->tx, pos, 0, g->a, sizeof g->a);
        if (strncmp(g->a, "end", 3) == 0) {
            pos = tx_para_end(g->tx->text, pos) + 1;
        } else {
            rc = make_index(g, pos);
            pos = g->at;
        }
    }
    return rc;
}

static int has_made(const TxDoc *tx)
{
    u32 a = 0, b = 0;

    return wr_para_next(tx, "toc", &a) || wr_para_next(tx, "index", &b);
}

/* The new lines may move text to other pages: until nothing changes, but not
 * for ever. */
static int run(Gen *g)
{
    int i, rc = GE_OK;

    for (i = 0; i < 4 && rc == GE_OK; i++) {
        rc = wr_pages_wait(g->d);
        g->changed = 0;
        if (rc == GE_OK)
            rc = make_all(g);
        if (!g->changed)
            break;
    }
    return rc;
}

int wr_generate(TxDoc *tx, const GssSheet *sheet)
{
    return wr_generate_at(tx, sheet, "");
}

int wr_generate_at(TxDoc *tx, const GssSheet *sheet, const char *path)
{
    Gen *g;
    int rc = GE_NOMEM;

    if (!has_made(tx))
        return GE_OK;
    g = (Gen *)mem_pcalloc(sizeof *g);
    if (g != NULL)
        g->d = (WrDoc *)mem_pcalloc(sizeof *g->d);
    if (g != NULL && g->d != NULL) {
        g->tx = g->d->tx = tx;
        memcpy(&g->d->sheet, &sheet, sizeof sheet);  /* only read */
        g->d->kind = &wr_kind;
        gus_strlcpy(g->d->source, path, sizeof g->d->source);
        g->d->changes = 1;
        rc = run(g);
        wr_pages_free(g->d);
    }
    if (g != NULL)
        mem_pfree(g->d);
    mem_pfree(g);
    return rc;
}

int wr_update_fields(WrWin *w)
{
    Gen *g;
    int rc = GE_NOMEM;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (!has_made(w->d->tx)) {
        tui_status_msg(tui_str(STR_WR_NOTHING_MADE));
        return GE_OK;
    }
    if (ed_suggesting(w->v)) {
        tui_status_msg(tui_str(STR_ED_NO_SUGGEST));
        return GE_UNSUPPORTED;
    }
    g = (Gen *)mem_pcalloc(sizeof *g);
    if (g != NULL) {
        g->tx = w->d->tx;
        g->d = g->doc = w->d;
        rc = run(g);
        doc_undo_break(w->d->doc);
    }
    mem_pfree(g);
    if (rc == GE_OK)
        tui_status_msg(tui_str(STR_WR_MADE));
    else if (rc != GE_CANCEL)
        wr_error(STR_WR_CANNOT_MAKE, "", rc);
    return rc;
}

/* ================= in files of other formats ================= */

/* What a text has that only paper or this program can show: 1 formulas or
 * fields, 2 numbers of pages, too. */
static int derived(const TxDoc *tx)
{
    const TxStore *t = tx->text;
    char code[FIELD_MAX];
    const char *arg;
    u32 pos;
    u16 n, attr;
    int found = 0, kind;

    for (pos = 0; pos < tx_len(t); pos = tx_para_end(t, pos) + 1)
        if (tx_is_row(tx_para_attr(t, pos)))
            found = 1;
    for (pos = 0; pos < tx_len(t); pos += n) {
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        if (n == 0)
            break;
        if (!(attr & TXA_FIELD) || tx_part_start(t, pos, TXA_FIELD) != pos)
            continue;
        (void)wr_field_code(tx, pos, code, sizeof code);
        kind = wr_field_kind(code, &arg);
        if (kind != WF_NONE)
            found = GUS_MAX(found, kind == WF_PAGEREF ? 2 : 1);
    }
    return found;
}

/* The text of the field at pos in place of it. */
static int resolve(Gen *g, WrTargets *tg, u32 pos, int kind, const char *name)
{
    const u32 end = tx_part_end(g->tx->text, pos, TXA_FIELD);
    WrTarget a, *t;
    u16 n, i;
    int no, rc;

    if (kind == WF_AUTHOR) {
        wr_author(g->tx, g->line, 100);
    } else {
        no = wr_target_named(tg, g->tx, name);
        strcpy(g->line, "?");
        if (no >= 0 && wr_target_get(tg, (u16)no, &a)) {
            if (kind == WF_REF)
                (void)wr_plain_text(g->tx, a.pos, g->line, 160);
            else
                gus_utoa(kind == WF_NOTEREF ? a.notes : page_of(g, a.pos),
                         g->line);
        }
    }
    n = (u16)strlen(g->line);
    i = pos > 0 ? tx_op_add_retain(g->op, 0, sizeof g->op, pos) : (u16)0;
    i = tx_op_add_delete(g->op, i, sizeof g->op, end - pos);
    if (n > 0)
        i = tx_op_add_insert(g->op, i, sizeof g->op, (const u8 *)g->line, n,
                             (u16)(tx_attr(g->tx->text, pos) &
                                   ~(TXA_FIELD | TXA_FIELD_1)));
    rc = tx_op_apply(g->tx, g->op, i);
    for (i = 0; i < tg->n; i++) {
        t = (WrTarget *)mem_lock(tg->tab) + i;
        if (t->pos > pos)
            t->pos = t->pos + n - (end - pos);
        mem_unlock(tg->tab);
    }
    return rc;
}

/* Where the last text of a field before pos ends; 0: there is none. Goes by
 * runs: asking for each character takes seconds on the 68010. */
static u32 field_before(const TxStore *t, u32 pos)
{
    u32 from, to, p, end;
    u16 n, attr;

    for (; pos > 0; pos = from) {
        from = tx_para_start(t, pos - 1);
        to = tx_para_end(t, from);
        to = GUS_MIN(to, pos);
        end = 0;
        for (p = from; p < to; p += n) {
            n = tx_run(t, p, NULL, (u16)GUS_MIN(to - p, 0x4000UL), &attr);
            if (n == 0)
                break;
            if (attr & TXA_FIELD)
                end = p + n;
        }
        if (end > 0)
            return end;
    }
    return 0;
}

/* Goes over the fields from the last one on. drop: takes the places and the
 * entries out, else gives the others their text. */
static int resolve_all(Gen *g, WrTargets *tg, int drop)
{
    const char *arg;
    u32 pos = tx_len(g->tx->text);
    int kind, rc = GE_OK;

    while (rc == GE_OK && (pos = field_before(g->tx->text, pos)) > 0) {
        pos = wr_field_code(g->tx, pos - 1, g->a, sizeof g->a);
        kind = wr_field_kind(g->a, &arg);
        if (kind == WF_NONE || (kind >= WF_MARK) != drop)
            continue;
        if (drop)
            rc = tx_op_apply(g->tx, g->op, tx_op_delete(g->op, sizeof g->op,
                             pos, tx_part_end(g->tx->text, pos, TXA_FIELD) -
                                  pos));
        else
            rc = resolve(g, tg, pos, kind, arg);
    }
    return rc;
}

int wr_resolved(TxDoc **out, const TxDoc *tx)
{
    const int what = derived(tx);
    WrTargets tg;
    Gen *g;
    int rc;

    *out = NULL;
    if (what == 0)
        return GE_OK;
    g = (Gen *)mem_pcalloc(sizeof *g);
    if (g == NULL)
        return GE_NOMEM;
    memset(&tg, 0, sizeof tg);
    g->d = (WrDoc *)mem_pcalloc(sizeof *g->d);
    rc = g->d != NULL ? tx_doc_copy(&g->tx, tx, NULL) : GE_NOMEM;
    if (rc == GE_OK) {
        g->d->tx = g->tx;
        g->d->kind = &wr_kind;
        g->d->changes = 1;
        if (what == 2) {
            rc = wr_sheet_new(&g->d->sheet, &wr_kind, g->tx, "");
            if (rc == GE_OK)
                rc = wr_pages_wait(g->d);
        }
        if (rc == GE_OK)
            rc = wr_forms_replace(g->tx);
        if (rc == GE_OK)
            rc = wr_targets_find(&tg, g->tx);
        if (rc == GE_OK)
            rc = resolve_all(g, &tg, 0);
        if (rc == GE_OK)
            rc = resolve_all(g, &tg, 1);
        wr_targets_free(&tg);
        wr_pages_free(g->d);
        gss_free(g->d->sheet);
        if (rc == GE_OK)
            *out = g->tx;
        else
            tx_doc_free(g->tx);
    }
    mem_pfree(g->d);
    mem_pfree(g);
    return rc;
}

/* ================= places and references ================= */

typedef struct Place {
    u32 pos;
    u8 kind;                    /* 0 a paragraph, 1 a bookmark, 2 a footnote */
    u8 level;
    u16 no;                     /* of the footnote */
} Place;

typedef struct Refs {
    WrWin *w;
    MemH tab;                   /* Place[] */
    u16 n;
} Refs;

static int add_place(Refs *r, const Place *p)
{
    if (r->n >= LISTED)
        return GE_OK;
    if (r->n % 50 == 0 &&
        (r->n == 0 ? (r->tab = mem_alloc(50 * sizeof *p)) == 0
         : mem_resize(r->tab, (u16)((r->n + 50) * sizeof *p)) != GE_OK))
        return GE_NOMEM;
    ((Place *)mem_lock(r->tab))[r->n++] = *p;
    mem_unlock(r->tab);
    return GE_OK;
}

static int find_places(Refs *r)
{
    const TxDoc *tx = r->w->d->tx;
    const TxStore *t = tx->text;
    const u32 len = tx_len(t);
    char code[FIELD_MAX];
    const char *arg;
    Place p;
    u32 pos, para = 0;
    u16 n, attr, id, notes = 0;
    u8 ch;
    int rc = GE_OK;

    for (pos = 0; pos < len && rc == GE_OK; pos += n) {
        n = tx_run(t, pos, &ch, 1, &attr);
        if (n == 0)
            break;
        memset(&p, 0, sizeof p);
        p.pos = pos;
        if (ch == '\n') {
            id = attr & TXP_STYLE;
            p.pos = para;
            p.level = (u8)(id >= TXS_H1 && id <= TXS_H4 ? id - TXS_H1 : 0);
            if (((id >= TXS_H1 && id <= TXS_H4) || id == TXS_CAPTION) &&
                pos > para)
                rc = add_place(r, &p);
            para = pos + 1;
            continue;
        }
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        if ((attr & TXA_NOTE) && tx_part_start(t, pos, TXA_NOTE) == pos) {
            p.kind = 2;
            p.no = ++notes;
            rc = add_place(r, &p);
        }
        if (!(attr & TXA_FIELD) || tx_part_start(t, pos, TXA_FIELD) != pos)
            continue;
        (void)wr_field_code(tx, pos, code, sizeof code);
        /* Those the program made are not for the user. */
        if (wr_field_kind(code, &arg) == WF_MARK && arg[0] != '_') {
            p.kind = 1;
            rc = add_place(r, &p);
        }
    }
    return rc;
}

static void place_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Refs *r = (const Refs *)ctx;
    const TxDoc *tx = r->w->d->tx;
    char text[60], code[FIELD_MAX];
    const char *arg;
    const Place p = ((const Place *)mem_lock(r->tab))[row];

    mem_unlock(r->tab);
    if (p.kind == 0) {
        (void)wr_plain_text(tx, p.pos, text, sizeof text);
        gus_fmt(buf, size, "%*s%s", 2 * (int)p.level, "", text);
    } else if (p.kind == 1) {
        (void)wr_field_code(tx, p.pos, code, sizeof code);
        (void)wr_field_kind(code, &arg);
        gus_fmt(buf, size, tui_str(STR_WR_REF_MARK), arg);
    } else {
        text[tx_read(tx->text, p.pos, (u8 *)text,
                     (u16)GUS_MIN(tx_part_end(tx->text, p.pos, TXA_NOTE) -
                                  p.pos, (u32)sizeof text - 1))] = 0;
        gus_fmt(buf, size, tui_str(STR_WR_REF_NOTE), (unsigned)p.no, text);
    }
}

/* A name that no bookmark has. */
static void new_name(const TxDoc *tx, char *name, u16 size)
{
    char code[FIELD_MAX];
    const char *arg;
    WrTargets t;
    WrTarget a;
    i32 most = 0, n;
    u16 i;

    if (wr_targets_find(&t, tx) == GE_OK) {
        for (i = 0; wr_target_get(&t, i, &a); i++) {
            if (!a.mark)
                continue;
            (void)wr_field_code(tx, a.pos, code, sizeof code);
            (void)wr_field_kind(code, &arg);
            if (arg[0] == '_' && gus_atoi(arg + 1, &n))
                most = GUS_MAX(most, n);
        }
        wr_targets_free(&t);
    }
    gus_fmt(name, size, "_%ld", (long)most + 1);
}

/* The name of the bookmark at a place; makes one if it has none, as part of
 * the undo step. *moved: characters that were put in, *at where. */
static int name_place(Refs *r, const Place *p, char *name, u16 size, u32 *at,
                      u16 *moved)
{
    WrDoc *d = r->w->d;
    const TxStore *t = d->tx->text;
    char code[FIELD_MAX];
    const char *arg;
    u8 op[120];
    u32 pos, end;
    u16 n, attr;
    int join = 0, rc;

    *moved = 0;
    if (p->kind == 1) {
        (void)wr_field_code(d->tx, p->pos, code, sizeof code);
        (void)wr_field_kind(code, &arg);
        gus_strlcpy(name, arg, size);
        return GE_OK;
    }
    /* Behind the note, or the end of the paragraph. */
    end = tx_para_end(t, p->pos);
    pos = p->kind == 2 ? tx_part_end(t, p->pos, TXA_NOTE) : p->pos;
    for (*at = p->kind == 2 ? pos : end; pos < end; pos += n) {
        n = tx_run(t, pos, NULL, 0x4000, &attr);
        n = (u16)GUS_MIN((u32)n, end - pos);
        if (n == 0 || (p->kind == 2 && !(attr & TXA_FIELD)))
            break;
        if ((attr & TXA_FIELD) && tx_part_start(t, pos, TXA_FIELD) == pos) {
            (void)wr_field_code(d->tx, pos, code, sizeof code);
            if (wr_field_kind(code, &arg) == WF_MARK) {
                gus_strlcpy(name, arg, size);
                return GE_OK;
            }
        }
    }
    new_name(d->tx, name, size);
    gus_fmt(code, sizeof code, "bm %s", name);
    n = (u16)strlen(code);
    rc = wr_apply(d, op, tx_op_insert(op, sizeof op, *at, (const u8 *)code, n,
                                      TXA_FIELD | TXA_FIELD_1), &join);
    if (rc == GE_OK) {
        *moved = n;
        ed_join_next(r->w->v);
    }
    return rc;
}

/* Puts in a reference: what 0 the text, 1 the page, 2 both. */
static int put_ref(Refs *r, u16 row, int what)
{
    WrWin *w = r->w;
    char name[40], code[FIELD_MAX];
    const Place p = ((const Place *)mem_lock(r->tab))[row];
    u32 at = 0, pos = ed_pos(w->v);
    u16 moved;
    int rc;

    mem_unlock(r->tab);
    rc = name_place(r, &p, name, sizeof name, &at, &moved);
    if (rc != GE_OK)
        return rc;
    if (moved > 0) {
        if (pos >= at)
            pos += moved;
        ed_goto(w->v, pos);
        ed_join_next(w->v);
    }
    if (what != 1) {
        gus_fmt(code, sizeof code, "%s %s", p.kind == 2 ? "noteref" : "ref",
                name);
        rc = wr_put_marked(w, code, TXA_FIELD);
    }
    if (rc == GE_OK && what == 2) {
        ed_join_next(w->v);
        rc = ed_replace_selection(w->v,
                                  (const u8 *)tui_str(STR_WR_REF_ON),
                                  (u16)strlen(tui_str(STR_WR_REF_ON)), 0);
        ed_join_next(w->v);
    }
    if (rc == GE_OK && what != 0) {
        gus_fmt(code, sizeof code, "pageref %s", name);
        rc = wr_put_marked(w, code, TXA_FIELD);
    }
    return rc;
}

static int ref_dialog(WrWin *w)
{
    Refs *r = (Refs *)mem_pcalloc(sizeof *r);
    TuiDlg *d = NULL;
    const char *topic;
    int rc = GE_NOMEM, id;

    if (r != NULL) {
        r->w = w;
        rc = find_places(r);
    }
    if (rc == GE_OK && r->n == 0) {
        tui_msgbox(tui_str(STR_WR_REF), tui_str(STR_WR_NO_PLACES), TUI_MB_OK);
        rc = GE_CANCEL;
    }
    if (rc == GE_OK && (d = tui_dlg_create(DLG_WR_REF, NULL, NULL)) == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        tui_dlg_list(d, ID_WR_REFS, r->n, place_row, r);
        tui_dlg_set_radio(d, ID_WR_REF_TEXT);
        topic = tui_help_context("write.refs");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        rc = GE_CANCEL;
        if (id == IDOK) {
            id = tui_dlg_get_radio(d, ID_WR_REF_TEXT);
            rc = put_ref(r, tui_dlg_get_sel(d, ID_WR_REFS),
                         id == ID_WR_REF_PAGE ? 1
                         : id == ID_WR_REF_BOTH ? 2 : 0);
        }
    }
    tui_dlg_free(d);
    if (r != NULL)
        mem_free(r->tab);
    mem_pfree(r);
    if (rc != GE_OK && rc != GE_CANCEL)
        wr_error(STR_WR_CANNOT_MAKE, "", rc);
    return rc;
}

/* What is selected, as a name or a term. */
static void selected(WrWin *w, char *buf, u16 size)
{
    u32 a, b;
    u16 i;

    buf[0] = 0;
    if (!ed_get_selection(w->v, &a, &b))
        return;
    b = GUS_MIN(b, tx_para_end(w->d->tx->text, a));
    buf[tx_read(w->d->tx->text, a, (u8 *)buf,
                (u16)GUS_MIN(b - a, (u32)size - 1))] = 0;
    for (i = 0; buf[i]; i++)
        if (buf[i] == '\t')
            buf[i] = ' ';
}

static int bookmark(WrWin *w, const char *name)
{
    char buf[40], code[FIELD_MAX];
    WrTargets t;
    char *s;
    int rc;

    selected(w, buf, 32);
    if (name != NULL)
        gus_strlcpy(buf, name, sizeof buf);
    else if (tui_prompt(tui_str(STR_WR_BOOKMARK), tui_str(STR_WR_BM_NAME), buf,
                        32) != IDOK)
        return GE_CANCEL;
    for (s = buf; *s; s++)
        if (*s == ' ' || *s == ':')
            *s = '-';
    if (buf[0] == 0)
        return GE_CANCEL;
    rc = wr_targets_find(&t, w->d->tx);
    if (rc != GE_OK)
        return rc;
    rc = wr_target_named(&t, w->d->tx, buf);
    wr_targets_free(&t);
    if (rc >= 0) {
        gus_fmt(code, sizeof code, tui_str(STR_WR_BM_TWICE), buf);
        tui_msgbox(tui_str(STR_WR_BOOKMARK), code, TUI_MB_OK);
        return GE_EXISTS;
    }
    gus_fmt(code, sizeof code, "bm %s", buf);
    return wr_put_marked(w, code, TXA_FIELD);
}

static int entry(WrWin *w, const char *term)
{
    char buf[TERM], code[FIELD_MAX];

    selected(w, buf, sizeof buf);
    if (term != NULL)
        gus_strlcpy(buf, term, sizeof buf);
    else if (tui_prompt(tui_str(STR_WR_ENTRY), tui_str(STR_WR_ENTRY_TERM), buf,
                        sizeof buf) != IDOK)
        return GE_CANCEL;
    if (buf[0] == 0)
        return GE_CANCEL;
    gus_fmt(code, sizeof code, "xe %s", buf);
    return wr_put_marked(w, code, TXA_FIELD);
}

/* Puts in contents or an index and fills them. */
static int insert_made(WrWin *w, const char *style, const char *words)
{
    int rc = ed_put_object(w->v, style, words);

    if (rc == GE_OK)
        rc = wr_update_fields(w);
    return rc;
}

int wr_field_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    switch (cmd) {
    case CMD_INSERT_TOC:
    case CMD_INSERT_INDEX:
    case CMD_INSERT_ENTRY:
    case CMD_INSERT_BOOKMARK:
    case CMD_INSERT_REF:
        if (!wr_can_edit(w))
            return GE_PERM;
    }
    switch (cmd) {
    case CMD_INSERT_TOC:
        return insert_made(w, "toc", "levels=3");
    case CMD_INSERT_INDEX:
        return insert_made(w, "index", "cols=2");
    case CMD_INSERT_ENTRY:
        return entry(w, arg->str);
    case CMD_INSERT_BOOKMARK:
        return bookmark(w, arg->str);
    case CMD_INSERT_REF:
        return ref_dialog(w);
    case CMD_DOC_UPDATE:
        return wr_update_fields(w);
    }
    return GE_UNSUPPORTED;
}
