/* t_wr_find.c -- Write: find, replace, go to. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"
#include "t_hog.h"

static const Step enter[] = { { SK_ENTER, 0, 0 } };
static const Step yes[] = { { 'y', 0, 0 } };
static const Step no[] = { { 'n', 0, 0 } };

static void open_text(const char *text)
{
    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    wt_type(text);
    wt_cmd(CMD_EDIT_TOP, NULL);
}

/* Types into the field that has the focus, whose text is selected. */
static u16 keys_n;
static Step keys[60];

static void keys_begin(void)
{
    keys_n = 0;
    memset(keys, 0, sizeof keys);
}

static void keys_add(u16 key)
{
    keys[keys_n++].key = key;
}

static void keys_text(const char *s)
{
    for (; *s; s++)
        keys_add((u8)*s);
}

/* Opens the dialog, does what was collected and waits for the end. */
#define DIALOG(cmd) \
    do { tk_step = keys; tk_left = (int)keys_n; tui_cmd((cmd), NULL); \
        CHECK_EQ(tk_left, 0); wt_drain(); } while (0)

static void test_plain(void)
{
    open_text("The cat and the Cat\ncatalogue of cats");
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "cat"), GE_OK);
    CHECK_STR(wt_sel(), "cat");
    CHECK_EQ(ed_pos(wt_win()->v), 7);
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    CHECK_STR(wt_sel(), "Cat");
    wt_cmd(CMD_EDIT_FINDNEXT, NULL);
    wt_cmd(CMD_EDIT_FINDNEXT, NULL);
    CHECK_EQ(ed_pos(wt_win()->v), 36);
    /* At the end: no, then yes. */
    ASKING(no, CHECK_EQ(tui_cmd(CMD_EDIT_FINDNEXT, NULL), GE_CANCEL));
    CHECK_EQ(ed_pos(wt_win()->v), 36);
    ASKING(yes, CHECK_EQ(tui_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK));
    CHECK_EQ(ed_pos(wt_win()->v), 7);
    /* Backwards, over the beginning. */
    ASKING(yes, CHECK_EQ(tui_cmd(CMD_EDIT_FINDPREV, NULL), GE_OK));
    CHECK_EQ(ed_pos(wt_win()->v), 36);
    wt_cmd(CMD_EDIT_FINDPREV, NULL);
    CHECK_EQ(ed_pos(wt_win()->v), 23);
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(enter, CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "dog"), GE_NOTFOUND));
    CHECK_STR(wt_sel(), "");
    wt_close();
}

static void test_no_memory(void)
{
    open_text("The cat and the Cat");
    hog(180);
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "cat"), GE_NOMEM);   /* what is looked for */
    unhog();
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "cat"), GE_OK);
    hog(250);
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_NOMEM);    /* the pattern */
    CHECK_EQ(wt_cmd(CMD_INSERT_FOOTNOTE, NULL), GE_NOMEM);
    CHECK_STR(wt_sel(), "cat");
    CHECK_STR(wt_text(), "The cat and the Cat");
    unhog();
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    CHECK_STR(wt_sel(), "Cat");
    wt_close();
}

static int told;

static void see_only(void)
{
    told |= dt_find("No other place found") > 0;
}

/* Find Next says when it has come round. */
static void test_round(void)
{
    static const Step only[] = {
        { 'y', 0, 0 }, { 0, 0, see_only }, { SK_ENTER, 0, 0 }
    };

    open_text("one cat and a dog, a dog, a dog");
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "cat"), GE_OK);
    ASKING(only, CHECK_EQ(tui_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK));
    CHECK_EQ(told, 1);
    CHECK_STR(wt_sel(), "cat");
    /* From the second dog: the third, over the end the first, and round. */
    ed_goto(wt_win()->v, 18);
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "dog"), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 24);
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    ASKING(yes, CHECK_EQ(tui_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK));
    CHECK_EQ(ed_pos(wt_win()->v), 17);
    CHECK(!dt_sees("Back where"));
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    CHECK(dt_sees("Back where the search began"));
    CHECK_EQ(ed_pos(wt_win()->v), 24);
    /* And on, without a word. */
    CHECK_EQ(wt_cmd(CMD_EDIT_FINDNEXT, NULL), GE_OK);
    wt_close();
}

