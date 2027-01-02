/* t_calc_ops.c -- changes to a workbook: references follow, undo brings
 * everything back, and what is calculated piece by piece is what calculating
 * all of it gives. */
#define TC_RANDOM 1
#include "t_calc.h"
#include "ca_ui.h"
#include "gusapp.h"
#include "t_calcrnd.h"

/* On DOS linked with the objects of GUS.EXE (OVLTESTS). */
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

#ifdef GUS_HOST
#define RANDOM_OPS 2500
#else
#define RANDOM_OPS 60
#endif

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

/* A date that is typed or pasted shows: a column that nobody has set becomes
 * wide enough, in the same step of undo. */
static void t_widen(void)
{
    static const char paste[] = "2027-01-20\t$1,234,567.00\n";
    CaSheet *s;
    CaEdit e;
    FmCell at;
    FmRange out;
    IoRd r;

    tc_new();
    s = ca_sheet(tc_b, 0);
    tc_type("A1", "2027-01-20");
    CHECK_EQ(ca_col_width(s, 0), 11);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(ca_col_width(s, 0), CA_WIDTH);
    CHECK_STR(tc_val("A1"), "");
    tc_type("A1", "1 Jan 2027");
    CHECK_EQ(ca_col_width(s, 0), 12);
    tc_type("B1", "123456789012");
    tc_type("B2", "=10*20");
    CHECK_EQ(ca_col_width(s, 1), CA_WIDTH);
    tc_type("B2", "=DATE(2027,1,20)");          /* it will show as a date */
    CHECK_EQ(ca_col_width(s, 1), 11);
    tc_at("C1", &at);
    ca_begin(&e, tc_doc);
    io_rd_mem(&r, (const u8 *)paste, (u16)strlen(paste));
    CHECK_EQ(ca_tsv_paste(&e, &at, &r, &out), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(ca_col_width(s, 2), 11);
    CHECK_EQ(ca_col_width(s, 3), 14);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(ca_col_width(s, 3), CA_WIDTH);
    /* one that the user has set stays */
    ca_begin(&e, tc_doc);
    {
        CaCol col;

        ca_col_get(s, 4, &col);
        col.width = 6;
        ca_col(&e, 0, 4, &col);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    tc_type("E1", "2027-01-20");
    CHECK_EQ(ca_col_width(s, 4), 6);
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

/* ================= for several replicas (SY-9) ================= */

/* What ca_end() gave the document: a list of records, each a length (2), the
 * flags (1) and the operation in full. */
#define KEPT 24000
static u8 *kept;
static u16 nkept;
static int nops;

static void keep(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    (void)ctx;
    (void)d;
    (void)origin;
    if (nkept + n + 3UL > KEPT)
        return;
    gus_put16(kept + nkept, n);
    kept[nkept + 2] = (u8)((ed.done ? DOC_JOIN : 0) |
                           (ed.derived ? DOC_DERIVED : 0));
    memcpy(kept + nkept + 3, op, n);
    nkept = (u16)(nkept + n + 3);
    nops++;
}

static void keep_from_now(void)
{
    nkept = 0;
    nops = 0;
}

/* Operation i, its length in *n. */
static const u8 *kept_op(int i, u16 *n)
{
    u16 at = 0;

    while (i-- > 0)
        at = (u16)(at + 3 + gus_get16(kept + at));
    *n = gus_get16(kept + at);
    return kept + at + 3;
}

static void all_back(void)
{
    u8 *buf = mem_palloc(DOC_OP_MAX);
    const u8 *op;
    u16 n, len;
    int i;

    for (i = nops; i > 0 && buf != NULL; i--) {
        op = kept_op(i - 1, &n);
        CHECK_EQ(ca_doctype.invert(op, n, buf, DOC_OP_MAX, &len), GE_OK);
        CHECK_EQ(ca_doctype.apply(tc_b, buf, len), GE_OK);
    }
    mem_pfree(buf);
}

/* A bare operation, completed where the full one was made, is that again; and
 * what it does can be taken back. The inverse has a bare form, too. */
static void t_bare(void)
{
    u8 *bare = mem_palloc(DOC_OP_MAX), *full = mem_palloc(DOC_OP_MAX);
    const u8 *op;
    u32 was, is;
    u16 i, n, len, flen, kinds = 0, bad = 0;
    int k;

    kept = mem_palloc(KEPT);
    CHECK(kept != NULL && bare != NULL && full != NULL);
    if (kept == NULL || bare == NULL || full == NULL)
        return;
    for (i = 0; i < RANDOM_OPS / 2 && gt_fails < 10; i++) {
        if (i % 100 == 0) {
            if (i > 0)
                tc_close();
            tc_new();
            tc_seed = 31 + i;
            CHECK_EQ(doc_listen(tc_doc, keep, NULL), GE_OK);
            ca_begin(&ed, tc_doc);
            ca_set_sheet(&ed, 1, "Two", 1);
            CHECK_EQ(ca_end(&ed), GE_OK);
        }
        was = tc_sum(tc_b, 0);
        keep_from_now();
        if (i % 25 == 24) {             /* change() has none of these */
            ca_begin(&ed, tc_doc);
            if (ca_sheet(tc_b, 2) == NULL)
                ca_set_sheet(&ed, 2, "Three", 0);
            else
                ca_set_sheet(&ed, 2, i % 2 ? NULL : "Drei", i % 2 ? -1 : 2);
            CHECK_EQ(ca_end(&ed), GE_OK);
        } else if (change() != GE_OK) {
            keep_from_now();
            continue;                   /* ca_end has taken it back */
        }
        is = tc_sum(tc_b, 0);
        if (nkept > KEPT - DOC_OP_MAX)
            continue;
        all_back();
        CHECK(tc_sum(tc_b, 0) == was);
        for (k = 0; k < nops; k++) {
            op = kept_op(k, &n);
            kinds |= (u16)(1 << op[0]);
            CHECK_EQ(ca_doctype.bare(op, n, bare, DOC_OP_MAX, &len), GE_OK);
            CHECK(op[0] == CO_SHIFT || op[0] == CO_PERM ? len == n
                  : bare[0] == (op[0] | CO_BARE) && len < n);
            CHECK_EQ(ca_doctype.complete(tc_b, bare, len, full, DOC_OP_MAX,
                                         &flen), GE_OK);
            if (op[0] == CO_NAME && op[n - 9] == 0 && op[n - 8] == 0)
                CHECK_MEM(full, op, n - 9); /* a new name keeps its text */
            else
                bad = (u16)(bad + (flen != n || memcmp(full, op, n) != 0));
            /* apply takes both */
            CHECK_EQ(ca_doctype.apply(tc_b, k & 1 ? full : bare,
                                      k & 1 ? flen : len), GE_OK);
        }
        CHECK_EQ(bad, 0);
        CHECK(tc_sum(tc_b, 0) == is);
        for (k = nops; k > 0; k--) {
            op = kept_op(k - 1, &n);
            CHECK_EQ(ca_doctype.invert(op, n, full, DOC_OP_MAX, &flen), GE_OK);
            CHECK_EQ(ca_doctype.bare(full, flen, bare, DOC_OP_MAX, &len),
                     GE_OK);
            CHECK(!(bare[0] & CO_REV));
            CHECK_EQ(ca_doctype.apply(tc_b, bare, len), GE_OK);
        }
        CHECK(tc_sum(tc_b, 0) == was);
        for (k = 0; k < nops; k++) {
            op = kept_op(k, &n);
            CHECK_EQ(ca_doctype.apply(tc_b, op, n), GE_OK);
        }
        CHECK(tc_sum(tc_b, 0) == is);
    }
    /* each kind has been there (with the few on the targets perhaps not) */
    if (RANDOM_OPS > 1000)
        CHECK_EQ(kinds, 0xFE);
    CHECK_EQ(ca_doctype.whole_steps, 1);
    /* what is wrong is refused and changes nothing */
    was = tc_sum(tc_b, 0);
    tc_type("A1", "=B1+1");
    op = kept_op(nops - 1, &n);
    CHECK_EQ(ca_doctype.bare(op, n, bare, DOC_OP_MAX, &len), GE_OK);
    CHECK_EQ(ca_doctype.invert(bare, len, full, DOC_OP_MAX, &flen), GE_FORMAT);
    is = tc_sum(tc_b, 0);
    for (i = 1; i < len; i++)
        if (i != 4)                     /* a header alone is no operation */
            CHECK(ca_doctype.apply(tc_b, bare, i) == GE_FORMAT);
    CHECK_EQ(ca_doctype.complete(tc_b, bare, len, full, (u16)(len + 1),
                                 &flen), GE_TOOBIG);
    bare[2] ^= 1;
    CHECK_EQ(ca_doctype.apply(tc_b, bare, len), GE_VERSION);
    bare[1] = 63;
    CHECK_EQ(ca_doctype.apply(tc_b, bare, len), GE_FORMAT);
    CHECK(tc_sum(tc_b, 0) == is);
    tc_close();
    mem_pfree(full);
    mem_pfree(bare);
}

/* The looks of an operation are numbered anew without those of what was there. */
static void t_bare_looks(void)
{
    u8 bare[200], full[300];
    const u8 *op;
    FmRange r;
    u16 n, len, flen;
    u32 is;

    tc_new();
    tc_type("A1", "1");
    tc_type("B1", "2");
    tc_type("C1", "3");
    tc_range("A1", &r);
    ca_begin(&ed, tc_doc);
    ca_format(&ed, &r, "0.0", 0, 0);
    tc_range("B1", &r);
    ca_format(&ed, &r, "0.00", 0, 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_EQ(doc_listen(tc_doc, keep, NULL), GE_OK);
    keep_from_now();
    tc_range("A1:C1", &r);
    ca_begin(&ed, tc_doc);
    ca_format(&ed, &r, "#,##0", CL_BOLD, CL_BOLD);
    CHECK_EQ(ca_end(&ed), GE_OK);
    is = tc_sum(tc_b, 0);
    CHECK_EQ(nops, 1);
    op = kept_op(0, &n);
    CHECK_EQ(ca_doctype.bare(op, n, bare, sizeof bare, &len), GE_OK);
    /* 3 cells: place, tag, look, number; the look's text once */
    CHECK_EQ(len, 4 + 3 * (3 + 1 + 1 + 4) + 1 + 10);
    CHECK_EQ(bare[8], 255);
    CHECK_MEM(bare + 10, "#,##0\tbold", 10);
    CHECK_EQ(bare[len - 5], 1);
    all_back();
    CHECK_EQ(ca_doctype.complete(tc_b, bare, len, full, sizeof full, &flen),
             GE_OK);
    CHECK_EQ(flen, n);
    CHECK_MEM(full, op, n);
    CHECK_EQ(ca_doctype.apply(tc_b, full, flen), GE_OK);
    CHECK(tc_sum(tc_b, 0) == is);
    tc_close();
}

/* The letters of the operations of a step; small ones are derived. */
static const char *step_is(void)
{
    static char buf[40];
    u16 n, at = 0;
    int i;
    char c;

    for (i = 0; i < nops && i < 39; i++) {
        n = gus_get16(kept + at);
        c = "?CSTNLOP"[kept[at + 3] & 7];
        buf[i] = kept[at + 2] & DOC_DERIVED ? (char)(c + 32) : c;
        CHECK_EQ((kept[at + 2] & DOC_JOIN) != 0, i > 0);
        at = (u16)(at + 3 + n);
    }
    buf[i] = 0;
    return buf;
}

/* What only follows from a change is marked: C cells, S shift, T sheet, N name,
 * L columns, O order, P property. */
static void t_derived(void)
{
    FmRange r;
    FmCell at;
    u16 perm[3];

    tc_new();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    tc_range("B2:B5", &r);
    ca_set_name(&ed, 0, "rate", &r);
    ca_set_prop(&ed, 0, "print", "A1:C9");
    ca_set_prop(&ed, 0, "header", "a|b|c");
    ca_set_prop(&ed, 1, "cond1", "range=A1 op=gt a=\"=Sheet1!B4\"");
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("A3", "5");
    tc_type("C1", "=A3+A4");
    tc_type("Two!A1", "=Sheet1!A3");
    CHECK_EQ(doc_listen(tc_doc, keep, NULL), GE_OK);

    keep_from_now();
    shift("A3", 0, 0, 1);               /* a row in: nothing is cut off */
    CHECK_STR(step_is(), "Snpp");
    keep_from_now();
    shift("A4", 0, 1, 1);               /* A3 is there, and two refer to it */
    CHECK_STR(step_is(), "CccSnpp");
    keep_from_now();
    CHECK_EQ(doc_undo(tc_doc), GE_OK);

    keep_from_now();
    tc_range("B2:B6", &r);
    tc_at("E2", &at);
    ca_begin(&ed, tc_doc);
    ca_note_set(&ed, &at, NULL);
    ca_move(&ed, &r, &at);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(step_is(), "Np");         /* a name: nothing else says so */
    tc_type("E2", "1");
    tc_at("E2", &at);
    ca_begin(&ed, tc_doc);
    ca_note_set(&ed, &at, "here");
    CHECK_EQ(ca_end(&ed), GE_OK);
    keep_from_now();
    tc_range("E2:E4", &r);
    perm[0] = 2;
    perm[1] = 1;
    perm[2] = 0;
    ca_begin(&ed, tc_doc);
    ca_permute(&ed, &r, perm, 3);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(step_is(), "Op");

    keep_from_now();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 0, "First", 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(step_is(), "Tp");         /* the format of the other sheet */
    tc_type("Two!B9", "=tax");
    tc_range("Two!B2", &r);
    keep_from_now();
    ca_begin(&ed, tc_doc);
    ca_set_name(&ed, 1, "tax", &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(step_is(), "Nc");         /* =tax is compiled again */
    keep_from_now();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 0, NULL, -1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(step_is(), "CcnppPPT");
    CHECK_EQ(ed.derived, 0);
    tc_close();
}

/* An operation as version 0.2.0 wrote it into a journal: A1 was 1.5 and becomes
 * "x" in bold. Both ways, and the operation itself is not changed. */
static void t_old_form(void)
{
    static u8 op[] = {
        CO_CELLS, 0, 0, 0, 0, 0, 0,
        FMV_TEXT | 0x20, 255, 5, '\t', 'b', 'o', 'l', 'd', 1, 'x',
        FMV_INT, 0, 0, 0, 7
    };
    static const u8 name[] = {
        CO_NAME, 0, 0, 1, 2, 'a', 'b', 0, 0, 1, 1, 0, 2, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    u8 out[40];
    u16 n;

    tc_new();
    gus_put16(op + 2, fm_code_version());
    tc_type("A1", "7");
    CHECK_EQ(ca_doctype.complete(tc_b, op, sizeof op, out, sizeof out, &n),
             GE_OK);
    CHECK_EQ(n, sizeof op);
    CHECK_MEM(out, op, sizeof op);
    CHECK_EQ(doc_apply(tc_doc, op, sizeof op, 0), GE_OK);
    CHECK_STR(tc_src("A1"), "x");
    CHECK_EQ(ca_doctype.invert(op, sizeof op, out, sizeof out, &n), GE_OK);
    CHECK_EQ(out[0], CO_CELLS | CO_REV);
    CHECK_MEM(out + 1, op + 1, sizeof op - 1);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(tc_src("A1"), "7");
    CHECK_EQ(doc_apply(tc_doc, name, sizeof name, 0), GE_OK);
    CHECK(ca_name(tc_b, 0)->set);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK(!ca_name(tc_b, 0)->set);
    CHECK_STR(ca_name(tc_b, 0)->name, "ab");
    tc_close();
}

/* The code of a formula goes from one machine to another: it has to be the same
 * bytes on all of them (docs/phase3/transform.md, 1.6.2). For cell D5; the
 * table was made on the host. The Lite edition has fewer functions: another
 * number for SUBTOTAL, names for those it does not know, and so another version
 * of the code. What has neither is the same there, too. */
#ifdef GUS_FULL
#define ED(full, lite) full
#else
#define ED(full, lite) lite
#endif
static void t_code_bytes(void)
{
    static const struct {
        const char *src, *code;
    } f[] = {
        { "=1",
          "0101" },
        { "=127+128",
          "017f02008013" },
        { "=-129",
          "02ff7f" },
        { "=32767*32768",
          "027fff030000800015" },
        { "=70000",
          "0300011170" },
        { "=2147483648",
          "0441e0000000000000" },
        { "=1.5",
          "043ff8000000000000" },
        { "=0.1",
          "043fb999999999999a" },
        { "=1E+300",
          "047e37e43c8800759c" },
        { "=1E-300",
          "0401a56e1fc2f8f359" },
        { "=123456789.987654321",
          "04419d6f3457f35ba8" },
        { "=TRUE",
          "0601" },
        { "=#N/A",
          "0706" },
        { "=\"text\"",
          "050474657874" },
        { "=\"a\"\"b\"&\"c\"",
          "050361226205016318" },
        { "=A1",
          "401ffcfd" },
        { "=$A1",
          "421ffc00" },
        { "=A$1",
          "410000fd" },
        { "=$A$1",
          "43000000" },
        { "=D5",
          "40000000" },
        { "=E6",
          "40000101" },
        { "=IV8192",
          "401ffbfc" },
        { "=C3:E9",
          "601ffeff000401" },
        { "=SUM(A1:B9)",
          "601ffcfd0004fe0b6801" },
        { "=SUM($A1:B$9)",
          "661ffc000008fe0b6801" },
        { "=Two!A1",
          "50011ffcfd" },
        { "=SUM(Two!$A$1:B2)",
          "73010000001ffdfe0b6801" },
        { "=rate*2",
          "090000010215" },
        { "=SUM(rate)",
          "0900000b6801" },
        { "=gone+1",
          "0a04676f6e65010113" },
        { "=unheard+1",
          "0a07756e6865617264010113" },
        { "=NOSUCH(1,2)",
          "010101020c02064e4f53554348" },
        { "=IF(A1>3,B1,7)",
          "441ffcfd01031d0d0007401ffcfe0e000201070bff03" },
        { "=IF(A1,IF(B1,1,2),3)",
          "401ffcfd0d0014401ffcfe0d000501010e000201020bff030e000201030bff03" },
        { "=AND(A1<1,B1<=2,C1<>3,D1>=4,E1=5)",
          "441ffcfd01011b441ffcfe01021c441ffcff01031a441ffc0001041e441ffc010105190b0205" },
        { "=-A1%^2",
          "441ffcfd1210010217" },
        { "=(1+2)*3/4-5",
          "01010102130f010315010416010514" },
        { "=LEFT(\"abc\",2)&A1",
          "050361626301020b3402441ffcfd18" },
        { "=NOW()",
          "0b4600" },
        { "=ROW()+COLUMN(B2)",
          "0b5c00401ffdfe0b0c0113" },
        { "=SUMIF(A1:A9,\">3\",B1:B9)",
          "601ffcfd0004fd05023e33601ffcfe0004fe0b6903" },
        { "=VLOOKUP(A1,$A$1:$C$9,2,FALSE)",
          "401ffcfd6f000000000802010206000b7a04" },
        { "=SUM({1,2;3,4})",
          "23000d020201010102010301040b6801" },
        { "=ARRAY(2,2,A1:B2*2)",
          "2000020002601ffcfd1ffdfe010215" },
        { "=ARRAYPART(1,1)",
          "2100010001" },
        { "=SUBTOTAL(9,A1:A9)",
          ED("0109601ffcfd0004fd0bb502",
             "0109601ffcfd0004fd0b7e02") },
        { "=PMT(0.05/12,360,100000)",
          "043fa999999999999a010c1602016803000186a00b4c03" },
        { "=ROUND(A1,2)",
          "401ffcfd01020b5902" },
        { "=DATE(2027,1,1)",
          "0207eb010101010b1403" },
        { "=MEDIAN(A1:A9)",
          "601ffcfd0004fd0b3d01" },
        { "=MMULT(A1:B2,C1:D2)",
          ED("22601ffcfd1ffdfe601ffcff1ffd000ba602",
             "601ffcfd1ffdfe601ffcff1ffd000c02054d4d554c54") },
        { "=SPARK(A1:A9,8)",
          ED("601ffcfd0004fd01080bbe02",
             "601ffcfd0004fd01080c0205535041524b") },
        { "=NOT(A1)",
          "401ffcfd0b4501" },
        { "=+A1",
          "441ffcfd11" },
    };
    char hex[2 * 80 + 1];
    FmRange r;
    FmCell at;
    u8 *code = mem_palloc(FM_CODE_MAX);
    u16 i, k, n;

    tc_new();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    tc_range("B2:B5", &r);
    ca_set_name(&ed, 0, "rate", &r);
    ca_set_name(&ed, 1, "gone", NULL);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_at("D5", &at);
    for (i = 0; i < GUS_COUNT(f) && code != NULL; i++) {
        n = 0;
        if (fm_compile(&tc_b->host, &at, f[i].src, code, &n, NULL) != GE_OK)
            CHECK_STR(f[i].src, "a formula");
        for (k = 0; k < n && k < 80; k++) {
            hex[2 * k] = "0123456789abcdef"[code[k] >> 4];
            hex[2 * k + 1] = "0123456789abcdef"[code[k] & 15];
        }
        hex[2 * k] = 0;
        CHECK_STR(hex, f[i].code);
    }
    CHECK_EQ(fm_code_version(), ED(50825U, 35997U));
    mem_pfree(code);
    tc_close();
}

int main(void)
{
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_entry);
    GT_RUN(t_widen);
    GT_RUN(t_rows);
    GT_RUN(t_copies);
    GT_RUN(t_sheets);
    GT_RUN(t_formats);
    GT_RUN(t_sort);
    GT_RUN(t_random);
    GT_RUN(t_recover);
    GT_RUN(t_nomem);
    GT_RUN(t_old_form);
    GT_RUN(t_code_bytes);
    GT_RUN(t_bare);
    GT_RUN(t_bare_looks);
    GT_RUN(t_derived);
    mem_pfree(kept);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
