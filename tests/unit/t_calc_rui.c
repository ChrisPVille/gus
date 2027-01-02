/* t_calc_rui.c -- what ca_rule.h has, in Calc's windows: rows that are hidden,
 * split windows, notes, checks of entries, protection, filters, subtotals,
 * conditional formats, sparklines, and the past of a workbook. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"
#include "ca_rule.h"
#include <stdlib.h>

static void new_book(void)
{
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
}

/* Closes the window without saving. */
static void drop_book(void)
{
    static const Step no[] = { { 'n', 0, 0 } }, n[] = { { 0, "n", 0 } };
    const Doc *doc = cw_win()->d->doc;

    if (doc_modified(doc) && !doc_read_only(doc) && tt_vt.cells != NULL)
        ASKING(n, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else if (doc_modified(doc) && !doc_read_only(doc))
        ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
}

static void send(const char *bytes)
{
    Step s;

    s.key = 0;
    s.bytes = bytes;
    s.fn = NULL;
    tk_run(&s, 1);
    cw_drain();
}

/* Every line kept is what making it again gives. */
static void lines_right(void)
{
    static u8 was[CA_VCOLS * 4];
    CaWin *w = cw_win();
    u16 i;

    cw_drain();
    for (i = 0; i < w->rows; i++) {
        if (w->rowno[i] == CA_DIVIDER)
            continue;
        CHECK(!w->line[i]->bad && w->line[i]->d0 > w->line[i]->d1);
        memcpy(was, w->line[i]->text, 2U * w->width);
        w->line[i]->bad = 1;
        tui_win_invalidate(w->win, 0, CA_HEAD + i, 80, 1);
        tui_update();
        CHECK(memcmp(was, w->line[i]->text, 2U * w->width) == 0);
    }
    CHECK(tk_consistent());
}

/* Keys that open a dialog, which the steps then answer. */
static void keys(const char *first, const Step *rest, int n)
{
    static Step all[8];
    int i;

    all[0].key = 0;
    all[0].bytes = first;
    all[0].fn = NULL;
    for (i = 0; i < n; i++)
        all[i + 1] = rest[i];
    tk_run(all, n + 1);
    cw_drain();
}
#define KEYS(first, rest) keys(first, rest, (int)GUS_COUNT(rest))

/* Typed text on either screen; '\n' is Enter. */
static void say(const char *s)
{
    char buf[80];
    u16 i;

    if (tt_vt.cells == NULL) {
        cw_type(s);
        return;
    }
    for (i = 0; s[i]; i++)
        buf[i] = (char)(s[i] == '\n' ? '\r' : s[i]);
    buf[i] = 0;
    send(buf);
}

static void prop(const char *key, const char *value)
{
    CaEdit e;

    ca_begin(&e, cw_win()->d->doc);
    ca_set_prop(&e, cw_win()->sheet, key, value);
    CHECK_EQ(ca_end(&e), GE_OK);
    cw_drain();
}

static const char *get(const char *key)
{
    const char *s = ca_prop(cw_win()->d->b, cw_win()->sheet, key);

    return s != NULL ? s : "(none)";
}

/* The flags of the character at x on the line of a row. */
static u8 flag_at(u16 row, u16 x)
{
    CaWin *w = cw_win();
    u16 i;

    tui_update();
    for (i = 0; i < w->rows; i++)
        if (w->rowno[i] == row)
            return w->line[i]->text[w->width + x];
    CHECK(0);
    return 0;
}

static void list(void)
{
    say("City\tSum\tDay\n");
    cw_go("A2");
    say("Bonn\t10\t1\n");
    cw_go("A3");
    say("Bonn\t20\t2\n");
    cw_go("A4");
    say("Rome\t30\t3\n");
    cw_go("A5");
    say("Rome\t5\t4\n");
    cw_go("A6");
    say("Oslo\t7\t5\n");
}

/* ================= split windows ================= */

static void test_split(void)
{
    static const u16 moves[] = {
        CMD_EDIT_UP, CMD_EDIT_DOWN, CMD_EDIT_LEFT, CMD_EDIT_RIGHT,
        CMD_EDIT_PAGEUP, CMD_EDIT_PAGEDOWN, CMD_EDIT_TOP, CMD_EDIT_BOTTOM,
        CMD_CALC_PANE, CMD_EDIT_SELECT_DOWN, CMD_EDIT_SELECT_RIGHT,
        CMD_CALC_SPLIT, CMD_CALC_FREEZE, CMD_EDIT_UNDO
    };
    CaWin *w;
    char buf[12];
    u16 i, k;

    cw_open_mem();
    new_book();
    w = cw_win();
    for (i = 0; i < 40; i++) {
        gus_fmt(buf, sizeof buf, "A%u", i + 1U);
        cw_go(buf);
        gus_fmt(buf, sizeof buf, "%u\tx%u\n", (unsigned)i, (unsigned)i);
        say(buf);
    }
    cw_cmd(CMD_EDIT_TOP, NULL);
    cw_go("C8");
    CHECK_EQ(cw_cmd(CMD_CALC_SPLIT, NULL), GE_OK);
    CHECK_EQ(w->split, CP_UP | CP_LEFT);
    CHECK_EQ(w->up, 8);
    CHECK_EQ(w->fn, 2);
    CHECK_EQ(w->rowno[7], CA_DIVIDER);
    CHECK_EQ(w->rowno[8], 7);
    lines_right();
    /* The part with the cursor goes, the other stays. */
    cw_go("C35");
    CHECK_EQ(w->rowno[0], 0);
    CHECK(w->top > 7);
    lines_right();
    /* A cell that shows twice is changed in both. */
    CHECK_EQ(cw_cmd(CMD_CALC_PANE, NULL), GE_OK);
    CHECK_EQ(w->pane, CP_UP | CP_LEFT);
    cw_go("A20");
    CHECK_EQ(w->ftop > 0, 1);
    CHECK_EQ(cw_cmd(CMD_CALC_PANE, NULL), GE_OK);
    CHECK_EQ(w->pane, CP_UP);
    CHECK_EQ(cw_cmd(CMD_CALC_PANE, NULL), GE_OK);
    CHECK_EQ(w->pane, CP_LEFT);
    CHECK_EQ(w->col, 0);
    cw_go("A20");
    say("twice\n");
    for (i = k = 0; i < w->rows; i++)
        if (w->rowno[i] == 19)
            k = (u16)(k + (memcmp(w->line[i]->text + CA_LABEL, "twice", 5)
                           == 0));
    CHECK_EQ(k, 2);
    lines_right();
    /* The mouse goes to the part that is clicked. */
    tk_mouse(SM_PRESS, 1, 8, 5);
    tk_mouse(SM_RELEASE, 1, 8, 5);
    cw_drain();
    CHECK_EQ(w->pane, CP_UP | CP_LEFT);
    CHECK_EQ(cw_cmd(CMD_CALC_SPLIT, NULL), GE_OK);
    CHECK_EQ(w->split, 0);
    CHECK(cw_cmd(CMD_CALC_PANE, NULL) != GE_OK);
    lines_right();
    /* Only rows, only columns, and from the corner in half. */
    cw_cmd(CMD_EDIT_TOP, NULL);
    CHECK_EQ(cw_cmd(CMD_CALC_SPLIT, NULL), GE_OK);
    CHECK_EQ(w->split, CP_UP);
    lines_right();
    cw_cmd(CMD_CALC_SPLIT, NULL);
    cw_go("C1");
    w->top = 0;
    CHECK_EQ(cw_cmd(CMD_CALC_SPLIT, NULL), GE_OK);
    CHECK_EQ(w->split, CP_LEFT);
    lines_right();
    /* Anything, in any order. */
    srand(7);
    for (i = 0; i < 1200; i++) {
        k = (u16)(rand() % 100);
        if (k < 80) {
            (void)tui_cmd(moves[k % GUS_COUNT(moves)], NULL);
        } else if (k < 88) {
            gus_fmt(buf, sizeof buf, "%c%u", 'A' + rand() % 20,
                    rand() % 90 + 1U);
            cw_go(buf);
        } else if (k < 94) {
            gus_fmt(buf, sizeof buf, "%u\n", (unsigned)rand());
            say(buf);
        } else {
            /* rows 11 to 18 go, or come back */
            prop("hide0", k < 97 ? NULL : "11-18");
            ca_goto(w, w->row, w->col, 0);
        }
        if (w->mode != CM_READY)
            tk_type(SK_ESC);
        if (i % 10 == 0)
            lines_right();
        CHECK(ca_hidden(ca_sheet(w->d->b, w->sheet), w->row) == 0);
    }
    drop_book();
    cw_close();
}

static void test_split_vt(void)
{
    cw_open_tty();
    new_book();
    send("Item\tPrice\r");
    send("Milk\t1\r");
    cw_go("A3");
    send("Bread\t2\r");
    cw_go("C4");
    CHECK_EQ(cw_cmd(CMD_CALC_SPLIT, NULL), GE_OK);
    dt_gold("calc_split_vt100");
    send("\0336");                      /* Esc 6 */
    CHECK_EQ(cw_win()->pane, CP_UP | CP_LEFT);
    drop_book();
    cw_close();
}

/* ================= filters and subtotals ================= */

static void gold_filter(void) { dt_gold("calc_filter_vt100"); }
static void gold_subtotals(void) { dt_gold("calc_subtotals_vt100"); }

static void test_filter(void)
{
    static const Step ask[] = {
        { 0, 0, gold_filter }, { 0, "\r", 0 }
    };
    static const Step all[] = { { 0, "\033a", 0 } };
    static const Step sort[] = {
        { 0, "\t\010b", 0 }, { 0, "\r", 0 }
    };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    list();
    cw_go("E1");
    send("=SUBTOTAL(9,B2:B6)\r");
    CHECK_STR(cw_show("E1"), "72");
    cw_go("A5");
    ASKING(ask, CHECK_EQ(tui_cmd(CMD_CALC_FILTER_COLUMN, NULL), GE_OK));
    CHECK_STR(get("filter"), "A1:C6");
    CHECK_EQ(w->rowno[0], 0);
    CHECK_EQ(w->rowno[1], 3);           /* Rome */
    CHECK_EQ(w->rowno[2], 4);
    CHECK_EQ(w->rowno[3], 6);
    CHECK_STR(cw_show("E1"), "35");
    dt_gold("calc_filtered_vt100");
    lines_right();
    /* The cursor goes from row to row that shows. */
    cw_go("A1");
    send("\033[B");
    CHECK_STR(cw_sel(), "A4");
    send("\033[B\033[B");
    CHECK_STR(cw_sel(), "A7");
    send("\033[A");
    CHECK_STR(cw_sel(), "A5");
    /* Copies are of what shows. */
    cw_go("A1:B6");
    cw_cmd(CMD_EDIT_COPY, NULL);
    cw_go("F1");
    cw_cmd(CMD_EDIT_PASTE, NULL);
    CHECK_STR(cw_sel(), "F1:G3");
    CHECK_STR(cw_show("G2"), "30");
    CHECK_STR(cw_show("G3"), "5");
    /* So are exports, but for those with all. */
    CHECK_EQ(ca_write_sheet(w->d->b, w->sheet, NULL, "out.csv", CF_CSV, 0),
             GE_OK);
    CHECK_STR(cw_read("out.csv"), "City,Sum,Day,,35,City,Sum\n"
              "Rome,30,3,,,,\nRome,5,4,,,,\n");
    CHECK_EQ(ca_write_sheet(w->d->b, w->sheet, NULL, "out.csv", CF_CSV, 1),
             GE_OK);
    CHECK(strstr(cw_read("out.csv"), "Oslo,7,5") != NULL);
    os_remove("out.csv");
    /* Filtered again after a change, and after sorting. */
    cw_go("A5");
    say("Bonn\n");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER_AGAIN, NULL), GE_OK);
    CHECK_STR(cw_show("E1"), "30");
    cw_go("A1:C6");
    ASKING(sort, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_OK));
    CHECK_STR(cw_show("B2"), "5");
    CHECK_STR(cw_show("E1"), "30");
    CHECK_EQ(w->rowno[1], 5);
    lines_right();
    cw_go("A6");
    ASKING(all, CHECK_EQ(tui_cmd(CMD_CALC_FILTER_COLUMN, NULL), GE_OK));
    CHECK_STR(cw_show("E1"), "72");
    CHECK_EQ(w->rowno[1], 1);
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER, NULL), GE_OK);
    CHECK_STR(get("filter"), "(none)");
    lines_right();
    drop_book();
    cw_close();
}

