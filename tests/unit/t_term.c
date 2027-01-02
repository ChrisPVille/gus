/* t_term.c -- Term on a test screen: the window, looking back, the list of
 * connections, capture and sending text; on Unix with a command of this machine
 * as the other side. Modems and files over a line: tools/rig/term.py. */
#include "user_tty.h"
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "term_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &term_module, &last_module
};

static void take(const char *s)
{
    tm_take((const u8 *)s, (u16)strlen(s));
}

static void begin(void)
{
    CHECK_EQ(app_module_use(&term_module), GE_OK);
    CHECK_EQ(tm_show_window(), GE_OK);
    tk_drain();
}

static void end(void)
{
    if (tm != NULL) {
        tm_disconnect();
        tm->online = TM_OFF;
        CHECK(tui_win_close(tm->win));
    }
    tk_close();
    app_reset();
}

/* Does what the loop does for ms, or until the screen shows the text. */
static int wait_for(const char *text, u32 ms)
{
    const u32 t0 = os_ticks();

    while (os_ticks() - t0 < ms) {
        tui_step(20);
        if (text != NULL && dt_sees(text))
            return 1;
    }
    return text == NULL;
}

/* ================= tests ================= */

static void test_paint(void)
{
    const ScrCell *c;
    int i;
    char s[20];

    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    begin();
    CHECK_EQ(tm->emu.rows, 24);
    take("\033[2J\033[1;1Hfirst\033[24;1Hlast \033[7mline\033[m\033[5;3H"
         "\033(0lqqk\033(B");
    tm_show();
    tui_update();
    CHECK(dt_sees("first"));
    /* The window has 21 lines of the 24: the cursor's is one of them. */
    CHECK(!dt_sees("last line"));
    take("\033[24;11H");
    tm_show();
    tui_update();
    CHECK(dt_sees("last line"));
    CHECK(!dt_sees("first"));
    c = scr_cell(5, dt_find("last line"));
    CHECK(c->mono & SCR_REVERSE);
    /* Text that pours in moves the screen, and only new lines are sent. */
    take("\r\n");
    tm_show();
    tui_update();
    dt_start();
    take("one more\r\n");
    tm_show();
    tui_update();
    CHECK(dt_sees("one more"));
    dt_bytes("one more line", 60);
    for (i = 0; i < 100; i++) {
        gus_fmt(s, sizeof s, "line %d\r\n", i);
        take(s);
    }
    tm_show();
    tui_update();
    CHECK(dt_sees("line 99"));
    CHECK(tk_consistent());
    CHECK(vterm_matches_screen(&tt_vt));
    end();
}

static void gold_choose(void)
{
    dt_gold("tm_list_vt100");
}

static void gold_form(void)
{
    dt_gold("tm_form_vt100");
}

static int first_line(const char *line)
{
    return strcmp(line, "/dev/tty01") == 0 || strcmp(line, "COM1") == 0;
}

static int third_line(const char *line)
{
    return strcmp(line, "COM3") == 0;
}

static int no_line(const char *line)
{
    (void)line;
    return 0;
}

static void see_own(void)
{
    if (os_names_83())
        return;                         /* DOS runs nothing beside GUS */
    CHECK(dt_sees("This machine"));
    CHECK(!dt_sees("Serial line") && !dt_sees("Old box"));
    CHECK(dt_sees("3 connections are not shown: this computer does not "
                  "have their lines"));
}

/* Lines that this computer does not have stay in the file (UX-100). */
static void test_hidden(void)
{
    static const Step steps[] = {
        { 0, NULL, see_own }, { 0, "\r", 0 }
    };
    TmConn c;
    TmList *l;

    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    begin();
    tm_line_there = no_line;
    if (!os_names_83()) {
        SCRIPT(steps);
        CHECK_EQ(tm_choose(&c), 1);
        CHECK_STR(c.line, "!");
    }
    l = tm_list_load();
    CHECK(l != NULL && l->n == (u16)(os_names_83() ? 3 : 4));
    mem_pfree(l);
    tm_line_there = NULL;
    end();
}

