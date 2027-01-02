/* t_calc_lite.c -- one numbering of the functions of formulas for both editions. The
 * edition for DOS, GUS-Lite, has not all functions, but it knows them: formulas with
 * them are read, shown, copied and saved, and give #LITE!. On DOS this test is
 * GUS-Lite, elsewhere Full; what one writes the other reads here as the lines of
 * t_lite.h. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "form_int.h"
#include "t_lite.h"

#define ROOM 14000U

#ifdef GUS_FULL
#define HAS 1
#else
#define HAS 0
#endif

/* Each function that only Full has, in the order of their numbers, and something that
 * both have at the end. They stand in column E from row 1. */
static const struct {
    const char *name, *text;
} funcs[] = {
    { "ACOSH", "=ACOSH(A2)" },
    { "ADDRESS", "=ADDRESS(2,3)" },
    { "ASINH", "=ASINH(A2)" },
    { "ATANH", "=ATANH(0.5)" },
    { "AVEDEV", "=AVEDEV(A1:A5)" },
    { "AVERAGEIFS", "=AVERAGEIFS(A1:A5,B1:B5,\">4\")" },
    { "BIN2DEC", "=BIN2DEC(1011)" },
    { "CLEAN", "=CLEAN(C2)" },
    { "COMBIN", "=COMBIN(7,A2)" },
    { "CORREL", "=CORREL(A1:A5,B1:B5)" },
    { "COSH", "=COSH(A1)" },
    { "COUNTIFS", "=COUNTIFS(A1:A5,\">1\",B1:B5,\"<10\")" },
    { "COVAR", "=COVAR(A1:A5,B1:B5)" },
    { "CUMIPMT", "=CUMIPMT(1%,12,1000,1,3,0)" },
    { "CUMPRINC", "=CUMPRINC(1%,12,1000,1,3,0)" },
    { "DATEDIF", "=DATEDIF(C1,C1+40,\"d\")" },
    { "DAYS360", "=DAYS360(C1,C1+40)" },
    { "DB", "=DB(1000,100,5,1)" },
    { "DEC2BIN", "=DEC2BIN(A5)" },
    { "DEC2HEX", "=DEC2HEX(255,4)" },
    { "DEVSQ", "=DEVSQ(A1:A5)" },
    { "EFFECT", "=EFFECT(5%,4)" },
    { "FIXED", "=FIXED(1234.5,1)" },
    { "FORECAST", "=FORECAST(3,B1:B5,A1:A5)" },
    { "FREQUENCY", "=FREQUENCY(A1:A5,4)" },
    { "GCD", "=GCD(12,18)" },
    { "GEOMEAN", "=GEOMEAN(A1:A3)" },
    { "HARMEAN", "=HARMEAN(A1:A3)" },
    { "HEX2DEC", "=HEX2DEC(\"FF\")" },
    { "INDIRECT", "=INDIRECT(\"A\"&A2)" },
    { "INTERCEPT", "=INTERCEPT(B1:B5,A1:A5)" },
    { "ISEVEN", "=ISEVEN(A2)" },
    { "ISNONTEXT", "=ISNONTEXT(C2)" },
    { "ISODD", "=ISODD(A2)" },
    { "ISOWEEKNUM", "=ISOWEEKNUM(C1)" },
    { "ISREF", "=ISREF(A1)" },
    { "LCM", "=LCM(4,6)" },
    { "MDETERM", "=MDETERM(A1:B2)" },
    { "MINVERSE", "=MINVERSE(A1:B2)" },
    { "MIRR", "=MIRR({-100,60,70},5%,6%)" },
    { "MMULT", "=MMULT(A1:B2,A2:B3)" },
    { "MODE", "=MODE(1,2,2,3)" },
    { "MROUND", "=MROUND(A5,3)" },
    { "NETWORKDAYS", "=NETWORKDAYS(C1,C1+9)" },
    { "NOMINAL", "=NOMINAL(5%,4)" },
    { "OFFSET", "=OFFSET(A1,2,1)" },
    { "PERCENTILE", "=PERCENTILE(A1:A5,0.3)" },
    { "PERCENTRANK", "=PERCENTRANK(A1:A5,4)" },
    { "PERMUT", "=PERMUT(5,2)" },
    { "QUARTILE", "=QUARTILE(A1:A5,1)" },
    { "RAND", "=RAND()<2" },
    { "RANDBETWEEN", "=RANDBETWEEN(3,3)" },
    { "RSQ", "=RSQ(B1:B5,A1:A5)" },
    { "SINH", "=SINH(A1)" },
    { "SLOPE", "=SLOPE(B1:B5,A1:A5)" },
    { NULL, "=SUBTOTAL(9,A1:A5)" },
    { "SUMIFS", "=SUMIFS(A1:A5,B1:B5,\">4\")" },
    { "TANH", "=TANH(A1)" },
    { "TEXTJOIN", "=TEXTJOIN(\"-\",TRUE,A1:A3)" },
    { "TRANSPOSE", "=TRANSPOSE(A1:B2)" },
    { "TYPE", "=TYPE(A1)" },
    { "WEEKNUM", "=WEEKNUM(C1)" },
    { "WORKDAY", "=WORKDAY(C1,9)" },
    { "YEARFRAC", "=YEARFRAC(C1,C1+40)" },
    { "SPARK", "=SPARK(A1:A5)" }
};

