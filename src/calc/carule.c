/* carule.c -- notes, checks, formats, filters and groups: finding those of a
 * cell, and moving them along with their cells. See ca_rule.h. */
#include "ca_rule.h"
#include "ca_chart.h"
#include "gusos.h"
#include "gusapp.h"

/* ================= the words of a property ================= */

int ca_word(const char *text, const char *key, char *buf, u16 size)
{
    char k[16];
    const char *was;
    int rc;

    for (;;) {
        was = text;
        rc = ch_next(&text, k, sizeof k, buf, size);
        if ((rc != 1 && rc != GE_TOOBIG) || text == was) {
            buf[0] = 0;
            return 0;
        }
        if (strcmp(k, key) == 0)
            return 1;
    }
}

static const char *kind_word(int kind)
{
    return kind == CR_NOTE ? "note" : kind == CR_VALID ? "valid"
        : kind == CR_COND ? "cond" : kind == CR_SIFT ? "sift" : "group";
}

int ca_rule_kind(const char *key, u16 *no)
{
    const char *w;
    i32 v;
    u16 n;
    int kind, k;

    for (kind = 0; kind < CR_KINDS; kind++) {
        w = kind_word(kind);
        n = (u16)strlen(w);
        if (strncmp(key, w, n) != 0)
            continue;
        k = gus_atoi(key + n, &v);
        if (k > 0 && key[n + k] == 0 && v > 0 && v < 10000) {
            *no = (u16)v;
            return kind;
        }
    }
    return -1;
}

int ca_prop_shows(const char *key)
{
    u16 no;

    return strcmp(key, "freeze") == 0 || strncmp(key, "hide", 4) == 0 ||
        strncmp(key, "fold", 4) == 0 || strcmp(key, "filter") == 0 ||
        ca_rule_kind(key, &no) >= 0;
}

int ca_prop_rows(const char *key, FmRange *r)
{
    i32 k;
    const int n = strncmp(key, "hide", 4) == 0 || strncmp(key, "fold", 4) == 0
        ? gus_atoi(key + 4, &k) : 0;

    if (n == 0 || key[4 + n] || k < 0 || k >= (i32)(FM_ROWS / CA_PER_PROP))
        return 0;
    r->r0 = (u16)((u16)k * CA_PER_PROP);
    r->r1 = (u16)(r->r0 + CA_PER_PROP - 1);
    return 1;
}

void ca_rule_key(char *key, int kind, u16 no)
{
    gus_fmt(key, CA_CHART_KEY, "%s%u", kind_word(kind), (unsigned)no);
}

/* ================= all of them ================= */

static void tests_free(CaRules *t)
{
    u16 i;

    for (i = 0; i < t->n; i++) {
        ca_test_free(t->rule[i].test);
        t->rule[i].test = NULL;
    }
    t->n = 0;
}

void ca_rules_free(CaBook *b)
{
    CaRules *t = b->rules;

    if (t == NULL)
        return;
    b->rules = NULL;
    tests_free(t);
    mem_pfree(t->rule);
    fm_eval_free(t->eval);
    mem_pfree(t);
}

void ca_rules_set(CaBook *b, u8 sheet, const char *key, const char *value)
{
    CaSheet *s = ca_sheet(b, sheet);
    u16 no;

    if (s != NULL && strcmp(key, "protect") == 0)
        s->prot = value != NULL;
    if (ca_rule_kind(key, &no) < 0)
        return;
    if (b->rules == NULL)
        b->rules = mem_pcalloc(sizeof(CaRules));
    if (b->rules != NULL)
        b->rules->good = 0;
}

static int by_number(const void *a, const void *b)
{
    const CaRule *x = a, *y = b;

    if (x->kind != y->kind)
        return x->kind < y->kind ? -1 : 1;
    return x->no < y->no ? -1 : x->no > y->no;
}

