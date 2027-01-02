/* t_tui_std.c -- the standard dialogs: messages, prompt, list of choices,
 * files, command palette, progress. */
#include "gus.h"
#include "gusio.h"
#include "gtest.h"
#include "tui_dt.h"
#include "tui_dlg.h"
#include "tui_int.h"
#include "t_hog.h"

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

static void m_third(void)
{
    const int x = tui_wins->client.x0 + 4, y = tui_wins->client.y0 + 3;

    tk_mouse(SM_PRESS, 1, x, y);
    tk_mouse(SM_RELEASE, 1, x, y);
}

/* Let go elsewhere, the row is only selected. */
static void m_slide(void)
{
    const int x = tui_wins->client.x0 + 4, y = tui_wins->client.y0 + 3;

    tk_mouse(SM_PRESS, 1, x, y);
    tk_mouse(SM_RELEASE, 1, x, y + 10);
}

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
    static const Step click[] = { { 0, 0, m_third } };
    static const Step slide[] = { { 0, 0, m_slide }, { SK_ESC, 0, 0 } };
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
    SCRIPT(click);                          /* one click chooses (OWN-03) */
    CHECK_EQ(tui_pick("Which?", items, 4, 0), 2);
    SCRIPT(slide);
    CHECK_EQ(tui_pick("Which?", items, 4, 0), -1);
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

