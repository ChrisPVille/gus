/* t_calc_more.c -- array formulas in cells, crosstabs, goal seek, what-if
 * tables, links to other workbooks and results of queries (ca_more.h). */
#include "t_calc.h"
#include "ca_more.h"
#include "doc_int.h"

static void array(const char *range, const char *text, int want)
{
    CaEdit e;
    FmRange r;
    FmCell at;
    FmError err;

    tc_range(range, &r);
    tc_at(range, &at);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_array_type(&e, &at, &r, text, &err), want);
    CHECK_EQ(ca_end(&e), want == GE_FORMAT ? GE_OK : want);
    tc_calc();
}

/* Typing into a cell; the result of the change. */
static int type_rc(const char *name, const char *text)
{
    CaEdit e;
    FmCell at;

    tc_at(name, &at);
    ca_begin(&e, tc_doc);
    (void)ca_type(&e, &at, text, NULL);
    return ca_end(&e);
}

static int shift_rc(int cols, int del, u16 at, u16 n)
{
    CaEdit e;

    ca_begin(&e, tc_doc);
    ca_shift(&e, tc_b->order[0], cols, del, at, n);
    return ca_end(&e);
}

static void t_arrays(void)
{
    CaEdit e;
    CaBook *c;
    FmRange r;
    FmCell at;
    u32 sum;
    int i;

    tc_new();
    tc_type("A1", "1");
    tc_type("A2", "2");
    tc_type("A3", "3");
    tc_type("B1", "10");
    tc_type("B2", "20");
    tc_type("B3", "30");
    array("D1:D3", "=A1:A3*B1:B3", GE_OK);
    CHECK_STR(tc_val("D1"), "10");
    CHECK_STR(tc_val("D2"), "40");
    CHECK_STR(tc_val("D3"), "90");
    CHECK_STR(tc_src("D1"), "{=A1:A3*B1:B3}");
    CHECK_STR(tc_src("D3"), "{=A1:A3*B1:B3}");
    array("F1:H2", "{=TRANSPOSE(A1:B3)}", GE_OK);
#ifdef GUS_FULL                         /* DOS does not have the function */
    CHECK_STR(tc_val("H1"), "3");
    CHECK_STR(tc_val("G2"), "20");
#endif
    array("F5", "=SUM(A1:A3*B1:B3)", GE_OK);
    CHECK_STR(tc_val("F5"), "140");
    array("A9:B9", "=A1+", GE_FORMAT);
    tc_type("A2", "5");
    tc_calc();
    CHECK_STR(tc_val("D2"), "100");
    CHECK_STR(tc_val("F5"), "200");

    /* a part cannot be changed, and what was done goes back */
    tc_at("D2", &at);
    CHECK(ca_array_at(tc_b, &at, &r) && r.r0 == 0 && r.r1 == 2);
    sum = tc_sum(tc_b, TC_VALUES);
    CHECK_EQ(type_rc("D2", "7"), GE_UNSUPPORTED);
    CHECK_EQ(type_rc("D1", ""), GE_UNSUPPORTED);
    CHECK_EQ(type_rc("D1", "=A1"), GE_UNSUPPORTED);
    CHECK_EQ(shift_rc(0, 0, 1, 1), GE_UNSUPPORTED);
    CHECK_EQ(shift_rc(0, 1, 2, 1), GE_UNSUPPORTED);
    CHECK_EQ(shift_rc(1, 0, 6, 1), GE_UNSUPPORTED);
    tc_calc();
    CHECK_EQ(tc_sum(tc_b, TC_VALUES), sum);

    /* as a whole it can */
    CHECK_EQ(shift_rc(0, 0, 0, 2), GE_OK);
    tc_calc();
    CHECK_STR(tc_src("D4"), "{=A3:A5*B3:B5}");
    CHECK_STR(tc_val("D4"), "100");
    CHECK_EQ(shift_rc(0, 1, 0, 2), GE_OK);
    ca_begin(&e, tc_doc);
    tc_range("D1:D3", &r);
    tc_at("J5", &at);
    ca_move(&e, &r, &at);
    CHECK_EQ(ca_end(&e), GE_OK);
    tc_calc();
    CHECK_STR(tc_src("J6"), "{=A1:A3*B1:B3}");
    CHECK_STR(tc_val("J6"), "100");
    CHECK_STR(tc_src("D1"), "");
    ca_begin(&e, tc_doc);
    tc_range("J5:J6", &r);
    ca_clear(&e, &r, CA_CONTENT);
    CHECK_EQ(ca_end(&e), GE_UNSUPPORTED);
    ca_begin(&e, tc_doc);
    r.r1++;
    ca_clear(&e, &r, CA_CONTENT);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("J7"), "90");

    /* typing {=...} into one cell of it changes all of it */
    tc_type("J6", "{=A1:A3+1}");
    tc_calc();
    CHECK_STR(tc_val("J5"), "2");
    CHECK_STR(tc_val("J7"), "4");
    /* an entry of another shape, over all of it */
    CHECK_EQ(type_rc("J5", "{=A1:A3+"), GE_OK);
    CHECK_STR(tc_val("J5"), "2");
    /* a text that looks like one keeps its apostrophe */
    tc_type("L1", "'{=A1}");
    CHECK_STR(tc_src("L1"), "'{=A1}");

    /* many arrays in one change */
    ca_begin(&e, tc_doc);
    for (i = 0; i < 12; i++) {
        ca_range_set(&r, tc_b->order[0], (u16)(20 + i), 0, (u16)(20 + i), 2);
        at.row = r.r0;
        at.col = 0;
        CHECK_EQ(ca_array_type(&e, &at, &r, "=A$1*{1,2,3}", NULL), GE_OK);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    ca_begin(&e, tc_doc);
    ca_range_set(&r, tc_b->order[0], 20, 1, 31, 1);
    ca_clear(&e, &r, CA_CONTENT);
    CHECK_EQ(ca_end(&e), GE_UNSUPPORTED);
    tc_calc();
    CHECK_STR(tc_val("C32"), "3");
    /* A part of one to where its first cell would be outside of the sheet, over
     * that cell: nothing else of it is left that could tell. */
    array("A50:B50", "=A1:B1*2", GE_OK);
    ca_begin(&e, tc_doc);
    ca_range_set(&r, tc_b->order[0], 49, 1, 51, 1);
    tc_at("A48", &at);
    ca_move(&e, &r, &at);
    CHECK_EQ(ca_end(&e), GE_UNSUPPORTED);
    CHECK_STR(tc_src("A48"), "");
    tc_calc();

    c = tc_copy(tc_b, 0);
    ca_compile_all(c);
    while (ca_calc_slice(c, 0, 0))
        ;
    CHECK_EQ(tc_sum(c, TC_VALUES), tc_sum(tc_b, TC_VALUES));
    ca_book_free(c);
    while (doc_can_undo(tc_doc))
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
    while (doc_can_redo(tc_doc))
        CHECK_EQ(doc_redo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("J7"), "4");
    tc_close();
}

