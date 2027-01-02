/* t_scr_tty.c -- the serial terminal driver against the virtual terminal:
 * every tier, scripted and random screens, and byte budgets. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"
#include "scr_tt.h"
#ifdef GUS_DOS
#include "t_hog.h"
#endif

#define DEF SCR_ATTR(0x07, 0)
#define BAR SCR_ATTR(SC_PAIR(SC_BLACK, SC_CYAN), SCR_REVERSE)
#define HOT SCR_ATTR(SC_PAIR(SC_YELLOW, SC_BLUE), SCR_BOLD)
#define DOCA SCR_ATTR(SC_PAIR(SC_LGRAY, SC_BLUE), 0)
#define LINK SCR_ATTR(SC_PAIR(SC_LGREEN, SC_BLACK), SCR_UNDER | SCR_BOLD)

#define LINE SCR_ATTR(SC_PAIR(SC_LGRAY, SC_BLACK) | SC_UNDER, SCR_UNDER)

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

    const ScrCell *s, *t;

    printf("  %s: %s, unknown %lu\n", tier, what,
           (unsigned long)tt_vt.unknown);
    for (y = 0; y < scr_rows(); y++)
        for (x = 0; x < scr_cols(); x++) {
            s = scr_cell(x, y);
            t = vterm_cell(&tt_vt, x, y);
            if (s->ch >= 32 && (s->ch != t->ch ||
                (scr_caps()->colors ? s->color != t->color
                                    : s->mono != t->mono))) {
                printf("  %d,%d: %d %02x %02x, shown %d %02x %02x\n", x, y,
                       s->ch, s->mono, s->color, t->ch, t->mono, t->color);
                x = scr_cols();
            }
        }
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
    ok = vterm_matches_screen(&tt_vt) && tt_vt.unknown == 0;
    CHECK(ok);
    if (!ok)
        explain(what);
    return ok;
}

static void move(int x0, int y0, int x1, int y1, int dx, int dy, ScrAttr a)
{
    ScrRect r;

    r.x0 = (i16)x0;
    r.y0 = (i16)y0;
    r.x1 = (i16)x1;
    r.y1 = (i16)y1;
    scr_move(&r, dx, dy, a);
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

    /* Rectangles: a bar at the right stays; half a screen; sideways. */
    for (i = 0; i < rows; i++)
        scr_puts(i % 7, i, text, DEF);
    scr_vline(cols - 1, 2, 15, SG_SHADE, DEF);
    scr_put(cols - 1, 5, SG_BLOCK, BAR);
    show("a scroll bar");
    move(0, 2, cols - 1, 17, 0, 1, DEF);
    show("up beside it");
    move(1, 2, cols - 1, 17, 0, -3, DOCA);
    show("down beside it");
    move(0, 2, cols / 2, 17, 0, 2, DEF);
    move(cols / 2, 4, cols, 12, 0, -1, BAR);
    show("half rows");
    move(5, 0, cols, rows, 7, 0, DEF);
    show("left");
    move(5, 0, cols, rows, -9, 0, DEF);
    show("right");
    move(5, 2, cols - 1, 17, 4, 0, DEF);
    show("left beside a bar");
    move(5, 2, cols - 1, 17, -4, 0, HOT);
    move(5, 2, cols - 1, 17, -3, 0, HOT);
    show("right beside a bar");
    move(3, 3, 9, 9, 99, 0, DEF);
    move(3, 3, 9, 9, 0, -99, BAR);
    move(-3, -3, 500, 500, 1, 1, DEF);
    move(9, 9, 9, 12, 1, 1, DEF);
    show("too far");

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
    tt_vt.unknown = 0;          /* not every type has all of that */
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
    static const ScrAttr attrs[] = { DEF, DEF, DEF, BAR, HOT, DOCA, LINK,
                                     LINE };
    static const char words[] = "It was a bright cold day in April, and the "
        "clocks were striking thirteen. 0123456789 ~~~ ___ ";
    ScrAttr a = attrs[rnd(GUS_COUNT(attrs))];
    int cols = scr_cols(), rows = scr_rows();
    int x = (int)rnd((u16)(cols + 4)) - 2, y = (int)rnd((u16)rows);
    int w = (int)rnd((u16)cols), h = (int)rnd(4) + 1, i, n, k;
    ScrCell c;

    switch (rnd(15)) {
    case 12:
        /* What nobody told: a window painted anew some rows further. */
        n = (int)rnd(7) - 3;
        for (i = 0; i < rows * cols; i++) {
            k = n < 0 ? rows - 1 - i / cols : i / cols;
            if (k + n < 0 || k + n >= rows || k < y)
                continue;
            c = *scr_cell(i % cols, k + n);
            scr_put(i % cols, k, c.ch, SCR_ATTR(c.color, c.mono));
        }
        break;
    case 13:
        i = (int)rnd(3);
        move(i, y, cols - (int)rnd(10), y + 2 + (int)rnd(12), 0,
             (int)rnd(7) - 3, a);
        break;
    case 14:
        i = (int)rnd((u16)(cols - 4));
        move(i, y, rnd(2) ? cols : i + 4 + (int)rnd((u16)(cols - i - 3)),
             y + 1 + (int)rnd(12), (int)rnd(9) - 4, (int)rnd(3) - 1, a);
        break;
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

/* More rows than the engine takes out of a band at once, and rows further
 * than small windows go. */
static void test_tall(void)
{
    static const i8 by[] = { 40, -40, 33, -50, 1, 64, -90, 7, -7, 32, -32 };
    char line[24];
    int y;
    u16 i;

    tier = "vt102";
    if (!tt_open(tier, 24, 100)) {
        CHECK(0);
        return;
    }
    for (i = 0; i < GUS_COUNT(by); i++) {
        for (y = 0; y < 100; y++) {
            gus_fmt(line, sizeof line, "row %d of %d", y, (int)i);
            scr_puts(0, y, line, y & 1 ? DEF : BAR);
            scr_put(23, y, (u8)(y % 9 ? SG_SHADE : SG_BLOCK), DEF);
        }
        show("tall");
        move(1, 3, 23, 98, 0, by[i], DEF);
        CHECK(scr_cell(0, 50)->ch == 'r' && scr_cell(23, 45)->ch == SG_BLOCK);
        CHECK_EQ(scr_cell(23, 46)->ch, SG_SHADE);
        y = by[i] > 0 ? 3 : 97;
        gus_fmt(line, sizeof line, "row %d of %d", y + by[i], (int)i);
        CHECK(scr_cell(1, y)->ch == 'o' && scr_cell(4, y)->ch == (u8)line[4]);
        show("tall, moved");
    }
    tt_close();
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

/* Underlined text has a line under it on an xterm, in its colours (UX2-036). */
static void test_under(void)
{
    const ScrCell *c;

    tier = "xterm";
    if (!tt_open(tier, 80, 24)) {
        CHECK(0);
        return;
    }
    scr_puts(0, 3, "ab", DOCA);
    scr_puts(2, 3, "under line", LINE);
    scr_puts(12, 3, "cd", DOCA);
    show("under");
    c = vterm_cell(&tt_vt, 0, 3);
    CHECK_EQ(c[0].mono & SCR_UNDER, 0);
    CHECK_EQ(c[2].mono & SCR_UNDER, SCR_UNDER);
    CHECK_EQ(c[7].mono & SCR_UNDER, SCR_UNDER);
    CHECK_EQ(c[2].color, SC_PAIR(SC_LGRAY, SC_BLACK));
    CHECK_EQ(c[12].mono & SCR_UNDER, 0);
    scr_recolor(4, 3, 3, 1, DOCA);
    show("not any more");
    CHECK_EQ(vterm_cell(&tt_vt, 5, 3)->mono & SCR_UNDER, 0);
    CHECK(scr_caps()->seqs & SQ_UNDER);
    tt_close();
}

/* With colours a solid block is a blank in reverse, and what follows it is not
 * reversed. Without them it is a '#'; programs that can use a blank in reverse
 * send that themselves. */
static void test_solid(void)
{
    static const char *const types[] = { "ansi", "xterm", "vt100" };
    const ScrCell *c;
    u16 i;
    int colors;

    for (i = 0; i < GUS_COUNT(types); i++) {
        tier = types[i];
        if (!tt_open(tier, 80, 24)) {
            CHECK(0);
            continue;
        }
        colors = scr_caps()->colors;
        scr_puts(0, 3, "ab", HOT);
        scr_fill(2, 3, 12, 1, SG_BLOCK, HOT);
        scr_puts(14, 3, " c", HOT);
        scr_fill(16, 3, 3, 1, SG_BLOCK, DEF);
        scr_fill(19, 3, 3, 1, SG_BLOCK, LINK);
        scr_puts(22, 3, "d", LINK);
        show("solid");
        c = vterm_cell(&tt_vt, 2, 3);
        CHECK_EQ(c->ch, colors ? ' ' : '#');
        CHECK_EQ(c->mono & SCR_REVERSE, colors ? SCR_REVERSE : 0);
        if (colors)
            CHECK_EQ(c->color & 0x77, SC_PAIR(SC_BROWN, SC_BLUE));
        CHECK_EQ(c[12].mono & SCR_REVERSE, 0);
        CHECK_EQ(c[13].ch, 'c');
        CHECK_EQ(c[13].mono & SCR_REVERSE, 0);
        /* Another colour only, and a blank in place of a block. */
        scr_recolor(3, 3, 2, 1, LINK);
        scr_put(8, 3, ' ', HOT);
        scr_fill(15, 3, 65, 1, ' ', DEF);
        show("solid, changed");
        CHECK_EQ(vterm_cell(&tt_vt, 8, 3)->mono & SCR_REVERSE, 0);
        tt_close();
    }
}

/* A blank in reverse is brighter if it is bold, too, so one must not stay where
 * bold text stood. On an ordinary blank bold cannot be seen and costs nothing. */
static void test_bold_blank(void)
{
    const ScrAttr bar = SCR_ATTR(0x07, SCR_REVERSE);
    const ScrAttr bold = SCR_ATTR(0x07, SCR_REVERSE | SCR_BOLD);
    u32 before;
    int x;

    tier = "vt100";
    if (!tt_open(tier, 80, 24)) {
        CHECK(0);
        return;
    }
    scr_fill(0, 23, 80, 1, ' ', bar);
    scr_puts(10, 23, "Bold text", bold);
    show("bold");
    CHECK_EQ(vterm_cell(&tt_vt, 14, 23)->mono, SCR_REVERSE | SCR_BOLD);
    scr_puts(10, 23, "new      ", bar);
    show("bold, gone");
    for (x = 9; x < 20; x++)
        CHECK_EQ(vterm_cell(&tt_vt, x, 23)->mono, SCR_REVERSE);
    scr_puts(10, 23, "Bold", bold);
    scr_puts(14, 23, " text", bar);
    show("bold, then not");
    CHECK_EQ(vterm_cell(&tt_vt, 14, 23)->mono, SCR_REVERSE);
    before = tt_vt.bytes;
    scr_fill(10, 5, 9, 1, ' ', SCR_ATTR(0x07, SCR_BOLD));
    show("bold blanks");
    CHECK_EQ(tt_vt.bytes, before);
    tt_close();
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

#ifdef GUS_DOS
/* There its buffers come from the heap while it is open. */
static void test_no_memory(void)
{
    ScrCaps caps;

    scr_tty_caps("vt100", &caps);
    scr_tty_redirect(NULL, feed, &caps);
    hog(600);
    CHECK_EQ(scr_drv_tty.open(&caps), GE_NOMEM);
    unhog();
    CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
    scr_shutdown();
    scr_tty_redirect(NULL, NULL, NULL);
}
#endif

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(120000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_types);
    GT_RUN(test_tiers);
    GT_RUN(test_tall);
    GT_RUN(test_under);
    GT_RUN(test_solid);
    GT_RUN(test_bold_blank);
    GT_RUN(test_budgets);
    GT_RUN(test_read);
#ifdef GUS_DOS
    GT_RUN(test_no_memory);
#endif
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
