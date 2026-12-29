/* t_wr_find.c -- Write: find, replace, go to. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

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

static void test_dialog(void)
{
    open_text("The cat and the Cat\ncatalogue of cats");
    /* Whole word, matching case. */
    keys_begin();
    keys_text("Cat");
    keys_add(SK_ALT | 'c');
    keys_add(SK_ENTER);
    DIALOG(CMD_EDIT_FIND);
    CHECK_STR(wt_sel(), "Cat");
    keys_begin();
    keys_text("cat");
    keys_add(SK_ALT | 'c');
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
    keys_add(SK_HOME);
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

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_plain);
    GT_RUN(test_dialog);
    GT_RUN(test_format);
    GT_RUN(test_replace);
    GT_RUN(test_cancel);
    GT_RUN(test_goto);
    tk_end();
    return GT_END();
}
