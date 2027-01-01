/* t_calc_file.c -- the .gc format and CSV. */
#define TC_RANDOM 1
#include "t_calc.h"
#include "gusapp.h"

/* On DOS linked with the objects of GUS.EXE (OVLTESTS). */
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

static u8 out[6000];

static CaBook *load(const char *text)
{
    IoRd r;
    void *model = NULL;
    int rc;

    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    rc = ca_gc_load(&model, &r);
    return rc == GE_OK ? model : NULL;
}

static const char *save(CaBook *b, int crlf)
{
    IoWr w;

    io_wr_mem(&w, out, sizeof out - 1);
    CHECK_EQ(ca_gc_save(b, &w, crlf), GE_OK);
    out[w.len] = 0;
    return (const char *)out;
}

static void calc(CaBook *b)
{
    while (ca_calc_slice(b, os_ticks(), 1000))
        ;
}

/* A cell as a user sees it, in a sheet of a book that is no document. */
static const char *val(CaBook *b, const char *name)
{
    CaBook *was = tc_b;
    const char *s;

    tc_b = b;
    s = tc_val(name);
    tc_b = was;
    return s;
}

static const char *src(CaBook *b, const char *name)
{
    CaBook *was = tc_b;
    const char *s;

    tc_b = b;
    s = tc_src(name);
    tc_b = was;
    return s;
}

/* What somebody could have written by hand. */
static void t_by_hand(void)
{
    CaBook *b = load("%gus calc 1\n"
        "%look 7 #,##0.00\tbold\n"
        "%title A budget\n"
        "%future thing 1\n"
        "%future thing 2\n"
        "%name 0 rate 0 B1\n"
        "%sheet 0 First\n"
        "%col B 14 7\n"
        "%whatever here\n"
        "A1\t\"Rate\n"
        "B1\t0.05\n"
        "A2\t=B1*200\t7\n"
        "A3\t=Second!A1&\"!\"\n"
        "A4\t=rate*2\n"
        "A5\tTRUE\n"
        "A6\t#N/A\n"
        "A7\t-12345678901\n"
        "A8\t\"tab\\there \\\\ \\x01\n"
        "A9\t=SUM(\n"
        "B9\t\t7\n"
        "something new\n"
        "IV8192\t1\n"
        "%sheet 5 Second\n"
        "A1\t\"two");

    CHECK(b != NULL);
    if (!b)
        return;
    calc(b);
    CHECK_STR(val(b, "A2"), "10.00");
    CHECK_STR(val(b, "A3"), "two!");
    CHECK_STR(val(b, "A4"), "0.1");
    CHECK_STR(val(b, "A5"), "TRUE");
    CHECK_STR(val(b, "A6"), "#N/A");
    CHECK_STR(val(b, "A7"), "-12345678901");
    CHECK_STR(val(b, "A8"), "tab\there \\ \001");
    CHECK_STR(val(b, "A9"), "=SUM(");           /* no formula: a text */
    CHECK_STR(val(b, "IV8192"), "1");
    CHECK_EQ(ca_col_width(b->sheet[0], 1), 14);
    CHECK_EQ(b->nsheets, 2);
    CHECK(ca_sheet(b, 5) != NULL);
    save(b, 0);
    /* all that was not understood is still there */
    CHECK(strstr((char *)out, "\n%title A budget\n") != NULL);
    CHECK(strstr((char *)out, "\n%future thing 1\n") != NULL);
    CHECK(strstr((char *)out, "\n%future thing 2\n") != NULL);
    CHECK(strstr((char *)out, "\n%whatever here\n") != NULL);
    CHECK(strstr((char *)out, "\nsomething new\n") != NULL);
    CHECK(strstr((char *)out, "\nA2\t=B1*200\t") != NULL);
    CHECK(strstr((char *)out, "\nA9\t\"=SUM(\n") != NULL);
    CHECK(strstr((char *)out, "\n%name 0 rate 0 B1\n") != NULL);
    ca_book_free(b);
}