/* A list that the user has selected is that and no more: the total below it stays
 * out, now and later (UX2-073). */
static void test_filter_sel(void)
{
    static const Step ask[] = { { 0, "\r", 0 } };
    static const Step rome[] = { { 0, "\tRome", 0 }, { 0, "\r", 0 } };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    list();
    cw_go("A1:C5");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER, NULL), GE_OK);
    CHECK_STR(get("filter"), "A1:C5");
    CHECK_STR(get("filterend"), "1");
    cw_go("A4");
    ASKING(ask, CHECK_EQ(tui_cmd(CMD_CALC_FILTER_COLUMN, NULL), GE_OK));
    CHECK_STR(get("filter"), "A1:C5");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER_AGAIN, NULL), GE_OK);
    CHECK_STR(get("filter"), "A1:C5");
    CHECK(!ca_hidden(ca_sheet(w->d->b, w->sheet), 5));
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER, NULL), GE_OK);
    CHECK_STR(get("filterend"), "(none)");
    /* The same when the first thing is the condition of a column. */
    cw_go("A1:C5");
    ASKING(rome, CHECK_EQ(tui_cmd(CMD_CALC_FILTER_COLUMN, NULL), GE_OK));
    CHECK_STR(get("filter"), "A1:C5");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER, NULL), GE_OK);
    /* Nothing was below it: what is typed there later belongs to it. */
    cw_go("A1:C6");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER, NULL), GE_OK);
    CHECK_STR(get("filterend"), "(none)");
    cw_go("A7");
    say("Bern\n");
    CHECK_EQ(cw_cmd(CMD_CALC_FILTER_AGAIN, NULL), GE_OK);
    CHECK_STR(get("filter"), "A1:C7");
    drop_book();
    cw_close();
}

