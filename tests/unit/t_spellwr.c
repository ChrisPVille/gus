/* t_spellwr.c -- Write: spelling marks and the correction dialog. (Named so
 * that the DOS runner puts the dictionary beside it.) */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"
#include "gusspell.h"

static const Step enter[] = { { SK_ENTER, 0, 0 } };

static void open_text(const char *text)
{
    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    wt_type(text);
    wt_pause();
}

/* The marks on a range as the editor gets them: "2-6 10-13". */
static const char *marks(u32 from, u32 to)
{
    static char buf[80];
    EdMark m[8];
    int i, n = wr_spell_marks(wt_win(), wt_win()->v, from, to, m, 8);
    u16 k = 0;

    buf[0] = 0;
    for (i = 0; i < n; i++)
        k = (u16)(k + gus_fmt(buf + k, (u16)(sizeof buf - k), "%s%lu-%lu",
                              i ? " " : "", (unsigned long)m[i].from,
                              (unsigned long)m[i].to));
    return buf;
}

/* The marks of the line that starts at `from`, as wide as the text. */
static const char *all_marks(void)
{
    return marks(0, tx_para_end(wt_win()->d->tx->text, 0) + 1);
}

static void test_marks(void)
{
    WrWin *w;
    int x;

    open_text("A wrod and anothr wrod here.");
    w = wt_win();
    CHECK_STR(all_marks(), "2-6 11-17 18-22");
    /* On the screen: another attribute than its neighbours. */
    x = 1 + 2;
    CHECK(scr_cell(x, 2)->mono != scr_cell(x - 2, 2)->mono ||
          scr_cell(x, 2)->color != scr_cell(x - 2, 2)->color);
    /* Put right: the marks behind move along, this one goes. */
    ed_select(w->v, 2, 6);
    wt_type("word");
    CHECK_STR(all_marks(), "11-17 18-22");
    wt_pause();
    CHECK_STR(all_marks(), "11-17 18-22");
    CHECK(scr_cell(x, 2)->mono == scr_cell(x - 2, 2)->mono);
    ed_goto(w->v, 0);
    wt_type("So ");
    CHECK_STR(all_marks(), "14-20 21-25");
    wt_pause();
    CHECK_STR(all_marks(), "14-20 21-25");
    CHECK_EQ(tui_win_class(w->win)->idle(w->win), 0);

    /* A word being written is left alone until the cursor leaves it. */
    ed_goto(w->v, tx_len(w->d->tx->text) - 1);
    wt_type(" Hte");
    wt_pause();
    CHECK_STR(all_marks(), "14-20 21-25");
    wt_type(" ");
    wt_pause();
    CHECK_STR(all_marks(), "14-20 21-25 32-35");
    CHECK(tk_consistent());

    /* Code is not checked. */
    wt_cmd(CMD_PARA_STYLE, "code");
    wt_pause();
    CHECK_STR(all_marks(), "");
    wt_cmd(CMD_PARA_STYLE, "p");
    wt_pause();
    CHECK_STR(all_marks(), "14-20 21-25 32-35");

    /* Off and on. */
    CHECK_EQ(wt_cmd(CMD_VIEW_SPELLING, NULL), GE_OK);
    CHECK_STR(all_marks(), "");
    CHECK(!(tui_cmd_state(CMD_VIEW_SPELLING) & TUI_CS_CHECKED));
    CHECK_STR(app_setting("spell.marks", "?"), "0");
    CHECK_EQ(wt_cmd(CMD_VIEW_SPELLING, NULL), GE_OK);
    wt_pause();
    CHECK_STR(all_marks(), "14-20 21-25 32-35");
    /* Nor is an object: its words are for the program. */
    CHECK(tx_style_id(w->d->tx, "object", 1) >= TXS_USER);
    CHECK_EQ(wt_cmd(CMD_PARA_STYLE, "object"), GE_OK);
    wt_pause();
    CHECK_STR(all_marks(), "");
    wt_close();
}

