/* t_tui_color.c -- every pair of colours of the themes can be read, and what
 * must be told apart looks different, with colours and without (OWN-12). */
#include "gus.h"
#include "gtest.h"
#include "tui_tt.h"
#include "contrast.h"

static const char *const themes[] = { "blue", "dark", "mono", "plain" };

/* The measure itself: what the owner could not read does not pass. */
static void test_measure(void)
{
    CHECK(!co_ok(SC_PAIR(15, 7)));      /* the OK button as it was */
    CHECK(!co_ok(SC_PAIR(7, 7)));
    CHECK(!co_ok(SC_PAIR(12, 1)));
    CHECK(!co_ok(SC_PAIR(11, 1)));
    CHECK(!co_ok(SC_PAIR(8, 4)));
    CHECK(co_ok(SC_PAIR(0, 7)));
    CHECK(co_ok(SC_PAIR(15, 1)));
    CHECK(co_ok(SC_PAIR(14, 1)));
}

static void test_roles(void)
{
    u16 t;
    int r;

    for (t = 0; t < GUS_COUNT(themes); t++) {
        CHECK_EQ(tui_theme_set(themes[t]), GE_OK);
        /* The desktop is painted with blanks. */
        for (r = 0; r < TR_COUNT; r++)
            if (r != TR_DESKTOP)
                CHECK(co_check("role", r, SCR_ATTR_COLOR(tui_attr(r))));
    }
}

static void test_text(void)
{
    u16 t;
    int f;

    for (t = 0; t < GUS_COUNT(themes); t++) {
        tui_theme_set(themes[t]);
        for (f = 0; f < TUI_TA_TAG * 2; f++)
            CHECK(co_check("text", f, SCR_ATTR_COLOR(tui_text_attr(f))));
    }
}

/* Both with the colours and with the flags of a terminal without them. */
static void test_apart(void)
{
    static const u8 pairs[][2] = {
        { TR_MENUBAR, TR_MENUBAR_SEL }, { TR_MENU, TR_MENU_SEL },
        { TR_BUTTON, TR_BUTTON_FOCUS }, { TR_BUTTON, TR_BUTTON_DEFAULT },
        { TR_BUTTON_FOCUS, TR_BUTTON_DEFAULT }, { TR_LIST, TR_LIST_SEL },
        { TR_LIST, TR_LIST_SEL_BLUR }, { TR_LIST_SEL, TR_LIST_SEL_BLUR },
        { TR_TITLE, TR_TITLE_ACTIVE }, { TR_TEXT, TR_TEXT_SEL },
        { TR_TEXT, TR_TEXT_MARK }, { TR_TEXT, TR_TEXT_NOTE },
        { TR_TEXT, TR_TEXT_INS }, { TR_TEXT, TR_TEXT_DEL },
        { TR_TEXT_INS, TR_TEXT_DEL }, { TR_TEXT, TR_TEXT_HEAD },
        { TR_TEXT, TR_TEXT_TAG }, { TR_TEXT_HEAD, TR_TEXT_TAG },
        { TR_HELP, TR_HELP_LINK }, { TR_HELP_LINK, TR_HELP_LINK_SEL }
    };
    ScrAttr a, b;
    u16 t, i;
    u8 c;

    for (t = 0; t < GUS_COUNT(themes); t++) {
        tui_theme_set(themes[t]);
        for (i = 0; i < GUS_COUNT(pairs); i++) {
            a = tui_attr(pairs[i][0]);
            b = tui_attr(pairs[i][1]);
            if (SCR_ATTR_COLOR(a) == SCR_ATTR_COLOR(b) ||
                SCR_ATTR_MONO(a) == SCR_ATTR_MONO(b))
                printf("%s: roles %d and %d\n", themes[t], pairs[i][0],
                       pairs[i][1]);
            CHECK(SCR_ATTR_COLOR(a) != SCR_ATTR_COLOR(b));
            CHECK(SCR_ATTR_MONO(a) != SCR_ATTR_MONO(b));
        }
        if (t >= 2)
            continue;
        /* A tag is not the selection, also where that turns colours round. */
        c = SCR_ATTR_COLOR(tui_attr(TR_TEXT_TAG));
        CHECK(c != SCR_ATTR_COLOR(tui_attr(TR_TEXT_SEL)));
        c = (u8)((c & 7) << 4 | (c >> 4 & 7));
        CHECK(c != SCR_ATTR_COLOR(tui_attr(TR_TEXT_SEL)));
        CHECK(c != SCR_ATTR_COLOR(tui_attr(TR_TEXT)));
    }
}

/* Underlined is not italic in the colours, nor in bold (UX2-036); on a serial
 * terminal that can underline in colour it is a line as well. */
static void test_under(void)
{
    u16 t;
    int b;
    u8 under, italic;

    for (t = 0; t < 2; t++) {
        tui_theme_set(themes[t]);
        for (b = 0; b <= TUI_TA_BOLD; b += TUI_TA_BOLD) {
            under = SCR_ATTR_COLOR(tui_text_attr(TUI_TA_UNDER | b));
            italic = SCR_ATTR_COLOR(tui_text_attr(TUI_TA_ITALIC | b));
            CHECK(under != italic);
            CHECK(under != SCR_ATTR_COLOR(tui_text_attr(b)));
            CHECK(italic != SCR_ATTR_COLOR(tui_text_attr(b)));
            CHECK(!(under & SC_UNDER));
        }
    }
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    CHECK(tk_open_mem(80, 25));
    GT_RUN(test_measure);
    GT_RUN(test_roles);
    GT_RUN(test_text);
    GT_RUN(test_apart);
    GT_RUN(test_under);
    tk_close();
    tk_end();
    return GT_END();
}
