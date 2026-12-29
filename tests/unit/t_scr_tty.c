/* t_scr_tty.c -- the serial terminal driver against the virtual terminal:
 * every tier, scripted and random screens, and byte budgets. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"
#include "scr_tt.h"

#define DEF SCR_ATTR(0x07, 0)
#define BAR SCR_ATTR(SC_PAIR(SC_BLACK, SC_CYAN), SCR_REVERSE)
#define HOT SCR_ATTR(SC_PAIR(SC_YELLOW, SC_BLUE), SCR_BOLD)
#define DOCA SCR_ATTR(SC_PAIR(SC_LGRAY, SC_BLUE), 0)
#define LINK SCR_ATTR(SC_PAIR(SC_LGREEN, SC_BLACK), SCR_UNDER | SCR_BOLD)

static const char *const tiers[] = {
    "vt100", "vt102", "vt220", "ansi", "xterm", "linear"
};
static const char *tier;

static u16 rnd(u16 n)
{
    static u32 seed = 4711;

    seed = seed * 1103515245UL + 12345;
    return (u16)((u16)(seed >> 16) % n);
}

/* Shows where the terminal and the engine disagree. */
static void explain(const char *what)
{
    char a[256];
    int x, y;

    printf("  %s: %s, unknown %lu\n", tier, what,
           (unsigned long)tt_vt.unknown);
    for (y = 0; y < scr_rows(); y++) {
        vterm_row_text(&tt_vt, y, a);
        printf("  %2d |%s|\n     |", y, a);
        for (x = 0; x < scr_cols(); x++)
            putchar(scr_cell(x, y)->ch < 32 ? '~' : scr_cell(x, y)->ch);
        printf("|\n");
    }
}

/* Flushes and compares. */
static int show(const char *what)
{
    int ok;

    scr_flush();
    ok = vterm_matches_screen(&tt_vt) && tt_vt.unknown == 0 &&
        tt_vt.top == 0 && tt_vt.bot == tt_vt.rows - 1;
    CHECK(ok);
    if (!ok)
        explain(what);
    return ok;
}