/* What belongs to suggestions can be chosen only if there are any. */
static void test_deleted(void)
{
    open_text("a cat");
    keys_begin();
    keys_text("cat");
    keys_add(SK_ALT | 'l');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "cat");
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    tk_type(SK_DEL);
    wt_drain();
    CHECK(tx_sug_count(wt_win()->d->tx) > 0);
    wt_cmd(CMD_EDIT_TOP, NULL);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "cat");         /* now the key works */
    wt_close();
}

static void test_dialog(void)
{
    open_text("The cat and the Cat\ncatalogue of cats");
    /* Whole word, matching case. */
    keys_begin();
    keys_text("Cat");
    keys_add(SK_ALT | 'm');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "Cat");
    keys_begin();
    keys_text("cat");
    keys_add(SK_ALT | 'm');
    keys_add(SK_ALT | 'w');
    keys_add(SK_ALT | 'u');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_EQ(ed_pos(wt_win()->v), 7);
    /* A regular expression that is wrong, and one that is right. */
    keys_begin();
    keys_text("[a");
    keys_add(SK_ALT | 'x');
    keys_add(SK_ALT | 'w');
    keys_add(SK_ALT | 'd');
    keys_add(SK_ENTER);
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    keys_begin();
    keys_text("c[a-z]+e");
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "catalogue");
    /* Nothing to look for keeps the dialog open. */
    keys_begin();
    keys_add(SK_DEL);
    keys_add(SK_ENTER);
    keys_add(SK_ESC);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "catalogue");
    wt_close();
}

/* Only text of a format, only paragraphs of a style. */
static void test_format(void)
{
    WrWin *w;

    open_text("plain bold plain\nbold head\nbold tail");
    w = wt_win();
    ed_select(w->v, 6, 10);
    wt_cmd(CMD_TEXT_BOLD, NULL);
    ed_goto(w->v, 20);
    wt_cmd(CMD_PARA_STYLE, "h1");
    ed_goto(w->v, 0);
    keys_begin();
    keys_add(SK_DEL);
    keys_add(SK_ALT | 'f');
    keys_add('b');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "bold");
    CHECK_EQ(ed_pos(w->v), 10);

    ed_goto(w->v, 0);
    keys_begin();
    keys_text("bold");
    keys_add(SK_ALT | 's');
    keys_add('h');
    keys_add(SK_ALT | 'f');
    keys_add(' ');                      /* the list: Home does nothing on a closed one */
    keys_add(SK_HOME);
    keys_add(SK_ENTER);
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_EQ(ed_pos(w->v), 21);
    wt_close();
}

static void replace_keys(const char *what, const char *with, u16 button)
{
    keys_begin();
    keys_text(what);
    keys_add(SK_TAB);
    keys_text(with);
    keys_add(button);
}