/* ================= crosstabs ================= */

#ifdef GUS_FULL
static void t_cross(void)
{
    static const char *const list[] = {
        "Region", "Item", "Amount", "north", "tea", "10", "South", "tea",
        "20", "North", "coffee", "5", "south", "", "1.5", "North", "tea",
        "2", "east", "coffee", "x", "=1/2", "tea", "3"
    };
    char text[CA_TOOL_MAX], name[8];
    CaCross x, y;
    CaEdit e;
    u16 i;
    u32 sum;

    tc_new();
    for (i = 0; i < GUS_COUNT(list); i++) {
        gus_fmt(name, sizeof name, "%c%d", 'A' + i % 3, i / 3 + 1);
        tc_type(name, list[i]);
    }
    tc_calc();
    memset(&x, 0, sizeof x);
    tc_range("A1:C8", &x.list);
    x.col = 1;
    x.val = 2;
    x.was.sheet = 255;
    tc_at("E1", &x.to);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &x, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    /* 0.5, east, north, South; coffee, tea, (blank) */
    CHECK_STR(tc_val("E1"), "Region");
    CHECK_STR(tc_val("F1"), "coffee");
    CHECK_STR(tc_val("G1"), "tea");
    CHECK_STR(tc_val("H1"), "(blank)");
    CHECK_STR(tc_val("I1"), "Total");
    CHECK_STR(tc_val("E2"), "0.5");
    CHECK_STR(tc_val("E3"), "east");
    CHECK_STR(tc_val("E4"), "north");
    CHECK_STR(tc_val("G4"), "12");
    CHECK_STR(tc_val("F4"), "5");
    CHECK_STR(tc_val("I4"), "17");
    CHECK_STR(tc_val("H5"), "1.5");
    CHECK_STR(tc_val("I5"), "21.5");
    CHECK_STR(tc_val("E6"), "Total");
    CHECK_STR(tc_val("G6"), "35");
    CHECK_STR(tc_val("I6"), "41.5");
    CHECK_STR(tc_val("F3"), "");

    /* its definition, there and back */
    ca_cross_text(tc_b, &x, text, sizeof text);
    CHECK_EQ(ca_cross_parse(tc_b, tc_b->order[0], text, &y), GE_OK);
    CHECK(ca_range_same(&x.list, &y.list));
    CHECK(ca_range_same(&x.was, &y.was));
    CHECK(x.row == y.row && x.col == y.col && x.val == y.val &&
          x.fn == y.fn && y.no_col == 0 && y.to.col == 4);

    /* again with a changed list: smaller, and the old cells go */
    tc_type("A2", "South");
    tc_type("A4", "South");
    tc_type("A6", "South");
    tc_type("B5", "tea");
    ca_begin(&e, tc_doc);
    y.fn = XF_COUNT;
    CHECK_EQ(ca_cross_run(&e, &y, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_val("E4"), "South");
    CHECK_STR(tc_val("G4"), "4");
    CHECK_STR(tc_val("H1"), "Total");
    CHECK_STR(tc_val("H5"), "7");
    CHECK_STR(tc_val("I1"), "");
    CHECK_STR(tc_val("E6"), "");

    /* other functions, without columns */
    y.no_col = 1;
    y.fn = XF_AVERAGE;
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &y, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_val("F1"), "Amount");
    CHECK_STR(tc_val("F4"), "7.7");
    CHECK_STR(tc_val("F3"), "");
    y.fn = XF_MAX;
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &y, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_val("F5"), "20");

    /* other cells in the way */
    tc_type("F9", "mine");
    tc_at("E8", &y.to);
    sum = tc_sum(tc_b, TC_VALUES);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &y, NULL), GE_EXISTS);
    CHECK_EQ(ca_end(&e), GE_EXISTS);
    CHECK_EQ(tc_sum(tc_b, TC_VALUES), sum);
    tc_range("A1:C1", &y.list);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &y, NULL), GE_RANGE);
    CHECK_EQ(ca_end(&e), GE_RANGE);
    tc_close();
}
#endif

