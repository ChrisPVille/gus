/* t_tui_keys.c -- resources, commands, command lines, key maps, help. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"

/* ---- resources ---- */

/* A text stays while about 1,000 more characters are asked for, also if it
 * was among the oldest before. */
static void test_text_life(void)
{
    const char *s, *t;
    u16 i, k, n;

    for (k = 1; k <= tui_cmd_count(); k++) {
        s = tui_cmd_help(k);
        for (i = 1, n = 0; n < 900; i++) {
            t = tui_str(i);
            if (*t == 0)
                i = 0;
            else
                n = (u16)(n + strlen(t) + 1);
        }
        CHECK(strchr(s, '#') == NULL);
        CHECK_STR(s, tui_cmd_help(k));
    }
}

static void test_res(void)
{
    ResDlg d, none;
    ResCtl c;
    ResItem it;
    const char *s;
    u16 pop, i;

    CHECK_STR(tui_str(STR_UNAVAILABLE), "!%s is not available here");
    CHECK_STR(tui_str(0), "");
    CHECK_STR(tui_str(9999), "");
    for (i = 1; i <= tui_cmd_count(); i++)
        CHECK_EQ(tui_cmd_find(tui_cmd_name(i)), i);
    CHECK_EQ(tui_cmd_find("file.save"), CMD_FILE_SAVE);
    CHECK_EQ(tui_cmd_find("file.sav"), 0);
    CHECK_EQ(tui_cmd_find(""), 0);
    CHECK_STR(tui_cmd_title(CMD_FILE_SAVEAS), "Save As...");
    CHECK_STR(tui_cmd_help(CMD_FILE_SAVE), "Save the document to its file");
    CHECK_STR(tui_cmd_name(0), "");

    CHECK_EQ(tui_res_menu_count(MENU_DEMO), 3);
    CHECK_EQ(tui_res_menu_count(0), 0);
    pop = tui_res_menu_popup(MENU_DEMO, 1, &s);
    CHECK_STR(s, "&Edit");
    CHECK_EQ(tui_res_popup_count(MENU_DEMO, pop), 6);
    tui_res_popup_item(MENU_DEMO, pop, 1, &it);
    CHECK(it.label[0] == 0 && it.cmd == 0 && !it.is_sub);
    tui_res_popup_item(MENU_DEMO, pop, 5, &it);
    CHECK_STR(it.label, "&Select");
    CHECK(it.is_sub && it.cmd == 0);
    tui_res_popup_item(MENU_DEMO, it.sub, 1, &it);
    CHECK_EQ(it.cmd, CMD_FILE_OPEN);
    CHECK_STR(it.arg, "REPORT.GW");

    CHECK(tui_res_dlg(DLG_DEMO, &d));
    CHECK(!tui_res_dlg(0, &none) && !tui_res_dlg(999, &none));
    CHECK_STR(d.title, "Demo && test");
    CHECK(d.w == 52 && d.h == 11 && d.count == 6);
    tui_res_ctl(&d, 1, &c);
    CHECK(c.kind == RC_EDIT && c.flags == RCF_NUM && c.id == ID_DEMO_TEXT);
    CHECK(c.x == 14 && c.y == 1 && c.w == 20 && c.h == 1 && c.max == 200);
    tui_res_ctl(&d, 3, &c);
    CHECK(c.kind == RC_LIST && c.h == 3 && c.y == 5 && c.max == 0);
    tui_res_ctl(&d, 4, &c);
    CHECK(c.kind == RC_BUTTON && c.flags == RCF_DEFAULT && c.id == IDOK);
    CHECK_STR(c.label, "OK");
    tui_res_ctl(&d, 0, &c);
    CHECK_EQ(c.id, 0);
    mem_pfree(d.mem);

    CHECK_EQ(tui_label_len("Fi&nd && x"), 8);
    CHECK_EQ(tui_label_hot("Fi&Nd && x"), 'n');
    CHECK_EQ(tui_label_hot("A && B"), 0);
    CHECK_EQ(tui_label_len("end&"), 4);
}

