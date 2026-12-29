/* t_recview.c -- views against a plain oracle: random changes with sorts and
 * filters at work, two views at once, undo. */
#include "t_rec.h"

#ifdef GUS_HOST
#define ROUNDS 1500
#define RECORDS 300
#else
#define ROUNDS 150
#define RECORDS 60
#endif

static Doc *doc;
static RecSet *set;

static u16 told[2];             /* rows that a window would have */
static RecNo shown[2][RECORDS * 2 + 40];

static void refill(RecView *v, int w, u16 from)
{
    for (; from < rec_view_count(v); from++)
        shown[w][from] = rec_view_at(v, from);
    told[w] = rec_view_count(v);
}

/* A window that repaints just what it is told. */
static void on_change(void *ctx, RecView *v, int what, u16 row)
{
    int w = *(int *)ctx;

    if (what == REC_CH_ROW)
        CHECK(shown[w][row] == rec_view_at(v, row));
    else
        refill(v, w, (u16)(what == REC_CH_FROM ? row : 0));
}

static char ta[40], tb[40];

/* As texts are sorted: as they are stored, in small letters. */
static int text_cmp(const char *a, const char *b)
{
    static u8 x[2][80];
    u16 i;

    memset(x, 0, sizeof x);
    rec_encode(a, 1, x[0], 79);
    rec_encode(b, 1, x[1], 79);
    for (i = 0; x[0][i] && gus_tolower(x[0][i]) == gus_tolower(x[1][i]); i++)
        ;
    return gus_tolower(x[0][i]) - gus_tolower(x[1][i]);
}

/* Compares two records the slow way. */
static int slow_cmp(const RecSort *o, RecNo a, RecNo b)
{
    int i, c = 0, f;
    i32 x, y;

    for (i = 0; i < o->n && c == 0; i++) {
        f = o->field[i];
        rec_get(set, a, f, ta, sizeof ta);
        rec_get(set, b, f, tb, sizeof tb);
        if (!ta[0] || !tb[0]) {
            c = (ta[0] == 0) - (tb[0] == 0);
            continue;
        }
        if (rec_field_info(set, f)->type == REC_T_TEXT) {
            c = text_cmp(ta, tb);
        } else {
            rec_get_num(set, a, f, &x);
            rec_get_num(set, b, f, &y);
            c = x < y ? -1 : x > y;
        }
        if (o->desc >> i & 1)
            c = -c;
    }
    return c ? c : rec_id(set, a) < rec_id(set, b) ? -1 : 1;
}

static int slow_pass(const RecFilter *f, RecNo no)
{
    int i, ok, k;
    const RecTest *t;
    i32 v;

    for (i = 0; i < f->n; i++) {
        t = &f->test[i];
        ok = 0;
        switch (t->op & ~REC_NOT) {
        case REC_HAS:
            for (k = 0; k < rec_field_count(set) && !ok; k++)
                if (t->field == REC_ANY || t->field == k) {
                    rec_get(set, no, k, ta, sizeof ta);
                    ok = gus_strstr(ta, t->text, 1) != NULL;
                }
            break;
        case REC_RANGE:
            ok = rec_get_num(set, no, t->field, &v) && v >= t->lo &&
                v <= t->hi;
            break;
        case REC_BEGINS:
            rec_get(set, no, t->field, ta, sizeof ta);
            ok = gus_strnicmp(ta, t->text, (u16)strlen(t->text)) == 0;
            break;
        case REC_EMPTY:
            ok = rec_get(set, no, t->field, ta, sizeof ta) == 0;
            break;
        }
        if ((t->op & REC_NOT) != 0 ? ok : !ok)
            return 0;
    }
    return 1;
}

/* The rows are those that pass, all of them, in order; what the window was
 * told is right. */
