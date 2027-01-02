/* t_cards_io.c -- Cards without a screen: vCards, the command line, pages. */
#include "gus.h"
#include "gtest.h"
#include "t_cards.h"

/* vCards as other programs write them. */
static const char *const foreign[] = {
    "BEGIN:VCARD\r\nVERSION:2.1\r\nN:M\xC3\xBCller;J\xC3\xB6rg;K.\r\n",
    "FN:Joerg\r\nORG:Werk;Einkauf\r\nTEL;WORK;VOICE:1\r\n",
    "TEL;CELL:2\r\nitem1.TEL;TYPE=\"home,voice\":3\r\nTEL;WORK:4\r\n",
    "TEL;TYPE=fax:5\r\nADR;HOME:;;Weg 1\\, Hof;Ulm;;89073;Germany\r\n",
    "BDAY:19700131\r\nNOTE;ENCODING=QUOTED-PRINTABLE:a=3Db=0D=0A=\r\n",
    "second\r\nPHOTO;ENCODING=b:AAAA\r\n BBBB\r\n CCCC\r\n",
    "CATEGORIES:work,friends\r\nEND:VCARD\r\n",
    "BEGIN:VCARD\nVERSION:3.0\nFN:Mary Ann Evans\nEMAIL:geo\n",
    " rge@example.org\nBDAY:--0412\nANNIVERSARY:20010203\nEND:VCARD\n",
    "BEGIN:VCARD\nVERSION:4.0\nORG:Acme\nTEL:tel:+1-555\n",
    "END:VCARD\n",
    "BEGIN:VCARD\nVERSION:3.0\nNOTE:nobody\nEND:VCARD\n",
    NULL
};

static const char *field(Doc *d, u32 id, int f)
{
    static char buf[300];
    CdMap m;

    cd_map(&m, rec_of(d));
    rec_get(rec_of(d), rec_find(rec_of(d), id), m.f[f], buf, sizeof buf);
    return buf;
}

static Doc *book(const char *path)
{
    Doc *d = NULL;

    CHECK_EQ(doc_open(&d, &cd_type, path, DOC_CREATE, NULL), GE_OK);
    return d;
}

static void test_vcard_read(void)
{
    u16 added, unknown;
    OsFile f;
    Doc *d;

    ct_book("in.vcf", foreign);
    d = book("v.grf");
    f = os_open("in.vcf", OS_RD);
    CHECK_EQ(cd_import(d, f, CD_VCF, 0, &added, &unknown), GE_OK);
    os_close(f);
    CHECK_EQ(added, 3);                 /* one has no name */
    CHECK_STR(field(d, 1, CF_NAME), "M\xFCller");
    CHECK_STR(field(d, 1, CF_GIVEN), "J\xF6rg K.");
    CHECK_STR(field(d, 1, CF_ORG), "Werk");
    CHECK_STR(field(d, 1, CF_PHONE), "1");
    CHECK_STR(field(d, 1, CF_MOBILE), "2");
    CHECK_STR(field(d, 1, CF_HOME), "3");
    CHECK_STR(field(d, 1, CF_FAX), "5");
    CHECK_STR(field(d, 1, CF_STREET), "Weg 1, Hof");
    CHECK_STR(field(d, 1, CF_CITY), "Ulm");
    CHECK_STR(field(d, 1, CF_POSTCODE), "89073");
    CHECK_STR(field(d, 1, CF_BDAY), "1970-01-31");
    CHECK_STR(field(d, 1, CF_NOTE), "Einkauf\nPhone: 4\na=b\nsecond");
    CHECK(gus_strstr(field(d, 1, CF_CAT), "friends", 0) != NULL);
    CHECK_STR(field(d, 2, CF_NAME), "Evans");
    CHECK_STR(field(d, 2, CF_GIVEN), "Mary Ann");
    CHECK_STR(field(d, 2, CF_EMAIL), "george@example.org");
    CHECK_STR(field(d, 2, CF_NOTE), "Birthday: --0412");
    CHECK_STR(field(d, 2, CF_ANNIV), "2001-02-03");
    CHECK_STR(field(d, 3, CF_NAME), "Acme");
    CHECK_STR(field(d, 3, CF_PHONE), "+1-555");
    CHECK_EQ(doc_undo(d), GE_OK);       /* all at once */
    CHECK_EQ(rec_count(rec_of(d)), 0);
    doc_discard(d);
    /* Not a vCard. */
    ct_write("bad.vcf", "Dear Sir\n");
    d = book("v2.grf");
    f = os_open("bad.vcf", OS_RD);
    CHECK_EQ(cd_import(d, f, CD_VCF, 0, &added, &unknown), GE_FORMAT);
    os_close(f);
    doc_discard(d);
}