static void test_help(void)
{
    static const char names[3][8] = { "alpha", "beta", "gamma" };
    u8 b[HLP_ENTRY];
    u32 at;
    u16 len;
    OsFile f = os_open("t.hlp", OS_RDWR | OS_CREATE | OS_TRUNC);
    int i;

    CHECK(f >= 0);
    memcpy(b, HLP_MAGIC, 8);
    gus_put16(b + 8, 3);
    gus_put16(b + 10, 1);
    os_write(f, b, HLP_HEAD);
    for (i = 0; i < 3; i++) {
        memset(b, 0, sizeof b);
        gus_strlcpy((char *)b, names[i], HLP_NAME);
        gus_put32(b + HLP_NAME, 1000UL * (u32)(i + 1));
        gus_put16(b + HLP_NAME + 4, (u16)(10 + i));
        os_write(f, b, HLP_ENTRY);
    }
    for (i = 0; i < 3; i++) {
        CHECK_EQ(tui_hlp_find(f, names[i], &at, &len), GE_OK);
        CHECK(at == 1000UL * (u32)(i + 1) && len == 10 + i);
    }
    CHECK_EQ(tui_hlp_find(f, NULL, &at, &len), GE_OK);
    CHECK_EQ(at, 2000);
    CHECK_EQ(tui_hlp_find(f, "aaa", &at, &len), GE_NOTFOUND);
    CHECK_EQ(tui_hlp_find(f, "zzz", &at, &len), GE_NOTFOUND);
    os_seek(f, 0, OS_SEEK_SET);
    os_write(f, "XX", 2);
    CHECK_EQ(tui_hlp_find(f, NULL, &at, &len), GE_FORMAT);
    os_close(f);
    os_remove("t.hlp");
}

/* ---- key names ---- */

static void test_names(void)
{
    static const struct {
        const char *name;
        u16 key;
    } good[] = {
        { "F10", SK_F10 }, { "PF1", SK_PF1 }, { "PF4", SK_PF4 },
        { "Ctrl+B", SK_CTRL | 'B' }, { "Ctrl+S", SK_CTRL | 'S' }, { "Alt+X", SK_ALT | 'x' },
        { "Shift+Left", SK_SHIFT | SK_LEFT }, { "Space", ' ' },
        { "Shift+Ctrl+F6", SK_SHIFT | SK_CTRL | (SK_F1 + 5) },
        { "Shift+Ctrl+Alt+PgDn", SK_SHIFT | SK_CTRL | SK_ALT | SK_PGDN },
        { "Ctrl+Ins", SK_CTRL | SK_INS }, { "Alt+Bksp", SK_ALT | SK_BKSP },
        { "/", '/' }, { "a", 'a' }, { "A", 'A' }, { "+", '+' },
        { "Alt+-", SK_ALT | '-' }, { "Alt++", SK_ALT | '+' },
        { "Enter", SK_ENTER }, { "F1", SK_F1 }, { "P", 'P' }, { "F", 'F' },
        { "Ctrl+I", SK_CTRL | 'I' }, { "Ctrl+M", SK_CTRL | 'M' },
        { "Ctrl+H", SK_CTRL | 'H' }, { "Ctrl+Space", SK_CTRL | ' ' }
    };
    static const char *const bad[] = {
        "", "Ctrl+", "Ctrl+[", "Ctrl+1", "Shift+a", "F13", "F0", "PF5", "F1x", "Foo"
    };
    char buf[32];
    u16 i, key;

    for (i = 0; i < GUS_COUNT(good); i++) {
        key = 0;
        CHECK_EQ(tui_key_parse(good[i].name, &key), GE_OK);
        CHECK_EQ(key, good[i].key);
        tui_key_name(key, buf, sizeof buf);
        CHECK_STR(buf, good[i].name);
    }
    for (i = 0; i < GUS_COUNT(bad); i++)
        CHECK_EQ(tui_key_parse(bad[i], &key), GE_FORMAT);
    CHECK_EQ(tui_key_parse("Esc x", &key), GE_OK);
    CHECK_EQ(key, SK_ALT | 'x');
    CHECK_EQ(tui_key_parse("esc", &key), GE_OK);
    CHECK_EQ(key, SK_ESC);
    tui_key_name(SK_CTRL | SK_F12, buf, 6);
    CHECK_STR(buf, "Ctrl+");
}

/* ---- key maps ---- */

static const char *label(u16 cmd, int context)
{
    static char buf[24];

    tui_key_label(cmd, context, buf, sizeof buf);
    return buf;
}