static void check_view(RecView *v, int w)
{
    u16 n = 0, i, rows = rec_view_count(v), bad = 0;
    const RecFilter *f = rec_view_filtered(v);
    RecNo no;

    for (no = REC_NONE; (no = rec_next(set, no)) != REC_NONE; )
        n = (u16)(n + slow_pass(f, no));
    CHECK_EQ(rows, n);
    CHECK_EQ(told[w], n);
    for (i = 0; i < rows; i++) {
        no = rec_view_at(v, i);
        bad += !slow_pass(f, no) || shown[w][i] != no;
        if (i > 0)
            bad += slow_cmp(rec_view_order(v), rec_view_at(v, (u16)(i - 1)),
                            no) >= 0;
    }
    CHECK_EQ(bad, 0);
}

static void random_text(char *s, u16 max)
{
    static const char some[] = "aAbBeEnNrs \\\t";
    u16 n = tr_rand((u16)(max + 1));

    while (n-- > 0)
        *s++ = some[tr_rand(sizeof some - 1)];
    *s = 0;
}

static void change(void)
{
    char text[24];
    u32 id = 1 + tr_rand((u16)set->next);
    RecNo no = rec_find(set, id);
    int what = (int)tr_rand(10);

    if (rec_count(set) < RECORDS && (what < 4 || no == REC_NONE)) {
        random_text(text, 12);
        tr_add(doc, text, tr_rand(2) ? "ann" : "", (i32)tr_rand(9) - 4, 0);
    } else if (no == REC_NONE) {
        doc_undo(doc);
    } else if (what < 6) {
        CHECK_EQ(rec_delete(doc, id, 0), GE_OK);
    } else if (what < 8) {
        random_text(text, 20);
        CHECK_EQ(rec_set(doc, id, F_NAME, text, 0), GE_OK);
    } else if (what < 9) {
        rec_num_text(REC_T_DATE, "", (i32)tr_rand(50), text, sizeof text);
        CHECK_EQ(rec_set(doc, id, F_BORN, text, 0), GE_OK);
    } else {
        doc_undo(doc);
        if (tr_rand(2))
            doc_redo(doc);
    }
}

static void random_sort(RecSort *o)
{
    int i;

    memset(o, 0, sizeof *o);
    if (tr_rand(2)) {
        /* Orders to come back to, and one that the order of the file, name
         * and given, helps with. */
        i = (int)tr_rand(3);
        if (i > 0)
            o->field[o->n++] = (u8)(i == 1 ? F_BORN : F_SIZE);
        o->field[o->n++] = F_NAME;
        o->field[o->n++] = F_GIVEN;
        o->desc = (u8)(i == 2);
        return;
    }
    o->n = (u8)tr_rand(4);
    for (i = 0; i < o->n; i++)
        o->field[i] = (u8)tr_rand(F_BORN + 1);
    o->desc = (u8)(tr_rand(8) & ((1 << o->n) - 1));
}

static void random_filter(RecFilter *f)
{
    char text[4];
    RecTest *t;

    memset(f, 0, sizeof *f);
    if (tr_rand(4) == 0)
        return;
    gus_strlcpy(text, tr_rand(2) ? "an" : "b", sizeof text);
    rec_filter_add(f, tr_rand(5) ? REC_HAS : REC_HAS | REC_NOT,
                   tr_rand(2) ? REC_ANY : F_NAME, text);
    if (tr_rand(3) == 0) {
        t = rec_filter_add(f, REC_RANGE, F_SIZE, NULL);
        t->lo = -2;
        t->hi = 2;
    }
    if (tr_rand(5) == 0)
        rec_filter_add(f, REC_EMPTY | (tr_rand(2) ? REC_NOT : 0), F_BORN, "");
}