static void test_subtotals(void)
{
    static const Step ask[] = {
        { 0, 0, gold_subtotals }, { 0, "\r", 0 }
    };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    list();
    cw_go("A3");
    ASKING(ask, CHECK_EQ(tui_cmd(CMD_CALC_SUBTOTALS, NULL), GE_OK));
    CHECK_STR(cw_show("A4"), "Bonn Total");
    CHECK_STR(cw_show("B4"), "30");
    CHECK_STR(cw_show("B10"), "72");
    CHECK_STR(cw_text("B4"), "=SUBTOTAL(9,B2:B3)");
    cw_go("A2");
    CHECK_EQ(cw_cmd(CMD_CALC_FOLD, NULL), GE_OK);
    CHECK_EQ(w->rowno[1], 3);
    CHECK_STR(cw_sel(), "A4");
    CHECK_STR(cw_show("B4"), "30");
    dt_gold("calc_folded_vt100");
    lines_right();
    /* Such rows are not sorted. */
    {
        static const Step no[] = { { 0, "\r", 0 }, { 0, "\r", 0 } };

        cw_go("A1:C10");
        ASKING(no, CHECK_EQ(tui_cmd(CMD_CALC_SORT, NULL), GE_EXISTS));
    }
    cw_go("A4");
    CHECK_EQ(cw_cmd(CMD_CALC_FOLD_ALL, NULL), GE_OK);
    CHECK_EQ(w->rowno[2], 6);
    CHECK_EQ(w->rowno[4], 9);
    CHECK_EQ(cw_cmd(CMD_CALC_FOLD_NONE, NULL), GE_OK);
    CHECK_EQ(w->rowno[9], 9);
    CHECK_EQ(cw_cmd(CMD_CALC_SUBTOTALS_REMOVE, NULL), GE_OK);
    CHECK_STR(cw_show("A4"), "Rome");
    CHECK_STR(cw_show("A7"), "");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_show("A4"), "Bonn Total");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);       /* unfolded */
    cw_go("A4");
    CHECK_EQ(cw_cmd(CMD_CALC_FOLD, NULL), GE_OK);
    lines_right();
    drop_book();
    cw_close();
}

