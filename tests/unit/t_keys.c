/* t_keys.c -- the key maps of the whole program: every key that a menu shows
 * on a kind of terminal is one this terminal can send, and it comes through
 * the decoder to the command of the menu. And what the line does to Ctrl+S. */
#include "user_tty.h"
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"

#ifdef GUS_UNIX
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#endif

enum { ON_VT100, ON_VT220, ON_LINUX, ON_XTERM };

static const struct Kind {
    const char *type;
    u8 kind;
    u8 tier;
    u8 clear, set;              /* SCR_K_* */
} kinds[] = {
    { "vt100", ON_VT100, 0, 0, SCR_K_FLOW },
    { "vt220", ON_VT220, 1, 0, SCR_K_FLOW },
    { "vt220", ON_VT220, 1, SCR_K_FLOW, 0 },
    { "linux", ON_LINUX, 2, 0, 0 },
    { "xterm", ON_XTERM, 2, 0, 0 },
    { "xterm", ON_XTERM, 2, 0, SCR_K_LONG }
};

/* A window's menu with the context of its keys. */
static const struct Bar {
    u16 menu;
    u8 context;
} bars[] = {
    { MENU_WRITE, KC_EDIT }, { MENU_SHOW, KC_SHOW }, { MENU_NOTES, KC_NOTE },
    { MENU_NOTES, KC_NOTES }, { MENU_CALC, KC_CALC }, { MENU_CHART, KC_CHART },
    { MENU_CARDS, KC_CARDS }, { MENU_CAL, KC_CAL }, { MENU_PLAN, KC_PLAN },
    { MENU_DESK, KC_HOME }, { MENU_FILES, KC_FILES }, { MENU_VIEW, KC_VIEW },
    { MENU_DKLIST, KC_DKLIST }, { MENU_PREVIEW, KC_PREVIEW },
    { MENU_TERM, KC_TERM }
};

static int strip(const char **s, const char *word)
{
    const int n = (int)strlen(word);

    if (strncmp(*s, word, (size_t)n) != 0 || (*s)[n] == 0)
        return 0;
    *s += n;
    return 1;
}

