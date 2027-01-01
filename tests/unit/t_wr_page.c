/* t_wr_page.c -- Write: page setup, page breaks, preview, printing and
 * export in the background. */
#include "gus.h"
#include "gtest.h"
#include "t_wr.h"

static void open_filled(int n)
{
    wt_open_mem();
    CHECK_EQ(app_new("write"), GE_OK);
    wt_fill(wt_win()->d, n);
    wt_cmd(CMD_EDIT_TOP, NULL);
}

static const char *prop(const char *key)
{
    const char *s = tx_prop_get(wt_win()->d->tx, key);

    return s != NULL ? s : "(none)";
}

/* ---- page setup ---- */

static void test_setup(void)
{
    /* Letter, landscape, a top margin, a header, a title. The first field
     * is the paper; margins are reached with their letters. */
    static const Step enter_ok[] = {        /* to Cancel, to OK */
        { SK_UP, 0, 0 }, { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step steps[] = {
        { 'l', 0, 0 }, { SK_ALT | 'l', 0, 0 },
        { SK_ALT | 't', 0, 0 }, { '1', 0, 0 }, { 'i', 0, 0 }, { 'n', 0, 0 },
        { SK_ALT | 'h', 0, 0 }, { 'H', 0, 0 }, { SK_TAB, 0, 0 },
        { SK_TAB, 0, 0 }, { '&', 0, 0 }, { 'P', 0, 0 },
        { SK_ALT | 'n', 0, 0 }, { '5', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step bad[] = {
        { SK_ALT | 't', 0, 0 }, { 'x', 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 },     /* the message */
        { '9', 0, 0 }, { '9', 0, 0 }, { '9', 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 }, { SK_ESC, 0, 0 }
    };
    char spec[200];
    PrPage page;

    open_filled(2);
    /* Only looking changes nothing. */
    ASKING(enter_ok, tui_cmd(CMD_FILE_PAGESETUP, NULL));
    CHECK_STR(prop("page"), "(none)");
    CHECK_STR(prop("footer"), "(none)");
    ASKING(steps, tui_cmd(CMD_FILE_PAGESETUP, NULL));
    CHECK_EQ(gss_page_setup(wt_win()->d->tx, &page, ""), GE_OK);
    CHECK(page.landscape);
    CHECK_EQ(page.width, PR_INCH(11));
    CHECK_EQ(page.top, PR_INCH(1));
    CHECK_EQ(page.left, PR_MM(25));
    CHECK_EQ(page.first_page, 5);
    CHECK_STR(page.header[0], "H");
    CHECK_STR(page.header[2], "&P");
    CHECK_STR(prop("header"), "H||&P");
    CHECK_STR(prop("footer"), "(none)");
    gus_strlcpy(spec, prop("page"), sizeof spec);
    /* The dialog shows what it stored, so OK alone keeps it. */
    ASKING(enter_ok, tui_cmd(CMD_FILE_PAGESETUP, NULL));
    CHECK_STR(prop("page"), spec);
    /* One undo step. */
    wt_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(prop("page"), "(none)");
    CHECK_STR(prop("header"), "(none)");
    wt_cmd(CMD_EDIT_REDO, NULL);
    CHECK_STR(prop("page"), spec);
    /* Mistakes keep it open. */
    ASKING(bad, tui_cmd(CMD_FILE_PAGESETUP, NULL));
    CHECK_STR(prop("page"), spec);
    /* Through a file. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "p.gw"), GE_OK);
    wt_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK_EQ(app_open("p.gw"), GE_OK);
    CHECK_STR(prop("page"), spec);
    CHECK_STR(prop("header"), "H||&P");
    wt_close();
}

/* ---- page breaks ---- */

/* Pages the print core makes of the document. */
static u16 count_pages(const PrDriver *drv, const char *path)
{
    static u8 buf[512];
    WrDoc *d = wt_win()->d;
    WrLayout l;
    IoWr w;
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    u16 pages = 0;

    CHECK(f >= 0);
    io_wr_file(&w, f, buf, sizeof buf);
    CHECK_EQ(wr_layout_begin(&l, d->tx, d->sheet, NULL), GE_OK);
    CHECK_EQ(pr_print(&l.src, &l.page, drv, &w, NULL,
                      wr_layout_flags(&l, d->tx, NULL), &pages), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    wr_layout_end(&l);
    os_close(f);
    return pages;
}

static void test_map(void)
{
    WrDoc *d;
    u16 n;
    u32 pos;

    open_filled(70);
    d = wt_win()->d;
    /* Not while the user is busy. (On a slow machine opening the document was a
     * long enough pause: as if something was typed just now.) */
    d->changes++;
    d->edited = 1;
    (void)wr_idle(NULL);
    CHECK(!wr_pages_valid(d));
    wt_pause();
    CHECK(wr_pages_valid(d));
    n = count_pages(&pr_drv_ps, "ref.ps");
    CHECK(n > 2);
    CHECK_EQ(d->npages, n);
    CHECK_EQ(wr_page_at(d, 0, 0), 1);
    CHECK_EQ(wr_page_start(d, 2, &pos), GE_OK);
    ed_goto(wt_win()->v, pos);
    wt_drain();
    CHECK(tk_shows(24, "Pg  2"));
    ed_goto(wt_win()->v, pos - 2);
    wt_drain();
    CHECK(tk_shows(24, "Pg  1"));
    CHECK_EQ(wr_page_start(d, (u16)(n + 1), &pos), GE_RANGE);
    CHECK_EQ(wr_page_start(d, 0, &pos), GE_RANGE);
    /* A change makes the table old; it is made again in a pause. */
    wt_cmd(CMD_PARA_BREAK, NULL);
    CHECK(!wr_pages_valid(d));
    wt_pause();
    CHECK(wr_pages_valid(d));
    CHECK_EQ(d->npages, count_pages(&pr_drv_ps, "ref.ps"));
    CHECK_EQ(wr_idle(NULL), 0);
    CHECK_EQ(mem_locks(), 0);
    /* A change in the middle of the work starts it anew. */
    wt_type("x");
    d->edited = 0;
    CHECK_EQ(wr_pages_slice(d), 1);
    CHECK(d->map != NULL);
    wt_type("y");
    CHECK_EQ(wr_pages_slice(d), 1);
    wt_pause();
    CHECK(wr_pages_valid(d));
    CHECK_EQ(d->npages, count_pages(&pr_drv_ps, "ref.ps"));
    wt_close();
}

/* Pages are counted for the document in front only. */
static void test_behind(void)
{
    WrDoc *d;
    TuiWin *w;
    u32 pos;

    open_filled(70);
    d = wt_win()->d;
    w = tui_win_active();
    /* The user leaves in the middle of the count. */
    d->changes++;
    d->edited = 0;
    CHECK_EQ(wr_pages_slice(d), 1);
    CHECK(d->map != NULL && !wr_pages_valid(d));
    CHECK_EQ(app_new("write"), GE_OK);
    CHECK(wt_win()->d != d);
    wt_pause();
    CHECK(!wr_pages_valid(d));
    CHECK(wr_pages_valid(wt_win()->d));
    /* Who needs the pages gets them all the same. */
    CHECK_EQ(wr_pages_wait(d), GE_OK);
    CHECK(wr_pages_valid(d));
    CHECK(d->npages > 2);
    d->changes++;
    wt_pause();
    CHECK(!wr_pages_valid(d));
    /* It goes on when the window is in front again, and the status line has
     * the number of the page. */
    tui_win_activate(w);
    wt_pause();
    CHECK(wr_pages_valid(d));
    CHECK_EQ(d->npages, count_pages(&pr_drv_ps, "ref.ps"));
    CHECK(d->npages > 2);
    CHECK_EQ(wr_page_start(d, 2, &pos), GE_OK);
    ed_goto(wt_win()->v, pos);
    wt_drain();
    CHECK(tk_shows(24, "Pg  2"));
    /* The preview shows the document, too. */
    CHECK(d->preview == NULL);
    CHECK_EQ(wt_cmd(CMD_FILE_PREVIEW, NULL), GE_OK);
    CHECK(tui_win_active() == d->preview && d->preview != NULL);
    d->changes++;
    wt_pause();
    CHECK(wr_pages_valid(d));
    wt_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(d->preview == NULL);
    CHECK_EQ(mem_locks(), 0);
    wt_close();
}

/* ---- preview ---- */

/* The first words of the text on a page as the page table has it. */
static const char *words_of(const WrDoc *d, u16 no)
{
    static char buf[24];
    u32 pos = 0;

    CHECK_EQ(wr_page_start(d, no, &pos), GE_OK);
    buf[tx_read(d->tx->text, pos, (u8 *)buf, 12)] = 0;
    return buf;
}

static void test_preview(void)
{
    WrDoc *d;
    TuiWin *w;
    u16 n, i;

    open_filled(70);
    d = wt_win()->d;
    CHECK_EQ(wt_cmd(CMD_FILE_PREVIEW, NULL), GE_OK);
    w = tui_win_active();
    CHECK_STR(tui_win_class(w)->name, "write.preview");
    CHECK(dt_sees("Paragraph 1 of"));
    CHECK(gus_strstr(tui_win_title(w), "page 1", 0) != NULL);
    tk_type('n');
    wt_drain();
    CHECK(gus_strstr(tui_win_title(w), "page 2", 0) != NULL);
    CHECK_EQ(wr_pages_wait(d), GE_OK);
    n = d->npages;
    CHECK(dt_sees(words_of(d, 2)));
    /* Every page, forwards and back. */
    for (i = 3; i <= n; i++) {
        wt_cmd(CMD_PREVIEW_NEXT, NULL);
        CHECK(dt_sees(words_of(d, i)));
    }
    CHECK(!(tui_cmd_state(CMD_PREVIEW_NEXT) & TUI_CS_ENABLED));
    wt_cmd(CMD_PREVIEW_NEXT, NULL);
    CHECK(dt_sees(words_of(d, n)));
    for (i = (u16)(n - 1); i >= 1; i--) {
        wt_cmd(CMD_PREVIEW_PREV, NULL);
        CHECK(dt_sees(words_of(d, i)));
    }
    CHECK_EQ(wt_cmd(CMD_PREVIEW_LAST, NULL), GE_OK);
    CHECK(dt_sees(words_of(d, n)));
    CHECK_EQ(wt_cmd_num(CMD_PREVIEW_GOTO, 2), GE_OK);
    CHECK(dt_sees(words_of(d, 2)));
    wt_cmd(CMD_PREVIEW_FIRST, NULL);
    /* Scrolling to the footer of the page, then over to the next one. */
    for (i = 0; i < 12 && gus_strstr(tui_win_title(w), "page 1", 0); i++)
        wt_cmd(CMD_EDIT_PAGEDOWN, NULL);
    CHECK(i > 1 && i < 12);
    CHECK(gus_strstr(tui_win_title(w), "page 2", 0) != NULL);
    wt_cmd(CMD_PREVIEW_WIDE, NULL);
    CHECK(dt_sees(words_of(d, 2)));
    CHECK(tk_consistent());
    /* It follows the text, and goes with it. */
    CHECK_EQ(doc_undo(d->doc), GE_OK);
    d->edited = 0;
    d->edit_at = os_ticks() - 60000UL;
    wt_drain();
    CHECK(gus_strstr(tui_win_title(w), "page 2", 0) != NULL);
    tui_win_activate(wr_win_of(d)->win);
    d->asked = 1;
    d->drop = 1;
    d->asked_rev = doc_revision(d->doc);
    {
        static const Step no[] = { { 'n', 0, 0 } };

        ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    }
    CHECK_EQ(tui_win_count(), 0);
    wt_close();
}

/* A line too long for the window is marked, and can be seen to its end. */
static void test_sideways(void)
{
    static const char text[] = "%gus write 1\n%page a4 margins=20mm\n"
        "@p Illicit little lilies fill it till it tilts, still little "
        "lilies will fill it, until it is filled to its full limit, all of "
        "it.\n";
    TuiWin *w;
    int y;

    wt_open_mem();
    wt_write("wide.gw", text);
    CHECK_EQ(app_open("wide.gw"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_FILE_PREVIEW, NULL), GE_OK);
    w = tui_win_active();
    y = dt_find("Illicit");
    CHECK(y > 0 && tk_row(y)[tui_win_width(w)] == '>');
    CHECK(strchr(tk_row(y), '<') == NULL && !dt_sees("until it"));
    CHECK_EQ(wt_cmd(CMD_EDIT_RIGHT, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_END, NULL), GE_OK);
    CHECK(tk_row(y)[1] == '<' && strchr(tk_row(y), '>') == NULL);
    CHECK(dt_sees("until it"));
    CHECK(tk_consistent());
    CHECK_EQ(wt_cmd(CMD_EDIT_HOME, NULL), GE_OK);
    CHECK_EQ(dt_find("Illicit"), y);
    wt_close();
}

/* ---- printing and export ---- */

static void finish_job(void)
{
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(app_print_wait(), GE_OK);
    CHECK_EQ(app_printing(), 0);
}

static void test_export(void)
{
    static const struct {
        const char *name, *ref;
        const PrDriver *drv;
    } fmt[] = {
        { "x.ps", "ref.ps", &pr_drv_ps }, { "x.pdf", "ref.pdf", &pr_drv_pdf },
        { "x.prn", "ref.prn", &pr_drv_text }
    };
    WrDoc *d;
    TuiArg a;
    int i;

    open_filled(25);
    d = wt_win()->d;
    memset(&a, 0, sizeof a);
    for (i = 0; i < 3; i++) {
        count_pages(fmt[i].drv, fmt[i].ref);
        a.str = fmt[i].name;
        CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
        /* Typing goes on; the job has a copy. */
        CHECK_EQ(ed_replace_selection(wt_win()->v, (const u8 *)"zz", 2, 0),
                 GE_OK);
        finish_job();
        CHECK(gus_strstr(app_note(0), "Exported", 0) != NULL);
        CHECK_EQ(doc_undo(d->doc), GE_OK);
        CHECK(wt_same(fmt[i].name, fmt[i].ref));
    }
    /* Cancelled: nothing is left behind. */
    a.str = "gone.ps";
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    CHECK(tui_cmd_state(CMD_FILE_CANCELPRINT) & TUI_CS_ENABLED);
    CHECK_EQ(tui_cmd(CMD_FILE_CANCELPRINT, NULL), GE_OK);
    CHECK_EQ(app_printing(), 0);
    CHECK(!wt_exists("gone.ps"));
    /* One after another. */
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    CHECK_EQ(app_printing(), 2);
    CHECK_EQ(app_print_wait(), GE_OK);
    CHECK(!(tui_cmd_state(CMD_FILE_CANCELPRINT) & TUI_CS_ENABLED));
    /* Where there is no directory. */
    a.str = "nodir/x.ps";
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    CHECK(app_print_wait() != GE_OK);
    CHECK_EQ(app_printing(), 0);
    wt_close();
}

/* The total number of pages, for which the text is laid out twice unless
 * the page table is there. */
static void test_count(void)
{
    static const char spec[] = "|&p of &P|";
    u8 op[60];
    WrDoc *d;
    TuiArg a;

    open_filled(25);
    d = wt_win()->d;
    CHECK_EQ(doc_apply(d->doc, op, tx_op_prop(op, sizeof op, "footer", spec),
                       0), GE_OK);
    count_pages(&pr_drv_ps, "ref.ps");
    memset(&a, 0, sizeof a);
    a.str = "two.ps";
    CHECK(!wr_pages_valid(d));
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    finish_job();
    CHECK(wt_same("two.ps", "ref.ps"));
    CHECK_EQ(wr_pages_wait(d), GE_OK);
    a.str = "one.ps";
    CHECK_EQ(tui_cmd(CMD_FILE_EXPORT, &a), GE_OK);
    finish_job();
    CHECK(wt_same("one.ps", "ref.ps"));
    wt_close();
}

#ifdef GUS_UNIX
static char spool_env[] = "GUSLPR=cat > spooled.out";
#endif

/* Prints through the dialog into a file. */
static void test_print(void)
{
    static const Step all[] = { { SK_ENTER, 0, 0 } };
    static const Step second[] = {
        { SK_ALT | 'f', 0, 0 }, { '2', 0, 0 }, { SK_ALT | 't', 0, 0 },
        { '2', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step wrong[] = {
        { SK_ALT | 's', 0, 0 }, { SK_ENTER, 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    const char *text;

    open_filled(25);
#ifdef GUS_UNIX
    putenv(spool_env);
#else
    CHECK_EQ(app_setting_set("printer", "spooled.out"), GE_OK);
#endif
    count_pages(&pr_drv_ps, "ref.ps");
    ASKING(all, tui_cmd(CMD_FILE_PRINT, NULL));
    CHECK_EQ(app_printing(), 0);
    CHECK(gus_strstr(app_note(0), "Printed", 0) != NULL);
    CHECK(wt_same("spooled.out", "ref.ps"));
    ASKING(wrong, tui_cmd(CMD_FILE_PRINT, NULL));
    CHECK_EQ(app_printing(), 0);
    ASKING(second, tui_cmd(CMD_FILE_PRINT, NULL));
    CHECK_EQ(app_printing(), 0);
    text = app_note(0);
    CHECK(gus_strstr(text, "(pages: 1)", 0) != NULL);
    CHECK(!wt_same("spooled.out", "ref.ps"));
    CHECK(gus_strstr(wt_read("spooled.out"), "%!PS", 0) != NULL);
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_setup);
    GT_RUN(test_map);
    GT_RUN(test_behind);
    GT_RUN(test_preview);
    GT_RUN(test_sideways);
    GT_RUN(test_export);
    GT_RUN(test_count);
    GT_RUN(test_print);
    tk_end();
    return GT_END();
}
