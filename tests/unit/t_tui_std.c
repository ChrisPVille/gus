/* t_tui_std.c -- the standard dialogs: messages, prompt, list of choices,
 * files, command palette, progress. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_dlg.h"

static TuiDlg *top(void)
{
    return (TuiDlg *)tui_win_data(tui_win_active());
}

/* ---- wrapping ---- */

static void test_wrap(void)
{
    static const struct {
        const char *text;
        const char *lines;      /* each ended by '|' */
    } t[] = {
        { "", "|" }, { "one two", "one two|" },
        { "one two three", "one two|three|" },
        { "one two  three", "one two|three|" },
        { "abcdefghijkl mn", "abcdefgh|ijkl mn|" },
        { "a\nb\n\nc", "a|b||c|" }, { "one two \nx", "one two|x|" },
        { "12345678\nx", "12345678|x|" }, { "one two   ", "one two|" }
    };
    char got[80];
    const char *s, *next;
    u16 i, n;

    for (i = 0; i < GUS_COUNT(t); i++) {
        n = 0;
        for (s = t[i].text; s != NULL; s = next) {
            int len = tui_wrap(s, 8, &next);

            memcpy(got + n, s, len);
            n = (u16)(n + len);
            got[n++] = '|';
        }
        got[n] = 0;
        CHECK_STR(got, t[i].lines);
    }
}

/* ---- messages ---- */

static int ask(int flags, u16 key)
{
    Step s[1];

    memset(s, 0, sizeof s);
    s[0].key = key;
    SCRIPT(s);
    return tui_msgbox("Question", "Is this\na text?", flags);
}

static void see_long(void)
{
    CHECK(dt_sees("This is a longer message about the file REPORT.GW that"));
    CHECK(dt_sees("two lines"));
    CHECK(dt_sees(" Title "));
}

static void see_error(void)
{
    CHECK(dt_sees("Cannot open the file: it was not found."));
    CHECK_EQ(scr_cell(top()->win->client.x0, top()->win->client.y0)->color,
             SCR_ATTR_COLOR(tui_attr(TR_ERROR)));
}

static void gold_msg(void)
{
    dt_gold("tuimsg_vt100");
}

