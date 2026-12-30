/* catest.c -- conditions on cells: for filters, conditional formats and the
 * checks of entries. See ca_rule.h; the words are in docs/formats/gc.md. */
#include "ca_rule.h"

#define shown_buf (ca_room->rule_text)
#define arg_buf (ca_room->rule_arg)
#define TOP_MAX 100

/* ================= words ================= */

/* In the order of CT_*, CV_* and of the colours. One string each: a table of
 * pointers would stay in the memory of a PC. */
static const char op_words[] = "any eq ne lt le gt ge between outside has "
    "hasnot begins blank filled top bottom error formula ";
static const char valid_words[] =
    "any list whole number date length formula ";
static const char color_words[] = "- red green yellow blue magenta cyan white "
    "on-red on-green on-yellow on-blue on-magenta on-cyan on-white ";

static const char *word_no(const char *words, int i)
{
    static char buf[12];
    u16 n;

    for (; i > 0 && *words; words++)
        i -= *words == ' ';
    for (n = 0; words[n] && words[n] != ' '; n++)
        buf[n] = words[n];
    buf[n] = 0;
    return buf;
}

static int word_find(const char *words, const char *w)
{
    const u16 n = (u16)strlen(w);
    int i;

    for (i = 0; *words && n > 0; i++) {
        if (strncmp(words, w, n) == 0 && words[n] == ' ')
            return i;
        while (*words++ != ' ')
            ;
    }
    return 0;
}

const char *ca_op_word(int op)
{
    return word_no(op_words, op);
}

int ca_op_find(const char *word)
{
    return word_find(op_words, word);
}

int ca_op_args(int op)
{
    return op == CT_NONE || op == CT_BLANK || op == CT_FILLED ||
        op == CT_ERROR ? 0 : op == CT_BETWEEN || op == CT_OUTSIDE ? 2 : 1;
}

const char *ca_valid_word(int kind)
{
    return word_no(valid_words, kind);
}

int ca_valid_find(const char *word)
{
    return word_find(valid_words, word);
}

const char *ca_color_word(int i)
{
    return i == 0 ? "" : word_no(color_words, i);
}

u8 ca_flags_parse(const char *style, const char *color)
{
    u8 f = 0;

    if (gus_strstr(style, "bold", 0) != NULL)
        f |= CF_BOLD;
    if (gus_strstr(style, "underline", 0) != NULL)
        f |= CF_UNDER;
    if (gus_strstr(style, "dim", 0) != NULL)
        f |= CF_DIM;
    if (gus_strstr(style, "reverse", 0) != NULL)
        f |= CF_REVERSE;
    return (u8)(f | word_find(color_words, color) << CF_COLOR_AT);
}

/* ================= making one ================= */

static int number(const FmVal *v)
{
    return v->type == FMV_INT || v->type == FMV_NUM;
}

static int arg_make(CaBook *b, CaArg *a, const FmCell *at)
{
    const char *fmt;
    int kind;

    if (a->text[0] == '=') {
        if (fm_compile(&b->host, at, a->text, ca_room->rule_code, &a->clen,
                       NULL) != GE_OK)
            return GE_FORMAT;
        a->code = mem_palloc(a->clen);
        if (a->code == NULL)
            return GE_NOMEM;
        memcpy(a->code, ca_room->rule_code, a->clen);
        return GE_OK;
    }
    kind = fm_entry(&b->host, a->text, &a->v, &fmt);
    if (kind == FM_ENT_TEXT || kind == FM_ENT_FORMULA) {
        a->v.type = FMV_TEXT;
        a->v.u.t = a->text;
        a->v.len = (u16)strlen(a->text);
    } else if (kind == FM_ENT_EMPTY) {
        a->v.type = FMV_EMPTY;
    }
    return GE_OK;
}

int ca_test_make(CaBook *b, CaTest **out, const FmRange *r, const char *text)
{
    CaTest *t = mem_pcalloc(sizeof *t);
    char word[40], color[12];
    FmCell at;
    int rc;

    *out = NULL;
    if (t == NULL)
        return GE_NOMEM;
    t->r = *r;
    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    (void)ca_word(text, "color", color, sizeof color);
    (void)ca_word(text, "style", word, sizeof word);
    t->flags = ca_flags_parse(word, color);
    (void)ca_word(text, "op", word, sizeof word);
    t->op = (u8)ca_op_find(word);
    (void)ca_word(text, "a", t->a.text, sizeof t->a.text);
    (void)ca_word(text, "b", t->b.text, sizeof t->b.text);
    rc = arg_make(b, &t->a, &at);
    if (rc == GE_OK)
        rc = arg_make(b, &t->b, &at);
    if (rc != GE_OK) {
        ca_test_free(t);
        return rc;
    }
    *out = t;
    return GE_OK;
}