/* Definitions move with their cells and know sheets by their new names. */
static void t_moving(void)
{
    const u8 s = 0;
    CaEdit e;
    const char *p;

    tc_new();
    ca_begin(&e, tc_doc);
    ca_set_prop(&e, s, "cross3", "list=Sheet1!A5:C20 down=A of=C func=min "
                "to=E5 was=E5:F8");
    ca_set_prop(&e, s, "whatif1", "range=H1:J4 in1=A1");
    ca_set_prop(&e, s, "crossing", "list=A5");
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(ca_tool_next(tc_b, s, "cross", 0), 3);
    CHECK_EQ(ca_tool_next(tc_b, s, "cross", 3), 0);
    CHECK_EQ(ca_tool_new(tc_b, s, "cross"), 1);
    CHECK_EQ(shift_rc(0, 0, 0, 2), GE_OK);
    p = ca_prop(tc_b, s, "cross3");
    CHECK_STR(p, "list=Sheet1!A7:C22 down=A of=C func=min to=Sheet1!E7 "
              "was=Sheet1!E7:F10");
    ca_begin(&e, tc_doc);
    ca_set_sheet(&e, s, "New Name", 0);
    CHECK_EQ(ca_end(&e), GE_OK);
    p = ca_prop(tc_b, s, "whatif1");
    CHECK_STR(p, "range=\"'New Name'!H3:J6\" in1=\"'New Name'!A3\"");
    CHECK_EQ(shift_rc(0, 1, 2, 1), GE_OK);
    CHECK(ca_prop(tc_b, s, "whatif1") == NULL);     /* its input is gone */
    CHECK_STR(ca_prop(tc_b, s, "crossing"), "list=A5");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK(ca_prop(tc_b, s, "whatif1") != NULL);
    tc_close();
}

/* ================= goal seek ================= */

