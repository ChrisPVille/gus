/* t_recop.c -- operations on record sets: undo and redo, crash recovery,
 * fields that are added, limits. */
#include "t_rec.h"
#include "doc_int.h"

#ifdef GUS_HOST
#define CHANGES 3000
#else
#define CHANGES 400
#endif

static Doc *open_doc(const char *path, DocOpenInfo *info)
{
    Doc *d = NULL;

    CHECK_EQ(rec_open(&d, &tr_type, path, DOC_CREATE, info), GE_OK);
    return d;
}

static void test_edit(void)
{
    static char first[2000], last[2000];
    Doc *d = open_doc(NULL, NULL);
    RecSet *s = rec_of(d);
    RecDraft *r;
    u32 a, b, c;
    int steps = 0;

    gus_strlcpy(first, tr_text(s, 0), sizeof first);
    a = tr_add(d, "Bell", "Bob", 3, 0);
    b = tr_add(d, "Adams", "Ann", 5, 0);
    CHECK_EQ(a, 1);
    CHECK_EQ(b, 2);
    CHECK_EQ(rec_set(d, a, F_NOTE, "x\ny\tz\\", 0), GE_OK);
    CHECK_STR(tr_field(s, a, F_NOTE), "x\ny\tz\\");
    CHECK_EQ(rec_set(d, a, F_GIVEN, "two\nlines", 0), GE_OK);
    CHECK_STR(tr_field(s, a, F_GIVEN), "two lines");
    CHECK_EQ(rec_set_num(d, a, F_KIND, 1, 0), GE_OK);
    CHECK_STR(tr_field(s, a, F_KIND), "normal");
    CHECK_EQ(rec_set(d, 99, F_NAME, "x", 0), GE_NOTFOUND);
    CHECK_EQ(rec_set(d, a, 50, "x", 0), GE_RANGE);
    CHECK_EQ(rec_prop_set(d, "title", "Things", 0), GE_OK);
    CHECK_EQ(rec_prop_set(d, "sort", "size", 0), GE_RANGE);
    /* A draft changes the fields that differ, in one step. */
    CHECK_EQ(rec_draft_new(&r, s, rec_find(s, b)), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_CAT, "p,q"), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_SIZE, ""), GE_OK);
    CHECK_EQ(rec_draft_commit(d, r, 0, NULL), GE_OK);
    CHECK_STR(tr_field(s, b, F_CAT), "p,q");
    CHECK_STR(tr_field(s, b, F_SIZE), "");
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_STR(tr_field(s, b, F_CAT), "");
    CHECK_STR(tr_field(s, b, F_SIZE), "5");
    CHECK_EQ(doc_redo(d), GE_OK);
    rec_draft_as_new(r);
    CHECK_EQ(rec_draft_commit(d, r, 0, &c), GE_OK);
    rec_draft_free(r);
    CHECK_EQ(c, 3);
    CHECK_STR(tr_field(s, c, F_CAT), "p,q");
    CHECK_EQ(rec_delete(d, a, 0), GE_OK);
    CHECK_EQ(rec_find(s, a), REC_NONE);
    CHECK_EQ(rec_field_add(d, "shoe int:4 Shoe size", 0), GE_OK);
    CHECK_EQ(rec_field_add(d, "shoe text Again", 0), GE_EXISTS);
    CHECK_EQ(rec_set(d, b, rec_field(s, "shoe"), "44", 0), GE_OK);
    CHECK_EQ(rec_field_change(d, F_KIND, "kind choice(a|b) K", 0), GE_OK);
    CHECK_EQ(rec_field_change(d, F_KIND, "sort choice(a|b) K", 0), GE_RANGE);
    gus_strlcpy(last, tr_text(s, 0), sizeof last);
    /* All the way back and forth. Ids that were used stay used. */
    while (doc_undo(d) == GE_OK)
        steps++;
    CHECK_EQ(steps, 12);
    CHECK_EQ(s->next, 4);
    s->next = 1;
    CHECK_STR(tr_text(s, 0), first);
    while (doc_redo(d) == GE_OK)
        steps--;
    CHECK_EQ(steps, 0);
    CHECK_STR(tr_text(s, 0), last);
    doc_discard(d);
    CHECK_EQ(mem_used(), 0);
}