/* Reads them again. 0: no memory. */
static int build(CaBook *b, CaRules *t)
{
    const CaProp *p;
    char buf[40];
    CaRule *q;
    FmRange r;
    u16 no, cap;
    int kind;

    tests_free(t);
    t->has = t->wide = 0;
    for (p = b->props; p != NULL; p = p->next) {
        kind = p->sheet == CA_BOOK ? -1 : ca_rule_kind(p->key, &no);
        if (kind < 0 || t->n == CA_RULES ||
            !ca_word(p->value, "range", buf, sizeof buf) ||
            ca_range_parse(b, buf, p->sheet, &r) != GE_OK ||
            r.sheet != p->sheet)
            continue;
        if (t->n == t->cap) {
            cap = (u16)GUS_MIN(t->cap ? t->cap * 2 : 16, CA_RULES);
            q = mem_palloc((u16)(cap * sizeof(CaRule)));
            if (q == NULL) {
                tests_free(t);
                return 0;
            }
            if (t->n)
                memcpy(q, t->rule, (u16)(t->n * sizeof(CaRule)));
            mem_pfree(t->rule);
            t->rule = q;
            t->cap = cap;
        }
        q = &t->rule[t->n++];
        q->r = r;
        q->kind = (u8)kind;
        q->no = no;
        q->text = p->value;
        q->test = NULL;
        t->has |= (u8)(1 << kind);
        if (kind == CR_COND) {
            (void)ca_word(p->value, "op", buf, sizeof buf);
            if (strcmp(buf, "top") == 0 || strcmp(buf, "bottom") == 0 ||
                strcmp(buf, "formula") == 0 ||
                (ca_word(p->value, "a", buf, sizeof buf), buf[0] == '=') ||
                (ca_word(p->value, "b", buf, sizeof buf), buf[0] == '='))
                t->wide = 1;
        }
    }
    if (t->n > 1)
        gus_sort(t->rule, t->n, sizeof(CaRule), by_number);
    t->good = 1;
    return 1;
}

CaRules *ca_rules(CaBook *b)
{
    CaRules *t = b->rules;

    if (t == NULL || (!t->good && !build(b, t)))
        return NULL;
    return t->n ? t : NULL;
}

void ca_rules_values(CaBook *b)
{
    CaRules *t = b->rules;
    u16 i;

    if (t != NULL && t->wide)
        for (i = 0; i < t->n; i++)
            if (t->rule[i].test != NULL)
                t->rule[i].test->known = 0;
}

CaRule *ca_rule_next(CaBook *b, int kind, u8 sheet, const CaRule *after)
{
    CaRules *t = ca_rules(b);
    u16 i;

    if (t == NULL || !(t->has & 1 << kind))
        return NULL;
    for (i = after != NULL ? (u16)(after - t->rule + 1) : 0; i < t->n; i++)
        if (t->rule[i].kind == kind && t->rule[i].r.sheet == sheet)
            return &t->rule[i];
    return NULL;
}

/* The same by the number, for loops that change them. */
static CaRule *next_no(CaBook *b, int kind, u8 sheet, u16 no)
{
    CaRule *q = NULL;

    while ((q = ca_rule_next(b, kind, sheet, q)) != NULL)
        if (q->no > no)
            break;
    return q;
}

static int inside(const FmRange *r, const FmCell *c)
{
    return c->sheet == r->sheet && c->row >= r->r0 && c->row <= r->r1 &&
        c->col >= r->c0 && c->col <= r->c1;
}

CaRule *ca_rule_at(CaBook *b, int kind, const FmCell *at)
{
    CaRule *q = NULL, *last = NULL;

    while ((q = ca_rule_next(b, kind, at->sheet, q)) != NULL)
        if (inside(&q->r, at))
            last = q;
    return last;
}

u16 ca_rule_new(CaBook *b, int kind, u8 sheet)
{
    char key[CA_CHART_KEY];
    CaRule *q = NULL;
    u16 no = 0;

    if (b->grants != NULL) {
        ca_rule_key(key, kind, 0);
        key[strlen(key) - 1] = 0;       /* without the number */
        return ca_grant_take(b, key);
    }
    while ((q = ca_rule_next(b, kind, sheet, q)) != NULL)
        no = GUS_MAX(no, q->no);
    do
        ca_rule_key(key, kind, ++no);
    while (ca_prop(b, sheet, key) != NULL);     /* one that is not understood */
    return no;
}

