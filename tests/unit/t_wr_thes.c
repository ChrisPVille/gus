/* t_wr_thes.c -- the thesaurus: its file, endings, the dialog (WR-28). */
#include "gtest.h"
#include "t_wr.h"
#include "gusthes.h"

/* 1 if a sense of the word lists the other one as this kind. */
static int lists(const char *word, const char *other, int kind)
{
    char found[TH_WORD_MAX + 1], item[TH_WORD_MAX + 1];
    ThSense s[TH_SENSES];
    int n = th_find(word, found, s, TH_SENSES), k;
    u16 i;
    u8 have;

    for (k = 0; k < n; k++)
        for (i = 0; th_item(&s[k], i, item, &have); i++)
            if (strcmp(item, other) == 0 && have == kind)
                return 1;
    return 0;
}

static void test_words(void)
{
    char found[TH_WORD_MAX + 1], item[TH_WORD_MAX + 1];
    ThSense s[TH_SENSES];
    static const char *const forms[][2] = {
        { "Garden", "garden" }, { "gardens", "garden" },
        { "cities", "city" }, { "moved", "move" }, { "MOVING", "move" },
        { "walked", "walk" }, { "stopped", "stop" }, { "bigger", "big" },
        { "biggest", "big" }, { "easily", "easy" }, { "watches", "" },
        { "in fact", "in fact" }, { "q", "" }, { "", "" },
        { "a word that is much longer than any that could be there", "" }
    };
    u16 i;
    u8 kind;
    int n;

    CHECK_EQ(th_find("garden", found, s, TH_SENSES), 0);    /* not open */
    CHECK_EQ(th_open("klingon", NULL), GE_NOTFOUND);
    CHECK_EQ(th_open("english", NULL), GE_OK);
    CHECK(lists("big", "large", TH_SAME));
    CHECK(lists("big", "small", TH_OPPOSITE));
    CHECK(lists("small", "big", TH_OPPOSITE));
    CHECK(!lists("big", "big", TH_SAME));
    CHECK(lists("plan", "scheme", TH_SAME));
    n = th_find("argument", found, s, TH_SENSES);
    CHECK_EQ(n, 2);
    CHECK_EQ(s[0].pos, TH_NOUN);
    CHECK(th_item(&s[1], 0, item, &kind));
    CHECK(!th_item(&s[1], s[1].n, item, &kind));
    CHECK_EQ(th_find("argument", found, s, 1), 1);
    for (i = 0; i < GUS_COUNT(forms); i++) {
        n = th_find(forms[i][0], found, s, TH_SENSES);
        CHECK_EQ(n > 0, forms[i][1][0] != 0);
        if (n > 0)
            CHECK_STR(found, forms[i][1]);
    }
    th_close();
}

/* Files that are none, or cut off, give errors or nothing. */
static void test_damaged(void)
{
    static u8 b[24];
    char found[TH_WORD_MAX + 1], item[TH_WORD_MAX + 1];
    ThSense s[TH_SENSES];
    u8 kind;
    OsFile f;
    u16 i;

    wt_write("bad.gth", "no thesaurus, but longer than its header is");
    CHECK_EQ(th_open("", "bad.gth"), GE_FORMAT);
    wt_write("bad.gth", "GTH");
    CHECK_EQ(th_open("", "bad.gth"), GE_FORMAT);
    memcpy(b, "GTH\x1a", 4);
    b[4] = 2;
    f = os_open("bad.gth", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, b, sizeof b);
    os_close(f);
    CHECK_EQ(th_open("", "bad.gth"), GE_VERSION);
    /* Numbers that lead nowhere. */
    b[4] = 1;
    for (i = 0; i < 60; i++) {
        b[8] = (u8)(i + 1);
        b[12] = (u8)(i * 7);
        b[16] = (u8)(i * 11);
        f = os_open("bad.gth", OS_WR | OS_CREATE | OS_TRUNC);
        os_write(f, b, sizeof b);
        os_close(f);
        CHECK_EQ(th_open("", "bad.gth"), GE_OK);
        if (th_find("word", found, s, TH_SENSES) > 0)
            (void)th_item(&s[0], 0, item, &kind);
        th_close();
    }
    CHECK_EQ(mem_used(), 0);
}

static void gold(void)
{
    dt_gold("write_thesaurus_vt100");
}

static void see_opposite(void)
{
    CHECK(dt_sees("not in the thesaurus"));
}

static void test_ui(void)
{
    static const Step steps[] = {
        { 0, 0, gold }, { 0, "\t", 0 }, { 0, "\033[B", 0 }, { 0, "\r", 0 }
    };
    static const Step unknown[] = {
        { 0, 0, see_opposite }, { 0, "\033", 0 }
    };

    wt_write("t.gw", "%gus write 1\n@p A Garden with trees.\n@p Xyzzy\n");
    wt_open_tty();
    CHECK_EQ(app_open("t.gw"), GE_OK);
    wt_pause();
    ed_goto(wt_win()->v, 4);
    ASKING(steps, tui_cmd(CMD_SPELL_THESAURUS, NULL));
    CHECK_STR(wt_text(), "A Yard with trees./Xyzzy");
    ed_goto(wt_win()->v, tx_len(wt_win()->d->tx->text) - 1);
    ASKING(unknown, tui_cmd(CMD_SPELL_THESAURUS, NULL));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "A Garden with trees./Xyzzy");
    wt_close();
    CHECK_EQ(mem_used(), 0);
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_words);
    GT_RUN(test_damaged);
    GT_RUN(test_ui);
    tk_end();
    return GT_END();
}
