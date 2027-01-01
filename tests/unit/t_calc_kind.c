/* t_calc_kind.c -- the format that a formula gives its cell (cakind.c). */
#include "t_calc.h"

static void look(const char *range, const char *fmt)
{
    CaEdit e;
    FmRange r;

    tc_range(range, &r);
    ca_begin(&e, tc_doc);
    ca_format(&e, &r, fmt, 0, 0);
    CHECK_EQ(ca_end(&e), GE_OK);
}

/* Types a formula into F1, and looks at it. */
static const char *shows(const char *text)
{
    tc_type("F1", text);
    tc_calc();
    return tc_val("F1");
}

static void t_rules(void)
{
    tc_new();
    gus_strlcpy(tc_b->sheet[0]->name, "Sheet1", 7);
    tc_type("A1", "2026-12-29");
    tc_type("A2", "2026-12-25");
    tc_type("A3", "7");
    tc_type("A4", "10:30");
    tc_type("A5", "1:45");
    tc_type("B1", "$12.50");
    tc_type("B2", "$7.50");
    tc_type("B3", "5%");
    tc_type("B4", "15%");
    tc_type("C1", "29 Dec 2026");

    CHECK_STR(shows("=A1"), "2026-12-29");
    CHECK_STR(shows("=A1+1"), "2026-12-30");
    CHECK_STR(shows("=7+A1"), "2027-01-05");
    CHECK_STR(shows("=A1-A3"), "2026-12-22");
    CHECK_STR(shows("=A1-A2"), "4");
    CHECK_STR(shows("=A1-A2+A1"), "2027-01-02");
    CHECK_STR(shows("=(A1)+(A3*2)"), "2027-01-12");
    CHECK_STR(shows("=C1+1"), "30 Dec 2026");
    CHECK_STR(shows("=MAX(A1,C1)"), "2026-12-29");
    CHECK_STR(shows("=A1+A4"), "2026-12-29 10:30");
    CHECK_STR(shows("=A4+A5"), "12:15");
    CHECK_STR(shows("=A4-A5"), "8:45");
    CHECK_STR(shows("=A4*24"), "10.5");
    CHECK_STR(shows("=A1*2"), "92770");
    CHECK_STR(shows("=A3-A1"), "-46378");

    CHECK_STR(shows("=DATE(2026,2,28)"), "2026-02-28");
    CHECK_STR(shows("=EDATE(A1,2)"), "2027-02-28");
    CHECK_STR(shows("=EDATE(C1,1)"), "29 Jan 2027");
    CHECK_STR(shows("=YEAR(A1)"), "2026");
    CHECK_STR(shows("=TIME(9,5,0)"), "9:05");
    CHECK_EQ(strlen(shows("=TODAY()")), 10L);
    CHECK_EQ(strlen(shows("=NOW()")), 16L);
    CHECK_STR(shows("=TODAY()-TODAY()"), "0");

    CHECK_STR(shows("=SUM(B1:B2)"), "$20.00");
    CHECK_STR(shows("=SUM(B1:B9)"), "20.2");
    CHECK_STR(shows("=AVERAGE(B3:B4)"), "10%");
    CHECK_STR(shows("=MAX(A1:A2)"), "2026-12-29");
    CHECK_STR(shows("=MIN(A1:A2)"), "2026-12-25");
    CHECK_STR(shows("=SUM(A1:A2)"), "92766");
    CHECK_STR(shows("=SUM(A4:A5)"), "12:15");
    CHECK_STR(shows("=B3*200"), "10");
    CHECK_STR(shows("=B1+B2"), "$20.00");
    CHECK_STR(shows("=-B1"), "-$12.50");
    CHECK_STR(shows("=B1*2"), "25");
    CHECK_STR(shows("=COUNT(A1:A2)"), "2");

    CHECK_STR(shows("=IF(A3>0,A1+1,\"\")"), "2026-12-30");
    CHECK_STR(shows("=IF(A3<0,A1+1,\"none\")"), "none");
    CHECK_STR(shows("=IF(A3>0,A1,5)"), "46385");
    CHECK_STR(shows("=IFERROR(A1+1,\"?\")"), "2026-12-30");
    CHECK_STR(shows("=A1&\"\""), "46385");
    CHECK_STR(shows("=A1>A2"), "TRUE");
    CHECK_STR(shows("=F1"), "#CIRC!");
    CHECK_STR(shows("=$A$1+Sheet1!A3"), "2027-01-05");
    tc_close();
}

