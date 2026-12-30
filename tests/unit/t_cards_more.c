/* t_cards_more.c -- Cards: groups (CD-5), contacts that are there twice (CD-6),
 * fields of the user's own (CD-8), address books of others (CD-2) and envelopes
 * (CD-7). */
#include "gus.h"
#include "gtest.h"
#include "t_cards.h"
#include "t_lockhelp.h"

/* Contacts and groups: 11 has 1, 3 and group 12; 12 has 2, itself, 11 and
 * somebody who was deleted. */
static const char *const more[] = {
    "%gus rec 1\n",
    "%schema cards\n",
    "%sort name given\n",
    "%field name text:18 Last name\n",
    "%field given text:14 First name\n",
    "%field org text:20 Company\n",
    "%field phone text:14 Phone\n",
    "%field mobile text:14 Mobile\n",
    "%field email text:24 E-mail\n",
    "%field street text Street\n",
    "%field city text:14 City\n",
    "%field postcode text:9 Postcode\n",
    "%field cat tags:14 Categories\n",
    "%field note memo Notes\n",
    "%field kind text -Kind\n",
    "%field members memo -Members\n",
    "%field x_shoe int Shoe size\n",
    "%field x_old text -Gone\n",
    "%next 30\n",
    "@1\tLovelace\tAda\tEngines\t020 7946 0002\t\tada@example.org"
    "\t12 Square\tLondon\tSW1\tmaths,friends\tFirst.\t\t\t37\n",
    "@2\tHopper\tGrace\tNavy\t555 0100\t\tgrace@example.org\t1 Quay\t"
    "Arlington\t22201\t\t\t\t\t41\n",
    "@3\tBabbage\tCharles\t\t\t\t\t\t\t\t\t\t\t\t\n",
    "@4\tLOVELACE\tAda\tEngines Ltd\t+44 20 79460002\t07700 900\t"
    "ada@home.example\t12 Square\tLondon\tSW1\tfriends,poets\tSecond.\t\t\t"
    "\n",
    "@5\tTuring\tAlan\t\t555-0100\t\t\t\t\t\t\t\t\t\t44\n",
    "@11\tAnalysts\t\t\t\t\t\t\t\t\t\t\tgroup\t1,3,12\n",
    "@12\tBoard\t\t\t\t\t\t\t\t\t\t\tgroup\t2,12,11,9,4\n",
    NULL
};

static Doc *open_doc(const char *path)
{
    Doc *d = NULL;

    ct_book(path, more);
    CHECK_EQ(doc_open(&d, &cd_type, path, 0, NULL), GE_OK);
    return d;
}

static const char *get(const RecSet *s, u32 id, const char *field)
{
    static char buf[300];

    buf[0] = 0;
    rec_get(s, rec_find(s, id), rec_field(s, field), buf, sizeof buf);
    return buf;
}

/* ---- groups ---- */

static char got[600];
static int calls;

static void one(void *ctx, const char *text)
{
    (void)ctx;
    gus_strlcat(got, text, sizeof got);
    gus_strlcat(got, ";", sizeof got);
    calls++;
}

static void test_people(void)
{
    static u32 id[CD_MEMBERS];
    Doc *d = open_doc("g.grf");
    const RecSet *s = rec_of(d);
    char line[60];
    CdMap m;

    cd_map(&m, s);
    CHECK(cd_is_group(s, &m, rec_find(s, 11)));
    CHECK(!cd_is_group(s, &m, rec_find(s, 1)));
    CHECK_EQ(cd_people(s, &m, 11, id), 4);
    CHECK_EQ(id[0], 1);
    CHECK_EQ(id[1], 3);
    CHECK_EQ(id[2], 2);
    CHECK_EQ(id[3], 4);
    CHECK_EQ(cd_people(s, &m, 12, id), 4);
    CHECK_EQ(cd_people(s, &m, 5, id), 1);
    CHECK_EQ(cd_people(s, &m, 99, id), 0);
    CHECK(cd_member_line(s, &m, rec_find(s, 12), 0, line, sizeof line));
    CHECK_STR(line, "Hopper, Grace");
    CHECK(cd_member_line(s, &m, rec_find(s, 12), 3, line, sizeof line));
    CHECK_STR(line, "LOVELACE, Ada");
    CHECK(!cd_member_line(s, &m, rec_find(s, 12), 4, line, sizeof line));
    /* A vCard of version 4 has groups; here one is written as a card of its
     * own and does not hurt. */
    doc_discard(d);
}