static void test_maps(void)
{
    const char *arg;

    CHECK(tk_open_mem(80, 25));             /* modern by default */
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_F10), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F10), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_ALT | 'x'), CMD_APP_QUIT);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_ALT | 'X'), CMD_APP_QUIT);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_CTRL | SK_INS), CMD_EDIT_COPY);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_CTRL | SK_INS), 0);
    CHECK_EQ(tui_key_cmd(KC_LIST, SK_CTRL | SK_INS), 0);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_SHIFT | SK_LEFT), CMD_EDIT_SELECT_LEFT);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF1), 0);
    CHECK_EQ(tui_key_cmd(99, SK_F1), CMD_APP_HELP);
    CHECK_EQ(tui_key_cmd(KC_EDIT, 'a'), 0);
    CHECK_EQ(tui_key_lookup(KC_EDIT, SK_CTRL | 'L', &arg), CMD_APP_REDRAW);
    CHECK_STR(arg, "");
    CHECK_STR(label(CMD_APP_MENU, KC_EDIT), "F10");
    CHECK_STR(label(CMD_APP_QUIT, KC_EDIT), "Ctrl+Q");
    CHECK_STR(label(CMD_EDIT_COPY, KC_EDIT), "Ctrl+C");
    CHECK_STR(label(CMD_EDIT_COPY, KC_LIST), "");
    CHECK_STR(label(CMD_FILE_CLOSE, KC_EDIT), "");
    CHECK_STR(label(0, KC_EDIT), "");
    CHECK_STR(label(CMD_APP_REDRAW, KC_GLOBAL), "Ctrl+L");
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+S");
    CHECK_STR(label(CMD_WINDOW_CLOSE, KC_EDIT), "Ctrl+W");
    CHECK_EQ(tui_keymap_set("nomap"), GE_NOTFOUND);
    /* The names of before: both are classic now. */
    CHECK_EQ(tui_keymap_set("vt100"), GE_OK);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF1), 0);    /* a PC has none */
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+W");
    CHECK_STR(label(CMD_APP_QUIT, KC_EDIT), "Alt+X");
    CHECK_EQ(tui_keymap_set("modern"), GE_OK);
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+S");
    CHECK_EQ(tui_keymap_set("cua"), GE_OK);
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+W");
    CHECK_STR(label(CMD_WINDOW_CLOSE, KC_EDIT), "Ctrl+F4");
    tk_close();

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF1), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF2), CMD_APP_HELP);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_PF3), CMD_EDIT_EXTEND);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF4), CMD_APP_PALETTE);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_F10), CMD_APP_MENU); /* inherited */
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_CTRL | 'C'), CMD_EDIT_COPY);
    CHECK_STR(label(CMD_APP_MENU, KC_EDIT), "PF1");
    CHECK_STR(label(CMD_APP_QUIT, KC_EDIT), "Esc X");
    CHECK_STR(label(CMD_EDIT_CUT, KC_EDIT), "Ctrl+X");
    CHECK_STR(label(CMD_WINDOW_NEXT, KC_EDIT), "Esc Tab");
    /* The line keeps Ctrl+S: the second key of Save is shown. */
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Esc -");
    CHECK_STR(label(CMD_WINDOW_CLOSE, KC_EDIT), "Ctrl+W");
    CHECK_EQ(tui_keymap_set("classic"), GE_OK);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_PF1), CMD_APP_MENU);
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+W");
    CHECK_STR(label(CMD_WINDOW_CLOSE, KC_EDIT), "Esc -");
    CHECK_EQ(tui_keymap_set("modern"), GE_OK);
    CHECK_STR(label(CMD_WINDOW_MOVE, KC_EDIT), "");
    CHECK_STR(label(CMD_FILE_SAVEAS, KC_EDIT), "");
    CHECK_STR(label(CMD_EDIT_SELECT_LEFT, KC_EDIT), "");
    tk_close();
}