static void test_crash(void)
{
    static char text[2000];
    DocOpenInfo info;
    Doc *d = open_doc("a.grf", &info);
    u32 a = tr_add(d, "One", "", 1, 0);

    CHECK_EQ(doc_save(d), GE_OK);
    tr_add(d, "Two", "", 2, 0);
    CHECK_EQ(rec_set(d, a, F_NAME, "Uno", 0), GE_OK);
    CHECK_EQ(rec_field_add(d, "hue text Hue", 0), GE_OK);
    CHECK_EQ(rec_set(d, a, F_NOTE + 1, "red", 0), GE_OK);
    CHECK_EQ(rec_delete(d, 2, 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_doc("a.grf", &info);
    CHECK(info.recovered && !info.journal_dropped);
    CHECK_STR(tr_field(rec_of(d), a, F_NAME), "Uno");
    CHECK_STR(tr_field(rec_of(d), a, F_NOTE + 1), "red");
    CHECK_STR(tr_field(rec_of(d), 2, F_NAME), "Two");
    CHECK_EQ(tr_add(d, "Three", "", 3, 0), 3);
    CHECK_EQ(doc_save(d), GE_OK);
    gus_strlcpy(text, tr_text(rec_of(d), 0), sizeof text);
    doc_close(d);
    d = open_doc("a.grf", &info);
    CHECK(!info.recovered);
    CHECK_STR(tr_text(rec_of(d), 0), text);
    doc_close(d);
}

/* The journal was written by a version that had the fields in another
 * order. */
static int old_load(void **m, IoRd *r)
{
    return rec_type_load(m, r, "%schema toy\n%field size int S\n"
                         "%field hue text H\n%field name text N");
}

static void test_other_fields(void)
{
    static const DocType old = { "toy", "grf", tr_create, old_load,
                                 REC_TYPE_REST };
    DocOpenInfo info;
    Doc *d;

    tr_write("o.grf", "%gus rec 1\n%schema toy\n@1\n");
    CHECK_EQ(rec_open(&d, &old, "o.grf", 0, NULL), GE_OK);
    CHECK_EQ(rec_set(d, 1, 0, "5", 0), GE_OK);
    CHECK_EQ(rec_set(d, 1, 1, "red", 0), GE_OK);
    CHECK_EQ(rec_set(d, 1, 2, "Ann", 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    d = open_doc("o.grf", &info);
    CHECK(info.recovered);
    CHECK_STR(tr_field(rec_of(d), 1, rec_field(rec_of(d), "name")), "Ann");
    CHECK_STR(tr_field(rec_of(d), 1, rec_field(rec_of(d), "size")), "5");
    CHECK_STR(tr_field(rec_of(d), 1, rec_field(rec_of(d), "hue")), "red");
    doc_discard(d);
}

/* Operations that make no sense do nothing. */
static void test_bad_ops(void)
{
    static const char good[] = "S\1\0\3abc\2xy";
    u8 op[40], out[80];
    Doc *d = open_doc(NULL, NULL);
    u16 i, n;
    int rc;

    tr_add(d, "abc", "", 1, 0);
    for (i = 0; i < 3000; i++) {
        memcpy(op, good, sizeof good - 1);
        n = (u16)(1 + tr_rand(sizeof good - 1));
        op[tr_rand(n)] = (u8)tr_rand(256);
        op[tr_rand(n)] = (u8)"ADsSpPfF\1\2"[tr_rand(10)];
        rc = rec_type_apply(rec_of(d), op, n);
        if (rc == GE_OK)
            (void)rec_type_invert(op, n, out, sizeof out, &n);
        if (rec_count(rec_of(d)) == 0)
            tr_add(d, "abc", "", 1, 0);
    }
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_locks(), 0);
    doc_discard(d);
    CHECK_EQ(mem_used(), 0);
}

/* Many changes in little space: holes are used again. */
static void test_space(void)
{
    static char text[1200];
    Doc *d = open_doc(NULL, NULL);
    RecSet *s = rec_of(d);
    static u16 len[20];
    u32 used = 0;
    u16 i, k, n = 0, bad = 0;

    for (i = 0; i < 20; i++)
        tr_add(d, "n", "", (i32)i, DOC_NOUNDO);
    for (i = 0; i < CHANGES; i++) {
        k = tr_rand(20);
        len[k] = tr_rand(sizeof text);
        memset(text, 'a' + k, len[k]);
        text[len[k]] = 0;
        CHECK_EQ(rec_set(d, k + 1UL, F_NOTE, text, DOC_NOUNDO), GE_OK);
        if (i == CHANGES / 2)
            used = mem_used();
    }
    CHECK(mem_used() < used + 24000);
    for (k = 0; k < 20; k++) {
        n = rec_get(s, rec_find(s, k + 1UL), F_NOTE, text, sizeof text);
        bad += n != len[k] || (n > 0 && (text[0] != 'a' + k ||
                                         text[n - 1] != 'a' + k));
        rec_get(s, rec_find(s, k + 1UL), F_SIZE, text, sizeof text);
        bad += text[0] == 0;
    }
    CHECK_EQ(bad, 0);
    /* Limits. */
    CHECK_EQ(mem_check(), GE_OK);
    doc_discard(d);
}

static void test_limits(void)
{
    char *big = (char *)mem_palloc(REC_TEXT_MAX + 2);
    Doc *d = open_doc(NULL, NULL);
    u32 id = tr_add(d, "n", "", 1, 0);

    memset(big, 'x', REC_TEXT_MAX + 1);
    big[REC_TEXT_MAX + 1] = 0;
    CHECK_EQ(rec_set(d, id, F_NOTE, big, 0), GE_TOOBIG);
    big[REC_TEXT_MAX] = 0;
    CHECK_EQ(rec_set(d, id, F_NOTE, big, 0), GE_OK);
    CHECK_EQ(rec_set(d, id, F_GIVEN, big, 0), GE_OK);
    CHECK_EQ(rec_set(d, id, F_NAME, big, 0), GE_TOOBIG);
    CHECK_STR(tr_field(rec_of(d), id, F_NAME), "n");
    big[0] = 'y';
    CHECK_EQ(rec_set(d, id, F_NOTE, big, 0), GE_OK);
    CHECK_EQ(rec_delete(d, id, 0), GE_OK);
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(rec_get(rec_of(d), rec_find(rec_of(d), id), F_NOTE, big, 9),
             REC_TEXT_MAX);
    CHECK_STR(big, "yxxxxxxx");
    mem_pfree(big);
    doc_discard(d);
}

int main(void)
{
    mem_init(120000UL, 60000UL, 0);
    GT_RUN(test_edit);
    GT_RUN(test_crash);
    GT_RUN(test_other_fields);
    GT_RUN(test_bad_ops);
    GT_RUN(test_space);
    GT_RUN(test_limits);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