/* The data, and formulas that use those above. */
static const char *const others[] = {
    "A1\t1", "A2\t2", "A3\t4", "A4\t7", "A5\t11",
    "B1\t3", "B2\t5", "B3\t9", "B4\t8", "B5\t20",
    "C1\t46083", "C2\t\"x y",
    "F1\t=E55*10",                      /* of SLOPE */
    "F2\t=IFERROR(E55,-1)",
    "F3\t=F2+1",
    "F4\t=IF(A1=1,A2,SLOPE(B1:B5,A1:A5))",
    "F5\t=ISERR(E55)",
    "F6\t=ISNA(E55)",
    "F7\t=IFNA(E55,3)",
    "F8\t=IFERROR(SLOPE(B1:B5,A1:A5),-2)+1",
    "F9\t=COUNT(E1:E64)",
    "G1\t=ARRAY(2,2,TRANSPOSE(A1:B2))",
    "H1\t=ARRAYPART(0,1)",
    "G2\t=ARRAYPART(1,0)",
    "H2\t=ARRAYPART(1,1)",
    NULL
};

static char *all;                       /* ROOM bytes: a file */

/* Whether an entry of a table is the rest of the line before. */
#define GOES_ON(line) (*(line) != NULL && (*(line))[0] == 1)

/* Puts the lines of a table together. */
static u16 join(const char *const *line, const char *eol)
{
    u16 n = 0;

    for (; *line; line++) {
        n = (u16)(n + gus_strlcpy(all + n, *line + GOES_ON(line), (u16)(ROOM - n)));
        if (!GOES_ON(line + 1))
            n = (u16)(n + gus_strlcpy(all + n, eol, (u16)(ROOM - n)));
    }
    CHECK(n < ROOM - 1);
    return n;
}

static CaBook *load(u16 n)
{
    IoRd r;
    void *model = NULL;

    io_rd_mem(&r, (const u8 *)all, n);
    CHECK_EQ(ca_gc_load(&model, &r), GE_OK);
    if (model == NULL)
        exit(GT_END());
    return model;
}

static u16 save(CaBook *b)
{
    IoWr w;

    io_wr_mem(&w, (u8 *)all, ROOM - 1);
    CHECK_EQ(ca_gc_save(b, &w, 0), GE_OK);
    all[w.len] = 0;
    return w.len;
}

static void calc(CaBook *b)
{
    while (ca_calc_slice(b, os_ticks(), 1000))
        ;
}