static void write_keys(const char *text)
{
    char path[GUS_PATH_MAX];
    OsFile f;

    CHECK_EQ(os_dir_config(path, sizeof path), GE_OK);
    CHECK_EQ(os_path_join(path, sizeof path, path, "keys.gk"), GE_OK);
    if (text == NULL) {
        os_remove(path);
        return;
    }
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

static void test_user_map(void)
{
    const char *arg;
    char buf[24];
    static char big[3000];
    int i;

    write_keys("# mine\n"
               "* Ctrl+G file.save\n"
               "KC_EDIT  Esc y  file.open \"MY \\\"FILE\\\"\"  # why not\n"
               "\n"
               "* F10 none\n"
               "* Ctrl+G file.print\n"
               "KC_EDIT Ctrl+C edit.cut\n");
    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_key_cmd(KC_LIST, SK_CTRL | 'G'), CMD_FILE_PRINT);
    CHECK_EQ(tui_key_lookup(KC_EDIT, SK_ALT | 'y', &arg), CMD_FILE_OPEN);
    CHECK_STR(arg, "MY \"FILE\"");
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_ALT | 'y'), 0);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F10), 0);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F1), CMD_APP_HELP);
    CHECK_STR(label(CMD_APP_MENU, KC_EDIT), "");
    CHECK_STR(label(CMD_FILE_PRINT, KC_EDIT), "Ctrl+G");
    CHECK_STR(label(CMD_EDIT_CUT, KC_EDIT), "Ctrl+C");
    CHECK_STR(label(CMD_EDIT_COPY, KC_EDIT), "Ctrl+Ins");
    CHECK_STR(label(CMD_FILE_OPEN, KC_EDIT), "Ctrl+O");
    tui_key_label_arg(CMD_FILE_OPEN, "MY \"FILE\"", KC_EDIT, buf, sizeof buf);
    CHECK_STR(buf, "Alt+Y");
    tk_close();

    write_keys("* Ctrl+G file.save\n* Ctrl+1 file.save\n"
               "* Ctrl+E file.close\n");
    CHECK(tk_open_mem(80, 25));
    tui_update();
    CHECK(tk_shows(24, "line 2"));
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, SK_CTRL | 'E'), CMD_FILE_CLOSE);
    tk_close();

    /* More than fit: the rest is refused, the first ones work. */
    big[0] = 0;
    for (i = 0; i < 140; i++) {
        gus_fmt(buf, sizeof buf, "%s %c app.menu\n", i < 70 ? "*" : "KC_EDIT",
                '0' + i % 70);
        gus_strlcat(big, buf, sizeof big);
    }
    write_keys(big);
    CHECK_EQ(tui_keys_load(), 129);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, '0'), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, '0' + 63), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_EDIT, '0' + 57), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_EDIT, '0' + 69), CMD_APP_MENU);
    CHECK_EQ(tui_key_cmd(KC_LIST, '0' + 70), 0);
    write_keys(NULL);
    CHECK_EQ(tui_keys_load(), 0);
    CHECK_EQ(tui_key_cmd(KC_GLOBAL, '0'), 0);
}

/* ---- sequences of two keys ---- */

static u16 second_cmd(int context, u16 first, u16 key, const char *want)
{
    const char *arg;
    u16 cmd = tui_key_second(context, first, key, &arg);

    CHECK_STR(arg, want);
    return cmd;
}