static void own_book(const char *const *lines)
{
    char path[GUS_PATH_MAX];

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    ct_book(path, lines);
}

static void test_pick_group(void)
{
    static const Step group[] = {
        { 'a', NULL, 0 }, { 'n', NULL, 0 }, { 'a', NULL, 0 },
        { 'l', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    char buf[300];

    own_book(more);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    got[0] = 0;
    calls = 0;
    SCRIPT(group);
    /* Who has no address is left out. */
    CHECK_EQ(cards_pick_each(CARDS_EMAIL, one, NULL), 3);
    CHECK_STR(got, "Ada Lovelace <ada@example.org>;"
              "Grace Hopper <grace@example.org>;"
              "Ada LOVELACE <ada@home.example>;");
    SCRIPT(group);
    CHECK_EQ(cards_pick(CARDS_EMAIL, buf, sizeof buf), 1);
    CHECK(strstr(buf, "example.org>, Grace") != NULL);
    SCRIPT(group);
    CHECK_EQ(cards_pick(CARDS_NAME, buf, sizeof buf), 1);
    CHECK_STR(buf, "Analysts");
    ct_end();
}

static void gold_group(void)
{
    dt_gold("cards_group_vt100");
}

static void gold_field(void)
{
    dt_gold("cards_field_vt100");
}

#ifdef GUS_FULL
static void gold_merge(void)
{
    dt_gold("cards_merge_vt100");
}
#endif

/* On a VT100: a new group with two members, then one of them is put into
 * another. */
static void test_group_form(void)
{
    static const Step form[] = {
        { 0, "Lunch", 0 }, { 0, "\033a", 0 }, { 0, "turi", 0 },
        { 0, "\r", 0 }, { 0, "\033a", 0 }, { 0, "babb", 0 }, { 0, "\r", 0 },
        { 0, NULL, gold_group }, { 0, "\r", 0 }
    };
    static const Step second[] = { { 0, "\r", 0 } };
    static const Step up[] = { { 0, "\033[A", 0 } };
    u32 id;
    RecNo no;

    ct_book("gf.grf", more);
    ct_tty("gf.grf");
    ASKING(form, tui_cmd(CMD_CARDS_ADDGROUP, NULL));
    no = rec_list_at(&cd_wins->list);
    id = rec_id(cd_wins->book->set, no);
    CHECK_STR(get(cd_wins->book->set, id, "name"), "Lunch");
    CHECK_STR(get(cd_wins->book->set, id, "members"), "5,3");
    dt_gold("cards_ingroup_vt100");
    RUN(up);
    ct_drain();
    CHECK_STR(get(cd_wins->book->set, rec_id(cd_wins->book->set,
              rec_list_at(&cd_wins->list)), "name"), "LOVELACE");
    ASKING(second, tui_cmd(CMD_CARDS_TOGROUP, NULL));
    CHECK_STR(get(cd_wins->book->set, 11, "members"), "1,3,12,4");
    ct_end();
}

/* ---- twice ---- */

#ifdef GUS_FULL
static int go_on(u16 permille)
{
    (void)permille;
    return GE_OK;
}

static int stop(u16 permille)
{
    (void)permille;
    return GE_CANCEL;
}

static void test_dup(void)
{
    static CdPair p[CD_PAIRS];
    u8 how[REC_FIELDS];
    Doc *d = open_doc("d.grf");
    const RecSet *s = rec_of(d);
    u32 before;
    u16 n, i;

    CHECK_EQ(cd_dup_find(s, p, CD_PAIRS, &n, go_on), GE_OK);
    CHECK_EQ(n, 2);             /* the Adas; 555 0100 of two people */
    for (i = 0; i < n; i++)
        if (p[i].a == 1)
            CHECK_EQ(p[i].b, 4);
        else
            CHECK(p[i].a == 2 && p[i].b == 5);
    /* Two people with one telephone. */
    CHECK_EQ(cd_dup_differ(d, 2, 5), GE_OK);
    CHECK_EQ(cd_dup_find(s, p, CD_PAIRS, &n, go_on), GE_OK);
    CHECK_EQ(n, 1);
    CHECK_EQ(p[0].a, 1);
    for (i = 0; i < REC_FIELDS; i++)
        how[i] = i < (u16)rec_field_count(s)
            ? cd_dup_proposal(s, rec_find(s, 1), rec_find(s, 4), (int)i)
            : (u8)CD_TAKE_A;
    CHECK_EQ(how[rec_field(s, "mobile")], CD_TAKE_B);
    CHECK_EQ(how[rec_field(s, "street")], CD_TAKE_A);
    CHECK_EQ(how[rec_field(s, "cat")], CD_TAKE_BOTH);
    CHECK_EQ(how[rec_field(s, "x_shoe")], CD_TAKE_A);
    how[rec_field(s, "org")] = CD_TAKE_B;
    how[rec_field(s, "name")] = CD_TAKE_A;
    before = rec_count(s);
    CHECK_EQ(cd_dup_merge(d, 1, 4, how), GE_OK);
    CHECK_EQ(rec_count(s), before - 1);
    CHECK_EQ(rec_find(s, 4), REC_NONE);
    CHECK_STR(get(s, 1, "name"), "Lovelace");
    CHECK_STR(get(s, 1, "org"), "Engines Ltd");
    CHECK_STR(get(s, 1, "mobile"), "07700 900");
    CHECK_STR(get(s, 1, "cat"), "maths,friends,poets");
    CHECK_STR(get(s, 1, "email"), "ada@example.org");
    CHECK_STR(get(s, 1, "x_shoe"), "37");
    CHECK(strstr(get(s, 1, "note"), "First.") != NULL);
    CHECK(strstr(get(s, 1, "note"), "Second.") != NULL);
    CHECK(strstr(get(s, 1, "note"), "E-mail: ada@home.example") != NULL);
    CHECK_STR(get(s, 12, "members"), "2,12,11,9,1");
    /* All of it is one step. */
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(rec_count(s), before);
    CHECK_STR(get(s, 1, "org"), "Engines");
    CHECK_STR(get(s, 1, "note"), "First.");
    CHECK_STR(get(s, 4, "org"), "Engines Ltd");
    CHECK_STR(get(s, 12, "members"), "2,12,11,9,4");
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(rec_count(s), before - 1);
    /* What is different stays so in the file. */
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    CHECK(ct_has("d.grf", "%different 2-5"));
}

/* Side by side on a VT100: the company of the right one, then merge; the next
 * pair is different people. */
static void test_dup_form(void)
{
    static const Step pairs[] = {
        { 0, NULL, gold_merge }, { 0, "\033m", 0 }, { 0, "\033d", 0 }
    };

    ct_book("df.grf", more);
    ct_tty("df.grf");
    ASKING(pairs, tui_cmd(CMD_CARDS_MERGE, NULL));
    CHECK_EQ(rec_count(cd_wins->book->set), 6);
    CHECK_EQ(rec_find(cd_wins->book->set, 4), REC_NONE);
    ct_cmd(CMD_EDIT_UNDO);      /* that they are different */
    ct_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(rec_count(cd_wins->book->set), 7);
    ct_end();
}

/* Many: the search goes through the book in parts. */
static void test_dup_large(void)
{
    static CdPair p[CD_PAIRS];
    static char line[100];
    OsFile f;
    RecBook *b = NULL;
    u16 i, n;

    f = os_open("dl.grf", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    for (i = 0; more[i][0] == '%' && i < 14; i++)
        CHECK(os_write(f, more[i], (u16)strlen(more[i])) > 0);
    for (i = 1; i <= 3000; i++) {
        /* 700 is there again as 2700. */
        gus_fmt(line, sizeof line, "@%u\tName%u\tG%u\t\t\t\tm%u@example.org\n",
                i, i == 2700 ? 700 : i, i == 2700 ? 700 : i, i);
        CHECK(os_write(f, line, (u16)strlen(line)) > 0);
    }
    os_close(f);
    CHECK_EQ(rec_book_peek(&b, &cd_type, "dl.grf"), GE_OK);
    if (b == NULL)
        return;
    CHECK_EQ(cd_dup_find(b->set, p, CD_PAIRS, &n, stop), GE_CANCEL);
    CHECK_EQ(cd_dup_find(b->set, p, CD_PAIRS, &n, go_on), GE_OK);
    CHECK_EQ(n, 1);
    CHECK_EQ(p[0].a, 700);
    CHECK_EQ(p[0].b, 2700);
    rec_book_release(b);
}
#endif

/* ---- fields ---- */

static void test_fields(void)
{
    static const Step make[] = {
        { SK_DOWN, NULL, 0 }, { SK_ENTER, NULL, 0 },
        { 'S', NULL, 0 }, { 'h', NULL, 0 }, { 'i', NULL, 0 },
        { 'r', NULL, 0 }, { 't', NULL, 0 }, { SK_TAB, NULL, 0 },
        { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 },
        { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 },
        { SK_TAB, NULL, 0 },
        { 'S', NULL, 0 }, { ',', NULL, 0 }, { ' ', NULL, 0 },
        { 'M', NULL, 0 }, { SK_ENTER, NULL, 0 }, { SK_ESC, NULL, 0 }
    };
    const RecSet *s;
    RecFilter f;
    RecView *v;
    RecSort sort;
    CdMap m;
    int k;

    ct_book("f.grf", more);
    ct_mem("f.grf");
    s = cd_wins->book->set;
    cd_map(&m, s);
    CHECK_EQ(cd_custom(s, &m, 0), rec_field(s, "x_shoe"));
    CHECK_EQ(cd_custom(s, &m, 1), -1);
    ASKING(make, tui_cmd(CMD_CARDS_FIELDS, NULL));
    k = rec_field(s, "x_shirt");
    CHECK(k > 0);
    if (k > 0) {
        CHECK_STR(rec_field_info(s, k)->label, "Shirt");
        CHECK_EQ(rec_field_info(s, k)->type, REC_T_CHOICE);
        CHECK_STR(rec_field_info(s, k)->args, "S|M");
    }
    CHECK_EQ(cd_custom(s, &m, 1), k);
    CHECK_EQ(rec_set(cd_wins->book->doc, 2, k, "M", 0), GE_OK);
    
    /* Sorted, filtered and found like any other. */
    memset(&sort, 0, sizeof sort);
    sort.field[0] = (u8)rec_field(s, "x_shoe");
    sort.n = 1;
    CHECK_EQ(rec_view_new(&v, cd_wins->book->set, &sort), GE_OK);
    memset(&f, 0, sizeof f);
    cd_find_test(&f, s, "shoe size:4");
    CHECK_EQ(rec_view_filter(v, &f), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_count(v), 2);
    CHECK_EQ(rec_id(s, rec_view_at(v, 0)), 2);
    CHECK_EQ(rec_id(s, rec_view_at(v, 1)), 5);
    memset(&f, 0, sizeof f);
    cd_find_test(&f, s, "shirt:");
    CHECK_EQ(rec_view_filter(v, &f), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_count(v), 1);     /* those who have one */
    rec_view_free(v);
    ct_cmd(CMD_FILE_SAVE);
    ct_end();
    CHECK(ct_has("f.grf", "%field x_shirt choice(S|M) Shirt"));
}

static void test_fields_form(void)
{
    static const Step make[] = {
        { 0, "\033[B", 0 }, { 0, "\r", 0 }, { 0, "Shirt", 0 },
        { 0, NULL, gold_field }, { 0, "\033", 0 }, { 0, "\033", 0 }
    };

    ct_book("ff.grf", more);
    ct_tty("ff.grf");
    ASKING(make, tui_cmd(CMD_CARDS_FIELDS, NULL));
    ct_end();
}

/* Out and in again: X- properties, and columns. */
static void test_fields_out(void)
{
    const RecSet *s;
    Doc *d = NULL;
    OsFile f;
    u16 added, unknown;
    u32 id;

    ct_book("o.grf", more);
    CHECK_EQ(ct_batch("--export vcf -o o.vcf o.grf"), 0);
    CHECK(ct_has("o.vcf", "X-GUS-SHOE;X-LABEL=\"Shoe size\":41"));
    CHECK(!ct_has("o.vcf", "Gone"));
    CHECK_EQ(ct_batch("--export csv -o o.csv o.grf"), 0);
    CHECK(ct_has("o.csv", "x_shoe"));
    CHECK_EQ(doc_open(&d, &cd_type, "back.grf", DOC_CREATE, NULL), GE_OK);
    f = os_open("o.vcf", OS_RD);
    CHECK(rec_field_add(d, "x_shoe int Shoe size", 0) >= 0);
    CHECK_EQ(cd_import(d, f, CD_VCF, 0, &added, &unknown), GE_OK);
    os_close(f);
    s = rec_of(d);
    for (id = 1; id < 20 && strcmp(get(s, id, "name"), "Hopper") != 0; id++)
        ;
    CHECK_STR(get(s, id, "x_shoe"), "41");
    doc_discard(d);
}

/* ---- books of others ---- */

static const char *const global[] = {
    "%gus rec 1\n",
    "%schema cards\n",
    "%title Company\n",
    "%field name text:18 Last name\n",
    "%field given text:14 First name\n",
    "%field email text:24 E-mail\n",
    "@1\tLovelace\tByron\tbyron@corp.example\n",
    "@2\tNoether\tEmmy\temmy@corp.example\n",
    NULL
};

/* 0: this system does not do it, or not to this user. */
static int set_writable(const char *path, int on)
{
    char cmd[GUS_PATH_MAX + 20];

    if (os_names_83())
        return 0;
    gus_fmt(cmd, sizeof cmd, "chmod %s %s", on ? "644" : "444", path);
    return os_run(cmd, NULL, NULL) == 0;
}

/* Someone else has the company's book open, and it cannot be written to. */
static void test_shared(void)
{
    static const Step emmy[] = {
        { 'n', NULL, 0 }, { 'o', NULL, 0 }, { 'e', NULL, 0 },
        { SK_ENTER, NULL, 0 }
    };
    static const Step byron[] = {
        { 'l', NULL, 0 }, { 'o', NULL, 0 }, { 'v', NULL, 0 },
        { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    char path[GUS_PATH_MAX], buf[200];
    RecBook *b;
    int turn;

    own_book(more);
    ct_book("global.grf", global);
    CHECK_EQ(os_path_abs(path, sizeof path, "global.grf"), GE_OK);
    CHECK_EQ(app_setting_set("cards.book1", path), GE_OK);
    CHECK_EQ(app_setting_set("cards.book2", "/nowhere/at/all.grf"), GE_OK);
    for (turn = 0; turn < 3; turn++) {
        if (turn == 1)
            other_lock(path);
        if (turn == 2 && !set_writable(path, 0))
            break;
        CHECK(tk_open_mem(80, 25));
        app_apply_look();
        SCRIPT(emmy);
        CHECK_EQ(cards_pick(CARDS_EMAIL, buf, sizeof buf), 1);
        CHECK_STR(buf, "Emmy Noether <emmy@corp.example>");
        CHECK_EQ(tk_left, 0);
        SCRIPT(byron);
        CHECK_EQ(cards_pick(CARDS_NAME, buf, sizeof buf), 1);
        CHECK_STR(buf, "Byron Lovelace");
        CHECK(rec_book_find(path) == NULL);
        /* Nobody is kept from it while it is looked up in. */
        CHECK_EQ(rec_book_peek(&b, &cd_type, path), GE_OK);
        CHECK(doc_read_only(b->doc));
        CHECK_EQ(rec_count(b->set), 2);
        rec_book_release(b);
        CHECK_EQ(held(path), turn == 1);
        ct_end();
        if (turn == 1)
            other_unlock(path);
    }
    (void)set_writable(path, 1);
    CHECK_EQ(app_setting_set("cards.book1", ""), GE_OK);
    CHECK_EQ(app_setting_set("cards.book2", ""), GE_OK);
}

static int swaps;
#define BIG_BOOK 5000

/* A large one: found by typing, in the memory of a DOS machine (the 170 KB of
 * tk_main) and with a swap file, as the program has it there (not
 * on the CMMC-68, which has more memory). */
static void large_book(u16 n, const char *want)
{
    static const Step find[] = {
        { 'n', NULL, 0 }, { '2', NULL, 0 }, { '4', NULL, 0 },
        { '9', NULL, 0 }, { '9', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    char path[GUS_PATH_MAX], buf[200];
    static char line[100];
    OsFile f;
    u16 i;

    f = os_open("large.grf", OS_WR | OS_CREATE | OS_TRUNC);
    for (i = 0; global[i][0] == '%'; i++)
        CHECK(os_write(f, global[i], (u16)strlen(global[i])) > 0);
    for (i = 1; i <= n; i++) {
        gus_fmt(line, sizeof line, "@%u\tN%04u\tPerson\tp%u@corp.example\n",
                i, i, i);
        CHECK(os_write(f, line, (u16)strlen(line)) > 0);
    }
    os_close(f);
    CHECK_EQ(os_path_abs(path, sizeof path, "large.grf"), GE_OK);
    CHECK_EQ(app_setting_set("cards.book1", path), GE_OK);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    SCRIPT(find);
    CHECK_EQ(cards_pick(CARDS_EMAIL, buf, sizeof buf), 1);
    CHECK_STR(buf, want);
    ct_end();
    CHECK_EQ(app_setting_set("cards.book1", ""), GE_OK);
}

static void test_shared_large(void)
{
    own_book(more);
    large_book((u16)(swaps ? BIG_BOOK : 2600), "Person N2499 <p2499@corp.example>");
}

/* ---- envelopes ---- */

static void test_envelopes(void)
{
    static const char *const size[] = {
        "dl", "c6", "c5", "c4", "b5", "no10", "no634", "monarch"
    };
    char line[80];
    u16 i;

    ct_book("e.grf", more);
    for (i = 0; i < GUS_COUNT(size); i++) {
        gus_fmt(line, sizeof line,
                "--export ps --envelopes %s -o e.ps --find Hopper e.grf",
                size[i]);
        CHECK_EQ(ct_batch(line), 0);
        CHECK(ct_has("e.ps", "%!PS-Adobe"));
    }
    CHECK_EQ(ct_batch("--export prn --envelopes c5 -o e.prn --find Hopper "
                      "e.grf"), 0);
    CHECK(ct_has("e.prn", "Grace Hopper"));
    CHECK(ct_has("e.prn", "Arlington"));
    CHECK_EQ(ct_batch("--export pdf --envelopes dl -o e.pdf e.grf"), 0);
    CHECK(ct_has("e.pdf", "%PDF-"));
    CHECK_EQ(ct_batch("--export pcl --envelopes no10 -o e.pcl e.grf"), 0);
    CHECK_EQ(ct_batch("--export ps --envelopes a0 -o e.ps e.grf"), 1);
}

int main(int argc, char **argv)
{
    u32 before;

    ct_main(argc, argv);
    swaps = mem_swap_start(2000) == GE_OK;
    before = mem_used();
    GT_RUN(test_people);
    GT_RUN(test_pick_group);
    GT_RUN(test_group_form);
#ifdef GUS_FULL
    GT_RUN(test_dup);
    GT_RUN(test_dup_form);
    GT_RUN(test_dup_large);
#endif
    GT_RUN(test_fields);
    GT_RUN(test_fields_form);
    GT_RUN(test_fields_out);
    GT_RUN(test_shared);
    GT_RUN(test_shared_large);
    GT_RUN(test_envelopes);
    app_reset();
    CHECK_EQ(mem_used(), before);
    mem_shutdown();
    (void)tk_end;
    return GT_END();
}