/* The list is made, one is added and found again. */
static void test_list(void)
{
    static const Step steps[] = {
        { 0, NULL, gold_choose }, { 0, "\tn", 0 }, { 0, NULL, gold_form },
        { 0, "Old box", 0 }, { 0, "\tCOM3", 0 }, { 0, "\r", 0 },
        { 0, "\th", 0 }, { 0, "\r", 0 }, { 0, "\033", 0 }
    };
    char path[GUS_PATH_MAX];
    TmConn c;
    TmList *l;

    app_config_path(path, sizeof path, "term.ini");
    os_remove(path);
    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    begin();
    tm_line_there = first_line;         /* the modem is not shown */
    SCRIPT(steps);
    CHECK_EQ(tm_choose(&c), 0);
    tm_line_there = NULL;
    CHECK_EQ(tm_find("old BOX", &c), GE_OK);
    CHECK_STR(c.line, "COM3");
    CHECK_EQ(c.set.baud, 9600);
    CHECK_EQ(c.set.bits, 8);
    CHECK_EQ(c.set.flow, OS_SER_XON);
    CHECK_EQ(tm_find("nobody", &c), GE_NOTFOUND);
    CHECK_EQ(tm_find(NULL, &c), GE_OK);         /* the modem */
    CHECK(c.modem);
    CHECK_STR(c.init, "ATZ");
    /* A modem of one's own goes before the ready-made one if that one's
     * line is not there. */
    l = tm_list_load();
    CHECK(l != NULL && gus_stricmp(l->c[l->n - 1].name, "Old box") == 0);
    l->c[l->n - 1].modem = 1;
    CHECK_EQ(tm_list_save(l), GE_OK);
    mem_pfree(l);
    tm_line_there = third_line;
    CHECK_EQ(tm_find(NULL, &c), GE_OK);
    CHECK_STR(c.name, "Old box");
    tm_line_there = no_line;
    CHECK_EQ(tm_find(NULL, &c), GE_OK);
    CHECK_STR(c.init, "ATZ");
    tm_line_there = NULL;
    end();
}

static void test_ini(void)
{
    static const char text[] =
        "[A]\nline=COM1\nspeed=2400\nform=7E1\nflow=rts\nback=8\necho=1\n"
        "[B]\nline=!cu -l x=y\nodd=1\nform=8N2\nflow=none\n";
    char path[GUS_PATH_MAX];
    TmConn c;
    TmList *l;
    OsFile f;
    int k;

    app_config_path(path, sizeof path, "term.ini");
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, text, sizeof text - 1);
    os_close(f);
    for (k = 0; k < 2; k++) {
        CHECK_EQ(tm_find("A", &c), GE_OK);
        CHECK_EQ(c.set.baud, 2400);
        CHECK_EQ(c.set.bits, 7);
        CHECK_EQ(c.set.parity, 'E');
        CHECK_EQ(c.set.flow, OS_SER_RTS);
        CHECK_EQ(c.back, 8);
        CHECK(c.echo);
        CHECK_EQ(tm_find("B", &c), GE_OK);
        CHECK_STR(c.line, "!cu -l x=y");
        CHECK_EQ(c.set.stop, 2);
        CHECK_EQ(c.set.flow, 0);
        l = tm_list_load();                 /* and as Term writes it */
        CHECK_EQ(tm_list_save(l), GE_OK);
        mem_pfree(l);
    }
    os_remove(path);
    app_reset();
}

