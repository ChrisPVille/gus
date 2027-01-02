/* t_ed_sug.c -- suggest mode in the editor view (WR-14): typing, deleting,
 * overtyping, new paragraphs, formats, the clipboard, undo; and random
 * editing, after which the document without suggestions must be the one it
 * began with. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"

#ifdef GUS_HOST
#define ROUNDS 60
#define EDITS 300
#else
#define ROUNDS 4
#define EDITS 50
#endif

#define FILE_MAX 30000U

static u32 seed;
static char *file;              /* a document as a .gw file */

static u32 rnd(u32 n)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (seed >> 8) % n;
}

static EdView *start(const char *text)
{
    EdView *v;

    CHECK(tk_open_mem(41, 12));
    eh_open(text);
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 1, 41, 10, 0);
    ed_set_suggest(v, "Ann");
    return v;
}

/* The text with what is suggested: [inserted], (deleted), and '~' in front of
 * a line about which a format is suggested or in which one is. */
static const char *marked(const EdView *v)
{
    static char buf[600];
    u32 pos, a, b;
    int n = 0, i, k, on = 0, now;
    TxComment c;
    u16 attr;
    u8 ch;

    for (pos = 0; pos <= ed_last(v) && n < (int)sizeof buf - 8; pos++) {
        ch = tx_char(v->t, pos);
        attr = tx_attr(v->t, pos);
        if (ch == '\n')
            attr = (u16)((attr & TXP_SUG_INS ? TXA_SUG_INS : 0) |
                         (attr & TXP_SUG_DEL ? TXA_SUG_DEL : 0));
        now = attr & TXA_SUG_DEL ? 2 : attr & TXA_SUG_INS ? 1 : 0;
        if (now != on && on != 0)
            buf[n++] = on == 2 ? ')' : ']';
        if (now != on && now != 0)
            buf[n++] = now == 2 ? '(' : '[';
        on = now;
        for (i = 0; (k = tx_sug_near(v->tx, pos, pos + 1, &i, &a, &b)) >= 0; )
            if (a == pos && tx_cmt_get(v->tx, k, &c) == GE_OK &&
                (c.flags & TXC_FMT))
                buf[n++] = '~';
        if (pos < ed_last(v))
            buf[n++] = (char)(ch == '\n' ? '/' : ch);
    }
    buf[n] = 0;
    return buf;
}

static void settle_all(EdView *v, int accept)
{
    TxComment c;
    int n;

    while ((n = tx_cmt_count(v->tx)) > 0 && gt_fails < 20) {
        CHECK_EQ(tx_cmt_get(v->tx, n - 1, &c), GE_OK);
        CHECK_EQ(ed_settle(v, c.id, accept), GE_OK);
    }
}

/* ================= single cases ================= */

static void test_typing(void)
{
    EdView *v = start("The brown fox");

    ed_goto(v, 4);
    eh_type("quick ");
    CHECK_STR(marked(v), "The [quick ]brown fox");
    CHECK(eh_ok());
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "The [quic]brown fox");
    eh_type("k ");
    CHECK_EQ(tx_sug_count(v->tx), 1);
    tk_type(SK_RIGHT);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);           /* what one suggested oneself goes */
    CHECK_STR(marked(v), "The [quick](b)rown fox");
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "The (b)rown fox");
    CHECK_EQ(tx_sug_count(v->tx), 1);
    CHECK_EQ(ed_pos(v), 4);
    tk_type(SK_BKSP);
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "Th(e b)rown fox");
    CHECK_EQ(tx_sug_count(v->tx), 1);
    tk_type(SK_DEL);            /* passes over those, and marks the r */
    CHECK_STR(marked(v), "Th(e br)own fox");
    CHECK_EQ(ed_pos(v), 6);
    CHECK(eh_ok());
    while (tx_cmt_count(v->tx) > 0)
        CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_EQ(tx_cmt_count(v->tx), 0);
    CHECK_STR(eh_text(v), "The |brown fox");
    CHECK(eh_ok());
    eh_close();
}

