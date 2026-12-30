/* t_vterm.c -- the virtual terminal on its own. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "gtest.h"

static VTerm vt;

static void feed(const char *s)
{
    vterm_feed(&vt, (const u8 *)s, (u16)strlen(s));
}

static void fresh(void)
{
    vterm_free(&vt);
    CHECK_EQ(vterm_init(&vt, 10, 5), GE_OK);
}

/* Checks a row, trailing blanks left out of `want`. */
static void row(int y, const char *want)
{
    char buf[11];
    int n = 10;

    vterm_row_text(&vt, y, buf);
    CHECK_EQ(strlen(buf), 10);
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    buf[n] = '\0';
    CHECK_STR(buf, want);
}

static void at(int x, int y)
{
    CHECK_EQ(vt.cx, x);
    CHECK_EQ(vt.cy, y);
}

static void test_moves(void)
{
    fresh();
    feed("ab\r\ncd");
    row(0, "ab");
    row(1, "cd");
    at(2, 1);
    feed("\033[3;4Hx\bY");
    row(2, "   Y");
    feed("\033[H\033[2B\033[3C");
    at(3, 2);
    feed("\033[A\033[2D");
    at(1, 1);
    feed("\033[99;99H");
    at(9, 4);
    feed("\033[99A\033[99D");
    at(0, 0);
    feed("\033[;5H");
    at(4, 0);
    feed("\033[2H");
    at(0, 1);
    feed("\033D");
    at(0, 2);
    feed("xy\033E");
    at(0, 3);
    feed("\033M");
    at(0, 2);
    CHECK_EQ(vt.unknown, 0);
    CHECK(vt.bytes > 50);
}

static void test_wrap(void)
{
    fresh();
    feed("0123456789");
    at(9, 0);
    CHECK_EQ(vt.wrap_pending, 1);
    feed("a");
    at(1, 1);
    feed("\033[5;10HZ");         /* bottom right: no scroll yet */
    row(0, "0123456789");
    feed("!");                  /* now it does */
    row(0, "a");
    row(3, "         Z");
    row(4, "!");
    feed("\033[?7l\033[1;9Habcd");
    row(0, "a       ad");
    at(9, 0);
    feed("\r");
    at(0, 0);
}

static void test_scroll(void)
{
    fresh();
    feed("A\r\nB\r\nC\r\nD\r\nE");
    feed("\033[2;4r");
    at(0, 0);
    feed("\033[4H\n");
    row(0, "A");
    row(1, "C");
    row(2, "D");
    row(3, "");
    row(4, "E");
    feed("\033[2H\033M\033M");
    row(1, "");
    row(2, "");
    row(3, "C");
    row(4, "E");
    feed("\033[5H\n");           /* below the region: no scroll */
    at(0, 4);
    row(4, "E");
    feed("\033[r\033[4H\033[L");
    row(3, "");
    row(4, "C");
    feed("\033[H\033[2M");
    row(0, "");
    row(1, "");
    row(2, "C");
    CHECK_EQ(vt.unknown, 0);
}

static void test_edit(void)
{
    fresh();
    feed("abcdefghij\033[3G");   /* CHA is not supported */
    CHECK_EQ(vt.unknown, 1);
    feed("\033[1;3H\033[2@");
    row(0, "ab  cdefgh");
    feed("\033[3P");
    row(0, "abdefgh");
    feed("\033[4hXY\033[4l");
    row(0, "abXYdefgh");
    feed("\033[K");
    row(0, "abXY");
    feed("\033[1;2H\033[1K");
    row(0, "  XY");
    feed("\033[2;1Hsecond\033[3;1Hthird\033[2;3H\033[J");
    row(0, "  XY");
    row(1, "se");
    row(2, "");
    feed("\033[1J");
    row(0, "");
    feed("z\033[2J");
    row(1, "");
    at(3, 1);
}

static void test_rendition(void)
{
    const ScrCell *c;

    fresh();
    feed("\033[1;4;7mA\033[24mB\033[mC\033[5mD\033[;31;44mE\033[92mF"
         "\033[39;49mG");
    c = vterm_cell(&vt, 0, 0);
    CHECK(c->ch == 'A' && c->mono == (SCR_BOLD | SCR_UNDER | SCR_REVERSE) &&
          c->color == 0x07);
    CHECK_EQ(c[1].mono, SCR_BOLD | SCR_REVERSE);
    CHECK_EQ(c[2].mono, 0);
    CHECK_EQ(c[3].mono, SCR_BLINK);
    CHECK_EQ(c[4].mono, 0);
    CHECK_EQ(c[4].color, SC_PAIR(SC_RED, SC_BLUE));
    CHECK_EQ(c[5].color, SC_PAIR(SC_LGREEN, SC_BLUE));
    CHECK_EQ(c[6].color, 0x07);
    feed("\033[44m\033[K");      /* erases in the current colour */
    CHECK_EQ(c[9].color, SC_PAIR(SC_LGRAY, SC_BLUE));
}