static void test_msgbox(void)
{
    static const Step text[] = {
        { 0, 0, see_long }, { SK_ENTER, 0, 0 }
    };
    static const Step err[] = { { 0, 0, see_error }, { SK_ESC, 0, 0 } };
    static const Step vt[] = { { 0, 0, gold_msg }, { 0, "n", 0 } };
    int i;

    CHECK(tk_open_mem(80, 25));
    CHECK_EQ(ask(TUI_MB_OK, SK_ENTER), IDOK);
    CHECK_EQ(ask(TUI_MB_OK, SK_ESC), IDOK);
    CHECK_EQ(ask(TUI_MB_OKCANCEL, SK_ENTER), IDOK);
    CHECK_EQ(ask(TUI_MB_OKCANCEL, SK_ESC), IDCANCEL);
    CHECK_EQ(ask(TUI_MB_YESNO, SK_ENTER), IDYES);
    CHECK_EQ(ask(TUI_MB_YESNO, 'N'), IDNO);
    CHECK_EQ(ask(TUI_MB_YESNO, 'y'), IDYES);
    CHECK_EQ(ask(TUI_MB_YESNO, SK_ESC), IDNO);
    CHECK_EQ(ask(TUI_MB_YESNOCANCEL, SK_ALT | 'n'), IDNO);
    CHECK_EQ(ask(TUI_MB_YESNOCANCEL, SK_ESC), IDCANCEL);
    SCRIPT(text);
    CHECK_EQ(tui_msgboxf("Title", TUI_MB_OK, "This is a longer message about "
                         "the file %s that does not fit in one line of %d "
                         "characters\nbut in two lines", "REPORT.GW", 60),
             IDOK);
    SCRIPT(err);
    tui_error("open the file", GE_NOTFOUND);
    /* Every status has its own reason. */
    for (i = GE_NOMEM; i >= GE_BUSY; i--) {
        CHECK(*tui_reason(i) != 0);
        CHECK(strcmp(tui_reason(i), tui_reason(i - 1)) != 0);
    }
    CHECK_STR(tui_reason(GE_BUSY), "it is in use");
    CHECK_STR(tui_reason(GE_FORMAT),
              "the file is damaged or of another kind");
    CHECK_STR(tui_reason(5), tui_reason(-99));
    CHECK(tk_consistent());
    tk_close();

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    SCRIPT(vt);
    CHECK_EQ(tui_msgbox("Close", "LETTER.GW has been changed.\n"
                        "Save it before closing?", TUI_MB_YESNOCANCEL),
             IDNO);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- prompt and pick ---- */

static void see_prompt(void)
{
    CHECK(dt_sees("New name:"));
    CHECK(dt_sees("old"));
}

static void test_prompt(void)
{
    static const Step type[] = {
        { 0, 0, see_prompt }, { 'a', 0, 0 }, { 'b', 0, 0 }, { 'c', 0, 0 },
        { 'd', 0, 0 }, { 'e', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step esc[] = { { 'x', 0, 0 }, { SK_ESC, 0, 0 } };
    static const char *const items[] = {
        "first", "second", "a rather longer third choice", "fourth"
    };
    static const Step pick[] = { { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 } };
    char buf[5];

    CHECK(tk_open_mem(80, 25));
    gus_strlcpy(buf, "old", sizeof buf);
    SCRIPT(type);
    CHECK_EQ(tui_prompt("Rename", "&New name:", buf, sizeof buf), IDOK);
    CHECK_STR(buf, "abcd");                 /* as much as fits */
    SCRIPT(esc);
    CHECK_EQ(tui_prompt("Rename", "&New name:", buf, sizeof buf), IDCANCEL);
    CHECK_STR(buf, "abcd");
    SCRIPT(pick);
    CHECK_EQ(tui_pick("Which?", items, 4, 1), 2);
    SCRIPT(esc);
    CHECK_EQ(tui_pick("Which?", items, 4, 0), -1);
    CHECK_EQ(tui_pick("Which?", items, 0, 0), -1);
    CHECK(tk_consistent());
    tk_close();
}

/* ---- files ---- */

static char path[GUS_PATH_MAX];

static void touch(const char *name)
{
    OsFile f = os_open(name, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    if (f >= 0)
        os_close(f);
}

static void make_tree(void)
{
    os_mkdir("fd");
    os_mkdir("fd/letters");
    os_mkdir("fd/archive");
    touch("fd/notes.txt");
    touch("fd/big.gw");
    touch("fd/alpha.gw");
    touch("fd/pic.pcx");
    touch("fd/letters/smith.gw");
    touch("fd/letters/jones.gw");
#ifdef GUS_UNIX
    touch("fd/.secret.gw");
#endif
}

/* Row i of the file list; DOS has its own idea of capitals. */
static int row_is(u16 i, const char *text)
{
    const Ctl *c = &top()->ctl[tui_dlg_index(top(), ID_FILE_LIST)];
    int same = gus_stricmp(tui_ctl_row(c, i), text) == 0;

    if (!same)
        printf("row %d: \"%s\", not \"%s\"\n", (int)i, tui_ctl_row(c, i),
               text);
    return same;
}

static int name_is(const char *text)
{
    char buf[80];

    tui_dlg_get_text(top(), ID_FILE_NAME, buf, sizeof buf);
    return gus_stricmp(buf, text) == 0;
}

/* 1 if the path chosen is absolute and ends like this. */
static int chose(const char *end)
{
    u16 n = (u16)strlen(path), k = (u16)strlen(end);
    int ok = n > k && gus_stricmp(path + n - k, end) == 0 &&
        (path[0] == '/' || path[1] == ':') && strstr(path, "..") == NULL;

    if (!ok)
        printf("path: %s\n", path);
    return ok;
}

static void see_top(void)
{
    CHECK(row_is(0, "../") && row_is(1, "archive/") &&
          row_is(2, "letters/") && row_is(3, "alpha.gw") &&
          row_is(4, "big.gw") && row_is(5, ""));
    CHECK(name_is(""));
}

static void see_letters(void)
{
    CHECK(row_is(0, "../") && row_is(1, "jones.gw") &&
          row_is(2, "smith.gw") && row_is(3, ""));
}

static void see_back(void)
{
    see_top();
    CHECK_EQ(tui_dlg_get_sel(top(), ID_FILE_LIST), 2);  /* letters */
}

static void see_smith(void)
{
    CHECK(name_is("smith.gw"));
}

static void see_all(void)
{
    CHECK(row_is(5, "notes.txt") && row_is(6, "pic.pcx") && row_is(7, ""));
}

static void see_dirs(void)
{
    CHECK(row_is(0, "../") && row_is(1, "archive/") &&
          row_is(2, "letters/") && row_is(3, ""));
}

static void see_replace(void)
{
    CHECK(dt_sees("exists already."));
    CHECK(dt_sees("Replace it?"));
}

static void see_missing(void)
{
    CHECK(dt_sees("Cannot open nope: it was not found."));
}

static void gold_file(void)
{
    /* The real place depends on where the test runs. */
    tui_dlg_set_text(top(), ID_FILE_DIR, "In /home/smith/fd");
    dt_gold("tuifile_vt100");
}

static int file(const char *start, const char *exts, int mode)
{
    gus_strlcpy(path, start, sizeof path);
    return tui_file_dialog("Open", path, sizeof path, exts, mode);
}

/* Steps that type a text. */
static Step typed[80];

static void type_in(const char *text)
{
    int n = 0;

    memset(typed, 0, sizeof typed);
    for (; *text; text++)
        typed[n++].key = (u16)(*text == '\n' ? SK_ENTER :
                               *text == '\t' ? SK_TAB :
                               *text == '\033' ? SK_ESC : *text);
    tk_step = typed;
    tk_left = n;
}

static void test_open(void)
{
    static const Step walk[] = {
        { 0, 0, see_top }, { SK_ALT | 'l', 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_letters },
        { SK_ENTER, 0, 0 }, { 0, 0, see_back }, { SK_ENTER, 0, 0 },
        { SK_END, 0, 0 }, { 0, 0, see_smith }, { SK_ENTER, 0, 0 }
    };
    static const Step all[] = { { 0, 0, see_all }, { SK_ESC, 0, 0 } };
    static const Step dirs[] = { { 0, 0, see_dirs }, { SK_ENTER, 0, 0 } };
    static const Step missing[] = {
        { 'n', 0, 0 }, { 'o', 0, 0 }, { 'p', 0, 0 }, { 'e', 0, 0 },
        { SK_ENTER, 0, 0 }, { 0, 0, see_missing }, { SK_ENTER, 0, 0 },
        { SK_ESC, 0, 0 }
    };
    static const Step gold[] = { { 0, 0, gold_file }, { 0, "\033", 0 } };
    char full[GUS_PATH_MAX];
    char small[8];

    make_tree();
    CHECK(tk_open_mem(80, 25));
    SCRIPT(walk);
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/letters/smith.gw"));
    SCRIPT(all);
    CHECK_EQ(file("fd", NULL, TUI_FD_OPEN), IDCANCEL);
    CHECK_STR(path, "fd");
    SCRIPT(all);
    CHECK_EQ(file("fd/letters/..", "txt;gw;pcx", TUI_FD_OPEN), IDCANCEL);
    SCRIPT(missing);
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDCANCEL);
    /* Typed: a name without extension, paths, a directory to look into. */
    type_in("big\n");
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/big.gw"));
    type_in("letters/../letters//jones.gw\n");
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/letters/jones.gw"));
    type_in("letters/\n../notes.txt\n");
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/notes.txt"));
    CHECK_EQ(os_path_abs(full, sizeof full, "fd/pic.pcx"), GE_OK);
    gus_strlcat(full, "\n", sizeof full);
    if (strlen(full) < GUS_COUNT(typed)) {
        type_in(full);
        CHECK_EQ(file("", "gw", TUI_FD_OPEN), IDOK);
        CHECK(chose("/fd/pic.pcx"));
    }
    /* A file as the start: its name is in the field. */
    type_in("\n");
    CHECK_EQ(file("fd/big.gw", "gw", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/big.gw"));
    /* Directories only. */
    SCRIPT(dirs);
    CHECK_EQ(file("fd", NULL, TUI_FD_DIR), IDOK);
    CHECK(chose("/fd"));
    type_in("letters\n");
    CHECK_EQ(file("fd", NULL, TUI_FD_DIR), IDOK);
    CHECK(chose("/fd/letters"));
    /* The caller's buffer is too small for the choice. */
    gus_strlcpy(small, "fd", sizeof small);
    type_in("big\n\n\033");
    CHECK_EQ(tui_file_dialog("Open", small, sizeof small, "gw", TUI_FD_OPEN),
             IDCANCEL);
    CHECK_STR(small, "fd");
    CHECK(tk_consistent());
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    SCRIPT(gold);
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDCANCEL);
    tk_close();
}

static void test_save(void)
{
    static const Step over[] = {
        { 'b', 0, 0 }, { 'i', 0, 0 }, { 'g', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_replace }, { 'n', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_replace }, { 'y', 0, 0 }
    };

    CHECK(tk_open_mem(80, 25));
    type_in("new\n");
    CHECK_EQ(file("fd", "gw;txt", TUI_FD_SAVE), IDOK);
    CHECK(chose("/fd/new.gw"));
    type_in("new.txt\n");
    CHECK_EQ(file("fd", "gw;txt", TUI_FD_SAVE), IDOK);
    CHECK(chose("/fd/new.txt"));
    type_in("new\n");
    CHECK_EQ(file("fd", NULL, TUI_FD_SAVE), IDOK);
    CHECK(chose("/fd/new"));
    SCRIPT(over);
    CHECK_EQ(file("fd", "gw", TUI_FD_SAVE), IDOK);
    CHECK(chose("/fd/big.gw"));
    /* The name offered is that of a file not yet there. */
    type_in("\n");
    CHECK_EQ(file("fd/letters/fresh.gw", "gw", TUI_FD_SAVE), IDOK);
    CHECK(chose("/fd/letters/fresh.gw"));
    tk_close();
}

/* More entries than fit. */
#ifdef GUS_HOST
static void see_cut(void)
{
    CHECK(dt_sees("There are more: type the name"));
    CHECK(row_is(0, "../"));
}

static void test_many(void)
{
    static const Step s[] = { { 0, 0, see_cut }, { SK_ESC, 0, 0 } };
    char name[60];
    int i;

    os_mkdir("many");
    for (i = 0; i < 600; i++) {
        gus_fmt(name, sizeof name,
                "many/a_long_file_name_to_fill_the_block_%05d.gw", i);
        touch(name);
    }
    CHECK(tk_open_mem(80, 25));
    SCRIPT(s);
    CHECK_EQ(file("many", NULL, TUI_FD_OPEN), IDCANCEL);
    tk_close();
}
#endif

/* ---- the palette ---- */

/* Rows of the list when the search is done. */
static u16 row_cmds(void)
{
    while (top()->idle(top()->ctx))
        ;
    tui_update();
    return top()->ctl[tui_dlg_index(top(), ID_PAL_LIST)].lv.count;
}

static void see_every(void)
{
    CHECK_EQ(row_cmds(), tui_cmd_count());
}

static void see_zoom(void)
{
    CHECK_EQ(row_cmds(), 1);
    CHECK(dt_sees("Zoom"));
    CHECK(dt_sees("window.zoom"));
    CHECK(dt_sees("Ctrl+F10"));
}

static void see_tile(void)
{
    CHECK_EQ(row_cmds(), 1);
    CHECK(dt_sees("Tile Windows"));
    CHECK(!dt_sees("Cascade"));
}

static void see_windows(void)
{
    CHECK(row_cmds() >= 9);
    CHECK(dt_sees("Cascade"));
}

static void see_ask(void)
{
    CHECK(dt_sees("Argument:"));
}

/* The first slice is shown at once, the rest as idle work finds it; what is
 * chosen meanwhile stays chosen. */
static void see_grow(void)
{
    Ctl *c = &top()->ctl[tui_dlg_index(top(), ID_PAL_LIST)];
    u16 was;
    int more;

    CHECK(c->lv.count > 1 && c->lv.count < tui_cmd_count() / 2);
    CHECK_EQ(c->lv.sel, 1);
    do {
        was = c->lv.count;
        more = top()->idle(top()->ctx);
        CHECK(c->lv.count >= was && c->lv.count <= was + tui_pal_slice);
        tui_update();
        CHECK(tk_consistent());
    } while (more);
    CHECK(c->lv.count > c->lv.h);       /* the scroll bar came */
    CHECK_EQ(c->lv.sel, 1);
}

static void gold_pal(void)
{
    CHECK(row_cmds() >= 2);
    CHECK(tk_consistent());
    dt_gold("tuipal_vt100");
}

static u16 seen_cmd;
static char seen_arg[40];

static int handler(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd != CMD_FILE_OPEN && cmd != CMD_FILE_SAVE)
        return GE_UNSUPPORTED;
    seen_cmd = cmd;
    gus_strlcpy(seen_arg, arg->str != NULL ? arg->str : "", sizeof seen_arg);
    return GE_OK;
}

static void test_palette(void)
{
    static const Step zoom[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 0, 0, see_every }, { 'Z', 0, 0 },
        { 'o', 0, 0 }, { 'o', 0, 0 }, { 0, 0, see_zoom }, { SK_ENTER, 0, 0 }
    };
    static const Step back[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'w', 0, 0 }, { 'i', 0, 0 },
        { 'n', 0, 0 }, { 'd', 0, 0 }, { 'o', 0, 0 }, { 'w', 0, 0 },
        { '.', 0, 0 }, { 0, 0, see_windows }, { 't', 0, 0 },
        { 0, 0, see_tile }, { SK_BKSP, 0, 0 }, { 0, 0, see_windows },
        { SK_ESC, 0, 0 }
    };
    static const Step arg[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'n', 0, 0 }, { '.', 0, 0 },
        { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 }, { 'f', 0, 0 }, { 'i', 0, 0 },
        { 'l', 0, 0 }, { 'e', 0, 0 }, { '.', 0, 0 }, { 'o', 0, 0 },
        { SK_ENTER, 0, 0 }, { 0, 0, see_ask }, { 'A', 0, 0 },
        { '.', 0, 0 }, { 'G', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step down[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'f', 0, 0 }, { 'i', 0, 0 },
        { 'l', 0, 0 }, { 'e', 0, 0 }, { '.', 0, 0 }, { 's', 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_UP, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step gold[] = {
        { 0, "\033OS", 0 }, { 0, "window.", 0 }, { 0, 0, gold_pal },
        { 0, "\033", 0 }
    };
    static const Step slow[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'e', 0, 0 }, { SK_DOWN, 0, 0 },
        { 0, 0, see_grow }, { SK_ESC, 0, 0 }
    };
    TuiWin *w;

    CHECK(tk_open_mem(80, 25));
    tui_cmd_handler(handler, NULL, NULL);
    w = tk_pane(0, 5, 3, 40, 10, TW_DOC);
    RUN(zoom);
    CHECK(w->flags & TW_ZOOMED);
    RUN(back);
    CHECK(w->flags & TW_ZOOMED);
    CHECK_EQ(panes[0].chars, 0);
    RUN(arg);
    CHECK_EQ(seen_cmd, CMD_FILE_OPEN);
    CHECK_STR(seen_arg, "A.G");
    RUN(down);
    CHECK_EQ(seen_cmd, CMD_FILE_SAVE);
    /* A command with its argument in one line. */
    type_in("file.open \"My File\"\n");
    tui_palette();
    CHECK_EQ(seen_cmd, CMD_FILE_OPEN);
    CHECK_STR(seen_arg, "My File");
    type_in("nonsense\n\033");
    tui_palette();
    /* Many more commands than are looked at at once: with Enter before the
     * search is done, and with idle time. */
    tui_pal_slice = 3;
    RUN(down);
    CHECK_EQ(seen_cmd, CMD_FILE_SAVE);
    RUN(zoom);
    RUN(back);
    RUN(slow);
    tui_pal_slice = 60;
    CHECK(tk_consistent());
    tk_close();

    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    tk_pane(0, 0, 1, 80, 22, TW_DOC);
    RUN(gold);
    tk_close();
}

/* ---- progress ---- */

static void test_progress(void)
{
    u16 n = 0;
    int r = GE_OK;
    u32 t, first = 0;
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    CHECK_EQ(tui_progress_update(100), GE_OK);      /* without begin */
    /* A short task: no box, and typing ahead is not lost. */
    tui_progress_begin("Saving", "LETTER.GW");
    tk_key('q');
    CHECK_EQ(tui_progress_update(500), GE_OK);
    CHECK(!dt_sees("Saving"));
    tui_progress_end();
    tk_drain();
    CHECK_EQ(p->last, 'q');
    /* A long one. */
    tui_progress_begin("Saving", "LETTER.GW");
    tui_progress_begin("Within", "a task");
    t = os_ticks();
    while (os_ticks() - t < 3000 && r == GE_OK) {
        r = tui_progress_update((u16)(n < 990 ? n + 1 : n));
        if (first == 0 && dt_sees("Saving"))
            first = os_ticks() - t;
        if (first && ++n == 5) {
            CHECK(dt_sees("LETTER.GW"));
            CHECK(!dt_sees("Within"));
            CHECK(tui_win_active() == tui_win_first());
            CHECK_EQ(p->blur, 0);
            tui_progress_update(700);
            CHECK(dt_sees(" 70%"));
            tk_key('x');
            tk_key(SK_ESC);
        }
    }
    CHECK(first >= 300);
    CHECK_EQ(r, GE_CANCEL);
    CHECK_EQ(tui_progress_update(800), GE_CANCEL);  /* it stays so */
    tui_progress_end();
    CHECK(tui_wins->flags & TW_POPUP);              /* the outer one */
    tui_progress_end();
    tui_progress_end();                             /* one too many */
    CHECK(tk_consistent());
    CHECK(!dt_sees("Saving"));
    tk_drain();
    CHECK_EQ(p->last, 'q');                         /* x was dropped */
    tui_progress_begin("Again", "x");
    CHECK_EQ(tui_progress_update(1), GE_OK);
    tui_progress_end();
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_wrap);
    GT_RUN(test_msgbox);
    GT_RUN(test_prompt);
    GT_RUN(test_open);
    GT_RUN(test_save);
#ifdef GUS_HOST
    GT_RUN(test_many);
#endif
    GT_RUN(test_palette);
    GT_RUN(test_progress);
    tk_end();
    return GT_END();
}
