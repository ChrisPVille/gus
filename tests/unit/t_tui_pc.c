/* t_tui_pc.c -- the driver of the PC's screen, keyboard and mouse on a
 * simulated machine: video memory of 25, 43 and 50 lines, colour and mono, a
 * queue of BIOS keys and a mouse driver that is polled (DK-1, TK-9). What the
 * hardware does itself, the snow of a CGA above all, is not in here. */
#include "gus.h"
#include "gtest.h"

/* The driver under other names, on the machine below. */
#define scr_drv_pc sim_drv_pc
#define scr_pc_key sim_pc_key
#define scr_pc_mouse sim_pc_mouse
#define scr_pc_cell sim_pc_cell
#define os_vid_open sim_vid_open
#define os_vid_close sim_vid_close
#define os_vid_put sim_vid_put
#define os_vid_cursor sim_vid_cursor
#define os_kbd_read sim_kbd_read
#define os_kbd_shift sim_kbd_shift
#define os_mouse_get sim_mouse_get
#define os_sleep sim_sleep
#include "../../src/tui/scr_pc.c"
#include "tui_tt.h"
#include "tui_dlg.h"

/* ---- the machine ---- */

static OsVideo machine;
static u8 video[80 * 50 * 2];
static int opened, sim_x, sim_y, sim_shape;
static u32 written;             /* cells */

typedef struct SimMouse {
    int x, y, buttons;
} SimMouse;
static SimMouse now_at, moves[32];
static int nmoves, move_no;
static u16 kbd[16];
static int nkbd;

int os_vid_open(OsVideo *v)
{
    *v = machine;
    opened++;
    return GE_OK;
}

void os_vid_close(void)
{
    opened--;
}

void os_vid_put(int x, int y, const u8 *src, u16 ncells)
{
    CHECK(x >= 0 && y >= 0 && y < machine.rows && x + ncells <= machine.cols);
    memcpy(video + (y * machine.cols + x) * 2, src, ncells * 2);
    written += ncells;
}

void os_vid_cursor(int x, int y, int visible)
{
    sim_x = x;
    sim_y = y;
    sim_shape = visible;
}

u16 os_kbd_read(u16 timeout_ms)
{
    u16 k;

    CHECK(!machine.has_mouse || timeout_ms == 0);
    if (nkbd == 0)
        return 0;
    k = kbd[0];
    memmove(kbd, kbd + 1, (u16)(--nkbd * sizeof *kbd));
    return k;
}

u8 os_kbd_shift(void)
{
    return 0;
}

int os_mouse_get(int *x, int *y, int *buttons)
{
    if (move_no < nmoves)
        now_at = moves[move_no++];
    *x = now_at.x;
    *y = now_at.y;
    *buttons = now_at.buttons;
    return machine.has_mouse;
}

void os_sleep(u16 ms)
{
    (void)ms;
}

/* ---- helpers ---- */

static void start(int rows, int mono, int has_mouse)
{
    memset(&machine, 0, sizeof machine);
    machine.cols = 80;
    machine.rows = (u8)rows;
    machine.mono = (u8)mono;
    machine.has_mouse = (u8)has_mouse;
    memset(video, 0xEE, sizeof video);
    memset(&now_at, 0, sizeof now_at);
    nmoves = move_no = nkbd = 0;
    CHECK_EQ(tui_init(&scr_drv_pc), GE_OK);
    CHECK_EQ(opened, 1);
    CHECK_EQ(scr_rows(), rows);
    CHECK_EQ(scr_caps()->colors != 0, !mono);
}

static void stop(void)
{
    tk_close();
    CHECK_EQ(opened, 0);
}

static void drain(void)
{
    while (nkbd > 0 || move_no < nmoves || tui_step(0))
        tui_step(0);
    tui_update();
}

static void put(int x, int y, int buttons)
{
    CHECK(nmoves < 32);
    moves[nmoves].x = x;
    moves[nmoves].y = y;
    moves[nmoves++].buttons = buttons;
}