static void test_replace(void)
{
    open_text("a cat, a cat, a cat");
    /* This one, not that one, this one; then the count. */
    replace_keys("cat", "doggy", SK_ENTER);
    keys_add('y');
    keys_add('n');
    keys_add('y');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_REPLACE);
    CHECK_STR(wt_text(), "a doggy, a cat, a doggy");
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(wt_text(), "a doggy, a cat, a cat");
    wt_close();

    open_text("a cat, a cat, a cat");
    ed_select(wt_win()->v, 2, 5);
    wt_cmd(CMD_TEXT_BOLD, NULL);
    ed_goto(wt_win()->v, 12);
    replace_keys("cat", "cats and cat", SK_ALT | 'a');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_REPLACE);
    CHECK_STR(wt_text(), "a cats and cat, a cats and cat, a cats and cat");
    CHECK_EQ(tx_attr(wt_win()->d->tx->text, 10), TXA_BOLD);
    CHECK_EQ(tx_attr(wt_win()->d->tx->text, 20), 0);
    /* One step to undo it all, one to do it again. */
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(wt_text(), "a cat, a cat, a cat");
    wt_cmd(CMD_EDIT_REDO, NULL);
    CHECK_STR(wt_text(), "a cats and cat, a cats and cat, a cats and cat");
    /* Typing afterwards is a step of its own. */
    wt_cmd(CMD_EDIT_TOP, NULL);
    wt_type("x");
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(wt_text(), "a cats and cat, a cats and cat, a cats and cat");
    /* By nothing. */
    replace_keys("s and cat", "", SK_ALT | 'a');
    keys[9].key = SK_TAB;
    keys[10].key = SK_DEL;
    keys[11].key = SK_ALT | 'a';
    keys_n = 13;
    keys[12].key = SK_ENTER;
    DIALOG(CMD_EDIT_REPLACE);
    CHECK_STR(wt_text(), "a cat, a cat, a cat");
    CHECK(tk_consistent());
    wt_close();
}

/* Presses Replace All and Esc after it, which the progress box finds. The
 * box comes after 300 ms, so a task around it starts early. */
static void press_and_cancel(void)
{
    u32 t = os_ticks();

    tui_progress_begin("Test", "Test");
    while (os_ticks() - t < 400)
        ;
    tk_key(SK_ALT | 'a');
    tk_key(SK_ESC);
}

/* Esc in the middle: what is done stays, and is one step. */
static void test_cancel(void)
{
    static u8 op[300];
    WrDoc *d;
    int i;

    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    d = wt_win()->d;
    for (i = 0; i < 40; i++)
        CHECK_EQ(doc_apply(d->doc, op, tx_op_insert(op, sizeof op, 0,
                 (const u8 *)"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", 40,
                 0), 0), GE_OK);
    replace_keys("x", "yy", SK_ALT | 'a');
    keys_n--;
    tk_step = keys;
    tk_left = (int)keys_n;
    keys[keys_n].fn = press_and_cancel;
    keys_n++;
    tk_left++;
    /* The message with the number follows. */
    keys_add(SK_ENTER);
    tk_left++;
    tui_cmd(CMD_EDIT_REPLACE, NULL);
    tui_progress_end();
    wt_drain();
    CHECK(tx_len(d->tx->text) > 1601 && tx_len(d->tx->text) < 3201);
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_EQ(tx_len(d->tx->text), 1601);
    wt_close();
}

static void test_goto(void)
{
    u32 pos;

    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    wt_fill(wt_win()->d, 60);
    CHECK_EQ(wt_cmd(CMD_EDIT_GOTO, "par 3"), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v),
             tx_para_pos(wt_win()->d->tx->text, 2));
    CHECK_EQ(wt_cmd(CMD_EDIT_GOTO, "end"), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), tx_len(wt_win()->d->tx->text) - 1);
    CHECK_EQ(wt_cmd(CMD_EDIT_GOTO, "start"), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 0);
    CHECK_EQ(wt_cmd_num(CMD_EDIT_GOTO, 2), GE_OK);
    CHECK_EQ(wr_page_start(wt_win()->d, 2, &pos), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), pos);
    CHECK(pos > 0);
    CHECK_EQ(wt_cmd_num(CMD_EDIT_GOTO, 99), GE_RANGE);
    CHECK_EQ(wt_cmd(CMD_EDIT_GOTO, "par 99"), GE_RANGE);
    /* With the dialog: paragraph 5. */
    keys_begin();
    keys_add('r');
    keys_add(SK_ALT | 'n');
    keys_text("5");
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_GOTO);
    CHECK_EQ(ed_pos(wt_win()->v),
             tx_para_pos(wt_win()->d->tx->text, 4));
    wt_close();
}