static void test_random(void)
{
    static int which[2] = { 0, 1 };
    RecView *v[2];
    RecSort o;
    RecFilter f;
    u16 i;
    int w;

    CHECK_EQ(doc_open(&doc, &tr_type, NULL, DOC_CREATE, NULL), GE_OK);
    set = rec_of(doc);
    for (w = 0; w < 2; w++) {
        CHECK_EQ(rec_view_new(&v[w], set, NULL), GE_OK);
        rec_view_notify(v[w], on_change, &which[w]);
        refill(v[w], w, 0);
    }
    for (i = 0; i < ROUNDS; i++) {
        change();
        w = (int)tr_rand(2);
        if (tr_rand(12) == 0) {
            random_sort(&o);
            CHECK_EQ(rec_view_sort(v[w], &o), GE_OK);
        }
        if (tr_rand(12) == 0) {
            random_filter(&f);
            CHECK_EQ(rec_view_filter(v[w], &f), GE_OK);
        }
        if (tr_rand(2))
            rec_view_slice(v[tr_rand(2)], 0);
        if (tr_rand(8) == 0)
            for (w = 0; w < 2; w++) {
                rec_view_finish(v[w]);
                check_view(v[w], w);
            }
    }
    CHECK(rec_count(set) > RECORDS / 4);
    CHECK_EQ(mem_locks(), 0);
    rec_view_free(v[0]);
    rec_view_free(v[1]);
    doc_discard(doc);
    CHECK_EQ(mem_used(), 0);
}

static RecView *few(void)
{
    static const char *const name[] = { "Beta", "alpha", "", "Alps", "gamma",
                                        "beta" };
    RecView *v;
    u16 i;

    CHECK_EQ(doc_open(&doc, &tr_type, NULL, DOC_CREATE, NULL), GE_OK);
    set = rec_of(doc);
    for (i = 0; i < GUS_COUNT(name); i++)
        tr_add(doc, name[i], "x", (i32)i, 0);
    CHECK_EQ(rec_view_new(&v, set, NULL), GE_OK);
    return v;
}

/* Text that grows finds a part of what it found before. */
static void test_typing(void)
{
    static const char word[] = "beta";
    static const u8 want[] = { 5, 2, 2, 2 };
    RecView *v = few();
    RecFilter f;
    char text[8];
    u16 i;

    CHECK_EQ(rec_view_count(v), 0);
    CHECK(rec_view_busy(v));
    rec_view_finish(v);
    CHECK_EQ(rec_view_count(v), 6);
    for (i = 1; i <= 4; i++) {
        memset(&f, 0, sizeof f);
        gus_strlcpy(text, word, (u16)(i + 1));
        /* "b" is only in the betas; the first letter looks for "a" */
        rec_filter_add(&f, REC_HAS, REC_ANY, i == 1 ? "a" : text);
        CHECK_EQ(rec_view_filter(v, &f), GE_OK);
        rec_view_finish(v);
        CHECK_EQ(rec_view_count(v), want[i - 1]);
    }
    CHECK_EQ(rec_id(set, rec_view_at(v, 0)), 1);
    CHECK_EQ(rec_view_row(v, rec_find(set, 6)), 1);
    CHECK_EQ(rec_view_row(v, rec_find(set, 2)), REC_NONE);
    CHECK_EQ(rec_view_filter(v, NULL), GE_OK);
    CHECK_EQ(rec_view_count(v), 6);
    rec_view_free(v);
    doc_discard(doc);
}