/* Video memory shows the virtual screen, in code page 437 and with the
 * attributes of the card; the pointer has its colours turned round. */
static int shows_screen(void)
{
    const u8 *v = video;
    u8 want[2];
    int x, y, bad = 0;

    for (y = 0; y < scr_rows(); y++)
        for (x = 0; x < scr_cols(); x++, v += 2) {
            scr_pc_cell(scr_cell(x, y), machine.mono, want);
            if (pointer_on && x == now_at.x && y == now_at.y)
                want[1] ^= 0x77;
            bad += memcmp(v, want, 2) != 0;
        }
    if (bad)
        printf("  %d cells differ\n", bad);
    return bad == 0;
}

/* ---- tests ---- */

static void test_lines(void)
{
    static const int rows[3] = { 25, 43, 50 };
    TuiWin *w;
    int i, mono;

    for (i = 0; i < 3; i++)
        for (mono = 0; mono < 2; mono++) {
            start(rows[i], mono, 0);
            w = tk_pane(0, 0, 1, 80, rows[i] - 2, TW_DOC);
            drain();
            CHECK(shows_screen());
            CHECK_EQ(tui_win_height(w), rows[i] - 4);
            /* The last line is the status line, the last text above it. */
            CHECK(tk_shows(rows[i] - 1, "Help"));
            CHECK(video[((rows[i] - 1) * 80 + 1) * 2] != 0xEE);
            kbd[0] = 0x4400;    /* F10 */
            kbd[1] = 0x011B;    /* Esc */
            kbd[2] = 0x1E61;    /* a */
            nkbd = 3;
            drain();
            CHECK(tui_modal() == NULL);
            CHECK_EQ(panes[0].last, 'a');
            CHECK(shows_screen());
            tui_win_close(w);
            stop();
        }
}

/* Only what changes is written: the pointer costs two cells, and one when it
 * shows for the first time. */
static void test_pointer(void)
{
    u32 before;

    start(50, 0, 1);
    tk_pane(0, 0, 1, 80, 48, TW_DOC);
    drain();
    before = written;
    put(40, 45, 0);
    drain();
    CHECK_EQ(written - before, 1);
    CHECK(shows_screen());
    put(41, 45, 0);
    drain();
    CHECK_EQ(written - before, 3);
    CHECK_EQ(panes[0].mice, 0);         /* no button: nobody is told */
    tui_win_close(tui_win_active());
    stop();
}

static void close_when_done(void)
{
    if (tui_modal() != NULL)
        CHECK(0);
}

/* Clicks and drags as the mouse driver tells them, one state at a time. */
static void test_mouse_actions(void)
{
    TuiWin *w;
    int x, y;

    start(43, 0, 1);
    w = tk_pane(0, 5, 3, 40, 12, TW_DOC);
    drain();
    put(10, 8, 1);
    put(10, 8, 0);
    drain();
    CHECK_EQ(panes[0].mice, 2);
    CHECK_EQ(panes[0].mx, 4);
    CHECK_EQ(panes[0].my, 4);
    /* The title moves the window, the lower right corner sizes it. */
    x = w->x;
    y = w->y;
    put(20, y, 1);
    put(25, y + 6, 1);
    put(30, y + 20, 1);
    put(30, y + 20, 0);
    drain();
    CHECK_EQ(w->x, x + 10);
    CHECK_EQ(w->y, y + 20);
    CHECK(shows_screen());
    x = w->x + w->w - 1;
    y = w->y + w->h - 1;
    put(x, y, 1);
    put(x + 7, y + 3, 1);
    put(x + 7, y + 3, 0);
    drain();
    CHECK_EQ(w->w, 47);
    CHECK_EQ(w->h, 15);
    CHECK(shows_screen());
    /* Pull down Edit, drag to Copy, release. */
    put(8, 0, 1);
    put(10, 5, 1);
    put(10, 5, 0);
    drain();
    CHECK_EQ(panes[0].cmd, CMD_EDIT_COPY);
    close_when_done();
    /* The right button: the menu at that place; a click takes the first. */
    panes[0].cmd = 0;
    put(w->x + 4, w->y + 4, 2);
    put(w->x + 4, w->y + 4, 0);
    put(w->x + 6, w->y + 5, 1);
    put(w->x + 6, w->y + 5, 0);
    drain();
    CHECK_EQ(panes[0].cmd, CMD_EDIT_UNDO);
    CHECK(shows_screen());
    tui_win_close(w);
    stop();
}

