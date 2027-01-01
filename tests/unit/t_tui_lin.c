/* t_tui_lin.c -- linear mode (TK-15): what is written for windows, menus,
 * dialogs and messages, byte for byte, as a screen reader hears it. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_dlg.h"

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

static void type(const char *s)
{
    for (; *s; s++)
        tui_key((u8)*s);
    tui_update();
}

/* ---- windows and typing ---- */

static void test_typing(void)
{
    TuiWin *w;

    CHECK(begin());
    w = tk_pane(0, 3, 3, 40, 10, TW_DOC);
    CHECK(w->flags & TW_ZOOMED);
    SAID("Window: PANE0\n");
    type("It");
    SAID("It");
    type(" is.");
    SAID(" is.");
    /* The cursor goes back, a letter comes in between. */
    tui_win_cursor(w, 2, 0, 1);
    SAID("<<<<");
    memcpy(panes[0].line, "Its is.", 7);
    panes[0].len = 7;
    tui_win_invalidate(w, 0, 0, 0, 1);
    tui_win_cursor(w, 3, 0, 1);
    SAID("s is.<<<<");
    /* A message comes below, then the line again. */
    tui_status_msg("Saved");
    SAID("\nSaved\nIts is.<<<<");
    /* Nothing new: nothing is said. */
    tui_damage_all();
    SAID("");
    /* Another row is another line. */
    tui_win_cursor(w, 0, 3, 1);
    tui_update();
    CHECK(strncmp(heard, "\n3aaaa", 6) == 0);
    end();
}

/* ---- menus ---- */

static void bar_said(void)
{
    SAID("Window: PANE0\n1 File\n2 Edit\n3 Window\nMenu 1: File");
}

static void edit_said(void)
{
    SAID("\nMenu 2: Edit");
}

static void items_said(void)
{
    SAID("\n1 Undo  Ctrl+Z\n3 Cut  Ctrl+X\n4 Copy  Ctrl+C\n5 Paste  Ctrl+V\n"
         "6 Select, more\nNumber, letter or arrows, then Enter. Esc leaves.\n"
         "1 Undo  Ctrl+Z");
}

static void copy_said(void)
{
    SAID("\n4 Copy  Ctrl+C");
}

static void test_menu(void)
{
    static const Step s[] = {
        { 0, "\033OP", NULL }, { 0, NULL, bar_said }, { 0, "2", NULL },
        { 0, NULL, edit_said }, { 0, "\r", NULL }, { 0, NULL, items_said },
        { 0, "4", NULL }, { 0, NULL, copy_said }, { 0, "\r", NULL }
    };

    CHECK(begin());
    tk_pane(0, 0, 1, 80, 20, TW_DOC);
    RUN(s);
    CHECK_EQ(panes[0].cmd, CMD_EDIT_COPY);
    SAID("\nWindow: PANE0\n");
    end();
}

/* ---- dialogs ---- */

static void fruit(void *ctx, u16 row, char *buf, u16 size)
{
    static const char *const names[] = { "Apple", "Pear", "Plum" };

    (void)ctx;
    gus_strlcpy(buf, names[row], size);
}

static void tabs_said(void)
{
    SAID("Dialog: Pages\nPage General, 1 of 3");
}

static void name_said(void)
{
    SAID("\nName: ");
}

static void typed_said(void)
{
    SAID("Jo");
}

static void bksp_said(void)
{
    SAID("< <");
}

static void flag_said(void)
{
    SAID("\nFlag: no");
}

static void yes_said(void)
{
    SAID("<<yes");
}

static void ok_said(void)
{
    SAID("\nOK, button");
}

static void where_said(void)
{
    SAID("\nDialog: Pages\nTab Next  Enter OK  Esc Cancel  PF2 Help\n"
         "OK, button");
}

static void read_said(void)
{
    SAID("\nDialog: Pages\nPage General, 1 of 3\nName: J\nFlag: yes\n"
         "OK, button\nCancel, button\nOK, button");
}

static void test_dialog(void)
{
    static const Step s[] = {
        { 0, NULL, tabs_said }, { 0, "\t", NULL }, { 0, NULL, name_said },
        { 0, "Jo", NULL }, { 0, NULL, typed_said }, { 0, "\177", NULL },
        { 0, NULL, bksp_said }, { 0, "\t", NULL }, { 0, NULL, flag_said },
        { 0, " ", NULL }, { 0, NULL, yes_said }, { 0, "\t", NULL },
        { 0, NULL, ok_said }, { 0, "\036", NULL }, { 0, NULL, where_said },
        { 0, "\036", NULL }, { 0, NULL, read_said }, { 0, "\r", NULL }
    };
    TuiDlg *d;

    CHECK(begin());
    d = tui_dlg_create(DLG_TEST_TABS, NULL, NULL);
    SCRIPT(s);
    CHECK_EQ(tui_dlg_run(d), IDOK);
    tui_dlg_free(d);
    end();
}