static void quiet(const char *style, int want)
{
    CHECK(tx_style_id(wt_win()->d->tx, style, 1) >= 0);
    CHECK_EQ(wt_cmd(CMD_PARA_STYLE, style), GE_OK);
    wt_pause();
    CHECK_STR(all_marks(), want ? "2-6" : "");
}

static const char *after(u32 from, u32 to)
{
    (void)marks(from, to);
    wt_pause();
    return marks(from, to);
}

/* What the program writes: neither marks nor questions. */
static void test_made(void)
{
#ifdef GUS_FULL
    u32 row, par;
#endif

    open_text("A wrod ");
    quiet("toc2", 0);
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(enter, tui_cmd(CMD_SPELL_CHECK, NULL));      /* only "complete" */
    quiet("ix1", 0);
    quiet("ix2", 0);
    quiet("li", 1);
    wt_close();

    /* A formula shows its value; a cell with text is spelt. */
    wt_write("made.gw", "%gus write 1\n@tr =wrod\n@tr wrod\n@li wrod\n"
             "@p Plain\n");
    wt_open_mem();
    CHECK_EQ(app_open("made.gw"), GE_OK);
    ed_goto(wt_win()->v, 16);
    CHECK_STR(after(0, 5), "");
    CHECK_STR(after(6, 10), "6-10");
    CHECK_STR(after(11, 15), "11-15");
#ifdef GUS_FULL
    /* The report of the style checker: its tables and lists. */
    CHECK_EQ(tx_prop_set(wt_win()->d->tx, "made", "style"), GE_OK);
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(enter, tui_cmd(CMD_SPELL_CHECK, NULL));      /* "complete" */
    wt_close();
    /* Rows that come from a workbook. */
    wt_write("linked.gw", "%gus write 1\n@table link=a.gc range=A1:B2\n"
             "@tr Wrod\tother\n@tr Anothr\tx\n@p wrod Plain\n");
    wt_open_mem();
    /* The workbook is not there, and Write says so. */
    ASKING(enter, CHECK_EQ(app_open("linked.gw"), GE_OK));
    row = tx_para_pos(wt_win()->d->tx->text, 2);
    par = tx_para_pos(wt_win()->d->tx->text, 3);
    ed_goto(wt_win()->v, par + 8);
    CHECK_STR(after(row, row + 6), "");
    CHECK(after(par, par + 10)[0] != 0);
#endif
    wt_close();
}

/* After random edits the marks are those of a fresh look. */
static void test_random(void)
{
    static const char *const bits[] = {
        "wrod ", "the ", "x", " ", "anothr", "good word ", "'", "\n"
    };
    static char was[80];
    WrWin *w;
    u32 seed = 7, len, a;
    int i, k;

    open_text("Some wrod to begin with.");
    w = wt_win();
    for (i = 0; i < 60; i++) {
        seed = seed * 1103515245UL + 12345;
        k = (int)(seed >> 16 & 15);
        len = tx_len(w->d->tx->text);
        a = (seed >> 8) % len;
        if (k < 8 && len < 70) {
            ed_goto(w->v, a);
            wt_type(bits[k]);
        } else {
            ed_select(w->v, a, GUS_MIN(a + (u32)(k & 7) + 1, len - 1));
            tk_type(SK_DEL);
        }
        if (i % 3 != 0)
            continue;
        ed_goto(w->v, tx_len(w->d->tx->text) - 1);
        wt_pause();
        gus_strlcpy(was, all_marks(), sizeof was);
        for (k = 0; k < (int)w->lines; k++)
            w->line[k].len = 0;
        (void)all_marks();
        wt_pause();
        CHECK_STR(all_marks(), was);
    }
    CHECK(tk_consistent());
    wt_close();
}