static void fruit(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_fmt(buf, size, "Fruit %u", row);
}

/* A dialog: check box, list with a double click, button. */
static void test_mouse_dialog(void)
{
    TuiDlg *d;
    const int cx = 11, cy = 13;         /* its client corner in 43 lines */

    start(43, 0, 1);
    d = tui_dlg_create(DLG_TEST_ALL, NULL, NULL);
    CHECK(d != NULL);
    tui_dlg_list(d, ID_TEST_LIST, 20, fruit, NULL);
    put(cx + 3, cy + 5, 1);             /* Match case */
    put(cx + 3, cy + 5, 0);
    put(cx + 25, cy + 12, 1);           /* the arrow of the scroll bar */
    put(cx + 25, cy + 12, 0);
    put(cx + 5, cy + 10, 1);            /* the third row */
    put(cx + 5, cy + 10, 0);
    put(cx + 20, cy + 14, 1);           /* Cancel, let go beside it */
    put(cx + 40, cy + 16, 1);
    put(cx + 40, cy + 16, 0);
    put(cx + 10, cy + 14, 1);           /* OK */
    put(cx + 10, cy + 14, 0);
    CHECK_EQ(tui_dlg_run(d), IDOK);
    CHECK_EQ(tui_dlg_get_check(d, ID_TEST_CASE), 1);
    CHECK_EQ(tui_dlg_get_sel(d, ID_TEST_LIST), 2);
    tui_dlg_free(d);
    drain();
    CHECK(shows_screen());
    stop();
}

/* A mouse that is not there, or outside the screen, does no harm. */
static void test_no_mouse(void)
{
    start(25, 0, 0);
    tk_pane(0, 0, 1, 80, 23, TW_DOC);
    put(10, 10, 1);
    nmoves = 0;
    drain();
    CHECK_EQ(panes[0].mice, 0);
    tui_win_close(tui_win_active());
    stop();
    start(25, 0, 1);
    tk_pane(0, 0, 1, 80, 23, TW_DOC);
    put(-1, 3, 1);
    put(80, 3, 1);
    put(3, 25, 1);
    put(3, 3, 0);
    drain();
    CHECK_EQ(panes[0].mice, 0);
    CHECK(shows_screen());
    tui_win_close(tui_win_active());
    stop();
}

/* Ctrl+H, Ctrl+I and Ctrl+M have codes of letters and the numbers of theirs. */
static void test_keys(void)
{
    static const struct { u16 bios; u8 shift; u16 key; } k[] = {
        { 0x0E08, 0, SK_BKSP }, { 0x2308, 4, SK_CTRL | 'H' },
        { 0x0F09, 0, SK_TAB }, { 0x1709, 4, SK_CTRL | 'I' },
        { 0x1C0D, 0, SK_ENTER }, { 0x320D, 4, SK_CTRL | 'M' },
        { 0x1C0A, 4, SK_CTRL | SK_ENTER }, { 0x240A, 4, SK_CTRL | 'J' },
        { 0x3920, 0, ' ' }, { 0x3920, 4, SK_CTRL | ' ' },
        { 0x1F13, 4, SK_CTRL | 'S' }, { 0x1011, 4, SK_CTRL | 'Q' },
        { 0x1117, 4, SK_CTRL | 'W' }
    };
    u16 i;

    for (i = 0; i < GUS_COUNT(k); i++)
        CHECK_EQ(scr_pc_key(k[i].bios, k[i].shift), k[i].key);
}

