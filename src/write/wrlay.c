/* wrlay.c -- what paper needs to know of a text and the style sheet does not:
 * tables as their settings say, sections, pictures, contents, references. The
 * source of the print core (gsssrc.c) asks for each paragraph and run. */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define TEXT 160                /* of a reference */
#define FIRST 32                /* entries the table of places starts with */

struct WrLay {
    PrPage page;                /* of the section reached */
    WrSect s;
    TxTable t;                  /* the table reached; to = 0: none */
    u32 head_end;               /* its header rows end here */
    WrTargets tg;
    u8 found;                   /* tg is made */
    u8 numbers;                 /* numbers of pages were met, */
    u8 refs;                    /* references were, */
    u8 apart;                   /* notes or fields of other kinds */
    u8 toc_levels;              /* contents: levels in them, */
    u8 toc_part;                /* 1: the text of an entry, 2: its number, */
    u16 toc_next;               /* next place to look at, */
    u16 toc_dest;               /* place of this entry, 0: this is none */
    struct WrForms *forms;
    u32 form_end;               /* the text of a formula is shown up to here */
    u16 before;                 /* places before this paragraph */
    char path[GUS_PATH_MAX];    /* of the document */
    char eps[GUS_PATH_MAX];
    char text[TEXT];            /* of the last run */
};

/* ================= places ================= */

static u16 hash_of(const char *s)
{
    u16 h = 0;

    for (; *s; s++)
        h = (u16)(h * 31 + (u8)*s);
    return h;
}

static int add_target(WrTargets *t, u16 *cap, const WrTarget *a)
{
    if (t->n == *cap) {
        if (*cap >= WR_TARGETS)
            return GE_OK;               /* the rest cannot be referred to */
        *cap = (u16)GUS_MIN(*cap * 2, WR_TARGETS);
        if (mem_resize(t->tab, (u16)(*cap * sizeof *a)) != GE_OK) {
            *cap = t->n;
            return GE_NOMEM;
        }
    }
    ((WrTarget *)mem_lock(t->tab))[t->n++] = *a;
    mem_unlock(t->tab);
    return GE_OK;
}

void wr_targets_free(WrTargets *t)
{
    mem_free(t->tab);
    memset(t, 0, sizeof *t);
}

int wr_target_get(const WrTargets *t, u16 i, WrTarget *out)
{
    if (i >= t->n)
        return 0;
    *out = ((const WrTarget *)mem_lock(t->tab))[i];
    mem_unlock(t->tab);
    return 1;
}

int wr_target_named(const WrTargets *t, const TxDoc *tx, const char *name)
{
    char code[FIELD_MAX];
    const char *arg;
    const u16 h = hash_of(name);
    WrTarget a;
    u16 i;

    for (i = 0; wr_target_get(t, i, &a); i++)
        if (a.mark && a.hash == h) {
            (void)wr_field_code(tx, a.pos, code, sizeof code);
            if (wr_field_kind(code, &arg) == WF_MARK && strcmp(arg, name) == 0)
                return i;
        }
    return -1;
}