static void test_script(void)
{
    static const char text[] =
        "The quick brown fox jumps over the lazy dog; _again_ and {again}.";
    int cols = scr_cols(), rows = scr_rows(), i;

    show("empty");
    for (i = 0; i < rows; i++)
        scr_puts(i % 7, i, text, DEF);
    scr_cursor(5, 5, 1);
    show("text");
    CHECK(tt_vt.cx == 5 && tt_vt.cy == 5);
    scr_fill(0, 0, cols, 1, ' ', BAR);
    scr_puts(2, 0, "File  Edit  View", BAR);
    scr_put(2, 0, 'F', SCR_ATTR(0x3E, SCR_REVERSE | SCR_BOLD | SCR_UNDER));
    scr_puts(1, 2, "bold", HOT);
    scr_puts(6, 2, "link", LINK);
    scr_puts(11, 2, "blink", SCR_ATTR(0x0C, SCR_BLINK));
    show("attributes");
    scr_box(4, 2, 20, 8, 0, DOCA);
    scr_box(10, 4, 20, 6, 1, BAR);
    scr_fill(11, 5, 18, 4, SG_SHADE, DOCA);
    show("boxes");
    for (i = 1; i <= SG_MAX; i++)
        scr_put(i, 11, (u8)i, i & 4 ? DEF : HOT);
    for (i = 0; i < 40; i++)
        scr_put(i, 10, (u8)(120 + 3 * i), DEF);
    show("all characters");

    scr_put(cols - 1, rows - 1, 'Z', BAR);
    show("bottom right");
    scr_put(cols - 1, rows - 1, SG_LRCORNER, DEF);
    scr_put(cols - 1, 3, 'e', DEF);
    scr_put(0, 4, 's', DEF);
    show("last column");
    scr_fill(0, rows - 1, cols, 1, 'w', HOT);
    show("full last row");

    /* Erasing: whole rows, tails, tails after coloured text. */
    scr_fill(0, 6, cols, 2, ' ', DEF);
    scr_fill(20, 8, cols - 20, 1, ' ', DEF);
    scr_fill(2, rows - 1, cols - 2, 1, ' ', DEF);
    show("erase");
    scr_fill(0, 7, cols, 1, 'q', BAR);
    show("bar");
    scr_puts(0, 7, "short", BAR);
    scr_fill(5, 7, cols - 5, 1, ' ', DEF);
    show("bar cut");
    scr_fill(5, 7, cols - 5, 1, ' ', DOCA);
    show("bar blank");
    scr_fill(0, 7, cols - 1, 1, ' ', DEF);
    show("not the last column");

    scr_scroll(3, 9, 1, DEF);
    scr_puts(0, 9, "a new line at the bottom", DEF);
    show("scroll up");
    scr_scroll(3, 9, -2, DOCA);
    scr_puts(0, 3, "a new line at the top", DOCA);
    show("scroll down");
    scr_scroll(4, rows - 1, 2, DEF);
    show("scroll up to the last row");
    scr_scroll(4, rows - 1, -1, DEF);
    show("scroll down from the last row");
    scr_scroll(0, 8, 3, BAR);
    show("scroll from the first row");
    scr_scroll(0, rows - 1, 1, DEF);
    scr_scroll(0, rows - 1, 1, DEF);
    show("whole screen up");
    scr_scroll(0, rows - 1, -1, DEF);
    scr_scroll(2, 6, 1, DEF);
    show("two bands");

    for (i = 0; i < rows; i++) {
        scr_cursor((i * 37) % cols, (i * 5) % rows, 1);
        scr_flush();
        CHECK_EQ(tt_vt.cx, (i * 37) % cols);
        CHECK_EQ(tt_vt.cy, (i * 5) % rows);
    }
    scr_cursor(3, 3, 0);
    show("cursor off");
    CHECK_EQ(tt_vt.cursor_on, !scr_caps()->hide_cursor);
    scr_cursor(3, 3, 1);
    show("cursor on");
    CHECK_EQ(tt_vt.cursor_on, 1);

    /* Line noise, then a repaint. */
    if (scr_caps()->scroll_region)
        vterm_feed(&tt_vt,
                   (const u8 *)"\033[3;5r\033[7;33mxyz\016\033[2J", 21);
    scr_invalidate();
    show("invalidate");
}

/* Inserts or deletes a character in a row, as an editor would. */
static void edit_row(int x, int y, int ins, ScrAttr a)
{
    static ScrCell row[256];
    int i, w = scr_cols() - (int)rnd(3);

    for (i = 0; i < scr_cols(); i++)
        row[i] = *scr_cell(i, y);
    for (i = x; i < w - 1; i++)
        if (ins)
            scr_put(i + 1, y, row[i].ch, SCR_ATTR(row[i].color, row[i].mono));
        else
            scr_put(i, y, row[i + 1].ch,
                    SCR_ATTR(row[i + 1].color, row[i + 1].mono));
    scr_put(ins ? x : w - 1, y, (u8)(ins ? 'a' + rnd(26) : ' '), a);
}