static const char *val(CaBook *b, const char *cell)
{
    static char buf[300];
    CaCell c;
    FmRange r;

    CHECK_EQ(ca_range_parse(b, cell, b->order[0], &r), GE_OK);
    (void)ca_st_value(&ca_sheet(b, r.sheet)->st, r.r0, r.c0, &c);
    (void)ca_show(b, ca_sheet(b, r.sheet), r.c0, &c, 0, buf, sizeof buf, NULL);
    return buf;
}

static const char *src(CaBook *b, const char *cell)
{
    static char buf[FM_SRC_MAX];
    CaCell c;
    FmRange r;
    FmCell at;

    CHECK_EQ(ca_range_parse(b, cell, b->order[0], &r), GE_OK);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    (void)ca_st_read(&ca_sheet(b, r.sheet)->st, r.r0, r.c0, &c);
    ca_edit_text(b, &at, &c, buf);
    return buf;
}

/* Whether `all` has the lines of a table. If not it is left as a file. */
static void same(const char *const *line, u16 n, const char *path)
{
    const char *p = all;
    OsFile f;
    u16 k;

    for (; *line; line++) {
        k = (u16)strlen(*line + GOES_ON(line));
        if (strncmp(p, *line + GOES_ON(line), k) != 0 ||
            (!GOES_ON(line + 1) && p[k] != '\n'))
            break;
        p += k + !GOES_ON(line + 1);
    }
    if (*line == NULL && p == all + n) {
        gt_checks++;
        return;
    }
    GT_FAIL_AT();
    printf("%s is not as in t_lite.h, from: %.60s\n", path, p);
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    (void)os_write(f, all, n);
    os_close(f);
}

/* The workbook as somebody would write it down. */
static CaBook *typed(void)
{
    u16 i, n;

    n = gus_strlcpy(all, "%gus calc 1\n%sheet 0 Data\n", ROOM);
    for (i = 0; others[i]; i++)
        n = (u16)(n + gus_fmt(all + n, (u16)(ROOM - n), "%s\n", others[i]));
    for (i = 0; i < GUS_COUNT(funcs); i++)
        n = (u16)(n + gus_fmt(all + n, (u16)(ROOM - n), "E%u\t%s\n", i + 1U,
                              funcs[i].text));
    return load(n);
}

/* ================= tests ================= */

/* Numbers, names, text and code. */
static void t_known(void)
{
    static const FmCell at = { 0, 4, 0 };
    u8 code[80];
    char text[80];
    FmHost h;
    u16 i, n;
    int id;

    memset(&h, 0, sizeof h);
#ifdef GUS_FULL
    ca_func_add();
#endif
    CHECK_EQ(GUS_COUNT(funcs), 65);
    CHECK_EQ(fm_code_version(), FM_CODE_VERSION);
    for (i = 0; i < GUS_COUNT(funcs); i++) {
        CHECK_EQ(fm_compile(&h, &at, funcs[i].text, code, &n, NULL), GE_OK);
        CHECK_EQ(fm_source(&h, &at, code, n, text), GE_OK);
        CHECK_STR(text, funcs[i].text);
        if (funcs[i].name == NULL) {
            CHECK(fm_code_lacks(code, n) == NULL);
            continue;
        }
        id = fm_func_find(funcs[i].name, (u16)strlen(funcs[i].name));
        CHECK_EQ(id, MORE_FIRST + (int)i);
        CHECK_EQ(fm_func_lacks(funcs[i].name, (u16)strlen(funcs[i].name)), !HAS);
        if (HAS)
            CHECK(fm_code_lacks(code, n) == NULL);
        else
            CHECK_STR(fm_code_lacks(code, n), funcs[i].name);
    }
    CHECK_EQ(fm_func_lacks("SUM", 3), 0);
    CHECK_EQ(fm_func_lacks("IF", 2), 0);
    CHECK_EQ(fm_func_lacks("NOSUCH", 6), 0);
    CHECK_EQ(fm_func_lacks("SPAR", 4), 0);
    /* as in Full: the number of arguments counts */
    CHECK_EQ(fm_compile(&h, &at, "=SLOPE(A1:A5)", code, &n, NULL), GE_FORMAT);
    CHECK_EQ(fm_compile(&h, &at, "=#LITE!", code, &n, NULL), GE_FORMAT);
}