void ca_rule_put(CaEdit *e, int kind, u8 sheet, u16 no, const char *text)
{
    char key[CA_CHART_KEY];

    if (no > 9999) {
        if (e->rc == GE_OK)
            e->rc = no == CA_NO_NUMBER ? CA_RC_NO_NUMBER : GE_TOOBIG;
        return;
    }
    ca_rule_key(key, kind, no);
    ca_set_prop(e, sheet, key, text);
}

/* ================= moving along ================= */

/* A sheet had another name when formulas were written. */
static CaSheet *renamed;
static const char *name_was;

/* The formula `val`, written for the cell *at, after the adjustment (NULL:
 * there is none). 0: it is the same, or cannot be. */
static int formula_after(CaBook *b, const FmCell *at, char *val, u16 size,
                         const FmAdjust *a)
{
    u8 *const code = ca_room->edit_code2;
    char *const src = ca_room->edit_src;
    char now[FM_NAME_MAX + 1];
    FmCell to = *at;
    u16 len;
    int rc;

    if (val[0] != '=')
        return 0;
    if (renamed != NULL) {
        strcpy(now, renamed->name);
        strcpy(renamed->name, name_was);
    }
    rc = fm_compile(&b->host, at, val, code, &len, NULL);
    if (renamed != NULL)
        strcpy(renamed->name, now);
    if (rc != GE_OK ||
        (a != NULL && fm_code_adjust(code, len, &to, a) == FM_ADJ_GONE) ||
        fm_source(&b->host, &to, code, len, src) != GE_OK ||
        strcmp(src, val) == 0 || strlen(src) >= size)
        return 0;
    strcpy(val, src);
    return 1;
}

/* The text of a rule with another range. a: its formulas change, too, or
 * NULL. GE_OK, or an error. */
static int rewrite(CaBook *b, const CaRule *q, const FmRange *r,
                   const FmAdjust *a, char *buf, char *val, int *same)
{
    const char *text = q->text;
    char key[16], range[24];
    FmCell at;
    int rc;

    *same = ca_range_same(&q->r, r);
    (void)ca_range_text(b, r, 0, 0, range, sizeof range);
    at.sheet = q->r.sheet;
    at.row = q->r.r0;
    at.col = q->r.c0;
    buf[0] = 0;
    while ((rc = ch_next(&text, key, sizeof key, val, CA_PROP_MAX)) == 1) {
        if (strcmp(key, "range") == 0)
            strcpy(val, range);
        else if ((a != NULL || renamed != NULL) && (strcmp(key, "a") == 0 ||
                               strcmp(key, "b") == 0 ||
                               strcmp(key, "list") == 0) &&
                 formula_after(b, &at, val, CA_ARG_MAX, a))
            *same = 0;
        rc = ch_put(buf, CA_PROP_MAX, key, val);
        if (rc != GE_OK)
            break;
    }
    return rc;
}

/* Two buffers for rewrite(); 0: e->rc is set. */
static int buffers(CaEdit *e, char **buf, char **val)
{
    *buf = mem_palloc(CA_PROP_MAX);
    *val = mem_palloc(CA_PROP_MAX);
    if (*buf == NULL || *val == NULL)
        e->rc = GE_NOMEM;
    return e->rc == GE_OK;
}

void ca_rule_move(CaEdit *e, const CaRule *q, const FmRange *r)
{
    char *buf, *val;
    int same;

    if (e->rc != GE_OK)
        return;
    if (buffers(e, &buf, &val)) {
        e->rc = rewrite(e->b, q, r, NULL, buf, val, &same);
        if (e->rc == GE_OK && !same)
            ca_rule_put(e, q->kind, q->r.sheet, q->no, buf);
    }
    mem_pfree(buf);
    mem_pfree(val);
}