static void test_replace(void)
{
    EdView *v = start("The brown fox");

    ed_select(v, 4, 9);
    eh_type("red");
    CHECK_STR(marked(v), "The (brown)[red] fox");
    CHECK_EQ(ed_pos(v), 12);
    CHECK_EQ(tx_sug_count(v->tx), 2);
    CHECK_EQ(ed_settle(v, 1, 1), GE_OK);    /* both */
    CHECK_STR(marked(v), "The red fox");
    CHECK_EQ(ed_pos(v), 7);
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(marked(v), "The (brown)[red] fox");
    CHECK_EQ(ed_settle(v, 2, 0), GE_OK);
    CHECK_STR(marked(v), "The brown fox");
    CHECK_EQ(tx_cmt_count(v->tx), 0);
    CHECK(eh_ok());
    /* Overtyping. */
    ed_goto(v, 10);
    CHECK_EQ(eh_cmd(CMD_EDIT_OVERTYPE), GE_OK);
    eh_type("dogs");
    CHECK_STR(marked(v), "The brown [dogs](fox)");
    CHECK_EQ(ed_pos(v), 14);
    CHECK_EQ(tx_sug_count(v->tx), 2);
    CHECK(eh_ok());
    eh_close();
}

static void test_paragraphs(void)
{
    EdView *v = start("One two\nThree");

    CHECK_EQ(eh_style("h1"), GE_OK);
    CHECK_STR(marked(v), "~One two/Three");
    settle_all(v, 1);
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    ed_goto(v, 7);
    tk_type(SK_ENTER);          /* the rest becomes ordinary text */
    CHECK_EQ(eh_pattr(v, 0), TXS_H1 | TXP_SUG_INS);
    CHECK_EQ(eh_pattr(v, 8), TXS_P);
    eh_type("New");
    CHECK_STR(marked(v), "One two[/New]~/Three");
    CHECK(eh_ok());
    CHECK_EQ(ed_settle(v, 1, 0), GE_OK);
    CHECK_STR(marked(v), "One two/Three");
    CHECK_EQ(tx_cmt_count(v->tx), 0);
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    CHECK_EQ(eh_pattr(v, 9), TXS_P);
    /* Joining two paragraphs. */
    ed_goto(v, 8);
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "One two(/)Three");
    CHECK_EQ(ed_settle(v, 1, 1), GE_OK);
    CHECK_STR(marked(v), "One twoThree");
    CHECK_EQ(eh_pattr(v, 0), TXS_H1);
    CHECK(eh_ok());
    ed_select(v, 0, 3);
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_STR(marked(v), "~One twoThree");
    CHECK_EQ(eh_cmd(CMD_TEXT_BOLD), GE_OK);
    CHECK_STR(marked(v), "One twoThree");
    CHECK(eh_ok());
    eh_close();
}

static void test_clipboard(void)
{
    EdView *v = start("one two three");

    ed_select(v, 4, 7);
    eh_type("2");
    CHECK_STR(marked(v), "one (two)[2] three");
    ed_select(v, 2, 10);
    CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);
    ed_goto(v, 14);
    CHECK_EQ(eh_cmd(CMD_EDIT_PASTE), GE_OK);    /* all of it is new */
    CHECK_STR(marked(v), "one (two)[2] three[e 2 t]");
    settle_all(v, 1);
    CHECK_STR(marked(v), "one 2 threee 2 t");
    while (tx_sug_count(v->tx) < 3)
        CHECK_EQ(ed_undo(v), GE_OK);
    ed_set_suggest(v, NULL);
    settle_all(v, 0);
    CHECK_STR(marked(v), "one two three");
    /* Without the mode it is what it was. */
    ed_goto(v, 13);
    CHECK_EQ(eh_cmd(CMD_EDIT_PASTE), GE_OK);
    CHECK_STR(marked(v), "one two threee (two)[2] t");
    CHECK_EQ(tx_sug_count(v->tx), 2);
    ed_goto(v, 19);
    CHECK_EQ(eh_cmd(CMD_EDIT_PASTE), GE_OK);
    CHECK_STR(marked(v), "one two threee (two)[2]e (two)[2] t t");
    CHECK_EQ(tx_sug_count(v->tx), 4);
    CHECK(eh_ok());
    ed_set_suggest(v, "Ann");
    ed_select(v, 0, 3);
    CHECK_EQ(eh_cmd(CMD_EDIT_CUT), GE_OK);
    CHECK_STR(marked(v), "(one) two threee (two)[2]e (two)[2] t t");
    CHECK_EQ(ed_clip_len(), 3);
    eh_close();
}