/* Row i of the file list; DOS has its own idea of capitals and separators. */
static int row_is(u16 i, const char *name)
{
    const Ctl *c = &top()->ctl[tui_dlg_index(top(), ID_FILE_LIST)];
    char text[40];
    int same;

    gus_strlcpy(text, name, sizeof text);
    (void)os_path_show(text);
    same = gus_stricmp(tui_ctl_row(c, i), text) == 0;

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

static void see_whole(void)
{
    CHECK(dt_sees("nosuchfile.gw: it was not found."));
}

static void gold_file(void)
{
    dt_gold_in("tuifile_vt100", "In /home/smith/fd");
}

static int file(const char *start, const char *exts, int mode)
{
    gus_strlcpy(path, start, sizeof path);
    return tui_file_dialog("Open", path, sizeof path, exts, mode);
}

/* Steps that type a text. */
static Step typed[120];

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

static void hog_all(void)
{
    hog(40);
}

/* A directory that cannot be read for want of memory is not entered. */
static void test_open_no_memory(void)
{
    static const Step s[] = {
        { 0, 0, see_top }, { SK_ALT | 'l', 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { 0, 0, hog_all }, { SK_ENTER, 0, 0 },
        { 0, 0, unhog }, { SK_ENTER, 0, 0 }, { 0, 0, see_letters }, { SK_ESC, 0, 0 }
    };

    make_tree();
    CHECK(tk_open_mem(80, 25));
    SCRIPT(s);
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDCANCEL);
    tk_close();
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
    /* Without an ending: those of the program, in their order; a name that is
     * there as it is, and one with an ending, are what they are (UX2-018). */
    type_in("notes\n");
    CHECK_EQ(file("fd", "gw;md;txt", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/notes.txt"));
    type_in("letters/jones\n");
    CHECK_EQ(file("fd", "*;gc;gw;txt", TUI_FD_OPEN), IDOK);
    CHECK(chose("/fd/letters/jones.gw"));
    type_in("none\n\n\033");
    CHECK_EQ(file("fd", "*;gc;gw;txt", TUI_FD_OPEN), IDCANCEL);
    type_in("big.\n\n\033");
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDCANCEL);
    SCRIPT(all);                        /* and all files are shown */
    CHECK_EQ(file("fd", "*;gw", TUI_FD_OPEN), IDCANCEL);
    /* The message has the whole of a long name. */
    type_in("letters/../letters/../letters/../letters/../letters/../letters/"
            "../letters/../letters/../nosuchfile.gw\n");
    typed[tk_left++].fn = see_whole;
    typed[tk_left++].key = SK_ENTER;
    typed[tk_left++].key = SK_ESC;
    CHECK_EQ(file("fd", "gw", TUI_FD_OPEN), IDCANCEL);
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
    /* Where the next one may begin. */
    CHECK_EQ(os_path_abs(full, sizeof full, "fd/letters"), GE_OK);
    CHECK(tui_file_last != NULL && gus_stricmp(tui_file_last, full) == 0);
    tui_file_at(NULL);
    CHECK(tui_file_last == NULL);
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
    tui_file_at(NULL);
    tk_close();
}

/* ---- the export dialog ---- */

static TuiExport xp;

static int xport(const char *start)
{
    gus_strlcpy(path, start, sizeof path);
    xp.title = STR_TEST_EXPORT;
    return tui_export_dialog(&xp, path, sizeof path);
}

/* The name in the field and the type chosen; options that show. */
static void sees_x(const char *name, int type, int id)
{
    static const int opt[] = {
        ID_X_SMALL, ID_X_ALL, ID_X_WIDTH, ID_X_DOT, ID_X_FORM, ID_X_VIEW
    };
    char buf[GUS_PATH_MAX];
    TuiDlg *d = top();
    int i;

    tui_dlg_get_text(d, ID_FILE_NAME, buf, sizeof buf);
    CHECK_STR(buf, name);
    CHECK_EQ(tui_dlg_get_sel(d, ID_X_TYPE), type);
    for (i = 0; i < (int)GUS_COUNT(opt); i++)
        CHECK_EQ(!(d->ctl[tui_dlg_index(d, opt[i])].st & CS_HIDDEN),
                 opt[i] == id);
}

static void see_pdf(void) { sees_x("out.pdf", 0, ID_X_SMALL); }
static void see_ps(void) { sees_x("out.ps", 1, 0); }
static void see_csv(void) { sees_x("out.csv", 4, ID_X_ALL); }
static void see_bmp(void) { sees_x("out.bmp", 5, ID_X_DOT); }
static void see_typed(void) { sees_x("a.md", 3, 0); }
static void see_cased(void) { sees_x("A.CSV", 4, ID_X_ALL); }
static void see_own(void) { sees_x("a.dat", 4, ID_X_ALL); }
static void see_printer(void) { sees_x("a.txt", 2, 0); }
static void see_wide(void) { sees_x("a.txt", 1, ID_X_WIDTH); }

static void see_out(void) { sees_x("out.bmp", 5, ID_X_DOT); }

static void m_type(const char *name)
{
    const int y = dt_find(name);

    tk_mouse(SM_PRESS, 1, (int)(strstr(tk_row(y), name) - tk_row(y)), y);
    tk_mouse(SM_RELEASE, 1, (int)(strstr(tk_row(y), name) - tk_row(y)), y);
}

static void m_md(void) { m_type("Markdown"); }
static void m_ps(void) { m_type("PostScript"); }
static void see_md(void) { sees_x("out.md", 3, 0); }

static void gold_x(void)
{
    dt_gold_in("tuiexport_vt100", "In /home/smith/fd");
}

static void test_export(void)
{
    /* The name follows the type: Up and Down in the field choose it. */
    static const Step walk[] = {
        { 0, 0, see_pdf }, { SK_DOWN, 0, 0 }, { 0, 0, see_ps },
        { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { 0, 0, see_csv }, { SK_ALT | 'h', 0, 0 }, { SK_ALT | 't', 0, 0 },
        { SK_DOWN, 0, 0 }, { 0, 0, see_bmp }, { SK_UP, 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    /* The type follows the name; an extension that is no type's stays. */
    static const Step name[] = {
        { 'a', 0, 0 }, { '.', 0, 0 }, { 'm', 0, 0 }, { 'd', 0, 0 },
        { 0, 0, see_typed },
        { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 },
        { SK_BKSP, 0, 0 }, { 'A', 0, 0 }, { '.', 0, 0 }, { 'C', 0, 0 },
        { 'S', 0, 0 }, { 'V', 0, 0 },
        { 0, 0, see_cased }, { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 },
        { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 }, { SK_BKSP, 0, 0 },
        { 'a', 0, 0 }, { '.', 0, 0 }, { 'd', 0, 0 }, { 'a', 0, 0 },
        { 't', 0, 0 }, { 0, 0, see_own }, { SK_DOWN, 0, 0 },
        { SK_UP, 0, 0 }, { 0, 0, see_own }, { SK_ENTER, 0, 0 }
    };
    static const Step bare[] = {
        { SK_DOWN, 0, 0 }, { 'b', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step printer[] = {
        { 'a', 0, 0 }, { '.', 0, 0 }, { 't', 0, 0 }, { 'x', 0, 0 },
        { 't', 0, 0 },
        { 0, 0, see_printer }, { SK_ESC, 0, 0 }
    };
    static const Step wide[] = {
        { 0, 0, see_wide }, { SK_ALT | 'r', 0, 0 }, { SK_CTRL | 'A', 0, 0 },
        { SK_DEL, 0, 0 }, { '9', 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 },                 /* refused: 20 to 250 */
        { '9', 0, 0 }, { '0', 0, 0 }, { SK_ENTER, 0, 0 }    /* replaces it */
    };
    /* A drop-down of the options: Space opens it, Enter takes the line, and on
     * the closed one it is OK. */
    static const Step size[] = {
        { SK_ALT | 'z', 0, 0 }, { ' ', 0, 0 }, { SK_HOME, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_out },
        { SK_ENTER, 0, 0 }
    };
    /* A click chooses a type, a double click is OK. */
    static const Step mouse[] = {
        { 0, 0, m_md }, { 0, 0, see_md }, { 0, 0, m_ps }, { 0, 0, see_ps },
        { 0, 0, m_ps }
    };
    /* The set of a text, which the next dialog and the writers know. */
    static const Step sets[] = {
        { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { 0, 0, see_csv },
        { SK_ALT | 's', 0, 0 }, { ' ', 0, 0 }, { SK_HOME, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 },
        { SK_ENTER, 0, 0 }
    };
    static const Step gold[] = { { 0, 0, gold_x }, { 0, "\033", 0 } };

    CHECK(tk_open_mem(80, 25));
    xp.types = STR_TEST_TYPES;
    xp.opts = TUI_XO_ROWS | TUI_XO_SMALL | TUI_XO_DOTS | TUI_XO_WIDTH;
    SCRIPT(walk);
    CHECK_EQ(xport("fd/out.pdf"), IDOK);
    CHECK(chose("/fd/out.csv"));
    CHECK_STR(xp.ext, "csv");
    CHECK_EQ(xp.all, 1);
    /* The chosen type counts, not the name. */
    SCRIPT(name);
    CHECK_EQ(xport("fd/out"), IDOK);
    CHECK(chose("/fd/a.dat"));
    CHECK_STR(xp.ext, "csv");
    xp.type = 0;
    SCRIPT(bare);
    CHECK_EQ(xport("fd/out"), IDOK);
    CHECK(chose("/fd/b.ps"));
    CHECK_EQ(xp.type, 1);
    CHECK_EQ(xp.all, 0);
    SCRIPT(printer);
    CHECK_EQ(xport("fd/out"), IDCANCEL);
    xp.type = 0;
    CHECK_EQ(io_text_no, IO_TEXT_UTF8);
    SCRIPT(sets);
    CHECK_EQ(xport("fd/out.pdf"), IDOK);
    CHECK(chose("/fd/out.csv"));
    CHECK_EQ(io_text_no, 2);            /* code page 437 */
    io_text_no = IO_TEXT_UTF8;
    xp.type = 5;
    SCRIPT(size);
    CHECK_EQ(xport("fd/out"), IDOK);
    CHECK(chose("/fd/out.bmp"));
    CHECK_EQ(xp.dots, 1);
    xp.type = 0;
    SCRIPT(mouse);
    CHECK_EQ(xport("fd/out"), IDOK);
    CHECK(chose("/fd/out.ps"));
    xp.types = STR_TEST_TEXTS;
    xp.type = 1;
    xp.width = 72;
    SCRIPT(wide);
    CHECK_EQ(xport("fd/a"), IDOK);
    CHECK(chose("/fd/a.txt"));
    CHECK_EQ(xp.width, 90);
    CHECK_EQ(tk_left, 0);
    CHECK(tk_consistent());
    tk_close();
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    xp.types = STR_TEST_TYPES;
    xp.opts |= TUI_XO_VIEW;
    xp.views = STR_TEST_VIEWS;
    xp.type = 4;
    xp.all = 1;
    SCRIPT(gold);
    CHECK_EQ(xport("fd/out"), IDCANCEL);
    tui_file_at(NULL);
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
    CHECK(!dt_sees("window.zoom"));     /* names for people only */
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

static void see_macro(void)
{
    CHECK(dt_sees("Record Macro") && dt_sees("Name of the macro:"));
    CHECK(!dt_sees("Argument"));
}

/* The first slice is shown at once, the rest as idle work finds it; what is
 * chosen meanwhile stays chosen. */
static void see_grow(void)
{
    Ctl *c = &top()->ctl[tui_dlg_index(top(), ID_PAL_LIST)];
    u16 was;
    int more;

    CHECK(c->lv.count > 1);     /* how far it is by now is not for us to say */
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
    /* A macro is asked for by its name (UX2-011). */
    static const Step macro[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'd', 0, 0 }, { ' ', 0, 0 },
        { 'm', 0, 0 }, { 'a', 0, 0 }, { 'c', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_macro }, { SK_ESC, 0, 0 }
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
    RUN(macro);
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

/* ---- what the usage statistics are told ---- */

static u8 nwatched;
static int watched_what;
static u32 watched_n;

static void watch(int what, u32 n, const char *file)
{
    (void)file;
    nwatched++;
    watched_what = what;
    watched_n = n;
}

/* A letter costs them nothing: they are not even called. */
static void test_watch(void)
{
    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    nwatched = 0;
    tui_watch = watch;
    tk_key('a');
    tk_key('b');
    tk_drain();
    CHECK_EQ(panes[0].last, 'b');
    CHECK_EQ(nwatched, 0);
    tui_cmd_user(CMD_APP_REDRAW, NULL);
    CHECK(nwatched == 1 && watched_what == TUI_W_CMD &&
          watched_n == CMD_APP_REDRAW);
    /* A task is timed if it has shown its box. */
    tui_progress_begin("Short", "x");
    CHECK_EQ(tui_progress_update(1), GE_OK);
    tui_progress_end();
    CHECK_EQ(nwatched, 1);
    tui_progress_begin("Saving", "x");
    while (!dt_sees("Saving"))
        CHECK_EQ(tui_progress_update(1), GE_OK);
    tui_progress_end();
    CHECK(nwatched == 2 && watched_what == TUI_W_TASK && watched_n >= 300);
    /* Its text may change while it is there. */
    tui_progress_begin("Getting", "first");
    tui_progress_text("second");
    while (!dt_sees("Getting"))
        CHECK_EQ(tui_progress_update(1), GE_OK);
    CHECK(dt_sees("second") && !dt_sees("first"));
    tui_progress_text("third");
    (void)tui_progress_update(2);
    tui_update();
    CHECK(dt_sees("third") && !dt_sees("second"));
    tui_progress_end();
    tui_watch = NULL;
    tk_close();
}

#ifndef GUS_DOS
/* A long step waits until nobody has typed for the time it says. */
static void test_paused(void)
{
    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    tk_type('a');
    CHECK(!tui_paused(5000));
    os_sleep(700);
    (void)tui_step(0);
    CHECK(tui_paused(600) && !tui_paused(5000));
    tk_type('b');
    CHECK(!tui_paused(600));
    tk_close();
}
#endif

/* The clock of the progress box in these tests: how long the machine takes for
 * an update does not matter. */
static u32 now_ms;

static u32 test_clock(void)
{
    return now_ms;
}

static int update_after(u16 ms, u16 permille)
{
    now_ms += ms;
    return tui_progress_update(permille);
}

static void test_progress(void)
{
    Pane *p = &panes[0];

    tui_progress_clock = test_clock;
    now_ms = 0xFFFFFF00UL;                          /* it may wrap around */
    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    CHECK_EQ(tui_progress_update(100), GE_OK);      /* without begin */
    /* A short task: no box, and typing ahead is not lost. */
    tui_progress_begin("Saving", "LETTER.GW");
    tk_key('q');
    CHECK_EQ(update_after(299, 500), GE_OK);
    CHECK(!dt_sees("Saving"));
    tui_progress_end();
    tk_drain();
    CHECK_EQ(p->last, 'q');
    /* A long one. */
    tui_progress_begin("Saving", "LETTER.GW");
    tui_progress_begin("Within", "a task");
    CHECK_EQ(update_after(299, 10), GE_OK);
    CHECK(!dt_sees("Saving"));
    CHECK_EQ(update_after(1, 10), GE_OK);
    CHECK(dt_sees("Saving"));
    CHECK(dt_sees("LETTER.GW"));
    CHECK(dt_sees(" 1%"));
    CHECK(!dt_sees("Within"));
    CHECK(tui_win_active() == tui_win_first());
    CHECK_EQ(p->blur, 0);
    CHECK_EQ(update_after(249, 600), GE_OK);        /* too soon for it */
    CHECK(!dt_sees(" 60%"));
    CHECK_EQ(update_after(1, 700), GE_OK);
    CHECK(dt_sees(" 70%"));
    tk_key('x');
    tk_key(SK_ESC);
    CHECK_EQ(update_after(0, 700), GE_CANCEL);
    CHECK_EQ(tui_progress_update(800), GE_CANCEL);  /* it stays so */
    tui_progress_end();
    CHECK(tui_wins->flags & TW_POPUP);              /* the outer one */
    tui_progress_end();
    tui_progress_end();                             /* one too many */
    CHECK(tk_consistent());
    CHECK(!dt_sees("Saving"));
    tk_drain();
    CHECK_EQ(p->last, 'x');                         /* x was kept */
    CHECK_EQ(p->len, 2);
    /* Nearly over when the box could come: there is none, unless it takes its
     * time. */
    tui_progress_begin("Nearly", "x");
    CHECK_EQ(update_after(400, 900), GE_OK);
    CHECK_EQ(update_after(1599, 900), GE_OK);
    CHECK(!dt_sees("Nearly"));
    CHECK_EQ(update_after(1, 900), GE_OK);
    CHECK(dt_sees("Nearly"));
    tui_progress_end();
    tui_progress_begin("Again", "x");
    CHECK_EQ(tui_progress_update(1), GE_OK);
    tui_progress_end();
    tk_close();
    tui_progress_clock = os_ticks;
}

/* ---- keys typed under a box ---- */

static void type(const char *s)
{
    for (; *s; s++)
        tk_key((u8)*s);
}

/* A task that takes long enough for its box, while before is typed until the
 * box is there and under later. */
static void task(const char *before, const char *under)
{
    const u32 t = os_ticks();

    tui_progress_begin("Saving", "LETTER.GW");
    type(before);
    CHECK_EQ(tui_progress_update(10), GE_OK);
    while (os_ticks() - t < 400)
        ;
    CHECK_EQ(tui_progress_update(20), GE_OK);
    CHECK(dt_sees("Saving"));
    type(under);
    CHECK_EQ(tui_progress_update(30), GE_OK);
    tui_progress_end();
}

static int line_is(const Pane *p, const char *s)
{
    const int same = p->len == strlen(s) && memcmp(p->line, s, p->len) == 0;

    if (!same)
        printf("  got '%.*s'\n", p->len, p->line);
    return same;
}

/* What the box looks like, and what a step of it costs on the line. */
static void test_progress_vt100(void)
{
    u32 n;
    u16 i;

    tui_progress_clock = test_clock;
    CHECK(tk_open_tty("vt100", 80, 24, 38400UL));
    dt_prose();
    tui_progress_begin("Export", "Writing the file ...");
    CHECK_EQ(update_after(300, 0), GE_OK);
    CHECK_EQ(update_after(300, 420), GE_OK);
    dt_gold("progress_vt100");
    n = scr_bytes_out();
    CHECK_EQ(update_after(300, 450), GE_OK);
    CHECK(scr_bytes_out() > n && scr_bytes_out() - n <= 40);
    n = scr_bytes_out();
    for (i = 460; i < 500; i = (u16)(i + 10))   /* not one write for each */
        CHECK_EQ(tui_progress_update(i), GE_OK);
    CHECK_EQ(scr_bytes_out(), n);
    tui_progress_end();
    tui_win_close_all();
    tk_close();
    tui_progress_clock = os_ticks;
}

static void test_ahead(void)
{
    Pane *p = &panes[0];
    TuiWin *w;
    char many[71];
    int i;

    CHECK(tk_open_mem(80, 25));
    w = tk_pane(0, 0, 1, 60, 10, TW_DOC);
    task("47", "11");
    CHECK_EQ(p->len, 0);
    type(".");
    tk_drain();
    CHECK(line_is(p, "4711."));
    /* Two tasks one after the other. */
    task("a", "b");
    task("c", "d");
    tk_drain();
    CHECK(line_is(p, "4711.abcd"));
    /* The last keys come after the last update. */
    tui_progress_begin("Saving", "x");
    while (!dt_sees("Saving"))
        CHECK_EQ(tui_progress_update(1), GE_OK);
    type("e");
    tui_progress_end();
    type("f");
    tk_drain();
    CHECK(line_is(p, "4711.abcdef"));
    /* Too many. */
    p->len = 0;
    for (i = 0; i < 70; i++)
        many[i] = (char)('A' + i % 26);
    many[70] = 0;
    task("", many);
    CHECK(dt_sees("Too much typed ahead"));
    tk_drain();
    many[64] = 0;
    CHECK(line_is(p, many));
    CHECK(dt_sees("lost: 6."));
    p->len = 0;
    /* Another window has come up: nobody gets them. */
    task("x", "yz");
    tk_pane(1, 10, 3, 40, 10, TW_DOC);
    tk_drain();
    CHECK_EQ(p->len, 0);
    CHECK_EQ(panes[1].len, 0);
    CHECK(dt_sees("lost: 3."));
    type("!");
    tk_drain();
    CHECK(line_is(&panes[1], "!"));
    /* The window is gone. */
    task("x", "");
    CHECK(tui_win_close(tui_win_active()));
    tk_drain();
    CHECK_EQ(p->len, 0);
    CHECK(dt_sees("lost: 1."));
    CHECK(tui_win_active() == w);
    tk_close();
}

/* The task ends with a message: what was typed is not for it. */
static void look_lost(void)
{
    CHECK(dt_sees("Cannot save"));
    CHECK(dt_sees("lost: 3."));
    tk_key(SK_ENTER);
}

static void test_ahead_error(void)
{
    static const Step look[] = { { 0, NULL, NULL }, { 0, NULL, look_lost } };
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    task("a", "b\r");
    SCRIPT(look);
    CHECK_EQ(tui_msgbox("Save", "Cannot save", TUI_MB_OK), IDOK);
    tk_drain();
    CHECK_EQ(p->len, 0);
    /* In a dialog the keys are for the dialog. */
    tk_close();
}

/* A message that opens by itself in the middle of the typing. */
static u8 told;

static int background(void *ctx)
{
    (void)ctx;
    if (told || panes[0].len < 2)
        return 0;
    told = 1;
    CHECK_EQ(tui_msgbox("Error", "The disk is full", TUI_MB_OK), IDOK);
    return 0;
}

static void type_ab(void)
{
    type("ab");
}

/* The user stops, reads the message and closes it. */
static void look_kept(void)
{
    const u32 t = os_ticks();

    CHECK(told && tui_modal() != NULL);
    CHECK(dt_sees("The disk is full"));
    CHECK(dt_sees("is kept until"));
    CHECK_EQ(panes[0].len, 2);
    while (os_ticks() - t < 700)
        ;
    tk_key(SK_ENTER);
}

static void test_background(void)
{
    static const Step goes_on[] = {
        { 0, NULL, type_ab }, { 0, NULL, NULL }, { 'c', NULL, NULL },
        { SK_ENTER, NULL, NULL }, { 'd', NULL, NULL }, { 0, NULL, NULL },
        { 0, NULL, look_kept }
    };
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    CHECK_EQ(tui_idle_add(background, NULL), GE_OK);
    told = 0;
    tui_typing_ms = 1000;
    RUN(goes_on);
    tk_drain();
    tui_typing_ms = 0;
    CHECK(told && tui_modal() == NULL);
    CHECK(line_is(p, "abcd"));      /* Enter was a key of its own */
    CHECK_EQ(p->keys, 5);
    tk_close();
}

/* ---- keys that wait and a dialog that one of them opens ---- */

static u8 seen;

static void see_box(void)
{
    CHECK(tui_modal() != NULL);
    CHECK(dt_sees("Command Palette"));
    seen++;
}

/* Handles the three keys that wait, as the program's own loop does: the last
 * one opens a dialog, which must be on the screen before anything else. */
static void three_keys(void)
{
    static const Step look[] = { { 0, NULL, see_box }, { SK_ESC, NULL, NULL } };
    int i;

    seen = 0;
    tk_step = look;
    tk_left = (int)GUS_COUNT(look);
    for (i = 0; i < 3; i++)
        CHECK_EQ(tui_step(0xFFFF), 1);
    CHECK_EQ(seen, 1);
    tk_drain();
    CHECK(tui_modal() == NULL);
}

static void test_dialog_ahead(void)
{
    Pane *p = &panes[0];

    CHECK(tk_open_mem(80, 25));
    tk_pane(0, 0, 1, 60, 10, TW_DOC);
    type("ab");
    tk_key(SK_ALT | SK_F10);
    three_keys();
    CHECK(line_is(p, "ab"));
    /* The same from under a progress box. */
    tui_progress_begin("Saving", "x");
    while (!dt_sees("Saving"))
        CHECK_EQ(tui_progress_update(1), GE_OK);
    type("cd");
    tk_key(SK_ALT | SK_F10);
    CHECK_EQ(tui_progress_update(2), GE_OK);
    tui_progress_end();
    three_keys();
    CHECK(line_is(p, "abcd"));
    tk_close();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_wrap);
    GT_RUN(test_msgbox);
    GT_RUN(test_prompt);
    GT_RUN(test_open);
    GT_RUN(test_open_no_memory);
    GT_RUN(test_save);
    GT_RUN(test_export);
#ifdef GUS_HOST
    GT_RUN(test_many);
#endif
    GT_RUN(test_palette);
#ifndef GUS_DOS
    GT_RUN(test_paused);
#endif
    GT_RUN(test_progress);
    GT_RUN(test_progress_vt100);
    GT_RUN(test_watch);
    GT_RUN(test_ahead);
    GT_RUN(test_ahead_error);
    GT_RUN(test_background);
    GT_RUN(test_dialog_ahead);
    tk_end();
    return GT_END();
}
