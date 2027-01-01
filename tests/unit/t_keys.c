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
#include <termios.h>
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
/* Nothing here depends on how fast this machine is: this only ends a test that
 * waits for what does not come. */
#define GUARD_MS 30000

/* 1 if fd has something to read within that time. */
static int comes(int fd, int ms)
{
    struct pollfd pf;

    pf.fd = fd;
    pf.events = POLLIN;
    pf.revents = 0;
    return poll(&pf, 1, ms) > 0;
}

/* Ctrl+S and Ctrl+Q of flow control may come alone: that is no timeout. */
static int got(const char *want)
{
    const size_t all = strlen(want);
    char buf[20];
    size_t n = 0;
    i16 r;

    while (n < all) {
        r = os_tty_read((u8 *)buf + n, (u16)(sizeof buf - n), GUARD_MS);
        if (r < 0 || (r == 0 && !comes(0, GUARD_MS)))
            return 0;
        n += (size_t)r;
    }
    return n == all && memcmp(buf, want, all) == 0;
}

/* The user types, and it has come to the other side when this returns. */
static int types(const char *s)
{
    return ut_type(s) && comes(0, GUARD_MS);
}

/* A process that is the terminal: the line is stopped, so it must get nothing.
 * Then it sends a key and XON, and must get n bytes. Its status is 0 if so. */
static pid_t terminal(int n)
{
    char buf[256];
    pid_t pid;
    ssize_t r;

    pid = fork();
    if (pid != 0)
        return pid;
    if (comes(ut_user, 200))
        _exit(1);
    if (!ut_type("k\021"))
        _exit(2);
    while (n > 0) {
        if (!comes(ut_user, GUARD_MS) || (r = read(ut_user, buf, sizeof buf)) <= 0)
            _exit(3);
        n -= (int)r;
    }
    _exit(n == 0 ? 0 : 4);
}

static int status_of(pid_t pid)
{
    int st = -1;

    if (pid <= 0 || waitpid(pid, &st, 0) != pid)
        return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1000 + WTERMSIG(st);
}

/* This process has the terminal on both descriptors: what the test says has to
 * wait until line_close(). */
static int line_in, line_out;

static int line_open(void)
{
    int tty;

    fflush(stdout);
    ut_user = ut_pair(&tty);
    if (ut_user < 0)
        return GE_IO;
    line_in = dup(0);
    line_out = dup(1);
    dup2(tty, 0);
    dup2(tty, 1);
    close(tty);
    return GE_OK;
}

static void line_close(void)
{
    os_tty_close();
    dup2(line_in, 0);
    dup2(line_out, 1);
    close(line_in);
    close(line_out);
    close(ut_user);
    ut_user = -1;
}

/* Where the line has flow control Ctrl+S and Ctrl+Q are no keys. */
static void test_flow_keys(void)
{
    CHECK_EQ(ut_open(), GE_OK);
    CHECK_EQ(os_tty_flow(OS_FLOW_ON), 1);
    CHECK(ut_type("a\023\021b"));
    CHECK(got("ab"));
    CHECK_EQ(os_tty_flow(OS_FLOW_OFF), 0);
    CHECK(ut_type("a\023\021b"));
    CHECK(got("a\023\021b"));
    CHECK_EQ(os_tty_stopped(), 0);
    CHECK_EQ(os_tty_flow(OS_FLOW_LINE), 0);     /* this is no real line */
    ut_close();
}

/* They stop the output and start it again. Who stopped it for a second or more
 * is told so, once. */