/* ================= counting, and through a command ================= */

static char ease[81], grade[81], words[81], chars[81];

static void take_row(char *to, const char *name)
{
    int y = dt_find(name);

    CHECK(y >= 0);
    gus_strlcpy(to, y < 0 ? "" : tk_row(y), 81);
}

static void look_at(void)
{
    take_row(ease, "Reading ease");
    take_row(grade, "School grade");
    take_row(words, "Words  ");
    take_row(chars, "Characters  ");
}

static void test_count(void)
{
    static const Step look[] = { { 0, 0, look_at }, { SK_ESC, 0, 0 } };

    /* 10 words, 3 sentences, 11 syllables: "1.5", "-" and the quotation mark
     * behind the full stop are looked at, too. */
    open_text("The cat - it sat on \"1.5 mats.\" Why? It liked\n\n");
    ASKING(look, CHECK_EQ(tui_cmd(CMD_DOC_COUNT, NULL), GE_OK));
    CHECK(strstr(words, " 10 ") != NULL);
    CHECK(strstr(chars, " 45 ") != NULL);
    CHECK(strstr(ease, " 110.3 ") != NULL);
    CHECK(strchr(grade, '-') != NULL);
    /* Only what is selected. */
    ed_select(wt_win()->v, 4, 12);
    ASKING(look, CHECK_EQ(tui_cmd(CMD_DOC_COUNT, NULL), GE_OK));
    CHECK(strstr(words, " 2 ") != NULL);
    wt_close();
    /* Nothing at all. */
    open_text("");
    ASKING(look, CHECK_EQ(tui_cmd(CMD_DOC_COUNT, NULL), GE_OK));
    CHECK(strstr(words, " 0 ") != NULL);
    CHECK(strstr(ease, " - ") != NULL);
    wt_close();
}

#ifndef GUS_DOS
static void test_filter(void)
{
    static const Step one[] = { { SK_ENTER, 0, 0 } };
    const TxDoc *tx;

    open_text("top\npear\nfig\napple\nend");
    tx = wt_win()->d->tx;
    CHECK_EQ(wt_cmd(CMD_TEXT_FILTER, "sort"), GE_NOTFOUND);
    ed_select(wt_win()->v, 4, 19);          /* three whole lines */
    CHECK_EQ(wt_cmd(CMD_TEXT_FILTER, "sort"), GE_OK);
    CHECK_STR(wt_text(), "top/apple/fig/pear/end");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "top/pear/fig/apple/end");
    /* A part of a line, in a heading, that becomes two. */
    ed_goto(wt_win()->v, 5);
    CHECK_EQ(wt_cmd(CMD_PARA_STYLE, "h1"), GE_OK);
    ed_select(wt_win()->v, 5, 7);
    CHECK_EQ(wt_cmd(CMD_TEXT_FILTER, "sed 's/e/E-/;s/a/a+/;p'"), GE_OK);
    CHECK_STR(wt_text(), "top/pE-a+/E-a+r/fig/apple/end");
    CHECK_STR(tx_style_name(tx, tx_para_attr(tx->text, 6) & TXP_STYLE), "h1");
    CHECK_STR(tx_style_name(tx, tx_para_attr(tx->text, 11) & TXP_STYLE),
              "h1");
    /* A command that fails changes nothing. */
    ed_select(wt_win()->v, 0, 3);
    ASKING(one, CHECK_EQ(wt_cmd(CMD_TEXT_FILTER, "false"), GE_CANCEL));
    CHECK_EQ(tx_char(tx->text, 0), 't');
    wt_close();
}
#endif