static void random_step(void)
{
    static const ScrAttr attrs[] = { DEF, DEF, DEF, BAR, HOT, DOCA, LINK };
    static const char words[] = "It was a bright cold day in April, and the "
        "clocks were striking thirteen. 0123456789 ~~~ ___ ";
    ScrAttr a = attrs[rnd(GUS_COUNT(attrs))];
    int cols = scr_cols(), rows = scr_rows();
    int x = (int)rnd((u16)(cols + 4)) - 2, y = (int)rnd((u16)rows);
    int w = (int)rnd((u16)cols), h = (int)rnd(4) + 1, i, n;

    switch (rnd(12)) {
    case 0:
    case 1:
    case 2:
        scr_putn(x, y, (const u8 *)words + rnd(40),
                 GUS_MIN(w, (int)sizeof words - 41), a);
        break;
    case 3:
        scr_put(x, y, (u8)(rnd(224) + 1), a);
        break;
    case 4:
        scr_fill(x, y, w, h, ' ', a);
        break;
    case 5:
        scr_fill(x, y, cols, h, ' ', DEF);
        break;
    case 6:
        scr_recolor(x, y, w, h, a);
        break;
    case 7:
        scr_box(x, y, w, h + 1, (int)rnd(2), a);
        break;
    case 8:
        i = y + 1 + (int)rnd((u16)(rows - y));
        n = (int)rnd(5) - 2;
        scr_scroll(y, i, n, a);
        break;
    case 9:
        scr_putn(0, y, (const u8 *)words, cols, DEF);
        break;
    default:
        edit_row((int)rnd((u16)(cols - 3)), y, (int)rnd(2), a);
        break;
    }
}

static void test_random(void)
{
#ifdef GUS_HOST
    int steps = 6000;
#else
    int steps = 60;
#endif
    int i, k;

    for (i = 0; i < steps; i++) {
        for (k = (int)rnd(5); k >= 0; k--)
            random_step();
        if (rnd(100) == 0)
            scr_invalidate();
        scr_cursor((int)rnd((u16)scr_cols()), (int)rnd((u16)scr_rows()),
                   (int)rnd(3));
        if (!show("random"))
            break;
    }
}

static void test_tiers(void)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(tiers); i++) {
        tier = tiers[i];
        if (!tt_open(tier, 80, 24)) {
            CHECK(0);
            continue;
        }
        test_script();
        tt_close();
        if (tt_open(tier, 44, 13)) {
            test_random();
            tt_close();
        }
    }
}

/* Bytes the next flush takes. */
static long cost(void)
{
    u32 before = tt_vt.bytes;

    CHECK(show("budget"));
    CHECK_EQ(tt_vt.bytes, scr_bytes_out());
    return (long)(tt_vt.bytes - before);
}

#define AT_MOST(n, limit) \
    do { long gt_n = (n); gt_checks++; if (gt_n > (limit)) { GT_FAIL_AT(); \
        printf("%s: %ld bytes, at most %d\n", tier, gt_n, (int)(limit)); } \
    } while (0)

static void full_page(void)
{
    u8 row[80];
    int x, y;

    for (y = 0; y < 24; y++) {
        for (x = 0; x < 80; x++)
            row[x] = (u8)('A' + (x + y) % 50);
        scr_putn(0, y, row, 80, DEF);
    }
}

static void budgets(void)
{
    int plain = !scr_caps()->hide_cursor;       /* no 6 bytes to show it */
    int y;

    scr_flush();                /* what opening the driver sends */
    scr_invalidate();
    full_page();
    AT_MOST(cost(), 1920 + 24 * 3 + (plain ? 0 : 6));

    /* Typing at the end of a line. */
    scr_fill(0, 5, 80, 1, ' ', DEF);
    scr_puts(0, 5, "Some text", DEF);
    scr_cursor(9, 5, 1);
    cost();
    scr_put(9, 5, 's', DEF);
    scr_cursor(10, 5, 1);
    CHECK_EQ(cost(), 1);
    CHECK_EQ(cost(), 0);
    scr_cursor(2, 5, 1);
    CHECK_EQ(cost(), 1 + 3);                    /* CR and forward */
    scr_put(10, 5, '!', DEF);
    scr_cursor(11, 5, 1);
    AT_MOST(cost(), 8);
    scr_cursor(10, 5, 1);
    CHECK_EQ(cost(), 1);                        /* backspace */
    scr_cursor(10, 6, 1);
    CHECK_EQ(cost(), 1);                        /* line feed */
    scr_cursor(0, 7, 1);
    CHECK_EQ(cost(), 2);
    scr_fill(0, 5, 80, 1, ' ', DEF);
    scr_cursor(0, 5, 1);
    AT_MOST(cost(), 7);                         /* erase a line */

    /* Typing in the middle of a full line. */
    if (scr_caps()->ins_del_char) {
        edit_row(20, 10, 1, DEF);
        AT_MOST(cost(), 30);
        edit_row(20, 12, 0, DEF);
        AT_MOST(cost(), 30);
    }

    /* One line of a 20-line window. */
    full_page();
    scr_cursor(4, 21, 1);
    cost();
    scr_scroll(2, 21, 1, DEF);
    scr_fill(0, 21, 80, 1, 'n', DEF);
    AT_MOST(cost(), 109);

    /* A pull-down menu over text. */
    scr_fill(10, 1, 20, 10, ' ', DOCA);
    scr_box(10, 1, 20, 10, 0, DOCA);
    for (y = 2; y < 9; y++)
        scr_puts(12, y, "Command   Ctrl+X", y == 2 ? BAR : DOCA);
    AT_MOST(cost(), 599);
}