static void t_explicit(void)
{
    CaEdit e;
    FmRange r;
    CaCell c;
    CaSheet *s;

    tc_new();
    tc_type("A1", "2026-12-29");
    tc_type("B1", "=A1+1");
    tc_calc();
    CHECK_STR(tc_val("B1"), "2026-12-30");
    CHECK_STR(tc_src("B1"), "=A1+1");
    s = ca_sheet(tc_b, tc_b->order[0]);
    CHECK(ca_col_width(s, 1) > CA_WIDTH);       /* room for it */

    /* bold is not a format */
    tc_range("B1", &r);
    ca_begin(&e, tc_doc);
    ca_format(&e, &r, NULL, CL_BOLD, CL_BOLD);
    CHECK_EQ(ca_end(&e), GE_OK);
    CHECK_STR(tc_val("B1"), "2026-12-30");
    /* General is one, if somebody chose it */
    look("B1", "General");
    CHECK_STR(tc_val("B1"), "46386");
    look("B1", "0.0");
    CHECK_STR(tc_val("B1"), "46386.0");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(tc_val("B1"), "46386");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(tc_val("B1"), "2026-12-30");
    /* a column's format counts, too */
    look("B1:B8192", "0.00");
    CHECK_STR(tc_val("B1"), "46386.00");
    tc_type("C1", "=B1");
    tc_calc();
    CHECK_STR(tc_val("C1"), "46386.00");

    /* too narrow: the number, not a row of # */
    (void)ca_st_value(&s->st, 0, 2, &c);
    tc_type("D1", "=A1+1");
    tc_calc();
    (void)ca_st_value(&s->st, 0, 3, &c);
    {
        char buf[40];

        ca_show(tc_b, s, 3, &c, 8, buf, sizeof buf, NULL);
        CHECK_STR(buf, "46386");
        ca_show(tc_b, s, 3, &c, 10, buf, sizeof buf, NULL);
        CHECK_STR(buf, "2026-12-30");
    }
    tc_close();
}

static void t_follow(void)
{
    char name[8], src[20];
    int i;

    tc_new();
    tc_type("A1", "46385");
    for (i = 2; i <= 60; i++) {
        gus_fmt(name, sizeof name, "A%d", i);
        gus_fmt(src, sizeof src, "=A%d+1", i - 1);
        tc_type(name, src);
    }
    tc_type("B1", "=IF(C1,A60,A59)");
    tc_type("B2", "=SUM(A1:A60)/60");
    tc_calc();
    CHECK_STR(tc_val("A60"), "46444");
    look("A1", "yyyy-mm-dd");
    tc_calc();
    CHECK_STR(tc_val("A2"), "2026-12-30");
    CHECK_STR(tc_val("A60"), "2027-02-26");
    CHECK_STR(tc_val("B1"), "2027-02-25");
    /* another formula, an explicit format, in the middle */
    tc_type("A30", "=5");
    tc_calc();
    CHECK_STR(tc_val("A29"), "2027-01-26");
    CHECK_STR(tc_val("A31"), "6");
    CHECK_STR(tc_val("B1"), "34");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("A31"), "2027-01-28");
    look("A1:A8192", "d mmm yyyy");
    tc_calc();
    CHECK_STR(tc_val("A60"), "26 Feb 2027");
    CHECK_STR(tc_val("B1"), "25 Feb 2027");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("B1"), "2027-02-25");
    /* a number without a format among amounts */
    tc_type("D1", "$5");
    tc_type("D4", "=SUM(D1:D3)");
    tc_calc();
    CHECK_STR(tc_val("D4"), "$5");
    tc_type("D2", "3");
    tc_calc();
    CHECK_STR(tc_val("D4"), "8");
    tc_type("D2", "");
    tc_calc();
    CHECK_STR(tc_val("D4"), "$5");
    tc_close();
}

/* The file says nothing of it; it is found out again. */
static void t_file(void)
{
    CaBook *copy;
    char name[8], src[20];
    int i;

    os_remove("kind.gc");
    tc_new();
    /* each refers to the one below: the longest way */
    for (i = 1; i <= 100; i++) {
        gus_fmt(name, sizeof name, "A%d", i);
        gus_fmt(src, sizeof src, "=A%d+1", i + 1);
        tc_type(name, src);
    }
    tc_type("A101", "2026-12-29");
    tc_type("B1", "=A101-A100");
    tc_type("C1", "=MAX(A1:A101)");
    tc_calc();
    CHECK_STR(tc_val("C1"), "2027-04-08");
    CHECK_EQ(doc_save_as(tc_doc, "kind.gc"), GE_OK);
    copy = tc_copy(tc_b, 0);
    CHECK_EQ(tc_sum(copy, TC_VALUES), tc_sum(tc_b, TC_VALUES));
    ca_book_free(copy);
    tc_close();
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "kind.gc", 0, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
    CHECK(!ca_calc_pending(tc_b));
    CHECK_STR(tc_val("A99"), "2026-12-31");     /* when it is shown */
    tc_calc();
    CHECK(!ca_calc_needed(tc_b));
    CHECK_STR(tc_val("A1"), "2027-04-08");
    CHECK_STR(tc_val("B1"), "-1");
    CHECK_STR(tc_val("C1"), "2027-04-08");
    CHECK_EQ(ca_st_check(&ca_sheet(tc_b, 0)->st), GE_OK);
    tc_close();
    os_remove("kind.gc");
}

/* No cell takes more room than it did. */
static void t_room(void)
{
    CaSheet *s;

    CHECK_EQ((long)CA_VAR, 3L);
#ifdef GUS_DOS
    CHECK_EQ((long)sizeof(CaEnt), 16L);
#endif
    tc_new();
    tc_type("A1", "2026-12-29");
    tc_type("A2", "=A1+1");
    tc_calc();
    s = ca_sheet(tc_b, tc_b->order[0]);
    CHECK_EQ((long)s->st.n, 1L);
    CHECK_EQ((long)ca_st_kind(&s->st, 1, 0), 2L);       /* FMK_DATE */
    CHECK_EQ((long)ca_st_kind(&s->st, 0, 0), 0L);
    tc_close();
}

int main(void)
{
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_rules);
    GT_RUN(t_explicit);
    GT_RUN(t_follow);
    GT_RUN(t_file);
    GT_RUN(t_room);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
