/* t_calc_imp.c -- files of other spreadsheets: WK1, SYLK, dBase, sc (CA-19).
 * On DOS those filters are not there. */
#include "t_calc.h"
#ifndef GUS_DOS
#include "ca_more.h"
#include "ca_ui.h"
#include <stdlib.h>

#define ROOM 30000U
static u8 *file;                /* a file, as bytes */
static u32 file_len;

static void save(CaBook *b, int fmt, const FmRange *r)
{
    static u8 buf[512];
    OsFile f = os_open("out.bin", OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;
    i16 n;

    io_wr_file(&w, f, buf, sizeof buf);
    CHECK_EQ(ca_other_save(b, b->order[0], r, &w, fmt), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
    f = os_open("out.bin", OS_RD);
    n = os_read(f, file, ROOM);
    os_close(f);
    CHECK(n > 0);
    file_len = (u32)n;
}

static int load(CaBook **b, int fmt, CaImp *im)
{
    IoRd r;

    io_rd_mem(&r, file, file_len);
    return ca_other_book(b, &r, fmt, im);
}

/* What the reader makes of the file becomes tc_b, without a document. */
static void take(int fmt, u32 valued)
{
    CaImp im;

    CHECK_EQ(load(&tc_b, fmt, &im), GE_OK);
    CHECK_EQ(im.valued, valued);
    CHECK_EQ(im.lost, 0);
    while (ca_calc_slice(tc_b, 0, 0))
        ;
}

static void drop(void)
{
    ca_book_free(tc_b);
    tc_b = NULL;
}

static const char *const cells[][2] = {
    { "A1", "12" }, { "A2", "-2.5" }, { "A3", "1e10" }, { "A4", "70000" },
    { "B1", "Title" }, { "B2", "a \"b\"; c" }, { "B3", "'007" },
    { "B4", "\xE4\xF6\xFC" }, { "C1", "=A1+A2*2" }, { "C2", "=(A1+A2)*2" },
    { "C3", "=-A1^2" }, { "C4", "=-(A1^2)" }, { "C5", "=A1-(A2-A3)" },
    { "C6", "=A1/A2/2" }, { "C7", "=2^(A1-10)^2" },
    { "C8", "=SUM(A1:A4,5)" }, { "C9", "=$A$1+A$2+$A3" },
    { "C10", "=IF(A1>=12,\"yes\",\"no\")&B1" },
    { "C11", "=AND(A1>1,A2<0,NOT(A1=2))" }, { "C12", "=ROUND(A2,0)" },
    { "C13", "=PMT(0.01,12,-1000)" }, { "C14", "=MID(B1,2,3)" },
    { "C15", "=VLOOKUP(12,A1:B4,2)" }, { "C16", "=INDEX(A1:B4,2,1)" },
    { "C17", "=A1*50%" }, { "C18", "=1/0" }, { "C19", "=NA()" },
    { "C20", "=DATE(2026,12,29)" }, { "C21", "=YEAR(C20)" },
    { "C22", "=FIND(\"t\",B1,1)" }, { "C23", "=CHOOSE(2,A1,A2,A3)" },
    { "C24", "=TRUE" }, { "C25", "=PI()*A1" }, { "C26", "=STDEVP(A1:A3)" },
    { "C27", "=A1<>A2" }, { "C28", "=A1-A2+A3" }, { "C29", "=IRR(A1:A3,0.1)" },
    { "C30", "=REPLACE(B1,1,2,\"x\")" }, { "D1", "50%" },
    { "D2", "2026-12-29" }, { "E1", "=C1" }, { "E2", "=SUM(A1:A4)" }
};

static void fill(void)
{
    CaEdit e;
    FmRange r;
    CaCol col;
    u16 i;

    tc_new();
    for (i = 0; i < GUS_COUNT(cells); i++)
        tc_type(cells[i][0], cells[i][1]);
    ca_begin(&e, tc_doc);
    tc_range("A3:A4", &r);
    ca_format(&e, &r, "#,##0.00", 0, 0);
    tc_range("B1", &r);
    ca_format(&e, &r, NULL, CL_ALIGN, FM_ALIGN_CENTER);
    memset(&col, 0, sizeof col);
    col.width = 23;
    ca_col(&e, r.sheet, 1, &col);
    CHECK_EQ(ca_end(&e), GE_OK);
    tc_calc();
}

#define MANY GUS_COUNT(cells)
#define DAY 39                  /* D2 */
#define DAY2 27                 /* C20, which shows as its formula says */
static char want_val[MANY][80], want_src[MANY][80];

static void remember(void)
{
    u16 i;

    for (i = 0; i < MANY; i++) {
        gus_strlcpy(want_val[i], tc_val(cells[i][0]), 80);
        gus_strlcpy(want_src[i], tc_src(cells[i][0]), 80);
    }
}

static void compare(int sources)
{
    u16 i;

    for (i = 0; i < MANY; i++) {
        CHECK_STR(tc_val(cells[i][0]), want_val[i]);
        if (sources)
            CHECK_STR(tc_src(cells[i][0]), want_src[i]);
    }
}

/* ================= WK1 ================= */

static void t_wk1(void)
{
    CaBook *b;
    FmCell at;
    CaCell c;

    fill();
    remember();
    strcpy(want_val[DAY], "29-Dec-26"); /* the one with day, month, year */
    CHECK_STR(want_val[DAY2], "2026-12-29");
    strcpy(want_val[DAY2], "29-Dec-26");
    save(tc_b, CF_WK1, NULL);
    tc_close();
    take(CF_WK1, 0);
    compare(0);
    CHECK_STR(tc_src("C1"), "=A1+A2*2");
    CHECK_STR(tc_src("C2"), "=(A1+A2)*2");
    CHECK_STR(tc_src("C4"), "=-(A1^2)");
    CHECK_STR(tc_src("C5"), "=A1-(A2-A3)");
    CHECK_STR(tc_src("C7"), "=2^(A1-10)^2");
    CHECK_STR(tc_src("C9"), "=$A$1+A$2+$A3");
    CHECK_STR(tc_src("C14"), "=MID(B1,2,3)");
    CHECK_STR(tc_src("B3"), "'007");
    CHECK_EQ(ca_col_width(tc_b->sheet[0], 1), 23);
    tc_at("B1", &at);
    (void)ca_st_value(&tc_b->sheet[0]->st, at.row, at.col, &c);
    CHECK_EQ(ca_look_get(tc_b, c.look)->bits & CL_ALIGN, FM_ALIGN_CENTER);
    b = tc_copy(tc_b, 0);               /* and is a workbook like others */
    ca_compile_all(b);
    while (ca_calc_slice(b, 0, 0))
        ;
    CHECK_EQ(tc_sum(b, TC_VALUES), tc_sum(tc_b, TC_VALUES));
    ca_book_free(b);
    drop();
}

static u8 *put16(u8 *p, u16 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    return p + 2;
}

/* One formula of a file as 1-2-3 writes it, in B2. */
static const char *wk1_formula(const u8 *code, u16 n, u32 valued)
{
    static char buf[FM_SRC_MAX];
    u8 *p = file;
    u16 i;

    p = put16(put16(put16(p, 0), 2), 0x0406);
    p = put16(put16(p, 0x10), (u16)(15 + n));
    *p++ = 0x7F;
    p = put16(put16(p, 1), 1);
    for (i = 0; i < 6; i++)
        *p++ = 0;
    *p++ = 0x08;                        /* 3 */
    *p++ = 0x40;
    p = put16(p, n);
    memcpy(p, code, n);
    p = put16(put16(p + n, 1), 0);
    file_len = (u32)(p - file);
    take(CF_WK1, valued);
    strcpy(buf, tc_src("B2"));
    drop();
    return buf;
}

static void t_wk1_code(void)
{
    /* A1 as distances: column -1, row -1 */
#define A1 0x01, 0xFF, 0xBF, 0xFF, 0xBF
    static const u8 sum[] = {   /* @SUM($A$1..$C$3) */
        0x02, 0, 0, 0, 0, 2, 0, 2, 0, 0x50, 1, 3
    };
    static const u8 pmt[] = {   /* @PMT(A1,0.5,3) */
        A1, 0x00, 0, 0, 0, 0, 0, 0, 0xE0, 0x3F, 5, 3, 0, 0x38, 3
    };
    static const u8 mid[] = {   /* @MID("ab",1,A1) */
        6, 'a', 'b', 0, 5, 1, 0, A1, 0x49, 3
    };
    static const u8 choose[] = { A1, 5, 7, 0, 5, 8, 0, 0x30, 3, 3 };
    static const u8 index[] = { /* @INDEX($A$1..$C$3,1,2) */
        0x02, 0, 0, 0, 0, 2, 0, 2, 0, 5, 1, 0, 5, 2, 0, 0x62, 3
    };
    static const u8 year[] = { A1, 0x3E, 3 };
    static const u8 rate[] = { 5, 9, 0, 5, 4, 0, 5, 2, 0, 0x74, 3 };
    static const u8 term[] = { 5, 9, 0, 5, 4, 0, 5, 2, 0, 0x75, 3 };
    static const u8 cterm[] = { 5, 9, 0, 5, 4, 0, 5, 2, 0, 0x76, 3 };
    static const u8 neg[] = { A1, A1, 9, 8, 5, 2, 0, 0x0D, 3 };
    static const u8 logic[] = { A1, 0x16, A1, 0x14, 3 };
    static const u8 dsum[] = { A1, A1, A1, 0x5B, 3 };
    static const u8 bad[] = { 9, 9, 9 };

    CHECK_STR(wk1_formula(sum, sizeof sum, 0), "=SUM($A$1:$C$3)");
    CHECK_STR(wk1_formula(pmt, sizeof pmt, 0), "=-PMT(0.5,3,A1)");
    CHECK_STR(wk1_formula(mid, sizeof mid, 0), "=MID(\"ab\",2,A1)");
    CHECK_STR(wk1_formula(choose, sizeof choose, 0), "=CHOOSE(A1+1,7,8)");
    CHECK_STR(wk1_formula(index, sizeof index, 0), "=INDEX($A$1:$C$3,3,2)");
    CHECK_STR(wk1_formula(year, sizeof year, 0), "=YEAR(A1)-1900");
    CHECK_STR(wk1_formula(rate, sizeof rate, 0), "=(9/4)^(1/2)-1");
    CHECK_STR(wk1_formula(term, sizeof term, 0), "=NPER(4,-9,0,2)");
    CHECK_STR(wk1_formula(cterm, sizeof cterm, 0), "=LN(4/2)/LN(1+9)");
    CHECK_STR(wk1_formula(neg, sizeof neg, 0), "=-(A1+A1)^2");
    CHECK_STR(wk1_formula(logic, sizeof logic, 0), "=AND(NOT(A1),A1)");
    CHECK_STR(wk1_formula(dsum, sizeof dsum, 1), "3");
    CHECK_STR(wk1_formula(bad, sizeof bad, 1), "3");
    CHECK_STR(wk1_formula(bad, 0, 1), "3");
}

/* ================= SYLK ================= */

static void t_slk(void)
{
    static const char text[] =
        "ID;PMP\r\nP;PGeneral\r\nP;P0.00\r\nF;W2 3 15\r\n"
        "C;Y1;X1;K10\r\nC;X2;K\"a;;b\"\r\n"
        "C;X3;K\"\303\274\342\202\254\"\r\nC;X4;K\"\374\"\r\nF;P1;Y2;X1\r\nC;K2.5\r\n"
        "C;Y3;K12.5;ER[-2]C+R2C1\r\nC;X2;K1;ESUM(R1C1:R2C1)*RC[-1]\r\n"
        "C;Y4;X1;KTRUE\r\nC;Y5;K#N/A\r\nC;Y6;K7;ENOSUCH(\r\nE\r\n";

    fill();
    remember();
    save(tc_b, CF_SLK, NULL);
    tc_close();
    take(CF_SLK, 0);
    compare(1);
    CHECK_EQ(ca_col_width(tc_b->sheet[0], 1), 23);
    drop();

    file_len = sizeof text - 1;
    memcpy(file, text, sizeof text);
    take(CF_SLK, 1);
    CHECK_STR(tc_val("A1"), "10");
    CHECK_STR(tc_val("B1"), "a;b");
    CHECK_STR(tc_val("C1"), "\374\200");/* UTF-8 */
    CHECK_STR(tc_val("D1"), "\374");
    CHECK_STR(tc_val("A2"), "2.50");
    CHECK_STR(tc_src("A3"), "=A1+$A$2");
    CHECK_STR(tc_src("B3"), "=SUM($A$1:$A$2)*A3");
    CHECK_STR(tc_val("B3"), "156.25");
    CHECK_STR(tc_val("A4"), "TRUE");
    CHECK_STR(tc_val("A5"), "#N/A");
    CHECK_STR(tc_src("A6"), "7");
    CHECK_EQ(ca_col_width(tc_b->sheet[0], 2), 15);
    drop();
}

/* ================= dBase ================= */

static void t_dbf(void)
{
    static const char *const list[][2] = {
        { "A1", "Name" }, { "B1", "Amount due" }, { "C1", "Day" },
        { "D1", "Paid" }, { "E1", "Name" }, { "F1", "2nd" },
        { "A2", "M\xFCller" }, { "B2", "12.25" }, { "C2", "2026-12-29" },
        { "D2", "TRUE" }, { "E2", "5" }, { "A3", "Ada" }, { "B3", "-3" },
        { "D3", "FALSE" }, { "E3", "x" }, { "A5", "last" }
    };
    CaBook *b;
    CaImp im;
    u16 i;

    tc_new();
    for (i = 0; i < GUS_COUNT(list); i++)
        tc_type(list[i][0], list[i][1]);
    save(tc_b, CF_DBF, NULL);
    tc_close();
    CHECK_EQ(file[0], 3);
    CHECK_EQ(file[4], 4);               /* records */
    CHECK_EQ(file[8], 33 + 6 * 32);
    CHECK_EQ(file[32 + 11], 'C');
    CHECK_EQ(file[64 + 11], 'N');
    CHECK_EQ(file[64 + 17], 2);
    CHECK_EQ(file[96 + 11], 'D');
    CHECK_EQ(file[128 + 11], 'L');
    CHECK_EQ(memcmp(file + 64, "AMOUNT_DUE", 11), 0);
    CHECK_EQ(memcmp(file + 160, "NAME2", 6), 0);
    CHECK_EQ(memcmp(file + 192, "FIELD6", 7), 0);
    CHECK_EQ(file[33 + 6 * 32 + 1 + 1], 0x81);      /* u umlaut */
    CHECK_EQ(file[file_len - 1], 0x1A);
    take(CF_DBF, 0);
    CHECK_STR(tc_val("A1"), "NAME");
    CHECK_STR(tc_val("A2"), "M\xFCller");
    CHECK_STR(tc_val("B2"), "12.25");
    CHECK_STR(tc_val("B3"), "-3.00");
    CHECK_STR(tc_val("C2"), "2026-12-29");
    CHECK_STR(tc_val("D2"), "TRUE");
    CHECK_STR(tc_val("D3"), "FALSE");
    CHECK_STR(tc_val("E2"), "5");
    CHECK_STR(tc_val("A4"), "");
    CHECK_STR(tc_val("A5"), "last");
    drop();
    file[33 + 6 * 32] = '*';            /* the first is deleted */
    take(CF_DBF, 0);
    CHECK_STR(tc_val("A2"), "Ada");
    drop();
    file[0] = 2;
    CHECK_EQ(load(&b, CF_DBF, &im), GE_FORMAT);
    CHECK(b == NULL);
}

/* ================= sc ================= */

static const char *const sc_text[] = {
    "# This data file was generated by the Spreadsheet Calculator.\n",
    "# You almost certainly shouldn't edit it.\n\n",
    "set prescale tblstyle=0\n",
    "format A 14 2 0\n",
    "define \"vat\" B0\n",
    "define \"items\" A2:A4\n",
    "leftstring A0 = \"VAT \\\"now\\\"\"\n",
    "let B0 = 0.19\n",
    "label A1 = \"Prices\"\n",
    "rightstring B1 = \"with\"\n",
    "let A2 = 10\nlet A3 = 20.5\nlet A4 = -(A2+A3)*2\n",
    "let B2 = A2*(1+vat)\n",
    "let B3 = @sum(A2:A4)+@max(1,2,$A$2)\n",
    "let B4 = A2>5&A3<=20?@sqrt(A2):@rnd(A3)\n",
    "let C0 = @stddev(items)\n",
    "let C1 = @ln(A2)+@log(A2)\n",
    "let C2 = A2%3\n",
    "leftstring C3 = @upper(\"ab\")#@fmt(\"%d\",A2)\n",
    "rightstring C4 = \"a\"#\"b\"\n",
    "let C5 = @pmt(1000,0.01,12)\n",
    "let C6 = @vlookup(A2:A4,20.5,1)\n",
    "let C7 = @year(@dts(2026,12,29))\n",
    "let C8 = ~(A2=10)|A3!=1\n",
    "let C9 = @atan2(1,2)\n",
    "let C10 = 5-3-1\n",
    "fmt B2 \"#,##0.000\"\n",
    "goto C8\n"
};

static void sc_file(void)
{
    u16 i, n;

    file_len = 0;
    for (i = 0; i < GUS_COUNT(sc_text); i++) {
        n = (u16)strlen(sc_text[i]);
        memcpy(file + file_len, sc_text[i], n);
        file_len += n;
    }
}

static void t_sc(void)
{
    sc_file();
    take(CF_SC, 1);                     /* @fmt has no counterpart */
    CHECK_STR(tc_val("A1"), "VAT \"now\"");
    CHECK_STR(tc_val("A3"), "10.00");
    CHECK_STR(tc_src("A5"), "=-(A3+A4)*2");
    CHECK_STR(tc_src("B3"), "=A3*(1+vat)");
    CHECK_STR(tc_val("B3"), "11.900");
    CHECK_STR(tc_src("B4"), "=SUM(A3:A5)+MAX(1,2,$A$3)");
    CHECK_STR(tc_val("B4"), "-20.5");
    CHECK_STR(tc_src("B5"), "=IF(AND(A3>5,A4<=20),SQRT(A3),ROUND(A4,0))");
    CHECK_STR(tc_val("B5"), "21");
    CHECK_STR(tc_src("C1"), "=STDEV(items)");
    CHECK_STR(tc_src("C2"), "=LN(A3)+LOG10(A3)");
    CHECK_STR(tc_val("C3"), "1");
    CHECK_STR(tc_src("C4"), "'@upper(\"ab\")#@fmt(\"%d\",A2)");
    CHECK_STR(tc_val("C5"), "ab");
    CHECK_STR(tc_val("C6"), "88.8487886783417");
    CHECK_STR(tc_val("C7"), "21");
    CHECK_STR(tc_val("C8"), "2026");
    CHECK_STR(tc_val("C9"), "TRUE");
    CHECK_STR(tc_val("C10"), "0.463647609000806");
    CHECK_STR(tc_val("C11"), "1");
    CHECK_EQ(ca_col_width(tc_b->sheet[0], 0), 14);
    drop();
}

/* ================= damaged files ================= */

static u32 seed;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((seed >> 16) % n);
}

static void damaged(int fmt, int rounds)
{
    u8 *good = mem_palloc((u16)file_len);
    const u32 len = file_len;
    CaBook *b;
    CaImp im;
    int i, k, rc, loaded = 0;
    u16 at, n;

    memcpy(good, file, (u16)len);
    for (i = 0; i < rounds; i++) {
        memcpy(file, good, (u16)len);
        file_len = len;
        for (k = (int)rnd(6) + 1; k > 0; k--) {
            at = rnd((u16)file_len);
            switch (rnd(5)) {
            case 0:
                file[at] = (u8)rnd(256);
                break;
            case 1:
                file[at] ^= (u8)(1 << rnd(8));
                break;
            case 2:
                file_len = (u32)at + 1;
                break;
            case 3:                     /* a part comes twice */
                n = rnd(40);
                n = (u16)GUS_MIN(n, file_len - at);
                memmove(file + at + n, file + at, (u16)(file_len - at));
                file_len += n;
                break;
            default:                    /* or goes */
                n = rnd(20);
                n = (u16)GUS_MIN(n, file_len - at - 1);
                memmove(file + at, file + at + n, (u16)(file_len - at - n));
                file_len -= n;
            }
        }
        rc = load(&b, fmt, &im);
        if (mem_check() != GE_OK) {     /* the sanitizers do not see this */
            CHECK_EQ(i, -1);
            exit(1);
        }
        CHECK((rc == GE_OK || rc == GE_TOOBIG) == (b != NULL));
        if (b == NULL)
            continue;
        loaded++;
        CHECK_EQ(ca_st_check(&b->sheet[0]->st), GE_OK);
        (void)ca_calc_some(b, 5);
        ca_book_free(b);
        if (mem_check() != GE_OK) {
            CHECK_EQ(i, -2);
            exit(1);
        }
    }
    CHECK(loaded > rounds / 4);
    mem_pfree(good);
}

static void t_damaged(void)
{
    seed = 20261229UL;
    fill();
    save(tc_b, CF_WK1, NULL);
    tc_close();
    damaged(CF_WK1, 2000);
    fill();
    save(tc_b, CF_SLK, NULL);
    tc_close();
    damaged(CF_SLK, 2000);
    fill();
    save(tc_b, CF_DBF, NULL);
    tc_close();
    damaged(CF_DBF, 1000);
    sc_file();
    damaged(CF_SC, 2000);
}

/* A file of nothing but noise. */
static void t_noise(void)
{
    static const u8 fmts[] = { CF_WK1, CF_SLK, CF_DBF, CF_SC };
    CaBook *b;
    CaImp im;
    u16 i, k;

    seed = 7;
    for (i = 0; i < 400; i++) {
        file_len = rnd(600);
        for (k = 0; k < file_len; k++)
            file[k] = (u8)rnd(256);
        (void)load(&b, fmts[i % 4], &im);
        ca_book_free(b);
    }
}

int main(void)
{
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    file = mem_palloc(ROOM);
    CHECK(file != NULL);
    GT_RUN(t_wk1);
    GT_RUN(t_wk1_code);
    GT_RUN(t_slk);
    GT_RUN(t_dbf);
    GT_RUN(t_sc);
    GT_RUN(t_damaged);
    GT_RUN(t_noise);
    mem_pfree(file);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}

#else

int main(void)
{
    return GT_END();
}
#endif