void ca_test_free(CaTest *t)
{
    if (t == NULL)
        return;
    mem_pfree(t->a.code);
    mem_pfree(t->b.code);
    mem_pfree(t);
}

CaTest *ca_rule_test(CaBook *b, CaRule *r)
{
    if (r->test == NULL)
        (void)ca_test_make(b, &r->test, &r->r, r->text);
    return r->test;
}

/* ================= comparing ================= */

/* What to compare with, in *v; a text is in arg_buf. 0: there is no value. */
static int arg_get(CaBook *b, const CaArg *a, const FmCell *at, FmVal *v)
{
    CaRules *t = b->rules;
    const FmVal *got = &a->v;

    if (a->code != NULL) {
        if (t == NULL) {
            t = b->rules = mem_pcalloc(sizeof *t);
            if (t == NULL)
                return 0;
        }
        if (t->eval == NULL)
            t->eval = fm_eval_new(&b->host);
        if (t->eval == NULL)
            return 0;
        got = fm_eval_now(t->eval, at, a->code, a->clen);
    }
    *v = *got;
    if (a->code == NULL) {
        strcpy(arg_buf, a->text);
    } else if (v->type == FMV_TEXT) {
        memcpy(arg_buf, got->u.t, got->len);
        arg_buf[got->len] = 0;
    } else {
        (void)fm_format(got, "", 0, arg_buf, FM_TEXT_MAX + 1, NULL);
    }
    return v->type != FMV_ERR;
}

/* Compares a cell's value with an argument: 0 if they cannot be. */
static int compare(CaBook *b, const CaArg *a, const FmCell *at,
                   const FmVal *v, const char *shown, int *d)
{
    FmVal w;
    FmNum x, y;

    if (!arg_get(b, a, at, &w))
        return 0;
    if (number(v) && (number(&w) || w.type == FMV_EMPTY)) {
        fm_val_num(v, &x);
        fm_val_num(&w, &y);
        *d = fm_cmp15(&x, &y);
        return w.type != FMV_EMPTY;
    }
    *d = gus_stricmp(shown, arg_buf);
    return v->type == w.type || *d == 0;
}

/* The last value that is among the n largest (smallest) of t->r. */
static void find_limit(CaBook *b, CaTest *t)
{
    CaSheet *s = ca_sheet(b, t->r.sheet);
    FmNum *best = mem_palloc((u16)(TOP_MAX * sizeof(FmNum))), x;
    const int sign = t->op == CT_TOP ? 1 : -1;
    FmCell at;
    FmVal v;
    CaCell c;
    i32 want = 0;
    u16 n = 0, i;
    u8 flags;

    t->known = 2;                       /* nothing passes */
    if (best == NULL)
        return;
    at.sheet = t->r.sheet;
    at.row = t->r.r0;
    at.col = t->r.c0;
    if (arg_get(b, &t->a, &at, &v) && number(&v)) {
        fm_val_num(&v, &x);
        (void)fm_to_i32(&x, &want);
    }
    want = GUS_MIN(want, TOP_MAX);
    while (want > 0 && at.row <= t->r.r1 &&
           ca_st_next(&s->st, &t->r, &at, CA_FILLED, &flags)) {
        (void)ca_st_value(&s->st, at.row, at.col, &c);
        if (number(&c.v)) {
            fm_val_num(&c.v, &x);
            for (i = n; i > 0 && fm_cmp(&x, &best[i - 1]) * sign > 0; i--)
                if (i < (u16)want)
                    best[i] = best[i - 1];
            if (i < (u16)want) {
                best[i] = x;
                n = (u16)GUS_MIN(n + 1, (u16)want);
            }
        }
        if (at.col < t->r.c1) {
            at.col++;
        } else {
            at.col = t->r.c0;
            at.row++;
        }
    }
    if (n > 0) {
        t->limit = best[n - 1];
        t->known = 1;
    }
    mem_pfree(best);
}