/* The last item of a list is one where it is pasted: that is suggested, too. */
static void test_paste_list(void)
{
    int accept;

    for (accept = 0; accept < 2; accept++) {
        EdView *v = start("one\ntwo\n\nend");

        ed_set_suggest(v, NULL);
        ed_select(v, 0, 7);
        CHECK_EQ(eh_style("li"), GE_OK);
        CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);
        ed_set_suggest(v, "Ann");
        ed_goto(v, 8);
        CHECK_EQ(eh_cmd(CMD_EDIT_PASTE), GE_OK);
        CHECK_EQ(eh_pattr(v, 8) & TXP_STYLE, TXS_LI);
        CHECK_EQ(eh_pattr(v, 12) & TXP_STYLE, TXS_LI);
        settle_all(v, accept);
        CHECK_EQ(tx_sug_count(v->tx), 0);
        CHECK_EQ(eh_pattr(v, 8), accept ? TXS_LI : TXS_P);
        CHECK_EQ(tx_len(v->t), accept ? 20 : 13);
        if (accept)
            CHECK_EQ(eh_pattr(v, 12), TXS_LI);
        CHECK(eh_ok());
        eh_close();
    }
}

/* Changes without the mode, around and in what others have suggested. */
static void test_direct(void)
{
    EdView *v = start("one two three");

    ed_goto(v, 4);
    eh_type("abc ");
    ed_set_suggest(v, NULL);
    eh_type("X");               /* at its end: not part of it */
    CHECK_STR(marked(v), "one [abc ]Xtwo three");
    ed_goto(v, 6);
    eh_type("Y");               /* in it: part of it */
    tk_type(SK_ENTER);
    CHECK_STR(marked(v), "one [abY/c ]Xtwo three");
    CHECK(eh_ok());
    ed_select(v, 2, 11);
    tk_type(SK_DEL);
    CHECK_STR(marked(v), "ontwo three");
    CHECK_EQ(ed_undo(v), GE_OK);
    CHECK_STR(marked(v), "one [abY/c ]Xtwo three");
    ed_set_suggest(v, "Bob");
    ed_goto(v, 6);
    eh_type("+");               /* his own, in Ann's */
    CHECK_EQ(tx_sug_count(v->tx), 2);
    settle_all(v, 0);
    CHECK_STR(marked(v), "one Xtwo three");
    CHECK(eh_ok());
    eh_close();
}

/* ================= how it looks ================= */

static void test_look(void)
{
    EdView *v = start("one two three four\nfive");

    ed_goto(v, 4);
    eh_type("x");
    ed_select(v, 9, 14);
    tk_type(SK_DEL);
    tui_update();
    CHECK(scr_cell(4, 1)->mono & SCR_UNDER);
    CHECK((scr_cell(10, 1)->mono & (SCR_UNDER | SCR_REVERSE)) ==
          (SCR_UNDER | SCR_REVERSE));
    CHECK_EQ(scr_cell(2, 1)->mono, 0);
    CHECK_EQ(scr_cell(40, 1)->ch, SG_VLINE);
    CHECK_EQ(scr_cell(40, 2)->ch, ' ');
    settle_all(v, 1);
    tui_update();
    CHECK_EQ(scr_cell(40, 1)->ch, ' ');
    CHECK_EQ(scr_cell(4, 1)->mono, 0);
    eh_close();
}