/* What the terminal sends for a key with the name s; 0: it has no such key. */
static int sends(const struct Kind *k, const char *s, char *out, u16 size)
{
    static const struct { const char *name; char xterm; u8 n; } pad[] = {
        { "Up", 'A', 0 }, { "Down", 'B', 0 }, { "Right", 'C', 0 },
        { "Left", 'D', 0 }, { "Home", 'H', 1 }, { "End", 'F', 4 },
        { "Ins", 0, 2 }, { "Del", 0, 3 }, { "PgUp", 0, 5 }, { "PgDn", 0, 6 }
    };
    static const u8 numbers[] = { 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 23,
                                  24 };
    int mods = 0, ctrl = 0, n, flow = scr_caps()->keys & SCR_K_FLOW;
    const int longer = scr_caps()->keys & SCR_K_LONG;
    u16 i;

    if (strip(&s, "Esc ")) {
        *out++ = 27;
        return sends(k, s, out, (u16)(size - 1));
    }
    if (strip(&s, "Shift+"))
        mods |= 1;
    if (strip(&s, "Ctrl+"))
        mods |= 4, ctrl = 1;
    if (strip(&s, "Alt+"))
        mods |= 2;
    if (strcmp(s, "Space") == 0)
        s = " ";
    if (strcmp(s, "Enter") == 0 || strcmp(s, "Tab") == 0 ||
        strcmp(s, "Bksp") == 0) {
        n = *s == 'E' ? 13 : *s == 'T' ? 9 : 127;
        if (mods == 1 && n == 9)
            gus_strlcpy(out, "\033[Z", size);
        else if (mods & 5 && longer)
            gus_fmt(out, size, "\033[27;%d;%d~", mods + 1, n);
        else if (mods & 5)
            return 0;
        else
            gus_fmt(out, size, mods ? "\033%c" : "%c", n);
        return 1;
    }
    if (s[1] == 0) {
        n = (u8)*s;
        if (ctrl) {
            if (strchr("IHM", n) != NULL) {
                if (!longer)
                    return 0;
                gus_fmt(out, size, "\033[27;5;%d~", n + 32);
                return mods == 4;
            }
            if (flow && (n == 'S' || n == 'Q'))
                return 0;
            if (n == ' ') {         /* byte 0, which a C string cannot have */
                gus_strlcpy(out, longer ? "\033[32;5u" : "\033[27;5;32~", size);
                return k->kind >= ON_LINUX;
            }
            n &= 31;
        }
        gus_fmt(out, size, mods & 2 ? "\033%c" : "%c", n);
        return 1;
    }
    if (strncmp(s, "PF", 2) == 0) {
        gus_fmt(out, size, "\033O%c", 'P' + s[2] - '1');
        return mods == 0 && k->kind <= ON_VT220;
    }
    if (mods && k->kind != ON_XTERM)
        return 0;
    for (i = 0; i < GUS_COUNT(pad); i++) {
        if (strcmp(s, pad[i].name) != 0)
            continue;
        if (pad[i].n && k->kind == ON_VT100)
            return 0;
        if (pad[i].xterm && !mods && (k->kind == ON_XTERM || !pad[i].n))
            gus_fmt(out, size, "\033[%c", pad[i].xterm);
        else if (pad[i].xterm && mods)
            gus_fmt(out, size, "\033[1;%d%c", mods + 1, pad[i].xterm);
        else
            gus_fmt(out, size, mods ? "\033[%d;%d~" : "\033[%d~", pad[i].n,
                    mods + 1);
        return 1;
    }
    if (*s != 'F')
        return 0;
    for (n = 0, s++; *s >= '0' && *s <= '9'; s++)
        n = n * 10 + (*s - '0');
    if (*s || n < 1 || n > 12 || k->kind == ON_VT100 ||
        (k->kind == ON_VT220 && (n < 6 || n == 11)))
        return 0;
    if (k->kind == ON_XTERM && n < 5)
        gus_fmt(out, size, mods ? "\033[1;%d%c" : "\033O%c",
                mods ? mods + 1 : 'P' + n - 1, 'P' + n - 1);
    else if (k->kind == ON_LINUX && n < 6)
        gus_fmt(out, size, "\033[[%c", 'A' + n - 1);
    else
        gus_fmt(out, size, mods ? "\033[%d;%d~" : "\033[%d~", numbers[n - 1],
                mods + 1);
    return 1;
}

/* The key the program gets for these bytes; Esc is a prefix without Alt. */
static u16 arrives(const struct Kind *k, const char *in)
{
    ScrKeyDec dec;
    ScrEvent ev;
    u16 used, n = (u16)strlen(in), at = 0, key = 0;
    int esc = 0;

    if (*in == 27 && in[1] && !scr_caps()->pc_keys && (strchr("[O", in[1]) == NULL || in[2] == 0)) {
        esc = 1;                /* the user takes his time */
        at = 1;
    }
    scr_keydec_init(&dec, k->tier);
    while (scr_keydec_feed(&dec, (const u8 *)in + at, (u16)(n - at), &used,
                           &ev)) {
        CHECK_EQ(key, 0);       /* one key */
        key = ev.key;
        at = (u16)(at + used);
    }
    if (key == 0 && scr_keydec_timeout(&dec, &ev))
        key = ev.key;           /* Alt+O: a sequence could begin so */
    return (u16)(esc ? key | SK_ALT : key);
}

static u16 shown;               /* menu lines with a key */

static void item(const struct Kind *k, const struct Bar *b, const ResItem *it)
{
    char label[32], bytes[40];
    const char *arg = "";
    u16 key, cmd = 0;

    if (it->arg != NULL && *it->arg)
        tui_key_label_arg(it->cmd, it->arg, b->context, label, sizeof label);
    else
        tui_key_label(it->cmd, b->context, label, sizeof label);
    if (label[0] == 0)
        return;
    shown++;
    bytes[0] = 0;
    if (!sends(k, label, bytes, sizeof bytes)) {
        printf("%s (%02x) has no key %s: %s\n", k->type, scr_caps()->keys,
               label, tui_cmd_name(it->cmd));
        CHECK(!"a menu shows a key that cannot be sent");
        return;
    }
    key = arrives(k, bytes);
    cmd = tui_key_lookup(b->context, key, &arg);
    if (cmd != it->cmd)
        printf("%s: %s is %s and not %s\n", k->type, label, tui_cmd_name(cmd),
               tui_cmd_name(it->cmd));
    CHECK_EQ(cmd, it->cmd);
    if (it->arg != NULL && *it->arg)
        CHECK_STR(arg, it->arg);
}