static void values(CaBook *b, int lite)
{
    char cell[8];
    u16 i;

    for (i = 0; i < GUS_COUNT(funcs); i++) {
        gus_fmt(cell, sizeof cell, "E%u", i + 1U);
        CHECK_STR(src(b, cell), funcs[i].text);
        if (funcs[i].name == NULL) {
            CHECK_STR(val(b, cell), "25");
        } else if (lite) {
            CHECK_STR(val(b, cell), "#LITE!");
        } else if (val(b, cell)[0] == '#') {
            GT_FAIL_AT();
            printf("%s is %s\n", funcs[i].text, val(b, cell));
        }
    }
    CHECK_STR(val(b, "F1"), lite ? "#LITE!" : "15.1515151515152");
    CHECK_STR(val(b, "F2"), lite ? "-1" : "1.51515151515152");
    CHECK_STR(val(b, "F3"), lite ? "0" : "2.51515151515152");
    CHECK_STR(val(b, "F4"), "2");
    CHECK_STR(val(b, "F5"), lite ? "TRUE" : "FALSE");
    CHECK_STR(val(b, "F6"), "FALSE");
    CHECK_STR(val(b, "F7"), lite ? "#LITE!" : "1.51515151515152");
    CHECK_STR(val(b, "F8"), lite ? "-1" : "2.51515151515152");
    CHECK_STR(val(b, "G1"), lite ? "#LITE!" : "1");
    CHECK_STR(val(b, "H2"), lite ? "#LITE!" : "5");
}

static void t_values(void)
{
    CaBook *b = typed();

    calc(b);
    values(b, !HAS);
    CHECK_EQ(b->lite, !HAS);
#ifdef GUS_FULL
    same(full_gc, save(b), "full.gc");
#else
    same(lite_gc, save(b), "lite.gc");
#endif
    ca_book_free(b);
}

/* Full, Lite, Full: no formula is lost, and the values are right again. The step of
 * Full is done on Unix and that of Lite on DOS; each begins with what the other has
 * written. */
static void t_round(void)
{
    CaBook *b;

#ifdef GUS_FULL
    b = load(join(lite_gc, "\n"));
    CHECK(ca_calc_pending(b));          /* its values are not to be trusted */
    CHECK_EQ(b->sources, 0);            /* its code is */
    CHECK_STR(val(b, "F2"), "-1");
    calc(b);
    CHECK_EQ(b->lite, 0);
    values(b, 0);
    same(full_gc, save(b), "full.gc");
#else
    b = load(join(full_gc, "\n"));
    CHECK(!ca_calc_pending(b));
    CHECK_EQ(b->sources, 0);
    values(b, 0);                       /* right as long as nothing changes */
    CHECK_EQ(b->lite, 0);
    same(full_gc, save(b), "full.gc");
    ca_calc_all(b);
    calc(b);
    CHECK_EQ(b->lite, 1);
    values(b, 1);
    same(lite_gc, save(b), "lite.gc");
    ca_book_free(b);
    b = load(join(lite_gc, "\n"));      /* what it wrote itself it trusts */
    CHECK(!ca_calc_pending(b));
    CHECK_EQ(b->lite, 1);
    same(lite_gc, save(b), "lite.gc");
#endif
    ca_book_free(b);
}