#ifdef GUS_FULL
static int goal(const char *target, const char *value, const char *input,
                CaGoal *g)
{
    memset(g, 0, sizeof *g);
    tc_at(target, &g->target);
    tc_at(input, &g->input);
    CHECK(fm_num_parse(value, (u16)strlen(value), &g->goal) > 0);
    tc_calc();
    return ca_goal_run(tc_b, g, NULL);
}

static const char *num(const FmNum *n)
{
    static char buf[FM_NUMTEXT];

    (void)fm_general(n, 9, buf);
    return buf;
}

static int no_more(u16 permille)
{
    (void)permille;
    return GE_CANCEL;
}

static void t_goal(void)
{
    CaGoal g;
    u32 sum;
    int i;
    char a[8], b[24];

    tc_new();
    tc_type("A1", "10");
    tc_type("B1", "=A1*2.5+3");
    tc_type("B2", "=A1^3-A1");
    tc_type("B3", "=IF(A1>7,1,0)");
    tc_type("B4", "=A1^2+1");
    tc_type("B5", "text");
    tc_type("B6", "=\"x\"&A1");
    tc_type("C1", "=PMT(A5/12,360,-100000)");
    tc_type("A5", "0.05");
    tc_type("D1", "=1/A7");
    tc_calc();
    sum = tc_sum(tc_b, TC_VALUES);
    CHECK_EQ(goal("B1", "103", "A1", &g), GE_OK);
    CHECK_STR(num(&g.x), "40");
    CHECK_EQ(goal("B2", "720", "A1", &g), GE_OK);
    CHECK_STR(num(&g.x), "9");
    CHECK_EQ(goal("B2", "-500", "A1", &g), GE_OK);
    CHECK_EQ(goal("C1", "1000", "A5", &g), GE_OK);
    CHECK_STR(num(&g.x), "0.1162709");
    /* the same bits on every machine */
    CHECK_EQ(g.x.hi, 0x3FBDC3EEUL);
    CHECK_EQ(goal("D1", "4", "A7", &g), GE_OK);     /* from #DIV/0! */
    CHECK_STR(num(&g.x), "0.25");
    CHECK_EQ(goal("B3", "0.5", "A1", &g), GE_NOTFOUND);
    CHECK_EQ(goal("B4", "0", "A1", &g), GE_NOTFOUND);
    CHECK(g.tries <= CA_GOAL_TRIES);
    CHECK_EQ(goal("B1", "3", "C9", &g), GE_NOTFOUND);
    CHECK_EQ(goal("B5", "3", "A1", &g), GE_FORMAT);
    CHECK_EQ(goal("B6", "3", "A1", &g), GE_FORMAT);
    CHECK_EQ(tc_sum(tc_b, TC_VALUES), sum); /* the workbook as it was */
    /* through a long chain, and given up */
    tc_type("F1", "=A1");
    for (i = 2; i <= 400; i++) {
        gus_fmt(a, sizeof a, "F%d", i);
        gus_fmt(b, sizeof b, "=F%d+1", i - 1);
        tc_type(a, b);
    }
    CHECK_EQ(goal("F400", "0", "A1", &g), GE_OK);
    CHECK_STR(num(&g.x), "-399");
    CHECK_EQ(ca_goal_run(tc_b, &g, no_more), GE_CANCEL);
    tc_close();
}
#endif

/* ================= what-if ================= */

#ifdef GUS_FULL
static void what(const char *text)
{
    CaWhat w;
    CaWhatJob *j;
    CaEdit e;
    int rc;

    tc_calc();
    CHECK_EQ(ca_what_parse(tc_b, tc_b->order[0], text, &w), GE_OK);
    j = ca_whatjob_new(tc_b, &w);
    CHECK(j != NULL);
    while ((rc = ca_whatjob_step(j, 10)) == 1)
        CHECK(ca_whatjob_done(j) <= 1000);
    CHECK_EQ(rc, 0);
    ca_begin(&e, tc_doc);
    ca_whatjob_put(j, &e);
    CHECK_EQ(ca_end(&e), GE_OK);
    ca_whatjob_free(j);
    tc_calc();
}