int ca_test_value(CaBook *b, CaTest *t, const FmCell *at, const FmVal *v,
                  const char *shown)
{
    FmVal w;
    FmNum x;
    int d = 0, ok, blank = v->type == FMV_EMPTY ||
        (v->type == FMV_TEXT && shown[0] == 0);

    switch (t->op) {
    case CT_NONE:
        return 1;
    case CT_BLANK:
        return blank;
    case CT_FILLED:
        return !blank;
    case CT_ERROR:
        return v->type == FMV_ERR;
    case CT_FORMULA:
        if (!arg_get(b, &t->a, at, &w))
            return 0;
        fm_val_num(&w, &x);
        return w.type != FMV_TEXT && x.hi != 0;
    case CT_HAS:
    case CT_HASNOT:
        ok = arg_get(b, &t->a, at, &w) &&
            gus_strstr(shown, arg_buf, 1) != NULL;
        return ok == (t->op == CT_HAS);
    case CT_BEGINS:
        return arg_get(b, &t->a, at, &w) &&
            gus_strnicmp(shown, arg_buf, (u16)strlen(arg_buf)) == 0;
    case CT_TOP:
    case CT_BOTTOM:
        if (t->known == 0)
            find_limit(b, t);
        if (t->known != 1 || !number(v))
            return 0;
        fm_val_num(v, &x);
        d = fm_cmp(&x, &t->limit);
        return t->op == CT_TOP ? d >= 0 : d <= 0;
    case CT_EQ:
        return compare(b, &t->a, at, v, shown, &d) && d == 0;
    case CT_NE:
        return !(compare(b, &t->a, at, v, shown, &d) && d == 0);
    }
    if (blank || !compare(b, &t->a, at, v, shown, &d))
        return 0;
    switch (t->op) {
    case CT_LT:
        return d < 0;
    case CT_LE:
        return d <= 0;
    case CT_GT:
        return d > 0;
    case CT_GE:
        return d >= 0;
    }
    /* between, outside */
    ok = d >= 0;
    if (!compare(b, &t->b, at, v, shown, &d))
        return 0;
    return (ok && d <= 0) == (t->op == CT_BETWEEN);
}

/* The value of a cell; what it shows is in shown_buf. */
static void value_of(CaBook *b, const FmCell *at, FmVal *v)
{
    CaSheet *s = ca_sheet(b, at->sheet);
    CaCell c;

    (void)ca_st_value(&s->st, at->row, at->col, &c);
    (void)ca_show(b, s, at->col, &c, 0, shown_buf, FM_TEXT_MAX + 1, NULL);
    *v = c.v;
}

int ca_test(CaBook *b, CaTest *t, const FmCell *at)
{
    FmVal v;

    value_of(b, at, &v);
    return ca_test_value(b, t, at, &v, shown_buf);
}

u8 ca_cond_flags(CaBook *b, const FmCell *at)
{
    CaRule *q = NULL;
    CaTest *t;
    FmVal v;
    u8 f = 0;
    int have = 0;

    while ((q = ca_rule_next(b, CR_COND, at->sheet, q)) != NULL) {
        if (at->row < q->r.r0 || at->row > q->r.r1 || at->col < q->r.c0 ||
            at->col > q->r.c1 || (t = ca_rule_test(b, q)) == NULL)
            continue;
        if (!have) {
            value_of(b, at, &v);
            have = 1;
        }
        if (!ca_test_value(b, t, at, &v, shown_buf))
            continue;
        f |= (u8)(t->flags & ~CF_COLOR);
        if (!(f & CF_COLOR))            /* the first one decides */
            f |= (u8)(t->flags & CF_COLOR);
    }
    return f;
}

/* ================= checks of entries ================= */

int ca_valid_item(CaBook *b, const CaRule *r, u16 i, char *buf, u16 size)
{
    char *list = mem_palloc(CA_PROP_MAX);
    CaSheet *s;
    const char *p;
    FmRange from;
    FmCell at;
    CaCell c;
    u16 n;
    u8 flags;
    int ok = 0;

    buf[0] = 0;
    if (list == NULL)
        return 0;
    (void)ca_word(r->text, "list", list, CA_PROP_MAX);
    if (list[0] == '=') {               /* cells */
        if (ca_range_parse(b, list + 1, r->r.sheet, &from) == GE_OK) {
            s = ca_sheet(b, from.sheet);
            at.sheet = from.sheet;
            at.row = from.r0;
            at.col = from.c0;
            while (at.row <= from.r1 && (ok = ca_st_next(&s->st, &from, &at,
                                             CA_FILLED, &flags)) && i > 0) {
                i--;
                ok = 0;
                if (at.col < from.c1) {
                    at.col++;
                } else {
                    at.col = from.c0;
                    at.row++;
                }
            }
            if (ok) {
                (void)ca_st_value(&s->st, at.row, at.col, &c);
                (void)ca_show(b, s, at.col, &c, 0, buf, size, NULL);
            }
        }
    } else if (list[0]) {
        for (p = list; i > 0 && *p; p++)
            i = (u16)(i - (*p == ';'));
        if (i == 0) {
            while (*p == ' ')
                p++;
            for (n = 0; p[n] && p[n] != ';'; n++)
                ;
            gus_strlcpy(buf, p, (u16)GUS_MIN(n + 1U, size));
            ok = 1;
        }
    }
    mem_pfree(list);
    return ok;
}