static void test_seek(void)
{
    RecView *v = few();
    RecSort o;

    rec_view_finish(v);
    CHECK_EQ(rec_view_seek(v, "al"), 0);
    CHECK_EQ(rec_view_seek(v, "ALPS"), 1);
    CHECK_EQ(rec_view_seek(v, "b"), 2);
    CHECK_EQ(rec_view_seek(v, "g"), 4);
    CHECK_EQ(rec_view_seek(v, "c"), REC_NONE);
    CHECK_EQ(rec_view_seek(v, "z"), REC_NONE);
    memset(&o, 0, sizeof o);
    o.n = 1;
    o.desc = 1;
    CHECK_EQ(rec_view_sort(v, &o), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_seek(v, "g"), 0);
    CHECK_EQ(rec_view_seek(v, "b"), 1);
    CHECK_EQ(rec_view_seek(v, "a"), 3);
    o.field[0] = F_SIZE;
    CHECK_EQ(rec_view_sort(v, &o), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_seek(v, "1"), REC_NONE);
    /* Downwards 5 4 3 2 1 0. */
    CHECK_EQ(rec_view_from(v, "3"), 2);
    CHECK_EQ(rec_view_from(v, "9"), 0);
    CHECK_EQ(rec_view_from(v, "-1"), 6);
    CHECK_EQ(rec_view_from(v, "x"), REC_NONE);
    CHECK_EQ(rec_id(set, rec_view_at(v, 0)), 6);
    rec_view_free(v);
    doc_discard(doc);
}

static void test_tags(void)
{
    char buf[40];

    rec_view_free(few());
    CHECK_EQ(rec_set(doc, 1, F_CAT, "work,home", 0), GE_OK);
    CHECK_EQ(rec_set(doc, 2, F_CAT, "Home,club", 0), GE_OK);
    CHECK_EQ(rec_set(doc, 4, F_CAT, "homes", 0), GE_OK);
    CHECK_EQ(rec_tags(set, F_CAT, buf, sizeof buf), 4);
    CHECK_STR(buf, "club\nhome\nhomes\nwork");
    CHECK_EQ(rec_tags(set, F_CAT, buf, 12), 2);
    doc_discard(doc);
}

/* A list from some value on: the same rows as looking through all finds. */
static void test_from(void)
{
    static const char *const word[] = { "a", "B", "bet", "beta", "gb", "zz" };
    RecView *v = few();
    RecSort o;
    char buf[20], num[12];
    u16 i, want, row;
    i32 x;

    for (i = 0; i < 60; i++) {
        gus_fmt(buf, sizeof buf, "%c%u", 'a' + tr_rand(26),
                (unsigned)tr_rand(50));
        tr_add(doc, buf, "y", (i32)tr_rand(40) - 5, 0);
    }
    CHECK_EQ(rec_set(doc, 9, F_SIZE, "", 0), GE_OK);
    CHECK_EQ(rec_view_from(v, "x"), 0);         /* it has no order */
    memset(&o, 0, sizeof o);
    o.n = 1;
    CHECK_EQ(rec_view_sort(v, &o), GE_OK);
    rec_view_finish(v);
    for (i = 0; i < GUS_COUNT(word); i++) {
        for (want = 0; want < rec_view_count(v); want++) {
            rec_get(set, rec_view_at(v, want), F_NAME, buf, sizeof buf);
            if (buf[0] == 0 || gus_stricmp(buf, word[i]) >= 0)
                break;
        }
        CHECK_EQ(rec_view_from(v, word[i]), want);
    }
    CHECK_EQ(rec_view_from(v, ""), 0);
    o.field[0] = F_SIZE;
    for (o.desc = 0; o.desc < 2; o.desc++) {
        CHECK_EQ(rec_view_sort(v, &o), GE_OK);
        rec_view_finish(v);
        for (i = 0; i < 45; i++) {
            gus_itoa((i32)i - 7, num);
            for (want = 0; want < rec_view_count(v); want++)
                if (!rec_get_num(set, rec_view_at(v, want), F_SIZE, &x) ||
                    (o.desc ? x <= (i32)i - 7 : x >= (i32)i - 7))
                    break;
            row = rec_view_from(v, num);
            CHECK_EQ(row, want);
        }
    }
    rec_view_free(v);
    doc_discard(doc);
}

int main(void)
{
    mem_init(120000UL, 60000UL, 0);
    GT_RUN(test_random);
    GT_RUN(test_typing);
    GT_RUN(test_seek);
    GT_RUN(test_from);
    GT_RUN(test_tags);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