static void test_dialog(void)
{
    /* Change with the first suggestion or a typed one, Change All, Ignore,
     * Ignore All, and the end. */
    static const Step steps[] = {
        { SK_ALT | 't', 0, 0 }, { 'w', 0, 0 }, { 'o', 0, 0 }, { 'r', 0, 0 },
        { 'd', 0, 0 }, { SK_ALT | 'l', 0, 0 },
        { SK_ALT | 'i', 0, 0 },         /* zzyzx, the first one */
        { SK_ALT | 'g', 0, 0 },         /* the second, and all */
        { SK_ENTER, 0, 0 }              /* complete */
    };
    static const Step add[] = {
        { SK_ALT | 'a', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wrap[] = {
        { 'y', 0, 0 }, { SK_ESC, 0, 0 }
    };

    open_text("A wrod and wrod zzyzx zzyzx zzyzx.");
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(steps, tui_cmd(CMD_SPELL_CHECK, NULL));
    CHECK_STR(wt_text(), "A word and word zzyzx zzyzx zzyzx.");
    wt_pause();
    CHECK_STR(all_marks(), "");
    /* Nothing is left to do. */
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(enter, tui_cmd(CMD_SPELL_CHECK, NULL));
    /* The user's own dictionary. */
    wt_type("Grimbald ");
    wt_pause();
    CHECK_STR(all_marks(), "0-8");
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(add, tui_cmd(CMD_SPELL_CHECK, NULL));
    wt_pause();
    CHECK_STR(all_marks(), "");
    /* From the middle, over the end; the list of changes still holds. */
    wt_cmd(CMD_EDIT_TOP, NULL);
    wt_type("Qwrtz wrod ");
    ASKING(wrap, tui_cmd(CMD_SPELL_CHECK, NULL));
    CHECK_STR(wt_sel(), "Qwrtz");
    wt_close();

    /* A new session knows the added word only. */
    open_text("Grimbald zzyzx ");
    CHECK_STR(all_marks(), "9-14");
    wt_close();
}

static void test_reopen(void)
{
    open_text("wrod");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "s.gw"), GE_OK);
    wt_close();
    wt_open_mem();
    CHECK_EQ(app_open("s.gw"), GE_OK);
    ed_goto(wt_win()->v, 4);
    wt_type(" x");
    wt_pause();
    CHECK_STR(all_marks(), "0-4");
    wt_close();
}

/* Within a comment a misspelt word keeps its mark, which looks different. */
static void test_comment(void)
{
    static u8 op[80];
    static const u32 want[5][3] = {
        { 0, 2, 1 }, { 2, 6, 0 }, { 6, 11, 1 }, { 11, 17, 0 }, { 18, 22, 0 }
    };
    TxComment c;
    EdMark m[8];
    WrWin *w;
    int i;

    open_text("A wrod and anothr wrod here.");
    w = wt_win();
    memset(&c, 0, sizeof c);
    c.id = 1;
    c.to = 14;
    c.author = "A";
    c.text = "a";
    CHECK_EQ(doc_apply(w->d->doc, op, tx_op_cmt(op, sizeof op, &c), 0),
             GE_OK);
    ed_marks_changed(w->v, 0, 14);
    wt_pause();
    CHECK_EQ(wr_marks(w, w->v, 0, tx_len(w->d->tx->text), m, 8), 5);
    for (i = 0; i < 5; i++)
        CHECK(m[i].from == want[i][0] && m[i].to == want[i][1] &&
              m[i].note == want[i][2]);
    CHECK(scr_cell(1, 2)->mono != scr_cell(3, 2)->mono);
    CHECK(scr_cell(1, 2)->mono != scr_cell(25, 2)->mono);
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    if (sp_open("english") != GE_OK) {
        printf("no dictionary\n");
        CHECK(!"english.gsd is missing");
    } else {
        sp_close();
        GT_RUN(test_marks);
        GT_RUN(test_comment);
        GT_RUN(test_made);
        GT_RUN(test_random);
        GT_RUN(test_dialog);
        GT_RUN(test_reopen);
    }
    tk_end();
    return GT_END();
}
