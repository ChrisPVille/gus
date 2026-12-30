/* b_term.c -- what Term costs on the CMMC-68: text that pours in, through the
 * terminal and the screen engine, with the output thrown away; and the way
 * through the system from a command on a pseudo-terminal.
 *
 *     make build/cmmc/bench/b_term, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "term_int.h"
#include "scr_int.h"
#include "gusscr.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &term_module, &last_module
};

static u32 sent;

static void sink(const u8 *b, u16 n)
{
    (void)b;
    sent += n;
}

static i16 no_input(u8 *buf, u16 n, u16 ms)
{
    (void)buf;
    (void)n;
    (void)ms;
    return 0;
}

static u8 text[24000];
static u16 ntext;

/* Lines as of a compiler or a listing; or a screen of coloured fields. */
static void make_text(int full_screen)
{
    char s[100];
    u16 i, n;

    ntext = 0;
    for (i = 0; ntext < sizeof text - 100; i++) {
        if (full_screen)
            n = gus_fmt(s, sizeof s, "\033[%d;%dH\033[%dmfield %u\033[m value",
                        i * 7 % 24 + 1, i * 13 % 60 + 1, i % 3 ? 7 : 1, i);
        else
            n = gus_fmt(s, sizeof s,
                        "%u -rw-r--r--  1 root  wheel  %u Dec 29 file%u.c\r\n",
                        i, i * 77U, i);
        memcpy(text + ntext, s, n);
        ntext = (u16)(ntext + n);
    }
}

/* Shows after every `each` bytes. */
static void pour(const char *what, u16 each, u32 baud)
{
    u32 t0 = os_ticks(), t, most = 0, one;
    u16 at, n;

    sent = 0;
    for (at = 0; at < ntext; at = (u16)(at + n)) {
        n = GUS_MIN(each, (u16)(ntext - at));
        t = os_ticks();
        tm_take(text + at, n);
        if (each) {
            tm_show();
            tui_update();
        }
        one = os_ticks() - t;
        most = GUS_MAX(most, one);
    }
    t = os_ticks() - t0;
    printf("%-28s %6lu bytes/s, %3lu%% at %lu bits/s, longest %lu ms, "
           "%lu bytes out\n", what, (unsigned long)(ntext * 1000UL / t),
           (unsigned long)(baud / 10 * t / (ntext * 10UL)),
           (unsigned long)baud, (unsigned long)most, (unsigned long)sent);
}

static void through_pty(void)
{
    TmConn c;
    u32 t0, n = 0;
    i16 r;

    tm_conn_default(&c);
    gus_strlcpy(c.name, "x", sizeof c.name);
    gus_strlcpy(c.line, "!cat BENCH.TXT", sizeof c.line);
    if (tm_connect(&c, 0) != GE_OK)
        return;
    t0 = os_ticks();
    while (tm->online == TM_ON) {
        tui_step(0);
        (void)r;
        n++;
    }
    printf("%-28s %6lu bytes/s, %lu steps\n", "cat on a pty",
           (unsigned long)(ntext * 1000UL / (os_ticks() - t0)),
           (unsigned long)n);
}

int main(int argc, char **argv)
{
    ScrCaps caps;
    OsFile f;

    os_init(argc, argv);
    mem_init(300000UL, 60000UL, 0);
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 9600;
    scr_tty_redirect(sink, no_input, &caps);
    if (tui_init(&scr_drv_tty) != GE_OK || app_module_use(&term_module) ||
        tm_show_window() != GE_OK)
        return 1;
    make_text(0);
    pour("lines, shown every 144 bytes", 144, 9600);
    pour("lines, shown every 288 bytes", 288, 19200);
    pour("lines, shown every 576 bytes", 576, 38400UL);
    f = os_open("BENCH.TXT", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, text, ntext);
    os_close(f);
    make_text(1);
    pour("fields, every 144 bytes", 144, 9600);
    pour("a character at a time", 1, 1200);
    make_text(0);
    through_pty();
    os_remove("BENCH.TXT");
    tui_win_close(tm->win);
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
