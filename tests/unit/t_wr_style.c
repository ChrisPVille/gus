/* t_wr_style.c -- the style checker: measures, remarks, stepping through
 * them, the report (WR-28). */
#include "gtest.h"
#include "t_wr.h"

static const char sample[] =
    "%gus write 1\n"
    "@h1 The Cat Is Not Counted\n"
    "@p The cat sat on the mat. Mr. Smith, e.g. a man of 3.5 feet, was not "
    "bitten by it! Was he?\n"
    "@code is is code\n"
    "@p In order to to leave, he took his hat\n"
    "@p Utilization of basically everything is being demonstrated now.\n";

static TxDoc *load(const char *text)
{
    TxDoc *tx = NULL;

    wt_write("s.gw", text);
    CHECK_EQ(wr_read_file(&tx, "s.gw", WF_GW, 0), GE_OK);
    return tx;
}

static void test_measures(void)
{
    static WrStyle m;
    TxDoc *tx = load(sample);

    CHECK_EQ(wr_style_measure(tx, 0, tx_len(tx->text), &m, NULL), GE_OK);
    /* 6; "Mr. Smith, e.g. a man of 3.5 feet, was not bitten by it": 3.5 and
     * e.g. are two words each; 2; 9; 8. */
    CHECK_EQ(m.sentences, 5);
    CHECK_EQ(m.words, 6 + 15 + 2 + 9 + 8);
    CHECK_EQ(m.questions, 1);
    CHECK_EQ(m.passives, 2);
    CHECK_EQ(m.paras, 3);
    CHECK_EQ(m.shortest, 2);
    CHECK_EQ(m.longest, 15);
    CHECK_EQ(wr_style_value(&m, WR_SV_SENTLEN), 80);
    CHECK_EQ(wr_style_value(&m, WR_SV_QUESTIONS), 200);
    tx_doc_free(tx);

    /* "The cat sat on the mat.": 6 words, 17 letters, 6 syllables. Kincaid
     * 11.8 + 0.39 * 6 - 15.59 = -1.45; Flesch 206.835 - 84.6 - 6.09;
     * ARI 4.71 * 2.83 + 3 - 21.43 = -5.1. */
    tx = load("%gus write 1\n@p The cat sat on the mat.\n");
    CHECK_EQ(wr_style_measure(tx, 0, tx_len(tx->text), &m, NULL), GE_OK);
    CHECK_EQ(m.letters, 17);
    CHECK_EQ(m.sounds, 6);
    CHECK_EQ(wr_style_value(&m, WR_SV_KINCAID), -14);
    CHECK_EQ(wr_style_value(&m, WR_SV_FLESCH), 1161);
    CHECK_EQ(wr_style_value(&m, WR_SV_ARI), -51);
    CHECK_EQ(wr_style_value(&m, WR_SV_SMOG), 30);
    CHECK_EQ(wr_style_value(&m, WR_SV_FOG), 24);
    CHECK_EQ(wr_style_value(&m, WR_SV_LIX), 60);
    tx_doc_free(tx);
    CHECK_EQ(mem_used(), 0);
}

static void test_remarks(void)
{
    static const char *const want[] = {
        "4 was not bitten by it! Was he?", "2 was not bitten",
        "1 In order to", "8 to to", "1 Utilization", "1 basically",
        "2 is being demonstrated"
    };
    TxDoc *tx = load(sample);
    WrStyleLook k;
    WrRemark f;
    char s[80];
    u32 pos = 0;
    u16 n = 0, len;
    int rc;

    k.kinds = WR_SR_PHRASE | WR_SR_PASSIVE | WR_SR_LONG | WR_SR_DOUBLE;
    k.limit = 14;
    CHECK_EQ(wr_style_begin(), GE_OK);
    while ((rc = wr_style_next(tx, &pos, tx_len(tx->text), &k, &f, NULL)) ==
           GE_OK && n < 20) {
        gus_fmt(s, sizeof s, "%u ", (unsigned)f.kind);
        len = (u16)strlen(s);
        s[len + tx_read(tx->text, f.from, (u8 *)s + len,
                        (u16)GUS_MIN(f.to - f.from, 60))] = 0;
        if (n == 0)
            CHECK(f.kind == WR_SR_LONG && f.words == 15 &&
                  strncmp(s, "4 Mr. Smith", 11) == 0);
        else if (n < GUS_COUNT(want))
            CHECK_STR(s, want[n]);
        n++;
    }
    CHECK_EQ(rc, GE_NOTFOUND);
    CHECK_EQ(n, GUS_COUNT(want));
    k.kinds = WR_SR_PASSIVE;
    pos = 0;
    CHECK_EQ(wr_style_next(tx, &pos, tx_len(tx->text), &k, &f, NULL), GE_OK);
    CHECK_EQ(f.kind, WR_SR_PASSIVE);
    wr_style_end();
    tx_doc_free(tx);
    CHECK_EQ(mem_used(), 0);
}

static void gold_values(void)
{
    dt_gold("write_style_vt100");
}

static void gold_remark(void)
{
    dt_gold("write_remark_vt100");
}

static void test_ui(void)
{
    static const Step go[] = {
        { 0, 0, gold_values }, { 0, "\r", 0 },
        { 0, "\r", 0 },                         /* was not bitten: next */
        { 0, "\r", 0 },                         /* In order to */
        { 0, 0, gold_remark }, { 0, "\033h", 0 },   /* to to */
        { 0, "\r", 0 },                         /* Utilization */
        { 0, "\033h", 0 },                      /* basically: goes */
        { 0, "\r", 0 }, { 0, "\r", 0 }          /* passive; no more */
    };
    static const Step report[] = { { 0, "\033r", 0 } };

    wt_write("s.gw", sample);
    wt_open_tty();
    CHECK_EQ(app_open("s.gw"), GE_OK);
    wt_pause();
    ASKING(go, tui_cmd(CMD_DOC_STYLE, NULL));
    CHECK(gus_strstr(wt_text(), "/In order to leave, he", 0) != NULL);
    CHECK(gus_strstr(wt_text(), "/Utilization of everything is", 0) != NULL);
    ASKING(report, tui_cmd(CMD_DOC_STYLE, NULL));
    CHECK(gus_strstr(wt_text(), "Style of s.gw/", 0) != NULL);
    CHECK(gus_strstr(wt_text(), "Kincaid (school years)\t", 0) != NULL);
    CHECK_EQ(app_open("s.gw"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(!doc_modified(wt_win()->d->doc));
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_measures);
    GT_RUN(test_remarks);
    GT_RUN(test_ui);
    tk_end();
    return GT_END();
}