static void test_budgets(void)
{
    u16 i;

    for (i = 0; i < 5; i++) {
        tier = tiers[i];
        if (tt_open(tier, 80, 24)) {
            budgets();
            tt_close();
        }
    }
}

static void test_types(void)
{
    ScrCaps c;

    CHECK(scr_tty_caps("vt100", &c));
    CHECK(c.tier == 0 && c.colors == 0 && c.line_draw && !c.ins_del_char &&
          !c.hide_cursor && c.scroll_region && !c.pc_keys);
    CHECK(scr_tty_caps("vt102", &c));
    CHECK(c.tier == 0 && c.ins_del_char);
    CHECK(scr_tty_caps("vt220", &c));
    CHECK(c.tier == 1 && c.colors == 0 && c.hide_cursor);
    CHECK(scr_tty_caps("ansi", &c));
    CHECK(c.tier == 1 && c.colors == 8);
    CHECK(scr_tty_caps("xterm-256color", &c));
    CHECK(c.tier == 2 && c.colors == 16 && c.mouse && c.pc_keys);
    CHECK(scr_tty_caps("linear", &c));
    CHECK(!c.line_draw && !c.scroll_region);
    CHECK(!scr_tty_caps("adm3a", &c));
    CHECK(c.tier == 0 && c.line_draw);
}

/* Reading through the driver from a scripted source. */
static const char *feed_s;

static i16 feed(u8 *buf, u16 n, u16 timeout_ms)
{
    (void)n;
    if (feed_s == NULL)
        return GE_EOF;
    if (*feed_s == 0) {
        os_sleep(timeout_ms);
        return 0;
    }
    *buf = (u8)*feed_s++;
    return 1;
}

static void test_read(void)
{
    ScrCaps caps;
    ScrEvent ev;

    scr_tty_caps("vt100", &caps);
    caps.baud = 19200;
    scr_tty_redirect(NULL, feed, &caps);
    CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
    CHECK_EQ(scr_caps()->baud, 19200);
    feed_s = "a\033OPb\033";
    CHECK(scr_read(&ev, 0xFFFF) == 1 && ev.key == 'a');
    CHECK(scr_read(&ev, 1000) == 1 && ev.key == SK_PF1);
    CHECK(scr_read(&ev, 1000) == 1 && ev.key == 'b');
    CHECK_EQ(scr_read(&ev, 0), 0);              /* the Esc is pending */
    CHECK(scr_read(&ev, 1000) == 1 && ev.key == SK_ESC);
    CHECK_EQ(scr_read(&ev, 20), 0);
    feed_s = NULL;
    CHECK_EQ(scr_read(&ev, 0xFFFF), GE_EOF);
    scr_shutdown();
    scr_tty_redirect(NULL, NULL, NULL);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(120000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_types);
    GT_RUN(test_tiers);
    GT_RUN(test_budgets);
    GT_RUN(test_read);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
