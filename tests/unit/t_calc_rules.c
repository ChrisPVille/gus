/* t_calc_rules.c -- what belongs to ranges of cells: notes, protection,
 * checks of entries, conditional formats, filters, subtotals; and SPARK. No
 * screen. */
#include "t_calc.h"
#include "ca_rule.h"
#include "ca_ui.h"
#include "gusapp.h"

/* On DOS linked with the objects of GUS.EXE (OVLTESTS). */
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

static CaEdit ed;

static CaRule *rule_at(int kind, const char *cell)
{
    FmCell at;

    tc_at(cell, &at);
    return ca_rule_at(tc_b, kind, &at);
}

static const char *word(int kind, const char *cell, const char *key)
{
    static char buf[CA_NOTE_MAX];
    CaRule *q = rule_at(kind, cell);

    buf[0] = 0;
    if (q != NULL)
        (void)ca_word(q->text, key, buf, sizeof buf);
    return buf;
}

static void put(int kind, const char *text)
{
    const u8 sheet = tc_b->order[0];

    ca_begin(&ed, tc_doc);
    ca_rule_put(&ed, kind, sheet, ca_rule_new(tc_b, kind, sheet), text);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

static void note(const char *cell, const char *text)
{
    FmCell at;

    tc_at(cell, &at);
    ca_begin(&ed, tc_doc);
    ca_note_set(&ed, &at, text);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

static void shift(int cols, int del, u16 at, u16 n)
{
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, tc_b->order[0], cols, del, at, n);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

/* What the file has and what undo and redo make is the same. */
static void round_trip(void)
{
    const u32 sum = tc_sum(tc_b, 0);
    CaBook *c = tc_copy(tc_b, 0);

    if (c != NULL)
        CHECK_EQ(tc_sum(c, 0), sum);
    ca_book_free(c);
}

/* ================= notes ================= */

static void t_notes(void)
{
    static const u16 perm[3] = { 2, 0, 1 };
    FmRange r;
    FmCell to;
    u32 sum;

    tc_new();
    tc_type("B2", "5");
    note("B2", "Why \"5\"?\nAsk Ann.");
    CHECK_STR(word(CR_NOTE, "B2", "text"), "Why \"5\"?\nAsk Ann.");
    CHECK(word(CR_NOTE, "B2", "on")[0] != 0);
    CHECK_EQ(tc_b->rules->n, 1);
    note("B2", "Ann says so.");
    CHECK_EQ(ca_rules(tc_b)->n, 1);
    CHECK_STR(word(CR_NOTE, "B2", "text"), "Ann says so.");
    round_trip();
    /* rows and columns */
    shift(0, 0, 0, 2);
    shift(1, 0, 1, 1);
    CHECK_STR(word(CR_NOTE, "C4", "text"), "Ann says so.");
    CHECK(rule_at(CR_NOTE, "B2") == NULL);
    /* the cell moves, also to another sheet */
    note("E6", "in the way");
    sum = tc_sum(tc_b, 0);
    tc_range("C4:C5", &r);
    tc_at("E6", &to);
    ca_begin(&ed, tc_doc);
    ca_move(&ed, &r, &to);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(word(CR_NOTE, "E6", "text"), "Ann says so.");
    CHECK_EQ(ca_rules(tc_b)->n, 1);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(tc_sum(tc_b, 0), sum);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    ca_flush(&ed);
    to.sheet = 1;
    ca_move(&ed, &r, &to);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(word(CR_NOTE, "Two!E6", "text"), "Ann says so.");
    CHECK_STR(word(CR_NOTE, "E6", "text"), "in the way");
    /* sorting */
    tc_range("E5:F7", &r);
    ca_begin(&ed, tc_doc);
    ca_permute(&ed, &r, perm, 3);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(word(CR_NOTE, "E7", "text"), "in the way");
    /* the row goes, and the note */
    shift(0, 1, 6, 1);
    CHECK(rule_at(CR_NOTE, "E7") == NULL);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(word(CR_NOTE, "E7", "text"), "in the way");
    note("E7", "");
    CHECK(rule_at(CR_NOTE, "E7") == NULL);
    tc_close();
}

/* ================= protection ================= */

static int typed(const char *cell, const char *text)
{
    FmCell at;

    tc_at(cell, &at);
    ca_begin(&ed, tc_doc);
    (void)ca_type(&ed, &at, text, NULL);
    return ca_end(&ed);
}

static void protect(const char *value)
{
    ca_begin(&ed, tc_doc);
    ca_set_prop(&ed, tc_b->order[0], "protect", value);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

static void t_protect(void)
{
    char buf[CA_PROT_MAX];
    FmRange r;
    FmCell at;
    CaCol col;
    u32 sum;

    tc_new();
    tc_type("A1", "1");
    tc_type("A2", "=A1*2");
    ca_begin(&ed, tc_doc);
    tc_range("B1:B3", &r);
    ca_format(&ed, &r, NULL, CL_UNLOCKED, CL_UNLOCKED);
    tc_range("A2", &r);
    ca_format(&ed, &r, NULL, CL_HIDDEN, CL_HIDDEN);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("Two!A1", "=Sheet1!A2");
    tc_at("A2", &at);
    CHECK(!ca_secret(tc_b, &at));
    ca_protect_text(buf, "opensesame");
    CHECK(ca_protect_opens(buf, "opensesame"));
    CHECK(!ca_protect_opens(buf, "opensesam"));
    CHECK(ca_protect_opens("on", ""));
    protect(buf);
    CHECK(ca_secret(tc_b, &at));
    round_trip();
    sum = tc_sum(tc_b, 0);
    CHECK_EQ(typed("A1", "3"), GE_PERM);
    CHECK_EQ(typed("C9", "3"), GE_PERM);
    CHECK_EQ(typed("B2", "3"), GE_OK);
    CHECK_EQ(typed("Two!B2", "3"), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 0, 0, 0, 1, 1);
    CHECK_EQ(ca_end(&ed), GE_PERM);
    ca_begin(&ed, tc_doc);
    memset(&col, 0, sizeof col);
    col.width = 20;
    ca_col(&ed, 0, 1, &col);
    CHECK_EQ(ca_end(&ed), GE_PERM);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 0, NULL, -1);
    CHECK_EQ(ca_end(&ed), GE_PERM);
    ca_begin(&ed, tc_doc);
    ca_note_set(&ed, &at, "no");
    CHECK_EQ(ca_end(&ed), GE_PERM);
    tc_range("A1:B1", &r);
    ca_begin(&ed, tc_doc);
    ca_clear(&ed, &r, CA_CONTENT);
    CHECK_EQ(ca_end(&ed), GE_PERM);
    CHECK_EQ(tc_sum(tc_b, 0), sum);
    /* what happens on other sheets still reaches its formulas */
    protect(NULL);
    tc_type("A3", "=Two!A5");
    protect("on");
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 1, 0, 0, 0, 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(tc_src("A3"), "=Two!A6");
    protect(NULL);
    CHECK_EQ(typed("A1", "3"), GE_OK);
    tc_close();
}

/* ================= conditions ================= */

static int passes(const char *cell, const char *text)
{
    FmRange r;
    FmCell at;
    CaTest *t;
    int is;

    tc_range("A1:A9", &r);
    tc_at(cell, &at);
    CHECK_EQ(ca_test_make(tc_b, &t, &r, text), GE_OK);
    is = t != NULL && ca_test(tc_b, t, &at);
    ca_test_free(t);
    return is;
}

static void t_conditions(void)
{
    FmRange r;
    CaTest *t;
    int i;

    tc_new();
    tc_type("A1", "10");
    tc_type("A2", "2.5");
    tc_type("A3", "apple pie");
    tc_type("A4", "2026-12-29");
    tc_type("A5", "=1/0");
    tc_type("A6", "30");
    tc_type("A7", "30");
    tc_type("B1", "3");
    tc_type("B6", "99");
    tc_calc();
    CHECK(passes("A1", "op=eq a=10"));
    CHECK(passes("A1", "op=eq a=10.0"));
    CHECK(!passes("A1", "op=ne a=10"));
    CHECK(passes("A1", "op=gt a=9"));
    CHECK(!passes("A2", "op=gt a=9"));
    CHECK(!passes("A3", "op=gt a=9"));          /* a text is no number */
    CHECK(!passes("A8", "op=lt a=9"));          /* nor is nothing */
    CHECK(passes("A2", "op=between a=2 b=3"));
    CHECK(passes("A1", "op=outside a=2 b=3"));
    CHECK(passes("A3", "op=eq a=\"APPLE PIE\""));
    CHECK(passes("A3", "op=has a=Pie"));
    CHECK(!passes("A3", "op=hasnot a=Pie"));
    CHECK(passes("A3", "op=begins a=app"));
    CHECK(passes("A4", "op=ge a=2026-12-01"));
    CHECK(!passes("A4", "op=ge a=2027-01-01"));
    CHECK(passes("A5", "op=error"));
    CHECK(!passes("A1", "op=error"));
    CHECK(passes("A8", "op=blank"));
    CHECK(passes("A5", "op=filled"));
    CHECK(passes("A1", ""));
    /* formulas are relative to the first cell */
    CHECK(passes("A1", "op=gt a==B1"));
    CHECK(!passes("A6", "op=gt a==B1"));
    CHECK(passes("A6", "op=gt a==$B$1"));
    CHECK(passes("A6", "op=formula a=\"=B1>50\""));
    CHECK(!passes("A1", "op=formula a=\"=B1>50\""));
    /* the date is the greatest; both 30 are among the first two */
    CHECK(passes("A4", "op=top a=1"));
    CHECK(!passes("A6", "op=top a=1"));
    CHECK(passes("A6", "op=top a=2"));
    CHECK(passes("A7", "op=top a=2"));
    CHECK(!passes("A1", "op=top a=3"));
    CHECK(passes("A2", "op=bottom a=1"));
    CHECK(passes("A1", "op=bottom a=2"));
    CHECK(!passes("A6", "op=bottom a=2"));
    CHECK(!passes("A3", "op=bottom a=50"));
    tc_range("A1:A9", &r);
    CHECK_EQ(ca_test_make(tc_b, &t, &r, "op=gt a=\"=1+(\""), GE_FORMAT);
    for (i = 1; i < CT_COUNT; i++)
        CHECK_EQ(ca_op_find(ca_op_word(i)), i);
    for (i = 1; i < CV_KINDS; i++)
        CHECK_EQ(ca_valid_find(ca_valid_word(i)), i);
    for (i = 1; i < 15; i++)
        CHECK_EQ(ca_flags_parse("", ca_color_word(i)) >> CF_COLOR_AT, i);
    CHECK_EQ(ca_flags_parse("bold dim", ""), CF_BOLD | CF_DIM);
    tc_close();
}

static u8 flags_of(const char *cell)
{
    FmCell at;

    tc_at(cell, &at);
    return ca_cond_flags(tc_b, &at);
}

static void t_formats(void)
{
    u32 sum;

    tc_new();
    tc_type("A1", "10");
    tc_type("A2", "20");
    tc_type("A3", "30");
    tc_type("B1", "15");
    put(CR_COND, "range=A1:A3 op=gt a==B$1 style=bold color=red");
    put(CR_COND, "range=A2:A9 op=ge a=30 style=underline color=on-blue");
    CHECK_EQ(flags_of("A1"), 0);
    CHECK_EQ(flags_of("A2"), CF_BOLD | 1 << CF_COLOR_AT);
    CHECK_EQ(flags_of("A3"), CF_BOLD | CF_UNDER | 1 << CF_COLOR_AT);
    CHECK_EQ(flags_of("B2"), 0);
    tc_type("B1", "25");
    CHECK_EQ(flags_of("A2"), 0);
    /* they move with the cells, and so do their formulas */
    sum = tc_sum(tc_b, 0);
    shift(1, 0, 0, 1);
    shift(0, 0, 0, 3);
    CHECK_STR(word(CR_COND, "B4", "a"), "=C$4");
    CHECK_EQ(flags_of("B6"), CF_BOLD | CF_UNDER | 1 << CF_COLOR_AT);
    round_trip();
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(tc_sum(tc_b, 0), sum);
    CHECK_EQ(flags_of("A3"), CF_BOLD | CF_UNDER | 1 << CF_COLOR_AT);
    /* a formula that refers to a sheet follows its name */
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("Two!C1", "7");
    put(CR_COND, "range=D1:D9 op=eq a==Two!C1 style=reverse");
    tc_type("D2", "0");
    tc_type("D1", "7");
    CHECK_EQ(flags_of("D1"), CF_REVERSE);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "My data", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(word(CR_COND, "D1", "a"), "='My data'!C1");
    CHECK_EQ(flags_of("D1"), CF_REVERSE);
    tc_close();
}

/* ================= checks of entries ================= */

static int allowed(const char *cell)
{
    CaRule *q = rule_at(CR_VALID, cell);
    FmCell at;

    tc_at(cell, &at);
    return q == NULL || ca_valid_cell(tc_b, q, &at);
}

static void t_valid(void)
{
    char item[40];
    CaRule *q;

    tc_new();
    put(CR_VALID, "range=A1:A3 kind=list list=\"red; green;blue\"");
    put(CR_VALID, "range=B1:B3 kind=whole op=between a=1 b=10");
    put(CR_VALID, "range=C1:C3 kind=date op=ge a=2026-01-01 blank=no");
    put(CR_VALID, "range=D1:D3 kind=length op=le a=4");
    put(CR_VALID, "range=E1:E3 kind=list list==H1:H3");
    put(CR_VALID, "range=F1:F3 kind=formula op=formula a==F1>B1");
    put(CR_VALID, "range=G1:G3 kind=number");
    tc_type("A1", "Green");
    tc_type("A2", "yellow");
    tc_type("B1", "10");
    tc_type("B2", "2.5");
    tc_type("B3", "11");
    tc_type("C1", "2026-03-04");
    tc_type("C2", "2025-03-04");
    tc_type("D1", "four");
    tc_type("D2", "fives");
    tc_type("H1", "7");
    tc_type("H3", "x y");
    tc_type("E1", "7.0");
    tc_type("E2", "X Y");
    tc_type("E3", "8");
    tc_type("F1", "11");
    tc_type("F2", "2");
    tc_type("G1", "2.5");
    tc_type("G2", "two");
    tc_calc();
    CHECK(allowed("A1"));
    CHECK(!allowed("A2"));
    CHECK(allowed("A3"));
    CHECK(allowed("B1"));
    CHECK(!allowed("B2"));
    CHECK(!allowed("B3"));
    CHECK(allowed("C1"));
    CHECK(!allowed("C2"));
    CHECK(!allowed("C3"));                      /* it must be filled */
    CHECK(allowed("D1"));
    CHECK(!allowed("D2"));
    CHECK(allowed("E1"));
    CHECK(allowed("E2"));
    CHECK(!allowed("E3"));
    CHECK(allowed("F1"));
    CHECK(!allowed("F2"));
    CHECK(allowed("G1"));
    CHECK(!allowed("G2"));
    q = rule_at(CR_VALID, "A1");
    CHECK(ca_valid_item(tc_b, q, 1, item, sizeof item));
    CHECK_STR(item, "green");
    CHECK(!ca_valid_item(tc_b, q, 3, item, sizeof item));
    q = rule_at(CR_VALID, "E1");
    CHECK(ca_valid_item(tc_b, q, 1, item, sizeof item));
    CHECK_STR(item, "x y");
    CHECK(!ca_valid_item(tc_b, q, 2, item, sizeof item));
    /* the list moves */
    shift(0, 0, 0, 1);
    CHECK_STR(word(CR_VALID, "E2", "list"), "=H2:H4");
    round_trip();
    tc_close();
}

/* ================= filters ================= */

static void list(void)
{
    static const char *const rows[] = {
        "Name", "Team", "Sum", "Ann", "red", "10", "Bob", "blue", "20",
        "Cy", "red", "30", "Dee", "blue", "", "Eve", "red", "50"
    };
    char cell[8];
    u16 i;

    for (i = 0; i < 18; i++) {
        gus_fmt(cell, sizeof cell, "%c%u", 'A' + i % 3, i / 3 + 1U);
        if (rows[i][0])
            tc_type(cell, rows[i]);
    }
}

/* The rows that show of 1 to 9. */
static const char *shown(void)
{
    static char buf[10];
    const CaSheet *s = ca_sheet(tc_b, tc_b->order[0]);
    u16 i, n = 0;

    for (i = 0; i < 9; i++)
        if (!ca_hidden(s, i))
            buf[n++] = (char)('1' + i);
    buf[n] = 0;
    return buf;
}

static void sift(u8 col, const char *text)
{
    ca_begin(&ed, tc_doc);
    ca_filter_column(&ed, tc_b->order[0], col, text);
    ca_filter_apply(&ed, tc_b->order[0]);
    CHECK_EQ(ca_end(&ed), GE_OK);
}

static void t_filter(void)
{
    CaSheet *s;
    FmRange r;
    u32 sum;

    tc_new();
    list();
    s = ca_sheet(tc_b, tc_b->order[0]);
    tc_range("A1:C6", &r);
    ca_begin(&ed, tc_doc);
    ca_filter_on(&ed, &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(shown(), "123456789");
    sift(1, "op=eq a=red");
    CHECK_STR(shown(), "1246789");
    sift(2, "op=top a=2");
    CHECK_STR(shown(), "146789");
    CHECK_EQ(ca_row_shown(s, 1, 0), 3);
    CHECK_EQ(ca_row_shown(s, 2, 1), 0);
    CHECK_EQ(ca_row_step(s, 0, 2), 5);
    CHECK_EQ(ca_row_step(s, 5, -2), 0);
    CHECK_EQ(ca_row_step(s, 5, -9), 0);
    CHECK_EQ(ca_rows_shown(s, 0, 8), 6);
    round_trip();
    sum = tc_sum(tc_b, 0);
    shift(0, 0, 0, 1);
    CHECK_STR(shown(), "125789");
    shift(0, 1, 3, 1);                  /* a row that is hidden */
    CHECK_STR(shown(), "1246789");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(shown(), "146789");
    CHECK_EQ(tc_sum(tc_b, 0), sum);
    /* rows that came later belong to it */
    sift(2, NULL);
    tc_type("A7", "Flo");
    tc_type("B7", "blue");
    sift(1, "op=eq a=red");
    CHECK_STR(shown(), "124689");
    CHECK(ca_filter_get(tc_b, 0, &r));
    CHECK_EQ(r.r1, 6);
    sift(2, "op=blank");
    CHECK_STR(shown(), "189");
    ca_begin(&ed, tc_doc);
    ca_filter_off(&ed, 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(shown(), "123456789");
    CHECK(s->hide == NULL);
    CHECK(ca_rules(tc_b) == NULL);
    /* the list goes, and its hidden rows show again */
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(shown(), "189");
    shift(0, 1, 0, 7);
    CHECK_STR(shown(), "123456789");
    CHECK(!ca_filter_get(tc_b, 0, &r));
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(shown(), "189");
    tc_close();
}

/* ================= subtotals ================= */

static void t_subtotal(void)
{
    static const u16 by_team[5] = { 1, 3, 0, 2, 4 };
    CaSubtotal how;
    FmRange r;
    u32 sum;

    tc_new();
    list();
    tc_type("C5", "40");
    tc_type("E1", "=C6");
    tc_range("A2:C6", &r);
    ca_begin(&ed, tc_doc);
    ca_permute(&ed, &r, by_team, 5);
    CHECK_EQ(ca_end(&ed), GE_OK);
    sum = tc_sum(tc_b, 0);
    memset(&how, 0, sizeof how);
    tc_range("A1:C6", &how.r);
    how.key = 1;
    how.func = 9;
    how.sums[0] = 1 << 2;
    how.total = "%s Total";
    how.grand = "Grand Total";
    ca_begin(&ed, tc_doc);
    CHECK_EQ(ca_subtotal(&ed, &how), GE_OK);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("B4"), "blue Total");
    CHECK_STR(tc_src("C4"), "=SUBTOTAL(9,C2:C3)");
    CHECK_STR(tc_val("C4"), "60");
    CHECK_STR(tc_val("B8"), "red Total");
    CHECK_STR(tc_val("C8"), "90");
    CHECK_STR(tc_val("B9"), "Grand Total");
    CHECK_STR(tc_val("C9"), "150");             /* and not the subtotals */
    CHECK_STR(tc_src("E1"), "=C7");
    CHECK_EQ(ca_fold_mark(tc_b, 0, 3), '-');
    CHECK_EQ(ca_fold_mark(tc_b, 0, 4), 0);
    round_trip();
    /* folding */
    ca_begin(&ed, tc_doc);
    CHECK_EQ(ca_fold(&ed, 0, 2, -1), GE_OK);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(shown(), "1456789");
    CHECK_EQ(ca_fold_mark(tc_b, 0, 3), '+');
    tc_calc();
    CHECK_STR(tc_val("C9"), "150");             /* 9 counts folded rows */
    ca_begin(&ed, tc_doc);
    ca_fold_level(&ed, 0, 2);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(shown(), "1489");
    ca_begin(&ed, tc_doc);
    ca_fold_level(&ed, 0, 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(shown(), "19");
    /* another function: the old ones go first */
    how.r.r1 = 8;
    how.func = 4;
    ca_begin(&ed, tc_doc);
    CHECK_EQ(ca_subtotal(&ed, &how), GE_OK);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_calc();
    CHECK_STR(shown(), "123456789");
    CHECK_STR(tc_val("C8"), "50");
    CHECK_STR(tc_src("C9"), "=SUBTOTAL(4,C2:C8)");
    CHECK_EQ(ca_rules(tc_b)->n, 3);
    ca_begin(&ed, tc_doc);
    CHECK_EQ(ca_subtotal_remove(&ed, &how.r), 3);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_EQ(tc_sum(tc_b, 0), sum);
    /* a filter: only the rows that show count */
    tc_type("C8", "=SUBTOTAL(9,C2:C6)");
    tc_type("C9", "=SUM(C2:C6)");
    tc_range("A1:C6", &r);
    ca_begin(&ed, tc_doc);
    ca_filter_on(&ed, &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
    sift(1, "op=eq a=blue");
    tc_calc();
    CHECK_STR(tc_val("C8"), "60");
    CHECK_STR(tc_val("C9"), "150");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    tc_calc();
    CHECK_STR(tc_val("C8"), "150");
    tc_close();
}

/* ================= SPARK ================= */

#ifdef GUS_FULL
static void t_spark(void)
{
    char cell[8], text[8];
    u16 i;

    tc_new();
    for (i = 0; i < 8; i++) {
        gus_fmt(cell, sizeof cell, "A%u", i + 1U);
        gus_fmt(text, sizeof text, "%u", i);
        tc_type(cell, text);
    }
    tc_type("C1", "=SPARK(A1:A8)");
    tc_type("C2", "=SPARK(A1:A8,4)");
    tc_type("C3", "=SPARK(A1:A10)");
    tc_type("C4", "=SPARK(B1:B3)");
    tc_type("C5", "=SPARK(A1:A8,500)");
    tc_type("C6", "=LEN(SPARK(A1:A8192))");
    tc_calc();
    CHECK_STR(tc_val("C1"), "_.-:=+*#");
    CHECK_STR(tc_val("C2"), ".:+#");
    CHECK_STR(tc_val("C3"), "_.-:=+*#  ");
    CHECK_STR(tc_val("C4"), "   ");
    CHECK_STR(tc_val("C5"), "#NUM!");
    CHECK_STR(tc_val("C6"), "48");
    tc_type("A8", "-1");
    tc_calc();
    CHECK_STR(tc_val("C1")+ 7, "_");
    round_trip();
    tc_close();
}
#endif

int main(void)
{
    CHECK_EQ(mem_init(200000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_notes);
    GT_RUN(t_protect);
    GT_RUN(t_conditions);
    GT_RUN(t_formats);
    GT_RUN(t_valid);
    GT_RUN(t_filter);
    GT_RUN(t_subtotal);
#ifdef GUS_FULL
    GT_RUN(t_spark);
#endif
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
