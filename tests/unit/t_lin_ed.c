/* t_lin_ed.c -- the text editor in linear mode (TK-15): what is written while
 * somebody types, moves and deletes, as a screen reader hears it. */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "t_ed.h"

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

static int begin(void)
{
    ScrCaps caps;

    scr_tty_caps("vt100", &caps);
    nheard = strange = 0;
    tk_nin = 0;
    tk_wait = 0;
    scr_tty_redirect(hear, tk_source, &caps);
    CHECK_EQ(tui_init(&scr_drv_lin), GE_OK);
    CHECK(tui_linear);
    return tui_idle_add(tk_idle, NULL) == GE_OK;
}

static void end(void)
{
    tk_close();
    CHECK(!tui_linear);
    CHECK_EQ(strange, 0);
}

static EdView *start(void)
{
    CHECK(begin());
    eh_open("");
    memset(eh, 0, sizeof eh);
    return eh_view(0, 0, 1, 80, 22, 0);
}

static void keys(const char *s)
{
    for (; *s; s++)
        tui_key((u8)*s);
}

static void test_editor(void)
{
    EdView *v = start();
    int i;

    SAID("Window: EDIT\n");
    keys("Dear");
    SAID("Dear");
    keys(" Ada,");
    SAID(" Ada,");
    tui_key(SK_BKSP);
    SAID("< <");
    tui_key(SK_ENTER);
    SAID("\n");
    keys("thanks");
    SAID("thanks");
    tui_key(SK_UP);                         /* the line, then its column */
    SAID("\nDear Ada<<");
    tui_key(SK_RIGHT);
    SAID("d");
    tui_key(SK_CTRL | SK_HOME);
    SAID("<<<<<<<");
    keys("My ");
    SAID("My Dear Ada<<<<<<<<");
    tui_key(SK_END);
    SAID("Dear Ada");
    /* A line that wraps: the word goes on in the next one. */
    for (i = 0; i < 8; i++) {
        keys(" abcdefg");
        SAID(" abcdefg");
    }
    keys(" abcdefg");
    SAID("\nabcdefg");
    /* What is deleted is gone from the line, which is told again. */
    ed_select(v, 3, 8);
    tui_update();
    CHECK(strncmp(heard, "\nMy Dear Ada abcdefg", 20) == 0);
    nheard = 0;
    tui_key(SK_DEL);
    tui_update();
    CHECK(strncmp(heard, "\nMy Ada abcdefg", 15) == 0);
    CHECK(eh_ok());
    eh_close();
    end();
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    eh_unused();
    GT_RUN(test_editor);
    tk_end();
    return GT_END();
}
