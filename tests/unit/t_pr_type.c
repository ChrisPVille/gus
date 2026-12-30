/* t_pr_type.c -- hyphenation (PR-15), kerning (PR-16), widths of table columns
 * and the page words for them. */
#include "gtest.h"
#include "pr_int.h"
#include "guscore.h"
#include "gusos.h"

/* What tools/mkhyph.py --words gives, which has nothing packed: every 1,500th
 * word of the dictionary, some exceptions, and more. */
static const char *const words[] = {
    "aalii ak-bar an-thracene as-trologer bas-ket-ball bla-tancy brus-sels "
    "carla child-proof cole-wort corinth cut-worm dessau doron-icum "
    "elec-tro-phys-i-ol-ogy es-timable fe-line formi-ca-tion gen-er-al-ship "
    "grief ",
    "hedge-hop houghs in-ca-pa-cious ir-re-triev-able-ness ker-fuf-fle "
    "leatherette lu-cina mate mil-tonic mul-roney no-ble ola ox-pecker "
    "pen-tath-lete placet pre-med-ical py-ro-ma-ni-a-cal reit rowdy scram "
    "short-cake ",
    "so-lil-o-quies stereotro-pism sup-pres-sion tene-brific "
    "tor-valds typ-i-cal-ness vase way-side yeld al-go-rithm as-so-ci-a-tion "
    "anti-deriv-a-tive electro-mechan-i-cal HY-PHEN-ATION "
};

/* Words with their hyphens, each with a space after it. */
static void check_words(const char *s)
{
    char word[40], got[60];
    u8 at[PR_HYPH_WORD];
    int k, n, i, g;

    while (*s != 0) {
        for (n = 0; s[0] != ' '; s++)
            if (*s != '-')
                word[n++] = *s;
        s++;
        k = pr_hyph_word((const u8 *)word, (u16)n, at);
        for (i = g = 0; i < n; i++) {
            if (k > 0 && at[g - i] == i) {
                got[g++] = '-';
                k--;
            }
            got[g++] = word[i];
        }
        CHECK_EQ(k, 0);
        got[g] = 0;
        CHECK_MEM(got, s - g - 1, (u16)g);
    }
}

static void test_hyphens(void)
{
    u8 at[PR_HYPH_WORD];
    u32 used = mem_used();
    u16 i;

    CHECK_EQ(pr_hyph_word((const u8 *)"association", 11, at), 0);
    CHECK_EQ(pr_hyph_open(), GE_OK);
    CHECK_EQ(pr_hyph_open(), GE_OK);
    pr_hyph_close();
    for (i = 0; i < GUS_COUNT(words); i++)
        check_words(words[i]);
    CHECK_EQ(pr_hyph_word((const u8 *)"caf\351teria", 9, at), 0);
    pr_hyph_close();
    CHECK_EQ(mem_used(), used);
}

static void test_kerning(void)
{
    PrPage page;
    int k;

    /* As in the AFM files of Adobe. */
    CHECK_EQ(pr_kern_sum(PR_TIMES, (const u8 *)"AVA", 3), -270);
    CHECK_EQ(pr_kern_sum(PR_TIMES, (const u8 *)"To", 2), -80);
    CHECK_EQ(pr_kern_sum(PR_TIMES, (const u8 *)"P.x", 3), -111);
    CHECK_EQ(pr_kern_sum(PR_COURIER, (const u8 *)"AV", 2), 0);
    CHECK_EQ(pr_kern_next(PR_TIMES, (const u8 *)"nnAV", 4, &k), 3);
    CHECK_EQ(k, -135);
    CHECK_EQ(pr_kern_next(PR_TIMES, (const u8 *)"nnnn", 4, &k), 4);
    CHECK_EQ(k, 0);
    pr_page_default(&page, "a4");
    CHECK_EQ(pr_page_text_width(&page, PR_TIMES, PR_PT(10),
                                (const u8 *)"AVA", 3),
             pr_text_width(PR_TIMES, PR_PT(10), (const u8 *)"AVA", 3));
    page.type = PR_TYPE_KERN;
    CHECK_EQ(pr_page_text_width(&page, PR_TIMES, PR_PT(10),
                                (const u8 *)"AVA", 3),
             pr_text_width(PR_TIMES, PR_PT(10), (const u8 *)"AVA", 3) - 2700);
}