/* Written, read, written: the same bytes, with either line end. */
static void t_round(void)
{
    static const char *const cells[] = {
        "A1", "123", "A2", "-0.1", "A3", "1e300", "A4", "=A1/3",
        "A5", "=\"x\\y\"&A1", "A6", "'", "A7", "=1/0", "A8", "=A1>5",
        "B1", "2026-12-29 10:30", "B2", "12.5%", "C1", "=late", "AA100",
        "=SUM(A1:A3)", "D1", "=A1*2", "D2", "2147483647", "D3", "-999999999",
        NULL
    };
    static u8 first[3000];
    CaBook *c;
    CaCell cell;
    int i, crlf;
    u16 n;

    tc_new();
    for (i = 0; cells[i]; i += 2)
        tc_type(cells[i], cells[i + 1]);
    tc_calc();
    for (crlf = 0; crlf < 2; crlf++) {
        save(tc_b, crlf);
        n = (u16)strlen((char *)out);
        CHECK(n < sizeof first);
        memcpy(first, out, (u16)(n + 1));
        c = load((char *)first);
        CHECK(c != NULL);
        if (!c)
            break;
        CHECK(!ca_calc_pending(c));
        CHECK_EQ(c->sources, 0);
        CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
        CHECK_STR(val(c, "A4"), "41");
        CHECK_STR(src(c, "D2"), "2147483647");
        (void)ca_st_value(&c->sheet[0]->st, 1, 0, &cell);
        CHECK(cell.v.type == FMV_NUM && cell.v.u.n.hi == 0xBFB99999UL);
        CHECK_STR(save(c, crlf), (char *)first);
        ca_book_free(c);
    }
    tc_close();
}

static void change_text(const char *from, const char *to)
{
    char *p = strstr((char *)out, from);

    CHECK(p != NULL);
    if (p) {
        memmove(p + strlen(to), p + strlen(from), strlen(p + strlen(from)) + 1);
        memcpy(p, to, strlen(to));
    }
}

/* The readable part counts. */
static void t_edited(void)
{
    CaBook *c;

    tc_new();
    tc_type("A1", "10");
    tc_type("A2", "2.5");
    tc_type("A3", "=A1*A2");
    tc_type("A4", "=A3+1");
    tc_calc();
    save(tc_b, 0);
    change_text("A1\t10\n", "A1\t20\n");
    c = load((char *)out);
    CHECK(c != NULL && ca_calc_pending(c));
    CHECK_STR(val(c, "A4"), "26");              /* the old value for now */
    calc(c);
    CHECK_STR(val(c, "A4"), "51");
    ca_book_free(c);
    save(tc_b, 0);
    change_text("\t2.5\n", "\t3.5\n");          /* the bits are not used */
    c = load((char *)out);
    calc(c);
    CHECK_STR(val(c, "A2"), "3.5");
    CHECK_STR(val(c, "A4"), "36");
    ca_book_free(c);
    save(tc_b, 0);
    change_text("=A1*A2", "=A1-A2");            /* nor the code */
    c = load((char *)out);
    calc(c);
    CHECK_STR(src(c, "A3"), "=A1-A2");
    CHECK_STR(val(c, "A4"), "8.5");
    ca_book_free(c);
    /* code of another version of the formula core */
    save(tc_b, 0);
    change_text("%code ", "%code 1");
    c = load((char *)out);
    CHECK_EQ(c->sources, 1);
    CHECK_STR(val(c, "A3"), "25");              /* it shows at once */
    CHECK_STR(src(c, "A3"), "=A1*A2");
    calc(c);
    CHECK_STR(val(c, "A4"), "26");
    CHECK_EQ(c->sources, 0);
    ca_book_free(c);
    tc_close();
}