/* A file of GUS-Lite 0.2.0 has code with other numbers: its text counts. */
static void t_old_file(void)
{
    CaBook *b = load(join(old_gc, "\r\n"));

    CHECK_EQ(b->sources, 1);
    CHECK(ca_calc_pending(b));
    calc(b);
    CHECK_STR(src(b, "C1"), "=SUBTOTAL(9,A1:A3)");
    CHECK_STR(val(b, "C1"), "7");
    CHECK_STR(src(b, "C2"), "=SLOPE(B1:B3,A1:A3)");
    CHECK_STR(val(b, "C2"), HAS ? "2" : "#LITE!");
    CHECK_STR(src(b, "C3"), "=SPARK(A1:A3)");
    CHECK_STR(val(b, "C3"), HAS ? "_-#" : "#LITE!");
    CHECK_STR(val(b, "C4"), HAS ? "20" : "-1");
    CHECK_STR(src(b, "C5"), "=MMULT(A1:B2,A2:B3)");
    CHECK_STR(val(b, "C5"), HAS ? "14" : "#LITE!");
    CHECK_STR(val(b, "C6"), "14");
    ca_book_free(b);
}

static int told;
static void look(void)
{
    int y;

    for (y = 0; y < 25; y++)
        told |= tk_shows(y, "another version of GUS has made them");
}

/* Its journal has operations with that code: none of them is taken, the user is told,
 * and it is kept beside the document. */
static void t_old_journal(void)
{
    static const Step ok[] = { { 0, 0, look }, { SK_ENTER, 0, 0 } };
    char side[GUS_PATH_MAX], aside[GUS_PATH_MAX];
    DocOpenInfo info;
    OsStat st;
    CaBook *b;
    Doc *doc;
    OsFile f;
    int i;

    for (i = 0; i < 2; i++) {
        (void)join(old_gc, "\r\n");
        cw_write("old.gc", all);
        CHECK_EQ(os_path_sidecar(side, sizeof side, "old.gc", 'j'), GE_OK);
        CHECK_EQ(jr_alt_path(aside, sizeof aside, side, 'o'), GE_OK);
        (void)os_remove(aside);
        f = os_open(side, OS_WR | OS_CREATE | OS_TRUNC);
        CHECK(f >= 0);
        CHECK_EQ(os_write(f, old_gcj, sizeof old_gcj), sizeof old_gcj);
        os_close(f);
        cw_open_mem();
        if (i == 0) {
            CHECK_EQ(doc_open(&doc, &ca_doctype, "old.gc", 0, &info), GE_OK);
            CHECK_EQ(info.journal_dropped, DOC_DROPPED_OLD);
            CHECK_EQ(info.recovered, 0);
            CHECK_EQ(info.recovered_ops, 0);
            b = doc_model(doc);
            calc(b);
            CHECK_STR(src(b, "D1"), "");
            CHECK_STR(src(b, "D2"), "");
            CHECK_STR(val(b, "C6"), "14");
            doc_discard(doc);
        } else {
            told = 0;
            ASKING(ok, CHECK_EQ(app_open("old.gc"), GE_OK));
            CHECK(told);
            CHECK_STR(cw_text("D1"), "");
            CHECK_STR(cw_show("C1"), "7");
            cw_cmd(CMD_WINDOW_CLOSE, NULL);
        }
        cw_close();
        CHECK_EQ(os_stat(aside, &st), GE_OK);
        CHECK_EQ((long)st.size, (long)sizeof old_gcj);
    }
}

/* ---- the window, and a function that no edition has ---- */

/* So that what Lite does is tested on all targets. */
static const FmFuncDef lacking[] = {
    { "ZLITE", 1, 2, 0, 0, NULL },
    { "ZLITEARR", 0, 2, FMF_AREA | FMF_ARRAY, 0, NULL }
};

static void begin(void)
{
    cw_open_mem();
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
}

static void end(void)
{
    static const Step no[] = { { 'n', 0, 0 } };

    ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    cw_close();
}