static void pick_said(void)
{
    SAID("Dialog: Fruit\nChoose one: Pear, 2 of 3");
}

static void plum_said(void)
{
    SAID("\nChoose one: Plum, 3 of 3");
}

static void test_list(void)
{
    static const char *const names[] = { "Apple", "Pear", "Plum" };
    static const Step s[] = {
        { 0, NULL, pick_said }, { 0, "\033[B", NULL }, { 0, NULL, plum_said },
        { 0, "\r", NULL }
    };

    (void)fruit;
    CHECK(begin());
    SCRIPT(s);
    CHECK_EQ(tui_pick("Fruit", names, 3, 1), 2);
    end();
}

static void question_said(void)
{
    SAID("Dialog: Leave\nThe letter is not saved.\nLeave it?\nYes, button");
}

static void no_said(void)
{
    SAID("\nNo, button");
}

static void test_msgbox(void)
{
    static const Step s[] = {
        { 0, NULL, question_said }, { 0, "\t", NULL }, { 0, NULL, no_said },
        { 0, "\r", NULL }
    };

    CHECK(begin());
    SCRIPT(s);
    CHECK_EQ(tui_msgbox("Leave", "The letter is not saved.\nLeave it?",
                        TUI_MB_YESNO), IDNO);
    end();
}

/* ---- the others ---- */

static void day_said(void)
{
    SAID("Dialog: Due\nFriday 13 February 2026");
}

static void next_said(void)
{
    SAID("\nSaturday 14 February 2026");
}

static void test_date(void)
{
    static const Step s[] = {
        { 0, NULL, day_said }, { 0, "\033[C", NULL }, { 0, NULL, next_said },
        { 0, "\r", NULL }
    };
    i32 day = gus_days_from_civil(2026, 2, 13);

    CHECK(begin());
    SCRIPT(s);
    CHECK_EQ(tui_date_pick("Due", &day), 1);
    end();
}

static int item(void *ctx, int i, char *name, u16 nsize, char *help,
                u16 hsize)
{
    static const char *const names[] = { "Range", "Copy" };

    (void)ctx;
    if (i > 1)
        return 0;
    gus_strlcpy(name, names[i], nsize);
    gus_strlcpy(help, i ? "Copy cells" : "Format, Erase", hsize);
    return 1;
}

static void range_said(void)
{
    SAID("1 Range: Format, Erase\n2 Copy: Copy cells\n1 Range: Format, Erase");
}

static void second_said(void)
{
    SAID("\n2 Copy: Copy cells");
}

static void test_hmenu(void)
{
    static const Step s[] = {
        { 0, NULL, range_said }, { 0, "2", NULL }, { 0, NULL, second_said },
        { 0, "\r", NULL }
    };

    CHECK(begin());
    SCRIPT(s);
    CHECK_EQ(tui_hmenu(1, item, NULL, 0), 1);
    end();
}

/* The progress of a task is told in quarters. */
static void test_progress(void)
{
    u16 i;
    u32 from;

    CHECK(begin());
    tui_progress_begin("Save", "Writing");
    for (from = os_ticks(); os_ticks() - from < 330;)
        ;
    for (i = 0; i <= 1000; i = (u16)(i + 10))
        CHECK_EQ(tui_progress_update(i), GE_OK);
    tui_progress_end();
    SAID("Writing 25 %\nWriting 50 %\nWriting 75 %\nWriting 100 %\n");
    end();
}

/* A long line is told in parts around the cursor; a text of several lines is
 * wrapped between words. */
static void test_long(void)
{
    char text[200];
    const char *s;
    int n = 0;

    CHECK(begin());
    memset(text, 'x', 190);
    text[190] = 0;
    tui_line(text, 185, 1);
    CHECK(strlen(heard) <= 160);
    nheard = 0;
    tui_say("one two three four five six seven eight nine ten eleven twelve "
            "thirteen fourteen fifteen sixteen seventeen eighteen");
    tui_update();
    for (s = heard + 1; *s; s++) {
        n = *s == '\n' ? 0 : n + 1;
        CHECK(n < 80);
    }
    end();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_typing);
    GT_RUN(test_menu);
    GT_RUN(test_dialog);
    GT_RUN(test_list);
    GT_RUN(test_msgbox);
    GT_RUN(test_date);
    GT_RUN(test_hmenu);
    GT_RUN(test_progress);
    GT_RUN(test_long);
    tk_end();
    return GT_END();
}
