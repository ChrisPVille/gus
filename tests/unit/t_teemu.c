/* t_teemu.c -- the terminal of Term: against the virtual terminal of the screen
 * tests, which was written apart from it; with what GUS itself sends; and what
 * only it has. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "teemu.h"
#include "gtest.h"

static TeEmu e;
static VTerm vt;
static char said[64];
static u16 nsaid;
static u16 noff;
static char offtext[TE_COLS + 1];
static char paper[100];
static u16 npaper, ends;

static void feed(const char *s)
{
    te_emu_feed(&e, (const u8 *)s, (u16)strlen(s));
}

static void on_reply(void *ctx, const u8 *s, u16 n)
{
    (void)ctx;
    memcpy(said + nsaid, s, n);
    nsaid = (u16)(nsaid + n);
    said[nsaid] = 0;
}

static void on_off(void *ctx, const ScrCell *row, u16 cols)
{
    u16 i;

    (void)ctx;
    noff++;
    for (i = 0; i < cols; i++)
        offtext[i] = (char)row[i].ch;
    while (i > 0 && offtext[i - 1] == ' ')
        i--;
    offtext[i] = 0;
}

static void on_print(void *ctx, const u8 *s, u16 n)
{
    (void)ctx;
    if (n == 0)
        ends++;
    memcpy(paper + npaper, s, n);
    npaper = (u16)(npaper + n);
    paper[npaper] = 0;
}

static void fresh(int cols, int rows)
{
    te_emu_free(&e);
    CHECK_EQ(te_emu_init(&e, cols, rows), GE_OK);
    e.off = on_off;
    e.reply = on_reply;
    e.print = on_print;
    nsaid = noff = npaper = ends = 0;
}

static const char *text(int y)
{
    static char buf[TE_COLS + 1];
    const ScrCell *c = te_emu_row(&e, y);
    int n;

    for (n = 0; n < e.cols; n++)
        buf[n] = (char)(c[n].ch < 32 ? '+' : c[n].ch);
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    buf[n] = 0;
    return buf;
}

/* ================= against the other one ================= */

static u32 seed = 4711;