static void test_flow(void)
{
    static u8 text[3000];
    int open, before, off, during, still, on, after, later, one, many, keys;
    int briefly, off2;
    u32 t, took;
    u8 c[4];

    memset(text, 'x', sizeof text);
    open = line_open();
    if (open == GE_OK)
        open = os_tty_open();
    (void)os_tty_flow(OS_FLOW_ON);
    before = os_tty_stopped();
    off = types("\023") ? os_tty_read(c, sizeof c, GUARD_MS) : -1;
    during = os_tty_stopped();
    for (t = os_ticks(); os_ticks() - t < 1100; )
        os_sleep(50);
    still = os_tty_stopped();
    on = types("\021") ? os_tty_read(c, sizeof c, GUARD_MS) : -1;
    after = os_tty_stopped();
    later = os_tty_stopped();

    /* As a terminal does whose buffer is full. */
    t = os_ticks();
    off2 = types("\023") && os_tty_read(c, sizeof c, GUARD_MS) == 0 &&
        os_tty_stopped() == 1 && types("\021") &&
        os_tty_read(c, sizeof c, GUARD_MS) == 0;
    briefly = os_tty_stopped();
    took = os_ticks() - t;

    /* What is written meanwhile waits: one byte when it is known, and much
     * when the XOFF has come but was not read yet. */
    one = many = keys = -1;
    if (types("\023") && os_tty_read(c, sizeof c, GUARD_MS) == 0) {
        pid_t pid = terminal(1);

        (void)os_tty_write(text, 1);
        one = status_of(pid);
        keys = got("k");
    }
    if (types("\023")) {
        pid_t pid = terminal((int)sizeof text);

        (void)os_tty_write(text, sizeof text);
        many = status_of(pid);
        keys = keys && got("k");
    }
    line_close();
    CHECK_EQ(open, GE_OK);
    CHECK_EQ(before, 0);
    CHECK_EQ(off, 0);
    CHECK_EQ(during, 1);
    CHECK_EQ(still, 1);
    CHECK_EQ(on, 0);
    CHECK_EQ(after, OS_TTY_RESUMED);
    CHECK_EQ(later, 0);
    CHECK_EQ(off2, 1);
    if (took < 1000)
        CHECK_EQ(briefly, 0);
    CHECK_EQ(one, 0);
    CHECK_EQ(many, 0);
    CHECK_EQ(keys, 1);
}

/* A program that is closed or killed leaves the line as it was, and going. */
static void test_flow_end(void)
{
    struct termios was, now;
    int how, open, same, goes, st;
    u8 c[4];
    pid_t pid;

    for (how = 0; how < 2; how++) {
        memset(&was, 0, sizeof was);
        memset(&now, 0, sizeof now);
        open = line_open();
        (void)tcgetattr(0, &was);
        pid = open == GE_OK ? fork() : -1;
        if (pid == 0) {
            if (os_tty_open() != GE_OK)
                _exit(1);
            (void)os_tty_flow(OS_FLOW_ON);
            if (!types("\023") || os_tty_read(c, sizeof c, GUARD_MS) != 0 ||
                os_tty_stopped() != 1)
                _exit(2);
            if (how == 0)
                raise(SIGTERM);
            os_tty_close();
            _exit(0);
        }
        st = status_of(pid);
        (void)tcgetattr(0, &now);
        /* PENDIN is NetBSD's own note that lines are edited again. */
        same = was.c_iflag == now.c_iflag && was.c_oflag == now.c_oflag &&
            (was.c_lflag | PENDIN) == (now.c_lflag | PENDIN);
        /* If the line were stopped this would not come. */
        goes = write(1, "x", 1) == 1 && comes(ut_user, GUARD_MS) &&
            read(ut_user, c, sizeof c) > 0;
        line_close();
        CHECK_EQ(open, GE_OK);
        CHECK_EQ(st, how == 0 ? 1000 + SIGTERM : 0);
        CHECK_EQ(same, 1);
        CHECK_EQ(goes, 1);
    }
}
#endif

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_menus);
    GT_RUN(test_second);
#ifdef GUS_UNIX
    GT_RUN(test_flow_keys);
    GT_RUN(test_flow);
    GT_RUN(test_flow_end);
#endif
    tk_end();
    return GT_END();
}