int wr_targets_find(WrTargets *t, const TxDoc *tx)
{
    const TxStore *s = tx->text;
    const u32 len = tx_len(s);
    char *code = (char *)mem_palloc(SECT_PAGE_MAX);
    const char *arg;
    WrTarget a;
    u32 pos, para = 0;
    u16 n, attr, id, cap = FIRST, notes = 0, here = 0;
    u8 ch;
    int kind, rc = GE_OK;

    memset(t, 0, sizeof *t);
    t->tab = mem_alloc(FIRST * sizeof(WrTarget));
    if (t->tab == 0 || code == NULL)
        rc = GE_NOMEM;
    for (pos = 0; pos < len && rc == GE_OK; pos += n) {
        n = tx_run(s, pos, &ch, 1, &attr);
        if (n == 0)
            break;
        memset(&a, 0, sizeof a);
        a.notes = notes;
        a.dest = (u16)(here + 1);
        if (ch == '\n') {
            id = attr & TXP_STYLE;
            if (id >= TXS_H1 && id <= TXS_H4) {
                a.pos = para;
                if (wr_plain_text(tx, para, code, 8) > 0)
                    a.level = (u8)(id - TXS_H1 + 1);
                rc = add_target(t, &cap, &a);
            } else if (id >= TXS_USER) {
                if (wr_toc_level(tx, attr) > 0)
                    t->pages = t->refs = 1;
                else if (wr_object(tx, attr) == WO_SECTION &&
                         (wr_object_part(tx, para, 2, code, SECT_PAGE_MAX) &&
                          strstr(code, "&P") != NULL))
                    t->pages = 1;
                else if (wr_object(tx, attr) == WO_SECTION &&
                         (wr_object_part(tx, para, 3, code, SECT_PAGE_MAX) &&
                          strstr(code, "&P") != NULL))
                    t->pages = 1;
            }
            para = pos + 1;
            here = t->n;
            continue;
        }
        n = tx_run(s, pos, NULL, 0x4000, &attr);
        if ((attr & TXA_NOTE) && tx_part_start(s, pos, TXA_NOTE) == pos)
            notes++;
        if (!(attr & TXA_FIELD) || tx_part_start(s, pos, TXA_FIELD) != pos)
            continue;
        (void)wr_field_code(tx, pos, code, FIELD_MAX);
        kind = wr_field_kind(code, &arg);
        if (kind == WF_MARK) {
            a.pos = pos;
            a.hash = hash_of(arg);
            a.mark = 1;
            rc = add_target(t, &cap, &a);
        } else if (kind == WF_PAGEREF || strcmp(code, "pages") == 0) {
            t->pages = 1;
        }
        if (kind >= WF_REF && kind <= WF_NOTEREF)
            t->refs = 1;
    }
    mem_pfree(code);
    if (rc != GE_OK)
        wr_targets_free(t);
    return rc;
}

/* ================= paragraphs ================= */

int wr_lay_skipped(const TxDoc *tx, u16 pattr)
{
    const int kind = wr_object(tx, pattr);

    return kind == WO_TABLE || kind == WO_TOC;
}

/* The places, when they are needed. */
static int targets(WrLayout *l)
{
    struct WrLay *k = l->lay;

    if (!k->found) {
        k->found = 1;
        return wr_targets_find(&k->tg, l->tx);
    }
    return GE_OK;
}

static void table_row(WrLayout *l, u32 at, PrPara *p)
{
    struct WrLay *k = l->lay;
    const TxTable *t = &k->t;
    u32 from, to;
    u16 n;
    int i;

    if (at < t->from || at >= t->to) {
        if (!tx_table_at(l->tx, at, &k->t))
            return;
        k->head_end = t->from;
        for (i = 0; i < (int)t->head; i++)
            k->head_end = tx_para_end(l->tx->text, k->head_end) + 1;
    }
    for (i = 0; i < TX_COLS && i < PR_MAX_COLS; i++) {
        if (t->width[i] != 0)
            p->col_width[i] = (PrLen)t->width[i] * 2835L / 10;
        else if (t->part[i] != 0)
            p->col_width[i] = 0;
        p->col_part[i] = t->part[i];
        p->cell_align[i] = t->align[i];
    }
    /* Values stand at the right unless the column says something else. */
    n = tx_row_cells(l->tx->text, at);
    for (i = 0; i < (int)n && i < PR_MAX_COLS; i++)
        if (p->cell_align[i] == 0 &&
            tx_cell_pos(l->tx->text, at, (u16)i, &from, &to) && from < to &&
            tx_char(l->tx->text, from) == '=')
            p->cell_align[i] = 1 + PR_ALIGN_RIGHT;
    p->header_row = (u8)(at < k->head_end);
    if (t->rules == TXR_ROWS)
        p->rules = 3;
    else if (t->rules == TXR_NONE)
        p->rules = 0;
    else if (t->rules == TXR_BOX)
        p->rules = (u8)(8 | (at == t->from) |
                        (tx_para_end(l->tx->text, at) + 1 == t->to ? 2 : 0));
}