/* One line of each code page: characters, what video memory gets for them, and
 * what stands there for a character that the page has not. The codes are those
 * of the tables that IBM and Microsoft print for 437, 850 and 858. */
typedef struct Page {
    const char *name;
    const char *chars;
    const char *codes;
    u8 none;                    /* a key with this code is no character of GUS */
    const char *number;         /* what is said of it */
} Page;
static const Page pages[] = {
    { "437", "\351\374\361\311\344\247\266\225\310\200\243\260\337",
      "\202\201\244\220\204\025\024\007EE\234\370\341", 0xE9,
      "U+0398 was not entered" },
    { "850", "\351\374\361\311\344\247\266\225\310\200\243\260\337",
      "\202\201\244\220\204\365\364\007\324E\234\370\341", 0xD5,
      "i without a dot was not entered" },
    { "858", "\351\374\361\311\344\247\266\225\310\200\243\260\337",
      "\202\201\244\220\204\365\364\007\324\325\234\370\341", 0xCD,
      "U+2550 was not entered" },
    { "ascii", "\351\374\361\225", "eun*", 0x82,
      "GUS does not have this character; it was not entered" }
};

static void test_pages(void)
{
    TuiWin *w;
    const Page *p;
    u16 i, k;
    int c;

    for (i = 0; i < GUS_COUNT(pages); i++) {
        p = &pages[i];
        scr_charset_set(p->name);
        start(25, 0, 0);
        w = tk_pane(0, 0, 1, 80, 23, TW_DOC);
        drain();
        for (k = 0; p->chars[k]; k++)
            scr_put(10 + k, 5, (u8)p->chars[k], SCR_ATTR(0x07, 0));
        scr_flush();
        for (k = 0; p->chars[k]; k++)
            CHECK_EQ(video[(5 * 80 + 10 + k) * 2], (u8)p->codes[k]);
        /* A stand-in has a colour of its own: light magenta on black. */
        scr_put(10, 6, 0xC8, SCR_ATTR(0x07, 0));
        scr_put(11, 6, 0x93, SCR_ATTR(0x07, 0));
        scr_put(12, 6, 0xC8, SCR_ATTR(0x70, 0));
        scr_flush();
        k = (u16)(i == 0 || i == 3);
        CHECK_EQ(video[(6 * 80 + 10) * 2 + 1], k ? 0x0D : 0x07);
        CHECK_EQ(video[(6 * 80 + 11) * 2 + 1], 0x07);
        CHECK_EQ(video[(6 * 80 + 12) * 2 + 1], k ? 0x75 : 0x70);
        /* The keyboard gives what the screen takes. */
        for (c = 128; c < 256; c++)
            if (scr_out[c - 128] >= 128)
                CHECK_EQ(scr_pc_key(scr_out[c - 128], 0), c);
        CHECK_EQ(scr_pc_key(0xFF, 0), 0xA0);
        kbd[0] = p->none;
        nkbd = 1;
        panes[0].last = 0;
        drain();
        (void)tui_settled();    /* the pause */
        drain();
        CHECK_EQ(panes[0].last, 0);
        /* Its number is known, but for a code page that GUS has no table of. */
        CHECK(tk_shows(24, p->number));
        tui_win_close(w);
        stop();
    }
    scr_charset_set("auto");
    printf("\n");               /* behind the bells: the result has its own line */
}

int main(int argc, char **argv)
{
    tk_main(argc, argv);
    GT_RUN(test_keys);
    GT_RUN(test_pages);
    GT_RUN(test_lines);
    GT_RUN(test_pointer);
    GT_RUN(test_mouse_actions);
    GT_RUN(test_mouse_dialog);
    GT_RUN(test_no_mouse);
    tk_end();
    return GT_END();
}