static void t_error(void)
{
    static const char *const f[][2] = {
        { "=ZLITE(1)", "#LITE!" }, { "=ZLITE(1/0)", "#LITE!" },
        { "=1+ZLITE(1)*2", "#LITE!" }, { "=-ZLITE(1)", "#LITE!" },
        { "=SUM(1,ZLITE(1))", "#LITE!" }, { "=1/0+ZLITE(1)", "#DIV/0!" },
        { "=IFERROR(ZLITE(1),5)", "5" }, { "=IFNA(ZLITE(1),5)", "#LITE!" },
        { "=ISERROR(ZLITE(1))", "TRUE" }, { "=ISERR(ZLITE(1))", "TRUE" },
        { "=ISNA(ZLITE(1))", "FALSE" }, { "=IF(FALSE,ZLITE(1),3)", "3" },
        { "=COUNT(ZLITE(1),2)", "1" }, { "=ZLITEARR()", "#LITE!" },
        { "=ZLITEARR(A1:A3*2,{1,2})&\"x\"", "#LITE!" },
        { "=SUM(1,IFERROR(ZLITEARR(A1:A3+1),2),A1:A3)", "9" },
        { "=SUMPRODUCT(IFERROR(ZLITE(A1:A3),2))", "2" },
        { "=ARRAY(1,1,SUM(IFERROR(ZLITE(A1:A3),2)))", "2" },
        { "=LEN(\"a\")&ZLITE(\"b\",\"c\")&\"d\"", "#LITE!" }
    };
    char cell[8];
    CaBook *b;
    IoWr w;
    u16 i, n;

    n = gus_strlcpy(all, "%gus calc 1\n%sheet 0 S\nA1\t1\nA2\t2\nA3\t3\n", ROOM);
    for (i = 0; i < GUS_COUNT(f); i++)
        n = (u16)(n + gus_fmt(all + n, (u16)(ROOM - n), "B%u\t%s\n", i + 1U,
                              f[i][0]));
    b = load(n);
    calc(b);
    for (i = 0; i < GUS_COUNT(f); i++) {
        gus_fmt(cell, sizeof cell, "B%u", i + 1U);
        if (strncmp(f[i][0], "=ARRAY(", 7) != 0)    /* shown in braces */
            CHECK_STR(src(b, cell), f[i][0]);
        CHECK_STR(val(b, cell), f[i][1]);
    }
    CHECK_EQ(b->lite, 1);
    (void)save(b);
    CHECK(strstr(all, " #LITE!\n") != NULL && strstr(all, "%check ") != NULL);
    /* other programs do not know it */
    io_wr_mem(&w, (u8 *)all, ROOM - 1);
    CHECK_EQ(ca_csv_save(b, 0, NULL, &w, ',', 0), GE_OK);
    all[w.len] = 0;
    CHECK(strncmp(all, "1,#NAME?\n", 9) == 0 && strstr(all, "LITE!") == NULL);
#ifdef GUS_FULL
    io_wr_mem(&w, (u8 *)all, ROOM - 1);
    CHECK_EQ(ca_other_save(b, 0, NULL, &w, CF_SLK), GE_OK);
    all[w.len] = 0;
    CHECK(strstr(all, "K#NAME?") != NULL && strstr(all, "K#LITE!") == NULL);
#endif
    ca_book_free(b);
    /* without such a function the file has no mark */
    b = load(gus_strlcpy(all, "%gus calc 1\n%sheet 0 S\nA1\t=1+1\n", ROOM));
    calc(b);
    (void)save(b);
    CHECK_EQ(b->lite, 0);
    CHECK(strstr(all, "#LITE!") == NULL && strstr(all, "%check ") != NULL);
    ca_book_free(b);
}

#define LAST 24

static void t_last_line(void)
{
    begin();
    cw_type("=ZLITE(1)\n");
    cw_type("=A1+1\n7\n");
    CHECK_STR(cw_show("A2"), "#LITE!");
    CHECK(!tk_shows(LAST, "GUS-Lite"));
    cw_go("A1");
    CHECK(tk_shows(LAST, "ZLITE is not in GUS-Lite"));
    cw_go("A2");
    CHECK(tk_shows(LAST, "A function in a cell that this one uses is not in GUS-Lite"));
    cw_go("A3");
    CHECK(!tk_shows(LAST, "GUS-Lite"));
    /* it comes and goes under the cursor */
    cw_go("B1");
    cw_type("=if(a3=7,1,zlite(2))\n");
    cw_go("B1");
    CHECK(!tk_shows(LAST, "GUS-Lite"));
    cw_go("A1");
    CHECK(tk_shows(LAST, "ZLITE is not"));
    cw_type("5");
    tk_type(SK_ENTER);
    cw_go("A1");
    CHECK(!tk_shows(LAST, "GUS-Lite"));
    CHECK_STR(cw_show("A2"), "6");
#ifndef GUS_FULL
    cw_go("C1");
    cw_type("=slope(a1:a3,b1:b3)\n");
    cw_go("C1");
    CHECK(tk_shows(LAST, "SLOPE is not in GUS-Lite"));
    CHECK_STR(cw_show("C1"), "#LITE!");
#endif
    CHECK(tk_consistent());
    end();
}