/* ================= notes ================= */

static void gold_note(void) { dt_gold("calc_note_vt100"); }

static void test_notes(void)
{
    static const Step write[] = {
        { 0, "Ask Eva whether this has the tax in it", 0 }, { 0, "\r", 0 }
    };
    static const Step read[] = { { 0, 0, gold_note }, { 0, "\033", 0 } };
    static const Step list_[] = { { 0, "\r", 0 } };
    static const Step drop[] = { { 0, "\033d", 0 } };
#ifdef GUS_UNIX
    static char user[] = "USER=eva", who[] = "LOGNAME=eva";
#endif
    const CaRule *q;
    FmCell at;
    CaWin *w;
    char by[20];

#ifdef GUS_UNIX
    putenv(user);
    putenv(who);
#endif
    cw_open_tty();
    CHECK_EQ(app_setting_set("user.name", "Ada Lovelace"), GE_OK);
    new_book();
    w = cw_win();
    cw_go("B3");
    send("120\r");
    cw_go("B3");
    KEYS("\033m", write);
    CHECK(flag_at(2, CA_LABEL) == 0);
    cw_go("A1");
    cw_go("B3");
    CHECK(dt_sees("Ask Eva whether"));  /* the status line */
    ca_cell_at(w, &at);
    q = ca_rule_at(w->d->b, CR_NOTE, &at);
    CHECK(q != NULL);
    if (q != NULL) {
        CHECK(ca_word(q->text, "by", by, sizeof by));
        CHECK_STR(by, "Ada Lovelace");  /* the name of the settings */
    }
    /* with a fixed author and date for the picture */
    prop("note1", "range=B3 by=eva on=\"2026-05-01 14:30\" "
         "text=\"Ask Eva whether this has the tax in it\"");
    ASKING(read, tui_cmd(CMD_CALC_NOTE, NULL));
    lines_right();
    /* It goes along with its cell. */
    CHECK_EQ(cw_cmd(CMD_CALC_INSERT_ROWS, NULL), GE_OK);
    cw_go("A1");
    ASKING(list_, CHECK_EQ(tui_cmd(CMD_CALC_NOTE_LIST, NULL), GE_OK));
    CHECK_STR(cw_sel(), "B4");
    ASKING(drop, CHECK_EQ(tui_cmd(CMD_CALC_NOTE, NULL), GE_OK));
    CHECK(cw_cmd(CMD_CALC_NOTE_LIST, NULL) == GE_NOTFOUND);
    cw_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(get("note1") + 0, "range=B4 by=eva on=\"2026-05-01 14:30\" "
              "text=\"Ask Eva whether this has the tax in it\"");
    drop_book();
    cw_close();
}