static void t_what(void)
{
    char text[CA_TOOL_MAX];
    CaWhat w;

    tc_new();
    tc_type("A1", "4");
    tc_type("A2", "5");
    tc_type("A3", "=A1*A2");
    tc_type("D1", "=A3");
    tc_type("E1", "=A3+A1");
    tc_type("F1", "=REPT(\"x\",A1)");
    tc_type("C2", "1");
    tc_type("C3", "2");
    tc_type("C4", "=A1");
    what("range=C1:F4 in1=A1");
    CHECK_STR(tc_val("D2"), "5");
    CHECK_STR(tc_val("E3"), "12");
    CHECK_STR(tc_val("F3"), "xx");
    CHECK_STR(tc_val("D4"), "20");
    CHECK_STR(tc_val("A3"), "20");
    CHECK_STR(tc_src("D2"), "5");
    /* across */
    tc_type("C8", "=A3");
    tc_type("D7", "10");
    tc_type("E7", "20");
    what("range=C7:E8 in1=A2 values=across");
    CHECK_STR(tc_val("D8"), "40");
    CHECK_STR(tc_val("E8"), "80");
    /* two inputs */
    tc_type("C11", "=A1*10+A2");
    tc_type("D11", "2");
    tc_type("E11", "3");
    tc_type("C12", "7");
    tc_type("C13", "8");
    what("range=C11:E13 in1=A1 in2=A2");
    CHECK_STR(tc_val("D12"), "72");
    CHECK_STR(tc_val("E12"), "73");
    CHECK_STR(tc_val("E13"), "83");
    CHECK_EQ(ca_what_parse(tc_b, 0, "range=C7:E8 in1=A2 values=across", &w),
             GE_OK);
    ca_what_text(tc_b, &w, text, sizeof text);
    CHECK_STR(text, "range=Sheet1!C7:E8 in1=Sheet1!A2 values=across");
    CHECK_EQ(ca_what_parse(tc_b, 0, "range=C7:C8 in1=A2", &w), GE_FORMAT);
    CHECK_EQ(ca_what_parse(tc_b, 0, "range=C7:E8", &w), GE_FORMAT);
    tc_close();
}
#endif

/* ================= links ================= */