/* A sheet with all that a cell may have, of about 1,000 cells. */
static void many(void)
{
    static const char *const what[] = {
        "7", "-7", "63", "64", "-4097", "262145", "-16777217", "1073741825",
        "2147483647", "-2147483648", "0.1", "-1e300", "1e-300", "TRUE", "#N/A",
        "", "=A1+1", "=$A$1&\"\\\"", "=1/0", "=B2>1"
    };
    static char text[300];
    CaEdit e;
    FmCell at;
    FmRange r;
    u16 i, k, n;

    ca_begin(&e, tc_doc);
    at.sheet = 0;
    for (i = 0; i < 1000; i++) {
        at.row = (u16)(i / 5 + (i > 500 ? 3000 : 0));
        at.col = (u8)(i % 5 * (i > 800 ? 40 : 1) + (i > 990 ? 95 : 0));
        k = tc_rnd(GUS_COUNT(what) + 6);
        if (k < GUS_COUNT(what)) {
            CHECK_EQ(ca_type(&e, &at, what[k], NULL), GE_OK);
        } else {
            n = (u16)(k % 6 == 0 ? tc_rnd(255) : tc_rnd(12));
            for (k = 0; k < n; k++)
                text[k + 1] = (char)(tc_rnd(20) ? 'a' + tc_rnd(26)
                                     : tc_rnd(3) ? '\\' : '\t');
            text[0] = '\'';
            text[n + 1] = 0;
            CHECK_EQ(ca_type(&e, &at, text, NULL), GE_OK);
        }
        if (i % 7 == 0) {
            ca_range_set(&r, 0, at.row, at.col, at.row, at.col);
            ca_format(&e, &r, i % 3 ? "0.00" : NULL, CL_BOLD, CL_BOLD);
        }
        ca_flush(&e);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    tc_calc();
}

/* What is written comes back with its values, wherever the groups lie in the
 * buffer of the reader. */
static void t_groups(void)
{
    char pad[40];
    CaBook *c;
    CaEdit e;
    u32 sum;
    int i;

    tc_new();
    many();
    memset(pad, 'x', sizeof pad);
    for (i = 0; i < 24; i++) {
        pad[i + 1] = 0;
        ca_begin(&e, tc_doc);
        ca_set_prop(&e, CA_BOOK, "pad", pad);
        CHECK_EQ(ca_end(&e), GE_OK);
        pad[i + 1] = 'x';
        tc_calc();
        sum = tc_sum(tc_b, TC_VALUES);
        c = tc_copy(tc_b, i & 1);
        CHECK(c != NULL);
        if (!c)
            break;
        CHECK_EQ(c->crlf, i & 1);
        CHECK(!ca_calc_pending(c));
        CHECK_EQ(c->sources, 0);
        CHECK(tc_sum(c, TC_VALUES) == sum);
        calc(c);
        CHECK(tc_sum(c, TC_VALUES) == sum);
        ca_book_free(c);
    }
    tc_close();
    os_remove("copy.gc");
}

/* One byte is another, anywhere in the file: no harm is done, and no wrong
 * value is taken for a right one. */
static void t_damaged(void)
{
    static u8 was[sizeof out];
    IoRd r;
    void *model;
    CaBook *c;
    u16 n, i;
    u32 sum;

    tc_new();
    tc_type("A1", "10");
    tc_type("A2", "2.5");
    tc_type("A3", "=A1*A2");
    tc_type("B3", "'a\\b");
    tc_type("A4", "=A3+1");
    tc_type("B4", "=A3&B3");
    tc_calc();
    save(tc_b, 0);
    n = (u16)strlen((char *)out);
    memcpy(was, out, n);
    for (i = 0; i < n; i++) {
        out[i] ^= (u8)(1 << tc_rnd(7));
        io_rd_mem(&r, out, n);
        model = NULL;
        if (ca_gc_load(&model, &r) == GE_OK) {
            c = model;
            sum = tc_sum(c, TC_VALUES);
            if (!ca_calc_pending(c)) {
                calc(c);
                ca_calc_all(c);
                calc(c);
                CHECK(tc_sum(c, TC_VALUES) == sum);
            }
            ca_book_free(c);
        }
        out[i] = was[i];
    }
    tc_close();
}

/* A file of a version before the groups: what it has for the program is not
 * looked at. */
static void t_old(void)
{
    CaBook *c = load("%gus calc 1\n%rev 12\n%code 33194\n%look 1 0.00\tbold\n"
                     "%sheet 0 Costs\nA2\t\"Bolt\n"
                     "B2\t1.5\t\t\t0155n3??8000000000000\n"
                     "C2\t=B2*3\t1\t\t0>5?c07440000??010215\n%check 28242\n");

    CHECK(c != NULL);
    if (!c)
        return;
    CHECK(ca_calc_pending(c));
    calc(c);
    CHECK_STR(val(c, "B2"), "1.5");
    CHECK_STR(val(c, "C2"), "4.50");
    CHECK_STR(src(c, "C2"), "=B2*3");
    ca_book_free(c);
}

static void t_bad(void)
{
    IoRd r;
    void *m;

    CHECK(load("") == NULL);
    CHECK(load("%gus write 1\n") == NULL);
    io_rd_mem(&r, (const u8 *)"%gus calc 2\n", 12);
    CHECK_EQ(ca_gc_load(&m, &r), GE_VERSION);
    CHECK(load("%gus calc 1\n%sheet 0 a/b\n") == NULL);
    CHECK_EQ((long)mem_used(), 0L);
}

/* A formula of the greatest length, over the edges of the reading buffer. */
static void t_long(void)
{
    char text[FM_SRC_MAX];
    CaBook *c;
    CaEdit e;
    FmCell at;
    int i;

    tc_new();
    strcpy(text, "=\"");
    memset(text + 2, 'x', 240);
    strcpy(text + 242, "\"&\"");
    memset(text + 245, 'y', 200);
    strcpy(text + 445, "\"");
    memset(&at, 0, sizeof at);
    ca_begin(&e, tc_doc);
    for (i = 0; i < 40; i++) {
        at.row = (u16)(i * 3);
        CHECK_EQ(ca_type(&e, &at, text, NULL), GE_OK);
    }
    CHECK_EQ(ca_end(&e), GE_OK);
    tc_calc();
    c = tc_copy(tc_b, 1);
    CHECK(tc_sum(c, TC_VALUES) == tc_sum(tc_b, TC_VALUES));
    CHECK(!ca_calc_pending(c));
    ca_book_free(c);
    tc_close();
    (void)os_remove("copy.gc");
}

static const char *csv(const char *in, int sep, int outsep)
{
    CaBook *b;
    IoRd r;
    IoWr w;

    CHECK_EQ(ca_book_new(&b), GE_OK);
    CHECK_EQ(ca_sheet_make(b, 0, "S", 0), GE_OK);
    io_rd_mem(&r, (const u8 *)in, (u16)strlen(in));
    CHECK_EQ(ca_csv_load(b, 0, &r, sep), GE_OK);
    calc(b);
    io_wr_mem(&w, out, sizeof out - 1);
    CHECK_EQ(ca_csv_save(b, 0, NULL, &w, outsep, 0), GE_OK);
    out[w.len] = 0;
    ca_book_free(b);
    return (const char *)out;
}

static void t_csv(void)
{
    /* A formula goes out as it is shown, with the format it took over. */
    CHECK_STR(csv("2026-12-29,=A1+1,$2.50,=C1+C1\n", 0, ','),
              "2026-12-29,2026-12-30,$2.50,$5.00\n");
    CHECK_STR(csv("a,b\n1,2\n", 0, ','), "a,b\n1,2\n");
    CHECK_STR(csv("a;b,c;d\r\n1;2", 0, ','), "a,\"b,c\",d\n1,2,\n");
    CHECK_STR(csv("\"a\nb\",\"say \"\"hi\"\"\"\n", 0, ','),
              "\"a\nb\",\"say \"\"hi\"\"\"\n");
    CHECK_STR(csv("a\tb,c\t1.50\n", 0, '\t'), "a\tb,c\t1.5\n");
    CHECK_STR(csv("1,,3\n\n,5\n", 0, ','), "1,,3\n,,\n,5,\n");
    CHECK_STR(csv("=1+2,-(030) 1,\"=1+2\",'x\n", 0, ','),
              "3,\"-(030) 1\",\"=1+2\",\"'x\"\n");
    CHECK_STR(csv("\357\273\277x,007,2026-12-29,50%\n", 0, ','),
              "x,7,2026-12-29,50%\n");
    CHECK_STR(csv("\"007\",\"12\",\"0.5\"\n", 0, ','),
              "\"007\",12,0.5\n");
    CHECK_STR(csv("a\rb\r", ',', ','), "a\nb\n");
    CHECK_STR(csv("\"open,1\n2", ',', ';'), "\"open,1\n2\"\n");
    CHECK_STR(csv("  pad  ,x\n", ',', ','), "\"  pad  \",x\n");
    CHECK_STR(csv("", 0, ','), "");
}

/* The width of column col after reading the file. */
static u16 csv_width(const char *in, u16 col)
{
    CaBook *b;
    IoRd r;
    u16 n;

    CHECK_EQ(ca_book_new(&b), GE_OK);
    CHECK_EQ(ca_sheet_make(b, 0, "S", 0), GE_OK);
    io_rd_mem(&r, (const u8 *)in, (u16)strlen(in));
    CHECK_EQ(ca_csv_load(b, 0, &r, ','), GE_OK);
    n = ca_col_width(ca_sheet(b, 0), col);
    ca_book_free(b);
    return n;
}

/* Dates and amounts from a file can be read without touching a column. */
static void t_csv_width(void)
{
    static const char f[] = "Day,N,Sum\n2027-01-20,12,\"$1,250.50\"\n"
        "2027-01-21,5,\"$1,234,567.00\"\n";

    CHECK_EQ(csv_width(f, 0), 11);
    CHECK_EQ(csv_width(f, 1), CA_WIDTH);
    CHECK_EQ(csv_width(f, 2), 14);
    CHECK_EQ(csv_width("1 Jan 2027\n12 Jan 2027\n", 0), 12);
    CHECK_EQ(csv_width("1/2/2027\n12/12/2027\n", 0), 11);
    CHECK_EQ(csv_width("9:30\nA long text that goes on\n", 0), CA_WIDTH);
}

int main(void)
{
    CHECK_EQ(mem_init(200000UL, 100000UL, 0), GE_OK);
    GT_RUN(t_by_hand);
    GT_RUN(t_round);
    GT_RUN(t_edited);
    GT_RUN(t_groups);
    GT_RUN(t_damaged);
    GT_RUN(t_old);
    GT_RUN(t_bad);
    GT_RUN(t_long);
    GT_RUN(t_csv);
    GT_RUN(t_csv_width);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