static void section(WrLayout *l, u32 at, PrPara *p)
{
    struct WrLay *k = l->lay;
    PrPage *was = &k->page;

    wr_sect_read(l->tx, at, &k->s);
    if (k->s.has_page) {
        /* What a page setup does not say goes on. */
        PrPage *now = (PrPage *)mem_palloc(sizeof *now);

        if (now != NULL) {
            (void)pr_page_parse(now, k->s.page);
            memcpy(now->header, was->header, sizeof now->header);
            memcpy(now->footer, was->footer, sizeof now->footer);
            memcpy(now->title, was->title, sizeof now->title);
            memcpy(now->date, was->date, sizeof now->date);
            now->header_font = was->header_font;
            now->footer_font = was->footer_font;
            now->header_size = was->header_size;
            now->footer_size = was->footer_size;
            now->copies = was->copies;
            now->type = was->type;
            *was = *now;
            mem_pfree(now);
        }
    }
    if (k->s.has_head) {
        memcpy(was->header, k->s.header, sizeof was->header);
        memcpy(was->footer, k->s.footer, sizeof was->footer);
        if (strstr(k->s.header[0], "&P") || strstr(k->s.header[1], "&P") ||
            strstr(k->s.header[2], "&P") || strstr(k->s.footer[0], "&P") ||
            strstr(k->s.footer[1], "&P") || strstr(k->s.footer[2], "&P"))
            k->numbers = 1;
    }
    if (k->s.sec.restart) {
        was->first_page = (i16)k->s.first;
    }
    k->s.sec.page = k->s.has_page || k->s.has_head || k->s.sec.restart
                    ? was : NULL;
    p->kind = PR_PARA_SECTION;
    p->section = &k->s.sec;
}

/* An index has columns; behind it the section goes on that it is in. */
static void index_edge(WrLayout *l, u32 at, PrPara *p)
{
    struct WrLay *k = l->lay;
    static PrSection sec;       /* copied at once */
    char words[40], v[8];
    i32 cols = 2;

    (void)wr_object_part(l->tx, at, 0, words, sizeof words);
    if (strncmp(words, "end", 3) == 0) {
        sec = k->s.sec;
    } else {
        memset(&sec, 0, sizeof sec);
        if (tx_word_get(words, "cols", v, sizeof v))
            (void)gus_atoi(v, &cols);
        sec.cols = (u8)GUS_MAX(1, GUS_MIN(cols, PR_SEC_COLS));
        sec.balance = 1;
    }
    sec.start = PR_SEC_HERE;
    sec.restart = 0;
    sec.page = NULL;
    p->kind = PR_PARA_SECTION;
    p->section = &sec;
}

static void image(WrLayout *l, u32 at, PrPara *p)
{
    struct WrLay *k = l->lay;
    char words[80], v[16], *name = k->text;
    i32 n;

    (void)wr_object_part(l->tx, at, 0, words, sizeof words);
    (void)wr_object_part(l->tx, at, 1, name, TEXT);
    if (wr_rel_path(k->eps, sizeof k->eps, k->path, name) != GE_OK)
        gus_strlcpy(k->eps, name, sizeof k->eps);
    p->kind = PR_PARA_EPS;
    p->eps = k->eps;
    p->width = p->height = 0;
    if (tx_word_get(words, "w", v, sizeof v) && (n = tx_length(v)) > 0)
        p->width = (PrLen)n * 2835L / 10;
    if (tx_word_get(words, "h", v, sizeof v) && (n = tx_length(v)) > 0)
        p->height = (PrLen)n * 2835L / 10;
}

/* An entry of the contents is a row of two cells without rules; the next
 * heading is the one it stands for. */
static int toc_entry(WrLayout *l, PrPara *p)
{
    struct WrLay *k = l->lay;
    WrTarget a;
    int rc = targets(l);

    k->numbers = k->refs = 1;
    p->kind = PR_PARA_ROW;
    p->ncols = 2;
    p->rules = 0;
    p->indent_first = 0;
    p->col_width[1] = PR_MM(15);
    p->cell_align[0] = 1 + PR_ALIGN_LEFT;
    p->cell_align[1] = 1 + PR_ALIGN_RIGHT;
    k->toc_part = 1;
    while (rc == GE_OK && wr_target_get(&k->tg, k->toc_next, &a)) {
        k->toc_next++;
        if (a.level > 0 && a.level <= k->toc_levels) {
            k->toc_dest = a.dest;
            break;
        }
    }
    return rc;
}