/* ================= random editing ================= */

static void save(const TxDoc *d)
{
    IoWr w;

    io_wr_mem(&w, (u8 *)file, FILE_MAX - 1);
    CHECK_EQ(tx_gw_save(d, &w, 0), GE_OK);
    file[w.len] = '\0';
}

/* What the document is without what has been suggested. */
static u32 original(const TxDoc *d)
{
    TxDoc *c = NULL;
    IoRd r;
    u32 sum;

    save(d);
    io_rd_mem(&r, (const u8 *)file, (u16)strlen(file));
    CHECK_EQ(tx_gw_load(&c, &r), GE_OK);
    CHECK_EQ(tx_sug_view(c, d, TXV_ORIGINAL), GE_OK);
    sum = tx_checksum(c->text);
    tx_doc_free(c);
    return sum;
}

/* Text that no undo takes away. */
static void add(const char *s, u16 pattr)
{
    const u32 pos = tx_len(((TxDoc *)doc_model(eh_doc))->text) - 1;
    u8 op[300];
    u16 n = tx_op_insert(op, sizeof op, pos, (const u8 *)s, (u16)strlen(s), 0);

    CHECK_EQ(doc_apply(eh_doc, op, n, DOC_NOUNDO), GE_OK);
    n = tx_op_insert(op, sizeof op, pos + (u32)strlen(s), (const u8 *)"\n", 1,
                     pattr);
    CHECK_EQ(doc_apply(eh_doc, op, n, DOC_NOUNDO), GE_OK);
}

static u32 random_pos(EdView *v)
{
    u32 a = v->cur, d;

    if (rnd(3) == 0)
        return rnd(tx_len(v->t));
    d = rnd(60);
    if (rnd(2))
        return a > d ? a - d : 0;
    return GUS_MIN(a + d, ed_last(v));
}

static const u16 changes[] = {
    CMD_EDIT_DELWORDLEFT, CMD_EDIT_DELWORDRIGHT, CMD_EDIT_CUT, CMD_EDIT_COPY,
    CMD_EDIT_PASTE, CMD_EDIT_UNDO, CMD_EDIT_REDO, CMD_TEXT_BOLD,
    CMD_TEXT_SUPER, CMD_PARA_CENTER, CMD_PARA_ALIGN, CMD_PARA_BREAK,
    CMD_EDIT_OVERTYPE, CMD_EDIT_EXTEND, CMD_TEXT_PLAIN
};

static void one_edit(EdView *v, int direct)
{
    TxComment c;
    u8 text[40];
    u16 n, i;

    switch (rnd(12)) {
    case 0:
    case 1:
    case 2:
        for (i = 0; i <= (u16)rnd(4); i++)
            tk_type((u16)(rnd(6) ? 'a' + rnd(26) : ' '));
        break;
    case 3:
        tk_type(rnd(4) ? SK_BKSP : SK_ENTER);
        break;
    case 4:
        tk_type(rnd(5) ? SK_DEL : SK_TAB);
        break;
    case 5:
    case 6:
        ed_goto(v, random_pos(v));
        break;
    case 7:
        ed_select(v, random_pos(v), random_pos(v));
        break;
    case 8:
        (void)eh_cmd(changes[rnd(GUS_COUNT(changes))]);
        break;
    case 9:
        n = (u16)(1 + rnd(sizeof text));
        for (i = 0; i < n; i++)
            text[i] = (u8)(rnd(20) ? 'A' + rnd(26) : '\n');
        if (tx_len(v->t) < 4000)
            CHECK_EQ(ed_replace_selection(v, text, n, ED_ATTR_KEEP), GE_OK);
        break;
    case 10:
        (void)ed_set_style(v, (int)rnd(17));    /* no row becomes text */
        break;
    default:
        if (!direct)
            break;
        if (rnd(3) == 0)
            ed_set_suggest(v, ed_suggesting(v) ? NULL :
                           v == eh[0].v ? "Ann" : "Bob");
        else if (tx_sug_count(v->tx) > 0 &&
                 tx_cmt_get(v->tx, (int)rnd((u32)tx_cmt_count(v->tx)),
                            &c) == GE_OK)
            CHECK_EQ(ed_settle(v, c.id, (int)rnd(2)), GE_OK);
    }
}

