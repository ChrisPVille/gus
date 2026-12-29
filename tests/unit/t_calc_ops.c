/* t_calc_ops.c -- changes to a workbook: references follow, undo brings
 * everything back, and what is calculated piece by piece is what calculating
 * all of it gives. */
#define TC_RANDOM 1
#include "t_calc.h"
#include "ca_ui.h"

#ifdef GUS_HOST
#define RANDOM_OPS 2500
#else
#define RANDOM_OPS 60
#endif

static CaEdit ed;

static void t_entry(void)
{
    CaEdit e;
    FmCell at;
    FmError err;

    tc_new();
    tc_type("A1", "12");
    tc_type("A2", "19.99");
    tc_type("A3", "Total");
    tc_type("A4", "=a1*a2");
    tc_type("A5", "$1,250.50");
    tc_type("A6", "2026-12-29");
    tc_type("A7", "'=text");
    tc_type("A8", "=SUM(A1:A2)&\" x\"");
    tc_calc();
    CHECK_STR(tc_val("A4"), "239.88");
    CHECK_STR(tc_src("A4"), "=A1*A2");
    CHECK_STR(tc_val("A5"), "$1,250.50");
    CHECK_STR(tc_src("A5"), "1250.5");
    CHECK_STR(tc_val("A6"), "2026-12-29");
    CHECK_STR(tc_src("A6"), "2026-12-29");
    CHECK_STR(tc_val("A7"), "=text");
    CHECK_STR(tc_src("A7"), "'=text");
    CHECK_STR(tc_val("A8"), "31.99 x");
    /* a wrong formula changes nothing */
    tc_at("A4", &at);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_type(&e, &at, "=A1*(2+", &err), GE_FORMAT);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_src("A4"), "=A1*A2");
    /* only what depends on a cell is stale after a change */
    tc_type("A1", "2");
    CHECK(ca_calc_pending(tc_b));
    tc_calc();
    CHECK(!ca_calc_pending(tc_b));
    CHECK_STR(tc_val("A4"), "39.98");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A4"), "239.88");
    CHECK_STR(tc_val("A8"), "31.99 x");
    tc_close();
}

static void shift(const char *where, int cols, int del, u16 n)
{
    FmCell at;

    tc_at(where, &at);
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, at.sheet, cols, del, cols ? at.col : at.row, n);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
}

static void t_rows(void)
{
    FmRange r;
    u32 before;

    tc_new();
    tc_type("A1", "1");
    tc_type("A2", "2");
    tc_type("A3", "3");
    tc_type("A4", "4");
    tc_type("A5", "=SUM(A1:A4)");
    tc_type("B5", "=A2");
    tc_type("B6", "=$A$4+A3");
    tc_type("C6", "=ROW()");
    tc_type("B7", "=SUM(A1:A8192)-A5");
    tc_type("C1", "=SUM(B5:B8192)");
    ca_begin(&ed, tc_doc);
    tc_range("A2:A3", &r);
    ca_set_name(&ed, 0, "mid", &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("D1", "=SUM(mid)");
    tc_calc();
    CHECK_STR(tc_val("C6"), "6");
    CHECK_STR(tc_val("D1"), "5");
    before = tc_sum(tc_b, TC_VALUES);

    shift("A3", 0, 0, 2);
    CHECK_STR(tc_src("A7"), "=SUM(A1:A6)");
    CHECK_STR(tc_src("B8"), "=$A$6+A5");
    CHECK_STR(tc_val("C8"), "8");
    CHECK_STR(tc_val("A7"), "10");
    CHECK_STR(tc_src("C1"), "=SUM(B7:B8192)");
    CHECK_EQ(ca_name(tc_b, 0)->r.r1, 4);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);

    shift("A2", 0, 1, 1);
    CHECK_STR(tc_src("A4"), "=SUM(A1:A3)");
    CHECK_STR(tc_val("A4"), "8");
    CHECK_STR(tc_src("B4"), "=#REF!");
    CHECK_STR(tc_val("B4"), "#REF!");
    CHECK_STR(tc_src("B5"), "=$A$3+A2");
    CHECK_STR(tc_val("D1"), "3");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    CHECK_EQ(doc_redo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_src("B4"), "=#REF!");
    CHECK_STR(tc_val("A4"), "8");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();

    /* the whole of a name, and columns */
    shift("A2", 0, 1, 2);
    CHECK(!ca_name(tc_b, 0)->set);
    CHECK_STR(tc_val("D1"), "#NAME?");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    shift("A1", 1, 0, 3);
    CHECK_STR(tc_src("D5"), "=SUM(D1:D4)");
    CHECK_STR(tc_src("E6"), "=$D$4+D3");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    shift("A1", 1, 1, 1);
    CHECK_STR(tc_src("A6"), "=#REF!+#REF!");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    CHECK(!doc_modified(tc_doc) || doc_can_undo(tc_doc));

    /* cells may not fall off the sheet */
    tc_type("A8192", "x");
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 0, 0, 0, 3, 1);
    CHECK_EQ(ca_end(&ed), GE_TOOBIG);
    CHECK_STR(tc_val("A8192"), "x");
    CHECK_STR(tc_src("A5"), "=SUM(A1:A4)");
    tc_close();
}