int wr_lay_para(void *layout, u32 at, u16 pattr, int step, PrPara *p)
{
    WrLayout *l = (WrLayout *)layout;
    struct WrLay *k = l->lay;
    char v[60];
    WrTarget a;
    i32 n;
    int rc = GE_OK;

    (void)step;
    if (at == 0) {              /* the first, or once more */
        k->page = l->page;
        memset(&k->s, 0, sizeof k->s);
        k->toc_levels = 3;
        k->toc_next = k->before = 0;
        k->form_end = 0;
        k->t.from = k->t.to = 0;
    }
    k->toc_dest = 0;
    k->toc_part = 0;
    if (p->kind == PR_PARA_ROW) {
        table_row(l, at, p);
    } else if ((pattr & TXP_STYLE) >= TXS_USER) {
        switch (wr_object(l->tx, pattr)) {
        case WO_TABLE:
            return GSS_PARA_SKIP;
        case WO_TOC:
            k->toc_next = 0;
            (void)wr_object_part(l->tx, at, 0, v, sizeof v - 8);
            if (tx_word_get(v, "levels", v + sizeof v - 8, 8) &&
                gus_atoi(v + sizeof v - 8, &n) && n >= 1 && n <= 4)
                k->toc_levels = (u8)n;
            return GSS_PARA_SKIP;
        case WO_SECTION:
            section(l, at, p);
            return GSS_PARA_DONE;
        case WO_INDEX:
            index_edge(l, at, p);
            return GSS_PARA_DONE;
        case WO_IMAGE:
            image(l, at, p);
            break;
        case WO_OBJECT:
#ifdef GUS_FULL
            if (l->draws != NULL)
                rc = wr_draw_para(l->draws, l->tx, &l->page, at, p);
#endif
            break;
        default:
            if (wr_toc_level(l->tx, pattr) > 0)
                rc = toc_entry(l, p);
        }
        if (rc < 0)
            return rc;
    }
    /* The print core would hyphenate justified text only. */
    if (p->kind == PR_PARA_TEXT && p->align == PR_ALIGN_LEFT &&
        !((pattr & TXP_STYLE) >= TXS_H1 && (pattr & TXP_STYLE) <= TXS_H4) &&
        (pattr & TXP_STYLE) != TXS_CODE && (pattr & TXP_STYLE) != TXS_TITLE)
        p->hyphen = PR_HYPHEN_ON;
    /* Whoever wants to come here finds it. */
    if (k->tg.refs && k->tg.n > 0) {
        while (wr_target_get(&k->tg, k->before, &a) && a.pos < at)
            k->before++;
        if (k->before < k->tg.n && a.pos <= tx_para_end(l->tx->text, at))
            p->dest = a.dest;
    }
    return GSS_PARA_DONE;
}

/* ================= runs ================= */

/* The number of the page with a place, a link to it. */
static void page_of(struct WrLay *k, PrRun *r, u16 dest)
{
    gus_fmt(k->text, sizeof k->text, "page:%u", (unsigned)dest);
    r->text = (const u8 *)k->text;
    r->len = (u16)strlen(k->text);
    r->flags |= PR_R_FIELD;
    r->link = dest;
}

static u16 toc_run(struct WrLay *k, PrRun *r)
{
    const u8 *tab;

    if (k->toc_part == 1) {
        r->link = k->toc_dest;
        tab = (const u8 *)memchr(r->text, '\t', r->len);
        if (tab == NULL)
            return 0;
        k->toc_part = 2;
        r->len = (u16)(tab - r->text + 1);
        return r->len;
    }
    if (k->toc_part == 2 && k->toc_dest != 0)
        page_of(k, r, k->toc_dest);
    else if (k->toc_part == 3)
        r->len = 0;
    k->toc_part = 3;
    return 0;
}