/* ================= checks and protection ================= */

static void gold_valid(void) { dt_gold("calc_valid_vt100"); }

static void test_validation(void)
{
    /* a list; then a whole number from 1 to 9, with own texts */
    static const Step names[] = {
        { 0, " \033[B\t", 0 }, { 0, "\033v", 0 }, { 0, "red;green;blue", 0 },
        { 0, "\r", 0 }
    };
    static const Step numbers[] = {
        { 0, " \033[B\033[B", 0 }, { 0, "\t", 0 },
        { 0, " \033[B\033[B\033[B\033[B\033[B\033[B\033[B", 0 },
        { 0, "\t", 0 }, { 0, "1\t9\t", 0 }, { 0, "From 1 to 9", 0 },
        { 0, "\t", 0 }, { 0, "Not that", 0 }, { 0, 0, gold_valid },
        { 0, "\r", 0 }
    };
    static const Step ok[] = { { 0, "\r", 0 } };
    static const Step pick[] = { { 0, "\033[B", 0 }, { 0, "\r", 0 } };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    cw_go("A1:A3");
    ASKING(names, CHECK_EQ(tui_cmd(CMD_CALC_VALIDATION, NULL), GE_OK));
    CHECK_STR(get("valid1"), "range=A1:A3 kind=list list=red;green;blue");
    cw_go("B1:B3");
    ASKING(numbers, CHECK_EQ(tui_cmd(CMD_CALC_VALIDATION, NULL), GE_OK));
    CHECK_STR(get("valid2"), "range=B1:B3 kind=whole op=between a=1 b=9 "
              "prompt=\"From 1 to 9\" error=\"Not that\"");
    cw_go("A1");
    KEYS("pink\r", ok);
    CHECK_EQ(w->mode, CM_EDIT);         /* and he goes on typing */
    send("\033\033");
    CHECK_STR(cw_show("A1"), "");
    send("Red\r");
    CHECK_STR(cw_show("A1"), "Red");
    KEYS("\033j", pick);
    CHECK_STR(cw_show("A2"), "green");
    cw_go("B1");
    CHECK(dt_sees("From 1 to 9"));
    send("9\r");
    KEYS("10\r", ok);
    CHECK(w->mode == CM_EDIT);
    send("\033\033");
    KEYS("=B1*2\r", ok);        /* its result is too large */
    send("\033\033");
    send("=B1-2\r");
    CHECK_STR(cw_show("B2"), "7");
    /* A value that becomes wrong is marked. */
    CHECK_EQ(cw_cmd(CMD_CALC_MARKS, NULL), GE_OK);
    CHECK_EQ(flag_at(1, 22), 0);
    cw_go("B1");
    send("1\r");
    CHECK_STR(cw_show("B2"), "-1");
    CHECK(flag_at(1, 22) & CF_REVERSE);
    lines_right();
    drop_book();
    cw_close();
}

