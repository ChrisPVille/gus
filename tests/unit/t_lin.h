/* t_lin.h -- for the tests of linear mode (TK-15): what is written, as a
 * screen reader hears it. Include after tui_tt.h. */
#ifndef T_LIN_H
#define T_LIN_H

static char heard[6000];
static u16 nheard;
static u8 strange;              /* control characters that must not come */

static void hear(const u8 *s, u16 n)
{
    for (; n > 0; n--, s++) {
        if (*s < 32 && *s != '\r' && *s != '\n' && *s != '\b' && *s != '\a')
            strange++;
        if (*s != '\r' && nheard < sizeof heard - 1)
            heard[nheard++] = (char)*s;
    }
    heard[nheard] = 0;
}

/* What was written since the last time is this ("<" for a backspace). */
static void said(const char *want, int line)
{
    char *s;

    tui_update();
    for (s = heard; *s; s++)
        if (*s == '\b')
            *s = '<';
    if (strcmp(heard, want) != 0)
        printf("line %d:\n[%s]\ninstead of\n[%s]\n", line, heard, want);
    CHECK(strcmp(heard, want) == 0);
    nheard = 0;
    heard[0] = 0;
}
#define SAID(want) said(want, __LINE__)

/* Linear mode, with nothing open. */
static void tl_begin(void)
{
    ScrCaps caps;

    scr_tty_caps("vt100", &caps);
    nheard = strange = 0;
    tk_nin = 0;
    tk_wait = 0;
    scr_tty_redirect(hear, tk_source, &caps);
    CHECK_EQ(tui_init(&scr_drv_lin), GE_OK);
    CHECK(tui_linear);
    CHECK_EQ(tui_idle_add(tk_idle, NULL), GE_OK);
}

/* After the last window is gone. */
static void tl_end(void)
{
    tk_close();
    CHECK(!tui_linear);
    CHECK_EQ(strange, 0);
}

/* Forgets what was said. */
static void tl_none(void)
{
    tui_update();
    nheard = 0;
    heard[0] = 0;
}

/* Whether this was among it. */
static int tl_heard(const char *text)
{
    tui_update();
    return strstr(heard, text) != NULL;
}

/* A key, and all the work that follows. */
static void tl_key(u16 key)
{
    tui_key(key);
    tk_drain();
}

static void tl_keys(const char *s)
{
    for (; *s; s++)
        tui_key((u8)*s);
}
/* In main(): not every test uses all of this. */
static void tl_main(void)
{
    (void)said;
    (void)tl_begin;
    (void)tl_end;
    (void)tl_none;
    (void)tl_heard;
    (void)tl_key;
    (void)tl_keys;
}

#endif
