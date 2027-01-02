/* t_desk_files.c -- the file manager with its operations (DK-3). */
#include "gus.h"
#include "gtest.h"
#include "gusedit.h"
#include "doc_int.h"
#include "t_desk.h"
#include "t_lockhelp.h"
#include "t_noted.h"

static u32 td_size(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

/* Opens the file manager on work/, with other/ on the right. */
static void begin_on(void)
{
    td_cmd(CMD_DESK_FILES, NULL);
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("other"));
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("work"));
    CHECK_STR(tui_win_class(tui_win_active())->name, "fileman");
}

static void begin(void)
{
    td_mem();
    begin_on();
}

static void letters(const char *s)
{
    for (; *s; s++)
        td_type((u16)(u8)*s);
}

/* Highlights an entry by its number: 0 "..", then letters, plans,
 * alpha.txt, beta.toy, gamma.c, zeta. */
static void pick(int n)
{
    td_cmd(CMD_EDIT_TOP, NULL);
    while (n-- > 0)
        td_cmd(CMD_EDIT_DOWN, NULL);
}

static void test_navigate(void)
{
    begin();
    CHECK(sees("alpha.txt"));
    CHECK(sees("<DIR>"));
    CHECK(sees("6 entries"));
    CHECK(sees("0 entries"));
    CHECK(tk_consistent());
    letters("le");
    td_type(SK_ENTER);
    CHECK(sees("mum.txt"));
    CHECK(!sees("alpha.txt"));
    td_type(SK_BKSP);                   /* back, on the same directory */
    CHECK(sees("alpha.txt"));
    td_type(SK_ENTER);
    CHECK(sees("mum.txt"));
    td_type(SK_ENTER);                  /* ".." */
    CHECK(sees("alpha.txt"));
    /* A letter that does not go on with the word begins another; after one that
     * nothing starts with the next begins anew. */
    letters("lg");
    CHECK(sees("gamma.c  "));
    letters("qbe");
    td_type(SK_ENTER);
    CHECK_EQ(toy_opens, 1);
    CHECK_STR(toy_path, td_abs(os_names_83() ? "work/BETA.TOY" :
                               "work/beta.toy"));
    td_type(SK_TAB);
    td_type(SK_ENTER);                  /* other/.. holds work */
    CHECK(sees("work"));
    CHECK(tk_consistent());
    td_cmd(CMD_FILES_SORT_SIZE, NULL);
    CHECK_EQ(tui_cmd_state(CMD_FILES_SORT_SIZE),
             TUI_CS_ENABLED | TUI_CS_CHECKED);
    CHECK_EQ(tui_cmd_state(CMD_FILES_SORT_NAME), TUI_CS_ENABLED);
    td_end();
}

static void see_error(void)
{
    CHECK(sees("Cannot"));
}

static const Step enter[] = { { SK_ENTER, 0, 0 } };
static const Step error[] = { { 0, 0, see_error }, { SK_ENTER, 0, 0 } };