static void test_page(void)
{
    PrPage p;
    char buf[200];

    CHECK_EQ(pr_page_parse(&p, "a4 kern hyphen cpi=12 lpi=8"), 0);
    CHECK_EQ(p.type, PR_TYPE_KERN | PR_TYPE_HYPHEN);
    CHECK_EQ(pr_cell_w(&p), 6000);
    CHECK_EQ(pr_cell_h(&p), 9000);
    pr_page_format(&p, buf, sizeof buf);
    CHECK(gus_strstr(buf, " kern", 0) != NULL);
    CHECK(gus_strstr(buf, "cpi=12", 0) != NULL);
    CHECK_EQ(pr_page_parse(&p, "a4 cpi=11 lpi=7"), 2);
    CHECK_EQ(pr_cell_w(&p), 7200);
    CHECK_EQ(pr_cell_h(&p), 12000);
    pr_page_format(&p, buf, sizeof buf);
    CHECK(gus_strstr(buf, "cpi", 0) == NULL);
}

static void test_ratio(void)
{
    CHECK_EQ(pr_ratio(1000, 3, 4), 750);
    CHECK_EQ(pr_ratio(PR_PT(500), PR_PT(700), PR_PT(350)), PR_PT(1000));
    CHECK_EQ(pr_ratio(PR_INCH(100), PR_INCH(100), 1000), PR_INCH(200));
    CHECK(pr_ratio(PR_PT(100), PR_PT(1), PR_PT(3)) > 33300L);
    CHECK(pr_ratio(PR_PT(100), PR_PT(1), PR_PT(3)) < 33340L);
}

static void put(PrTable *t, int col, const char *s)
{
    pr_table_cell(t, col);
    pr_table_text(t, PR_COURIER, PR_PT(10), (const u8 *)s, (u16)strlen(s));
}

static void test_table(void)
{
    PrTable t;
    PrLen w[PR_MAX_COLS], sum;

    /* A character is 6 points wide, and a cell takes 8.1 more. */
    pr_table_begin(&t, 3);
    put(&t, 0, "Item");
    put(&t, 1, "a longer text of 27 letters");
    put(&t, 2, "Total");
    put(&t, 0, "x");
    put(&t, 1, "short");
    pr_table_widths(&t, PR_PT(400), 0, w);
    CHECK_EQ(w[0], PR_PT(24) + 8100);
    CHECK_EQ(w[1], PR_PT(162) + 8100);
    CHECK_EQ(w[2], PR_PT(30) + 8100);
    CHECK_EQ(w[3], 0);
    pr_table_widths(&t, PR_PT(400), PR_PT(100), w);
    CHECK_EQ(w[1], PR_PT(100));
    /* Too wide: only the text is broken. */
    pr_table_widths(&t, PR_PT(200), 0, w);
    CHECK_EQ(w[0], PR_PT(24) + 8100);
    CHECK_EQ(w[2], PR_PT(30) + 8100);
    sum = w[0] + w[1] + w[2];
    CHECK(sum <= PR_PT(200) && sum > PR_PT(199));
    /* Not even its words fit. */
    pr_table_widths(&t, PR_PT(60), 0, w);
    sum = w[0] + w[1] + w[2];
    CHECK(sum <= PR_PT(60) && sum > PR_PT(59));
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(60000UL, 40000UL, 64), GE_OK);
    GT_RUN(test_hyphens);
    GT_RUN(test_kerning);
    GT_RUN(test_page);
    GT_RUN(test_ratio);
    GT_RUN(test_table);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