static void test_sequences(void)
{
    const u16 ck = SK_CTRL | 'K', cp = SK_CTRL | 'P', cq = SK_CTRL | 'Q';
    TuiKeyLine b;
    u16 i, n = 0;

    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_keymap_set("testseq"), GE_OK);
    CHECK(tui_key_prefix(KC_EDIT, ck) && tui_key_prefix(KC_LIST, ck));
    CHECK(tui_key_prefix(KC_EDIT, cp) && !tui_key_prefix(KC_LIST, cp));
    CHECK(!tui_key_prefix(KC_EDIT, 'k'));
    CHECK_EQ(tui_key_cmd(KC_EDIT, cp), 0);
    CHECK_EQ(tui_key_cmd(KC_LIST, cp), CMD_FILE_PRINT);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F1 + 7), 0);       /* cua's, hidden */
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_CTRL | 'C'), CMD_EDIT_PAGEDOWN);
    /* The context first; a letter in any case, with Ctrl or without. */
    CHECK_EQ(second_cmd(KC_EDIT, ck, 's', ""), CMD_EDIT_UNDO);
    CHECK_EQ(second_cmd(KC_LIST, ck, 'S', ""), CMD_FILE_SAVE);
    CHECK_EQ(second_cmd(KC_EDIT, ck, SK_CTRL | 'Q', ""), CMD_WINDOW_CLOSE);
    CHECK_EQ(second_cmd(KC_EDIT, ck, 'l', "letter"), CMD_FILE_OPEN);
    CHECK_EQ(second_cmd(KC_EDIT, ck, SK_RIGHT, ""), CMD_EDIT_RIGHT);
    CHECK_EQ(second_cmd(KC_EDIT, ck, 'z', ""), 0);
    CHECK_EQ(second_cmd(KC_LIST, cp, 'b', ""), 0);
    CHECK_STR(label(CMD_FILE_SAVE, KC_LIST), "Ctrl+K S");
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+W");
    CHECK_STR(label(CMD_EDIT_TOP, KC_EDIT), "Ctrl+Q F");
    CHECK_STR(label(CMD_EDIT_RIGHT, KC_EDIT), "Ctrl+K Right");
    CHECK_STR(label(CMD_EDIT_COPY, KC_EDIT), "Ctrl+K C");
    for (i = 0; *tui_keymap_name(i); i++)
        ;
    CHECK_EQ(i, 5);
    CHECK_STR(tui_keymap_name(4), "testseq");
    for (i = 0; tui_keymap_entry(4, i, &b); i++)
        n = (u16)(n + (b.first != 0));
    CHECK_EQ(n, 10);
    CHECK_EQ(tui_key_cmd(KC_EDIT, cq), 0);
    tk_close();

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    CHECK_EQ(tui_keymap_set("testseq"), GE_OK);
    CHECK_STR(label(CMD_EDIT_TOP, KC_EDIT), "Esc Q F");
    tk_close();
}

/* The user's own sequences, and what they and his single keys hide. */
static void test_user_sequences(void)
{
    write_keys("* Ctrl+K s file.saveas\n"
               "* F9 Esc x file.close\n"
               "* F9 F9 app.palette \n"
               "KC_EDIT Ctrl+P file.new\n"
               "* F5 x file.open me\n");
    CHECK(tk_open_mem(80, 25));
    CHECK(!tk_shows(24, "line"));
    CHECK(tui_key_prefix(KC_EDIT, SK_CTRL | 'K'));
    CHECK(tui_key_prefix(KC_LIST, SK_F1 + 8));
    CHECK_EQ(second_cmd(KC_LIST, SK_CTRL | 'K', 'S', ""), CMD_FILE_SAVEAS);
    CHECK_EQ(second_cmd(KC_LIST, SK_F1 + 8, SK_ALT | 'x', ""), CMD_FILE_CLOSE);
    CHECK_EQ(second_cmd(KC_LIST, SK_F1 + 8, SK_F1 + 8, ""), CMD_APP_PALETTE);
    CHECK_EQ(second_cmd(KC_LIST, SK_F1 + 4, 'x', "me"), CMD_FILE_OPEN);
    CHECK_STR(label(CMD_FILE_CLOSE, KC_LIST), "F9 Alt+X");
    CHECK_EQ(tui_keymap_set("testseq"), GE_OK);
    CHECK_EQ(second_cmd(KC_LIST, SK_CTRL | 'K', 'S', ""), CMD_FILE_SAVEAS);
    CHECK_EQ(second_cmd(KC_LIST, SK_CTRL | 'K', 'q', ""), CMD_WINDOW_CLOSE);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_CTRL | 'P'), CMD_FILE_NEW);
    CHECK(!tui_key_prefix(KC_EDIT, SK_CTRL | 'P'));
    write_keys(NULL);
    tk_close();
}

/* Typed: the first key waits, and is forgotten when something else happens. */
static void pend(void)
{
    CHECK(tk_shows(24, "Ctrl+K"));
    CHECK_EQ(panes[0].chars, 0);
}

static void no_pend(void)
{
    CHECK(!tk_shows(24, "Ctrl+K"));
}