static void fill(const char *name, int right)
{
    FmRange r;

    tc_range(name, &r);
    ca_begin(&ed, tc_doc);
    ca_fill(&ed, &r, right);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

static void move(const char *from, const char *to)
{
    FmRange r;
    FmCell at;

    tc_range(from, &r);
    tc_at(to, &at);
    ca_begin(&ed, tc_doc);
    ca_move(&ed, &r, &at);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
}

static void t_copies(void)
{
    u32 before;

    tc_new();
    tc_type("A1", "1");
    tc_type("B1", "=A1+$A$1");
    fill("A1:B4", 0);
    CHECK_STR(tc_src("B4"), "=A4+$A$1");
    tc_type("C1", "=B1");
    fill("C1:F1", 1);
    CHECK_STR(tc_src("F1"), "=E1");
    tc_type("H1", "=SUM(A1:B4)");
    tc_type("H2", "=A2");
    tc_type("H3", "=SUM(A1:B9)");
    tc_calc();
    CHECK_STR(tc_val("H1"), "12");
    before = tc_sum(tc_b, TC_VALUES);
    /* over itself, one down */
    move("A1:B4", "A2");
    CHECK_STR(tc_src("A1"), "");
    CHECK_STR(tc_src("B5"), "=A5+$A$2");
    CHECK_STR(tc_src("H1"), "=SUM(A2:B5)");
    CHECK_STR(tc_src("H2"), "=A3");
    CHECK_STR(tc_src("H3"), "=SUM(A1:B9)");
    CHECK_STR(tc_val("H1"), "12");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    /* and up and to the left */
    move("B2:H4", "A1");
    CHECK_STR(tc_src("G1"), "=A2");      /* not moved: it stays */
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    tc_close();
}

static void t_sheets(void)
{
    u32 before;
    CaCol col;
    FmRange r;

    tc_new();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "My Data", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("'My Data'!B2", "5");
    tc_type("A1", "='My Data'!B2*2");
    tc_type("A2", "=late+1");
    tc_calc();
    CHECK_STR(tc_val("A1"), "10");
    CHECK_STR(tc_val("A2"), "#NAME?");
    ca_begin(&ed, tc_doc);
    tc_range("'My Data'!B2", &r);
    ca_set_name(&ed, 0, "Late", &r);
    ca_set_prop(&ed, 1, "freeze", "1 0");
    memset(&col, 0, sizeof col);
    col.width = 20;
    ca_col(&ed, 1, 3, &col);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A2"), "6");
    CHECK_STR(tc_src("A2"), "=Late+1");
    before = tc_sum(tc_b, TC_VALUES);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Data", 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(tc_src("Sheet1!A1"), "=Data!B2*2");
    CHECK_EQ(tc_b->order[0], 1);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, NULL, -1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
    CHECK_EQ(tc_b->nsheets, 1);
    CHECK_STR(tc_src("A1"), "=#REF!*2");
    CHECK_STR(tc_val("A2"), "#NAME?");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    CHECK_STR(tc_val("A2"), "6");
    tc_close();
}

static void t_formats(void)
{
    FmRange r;
    FmCell at;
    CaCell c;
    u32 before;

    tc_new();
    tc_type("B2", "1234.5");
    before = tc_sum(tc_b, 0);
    ca_begin(&ed, tc_doc);
    tc_range("B1:B8192", &r);
    ca_format(&ed, &r, "#,##0.00", CL_BOLD, CL_BOLD);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(tc_val("B2"), "1,234.50");
    CHECK_EQ((long)tc_b->sheet[0]->st.cells, 1);    /* the column has it */
    /* one cell back to the plain look */
    ca_begin(&ed, tc_doc);
    tc_range("B2", &r);
    ca_format(&ed, &r, "", CL_BOLD, 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(tc_val("B2"), "1234.5");
    tc_at("B2", &at);
    (void)ca_st_value(&tc_b->sheet[0]->st, at.row, at.col, &c);
    CHECK_EQ(ca_look_get(tc_b, c.look)->bits, 0);
    ca_begin(&ed, tc_doc);
    tc_range("A1:C3", &r);
    ca_format(&ed, &r, NULL, CL_ALIGN, FM_ALIGN_CENTER);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_EQ((long)tc_b->sheet[0]->st.cells, 9);
    while (doc_can_undo(tc_doc) && tc_b->sheet[0]->st.cells != 1)
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK(tc_sum(tc_b, 0) == before);
    /* what is not known in a style stays */
    CHECK(ca_look(tc_b, "0.0\tsparkle bold\tmore\tand more", 30) > 0);
    c.look = (u16)ca_look_with(tc_b, (u16)ca_look(tc_b,
        "0.0\tsparkle bold\tmore\tand more", 30), "0", CL_ALIGN | CL_BOLD, 2);
    {
        char buf[CA_LOOK_MAX];

        ca_look_text(tc_b, c.look, buf);
        CHECK_STR(buf, "0\tright sparkle\tmore\tand more");
    }
    tc_close();
}

/* ---- random changes ---- */

static void where(FmRange *r, u16 rows, u16 cols)
{
    u16 r0 = tc_rnd(rows), c0 = tc_rnd(cols);

    ca_range_set(r, tc_b->order[tc_rnd(tc_b->nsheets)], r0, c0,
                 (u16)(r0 + tc_rnd(5)), (u16)(c0 + tc_rnd(3)));
}

static void random_text(char *buf, u16 size)
{
    static const char *const forms[] = {
        "=%s%u+1", "=SUM(%s%u:%s%u)", "=$%s$%u*2", "=IF(%s%u>3,%s%u,7)",
        "=MAX(%s$%u:$%s%u)", "=Two!%s%u", "=ROW()+COLUMNS(%s%u:%s%u)",
        "=COUNT(%s1:%s8192)"
    };
    char a[3], b[3];
    u16 k = tc_rnd(14);

    fm_col_name(tc_rnd(8), a);
    fm_col_name(tc_rnd(8), b);
    if (k < 7)
        gus_fmt(buf, size, forms[k], a, 1 + tc_rnd(20), b, 1 + tc_rnd(20));
    else if (k == 7)
        gus_fmt(buf, size, forms[k], a, b);
    else if (k == 8)
        gus_strlcpy(buf, "text", size);
    else if (k == 9)
        buf[0] = 0;
    else
        gus_fmt(buf, size, "%u.%u", tc_rnd(100), tc_rnd(4));
}

/* One change, made of whatever. */
static int change(void)
{
    char text[64];
    FmRange r;
    FmCell at;
    CaCol col;
    u16 perm[8], i;

    where(&r, 20, 8);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    ca_begin(&ed, tc_doc);
    switch (tc_rnd(20)) {
    case 0:
        ca_shift(&ed, r.sheet, 0, 0, r.r0, (u16)(1 + tc_rnd(3)));
        break;
    case 1:
        ca_shift(&ed, r.sheet, 0, 1, r.r0, (u16)(1 + tc_rnd(3)));
        break;
    case 2:
        ca_shift(&ed, r.sheet, 1, 0, r.c0, 1);
        break;
    case 3:
        ca_shift(&ed, r.sheet, 1, 1, r.c0, 1);
        break;
    case 4:
        at.row = tc_rnd(20);
        at.col = (u8)tc_rnd(8);
        if (tc_rnd(3) == 0)
            at.sheet = tc_b->order[tc_rnd(tc_b->nsheets)];
        ca_move(&ed, &r, &at);
        break;
    case 5:
        ca_fill(&ed, &r, tc_rnd(2));
        break;
    case 6:
        ca_clear(&ed, &r, 1 + tc_rnd(3));
        break;
    case 7:
        r.r1 = (u16)(r.r0 + 7);
        for (i = 0; i < 8; i++)
            perm[i] = (u16)((i * 3 + 5) % 8);
        ca_permute(&ed, &r, perm, 8);
        break;
    case 8:
        ca_format(&ed, &r, tc_rnd(2) ? "0.00" : NULL, CL_BOLD,
                  (u8)(tc_rnd(2) * CL_BOLD));
        break;
    case 9:
        memset(&col, 0, sizeof col);
        col.width = (u8)tc_rnd(30);
        ca_col(&ed, r.sheet, r.c0, &col);
        break;
    case 10:
        ca_set_name(&ed, 0, "rate", tc_rnd(3) ? &r : NULL);
        break;
    default:
        for (i = 1 + tc_rnd(4); i > 0; i--) {
            random_text(text, sizeof text);
            at.row = tc_rnd(20);
            at.col = (u8)tc_rnd(8);
            (void)ca_type(&ed, &at, text, NULL);
        }
        break;
    }
    return ca_end(&ed);
}

static void t_random(void)
{
    static u32 sums[24];
    CaBook *c;
    u16 i, k, n;
    int rc, changed;

    tc_new();
    tc_seed = 99;
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    ca_set_name(&ed, 0, "rate", NULL);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("H20", "=rate*2");
    for (i = 0; i < RANDOM_OPS / 24 && gt_fails < 10; i++) {
        tc_calc();
        n = 0;
        sums[0] = tc_sum(tc_b, 0);
        for (k = 1; k < 24; k++) {
            u32 rev = doc_revision(tc_doc);

            rc = change();
            CHECK(rc == GE_OK || rc == GE_RANGE || rc == GE_TOOBIG);
            changed = rc == GE_OK && doc_revision(tc_doc) != rev;
            /* a little work, so that edits meet recalculations under way */
            if (tc_rnd(2))
                (void)ca_calc_some(tc_b, tc_rnd(12));
            if (changed)
                sums[++n] = tc_sum(tc_b, 0);
            else
                CHECK(tc_sum(tc_b, 0) == sums[n]);
        }
        tc_calc();
        CHECK(!ca_calc_pending(tc_b));
        /* the oracle: the same workbook read again and calculated anew */
        c = tc_copy(tc_b, i & 1);
        if (!c)
            break;
        CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
        ca_calc_all(c);
        while (ca_calc_slice(c, os_ticks(), 1000))
            ;
        CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
        ca_book_free(c);
        /* back and forth */
        for (k = n; k > 0; k--) {
            CHECK_EQ(doc_undo(tc_doc), GE_OK);
            if (tc_sum(tc_b, 0) != sums[k - 1]) {
                CHECK(!"undo brings back what was there");
                break;
            }
            if (k % 5 == 0)
                (void)ca_calc_some(tc_b, tc_rnd(12));
        }
        for (k = 1; k <= n; k++) {
            CHECK_EQ(doc_redo(tc_doc), GE_OK);
            CHECK(tc_sum(tc_b, 0) == sums[k]);
        }
        tc_calc();
        c = tc_copy(tc_b, 0);
        if (!c)
            break;
        ca_calc_all(c);
        while (ca_calc_slice(c, os_ticks(), 1000))
            ;
        CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
        ca_book_free(c);
    }
    tc_close();
}

/* Crash recovery: a journal replayed over the saved file gives what was. */
static void t_recover(void)
{
    DocOpenInfo info;
    u32 before;
    int i;

    (void)os_remove("r.gc");
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "r.gc", DOC_CREATE, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
    tc_seed = 7;
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("C3", "=SUM(A1:B9)");
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    for (i = 0; i < 40; i++)
        (void)change();
    tc_calc();
    before = tc_sum(tc_b, TC_VALUES);
    CHECK_EQ(doc_flush(tc_doc), GE_OK);
    doc_close(tc_doc);              /* not saved: the journal stays */
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "r.gc", 0, &info), GE_OK);
    CHECK(info.recovered);
    CHECK(info.recovered_ops > 20);
    tc_b = doc_model(tc_doc);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    doc_close(tc_doc);
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "r.gc", 0, &info), GE_OK);
    CHECK(!info.recovered);
    tc_b = doc_model(tc_doc);
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    tc_close();
}