static void field_run(WrLayout *l, u32 at, PrRun *r)
{
    struct WrLay *k = l->lay;
    char code[FIELD_MAX];
    const char *arg;
    WrTarget a;
    const u32 from = wr_field_code(l->tx, at, code, sizeof code);
    const int kind = wr_field_kind(code, &arg);
    int i;

    if (kind == WF_NONE) {
        k->apart = 1;
        if (strcmp(code, "pages") == 0)
            k->numbers = 1;
        return;
    }
    if (at != from || kind == WF_MARK || kind == WF_ENTRY) {
        r->len = 0;             /* the rest of one, or nothing to see */
        return;
    }
    if (kind == WF_AUTHOR) {
        wr_author(l->tx, k->text, sizeof k->text);
    } else {
        k->refs = 1;
        i = targets(l) == GE_OK ? wr_target_named(&k->tg, l->tx, arg) : -1;
        if (i < 0 || !wr_target_get(&k->tg, (u16)i, &a)) {
            strcpy(k->text, "?");
        } else if (kind == WF_PAGEREF) {
            k->numbers = 1;
            page_of(k, r, a.dest);
            return;
        } else {
            r->link = a.dest;
            if (kind == WF_NOTEREF)
                gus_utoa(a.notes, k->text);
            else
                (void)wr_plain_text(l->tx, a.pos, k->text, sizeof k->text);
        }
    }
    r->flags &= (u16)~PR_R_FIELD;
    r->text = (const u8 *)k->text;
    r->len = (u16)strlen(k->text);
}

/* A run of a row: cells with formulas show their values. */
static u16 row_run(WrLayout *l, u32 at, PrRun *r)
{
    struct WrLay *k = l->lay;
    const TxStore *t = l->tx->text;
    u16 i, n;

    if (at < k->form_end) {             /* the rest of a formula */
        n = (u16)GUS_MIN(k->form_end - at, (u32)r->len);
        r->len = 0;
        return n;
    }
    if (r->text[0] == '=' && (at == k->t.from || tx_char(t, at - 1) == '\t' ||
                              tx_char(t, at - 1) == '\n')) {
        if (k->forms == NULL)
            k->forms = wr_forms_new(l->tx);
        if (k->forms != NULL &&
            wr_forms_value(k->forms, at, 0, k->text, sizeof k->text)) {
            k->form_end = tx_cell_end(t, at);
            n = (u16)GUS_MIN(k->form_end - at, (u32)r->len);
            r->text = (const u8 *)k->text;
            r->len = (u16)strlen(k->text);
            return n;
        }
    }
    for (i = 1; i < r->len; i++)        /* up to the next one */
        if (r->text[i] == '=' && r->text[i - 1] == '\t') {
            r->len = i;
            return i;
        }
    return 0;
}

u16 wr_lay_run(void *layout, u32 at, u16 attr, PrRun *r)
{
    WrLayout *l = (WrLayout *)layout;

    if (l->lay->toc_part != 0)
        return toc_run(l->lay, r);
    if (attr & TXA_NOTE)
        l->lay->apart = 1;
    if (attr & TXA_FIELD)
        field_run(l, at, r);
    else if (at >= l->lay->t.from && at < l->lay->t.to && r->len > 0 &&
             !(attr & TXA_NOTE))
        return row_run(l, at, r);
    return 0;
}

/* ================= a layout ================= */

int wr_lay_new(struct WrLay **out, WrLayout *l)
{
    *out = (struct WrLay *)mem_pcalloc(sizeof **out);
    if (*out == NULL)
        return GE_NOMEM;
    (*out)->page = l->page;
    (*out)->toc_levels = 3;     /* wr_lay_para() may begin further down */
    return GE_OK;
}

void wr_lay_free(struct WrLay *k)
{
    if (k == NULL)
        return;
    wr_targets_free(&k->tg);
    wr_forms_free(k->forms);
    mem_pfree(k);
}

void wr_layout_path(WrLayout *l, const char *path)
{
    if (l->lay != NULL)
        gus_strlcpy(l->lay->path, path, sizeof l->lay->path);
}

int wr_lay_scan(WrLayout *l)
{
    int rc = targets(l);

    return rc != GE_OK ? rc : l->lay->tg.pages;
}

int wr_lay_numbers(const WrLayout *l)
{
    return l->lay->numbers;
}

int wr_lay_refs(const WrLayout *l)
{
    return l->lay->refs;
}

int wr_lay_plain(const WrLayout *l)
{
    const struct WrLay *k = l->lay;

    return !k->numbers && !k->refs && !k->apart && k->forms == NULL;
}