static void gold_protect(void) { dt_gold("calc_protect_vt100"); }

static void test_protection(void)
{
    static const Step on[] = {
        { 0, 0, gold_protect }, { 0, "pw", 0 }, { 0, "\r", 0 }
    };
    static const Step wrong[] = {
        { 0, "x", 0 }, { 0, "\r", 0 }, { 0, "\r", 0 }
    };
    static const Step right[] = { { 0, "pw", 0 }, { 0, "\r", 0 } };
    static const Step ok[] = { { 0, "\r", 0 } };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    send("5\r");
    send("=A1*2\r");
    cw_go("A1");
    CHECK_EQ(cw_cmd(CMD_CALC_LOCKED, NULL), GE_OK);     /* may be changed */
    cw_go("A2");
    CHECK_EQ(cw_cmd(CMD_CALC_HIDEFORMULA, NULL), GE_OK);
    CHECK_STR(w->text, "=A1*2");
    ASKING(on, CHECK_EQ(tui_cmd(CMD_CALC_PROTECT, NULL), GE_OK));
    CHECK_STR(w->text, "");             /* the formula is hidden */
    KEYS("7", ok);
    CHECK_EQ(w->mode, CM_READY);
    ASKING(ok, tui_cmd(CMD_EDIT_DELETE, NULL));
    ASKING(ok, tui_cmd(CMD_CALC_INSERT_ROWS, NULL));
    CHECK_STR(cw_show("A2"), "10");
    cw_go("A1");
    send("6\r");
    CHECK_STR(cw_show("A2"), "12");
    ASKING(wrong, CHECK_EQ(tui_cmd(CMD_CALC_PROTECT, NULL), GE_PERM));
    ASKING(right, CHECK_EQ(tui_cmd(CMD_CALC_PROTECT, NULL), GE_OK));
    cw_go("A2");
    CHECK_STR(w->text, "=A1*2");
    send("7\r");
    CHECK_STR(cw_show("A2"), "7");
    drop_book();
    cw_close();
}