static void popup(const struct Kind *k, const struct Bar *b, u16 pop)
{
    ResItem it, in;
    u16 i, j;

    for (i = 0; i < tui_res_popup_count(b->menu, pop); i++) {
        tui_res_popup_item(b->menu, pop, i, &it);
        if (!it.is_sub) {
            if (it.cmd)
                item(k, b, &it);
            continue;
        }
        for (j = 0; j < tui_res_popup_count(b->menu, it.sub); j++) {
            tui_res_popup_item(b->menu, it.sub, j, &in);
            if (in.cmd)
                item(k, b, &in);
        }
    }
}

static void test_menus(void)
{
    static const char *const maps[] = { "modern", "classic" };
    const char *s;
    u16 i, j, p, m;

    for (i = 0; i < GUS_COUNT(kinds); i++) {
        CHECK(tk_open_tty(kinds[i].type, 80, 24, 0));
#ifndef GUS_DOS
        scr_keys_are(kinds[i].clear, kinds[i].set);
#endif
        for (m = 0; m < GUS_COUNT(maps); m++) {
            CHECK_EQ(tui_keymap_set(maps[m]), GE_OK);
            shown = 0;
            for (j = 0; j < GUS_COUNT(bars); j++)
                for (p = 0; p < tui_res_menu_count(bars[j].menu); p++)
                    popup(&kinds[i], &bars[j],
                          tui_res_menu_popup(bars[j].menu, p, &s));
            CHECK(shown > 250);
        }
        tk_close();
    }
}

static const char *label(u16 cmd, int context)
{
    static char buf[24];

    tui_key_label(cmd, context, buf, sizeof buf);
    return buf;
}

/* The second key is shown until the terminal has shown that it can do better. */
static void test_second(void)
{
    CHECK(tk_open_tty("xterm", 80, 24, 0));
    CHECK_STR(label(CMD_TEXT_ITALIC, KC_EDIT), "Ctrl+T");
    CHECK_STR(label(CMD_EDIT_REPLACE, KC_EDIT), "Ctrl+\\");
    CHECK_STR(label(CMD_SHOW_NEW, KC_SHOW), "Alt+I");
    CHECK_STR(label(CMD_FILE_SAVE, KC_EDIT), "Ctrl+S");
#ifndef GUS_DOS
    scr_keys_are(0, SCR_K_LONG);
    CHECK_STR(label(CMD_TEXT_ITALIC, KC_EDIT), "Ctrl+I");
    CHECK_STR(label(CMD_EDIT_REPLACE, KC_EDIT), "Ctrl+H");
    CHECK_STR(label(CMD_SHOW_NEW, KC_SHOW), "Ctrl+M");
#endif
    tk_close();
    CHECK(tk_open_mem(80, 25));             /* a PC has them from the start */
    CHECK_STR(label(CMD_TEXT_ITALIC, KC_EDIT), "Ctrl+I");
    CHECK_STR(label(CMD_TEXT_PLAIN, KC_EDIT), "Ctrl+Space");
    /* A new item is the same key in the four programs, and Ins. */
    CHECK_STR(label(CMD_NOTES_NEW, KC_NOTES), "Ctrl+N");
    CHECK_STR(label(CMD_CARDS_ADD, KC_CARDS), "Ctrl+N");
    CHECK_STR(label(CMD_CAL_NEW, KC_CAL), "Ctrl+N");
    CHECK_STR(label(CMD_PLAN_NEW, KC_PLAN), "Ctrl+N");
    CHECK_EQ(tui_key_cmd(KC_NOTES, SK_INS), CMD_NOTES_NEW);
    CHECK_EQ(tui_key_cmd(KC_CARDS, SK_INS), CMD_CARDS_ADD);
    CHECK_EQ(tui_key_cmd(KC_CAL, SK_INS), CMD_CAL_NEW);
    CHECK_EQ(tui_key_cmd(KC_PLAN, SK_INS), CMD_PLAN_NEW);
    /* A context inside another one: its own keys, then those around it. */
    CHECK_EQ(tui_key_cmd(KC_NOTE, SK_CTRL | 'N'), CMD_NOTES_NEW);
    CHECK_EQ(tui_key_cmd(KC_NOTE, SK_CTRL | 'B'), CMD_TEXT_BOLD);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_CTRL | 'N'), CMD_FILE_NEW);
    CHECK_EQ(tui_key_cmd(KC_SHOW, SK_F1 + 4), CMD_SHOW_PRESENT);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F1 + 4), CMD_EDIT_GOTO);