static void test_back(void)
{
    static const Step up[] = { { SK_SHIFT | SK_PGUP, NULL, 0 } };
    static const Step more[] = { { SK_HOME, NULL, 0 } };
    static const Step go[] = { { 'x', NULL, 0 } };
    ScrCell row[80];
    char s[60];
    int i;
    u16 n;

    CHECK(tk_open_mem(80, 25));
    begin();
    for (i = 0; i < 300; i++) {
        gus_fmt(s, sizeof s, "\033[%dmline\033[m %d of many\r\n", i % 8, i);
        take(s);
    }
    tm_show();
    CHECK_EQ(tm->back.total, 300 - 23);
    tm_back_get(&tm->back, 7, row, 80);
    CHECK_EQ(row[0].ch, 'l');
    CHECK_EQ(row[0].mono, SCR_REVERSE);
    CHECK_EQ(row[5].ch, '7');
    CHECK_EQ(row[5].mono, 0);
    CHECK_EQ(row[79].ch, ' ');
    RUN(up);
    CHECK(dt_sees("line 270"));
    CHECK(!dt_sees("line 299"));
    /* What comes now does not move what is being read. */
    take("new\r\nnew\r\n");
    tm_show();
    tui_update();
    CHECK(dt_sees("line 270"));
    CHECK(!dt_sees("new"));
    RUN(more);
    CHECK(dt_sees("line 0 of"));
    RUN(go);
    CHECK(dt_sees("line 299"));
    CHECK(dt_sees("new"));
    /* Full: the oldest lines go. */
    for (i = 0; i < 12000; i++) {
        gus_fmt(s, sizeof s, "row %d\r\n", i);
        take(s);
    }
    n = tm->back.total;
    CHECK(n > 1500);
    CHECK(n < 12000);
    tm_back_get(&tm->back, 0, row, 80);
    for (i = 0; i < 9; i++)
        s[i] = (char)row[i].ch;
    s[9] = 0;
    CHECK(strncmp(s, "row ", 4) == 0);
    {
        i32 v = 0;

        gus_atoi(s + 4, &v);
        CHECK_EQ(v, 12000 - 23 - (i32)n);
    }
    end();
}

static int has(const char *path, const char *text)
{
    static char buf[2001];
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, buf, 2000);

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return gus_strstr(buf, text, 0) != NULL;
}

static void test_capture(void)
{
    static const Step steps[] = {
        { 0, "LOG.TXT", 0 }, { 0, "\r", 0 }
    };

    os_remove("LOG.TXT");
    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    begin();
    SCRIPT(steps);
    tm_log_begin();
    CHECK(tm->log >= 0);
    take("a \033[1mbold\033[0m word\033]0;title\007\r\nnext");
    tm_log_end();
    CHECK_EQ(tm->log, -1);
    CHECK(has("LOG.TXT", "a bold word"));
    CHECK(has("LOG.TXT", "next"));
    CHECK(!has("LOG.TXT", "title"));
    CHECK(!has("LOG.TXT", "\033"));
    os_remove("LOG.TXT");
    end();
}

/* What a modem would get. */
static void test_numbers(void)
{
    char b[20];

    CHECK_EQ(tm_number("+44 (20) 7946-0001 ext. 5", b, sizeof b), 13);
    CHECK_STR(b, "+442079460001");
    CHECK_EQ(tm_number("0,555#2", b, sizeof b), 7);
    CHECK_EQ(tm_number("unknown", b, sizeof b), 0);
    CHECK(tm_modem_final("CONNECT 9600"));
    CHECK(tm_modem_final("NO DIALTONE"));
    CHECK(!tm_modem_final("ATZ"));
    CHECK(!tm_modem_final("RING"));
}

/* A command of this machine is the other side. */
static void test_line(void)
{
    static const Step keys[] = { { 0, "echo sum $((40+2))\r", 0 } };
    static const Step menu[] = {
        { 0, "\033OP", 0 }, { 0, "\033", 0 }
    };
    TmConn c;

    CHECK(tk_open_tty("vt100", 80, 24, 9600));
    begin();
    tm_conn_default(&c);
    gus_strlcpy(c.name, "me", sizeof c.name);
    gus_strlcpy(c.line, "!stty size; PS1='ready> ' sh -i", sizeof c.line);
#ifdef GUS_UNIX
    CHECK_EQ(tm_connect(&c, 0), GE_OK);
    CHECK(wait_for("21 80", 30000));
    /* That was the size: it knows the window. */
    RUN(keys);
    CHECK(wait_for("sum 42", 30000));
    /* The menu key stays here, and its menu can be left. */
    RUN(menu);
    CHECK(tm->online == TM_ON);
    /* All of the screen. */
    CHECK_EQ(tm_full(1), GE_OK);
    CHECK_EQ(tm->emu.rows, 24);
    CHECK(wait_for("sum 42", 30000));
    CHECK_EQ(tm_full(0), GE_OK);
    CHECK_EQ(tm->emu.rows, 21);
    tm_send((const u8 *)"exit\r", 5);
    CHECK(wait_for("has ended", 30000));
    CHECK_EQ(tm->online, TM_ENDED);
#else
    (void)wait_for;
    (void)keys;
    (void)menu;
#endif
    end();
}

/* ================= how soon ================= */