/* Memory runs out in the middle of a large change: all of it is taken back. */
static void t_nomem(void)
{
    MemH fill_[60];
    FmRange r;
    u32 before;
    int n = 0, rc;

    tc_new();
    tc_type("A1", "=B1&\"some longer text to need more memory\"");
    tc_type("B1", "2");
    tc_calc();
    before = tc_sum(tc_b, TC_VALUES);
    while (n < 60 && mem_avail() > 60000UL &&
           (fill_[n] = mem_alloc(8000)) != 0)
        n++;
    tc_range("A1:L4000", &r);
    ca_begin(&ed, tc_doc);
    ca_fill(&ed, &r, 0);
    rc = ca_end(&ed);
    CHECK_EQ(rc, GE_NOMEM);
    tc_calc();
    CHECK(tc_sum(tc_b, TC_VALUES) == before);
    while (n > 0)
        mem_free(fill_[--n]);
    tc_close();
}

/* Sorting: rows change places, their formulas with them; refused if one would
 * then refer to a row above the sheet, wherever it stands in the range. */
static void t_sort(void)
{
    CaSort how;
    FmRange r;
    u32 before;

    tc_new();
    tc_type("A1", "3");
    tc_type("A2", "1");
    tc_type("A3", "2");
    tc_type("B1", "c");
    tc_type("B2", "a");
    tc_type("B3", "b");
    tc_type("C1", "=A1*10");
    tc_type("C2", "=A2*10");
    tc_type("C3", "=A3*10");
    tc_type("D3", "=A2");               /* not in the range */
    tc_calc();
    memset(&how, 0, sizeof how);
    how.keys = 1;
    tc_range("A1:C3", &r);
    before = tc_sum(tc_b, TC_VALUES);
    CHECK_EQ(ca_sort(tc_doc, &r, &how), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A1"), "1");
    CHECK_STR(tc_val("B1"), "a");
    CHECK_STR(tc_src("C1"), "=A1*10");
    CHECK_STR(tc_val("C1"), "10");
    CHECK_STR(tc_val("C3"), "30");
    CHECK_STR(tc_src("D3"), "=A2");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_EQ(tc_sum(tc_b, TC_VALUES), before);
    /* row 2 goes to row 1, and its formula looks one row up */
    tc_type("C2", "=A1*10");
    tc_calc();
    before = tc_sum(tc_b, TC_VALUES);
    CHECK_EQ(ca_sort(tc_doc, &r, &how), GE_FORMAT);
    CHECK_EQ(tc_sum(tc_b, TC_VALUES), before);
    /* one that stays where it is may */
    how.down[0] = 1;
    tc_type("A1", "9");
    tc_type("A2", "5");
    CHECK_EQ(ca_sort(tc_doc, &r, &how), GE_OK);
    CHECK_STR(tc_src("C2"), "=A1*10");
    tc_close();
}

int main(void)
{
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_entry);
    GT_RUN(t_rows);
    GT_RUN(t_copies);
    GT_RUN(t_sheets);
    GT_RUN(t_formats);
    GT_RUN(t_sort);
    GT_RUN(t_random);
    GT_RUN(t_recover);
    GT_RUN(t_nomem);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