static void test_copy_move(void)
{
    static const Step yes[] = { { SK_ENTER, 0, 0 }, { 'y', 0, 0 } };
    static const Step no[] = { { SK_ENTER, 0, 0 }, { 'n', 0, 0 } };
    static const Step name[] = {
        { 'c', 0, 0 }, { '.', 0, 0 }, { 't', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step several[] = {
        { SK_ENTER, 0, 0 }, { 'n', 0, 0 }
    };

    begin();
    pick(3);
    KEYED(enter, SK_F1 + 4);          /* F5 */
    CHECK(td_has("other/alpha.txt", "alpha text"));
    CHECK(td_has("work/alpha.txt", "alpha text"));
    CHECK(noted("Copied: 1 file, to "));
    td_write("other/alpha.txt", "mine");
    app_notes_clear();
    ASKING(no, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(!noted("copied"));
    CHECK(td_has("other/alpha.txt", "mine"));
    ASKING(yes, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(td_has("other/alpha.txt", "alpha text"));
    /* To a new name in the same directory. */
    ASKING(name, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(td_has("work/c.t", "alpha text"));
    CHECK(sees("c.t"));
    os_remove("work/c.t");
    td_cmd(CMD_FILES_REFRESH, NULL);
    pick(2);
    KEYED(enter, SK_F1 + 5);          /* F6 */
    CHECK(td_exists("other/plans"));
    CHECK(!td_exists("work/plans"));
    os_rmdir("other/plans");
    os_mkdir("work/plans");
    td_cmd(CMD_FILES_REFRESH, NULL);
    /* Two tagged files; one of them exists. */
    pick(3);
    td_type(' ');
    td_type(' ');
    CHECK(sees("2 tagged"));
    CHECK(tk_consistent());
    ASKING(several, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(td_exists("work/alpha.txt"));
    CHECK(!td_exists("work/beta.toy"));
    CHECK(td_has("other/beta.toy", "beta"));
    CHECK(tk_consistent());
    os_rename("other/beta.toy", "work/beta.toy");
    os_remove("other/alpha.txt");
    td_end();
}

static void see_self(void)
{
    CHECK(sees("letters cannot be put into itself"));
}

/* Its box is for one that is alone: the others go on without it. */
static void see_no_self(void)
{
    CHECK(!sees("cannot be put into itself"));
}

static void see_there(void)
{
    CHECK(sees("The directory letters exists already"));
}

static void see_clash(void)
{
    CHECK(sees("mum.txt exists already"));
}

static void see_left(void)
{
    CHECK(sees("1 of the entries in letters was not copied"));
}

static void see_stays(void)
{
    CHECK(sees("so the directory also stays where it was"));
}

static void see_deep(void)
{
    CHECK(sees("letters was not copied"));
    CHECK(sees("levels of directories"));
}

/* A directory with all in it, to a place where nothing is, and where the same
 * is. */
static void test_trees(void)
{
    static const Step again[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_there }, { 'y', 0, 0 },
        { 0, 0, see_clash }, { 'n', 0, 0 }, { 0, 0, see_left },
        { SK_ENTER, 0, 0 }
    };
    static const Step moved[] = {
        { SK_ENTER, 0, 0 }, { 'y', 0, 0 }, { 0, 0, see_clash },
        { 'n', 0, 0 }, { 0, 0, see_stays }, { SK_ENTER, 0, 0 }
    };
    static const Step all[] = {
        { SK_ENTER, 0, 0 }, { 'y', 0, 0 }, { 'y', 0, 0 }, { 'y', 0, 0 }
    };
    static const Step itself[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_self }, { SK_ENTER, 0, 0 }
    };
    static const Step others[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_no_self }
    };
    static const Step deep[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_deep }, { SK_ENTER, 0, 0 }
    };
    char side[GUS_PATH_MAX], path[GUS_PATH_MAX];
    int i;

    td_write("work/letters/old/dad.txt", "Dear Dad");
    os_mkdir("work/letters/old/new");
    os_path_sidecar(side, sizeof side, "work/letters/old/dad.txt", 'j');
    td_write(side, "GUSJ and so on");
    begin();
    pick(1);
    app_notes_clear();
    ASKING(enter, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(td_has("other/letters/mum.txt", "Dear Mum"));
    CHECK(td_has("other/letters/old/dad.txt", "Dear Dad"));
    CHECK(td_exists("other/letters/old/new"));
    CHECK(td_exists("work/letters/old/dad.txt"));
    CHECK(noted("Copied: 2 files, 3 directories, to "));
    /* A copy has no history, as that of a single file. */
    os_path_sidecar(path, sizeof path, "other/letters/old/dad.txt", 'j');
    CHECK(!td_exists(path));
    /* Once more: each file that is there is asked about. */
    os_remove("other/letters/old/dad.txt");
    td_write("other/letters/mum.txt", "mine");
    pick(1);
    ASKING(again, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(td_has("other/letters/mum.txt", "mine"));
    CHECK(td_has("other/letters/old/dad.txt", "Dear Dad"));
    /* Moved into it: what was not copied keeps the old one where it is. */
    os_remove("other/letters/old/dad.txt");
    pick(1);
    ASKING(moved, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(td_has("work/letters/mum.txt", "Dear Mum"));
    CHECK(td_has("work/letters/old/dad.txt", "Dear Dad"));
    CHECK(td_exists(side) && td_exists(path));
    os_remove(path);
    pick(1);
    ASKING(all, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(!td_exists("work/letters"));
    CHECK(td_has("other/letters/mum.txt", "Dear Mum"));
    CHECK(td_has("other/letters/old/dad.txt", "Dear Dad"));
    CHECK(td_exists("other/letters/old/new"));
    CHECK(td_exists(path));             /* its history came with it */
    CHECK(tk_consistent());
    /* And back, where nothing is: by its name, or file by file. */
    td_cmd(CMD_FILES_OTHER, NULL);
    pick(1);
    ASKING(enter, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(!td_exists("other/letters"));
    CHECK(td_has("work/letters/old/dad.txt", "Dear Dad"));
    CHECK(td_exists(side));
    /* Not into itself, however deep. */
    td_cmd(CMD_FILES_GOTO, td_abs("work/letters/old"));
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_REFRESH, NULL);
    pick(1);
    ASKING(itself, td_cmd(CMD_FILES_COPY, NULL));
    ASKING(itself, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(!td_exists("work/letters/old/letters"));
    /* With others it is left out, and the message at the end names it. */
    td_cmd(CMD_FILES_TAGALL, NULL);
    pick(1);
    td_type(' ');
    app_notes_clear();
    ASKING(others, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(noted("Left out: letters") || noted("Left out: LETTERS"));
    CHECK(noted("Copied: "));
    CHECK(!td_exists("work/letters/old/letters"));
    CHECK(td_has("work/letters/old/alpha.txt", "alpha text"));
    CHECK(td_has("work/letters/old/beta.toy", "beta"));
    os_remove("work/letters/old/alpha.txt");
    os_remove("work/letters/old/beta.toy");
    /* What would become too deep or too long is not begun. */
    td_cmd(CMD_FILES_OTHER, NULL);
    td_cmd(CMD_FILES_GOTO, td_abs("other"));
    td_cmd(CMD_FILES_OTHER, NULL);
    gus_strlcpy(path, "work/letters/old/new", sizeof path);
    for (i = 0; i < DK_DEPTH; i++) {
        os_path_join(path, sizeof path, path, "d");
        if (os_mkdir(path) != GE_OK)
            break;
    }
    pick(1);
    ASKING(deep, td_cmd(CMD_FILES_COPY, NULL));
    CHECK(!td_exists("other/letters"));
    for (; strlen(path) > strlen("work/letters/old/new"); dk_cut_last(path))
        os_rmdir(path);
    os_rmdir(path);
    os_remove(side);
    os_remove("work/letters/old/dad.txt");
    td_end();
}

static void yes_and_enough(void)
{
    CHECK(sees("f7.txt exists already"));
    tk_key('y');
    tk_key(SK_ESC);
}

/* Esc while a directory is moved: what was copied is said, and nothing is gone
 * from where it was. The files of a directory come before those below it. */
static void test_tree_stop(void)
{
    static const Step stop[] = {
        { SK_ENTER, 0, 0 }, { 'y', 0, 0 }, { 0, 0, yes_and_enough }
    };
    char name[40];
    u32 from;
    int i;

    os_mkdir("work/plans/sub");
    os_mkdir("other/plans");
    td_write("work/plans/sub/last.txt", "text");
    td_write("other/plans/f7.txt", "mine");
    for (i = 0; i < 9; i++) {
        gus_fmt(name, sizeof name, "work/plans/f%d.txt", i);
        td_write(name, "text");
    }
    begin();
    pick(2);
    app_notes_clear();
    /* So that the box for Esc is there from the first file on. */
    tui_progress_begin("Test", "Test");
    for (from = os_ticks(); os_ticks() - from < 400;)
        ;
    ASKING(stop, td_cmd(CMD_FILES_MOVE, NULL));
    tui_progress_end();
    CHECK(noted("Stopped. Copied: "));
    CHECK(td_has("other/plans/f7.txt", "mine"));   /* it was not replaced yet */
    CHECK(!td_exists("other/plans/sub"));
    CHECK(td_exists("work/plans/sub/last.txt"));
    for (i = 0; i < 9; i++) {
        gus_fmt(name, sizeof name, "work/plans/f%d.txt", i);
        CHECK(td_exists(name));
        os_remove(name);
        gus_fmt(name, sizeof name, "other/plans/f%d.txt", i);
        os_remove(name);
    }
    os_remove("work/plans/sub/last.txt");
    os_rmdir("work/plans/sub");
    os_rmdir("other/plans");
    td_end();
}

static void see_ours(void)
{
    CHECK(sees("it is open in a window of this GUS"));
}

/* The document is open here: it says so and goes there. */
static void test_ours(void)
{
    static const Step stay[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_ours }, { 'n', 0, 0 }
    };
    static const Step go[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_ours }, { 'y', 0, 0 }
    };
    static const Step tree[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_ours }, { 'y', 0, 0 }
    };
    char path[GUS_PATH_MAX];
    Doc *d;

    td_mem();
    gus_strlcpy(path, td_abs("work/plans/aa.toy"), sizeof path);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, path, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    begin_on();
    /* The directory it is in: also by its name it cannot go. */
    pick(2);
    toy_opens = 0;
    ASKING(tree, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK_EQ(toy_opens, 1);
    CHECK(td_exists("work/plans/aa.toy"));
    CHECK(!td_exists("other/plans"));
    td_cmd(CMD_FILES_GOTO, td_abs("work/plans"));
    pick(1);
    toy_opens = 0;
    ASKING(stay, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK_EQ(toy_opens, 0);
    ASKING(go, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK_EQ(toy_opens, 1);
    CHECK_STR(os_path_base(toy_path), os_names_83() ? "AA.TOY" : "aa.toy");
    CHECK(td_exists("work/plans/aa.toy"));
    CHECK(!td_exists("other/aa.toy"));
    doc_close(d);
    os_remove(path);
    os_path_sidecar(path, sizeof path, "work/plans/aa.toy", 'j');
    os_remove(path);
    td_end();
}

/* A document's history goes with it. */
static void test_journal(void)
{
    char side[GUS_PATH_MAX], there[GUS_PATH_MAX];

    begin();
    os_path_sidecar(side, sizeof side, "work/beta.toy", 'j');
    os_path_sidecar(there, sizeof there, "other/beta.toy", 'j');
    td_write(side, "GUSJ and so on");
    pick(4);
    ASKING(enter, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(td_exists(there));
    CHECK(!td_exists(side));
    os_rename("other/beta.toy", "work/beta.toy");
    os_remove(there);
    td_end();
}

static void see_unfinished(void)
{
    CHECK(sees("the machine stopped after it was saved"));
}

/* A document that was saved, but whose file is still being written: Desk
 * completes it and copies that, or says why it cannot. */
static void test_unfinished(void)
{
    static const Step refused[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_unfinished }, { SK_ENTER, 0, 0 }
    };
    char path[GUS_PATH_MAX], side[GUS_PATH_MAX];
    u8 op[40];
    Doc *d;
    int i;

    td_mem();
    gus_strlcpy(path, td_abs("work/aa.gw"), sizeof path);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(doc_open(&d, &ed_doctype_write, path, DOC_CREATE, NULL),
                 GE_OK);
        CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                           (const u8 *)"first ", 6, 0), 0), GE_OK);
        CHECK_EQ(doc_save(d), GE_OK);
        CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                           (const u8 *)"then ", 5, 0), 0), GE_OK);
        CHECK_EQ(doc_save_begin(d), GE_OK);
        CHECK(doc_saving(d));
        td_cmd(CMD_DESK_FILES, NULL);
        td_cmd(CMD_FILES_OTHER, NULL);
        td_cmd(CMD_FILES_GOTO, td_abs("other"));
        td_cmd(CMD_FILES_OTHER, NULL);
        td_cmd(CMD_FILES_GOTO, td_abs("work"));
        pick(3);
        if (i == 0) {
            ASKING(enter, td_cmd(CMD_FILES_COPY, NULL));
            CHECK(!doc_saving(d));
            CHECK(td_exists("other/aa.gw"));
            CHECK(td_size("other/aa.gw") == td_size("work/aa.gw"));
            os_remove("other/aa.gw");
            doc_close(d);
            os_remove(path);
            os_path_sidecar(side, sizeof side, path, 'j');
            os_remove(side);
        } else {
            doc_abandon(d);             /* the machine stops */
            CHECK_EQ(doc_check(path), GE_BUSY);
            ASKING(refused, td_cmd(CMD_FILES_COPY, NULL));
            CHECK(!td_exists("other/aa.gw"));
            doc_type_add(&ed_doctype_write);    /* now it is known */
            ASKING(enter, td_cmd(CMD_FILES_COPY, NULL));
            CHECK(td_exists("other/aa.gw"));
            CHECK(td_size("other/aa.gw") == td_size("work/aa.gw"));
            CHECK_EQ(doc_check(path), GE_OK);
            os_remove("other/aa.gw");
            os_remove(path);
            os_remove(side);
        }
    }
    td_end();
}

static void see_holder(void)
{
    CHECK(sees("Cannot"));
    CHECK(sees("someone on elsewhere has it open"));
    CHECK(sees("since 1970-01-01"));
}

/* A document that a session has open stays where it is. */
static void test_in_use(void)
{
    static const Step moved[] = {
        { SK_ENTER, 0, 0 }, { 0, 0, see_holder }, { SK_ENTER, 0, 0 }
    };
    static const Step renamed[] = {
        { 'n', 0, 0 }, { SK_ENTER, 0, 0 }, { 0, 0, see_holder },
        { SK_ENTER, 0, 0 }
    };
    static const Step deleted[] = {
        { 'y', 0, 0 }, { 0, 0, see_holder }, { SK_ENTER, 0, 0 }
    };

    begin();
    other_lock("work/beta.toy");
    pick(4);
    ASKING(moved, td_cmd(CMD_FILES_MOVE, NULL));
    ASKING(renamed, td_cmd(CMD_FILES_RENAME, NULL));
    ASKING(deleted, td_cmd(CMD_FILES_DELETE, NULL));
    CHECK(td_has("work/beta.toy", "beta"));
    CHECK(!td_exists("other/beta.toy"));
    CHECK(held("work/beta.toy"));
    other_unlock("work/beta.toy");
    ASKING(enter, td_cmd(CMD_FILES_MOVE, NULL));
    CHECK(td_has("other/beta.toy", "beta"));
    os_rename("other/beta.toy", "work/beta.toy");
    td_end();
}

static void see_info(void)
{
    CHECK(sees("Toy document beta.toy"));
    CHECK(sees("4 bytes"));
    CHECK(sees("You may change it"));
}

static void test_change(void)
{
    static const Step newname[] = {
        { 'n', 0, 0 }, { 'e', 0, 0 }, { 'w', 0, 0 }, { SK_ENTER, 0, 0 }
    };
    static const Step taken[] = {
        { 'z', 0, 0 }, { 'e', 0, 0 }, { 't', 0, 0 }, { 'a', 0, 0 },
        { SK_ENTER, 0, 0 }, { 0, 0, see_error }, { SK_ENTER, 0, 0 }
    };
    static const Step path[] = {
        { 'a', 0, 0 }, { '/', 0, 0 }, { 'b', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_error }, { SK_ENTER, 0, 0 }
    };
    static const Step yes[] = { { 'y', 0, 0 } };
    static const Step no[] = { { 'n', 0, 0 } };
    static const Step full[] = { { 'y', 0, 0 }, { SK_ENTER, 0, 0 } };
    static const Step info[] = { { 0, 0, see_info }, { SK_ENTER, 0, 0 } };
    char dir[GUS_PATH_MAX], file[GUS_PATH_MAX];

    begin();
    KEYED(newname, SK_F1 + 6);        /* F7 */
    CHECK(td_exists("work/new"));
    /* It is highlighted now. */
    KEYED(yes, SK_F1 + 7);            /* F8 */
    CHECK(!td_exists("work/new"));
    pick(4);
    ASKING(taken, td_cmd(CMD_FILES_RENAME, NULL));
    ASKING(path, td_cmd(CMD_FILES_RENAME, NULL));
    ASKING(info, td_cmd(CMD_FILES_INFO, NULL));
    ASKING(newname, td_cmd(CMD_FILES_RENAME, NULL));
    CHECK(td_has("work/new", "beta"));
    CHECK(!td_exists("work/beta.toy"));
    /* "new" is still highlighted, though it stands elsewhere. */
    ASKING(no, td_cmd(CMD_FILES_DELETE, NULL));
    CHECK(td_exists("work/new"));
    ASKING(yes, td_cmd(CMD_FILES_DELETE, NULL));
    CHECK(!td_exists("work/new"));
    CHECK_EQ(app_trash_dir(dir, sizeof dir), GE_OK);
    os_path_join(file, sizeof file, dir, "new~1");
    CHECK(td_exists(file));
    /* A directory with files in it stays. */
    pick(1);
    ASKING(full, td_cmd(CMD_FILES_DELETE, NULL));
    CHECK(td_exists("work/letters"));
    /* In the trash itself files go for good. Its command leads there. */
    td_cmd(CMD_FILES_GOTO, td_abs("other"));
    CHECK(!sees("index"));
    td_cmd(CMD_DESK_TRASH, NULL);
    CHECK(sees("index"));
    letters("new~1");
    ASKING(yes, td_cmd(CMD_FILES_DELETE, NULL));
    CHECK(!td_exists(file));
    CHECK(tk_consistent());
    ASKING(error, td_cmd(CMD_FILES_GOTO, "nothere"));
    td_write("work/beta.toy", "beta");
    td_end();
}

static void test_tree(void)
{
    begin();
    td_type(SK_F1 + 8);                         /* F9 */
    CHECK(sees("+ work"));                      /* the way to it is open */
    CHECK(!sees("alpha.txt"));
    td_cmd(CMD_EDIT_RIGHT, NULL);
    CHECK(sees("- work"));
    CHECK(sees("letters"));
    CHECK(tk_consistent());
    letters("lett");
    td_cmd(CMD_EDIT_RIGHT, NULL);
    CHECK(sees("+ old"));
    CHECK(tk_consistent());
    td_cmd(CMD_EDIT_LEFT, NULL);
    /* Not "+ old": other directories of this machine can be named so. */
    CHECK(sees("+ letters"));
    CHECK(!sees("- letters"));
    td_type(SK_ENTER);                          /* a list again */
    CHECK(sees("mum.txt"));
    CHECK(tk_consistent());
    td_end();
}

/* A click selects, a double click opens (OWN-03). */
static void test_clicks(void)
{
    const int dos = os_names_83();
    const char *sub = dos ? "LETTERS" : "letters";

    begin();
    letters("lett");
    dt_click(sub);                        /* selected already */
    td_settle();
    CHECK(!sees("mum.txt"));
    dt_click(dos ? "PLANS" : "plans");
    td_settle();
    CHECK(sees("letters"));
    dt_click(sub);
    dt_click(sub);
    td_settle();
    CHECK(sees("mum.txt"));
    CHECK(tk_consistent());
    td_end();
}

static void test_shape(void)
{
    static const int size[][2] = { { 132, 40 }, { 40, 10 }, { 12, 6 } };
    u16 i;

    begin();
    for (i = 0; i < GUS_COUNT(size); i++) {
        tk_resize(size[i][0], size[i][1]);
        tk_drain();
        CHECK(tk_consistent());
        td_cmd(CMD_EDIT_BOTTOM, NULL);
        CHECK(tk_consistent());
    }
    tk_resize(80, 25);
    tk_drain();
    tk_mouse(SM_PRESS, 1, 60, 4);               /* the right pane */
    tk_drain();
    CHECK_EQ(tui_cmd_state(CMD_FILES_TREE), TUI_CS_ENABLED);
    CHECK(tk_consistent());
    td_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(tk_consistent());
    td_end();
}

int main(int argc, char **argv)
{
    td_main(argc, argv);
    td_tree();
    GT_RUN(test_navigate);
    GT_RUN(test_copy_move);
    GT_RUN(test_trees);
    GT_RUN(test_tree_stop);
    GT_RUN(test_ours);
    GT_RUN(test_journal);
    GT_RUN(test_unfinished);
    GT_RUN(test_in_use);
    GT_RUN(test_change);
    GT_RUN(test_tree);
    GT_RUN(test_clicks);
    GT_RUN(test_shape);
    (void)td_tty;
    tk_end();
    return GT_END();
}