#ifdef GUS_FULL
    /* F11 is one thing everywhere. */
    CHECK_EQ(tui_key_cmd(KC_CALC, SK_F1 + 10), CMD_NOTES_JOURNAL);
    CHECK_EQ(tui_key_cmd(KC_EDIT, SK_F1 + 10), CMD_NOTES_JOURNAL);
#endif
    tk_close();
}

#ifdef GUS_UNIX
static int got(const char *want)
{
    char buf[20];
    i16 n = os_tty_read((u8 *)buf, sizeof buf - 1, 300);

    buf[GUS_MAX(n, 0)] = 0;
    return strcmp(buf, want) == 0;
}

/* The terminal takes what was written. Until then NetBSD counts it as waiting,
 * and closing the line would wait for it. */
static void shows(void)
{
    struct pollfd pf;
    char buf[64];

    pf.fd = ut_user;
    pf.events = POLLIN;
    while (poll(&pf, 1, 200) > 0 && read(ut_user, buf, sizeof buf) > 0)
        continue;
}

/* The line keeps Ctrl+S and Ctrl+Q only where it is told to. */
static void test_flow(void)
{
    int tty, out, in, status, before, during = 1, after, later;
    u32 t;
    pid_t pid;

    CHECK_EQ(ut_open(), GE_OK);
    CHECK_EQ(os_tty_flow(OS_FLOW_ON), 1);
    CHECK(ut_type("a\023\021b"));
    CHECK(got("ab"));
    CHECK_EQ(os_tty_flow(OS_FLOW_OFF), 0);
    CHECK(ut_type("a\023\021b"));
    CHECK(got("a\023\021b"));
    CHECK_EQ(os_tty_flow(OS_FLOW_LINE), 0);     /* this is no real line */
    ut_close();

    /* Output that was held: told once, when it goes on. */
    ut_user = ut_pair(&tty);
    CHECK(ut_user >= 0);
    fflush(stdout);
    in = dup(0);
    out = dup(1);
    dup2(tty, 0);
    dup2(tty, 1);
    close(tty);
    status = os_tty_open();
    (void)os_tty_flow(OS_FLOW_ON);
    (void)os_tty_write((const u8 *)"x", 1);
    shows();
    before = os_tty_stopped();
    (void)ut_type("\023");
    pid = fork();
    if (pid == 0) {
        usleep(1500000L);
        (void)ut_type("\021");
        _exit(0);
    }
    t = os_ticks();
    (void)os_tty_write((const u8 *)"y", 1);
    if (os_ticks() - t < 700) {     /* NetBSD takes it and keeps it */
        (void)os_tty_stopped();
        during = os_tty_stopped();
    }
    if (pid > 0)
        (void)waitpid(pid, NULL, 0);
    shows();
    after = os_tty_stopped();
    later = os_tty_stopped();
    dup2(out, 1);
    close(out);
    CHECK_EQ(status, GE_OK);
    CHECK_EQ(before, 0);
    CHECK_EQ(during, 1);
    CHECK_EQ(after, OS_TTY_RESUMED);
    CHECK_EQ(later, 0);
    os_tty_close();
    dup2(in, 0);
    close(in);
    close(ut_user);
}
#endif

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_menus);
    GT_RUN(test_second);
#ifdef GUS_UNIX
    GT_RUN(test_flow);
#endif
    tk_end();
    return GT_END();
}