void ca_rules_adjust(CaEdit *e, const FmAdjust *a)
{
    CaBook *b = e->b;
    char *buf, *val;
    CaRule *q;
    FmRange r;
    u16 no;
    u8 sheet;
    const u8 force = e->force;
    int kind, same, rc;

    if (e->rc != GE_OK || ca_rules(b) == NULL)
        return;
    e->force = 1;
    if (buffers(e, &buf, &val))
        for (sheet = 0; sheet < CA_SHEETS; sheet++)
            for (kind = 0; b->sheet[sheet] != NULL && kind < CR_KINDS;
                 kind++) {
                if (a != NULL && a->kind == FM_ADJ_MOVE && kind != CR_VALID &&
                    kind != CR_COND)
                    continue;           /* notes: ca_notes_move */
                for (no = 0; e->rc == GE_OK &&
                         (q = next_no(b, kind, sheet, no)) != NULL; ) {
                    no = q->no;
                    r = q->r;
                    rc = a != NULL && r.sheet == a->area.sheet ? fm_range_adjust(&r, a)
                                                  : FM_ADJ_SAME;
                    if (rc == FM_ADJ_GONE)
                        ca_rule_put(e, kind, sheet, no, NULL);
                    else if (rewrite(b, q, &r, a, buf, val, &same) == GE_OK &&
                             !same)
                        ca_rule_put(e, kind, sheet, no, buf);
                }
            }
    mem_pfree(buf);
    mem_pfree(val);
    e->force = force;
}

void ca_rules_renamed(CaEdit *e, u8 id, const char *was)
{
    CaSheet *s = ca_sheet(e->b, id);

    if (strcmp(s->name, was) == 0)
        return;
    renamed = s;
    name_was = was;
    ca_rules_adjust(e, NULL);
    renamed = NULL;
}

/* ================= notes ================= */

void ca_notes_move(CaEdit *e, const FmRange *from, const FmCell *to)
{
    CaBook *b = e->b;
    char *buf, *val;
    CaRule *q;
    FmRange r, dest;
    FmCell at;
    u16 no;
    int same;

    if (e->rc != GE_OK || ca_rules(b) == NULL)
        return;
    ca_range_set(&dest, to->sheet, to->row, to->col,
                 (u16)(to->row + from->r1 - from->r0),
                 (u16)(to->col + from->c1 - from->c0));
    for (no = 0; e->rc == GE_OK &&
             (q = next_no(b, CR_NOTE, to->sheet, no)) != NULL; ) {
        no = q->no;
        at.sheet = q->r.sheet;
        at.row = q->r.r0;
        at.col = q->r.c0;
        if (inside(&dest, &at) && !inside(from, &at))
            ca_rule_put(e, CR_NOTE, to->sheet, no, NULL);
    }
    if (buffers(e, &buf, &val))
        for (no = 0; e->rc == GE_OK &&
                 (q = next_no(b, CR_NOTE, from->sheet, no)) != NULL; ) {
            no = q->no;
            at.sheet = q->r.sheet;
            at.row = q->r.r0;
            at.col = q->r.c0;
            if (!inside(from, &at))
                continue;
            ca_range_set(&r, to->sheet, (u16)(at.row - from->r0 + to->row),
                         (u16)(at.col - from->c0 + to->col),
                         (u16)(at.row - from->r0 + to->row),
                         (u16)(at.col - from->c0 + to->col));
            if (rewrite(b, q, &r, NULL, buf, val, &same) != GE_OK)
                continue;
            if (to->sheet == from->sheet) {
                ca_rule_put(e, CR_NOTE, to->sheet, no, buf);
            } else {
                ca_rule_put(e, CR_NOTE, from->sheet, no, NULL);
                ca_rule_put(e, CR_NOTE, to->sheet,
                            ca_rule_new(b, CR_NOTE, to->sheet), buf);
            }
        }
    mem_pfree(buf);
    mem_pfree(val);
}

void ca_notes_permute(CaEdit *e, const FmRange *area, const u16 *perm, u16 n)
{
    CaBook *b = e->b;
    char *buf, *val;
    CaRule *q;
    FmRange r;
    u16 no, i;
    int same;

    if (e->rc != GE_OK || ca_rule_next(b, CR_NOTE, area->sheet, NULL) == NULL)
        return;
    if (buffers(e, &buf, &val))
        for (no = 0; e->rc == GE_OK &&
                 (q = next_no(b, CR_NOTE, area->sheet, no)) != NULL; ) {
            no = q->no;
            r = q->r;
            if (r.r0 < area->r0 || r.r0 - area->r0 >= n || r.c0 < area->c0 ||
                r.c0 > area->c1)
                continue;
            for (i = 0; i < n && perm[i] != r.r0 - area->r0; i++)
                ;
            r.r0 = r.r1 = (u16)(area->r0 + i);
            if (i < n && rewrite(b, q, &r, NULL, buf, val, &same) == GE_OK &&
                !same)
                ca_rule_put(e, CR_NOTE, area->sheet, no, buf);
        }
    mem_pfree(buf);
    mem_pfree(val);
}