static void test_charsets(void)
{
    fresh();
    feed("\033)0\016lqkxA_\017lq\033(0m\033(Bm");
    CHECK_EQ(vterm_cell(&vt, 0, 0)->ch, SG_ULCORNER);
    CHECK_EQ(vterm_cell(&vt, 1, 0)->ch, SG_HLINE);
    CHECK_EQ(vterm_cell(&vt, 2, 0)->ch, SG_URCORNER);
    CHECK_EQ(vterm_cell(&vt, 8, 0)->ch, SG_LLCORNER);
    row(0, "+-+|A lq+m");
}

static void test_modes(void)
{
    fresh();
    feed("\033[?25l\033[?1h\033=\033>\033[?1002;1006h\033[?1049h\007");
    CHECK_EQ(vt.cursor_on, 0);
    CHECK_EQ(vt.unknown, 0);
    feed("\033[?25h");
    CHECK_EQ(vt.cursor_on, 1);
}

/* Erasing and repeating characters. */
static void test_counted(void)
{
    fresh();
    feed("0123456789\033[1;4H\033[3X");
    row(0, "012   6789");
    at(3, 0);
    feed("\033[1;9H\033[99X");
    row(0, "012   67");
    feed("\033[2;1Hab\033[3b!");
    row(1, "abbbb!");
    feed("\033)0\033[3;1H\016q\033[b\017");  /* as it looks, not its code */
    CHECK_EQ(vterm_cell(&vt, 0, 2)->ch, SG_HLINE);
    CHECK_EQ(vterm_cell(&vt, 1, 2)->ch, SG_HLINE);
    CHECK_EQ(vt.unknown, 0);
    feed("\033[4;1Hx\033[m\033[2b");           /* not right after it */
    row(3, "x");
    CHECK_EQ(vt.unknown, 1);
}

/* What a type lacks changes nothing and is counted. */
static void lacks(const char *type, const char *seq)
{
    VTerm was;
    char a[11], b[11];
    int y;

    fresh();
    vterm_type(&vt, type);
    feed("one\r\ntwo\r\nthree\033[2;2H");
    CHECK_EQ(vt.unknown, 0);
    was = vt;
    vterm_row_text(&vt, 1, a);
    feed(seq);
    CHECK_EQ(vt.unknown, 1);
    vterm_row_text(&vt, 1, b);
    CHECK_STR(a, b);
    for (y = 0; y < 5; y++)
        CHECK_EQ(vterm_cell(&vt, 0, y)->ch, "ott  "[y]);
    CHECK(vt.cx == was.cx && vt.cy == was.cy && vt.top == 0 && vt.bot == 4);
}

static void test_types(void)
{
    static const char *const seqs[] = {
        /* DECSTBM, RI; DL, IL, DCH; with a number; ICH; ECH; colour; IRM */
        "\033[2;3r", "\033M", "\033[M", "\033[L", "\033[P", "\033[2P",
        "\033[@", "\033[X", "\033[31m", "\033[4h"
    };
    static const struct {
        const char *type, *not;         /* 'x' where it lacks one of them */
    } t[] = {
        { "vt100", "  xxxxxxxx" }, { "vt102", "     xxxx " },
        { "vt220", "        x " }, { "ansi", "xx        " },
        { "xterm", "          " }, { "linear", "xxxxxxxxxx" }
    };
    u16 i, k;

    for (i = 0; i < GUS_COUNT(t); i++)
        for (k = 0; k < GUS_COUNT(seqs); k++)
            if (t[i].not[k] == 'x') {
                lacks(t[i].type, seqs[k]);
            } else {
                fresh();
                vterm_type(&vt, t[i].type);
                feed(seqs[k]);
                CHECK_EQ(vt.unknown, 0);
            }
}

static void test_garbage(void)
{
    u32 seed = 99;
    u8 b;
    int i;

    fresh();
    feed("\033[5 qok");
    CHECK_EQ(vt.unknown, 1);
    row(0, "ok");
    feed("\033[4;2r\033[1;2;3;4;5;6;7;8;9;10m\033Q\033[?5n\033[");
    feed("\033[mfine");
    row(0, "okfine");
    CHECK(vt.unknown >= 5);
    for (i = 0; i < 4000; i++) {
        seed = seed * 1103515245UL + 12345;
        b = (u8)(seed >> 16);
        if ((seed >> 24) % 5 == 0)
            b = 27;
        else if ((seed >> 24) % 5 == 1)
            b = '[';
        vterm_feed(&vt, &b, 1);
        if (vt.cx >= 10 || vt.cy >= 5 || vt.bot >= 5 || vt.top >= vt.bot)
            break;
    }
    CHECK_EQ(i, 4000);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(64000UL, 30000UL, 0), GE_OK);
    CHECK_EQ(vterm_init(&vt, 0, 5), GE_RANGE);
    CHECK_EQ(vterm_init(&vt, 255, 255), GE_TOOBIG);
    GT_RUN(test_moves);
    GT_RUN(test_wrap);
    GT_RUN(test_scroll);
    GT_RUN(test_edit);
    GT_RUN(test_rendition);
    GT_RUN(test_charsets);
    GT_RUN(test_modes);
    GT_RUN(test_counted);
    GT_RUN(test_types);
    GT_RUN(test_garbage);
    vterm_free(&vt);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