static void test_typed_sequence(void)
{
    static const Step s[] = {
        { SK_CTRL | 'K', NULL, NULL }, { 0, NULL, pend }, { 'c', NULL, NULL }, { 0, NULL, no_pend }
    };
    static const Step esc[] = {
        { SK_CTRL | 'K', NULL, NULL }, { SK_ESC, NULL, NULL }, { 0, NULL, no_pend }, { 'c', NULL, NULL }
    };
    static const Step wrong[] = { { SK_CTRL | 'K', NULL, NULL }, { '9', NULL, NULL } };
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_keymap_set("testseq"), GE_OK);
    tk_pane(0, 0, 1, 40, 10, TW_DOC);
    RUN(s);
    CHECK_EQ(p->cmd, CMD_EDIT_COPY);
    CHECK_EQ(p->chars, 0);
    p->cmd = 0;
    RUN(esc);
    CHECK_EQ(p->cmd, 0);
    CHECK_EQ(p->chars, 1);
    RUN(wrong);
    CHECK_EQ(p->cmd, 0);
    CHECK_EQ(p->chars, 1);
    /* Another window: the key is its own. */
    tk_type(SK_CTRL | 'K');
    tk_pane(1, 0, 1, 40, 10, TW_DOC);
    tk_type('c');
    CHECK_EQ(p->cmd, 0);
    CHECK_EQ(panes[1].cmd, 0);
    CHECK_EQ(panes[1].chars, 1);
    tk_close();
}

/* ---- commands ---- */

static char trail[40];          /* who was asked */
static u16 took;                /* command handler 1 accepts */
static i32 took_num;

static int handler(void *ctx, u16 cmd, const TuiArg *arg)
{
    gus_strlcat(trail, (const char *)ctx, sizeof trail);
    if (cmd != took || *(const char *)ctx != '1')
        return GE_UNSUPPORTED;
    took_num = arg->num;
    return GE_BUSY;
}

static u8 state(void *ctx, u16 cmd)
{
    (void)ctx;
    return (u8)(cmd == CMD_FILE_SAVE ? TUI_CS_ENABLED | TUI_CS_CHECKED :
                TUI_CS_UNKNOWN);
}

static char one[] = "1", two[] = "2";

static void test_commands(void)
{
    Pane *p = &panes[0];
    TuiArg arg;
    int i;

    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(tui_cmd_handler(handler, state, one), GE_OK);
    CHECK_EQ(tui_cmd_handler(handler, NULL, two), GE_OK);
    tk_pane(0, 0, 1, 40, 10, TW_DOC);

    /* The window first, then the newest handler, then the kit. */
    took = CMD_FILE_SAVE;
    trail[0] = 0;
    CHECK_EQ(tui_cmd(CMD_EDIT_CUT, NULL), GE_OK);
    CHECK_STR(trail, "");
    CHECK(p->cmd == CMD_EDIT_CUT && p->arg.str == NULL && !p->arg.has_num);
    CHECK_EQ(tui_cmd(CMD_FILE_SAVE, NULL), GE_BUSY);
    CHECK_STR(trail, "21");
    CHECK_EQ(tui_cmd(CMD_WINDOW_ZOOM, NULL), GE_OK);
    CHECK_STR(trail, "2121");
    CHECK(tui_wins->flags & TW_ZOOMED);
    took = CMD_WINDOW_ZOOM;                 /* overrides the kit */
    CHECK_EQ(tui_cmd(CMD_WINDOW_ZOOM, NULL), GE_BUSY);
    CHECK(tui_wins->flags & TW_ZOOMED);
    CHECK_EQ(tui_cmd(CMD_FILE_PRINT, NULL), GE_UNSUPPORTED);
    CHECK_EQ(tui_cmd(0, NULL), GE_NOTFOUND);
    CHECK_EQ(tui_cmd(9999, NULL), GE_NOTFOUND);

    CHECK_EQ(tui_cmd_state(CMD_EDIT_CUT), TUI_CS_ENABLED);
    p->state = 0;
    CHECK_EQ(tui_cmd_state(CMD_EDIT_CUT), 0);
    CHECK_EQ(tui_cmd_state(CMD_FILE_SAVE), TUI_CS_ENABLED | TUI_CS_CHECKED);
    CHECK_EQ(tui_cmd_state(CMD_FILE_PRINT), 0);
    CHECK_EQ(tui_cmd_state(CMD_APP_QUIT), TUI_CS_ENABLED);
    CHECK_EQ(tui_cmd_state(CMD_WINDOW_NEXT), 0);
    CHECK_EQ(tui_cmd_state(CMD_WINDOW_MOVE), TUI_CS_ENABLED);   /* zoomed */

    /* Command lines. */
    CHECK_EQ(tui_cmd_line("edit.copy"), GE_OK);
    CHECK(p->cmd == CMD_EDIT_COPY && p->arg.str == NULL);
    CHECK_EQ(tui_cmd_line("  edit.paste   -42 "), GE_OK);
    CHECK(p->arg.has_num && p->arg.num == -42 && p->arg.str == NULL);
    CHECK_EQ(tui_cmd_line("edit.paste 42 lines"), GE_OK);
    CHECK(!p->arg.has_num && p->arg.num == 0);
    CHECK_STR(p->str, "42 lines");
    CHECK_EQ(tui_cmd_line("edit.paste \"7 \\\"a\\\"\\\\\""), GE_OK);
    CHECK_STR(p->str, "7 \"a\"\\");
    CHECK_EQ(tui_cmd_line("edit.paste \"7\""), GE_OK);
    CHECK(!p->arg.has_num);
    CHECK_STR(p->str, "7");
    CHECK_EQ(tui_cmd_line("edit.pasta 1"), GE_NOTFOUND);
    CHECK_EQ(tui_cmd_line(""), GE_NOTFOUND);

    /* The queue: later, in order, and never more than it holds. */
    took = CMD_FILE_SAVE;
    trail[0] = 0;
    for (i = 1; i <= 10; i++)
        tui_cmd_post(CMD_FILE_SAVE, i);
    CHECK_STR(trail, "");
    tui_step(0);
    CHECK_STR(trail, "2121212121212121");
    CHECK_EQ(took_num, 8);

    arg.str = NULL;
    arg.num = 0;
    arg.has_num = 0;
    for (i = 2; i < 16; i++)
        CHECK_EQ(tui_cmd_handler(handler, NULL, two), GE_OK);
    CHECK_EQ(tui_cmd_handler(handler, NULL, two), GE_TOOBIG);
    CHECK_EQ(tui_cmd(CMD_EDIT_UNDO, &arg), GE_OK);
    tk_close();
}