void ca_note_set(CaEdit *e, const FmCell *at, const char *text)
{
    CaRule *q = ca_rule_at(e->b, CR_NOTE, at);
    const u16 no = q != NULL ? q->no : ca_rule_new(e->b, CR_NOTE, at->sheet);
    char range[24], who[40], when[24], day[12], hm[8];
    char *buf;
    FmRange r;
    GusDate d;
    u32 now = os_time();
    int rc;

    if (text == NULL || text[0] == 0) {
        if (q != NULL)
            ca_rule_put(e, CR_NOTE, at->sheet, no, NULL);
        return;
    }
    buf = mem_palloc(CA_PROP_MAX);
    if (buf == NULL) {
        e->rc = GE_NOMEM;
        return;
    }
    ca_range_set(&r, at->sheet, at->row, at->col, at->row, at->col);
    (void)ca_range_text(e->b, &r, 0, 0, range, sizeof range);
    /* As comments in Write are signed. */
    gus_strlcpy(who, app_setting("user.name", ""), sizeof who);
    if (who[0] == 0 && os_user_name(who, sizeof who) != GE_OK)
        who[0] = 0;
    gus_date_from_time(now + (u32)os_tz_offset(now), &d);
    gus_fmt_date(day, &d);
    gus_fmt_hm(hm, &d);
    gus_fmt(when, sizeof when, "%s %s", day, hm);
    buf[0] = 0;
    rc = ch_put(buf, CA_PROP_MAX, "range", range);
    if (rc == GE_OK)
        rc = ch_put(buf, CA_PROP_MAX, "by", who);
    if (rc == GE_OK)
        rc = ch_put(buf, CA_PROP_MAX, "on", when);
    if (rc == GE_OK)
        rc = ch_put(buf, CA_PROP_MAX, "text", text);
    if (rc == GE_OK)
        ca_rule_put(e, CR_NOTE, at->sheet, no, buf);
    else
        e->rc = rc;
    mem_pfree(buf);
}

/* ================= protection =================
 * It keeps from changes by mistake, not from people: the file is text, and
 * anybody can take the line out. */

static u8 bits_at(CaBook *b, const FmCell *at)
{
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell c;

    (void)ca_st_value(&s->st, at->row, at->col, &c);
    return ca_look_get(b, ca_look_at(s, at->col, c.look))->bits;
}

int ca_locked(CaBook *b, const FmCell *at)
{
    const CaSheet *s = ca_sheet(b, at->sheet);

    return s != NULL && s->prot && !(bits_at(b, at) & CL_UNLOCKED);
}

int ca_secret(CaBook *b, const FmCell *at)
{
    const CaSheet *s = ca_sheet(b, at->sheet);

    return s != NULL && s->prot && (bits_at(b, at) & CL_HIDDEN);
}

static void hash_text(const char *password, char *buf)
{
    const u16 n = (u16)strlen(password);
    u32 a = gus_crc32(0x475553UL, (const u8 *)password, n);
    u32 b = gus_crc32(a, (const u8 *)password, n);

    gus_fmt(buf, 20, "%08lx%08lx", (unsigned long)a, (unsigned long)b);
}

void ca_protect_text(char *buf, const char *password)
{
    strcpy(buf, "on");
    if (password != NULL && password[0]) {
        strcat(buf, " hash=");
        hash_text(password, buf + strlen(buf));
    }
}

int ca_protect_opens(const char *prop, const char *password)
{
    const char *p = gus_strstr(prop, "hash=", 0);
    char buf[20];

    if (p == NULL)
        return 1;
    hash_text(password, buf);
    return strncmp(p + 5, buf, 16) == 0;
}