/* The cells on the clipboard, and values only. */
static void t_clipboard(void)
{
    static const Step no[] = { { 'n', 0, 0 } };

    begin();
    cw_type("=ZLITE(B1)\n");
    cw_go("A1");
    cw_cmd(CMD_EDIT_COPY, NULL);
    cw_go("C3");
    cw_cmd(CMD_EDIT_PASTE, NULL);
    CHECK_STR(cw_text("C3"), "=ZLITE(D3)");
    cw_go("D5");
    cw_cmd(CMD_CALC_PASTEVALUES, NULL);
    CHECK_STR(cw_show("D5"), "#LITE!");
    CHECK_STR(cw_text("D5"), "#LITE!");
    /* from a workbook that is closed: as another session has it */
    cw_go("A1");
    cw_cmd(CMD_EDIT_COPY, NULL);
    ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
    cw_cmd(CMD_CALC_PASTEVALUES, NULL);
    CHECK_STR(cw_show("A1"), "#LITE!");
    cw_go("B2");
    cw_cmd(CMD_EDIT_PASTE, NULL);
    CHECK_STR(cw_text("B2"), "=ZLITE(C2)");
    CHECK_STR(cw_show("B2"), "#LITE!");
    end();
}

static int shown(const char *text)
{
    int y;

    for (y = 0; y < 25; y++)
        if (tk_shows(y, text))
            return 1;
    return 0;
}

/* The helper of the entry line marks them. */
static void t_helper(void)
{
    begin();
    ca_fhelp_ms = 0;                    /* each key is a pause */
    cw_type("=slo");
    CHECK_EQ(shown("SLOPE(range y, range x)  #LITE!"), !HAS);
    CHECK_EQ(shown("SLOPE is not in GUS-Lite"), !HAS);
    CHECK_EQ(shown("SLOPE(range y, range x)"), 1);
    tk_type(SK_TAB);
    CHECK_STR(cw_win()->text, "=SLOPE(");
    CHECK_EQ(shown("SLOPE(range y, range x)  #LITE!"), !HAS);
    CHECK(shown("range y: "));
    cw_type("1,2,");                    /* too many: what it does */
    CHECK_EQ(shown("SLOPE is not in GUS-Lite"), !HAS);
    tk_type(SK_ESC);
    cw_type("=su");
    CHECK(shown("SUM(") && !shown("SUM(number, ...)  #LITE!"));
    CHECK_EQ(shown("SUMIFS(") && shown("#LITE!"), !HAS);
    tk_type(SK_ESC);
    tk_type(SK_ESC);
    ca_fhelp_ms = CA_FHELP_MS;
    cw_type("1\n");
    end();
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    cw_open_mem();
    all = (char *)mem_palloc(ROOM);
    CHECK(all != NULL);
    GT_RUN(t_known);
    GT_RUN(t_values);
    GT_RUN(t_round);
    GT_RUN(t_old_file);
    CHECK_EQ(fm_func_add(lacking, 2), GE_OK);
    GT_RUN(t_error);
    mem_pfree(all);
    cw_close();
    GT_RUN(t_old_journal);
    GT_RUN(t_last_line);
    GT_RUN(t_clipboard);
    GT_RUN(t_helper);
    tk_end();
    return GT_END();
}
