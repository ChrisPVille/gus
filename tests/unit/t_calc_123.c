/* t_calc_123.c -- the menu of 1-2-3 (CA-20) and the dialogs of crosstab, goal
 * seek and what-if table, on a VT100 at 19,200 baud. */
#include "gtest.h"
#include "t_cw.h"
#include "ca_more.h"

static void new_book(void)
{
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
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

static void drop_book(void)
{
    static const Step n[] = { { 0, "n", 0 } };

    if (doc_modified(cw_win()->d->doc))
        ASKING(n, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(ca_wins == NULL);
}

static void gold_top(void) { dt_gold("calc_slash"); }
static void gold_ws(void) { dt_gold("calc_slash_ws"); }
static void gold_ask(void) { dt_gold("calc_slash_ask"); }
#ifdef GUS_FULL
static void gold_cross(void) { dt_gold("calc_crosstab"); }
static void gold_goal(void) { dt_gold("calc_goal"); }
static void gold_what(void) { dt_gold("calc_whatif"); }
#endif

/* Every action of the tree names a command, every submenu is there, and the
 * first letters of a menu differ. */
static u16 items;

static void walk(char letter, int deep)
{
    const u16 str = (u16)(STR_SL_A + letter - 'A');
    char buf[80], used[30], *t;
    const char *s;
    u16 n, i, k;

    memset(used, 0, sizeof used);
    CHECK(deep < 6);
    for (i = 0; ; i++) {
        s = tui_str(str);
        for (k = i; k > 0 && *s; s++)
            k = (u16)(k - (*s == '\n'));
        if (*s == 0)
            break;
        items++;
        CHECK(strchr(used, gus_toupper((u8)*s)) == NULL);
        used[i] = (char)gus_toupper((u8)*s);
        for (k = 0; k < 2; s++)
            k = (u16)(k + (*s == '|'));
        for (n = 0; *s && *s != '\n' && n < sizeof buf - 1; s++)
            buf[n++] = *s;
        buf[n] = 0;
        t = buf;
        if (*t == '>') {
            CHECK(t[1] > letter && t[1] <= 'T' && t[2] == 0);
            walk(t[1], deep + 1);
        } else if (*t != '!' && *t != '=') {
            t += *t == '?' ? 3 : 0;
            t[strcspn(t, " ")] = 0;
            if (tui_cmd_find(t) == 0)
                CHECK_STR(t, "a command");
        }
    }
    CHECK(i > 1);
}

static void test_tree(void)
{
    cw_open_mem();
    walk('A', 0);
    CHECK(items > (os_names_83() ? 60 : 80));   /* DOS lacks some */
    CHECK_EQ(tui_keymap_set("cua"), GE_OK);
    CHECK_EQ(tui_key_cmd(KC_CALC, '/'), 0);
    CHECK_EQ(tui_keymap_set("lotus"), GE_OK);
    CHECK_EQ(tui_key_cmd(KC_CALC, '/'), CMD_CALC_SLASH);
    CHECK_EQ(tui_keymap_set("cua"), GE_OK);
    cw_close();
}

static void test_slash(void)
{
    static const Step quit[] = {
        { 0, "/", 0 }, { 0, 0, gold_top }, { 0, "w", 0 }, { 0, 0, gold_ws },
        { 0, "\033", 0 }, { 0, "\033", 0 }
    };
    static const Step insert[] = {
        { 0, "/wir", 0 }, { 0, 0, gold_ask }, { 0, "\r", 0 }
    };
    static const Step erase[] = { { 0, "/re", 0 }, { 0, "a1:a2\r", 0 } };
    static const Step copy[] = {
        { 0, "/c", 0 }, { 0, "a2:a3\r", 0 }, { 0, "c5\r", 0 }
    };
    static const Step move[] = {
        { 0, "/m", 0 }, { 0, "c5:c6\r", 0 }, { 0, "d1\r", 0 }
    };
    static const Step wrong[] = {
        { 0, "/c", 0 }, { 0, "zzz9\r", 0 }, { 0, "\r", 0 },
        { 0, "\033", 0 }
    };
    static const Step fixed[] = { { 0, "/rff", 0 }, { 0, "a1:a9\r", 0 } };
    static const Step save[] = { { 0, "/fs", 0 } };
    static const Step clear[] = { { 0, "/wey", 0 } };
    static const Step arrows[] = {
        { 0, "/", 0 }, { 0, "\033[C\r", 0 }, { 0, "\r", 0 }, { 0, "\r", 0 },
        { 0, "a1\r", 0 }
    };

    os_remove("s.gc");
    cw_open_tty();
    CHECK_EQ(tui_keymap_set("lotus"), GE_OK);
    new_book();
    send("1\r");
    send("2\r");
    send("=a1/4\r");                    /* no menu while typing */
    CHECK_STR(cw_text("A3"), "=A1/4");
    CHECK_EQ(cw_cmd(CMD_FILE_SAVEAS, "s.gc"), GE_OK);
    RUN(quit);
    cw_go("A2");
    RUN(insert);
    cw_drain();
    CHECK_STR(cw_show("A2"), "");
    CHECK_STR(cw_show("A3"), "2");
    CHECK_STR(cw_text("A4"), "=A1/4");
    CHECK(doc_modified(cw_win()->d->doc));
    RUN(save);
    cw_drain();
    CHECK(!doc_modified(cw_win()->d->doc));
    cw_go("A2");
    RUN(copy);
    cw_drain();
    CHECK_STR(cw_show("C6"), "2");
    CHECK_STR(cw_sel(), "A2");          /* the cursor stays */
    RUN(move);
    cw_drain();
    CHECK_STR(cw_show("D2"), "2");
    CHECK_STR(cw_show("C6"), "");
    RUN(wrong);
    cw_drain();
    RUN(erase);
    cw_drain();
    CHECK_STR(cw_show("A1"), "");
    CHECK_STR(cw_show("A3"), "2");
    RUN(fixed);
    cw_drain();
    CHECK_STR(cw_show("A3"), "2.00");
    RUN(arrows);                        /* Range, Format, Fixed, on A1 */
    cw_drain();
    RUN(clear);
    cw_drain();
    CHECK_STR(cw_show("A3"), "");
    CHECK_EQ(cw_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(cw_show("A3"), "2.00");
    /* as a command with the letters */
    CHECK_EQ(cw_cmd(CMD_CALC_SLASH, "wx"), GE_NOTFOUND);
    drop_book();
    CHECK_EQ(tui_keymap_set("cua"), GE_OK);
    cw_close();
    os_remove("s.gc");
}

#ifdef GUS_FULL
/* Esc Enter makes an array formula of what is typed. */
static void test_array(void)
{
    static const Step ok[] = { { 0, "\r", 0 } };

    cw_open_tty();
    CHECK_EQ(tui_keymap_set("vt100"), GE_OK);
    new_book();
    send("1\r");
    send("2\r");
    send("3\r");
    cw_go("B1:B3");
    send("=a1:a3*10\033\r");
    CHECK_STR(cw_show("B1"), "10");
    CHECK_STR(cw_show("B3"), "30");
    CHECK_STR(cw_text("B2"), "{=A1:A3*10}");
    cw_go("B2");
    ASKING(ok, cw_cmd(CMD_EDIT_DELETE, NULL));
    CHECK_STR(cw_show("B2"), "20");
    cw_go("B1:B3");
    cw_cmd(CMD_EDIT_DELETE, NULL);
    CHECK_STR(cw_show("B2"), "");
    drop_book();
    CHECK_EQ(tui_keymap_set("cua"), GE_OK);
    cw_close();
}

static void sees_no_number(void)
{
    CHECK(dt_sees("until this copy"));
}

/* The same without numbers to give, as of a copy that several people change:
 * a message, and the workbook stays as it was. */
static void test_tools_no_number(void)
{
    static const Step cross[] = {
        { 0, "\r", 0 }, { 0, 0, sees_no_number }, { 0, "\r", 0 }
    };
    static const Step what[] = {
        { 0, "a1", 0 }, { 0, "\r", 0 }, { 0, 0, sees_no_number },
        { 0, "\r", 0 }
    };
    CaBook *b;

    cw_open_tty();
    new_book();
    b = cw_win()->d->b;
    send("Region\r");
    send("north\r");
    send("south\r");
    cw_go("B1");
    send("Amount\r");
    send("5\r");
    send("7\r");
    CHECK_EQ(ca_grant(b, "", 0, 0), GE_OK);
    cw_go("A1:B3");
    ASKING(cross, CHECK_EQ(tui_cmd(CMD_CALC_CROSS, NULL), CA_RC_NO_NUMBER));
    CHECK_EQ(b->nsheets, 1);
    /* a sheet, but no number for the table: the sheet goes again */
    CHECK_EQ(ca_grant(b, CA_GRANT_SHEET, 5, 1), GE_OK);
    ASKING(cross, CHECK_EQ(tui_cmd(CMD_CALC_CROSS, NULL), CA_RC_NO_NUMBER));
    CHECK_EQ(b->nsheets, 1);
    cw_go("A1:B3");
    ASKING(what, CHECK_EQ(tui_cmd(CMD_CALC_WHATIF, NULL), CA_RC_NO_NUMBER));
    CHECK_EQ(ca_tool_next(b, 0, "whatif", 0), 0);
    CHECK_STR(cw_show("B2"), "5");
    drop_book();
    cw_close();
}

static void test_tools(void)
{
    static const char *const list[] = {
        "Region\r", "north\r", "south\r", "north\r"
    };
    static const Step cross[] = {
        { 0, 0, gold_cross }, { 0, "\r", 0 }
    };
    static const Step goal[] = {
        { 0, "\025a7\t100\ta6", 0 }, { 0, 0, gold_goal }, { 0, "\r", 0 },
        { 0, "y", 0 }
    };
    static const Step what[] = {
        { 0, "a6", 0 }, { 0, 0, gold_what }, { 0, "\r", 0 }
    };
    CaWin *w;
    u16 i;

    cw_open_tty();
    new_book();
    for (i = 0; i < GUS_COUNT(list); i++)
        send(list[i]);
    cw_go("B1");
    send("Amount\r");
    send("5\r");
    send("7\r");
    send("9\r");
    cw_go("A1:B4");
    ASKING(cross, CHECK_EQ(tui_cmd(CMD_CALC_CROSS, NULL), GE_OK));
    w = cw_win();
    CHECK_EQ(w->d->b->nsheets, 2);
    CHECK_STR(cw_show("A2"), "north");
    CHECK_STR(cw_show("Sheet1!A2"), "north");
    CHECK(ca_prop(w->d->b, w->sheet, "cross1") != NULL);
    CHECK_EQ(cw_cmd(CMD_CALC_CROSS_AGAIN, NULL), GE_OK);

    ca_sheet_to(w, w->d->b->order[0]);
    cw_go("A6");
    send("4\r");
    send("=a6*8+4\r");
    cw_go("A7");
    ASKING(goal, CHECK_EQ(tui_cmd(CMD_CALC_GOAL, NULL), GE_OK));
    CHECK_STR(cw_show("A6"), "12");
    CHECK_STR(cw_show("A7"), "100");

    cw_go("D2");
    send("1\r");
    send("2\r");
    cw_go("E1");
    send("=a7\r");
    cw_go("D1:E3");
    ASKING(what, CHECK_EQ(tui_cmd(CMD_CALC_WHATIF, NULL), GE_OK));
    CHECK_STR(cw_show("E2"), "12");
    CHECK_STR(cw_show("E3"), "20");
    CHECK_STR(cw_show("A7"), "100");
    cw_go("A7");
    send("=a6*2\r");
    CHECK_EQ(cw_cmd(CMD_CALC_WHATIF_AGAIN, NULL), GE_OK);
    CHECK_STR(cw_show("E3"), "4");
    drop_book();
    cw_close();
}
#endif

#ifndef GUS_DOS
/* gus calc --import/--export, and opening such files. */
static int batch(const char *line)
{
    static char buf[200];
    char *argv[12];
    int argc = 1;
    char *t;

    gus_strlcpy(buf, line, sizeof buf);
    argv[0] = buf;
    for (t = strtok(buf, " "); t != NULL && argc < 12; t = strtok(NULL, " "))
        argv[argc++] = t;
    return ca_batch(argc, argv);
}

static void see_valued(void)
{
    CHECK(dt_sees("no counterpart"));
}
#endif

static void test_files(void)
{
#ifndef GUS_DOS
    /* The dialog: the kinds are one group, whichever is chosen counts. */
    static const Step as_wk1[] = {
        { SK_CTRL | 'A', 0, 0 }, { SK_DEL, 0, 0 }, { 'u', 0, 0 },
        { 'i', 0, 0 }, { '.', 0, 0 }, { 'w', 0, 0 }, { 'k', 0, 0 },
        { '1', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const char *const kinds[] = { "wk1", "slk", "dbf" };
    static const Step told[] = {
        { 0, 0, see_valued }, { SK_ENTER, 0, 0 }
    };
    char line[100];
    u16 i;

    cw_write("t.csv", "Name,Qty\nbolt,12\nnut,30\n");
    cw_write("t.sc", "leftstring A0 = \"total\"\nlet B0 = 3*4\n"
             "let B1 = @fmt(\"%d\",B0)\n");
    CHECK_EQ(batch("--export gc -o t.gc t.csv"), 0);
    for (i = 0; i < GUS_COUNT(kinds); i++) {
        gus_fmt(line, sizeof line, "--export %s -o t.%s t.gc", kinds[i],
                kinds[i]);
        CHECK_EQ(batch(line), 0);
        gus_fmt(line, sizeof line, "-o back.csv t.%s", kinds[i]);
        CHECK_EQ(batch(line), 0);
        CHECK_STR(cw_read("back.csv"), i == 2
                  ? "NAME,QTY\nbolt,12\nnut,30\n"
                  : "Name,Qty\nbolt,12\nnut,30\n");
    }
    CHECK_EQ(batch("--import wk1 --export csv -o back.csv t.wk1"), 0);
    CHECK_EQ(batch("--import sc -o back.csv t.sc"), 0);
    CHECK_STR(cw_read("back.csv"),
              "total,12\n,\"@fmt(\"\"%d\"\",B0)\"\n");
    CHECK_EQ(batch("--import wk1 -o back.csv t.csv"), 1);
    CHECK_EQ(batch("--export sc -o t2.sc t.gc"), 1);

    cw_open_mem();
    CHECK_EQ(ca_open("t.wk1"), GE_OK);
    cw_drain();
    CHECK_STR(cw_show("A3"), "nut");
    CHECK_STR(cw_show("B2"), "12");
    ASKING(as_wk1, tui_cmd(CMD_FILE_EXPORT, NULL));
    CHECK(memcmp(cw_read("ui.wk1"), "\0\0\2\0", 4) == 0);
    drop_book();
    ASKING(told, CHECK_EQ(ca_open("t.sc"), GE_OK));
    CHECK_STR(cw_show("B1"), "12");
    drop_book();
    cw_close();
#endif
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    GT_RUN(test_tree);
    GT_RUN(test_slash);
#ifdef GUS_FULL
    GT_RUN(test_array);
    GT_RUN(test_tools);
    GT_RUN(test_tools_no_number);
#endif
    GT_RUN(test_files);
    tk_end();
    return GT_END();
}