#ifdef GUS_UNIX
#ifdef GUS_HOST
#define SOON_MS 100
#else
#define SOON_MS 250             /* the shell takes its time, too */
#endif

/* A user who types `keys` whenever the loop is ready to wait, and who has seen
 * enough when the answer is there. */
static const char *keys_left, *answer;
static u32 waited, longest;
static u8 answered;

static i16 patient(u8 *buf, u16 n, u16 ms)
{
    char key[2];
    u32 t;
    i16 r;

    if (*keys_left) {
        key[0] = *keys_left++;
        key[1] = 0;
        CHECK(ut_type(key));
    } else if (!answered && dt_sees(answer)) {
        answered = 1;
        CHECK(ut_type("\025"));         /* Ctrl+U: a key ends the step */
    }
    t = os_ticks();
    r = os_tty_read(buf, n, ms);
    if (!*keys_left && !answered) {
        t = os_ticks() - t;
        waited += t;
        longest = GUS_MAX(longest, t);
    }
    return r;
}

static void type_and_wait(const char *keys, const char *text)
{
    const u32 t0 = os_ticks();

    keys_left = keys;
    answer = text;
    waited = longest = 0;
    answered = 0;
    while (!answered && !tui_quitting() && os_ticks() - t0 < 20000)
        tui_step(0xFFFF);
    CHECK(answered);
}
#endif

/* OWN-19: the line wakes the loop, which otherwise sleeps for a pause in typing
 * (0.3 s) while the answer to a key is on its way, and for much longer then. */
static void test_soon(void)
{
#ifdef GUS_UNIX
    ScrCaps caps;
    TmConn c;
    int i;
    char line[32], want[24];

    CHECK(tk_open_tty("vt100", 80, 24, 0));
    CHECK_EQ(ut_open(), GE_OK);
    begin();
    tm_conn_default(&c);
    gus_strlcpy(c.name, "me", sizeof c.name);
    gus_strlcpy(c.line, "!PS1='ready> ' sh -i", sizeof c.line);
    CHECK_EQ(tm_connect(&c, 0), GE_OK);
    CHECK(tm->wakes);
    CHECK(wait_for("ready>", 30000));
    caps = *scr_caps();
    scr_tty_redirect(tt_sink, patient, &caps);
    type_and_wait("", "ready>");
    for (i = 0; i < 3; i++) {
        gus_fmt(line, sizeof line, "echo $((%d+1))x\r", 100 * i);
        gus_fmt(want, sizeof want, "%dx", 100 * i + 1);
        type_and_wait(line, want);
        CHECK(waited < SOON_MS);
    }
    /* Long after the key, and no look at the line in between. */
    type_and_wait("sleep 2; echo $((6*7))y\r", "42y");
    CHECK(longest > 500);
    CHECK(waited < 2000 + 2 * SOON_MS);
    /* The end of the command is seen as well, and then nothing wakes. */
    type_and_wait("exit\r", "has ended");
    CHECK(waited < 2 * SOON_MS);
    CHECK_EQ(os_tty_read((u8 *)line, sizeof line, 50), 0);
    CHECK(!os_woke());
    ut_close();
#endif
    end();
}

/* What pours in is shown now and then, the beginning and the end at once. */
static void test_due(void)
{
    CHECK(tk_open_mem(80, 25));
    begin();
    CHECK(!tm_show_due(0, 1000));
    take("a");
    tm->dirty_at = 1000;
    CHECK(tm_show_due(1, 1000));
    tm_show();
    take("bcd");
    tm->dirty_at = 1005;
    CHECK(!tm_show_due(3, 1005));
    CHECK(!tm_show_due(3, 1005 + TM_SHOW_MS - 1));
    CHECK(tm_show_due(3, 1005 + TM_SHOW_MS));
    CHECK(tm_show_due(0, 1006));
    CHECK(tm_show_due(5, 1007));        /* after a pause */
    CHECK(!tm_show_due(TM_SLICE, 1008));
    end();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_numbers);
    GT_RUN(test_ini);
    GT_RUN(test_paint);
    GT_RUN(test_list);
    GT_RUN(test_hidden);
    GT_RUN(test_back);
    GT_RUN(test_capture);
    GT_RUN(test_line);
    GT_RUN(test_due);
    GT_RUN(test_soon);
    tk_end();
    return GT_END();
}