/* ---- themes ---- */

static void test_themes(void)
{
    CHECK(tk_open_mem(80, 25));
    CHECK_STR(tui_theme_name(), "blue");
    CHECK(tui_shadows());
    CHECK_EQ(SCR_ATTR_COLOR(tui_attr(TR_TEXT)), SC_PAIR(SC_LGRAY, SC_BLUE));
    CHECK_EQ(tui_text_attr(0), tui_attr(TR_TEXT));
    CHECK_EQ(tui_text_attr(TUI_TA_BOLD),
             SCR_ATTR(SC_PAIR(SC_WHITE, SC_BLUE), SCR_BOLD));
    CHECK_EQ(SCR_ATTR_MONO(tui_text_attr(TUI_TA_ITALIC)), SCR_UNDER);
    CHECK_EQ(SCR_ATTR_COLOR(tui_text_attr(TUI_TA_ITALIC)),
             SC_PAIR(SC_YELLOW, SC_BLUE));
    CHECK_EQ(tui_text_attr(TUI_TA_SEL), tui_attr(TR_TEXT_SEL));
    CHECK_EQ(tui_theme_set("DARK"), GE_OK);
    CHECK_STR(tui_theme_name(), "dark");
    CHECK_EQ(tui_theme_set("pink"), GE_NOTFOUND);
    CHECK_EQ(tui_theme_set("plain"), GE_OK);
    CHECK(!tui_shadows());
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    CHECK_STR(tui_theme_name(), "mono");
    CHECK(tui_shadows());
    tk_close();
    CHECK(tk_open_tty("ansi", 80, 24, 19200));
    CHECK_STR(tui_theme_name(), "blue");
    CHECK(!tui_shadows());
    tk_close();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_res);
    GT_RUN(test_text_life);
    GT_RUN(test_help);
    GT_RUN(test_names);
    GT_RUN(test_maps);
    GT_RUN(test_user_map);
    GT_RUN(test_sequences);
    GT_RUN(test_user_sequences);
    GT_RUN(test_typed_sequence);
    GT_RUN(test_commands);
    GT_RUN(test_themes);
    tk_end();
    return GT_END();
}