/* What Cards writes it reads again, field by field. */
static void round_trip(const char *fmt)
{
    char out[16], back[16], a[300];
    u16 added, unknown;
    RecView *v;
    OsFile f;
    Doc *d, *e;
    int i;
    u32 id;

    gus_fmt(out, sizeof out, "out.%s", fmt);
    gus_fmt(back, sizeof back, "back%s.grf", fmt);
    d = book("p.grf");
    CHECK_EQ(rec_view_new(&v, rec_of(d), NULL), GE_OK);
    f = os_open(out, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK_EQ(cd_export(v, f, fmt, REC_P_LIST, 0), GE_OK);
    os_close(f);
    rec_view_free(v);
    e = book(back);
    f = os_open(out, OS_RD);
    CHECK_EQ(cd_import(e, f, cd_format(fmt), 0, &added, &unknown), GE_OK);
    os_close(f);
    CHECK_EQ(added, 5);
    CHECK_EQ(unknown, 0);
    for (id = 1; id <= 5; id++)
        for (i = 0; i < CF_COUNT; i++) {
            gus_strlcpy(a, field(d, id, i), sizeof a);
            CHECK_STR(field(e, id, i), a);
        }
    doc_discard(e);
    doc_close(d);
}

static void test_round_trip(void)
{
    ct_book("p.grf", ct_people);
    round_trip("vcf");
    round_trip("csv");
}

/* Characters beyond Latin-1 come back, and a CSV file is in the set that was
 * chosen. */
static void test_characters(void)
{
    static const char *const card[] = {
        "BEGIN:VCARD\r\nVERSION:3.0\r\n",
        "N:O\xE2\x80\x99Neill;Zo\xC3\xAB;;;\r\n",
        "NOTE:5 \xE2\x82\xAC\\, \xC5\x99\r\nEND:VCARD\r\n", NULL
    };
    static const char *const table[] = {
        "\xEF\xBB\xBFname,given\nM\xC3\xBCller,Ji\xC5\x99\xC3\xAD\n", NULL
    };
    u16 added, unknown;
    OsFile f;
    Doc *d;

    ct_book("c.vcf", card);
    d = book("c.grf");
    f = os_open("c.vcf", OS_RD);
    CHECK_EQ(cd_import(d, f, CD_VCF, 0, &added, &unknown), GE_OK);
    os_close(f);
    CHECK_EQ(io_tags, 1);
    CHECK_STR(field(d, 1, CF_NAME), "O\x92Neill");
    CHECK_STR(field(d, 1, CF_NOTE), "5 \x80, {u+0159}");
    CHECK_EQ(rec_doc_save(d, 1), GE_OK);
    doc_close(d);
    CHECK_EQ(ct_batch("--export vcf -o c2.vcf c.grf"), 0);
    CHECK(ct_has("c2.vcf", "O\xE2\x80\x99Neill"));
    CHECK(ct_has("c2.vcf", "5 \xE2\x82\xAC\\, \xC5\x99"));
    CHECK_EQ(ct_batch("--export csv -o c.csv c.grf"), 0);
    CHECK(ct_has("c.csv", "O\xE2\x80\x99Neill,Zo\xC3\xAB,"));
    io_text_set("850");
    CHECK_EQ(ct_batch("--export csv -o c.csv c.grf"), 0);
    CHECK(ct_has("c.csv", "O{'>}Neill,Zo\x89,"));
    io_text_set("utf8");
    ct_book("c.csv", table);
    d = book("c3.grf");
    f = os_open("c.csv", OS_RD);
    CHECK_EQ(cd_import(d, f, CD_CSV, 0, &added, &unknown), GE_OK);
    os_close(f);
    CHECK_EQ(unknown, 0);
    CHECK_STR(field(d, 1, CF_NAME), "M\xFCller");
    CHECK_STR(field(d, 1, CF_GIVEN), "Ji{u+0159}\xED");
    doc_discard(d);
}

static void test_batch(void)
{
    ct_book("p.grf", ct_people);
    CHECK_EQ(ct_batch("--export csv -o a.csv --find 555 p.grf"), 0);
    CHECK(ct_has("a.csv", "Hopper,Grace,Navy,"));
    CHECK(!ct_has("a.csv", "Babbage"));
    CHECK_EQ(ct_batch("--list -o l.txt --category friends --sort bday p.grf"),
             0);
    CHECK(ct_has("l.txt", "Babbage, Charles\tDifference Engines\t"
                 "020 7946 0001\t\tcharles@example.org"));
    CHECK(gus_strstr(ct_file("l.txt"), "Hopper", 0) == NULL);
    CHECK_EQ(ct_batch("--export vcf -o a.vcf p.grf"), 0);
    CHECK(ct_has("a.vcf", "FN:Ada Lovelace"));
    CHECK_EQ(ct_batch("--export pdf --labels -o a.pdf p.grf"), 0);
    CHECK(ct_has("a.pdf", "%PDF-"));
    CHECK_EQ(ct_batch("--export prn -o a.prn p.grf"), 0);
    CHECK(ct_has("a.prn", "Hopper"));
    /* What is refused. */
    CHECK_EQ(ct_batch("p.grf"), 1);
    CHECK_EQ(ct_batch("--list --print p.grf"), 1);
    CHECK_EQ(ct_batch("--export doc p.grf"), 1);
    CHECK_EQ(ct_batch("--import ps p.grf"), 1);
    CHECK_EQ(ct_batch("--export"), 1);
    CHECK_EQ(ct_batch("--colour red p.grf"), 1);
    CHECK_EQ(ct_batch("--list p.grf q.grf"), 1);
    CHECK_EQ(ct_batch("--list missing.grf"), 1);
    CHECK_EQ(ct_batch("--list --sort nothing p.grf"), 1);
    CHECK_EQ(ct_batch("--help"), 0);
}

/* ---- pages ---- */


static void test_pages(void)
{
    static const u8 kinds[] = { REC_P_LIST, REC_P_CARDS, REC_P_LABELS };
    /* 100 contacts: 24 or 30 labels a page. */
    RecDraft *r;
    RecPrint p;
    CdPrint c;
    RecView *v;
    CdMap m;
    u16 pages[3], i;
    char name[20];
    Doc *d = book("n.grf");
    IoWr w;
    u8 buf[256];
    OsFile f;

    cd_map(&m, rec_of(d));
    for (i = 0; i < 100; i++) {
        CHECK_EQ(rec_draft_new(&r, rec_of(d), REC_NONE), GE_OK);
        gus_fmt(name, sizeof name, "Name%03u", i);
        CHECK_EQ(rec_draft_set(r, m.f[CF_NAME], name), GE_OK);
        CHECK_EQ(rec_draft_set(r, m.f[CF_CITY], "Town"), GE_OK);
        CHECK_EQ(rec_draft_commit(d, r, 0, NULL), GE_OK);
        rec_draft_free(r);
    }
    CHECK_EQ(rec_view_new(&v, rec_of(d), NULL), GE_OK);
    for (i = 0; i < 3; i++) {
        cd_print_setup(&p, &c, v, kinds[i]);
        f = os_open("pages.ps", OS_WR | OS_CREATE | OS_TRUNC);
        io_wr_file(&w, f, buf, sizeof buf);
        CHECK_EQ(rec_print_run(&p, rec_print_driver("ps"), &w, 0, &pages[i]),
                 GE_OK);
        CHECK_EQ(io_flush(&w), GE_OK);
        os_close(f);
        printf("  kind %u: %u pages\n", (unsigned)kinds[i],
               (unsigned)pages[i]);
    }
    CHECK(pages[0] >= 2 && pages[0] <= 4);
    CHECK(pages[1] > pages[0]);
    CHECK_EQ(pages[2], 5);              /* 24 a sheet of A4 */
    rec_view_free(v);
    doc_discard(d);
}

int main(int argc, char **argv)
{
    ct_main(argc, argv);
    GT_RUN(test_vcard_read);
    GT_RUN(test_round_trip);
    GT_RUN(test_characters);
    GT_RUN(test_batch);
    GT_RUN(test_pages);
    tk_end();
    return GT_END();
}