static u16 rnd(u16 n)
{
    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

/* One more thing that programs send. Switching the wrap at the margin while it
 * is pending is left out: terminals differ there. */
static u16 make(u8 *s, int cols, int rows)
{
    static const char *const fixed[] = {
        "\r\n", "\n", "\b", "\r", "\033D", "\033M", "\033E", "\033[K",
        "\033[1K", "\033[2K", "\033[J", "\033[1J", "\033[2J", "\033[H",
        "\033(0", "\033(B", "\033)0", "\016", "\017", "\033[4h", "\033[4l",
        "\033[?7l\r", "\033[?7h\r", "\033[m", "\033[1m", "\033[4;7m", "\033[0;1m",
        "\033[r", "\033[P", "\033[@", "\033[?7h\r", "\033(B", "\017", "\033[4l"
    };
    static const char counted[] = "ABCDPX@";
    static const char texts[] = "The quick brown fox qxlkmjtuvwn 0123456789~";
    char *p = (char *)s;
    u16 k = rnd(100), n, i;
    int top;

    if (k < 40) {
        n = (u16)(1 + rnd(30));
        for (i = 0; i < n; i++)
            s[i] = (u8)texts[rnd(sizeof texts - 1)];
        return n;
    }
    if (k < 70)
        return (u16)gus_fmt(p, 20, "%s", fixed[rnd(GUS_COUNT(fixed))]);
    if (k < 80)
        return (u16)gus_fmt(p, 20, "\033[%d;%dH", (int)rnd((u16)(rows + 2)),
                            (int)rnd((u16)(cols + 2)));
    if (k < 90)
        return (u16)gus_fmt(p, 20, "\033[%d%c", (int)rnd(12),
                            counted[rnd(sizeof counted - 1)]);
    if (k < 94) {
        top = 1 + (int)rnd((u16)(rows - 2));
        return (u16)gus_fmt(p, 20, "\033[%d;%dr", top,
                            top + 1 + (int)rnd((u16)(rows - top)));
    }
    if (k < 97)     /* where the cursor stays is told apart */
        return (u16)gus_fmt(p, 24, "\033[%d%c\033[%d;1H", (int)rnd(5),
                            rnd(2) ? 'L' : 'M', 1 + (int)rnd((u16)rows));
    return (u16)gus_fmt(p, 20, "\033[%dm", (int)rnd(2) * 10 + 30 +
                        (int)rnd(8));
}

/* Blanks are the same whatever is remembered about them: they are erased in
 * different ways. */
static int same(void)
{
    const ScrCell *a, *b;
    int x, y;

    for (y = 0; y < e.rows; y++) {
        a = te_emu_row(&e, y);
        b = vterm_cell(&vt, 0, y);
        for (x = 0; x < e.cols; x++, a++, b++)
            if (a->ch != b->ch ||
                (a->ch != ' ' && (a->mono != b->mono || a->color != b->color)))
                return 0;
    }
    return e.cx == vt.cx && e.cy == vt.cy;
}

#ifdef GUS_HOST
#define ROUNDS 60000
#else
#define ROUNDS 1500
#endif

/* The changes that are reported, done to a copy, must give the screen. */
static ScrCell copy[24 * 40];

static void follow(int cols, int rows)
{
    int y, h = e.up_bot - e.up_top + 1, k = (int)GUS_MIN(e.up, (u16)h);

    if (e.up > 0)
        memmove(copy + e.up_top * cols, copy + (e.up_top + k) * cols,
                (u16)((h - k) * cols) * sizeof *copy);
    for (y = 0; y < rows; y++)
        if (e.lo[y] < e.hi[y])
            memcpy(copy + y * cols + e.lo[y], te_emu_row(&e, y) + e.lo[y],
                   (u16)(e.hi[y] - e.lo[y]) * sizeof *copy);
    te_emu_clean(&e);
}

static void test_random(void)
{
    const int cols = 40, rows = 12;
    u8 s[64];
    u16 i, n, k, left;
    int ok = 1, y;

    fresh(cols, rows);
    vterm_free(&vt);
    CHECK_EQ(vterm_init(&vt, cols, rows), GE_OK);
    for (y = 0; y < rows; y++)
        memcpy(copy + y * cols, te_emu_row(&e, y), cols * sizeof *copy);
    te_emu_clean(&e);
    for (i = 0; i < ROUNDS && ok; i++) {
        n = make(s, cols, rows);
        vterm_feed(&vt, s, n);
        for (k = 0; k < n; k = (u16)(k + left)) {   /* in pieces */
            left = (u16)(1 + rnd((u16)(n - k)));
            te_emu_feed(&e, s + k, left);
        }
        ok = same();
        if (rnd(4) == 0) {
            follow(cols, rows);
            for (y = 0; y < rows; y++)
                ok &= memcmp(copy + y * cols, te_emu_row(&e, y),
                             cols * sizeof *copy) == 0;
        }
        if (!ok) {
            s[n] = 0;
            printf("after round %u: <%s>\n", (unsigned)i, (char *)s + 1);
            for (y = 0; y < rows; y++) {
                char b[41];

                vterm_row_text(&vt, y, b);
                printf("%2d|%-40s|%-40s|\n", y, b, text(y));
            }
        }
    }
    CHECK(ok);
    CHECK_EQ(vt.unknown, 0);
    CHECK(noff > 10);
}

/* ================= what GUS sends ================= */

static void to_emu(const u8 *s, u16 n)
{
    te_emu_feed(&e, s, n);
}

static i16 nothing(u8 *buf, u16 n, u16 ms)
{
    (void)buf;
    (void)n;
    (void)ms;
    return 0;
}

/* The screen engine draws windows, moves and scrolls them. */
static void test_gus(void)
{
    static const ScrRect box = { 0, 3, 80, 20 };
    ScrCaps c;
    const ScrCell *a, *b;
    int i, x, y, ok = 1;

    memset(&c, 0, sizeof c);
    c.cols = 80;
    c.rows = 24;
    c.line_draw = c.scroll_region = c.ins_del_char = 1;
    c.seqs = SQ_REGION;
    fresh(80, 24);
    scr_tty_redirect(to_emu, nothing, &c);
    CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
    for (i = 0; i < (int)(ROUNDS / 300) + 5; i++) {
        x = (int)rnd(60);
        y = (int)rnd(18);
        scr_fill(x, y, 18, 5, ' ', SCR_ATTR(0x07, i & 1 ? SCR_REVERSE : 0));
        scr_box(x, y, 18, 5, 0, SCR_ATTR(0x07, SCR_BOLD));
        scr_puts(x + 2, y + 2, "Some words", SCR_ATTR(0x07, i % 16));
        if (i % 3 == 0)
            scr_scroll(3, 20, (int)rnd(5) - 2, SCR_ATTR(0x07, 0));
        if (i % 5 == 0)
            scr_move(&box, (int)rnd(3) - 1, 0, SCR_ATTR(0x07, 0));
        scr_cursor(x, y, 1);
        scr_flush();
        for (y = 0; y < 24 && ok; y++) {
            a = te_emu_row(&e, y);
            b = scr_cell(0, y);
            for (x = 0; x < 80; x++, a++, b++)
                ok &= a->ch == b->ch &&
                      (((a->mono ^ b->mono) & (a->ch == ' ' ?
                        SCR_UNDER | SCR_REVERSE : 15)) == 0);
        }
    }
    CHECK(ok);
    scr_shutdown();
    scr_tty_redirect(NULL, NULL, NULL);
}

/* ================= what only it has ================= */

static void test_tabs(void)
{
    fresh(40, 5);
    feed("a\tb\tc\r\n\033[3g\tz\r\n");
    CHECK_STR(text(0), "a       b       c");
    CHECK_EQ(te_emu_row(&e, 1)[39].ch, 'z');
    feed("\033[1;5H\033H\r\tT");
    CHECK_EQ(te_emu_row(&e, 0)[4].ch, 'T');
    feed("\033[1;5H\033[g\r\tE");
    CHECK_EQ(te_emu_row(&e, 0)[39].ch, 'E');
}

static void test_save(void)
{
    fresh(20, 6);
    feed("\033[2;3H\033[7m\033(0\0337\033[m\033(B\033[5;5Hxx\0338q");
    CHECK_EQ(te_emu_row(&e, 1)[2].ch, SG_HLINE);
    CHECK_EQ(te_emu_row(&e, 1)[2].mono, SCR_REVERSE);
    CHECK_STR(text(4), "    xx");
    /* Origin mode: rows count from the top margin. */
    feed("\033c\033[2;4r\033[?6h\033[1;1Ha\033[9;1Hb\033[?6lc");
    CHECK_STR(text(0), "c");
    CHECK_STR(text(1), "a");
    CHECK_STR(text(3), "b");
    feed("\033#8");
    CHECK_STR(text(5), "EEEEEEEEEEEEEEEEEEEE");
}

static void test_answers(void)
{
    fresh(20, 6);
    feed("\033[c");
    CHECK_STR(said, "\033[?6c");
    nsaid = 0;
    feed("\033[3;7H\033[6n\033[5n");
    CHECK_STR(said, "\033[3;7R\033[0n");
    nsaid = 0;
    feed("\033[>c\033[=c");             /* not for this one */
    CHECK_EQ(nsaid, 0);
    CHECK(!e.rang);
    feed("\a");
    CHECK(e.rang);
}

/* What it does not know must not show up as text. */
static void test_unknown(void)
{
    fresh(30, 4);
    feed("a\033]0;title\007b\033P1$tx\033\\c\033[?2004hd\033[>4;2me"
         "\033[!pf\033%Gg\033[38;5;12mh\033[4:3mi\033=j\033[12\030k"
         "\033[\bl");
    CHECK_STR(text(0), "abcdefghijk");
    feed("m");                          /* the backspace counted */
    CHECK_STR(text(0), "abcdefghijm");
}

static void test_print(void)
{
    fresh(20, 4);
    feed("on\033[5ipaper \033[1mbold\033");
    feed("[");
    CHECK_STR(paper, "paper \033[1mbold");
    feed("4");
    feed("ioff");
    CHECK_STR(paper, "paper \033[1mbold");
    CHECK_EQ(ends, 1);
    CHECK_STR(text(0), "onoff");
}

static void test_off(void)
{
    fresh(20, 4);
    feed("one\r\ntwo\r\nthree\r\nfour");
    CHECK_EQ(noff, 0);
    feed("\r\nfive");
    CHECK_EQ(noff, 1);
    CHECK_STR(offtext, "one");
    feed("\033[2;4r\033[4;1H\n\n");     /* not from inside margins */
    CHECK_EQ(noff, 1);
    feed("\033[r\033[1;1H\033[M");      /* nor what is deleted */
    CHECK_EQ(noff, 1);
}

static void test_size(void)
{
    fresh(20, 6);
    feed("1\r\n2\r\n3\r\n4\r\n5\r\n6 and more");
    CHECK_EQ(te_emu_size(&e, 10, 4), GE_OK);
    CHECK_STR(text(0), "3");
    CHECK_STR(text(3), "6 and more");
    CHECK_EQ(e.cy, 3);
    CHECK_EQ(te_emu_size(&e, 30, 8), GE_OK);
    CHECK_STR(text(3), "6 and more");
    feed("\r\nlast");
    CHECK_STR(text(4), "last");
    CHECK_EQ(te_emu_size(&e, 200, 8), GE_RANGE);
}

static const char *key(u16 k)
{
    static u8 b[12];

    b[te_emu_key(&e, k, 127, b)] = 0;
    return (const char *)b;
}

static void test_keys(void)
{
    fresh(20, 4);
    CHECK_STR(key('a'), "a");
    CHECK_STR(key(SK_CTRL | 'C'), "\003");
    CHECK_STR(key(SK_ALT | 'x'), "\033x");
    CHECK_STR(key(SK_ESC), "\033");
    CHECK_STR(key(SK_ENTER), "\r");
    CHECK_STR(key(SK_BKSP), "\177");
    CHECK_STR(key(SK_UP), "\033[A");
    CHECK_STR(key(SK_LEFT), "\033[D");
    CHECK_STR(key(SK_RIGHT), "\033[C");
    CHECK_STR(key(SK_PF1), "\033OP");
    CHECK_STR(key(SK_F1 + 3), "\033OS");
    CHECK_STR(key(SK_F1 + 4), "\033[15~");
    CHECK_STR(key(SK_F10), "\033[21~");
    CHECK_STR(key(SK_PGDN), "\033[6~");
    CHECK_STR(key(SK_DEL), "\033[3~");
    feed("\033[?1h\033[20h");
    CHECK_STR(key(SK_UP), "\033OA");
    CHECK_STR(key(SK_ENTER), "\r\n");
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    CHECK_EQ(mem_init(100000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_random);
    GT_RUN(test_gus);
    GT_RUN(test_tabs);
    GT_RUN(test_save);
    GT_RUN(test_answers);
    GT_RUN(test_unknown);
    GT_RUN(test_print);
    GT_RUN(test_off);
    GT_RUN(test_size);
    GT_RUN(test_keys);
    te_emu_free(&e);
    vterm_free(&vt);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