static void test_insert(void)
{
    static const Step ask[] = { { 'A', 0, 0 }, { 'b', 0, 0 },
                                { SK_ENTER, 0, 0 } };
    const TxDoc *tx;

    open_text("One two\n\nend");
    tx = wt_win()->d->tx;
    ed_select(wt_win()->v, 0, 3);
    CHECK_EQ(wt_cmd(CMD_INSERT_FOOTNOTE, "Note."), GE_OK);
    CHECK_STR(wt_text(), "OneNote. two//end");
    CHECK_EQ(tx_attr(tx->text, 2), 0);
    CHECK_EQ(tx_attr(tx->text, 3), TXA_NOTE | TXA_NOTE_1);
    CHECK_EQ(tx_attr(tx->text, 7), TXA_NOTE);
    CHECK_EQ(tx_attr(tx->text, 8), 0);
    /* Beside it another one stays one of its own; in it, it goes behind. */
    ed_goto(wt_win()->v, 3);
    CHECK_EQ(wt_cmd(CMD_INSERT_FOOTNOTE, "x"), GE_OK);
    CHECK_STR(wt_text(), "OnexNote. two//end");
    CHECK_EQ(tx_part_end(tx->text, 3, TXA_NOTE), 4);
    CHECK_EQ(tx_part_end(tx->text, 4, TXA_NOTE), 9);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    ed_goto(wt_win()->v, 6);
    CHECK_EQ(wt_cmd(CMD_INSERT_FOOTNOTE, "x"), GE_OK);
    CHECK_STR(wt_text(), "OneNote.x two//end");
    CHECK_EQ(tx_part_end(tx->text, 3, TXA_NOTE), 8);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "OneNote. two//end");
    ed_goto(wt_win()->v, 8);
    CHECK_EQ(wt_cmd(CMD_INSERT_FIELD, "page"), GE_OK);
    CHECK_EQ(tx_attr(tx->text, 8), TXA_FIELD | TXA_FIELD_1);
    CHECK_EQ(wt_cmd(CMD_INSERT_FIELD, "toc"), GE_NOTFOUND);
    /* In an empty paragraph, asked for. */
    ed_goto(wt_win()->v, 17);
    ASKING(ask, CHECK_EQ(wt_cmd(CMD_INSERT_FOOTNOTE, NULL), GE_OK));
    CHECK_STR(wt_text(), "OneNote.page two/Ab/end");
    CHECK_EQ(tx_attr(tx->text, 17), TXA_NOTE | TXA_NOTE_1);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), "OneNote.page two//end");
    wt_close();
}

static void test_template(void)
{
    static const Step one[] = { { SK_ENTER, 0, 0 } };

    open_text("Dear \n\nYours");
    CHECK_EQ(tx_prop_set(wt_win()->d->tx, "page", "letter"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "tmpl.gw"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_FILE_TEMPLATE, "tmpl.gw"), GE_OK);
    CHECK_STR(wt_text(), "Dear //Yours");
    CHECK_STR(tx_prop_get(wt_win()->d->tx, "page"), "letter");
    CHECK(doc_path(wt_win()->d->doc) == NULL ||
          doc_path(wt_win()->d->doc)[0] == 0);
    ed_goto(wt_win()->v, 5);
    CHECK_EQ(ed_type(wt_win()->v, 'A'), GE_OK);
    CHECK_STR(wt_text(), "Dear A//Yours");
    /* The template is as it was. */
    CHECK_EQ(wt_cmd(CMD_WINDOW_NEXT, NULL), GE_OK);
    CHECK_STR(wt_text(), "Dear //Yours");
    ASKING(one, CHECK(wr_template("none.gw") != GE_OK));
    wt_close();
    (void)os_remove("tmpl.gw");
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_plain);
    GT_RUN(test_no_memory);
    GT_RUN(test_round);
    GT_RUN(test_deleted);
    GT_RUN(test_dialog);
    GT_RUN(test_format);
    GT_RUN(test_replace);
    GT_RUN(test_cancel);
    GT_RUN(test_goto);
    GT_RUN(test_count);
    GT_RUN(test_insert);
    GT_RUN(test_template);
#ifndef GUS_DOS
    GT_RUN(test_filter);
#endif
    tk_end();
    return GT_END();
}