/* ================= how cells look ================= */

static void gold_cond(void) { dt_gold("calc_cond_vt100"); }

static void test_conditional(void)
{
    static const Step ask[] = {
        { 0, "\033t", 0 }, { 0, "\t", 0 }, { 0, "15", 0 }, { 0, "\033b", 0 },
        { 0, "\033a", 0 }, { 0, 0, gold_cond }, { 0, "\033", 0 }
    };
    CaWin *w;

    cw_open_tty();
    new_book();
    w = cw_win();
    list();
    cw_go("B2:B6");
    ASKING(ask, CHECK_EQ(tui_cmd(CMD_CALC_CONDITIONAL, NULL), GE_OK));
    CHECK_STR(get("cond1"), "range=B2:B6 op=gt a=15 style=bold");
    CHECK_EQ(flag_at(1, 25), 0);
    CHECK_EQ(flag_at(2, 25), CF_BOLD);
    cw_go("B2");
    send("16\r");
    CHECK_EQ(flag_at(1, 25), CF_BOLD);
    /* One that looks at another cell. */
    prop("cond2", "range=C2:C6 op=gt a==$E$1 color=red");
    CHECK_EQ(flag_at(5, 35) >> CF_COLOR_AT, 1);
    cw_go("E1");
    send("4\r");
    CHECK_EQ(flag_at(5, 35) >> CF_COLOR_AT, 1);
    CHECK_EQ(flag_at(4, 35), 0);
    lines_right();
    CHECK(w->sheet == 0);
    drop_book();
    cw_close();
}

#ifdef GUS_FULL
static void test_spark(void)
{
    CaWin *w;

    cw_open_mem();
    new_book();
    w = cw_win();
    say("1\t2\t3\t4\t9\n");
    cw_go("A2");
    say("=SPARK(A1:E1)\n");
    CHECK_EQ(w->line[1]->text[CA_LABEL], '_');
    CHECK_EQ(w->line[1]->text[CA_LABEL + 4], SG_BLOCK);
    lines_right();
    drop_book();
    cw_close();
    cw_open_tty();
    new_book();
    send("1\t2\t3\t4\t9\r");
    cw_go("A2");
    send("=SPARK(A1:E1)\r");
    CHECK_EQ(cw_win()->line[1]->text[CA_LABEL], '_');
    CHECK_EQ(cw_win()->line[1]->text[CA_LABEL + 4], '#');
    drop_book();
    cw_close();
}
#endif

/* ================= the past ================= */

#ifdef GUS_FULL
static int seen_past, seen_diff;
static void see_past(void)
{
    seen_past = dt_sees("0") && dt_sees("=A1*2") && dt_sees("Before");
}
static void see_diff(void) { seen_diff = dt_sees("A1") && dt_sees("50"); }