static void test_random(void)
{
    int round, i, bad;
    u32 start_at, sum;

    file = (char *)mem_palloc(FILE_MAX);
    CHECK(file != NULL);
    for (round = 0; round < ROUNDS; round++) {
        seed = start_at = 500UL + (u32)round;
        CHECK(tk_open_mem(80, 25));
        eh_open("");
        add("Heading", TXS_H1);
        add("Some text of the first paragraph", TXS_P);
        add("And of the second one, which takes more than one line in a "
            "narrow window and goes on for a while", TXP_BREAK);
        add("A list", TXS_OL);
        add("The end of it", TXS_OL);
        (void)eh_view(1, 34, 10, 20 + (int)rnd(20), 6 + (int)rnd(8), TW_DOC);
        (void)eh_view(0, 0, 1, round & 1 ? 80 : 12 + (int)rnd(40),
                      3 + (int)rnd(12), 0);
        ed_set_suggest(eh[0].v, "Ann");
        ed_set_suggest(eh[1].v, "Bob");
        sum = original(eh[0].v->tx);
        for (i = 0; i < EDITS; i++) {
            if (rnd(20) == 0)
                tui_win_activate(eh[rnd(2)].w);
            one_edit(eh[tui_win_active() == eh[1].w].v, round & 2);
            if (rnd(4) == 0)
                continue;
            bad = !eh_ok();
            CHECK(tx_check(eh[0].v->t) == GE_OK);
            CHECK(!bad);
            if (!(round & 2) && rnd(8) == 0 && !bad) {
                bad = original(eh[0].v->tx) != sum;
                CHECK(!bad);
            }
            if (bad) {
                printf("seed %lu, edit %d\n", (unsigned long)start_at, i);
                break;
            }
        }
        if (!(round & 2) && gt_fails == 0) {
            settle_all(eh[0].v, 0);
            CHECK(tx_checksum(eh[0].v->t) == sum);
            CHECK(eh_ok());
        }
        eh_close();
        if (gt_fails > 0)
            break;
    }
    mem_pfree(file);
}

/* A character that GUS has not, {u+0141}, is suggested and taken back whole. */
static void test_tag(void)
{
    EdView *v = start("a{u+0142}b");

    ed_goto(v, 0);
    tui_no_char(0x141);
    CHECK_STR(marked(v), "[{u+0141}]a{u+0142}b");
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "a{u+0142}b");
    tk_type(SK_RIGHT);
    tk_type(SK_DEL);
    CHECK_STR(marked(v), "a({u+0142})b");
    CHECK_EQ(ed_undo(v), GE_OK);
    ed_goto(v, 9);
    tk_type(SK_BKSP);
    CHECK_STR(marked(v), "a({u+0142})b");
    CHECK_EQ(ed_undo(v), GE_OK);
    ed_goto(v, 1);
    tk_type(SK_INS);                    /* typed over */
    tk_type('x');
    CHECK_STR(marked(v), "a[x]({u+0142})b");
    tk_type(SK_INS);
    CHECK(eh_ok());
    eh_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_typing);
    GT_RUN(test_tag);
    GT_RUN(test_replace);
    GT_RUN(test_paragraphs);
    GT_RUN(test_clipboard);
    GT_RUN(test_paste_list);
    GT_RUN(test_direct);
    GT_RUN(test_look);
    GT_RUN(test_random);
    tk_end();
    return GT_END();
}