#ifdef GUS_FULL
static void save_other(const char *path, const char *a1, const char *b2)
{
    Doc *d;
    CaEdit e;
    FmCell at;

    os_remove(path);
    CHECK_EQ(doc_open(&d, &ca_doctype, NULL, DOC_CREATE, NULL), GE_OK);
    ca_begin(&e, d);
    memset(&at, 0, sizeof at);
    CHECK_EQ(ca_type(&e, &at, a1, NULL), GE_OK);
    at.row = at.col = 1;
    CHECK_EQ(ca_type(&e, &at, b2, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    while (ca_calc_slice(doc_model(d), 0, 0))
        ;
    CHECK_EQ(doc_save_as(d, path), GE_OK);
    doc_close(d);
}

static int link_type(const char *cell, const char *text)
{
    CaEdit e;
    FmCell at;
    u16 made, read, missing;

    tc_at(cell, &at);
    ca_begin(&e, tc_doc);
    if (ca_link_sheets(&e, text, &made) == GE_OK)
        (void)ca_type(&e, &at, text, NULL);
    ca_flush(&e);
    (void)ca_link_refresh(&e, "", &read, &missing);
    return ca_end(&e);
}

static void refresh(u16 want_read, u16 want_missing)
{
    CaEdit e;
    u16 read, missing;

    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_link_refresh(&e, "", &read, &missing), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(read, want_read);
    CHECK_EQ(missing, want_missing);
    tc_calc();
}

static void t_links(void)
{
    CaBook *c;
    CaEdit e;
    FmCell at;
    u16 made;

    CHECK(ca_sheet_name_ok("[a.gc]Sheet1"));
    CHECK(ca_sheet_name_ok("[../x/a.gc]My Sheet"));
    CHECK(!ca_sheet_name_ok("[a.gc]"));
    CHECK(!ca_sheet_name_ok("[a.gc]x/y"));
    CHECK(!ca_sheet_name_ok("[]x"));
    save_other("other.gc", "42", "=A1/4");
    tc_new();
    CHECK_EQ(link_type("A1", "=[other.gc]Sheet1!B2*2"), GE_OK);
    tc_calc();
    CHECK_STR(tc_src("A1"), "='[other.gc]Sheet1'!B2*2");
    CHECK_STR(tc_val("A1"), "21");
    CHECK_EQ(tc_b->nsheets, 2);
    CHECK_EQ(link_type("A2", "=SUM('[other.gc]Sheet1'!A1:B9)"), GE_OK);
    tc_calc();
    CHECK_EQ(tc_b->nsheets, 2);
    CHECK_STR(tc_val("A2"), "52.5");
    CHECK(!ca_link_old(tc_b, ""));
    /* the sheet is protected */
    tc_at("'[other.gc]Sheet1'!A1", &at);
    CHECK_EQ(type_rc("'[other.gc]Sheet1'!A1", "9"), GE_PERM);

    save_other("other.gc", "100", "=A1/4");
    CHECK_STR(tc_val("A1"), "21");
    refresh(1, 0);
    CHECK_STR(tc_val("A1"), "50");
    CHECK_STR(tc_val("A2"), "125");
    /* the file has gone: what was read stays, also in the saved workbook */
    CHECK_EQ(os_remove("other.gc"), GE_OK);
    refresh(0, 1);
    CHECK_STR(tc_val("A1"), "50");
    c = tc_copy(tc_b, 0);
    ca_compile_all(c);
    while (ca_calc_slice(c, 0, 0))
        ;
    CHECK_EQ(tc_sum(c, TC_VALUES), tc_sum(tc_b, TC_VALUES));
    ca_book_free(c);
    /* one that was never there */
    CHECK_EQ(link_type("A3", "=[none.gc]Sheet1!A1"), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A3"), "#REF!");
    /* a sheet that the file does not have */
    save_other("other.gc", "1", "2");
    CHECK_EQ(link_type("A4", "=[other.gc]Nowhere!A1"), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A4"), "#REF!");
    CHECK_STR(tc_val("A1"), "4");
    CHECK_EQ(tc_b->nsheets, 4);
    /* a sheet that no formula needs any more goes */
    tc_type("A3", "");
    tc_type("A4", "");
    refresh(1, 1);
    CHECK_EQ(tc_b->nsheets, 2);
    /* a name that is too long is refused */
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_link_sheets(&e, "=[a-very-long-name-for-a-file.gc]S1!A1",
                            &made), GE_TOOBIG);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(tc_b->nsheets, 2);
    tc_close();
    os_remove("other.gc");
}
#endif

/* ================= queries ================= */

static int q_rows, q_left, q_opened;

#ifdef GUS_FULL
static int q_open(void **state, const char *text, u16 *columns)
{
    if (strcmp(text, "bad") == 0)
        return GE_FORMAT;
    *state = &q_left;
    q_left = q_rows;
    q_opened++;
    *columns = 2;
    return GE_OK;
}

static int q_next(void *state)
{
    (void)state;
    return q_left-- > 0;
}

static void q_title(void *state, u16 col, char *buf, u16 size)
{
    (void)state;
    gus_strlcpy(buf, col ? "Count" : "Name", size);
}

static void q_value(void *state, u16 col, FmVal *v, char *text)
{
    (void)state;
    if (col) {
        v->type = FMV_INT;
        v->u.i = q_left;
    } else {
        v->type = FMV_TEXT;
        strcpy(text, "row");
        v->u.t = text;
        v->len = 3;
    }
}

static void q_close(void *state)
{
    (void)state;
    q_opened--;
}

static void t_query(void)
{
    static const CaQuerySrc src = {
        "test", q_open, q_next, q_title, q_value, q_close
    };
    CaEdit e;
    FmCell at;
    u16 n;

    CHECK_EQ(ca_query_add(&src), GE_OK);
    tc_new();
    q_rows = 3;
    tc_at("B2", &at);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_query_put(&e, &at, "test", "all \"of\" it"), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_val("C2"), "Count");
    CHECK_STR(tc_val("B5"), "row");
    CHECK_STR(tc_val("C3"), "2");
    q_rows = 1;
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_query_refresh(&e, &n), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_EQ(n, 1);
    CHECK_STR(tc_val("B4"), "");
    CHECK_STR(tc_val("C3"), "0");
    /* what is in the way stops it */
    tc_type("B4", "mine");
    q_rows = 5;
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_query_refresh(&e, &n), GE_EXISTS);
    CHECK_EQ(ca_end(&e), GE_EXISTS);
    CHECK_STR(tc_val("B4"), "mine");
    CHECK_STR(tc_val("C3"), "0");
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_query_put(&e, &at, "base", "x"), GE_NOTFOUND);
    CHECK_EQ(ca_end(&e), GE_NOTFOUND);
    CHECK_EQ(q_opened, 0);
    tc_close();
}
#endif