static int listed(CaBook *b, const CaRule *r, const FmVal *v,
                  const char *shown)
{
    char item[80];
    const char *fmt;
    FmVal w;
    FmNum x, y;
    u16 i;

    for (i = 0; ca_valid_item(b, r, i, item, sizeof item); i++) {
        if (gus_stricmp(item, shown) == 0)
            return 1;
        if (number(v) && fm_entry(&b->host, item, &w, &fmt) == FM_ENT_VALUE &&
            number(&w)) {
            fm_val_num(v, &x);
            fm_val_num(&w, &y);
            if (fm_cmp15(&x, &y) == 0)
                return 1;
        }
    }
    return 0;
}

int ca_valid(CaBook *b, CaRule *r, const FmCell *at, const FmVal *v,
             const char *shown)
{
    char word[12];
    CaTest *t = ca_rule_test(b, r);
    FmVal n;
    int kind;

    if (v->type == FMV_EMPTY || (v->type == FMV_TEXT && shown[0] == 0)) {
        (void)ca_word(r->text, "blank", word, sizeof word);
        return strcmp(word, "no") != 0;
    }
    (void)ca_word(r->text, "kind", word, sizeof word);
    kind = ca_valid_find(word);
    if (kind == CV_LIST)
        return listed(b, r, v, shown);
    if (((kind == CV_NUMBER || kind == CV_DATE) && !number(v)) ||
        (kind == CV_WHOLE && v->type != FMV_INT))
        return 0;
    if (t == NULL)
        return 1;
    if (kind == CV_LENGTH) {
        memset(&n, 0, sizeof n);
        n.type = FMV_INT;
        n.u.i = (i32)strlen(shown);
        return ca_test_value(b, t, at, &n, "");
    }
    return ca_test_value(b, t, at, v, shown);
}

int ca_valid_cell(CaBook *b, CaRule *r, const FmCell *at)
{
    FmVal v;

    value_of(b, at, &v);
    return ca_valid(b, r, at, &v, shown_buf);
}

int ca_valid_text(CaBook *b, CaRule *r, const FmCell *at, const char *text)
{
    CaRules *t = b->rules;
    const char *fmt;
    char *own = NULL;
    FmVal v;
    u16 len;
    int ok;

    if (fm_entry(&b->host, text, &v, &fmt) == FM_ENT_FORMULA) {
        if (t->eval == NULL)
            t->eval = fm_eval_new(&b->host);
        if (t->eval == NULL || fm_compile(&b->host, at, text,
                                          ca_room->rule_code, &len,
                                          NULL) != GE_OK)
            return 1;                   /* not for this to say */
        v = *fm_eval_now(t->eval, at, ca_room->rule_code, len);
        if (v.type == FMV_TEXT) {
            memcpy(shown_buf, v.u.t, v.len);
            shown_buf[v.len] = 0;
        } else {
            (void)fm_format(&v, "", 0, shown_buf, FM_TEXT_MAX + 1, NULL);
        }
    } else {
        if (v.type == FMV_TEXT)
            text = v.u.t;               /* without the ' before it */
        gus_strlcpy(shown_buf, text, FM_TEXT_MAX + 1);
    }
    /* The condition has its own formulas, and they use these buffers. */
    own = mem_palloc((u16)(strlen(shown_buf) + 1));
    if (own == NULL)
        return 1;
    strcpy(own, shown_buf);
    if (v.type == FMV_TEXT) {
        v.u.t = own;
        v.len = (u16)strlen(own);
    }
    t->as = &v;
    t->as_at = *at;
    ok = ca_valid(b, r, at, &v, own);
    t->as = NULL;
    mem_pfree(own);
    return ok;
}