static void test_past(void)
{
    static const Step who[] = { { 0, 0, see_past }, { 0, "\r", 0 } };
    static const Step cmp[] = {
        { 0, "\033[B", 0 }, { 0, "\033m", 0 }, { 0, 0, see_diff },
        { 0, "\r", 0 }
    };
    static const Step restore[] = { { 0, "\033[B", 0 }, { 0, "\033r", 0 } };
    static const Step view[] = { { 0, "\r", 0 } };
    static const Step none[] = { { 0, "\r", 0 } };
    CaWin *w;

    os_remove("past.gc");
    os_remove("past.gj");
    cw_open_tty();
    new_book();
    w = cw_win();
    ASKING(none, CHECK_EQ(tui_cmd(CMD_CALC_HISTORY, NULL), GE_NOTFOUND));
    CHECK_EQ(app_setting_set("history.kb", "37"), GE_OK);
    CHECK_EQ(ca_doc_history(w->d), 37);         /* that of History Settings */
    CHECK_EQ(app_setting_set("history.kb", ""), GE_OK);
    CHECK_EQ(ca_doc_history(w->d), 64);
    send("5\r");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "past.gc"), GE_OK);
    send("=A1*2\r");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEVERSION, "first"), GE_OK);
    cw_go("A1");
    send("50\r");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEVERSION, "second"), GE_OK);
    cw_go("A2");
    ASKING(who, CHECK_EQ(tui_cmd(CMD_CALC_HISTORY, NULL), GE_OK));
    CHECK(seen_past);
    ASKING(cmp, CHECK_EQ(tui_cmd(CMD_FILE_VERSIONS, NULL), GE_OK));
    CHECK(seen_diff);
    CHECK_STR(cw_sel(), "A1");
    ASKING(restore, CHECK_EQ(tui_cmd(CMD_FILE_VERSIONS, NULL), GE_OK));
    CHECK_STR(cw_show("A1"), "5");
    CHECK_STR(cw_show("A2"), "10");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_show("A1"), "50");
    /* A version in a window of its own can only be read. */
    ASKING(view, CHECK_EQ(tui_cmd(CMD_FILE_VERSIONS, NULL), GE_OK));
    CHECK(cw_win() != w);
    CHECK(doc_read_only(cw_win()->d->doc));
    CHECK_STR(cw_show("A1"), "50");
    drop_book();
    CHECK(cw_win() == w);
    drop_book();
    cw_close();
    os_remove("past.gc");
    os_remove("past.gj");
}
#endif

static const char *should_show;

static void range_seen(void)
{
    CHECK(dt_find(should_show) > 1);    /* in the dialog, not the entry line */
}

/* Dialogs that take a range begin with the one selected, which stands at the
 * place of the cell's name as well. */
static void test_selected(void)
{
    static const Step look[] = { { 0, 0, range_seen }, { SK_ESC, 0, 0 } };
    static const u16 cmds[] = { CMD_CALC_CHART_NEW, CMD_CALC_SORT, CMD_CALC_NAMES };
    u16 i;

    cw_open_mem();
    cw_write("sel.csv", ",Jan,Feb\nRent,800,800\nFood,300,280\nFuel,1,2\n");
    CHECK_EQ(app_open("sel.csv"), GE_OK);
    cw_drain();
    cw_go("A1");
    for (i = 0; i < 2; i++) {
        tk_type(SK_DOWN | SK_SHIFT);
        tk_type(SK_RIGHT | SK_SHIFT);
    }
    CHECK_STR(cw_sel(), "A1:C3");
    CHECK(tk_shows(2, "|A1:C3    280"));
    should_show = "A1:C3";
    for (i = 0; i < GUS_COUNT(cmds); i++) {
        ASKING(look, tui_cmd(cmds[i], NULL));
        CHECK_STR(cw_sel(), "A1:C3");
    }
    tk_type(SK_ESC);
    CHECK(tk_shows(2, "|C3       280"));
    cw_cmd(CMD_WINDOW_CLOSE, NULL);
    cw_close();
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    GT_RUN(test_split);
    GT_RUN(test_split_vt);
    GT_RUN(test_filter);
    GT_RUN(test_filter_sel);
    GT_RUN(test_subtotals);
    GT_RUN(test_notes);
    GT_RUN(test_validation);
    GT_RUN(test_protection);
    GT_RUN(test_conditional);
#ifdef GUS_FULL
    GT_RUN(test_spark);
    GT_RUN(test_past);
#endif
    GT_RUN(test_selected);
    tk_end();
    return GT_END();
}