/* ================= the power fails ================= */

static void copy_file(const char *from, const char *to)
{
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    CHECK(f >= 0);
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(g >= 0);
    while ((n = os_read(f, tc_io, sizeof tc_io)) > 0)
        CHECK_EQ(os_write(g, tc_io, (u16)n), n);
    os_close(f);
    os_close(g);
}

#ifdef GUS_FULL
/* The file and its journal as they are now, opened: the workbook of now. */
static void lost_now(void)
{
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX];
    Doc *d;
    CaBook *b;

    CHECK_EQ(doc_flush(tc_doc), GE_OK);
    if (os_names_83())
        CHECK_EQ(os_truncate(tc_doc->j.f, tc_doc->j.size), GE_OK);
    copy_file("lost.gc", "found.gc");
    CHECK_EQ(os_path_sidecar(from, sizeof from, "lost.gc", 'j'), GE_OK);
    CHECK_EQ(os_path_sidecar(to, sizeof to, "found.gc", 'j'), GE_OK);
    copy_file(from, to);
    CHECK_EQ(doc_open(&d, &ca_doctype, "found.gc", 0, NULL), GE_OK);
    CHECK_EQ(doc_revision(d), doc_revision(tc_doc));
    b = doc_model(d);
    CHECK_EQ(tc_sum(b, 0), tc_sum(tc_b, 0));
    ca_compile_all(b);
    ca_calc_all(b);
    while (ca_calc_slice(b, 0, 0))
        ;
    CHECK_EQ(tc_sum(b, TC_VALUES), tc_sum(tc_b, TC_VALUES));
    doc_discard(d);
    os_remove("found.gc");
}

static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    (void)d;
    (void)origin;
    ca_op_heard((CaBook *)ctx, op, n);
}

/* Array formulas, definitions and sheets of links come back from the
 * journal, and undone they are as they were. */
static void t_lost(void)
{
    CaEdit e;
    CaCross x;
    u32 before;

    os_remove("lost.gc");
    save_other("other.gc", "42", "=A1/4");
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "lost.gc", DOC_CREATE, NULL),
             GE_OK);
    tc_b = doc_model(tc_doc);
    CHECK_EQ(doc_listen(tc_doc, heard, tc_b), GE_OK);
    tc_b->listens = 1;
    tc_type("A1", "Name");
    tc_type("B1", "N");
    tc_type("A2", "x");
    tc_type("B2", "4");
    tc_type("A3", "y");
    tc_type("B3", "5");
    tc_calc();
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    before = tc_sum(tc_b, 0);
    array("D1:D3", "=B2:B3*2", GE_OK);
    lost_now();
    memset(&x, 0, sizeof x);
    tc_range("A1:B3", &x.list);
    x.no_col = 1;
    x.val = 1;
    x.was.sheet = 255;
    tc_at("F1", &x.to);
    ca_begin(&e, tc_doc);
    CHECK_EQ(ca_cross_run(&e, &x, NULL), GE_OK);
    ca_set_prop(&e, 0, "cross1", "list=A1:B3 down=A of=B to=F1");
    CHECK_EQ(ca_end(&e), GE_OK);
    lost_now();
    CHECK_EQ(link_type("A5", "=[other.gc]Sheet1!B2"), GE_OK);
    tc_calc();
    lost_now();
    CHECK_EQ(shift_rc(0, 0, 0, 3), GE_OK);
    tc_calc();
    lost_now();
    CHECK_STR(tc_val("D5"), "10");
    CHECK_STR(tc_val("A8"), "10.5");
    while (doc_can_undo(tc_doc) && tc_sum(tc_b, 0) != before)
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(tc_sum(tc_b, 0), before);
    tc_calc();
    lost_now();
    doc_discard(tc_doc);
    os_remove("lost.gc");
    os_remove("other.gc");
}
#endif

int main(void)
{
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_arrays);
#ifdef GUS_FULL
    GT_RUN(t_cross);
#endif
    GT_RUN(t_moving);
#ifdef GUS_FULL
    GT_RUN(t_goal);
    GT_RUN(t_what);
    GT_RUN(t_links);
    GT_RUN(t_query);
    GT_RUN(t_lost);
#endif
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
