/* t_wr_merge.c -- mail merge: data from CSV and from Cards, the texts, the
 * pages, labels, the dialogs and the batch mode (WR-26). */
#define WT_MODULES &write_module, &cards_module
#include "guscards.h"
#include "gtest.h"
#include "t_wr.h"
#include "t_noted.h"

static char buf[6000];

/* The whole of a file, CR left out. */
static const char *whole(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, buf, sizeof buf - 1), i, k = 0;

    if (f >= 0)
        os_close(f);
    for (i = 0; i < n; i++)
        if (buf[i] != '\r')
            buf[k++] = buf[i];
    buf[k] = 0;
    return buf;
}

/* The arguments of `gus write`, separated by blanks. */
static int batch(const char *args)
{
    static char line[200], first[] = "write";
    char *argv[14], *p = line;
    int n = 1;

    argv[0] = first;
    gus_strlcpy(line, args, sizeof line);
    while (*p) {
        argv[n++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    argv[n] = NULL;
    return wr_batch(n, argv);
}

static const char people[] =
    "Name;Street;Town;Note\r\n"
    "\"Ada; Countess\";\"12 Hill St\nFlat 2\";London;\r\n"
    "\r\n"
    "Bob \"B\";;Paris;\"He said \"\"hi\"\"\"\r\n"
    "J\xC3\xBCrgen;Weg 1;K\xC3\xB6ln;x";

static void make_files(void)
{
    wt_write("p.csv", people);
    wt_write("form.gw", "%gus write 1\n%title Letter\n"
             "@h1 For \\f{merge Name}\n"
             "@p \\f{merge Street}\n"
             "@p \\f{merge Town}\n"
             "@p Dear \\b{\\f{merge name}}, you live in \\f{merge Town}.\n");
}

/* ================= data ================= */

static void test_csv(void)
{
    WrSource *s;
    char v[80];

    make_files();
    CHECK_EQ(wr_src_open(&s, "p.csv"), GE_OK);
    CHECK_EQ(s->nfields, 4);
    CHECK_STR(wr_src_name(s, 0), "Name");
    CHECK_STR(wr_src_name(s, 3), "Note");
    CHECK(wr_src_name(s, 4) == NULL);
    CHECK_EQ(wr_src_field(s, "TOWN"), 2);
    CHECK_EQ(wr_src_field(s, "city"), -1);
    CHECK_EQ(s->rows, 3);
    wr_src_get(s, 2, 0, v, sizeof v);
    CHECK_STR(v, "J\xFCrgen");
    wr_src_get(s, 0, 0, v, sizeof v);
    CHECK_STR(v, "Ada; Countess");
    wr_src_get(s, 0, 1, v, sizeof v);
    CHECK_STR(v, "12 Hill St\nFlat 2");
    wr_src_get(s, 1, 3, v, sizeof v);
    CHECK_STR(v, "He said \"hi\"");
    wr_src_get(s, 1, 0, v, sizeof v);
    CHECK_STR(v, "Bob \"B\"");
    CHECK_EQ(wr_src_where(s, "town", "par"), GE_OK);
    CHECK_EQ(s->rows, 1);
    wr_src_get(s, 0, 2, v, sizeof v);
    CHECK_STR(v, "Paris");
    CHECK_EQ(wr_src_where(s, "town", "K\xF6ln"), GE_OK);
    CHECK_EQ(s->rows, 1);
    CHECK_EQ(wr_src_where(s, "city", "x"), GE_NOTFOUND);
    CHECK_EQ(s->rows, 3);
    CHECK_EQ(wr_src_where(s, "", ""), GE_OK);
    CHECK_EQ(s->rows, 3);
    wr_src_close(s);

    /* Not data. */
    CHECK_EQ(wr_src_open(&s, "none.csv"), GE_NOTFOUND);
    wt_write("e.csv", "");
    CHECK_EQ(wr_src_open(&s, "e.csv"), GE_FORMAT);
    /* Names only; a field without a name; commas. */
    wt_write("n.csv", "a,,c\n");
    CHECK_EQ(wr_src_open(&s, "n.csv"), GE_OK);
    CHECK_EQ(s->rows, 0);
    CHECK_STR(wr_src_name(s, 1), "field 2");
    wr_src_close(s);
    CHECK_EQ(mem_used(), 0);
}

static void test_records(void)
{
    WrSource *s;
    char v[80];

    wt_write("b.grf", "%gus rec 1\n%schema cards\n%sort name given\n"
             "%field name text:18 Last name\n"
             "%field given text:14 First name\n"
             "%field org text:20 Company\n%field street text Street\n"
             "%field city text:14 City\n"
             "%field kind choice(person|group) -Kind\n"
             "%field members text -Members\n%next 9\n"
             "@1\tBabbage\tCharles\t\t1 Dorset St\tLondon\n"
             "@2\tFriends\t\t\t\t\tgroup\t1,3\n"
             "@3\tHopper\tGrace\tNavy\t\tNew York\n"
             "@4\tLovelace\tAda\tEngines Ltd\t12 Hill St\tLondon\n");
    CHECK_EQ(wr_src_open(&s, "b.grf"), GE_OK);
    CHECK_EQ(s->rows, 3);       /* the group is nobody */
    CHECK_EQ(wr_src_field(s, "members"), -1);
    wr_src_get(s, 0, (u16)wr_src_field(s, "person"), v, sizeof v);
    CHECK_STR(v, "Charles Babbage");
    wr_src_get(s, 2, (u16)wr_src_field(s, "address"), v, sizeof v);
    CHECK_STR(v, "Ada Lovelace\nEngines Ltd\n12 Hill St\nLondon");
    CHECK_EQ(wr_src_where(s, "city", "new"), GE_OK);
    CHECK_EQ(s->rows, 1);
    wr_src_get(s, 0, 0, v, sizeof v);
    CHECK_STR(v, "Hopper");
    CHECK_EQ(wr_src_where(s, "group", "friends"), GE_OK);
    CHECK_EQ(s->rows, 2);
    wr_src_get(s, 1, 0, v, sizeof v);
    CHECK_STR(v, "Hopper");
    CHECK_EQ(wr_src_where(s, "group", "enemies"), GE_OK);
    CHECK_EQ(s->rows, 0);
    wr_src_close(s);
    CHECK_EQ(mem_used(), 0);

    /* Another schema; a reference shows its text. */
    wt_write("t.grf", "%gus rec 1\n%schema plan\n%sort title\n"
             "%field title text Task\n%field who ref(cards) Who\n%next 3\n"
             "@1\tBuild\t4 Ada Lovelace\n@2\tTest\n");
    CHECK_EQ(wr_src_open(&s, "t.grf"), GE_OK);
    CHECK_EQ(s->rows, 2);
    wr_src_get(s, 0, 1, v, sizeof v);
    CHECK_STR(v, "Ada Lovelace");
    wr_src_close(s);
    CHECK_EQ(mem_used(), 0);
}

/* ================= texts and pages ================= */

static void test_batch(void)
{
    make_files();
    CHECK_EQ(batch("--merge --data p.csv --out all.gw form.gw"), 0);
    (void)whole("all.gw");
    CHECK(gus_strstr(buf, "%title Letter\n", 0) != NULL);
    CHECK(gus_strstr(buf, "@h1 For Ada; Countess\n", 0) != NULL);
    /* Two lines of a value are two paragraphs. */
    CHECK(gus_strstr(buf, "@p 12 Hill St\n", 0) != NULL);
    CHECK(gus_strstr(buf, "@p Flat 2\n", 0) != NULL);
    CHECK(gus_strstr(buf, "Dear \\b{J\xFCrgen}, you live in K\xF6ln.", 0)
          != NULL);
    CHECK(gus_strstr(buf, "merge", 0) == NULL);
    /* Bob has no street: no empty line. */
    CHECK_EQ(batch("--data p.csv --where Name=bob -o bob.txt form.gw"), 0);
    CHECK_STR(wt_read("bob.txt"),
              "For Bob \"B\"\nParis\nDear Bob \"B\", you live in Paris.\n");
    CHECK_EQ(batch("--data p.csv --where Name=nobody -o x.txt form.gw"), 1);
    CHECK_EQ(batch("--data p.csv --where City=x -o x.txt form.gw"), 1);
    CHECK_EQ(batch("--data p.csv --labels 0x3 -o x.ps form.gw"), 1);
    CHECK_EQ(batch("--data no.csv -o x.txt form.gw"), 1);
    CHECK_EQ(mem_used(), 0);
}

static u16 count(const char *path, const char *what)
{
    const char *p;
    u16 n = 0;

    /* Pages in PostScript are far apart: read in pieces. */
    OsFile f = os_open(path, OS_RD);
    i16 got;
    u16 keep = 0, len = (u16)strlen(what);

    if (f < 0)
        return 0;
    while ((got = os_read(f, buf + keep, 2000)) > 0) {
        for (p = buf; p + len <= buf + keep + got; p++)
            n = (u16)(n + (memcmp(p, what, len) == 0));
        got = (i16)(got + keep);
        keep = (u16)GUS_MIN(got, (i16)(len - 1));
        memmove(buf, buf + got - keep, keep);
    }
    os_close(f);
    return n;
}

static void test_pages(void)
{
    make_files();
    CHECK_EQ(batch("--merge --data p.csv -o l.ps form.gw"), 0);
    CHECK_EQ(count("l.ps", "\n%%Page:"), 3);
    CHECK_EQ(batch("--merge --data p.csv --labels 2x1 -o b.ps form.gw"), 0);
    CHECK_EQ(count("b.ps", "\n%%Page:"), 2);
    CHECK_EQ(batch("--merge --data p.csv --labels 2x4 -o b.pdf form.gw"), 0);
    CHECK_EQ(count("b.pdf", "/Type/Page/"), 1);
    CHECK_EQ(batch("--merge --data p.csv --labels 2x4 --export text "
                   "-o b.prn form.gw"), 0);
    (void)whole("b.prn");
    /* Two of them side by side. */
    CHECK(gus_strstr(buf, "   12 Hill St                               "
                     "Paris\n", 0) != NULL);
    CHECK_EQ(batch("--merge --data p.csv --envelopes DL -o e.ps form.gw"), 0);
    CHECK_EQ(count("e.ps", "\n%%Page:"), 3);
    CHECK_EQ(mem_used(), 0);
}

/* ================= the dialogs ================= */

static void gold_merge(void)
{
    CHECK(dt_sees("3 of 3 records"));
    dt_gold("write_merge_vt100");
}

static void gold_look(void)
{
    CHECK(dt_sees("Record 1 of 3") && dt_sees("Flat 2"));
    dt_gold("write_mergelook_vt100");
}

static void see_second(void)
{
    CHECK(dt_sees("Record 2 of 3") && dt_sees("Dear Bob"));
}

/* The number follows what is typed, and the field that is chosen. */
static void see_zero(void)
{
    CHECK(dt_sees("0 of 3 records"));
}

static void see_one(void)
{
    CHECK(dt_sees("1 of 3 records"));
}

static void see_all(void)
{
    CHECK(dt_sees("3 of 3 records"));
}

static void see_none(void)
{
    CHECK(dt_sees("No record is like that"));
}

static void test_ui(void)
{
    static const Step look[] = {
        { 0, 0, gold_merge }, { 0, "\033v", 0 }, { 0, 0, gold_look },
        { 0, "\r", 0 }, { 0, 0, see_second }, { 0, "\033", 0 },
        { 0, "\033", 0 }
    };
    static const Step make[] = { { 0, "\033o", 0 } };
    static const Step field[] = {
        { 0, "\033[B", 0 }, { 0, "\033[B", 0 }, { 0, "\r", 0 }
    };
    static const Step none[] = {
        { 0, "\033n", 0 }, { 0, "\033[B", 0 }, { 0, "\033[B", 0 },
        { 0, "\tzz", 0 }, { 0, 0, see_zero }, { 0, "\033v", 0 }, { 0, 0, see_none },
        { 0, "\r", 0 }, { 0, "\033", 0 }
    };
    static const Step counts[] = {
        { 0, 0, see_all }, { 0, "\033n", 0 }, { 0, "\033[B", 0 }, { 0, "\033[B", 0 },
        { 0, "\t", 0 }, { 0, "b", 0 }, { 0, "o", 0 }, { 0, "b", 0 }, { 0, 0, see_one },
        { 0, "x", 0 }, { 0, 0, see_zero }, { 0, "\177", 0 }, { 0, 0, see_one },
        { 0, "\033n", 0 }, { 0, "\033[B", 0 }, { 0, "\033[A", 0 }, { 0, "\t", 0 },
        { 0, 0, see_all },
        { 0, "\033", 0 }
    };
    WrDoc *form;

    make_files();
    wt_write("form2.gw", "%gus write 1\n%data p.csv\n"
             "@p \\f{merge Name}\n@p \\f{merge Street}\n"
             "@p Dear \\f{merge Name},\n");
    wt_open_tty();
    CHECK_EQ(app_open("form2.gw"), GE_OK);
    wt_pause();
    form = wt_win()->d;
    ASKING(look, tui_cmd(CMD_DOC_MERGE, NULL));
    ASKING(none, tui_cmd(CMD_DOC_MERGE, NULL));
    ASKING(counts, tui_cmd(CMD_DOC_MERGE, NULL));
    CHECK(!doc_modified(form->doc));
    ASKING(make, tui_cmd(CMD_DOC_MERGE, NULL));
    CHECK(wt_win()->d != form);
    CHECK(gus_strstr(wt_text(), "Flat 2/Dear Ada; Countess,/Bob", 0)
          != NULL);
    CHECK(!doc_can_undo(wt_win()->d->doc));
    CHECK(noted("Made "));

    /* A field at the cursor, chosen or named. */
    CHECK_EQ(app_open("form2.gw"), GE_OK);
    CHECK(wt_win()->d == form);
    ASKING(field, tui_cmd(CMD_INSERT_MERGE, NULL));
    CHECK_EQ(wt_cmd(CMD_INSERT_MERGE, "Town"), GE_OK);
    CHECK(strncmp(wt_text(), "merge Townmerge Townmerge Name/", 31) == 0);
    CHECK_EQ(tx_part_end(form->tx->text, 0, TXA_FIELD), 10);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(strncmp(wt_text(), "merge Name/", 11) == 0);
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_csv);
    GT_RUN(test_records);
    GT_RUN(test_batch);
    GT_RUN(test_pages);
    GT_RUN(test_ui);
    tk_end();
    return GT_END();
}
