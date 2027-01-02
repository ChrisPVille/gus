/* t_cards.c -- the window of an address book: the list, find, categories,
 * changes with undo, two windows, crash and recovery, the forms. */
#include "gus.h"
#include "gtest.h"
#include "t_cards.h"
#include "doc_int.h"
#include "t_noted.h"
#include "appprint.h"

static const RecSet *set(void)
{
    return cd_wins->book->set;
}

static const char *cur(int f)
{
    static char buf[200];

    rec_get(set(), rec_list_at(&cd_wins->list), cd_wins->map.f[f], buf,
            sizeof buf);
    return buf;
}

static void test_list(void)
{
    ct_book("a.grf", ct_people);
    ct_mem("a.grf");
    CHECK_STR(cur(CF_NAME), "Babbage");
    CHECK(dt_sees("Babbage, Charles"));
    CHECK(dt_sees("Ask again."));
    dt_gold("cd_main");
    ct_key(SK_DOWN);
    CHECK_STR(cur(CF_NAME), "Hopper");
    CHECK(dt_sees("grace@example.org"));
    ct_key(SK_END);
    CHECK_STR(cur(CF_NAME), "Turing");
    ct_key(SK_DOWN);
    CHECK_STR(cur(CF_NAME), "Turing");
    ct_key(SK_HOME);
    ct_type("lo");
    CHECK_STR(cur(CF_NAME), "Lovelace");
    ct_end();
}

/* What undo brings back has the highlight, so that Del takes that again and not
 * somebody else: also when both keys were pressed in one go. */
static void test_back(void)
{
    ct_book("bk.grf", ct_people);
    ct_mem("bk.grf");
    ct_key(SK_DOWN);
    CHECK_STR(cur(CF_NAME), "Hopper");
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_STR(cur(CF_NAME), "Lovelace");
    ct_cmd(CMD_EDIT_UNDO);
    CHECK_STR(cur(CF_NAME), "Hopper");
    ct_cmd(CMD_CARDS_DELETE);
    ct_key(SK_END);
    (void)tui_cmd(CMD_EDIT_UNDO, NULL);
    (void)tui_cmd(CMD_CARDS_DELETE, NULL);
    ct_cmd(CMD_EDIT_TOP);
    CHECK_EQ(rec_count(set()), 4);
    CHECK_STR(cur(CF_NAME), "Babbage");
    ct_key(SK_DOWN);
    CHECK_STR(cur(CF_NAME), "Lovelace");
    ct_cmd(CMD_EDIT_UNDO);
    ct_key(SK_END);
    ct_cmd(CMD_EDIT_REDO);              /* nothing came back */
    CHECK_STR(cur(CF_NAME), "Turing");
    ct_end();
}

static void test_find(void)
{
    ct_book("b.grf", ct_people);
    ct_mem("b.grf");
    ct_cmd(CMD_CARDS_FIND);
    ct_type("555");
    CHECK_EQ(rec_view_count(cd_wins->view), 3);
    CHECK(dt_sees("Find: 555"));
    ct_type(" 010");
    CHECK_EQ(rec_view_count(cd_wins->view), 1);
    CHECK_STR(cur(CF_NAME), "Hopper");
    ct_key(SK_BKSP);
    ct_key(SK_BKSP);
    CHECK_EQ(rec_view_count(cd_wins->view), 3);
    tui_no_char(0x141);                 /* a letter that GUS has not */
    CHECK_STR(cd_wins->find, "555 0{u+0141}");
    CHECK_EQ(rec_view_count(cd_wins->view), 0);
    ct_key(SK_BKSP);
    CHECK_EQ(rec_view_count(cd_wins->view), 3);
    ct_key(SK_ENTER);                   /* only ends the typing */
    CHECK(!cd_wins->finding);
    /* Esc shows them all again, and the last line says so meanwhile. */
    CHECK(dt_sees("Esc Show all"));
    ct_key(SK_ESC);
    CHECK_EQ(rec_view_count(cd_wins->view), 5);
    CHECK_EQ(cd_wins->find[0], 0);
    CHECK(!dt_sees("Show all") && dt_sees("Ctrl+N New"));
    ct_cmd(CMD_CARDS_FIND);
    ct_type("555");
    ct_key(SK_ENTER);
    ct_key(SK_CTRL | 'A');
    CHECK_EQ(rec_view_count(cd_wins->view), 5);
    CHECK_EQ(cd_wins->find[0], 0);
    CHECK(dt_sees("All contacts") && !dt_sees("shows all"));
    /* It says that not all are shown, and what shows them. Ctrl+F begins
     * another text, and Enter without one shows all. */
    ct_cmd(CMD_CARDS_FIND);
    ct_type("555");
    ct_key(SK_ENTER);
    CHECK(dt_sees("Find: 555") && dt_sees("Ctrl+A shows all"));
    ct_cmd(CMD_CARDS_FIND);
    ct_type("hop");
    CHECK_STR(cd_wins->find, "hop");
    CHECK_EQ(rec_view_count(cd_wins->view), 1);
    ct_key(SK_ENTER);
    gus_strlcpy(cd_wins->tag, "maths", sizeof cd_wins->tag);
    ct_cmd(CMD_CARDS_FIND);
    CHECK(dt_sees("Category: maths") && dt_sees("Ctrl+A shows all"));
    ct_key(SK_ENTER);
    CHECK(!cd_wins->finding && cd_wins->find[0] == 0 && cd_wins->tag[0] == 0);
    CHECK_EQ(rec_view_count(cd_wins->view), 5);
    CHECK(dt_sees("All contacts") && !dt_sees("shows all"));
    /* Nothing found: no record, and commands on one do nothing. */
    ct_cmd(CMD_CARDS_FIND);
    ct_type("zzz");
    CHECK_EQ(rec_view_count(cd_wins->view), 0);
    CHECK_EQ(rec_list_at(&cd_wins->list), REC_NONE);
    ct_cmd(CMD_CARDS_DELETE);
    ct_cmd(CMD_EDIT_COPY);
    CHECK_EQ(rec_count(set()), 5);
    ct_end();
}

static void test_category(void)
{
    /* (all contacts), compilers, friends, maths */
    static const Step maths[] = {
        { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 }, { SK_DOWN, NULL, 0 },
        { SK_ENTER, NULL, 0 }
    };
    static const Step company[] = { { SK_DOWN, NULL, 0 },
                                    { SK_ENTER, NULL, 0 } };

    ct_book("c.grf", ct_people);
    ct_mem("c.grf");
    ASKING(maths, tui_cmd(CMD_CARDS_CATEGORY, NULL));
    CHECK_STR(cd_wins->tag, "maths");
    CHECK_EQ(rec_view_count(cd_wins->view), 2);
    CHECK(dt_sees("Category: maths"));
    ct_cmd(CMD_CARDS_ALL);
    ASKING(company, tui_cmd(CMD_CARDS_SORT, NULL));
    ct_key(SK_HOME);
    CHECK_STR(cur(CF_NAME), "Turing");  /* Bletchley Park */
    ct_end();
}

/* The number that Term is asked to dial. */
static char dialled[40];

static int telephone(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    if (cmd != CMD_TERM_CALL)
        return GE_UNSUPPORTED;
    gus_strlcpy(dialled, arg->str, sizeof dialled);
    return GE_OK;
}

static void test_dial(void)
{
    static const Step second[] = { { SK_DOWN, NULL, 0 },
                                   { SK_ENTER, NULL, 0 } };
    static const Step none[] = { { SK_ESC, NULL, 0 } };

    ct_book("p.grf", ct_people);
    ct_mem("p.grf");
    CHECK_EQ(tui_cmd_handler(telephone, NULL, NULL), GE_OK);
    ct_cmd(CMD_CARDS_DIAL);             /* one number: at once */
    CHECK_STR(dialled, "020 7946 0001");
    ct_key(SK_DOWN);
    ASKING(second, tui_cmd(CMD_CARDS_DIAL, NULL));
    CHECK_STR(dialled, "555 0101");
    dialled[0] = 0;
    ASKING(none, tui_cmd(CMD_CARDS_DIAL, NULL));
    CHECK_STR(dialled, "");
    rec_set(cd_wins->book->doc, 1, cd_wins->map.f[CF_PHONE], "", 0);
    ct_key(SK_HOME);
    ct_cmd(CMD_CARDS_DIAL);
    CHECK_STR(dialled, "");
    CHECK(dt_sees("No telephone number here"));
    ct_end();
}

/* A new contact through the form, and what the form refuses. */
static void test_form(void)
{
    static const Step empty[] = {
        { SK_ENTER, NULL, 0 },          /* no name: a message */
        { SK_ENTER, NULL, 0 }, { SK_ESC, NULL, 0 }
    };
    static const Step add[] = {
        { 'K', NULL, 0 }, { 'a', NULL, 0 }, { 'y', NULL, 0 },
        { SK_TAB, NULL, 0 }, { 'A', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    static const Step edit[] = {
        { SK_END, NULL, 0 }, { 'e', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    static const Step copy[] = {
        { SK_END, NULL, 0 }, { '2', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };

    ct_book("d.grf", ct_people);
    ct_mem("d.grf");
    ASKING(empty, tui_cmd(CMD_CARDS_ADD, NULL));
    CHECK_EQ(rec_count(set()), 5);
    CHECK(!doc_modified(cd_wins->book->doc));
    ASKING(add, tui_cmd(CMD_CARDS_ADD, NULL));
    CHECK_EQ(rec_count(set()), 6);
    CHECK_STR(cur(CF_NAME), "Kay");
    CHECK_STR(cur(CF_GIVEN), "A");
    CHECK_EQ(rec_view_row(cd_wins->view, rec_list_at(&cd_wins->list)), 2);
    ASKING(edit, tui_cmd(CMD_CARDS_EDIT, NULL));
    CHECK_STR(cur(CF_NAME), "Kaye");
    ASKING(copy, tui_cmd(CMD_CARDS_DUPLICATE, NULL));
    CHECK_EQ(rec_count(set()), 7);
    CHECK_STR(cur(CF_NAME), "Kaye2");
    CHECK_STR(cur(CF_GIVEN), "A");
    ct_cmd(CMD_EDIT_UNDO);
    ct_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(rec_count(set()), 6);
    ct_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(rec_count(set()), 5);
    CHECK(!doc_modified(cd_wins->book->doc));
    ct_cmd(CMD_EDIT_REDO);
    CHECK_EQ(rec_count(set()), 6);
    ct_end();
}

static void test_delete(void)
{
    ct_book("e.grf", ct_people);
    ct_mem("e.grf");
    ct_key(SK_DOWN);
    ct_key(SK_DEL);
    CHECK_EQ(rec_count(set()), 4);
    CHECK_STR(cur(CF_NAME), "Lovelace");
    CHECK(dt_sees("Deleted Grace Hopper"));
    ct_key(SK_CTRL | 'Z');
    CHECK_EQ(rec_count(set()), 5);
    CHECK(dt_sees("Hopper, Grace"));
    CHECK_EQ(ct_cmd(CMD_FILE_SAVE), GE_OK);
    CHECK(ct_has("e.grf", "@2\tHopper\tGrace"));
    ct_end();
}

/* The second window has a view of its own and shows the same changes. */
static void test_two_windows(void)
{
    static const Step edit[] = {
        { 'X', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    CdWin *a, *b;

    ct_book("f.grf", ct_people);
    ct_mem("f.grf");
    a = cd_wins;
    ct_cmd(CMD_VIEW_NEWWINDOW);
    CHECK(strstr(tui_stat_msg, "New view of ") == tui_stat_msg);
    b = cd_wins;
    CHECK(a != b && a->book == b->book && a->book->uses == 2);
    CHECK(gus_stricmp(tui_win_title(a->win), "f.grf:1") == 0);
    CHECK(gus_stricmp(tui_win_title(b->win), "f.grf:2") == 0);
    CHECK_EQ(cd_open("f.grf"), GE_OK);  /* no third one */
    CHECK_EQ(a->book->uses, 2);
    tui_win_activate(b->win);
    gus_strlcpy(b->tag, "friends", sizeof b->tag);
    ct_cmd(CMD_CARDS_FIND);
    ct_type("lon");
    CHECK_EQ(rec_view_count(b->view), 2);
    CHECK_EQ(rec_view_count(a->view), 5);
    ct_key(SK_ENTER);
    ASKING(edit, tui_cmd(CMD_CARDS_EDIT, NULL));  /* Babbage: "X" */
    CHECK_EQ(rec_view_row(a->view, rec_find(a->book->set, 1)), 4);
    CHECK_EQ(rec_view_row(b->view, rec_find(a->book->set, 1)), 1);
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_EQ(rec_view_count(a->view), 4);
    CHECK_EQ(rec_view_count(b->view), 1);
    tui_win_destroy(b->win);
    CHECK(cd_wins == a && a->book->uses == 1);
    ct_drain();
    CHECK_EQ(rec_view_count(a->view), 4);
    ct_end();
}

/* A session that ended without a word: its journal has the change. */
static void test_crash(void)
{
    static const Step ok[] = { { SK_ENTER, NULL, 0 } };
    DocOpenInfo info;
    Doc *d;

    ct_book("g.grf", ct_people);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(app_module_use(&cards_module), GE_OK);
    CHECK_EQ(doc_open(&d, &cd_type, "g.grf", 0, &info), GE_OK);
    CHECK_EQ(rec_delete(d, 1, 0), GE_OK);
    CHECK_EQ(doc_flush(d), GE_OK);
    doc_abandon(d);
    ASKING(ok, cd_open("g.grf"));
    CHECK_EQ(rec_count(set()), 4);
    CHECK(doc_modified(cd_wins->book->doc));
    CHECK_STR(cur(CF_NAME), "Hopper");
    ct_end();
}

/* Waits as a user does, until all is in the file or for some seconds. Only
 * here do books save themselves. */
static void wait_saved(int sign)
{
    const u32 from = os_ticks();

    rec_rest_ms = REC_REST_MS;
    do {
        os_sleep(60);
        ct_drain();
    } while (rec_book_sign(cd_wins->book) != sign &&
             os_ticks() - from < 30000UL);
    ct_drain();
    CHECK_EQ(rec_book_sign(cd_wins->book), sign);
    rec_rest_ms = REC_REST_NEVER;
}

/* A change is saved without a command, and undoing it, too. Closing does not
 * ask, however soon it comes. */
static void test_saves_itself(void)
{
    ct_book("s.grf", ct_people);
    ct_mem("s.grf");
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_EQ(rec_book_sign(cd_wins->book), '*');
    tui_status_msg("");                 /* "Deleted ..." */
    tui_update();
    CHECK(dt_sees("Changed"));
    CHECK(ct_has("s.grf", "@1\tBabbage"));
    wait_saved(' ');
    CHECK(dt_sees("Saved"));
    CHECK(!ct_has("s.grf", "@1\tBabbage"));
    ct_cmd(CMD_EDIT_UNDO);
    CHECK_EQ(rec_count(set()), 5);
    CHECK_EQ(rec_book_sign(cd_wins->book), '*');
    wait_saved(' ');
    CHECK(ct_has("s.grf", "@1\tBabbage"));
    /* At once with the command, which can always be given. */
    CHECK(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED);
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_EQ(tui_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(!doc_modified(cd_wins->book->doc));
    wait_saved(' ');
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_EQ(rec_count(set()), 3);
    CHECK_EQ(tui_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    CHECK(cd_wins == NULL);
    CHECK(!ct_has("s.grf", "@2\tHopper") && !ct_has("s.grf", "@1\tBabbage"));
    ct_end();
}

/* What another has open is not touched. */
static void test_saves_not_others(void)
{
    Doc *d;

    ct_book("o.grf", ct_people);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(app_module_use(&cards_module), GE_OK);
    CHECK_EQ(doc_open(&d, &cd_type, "o.grf", 0, NULL), GE_OK);
    CHECK_EQ(cd_open("o.grf"), GE_OK);
    ct_drain();
    CHECK(doc_read_only(cd_wins->book->doc));
    ct_cmd(CMD_CARDS_DELETE);
    CHECK_EQ(rec_count(set()), 5);
    CHECK(!(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED));
    wait_saved(' ');
    doc_close(d);
    ct_end();
}

#ifdef GUS_UNIX
/* There is no room: the last line says so, nothing is lost, and only then does
 * closing ask. Cancel stays, No forgets the change. */
static void test_cannot_save(void)
{
    static const Step cancel[] = { { SK_ENTER, NULL, 0 },
                                   { SK_ESC, NULL, 0 } };
    static const Step no[] = { { SK_ENTER, NULL, 0 },
                               { SK_ALT | 'n', NULL, 0 } };
    OsFile good;
    Doc *d;

    os_remove(".h.grf.gj");
    ct_book("h.grf", ct_people);
    ct_mem("h.grf");
    ct_cmd(CMD_CARDS_DELETE);
    d = cd_wins->book->doc;
    CHECK_EQ(doc_flush(d), GE_OK);
    CHECK_EQ(os_mkdir(".h.grf.gt"), GE_OK);
    good = d->j.f;
    d->j.f = os_open("h.grf", OS_RD);       /* cannot be written, either */
    wait_saved('!');
    CHECK(doc_modified(d));
    CHECK(dt_sees("file not written") || dt_sees("cannot be saved"));
    CHECK(ct_has("h.grf", "@1\tBabbage"));
    SCRIPT(cancel);
    (void)tui_cmd(CMD_FILE_CLOSE, NULL);
    ct_drain();
    CHECK(cd_wins != NULL);
    SCRIPT(no);
    (void)tui_cmd(CMD_FILE_CLOSE, NULL);
    os_close(good);
    CHECK(cd_wins == NULL);
    CHECK_EQ(os_rmdir(".h.grf.gt"), GE_OK);
    os_remove(".h.grf.gj");
    CHECK(ct_has("h.grf", "@1\tBabbage"));
    ct_end();
}
#endif

/* The user's own book is made when it is first used. */
static void test_own_book(void)
{
    char path[GUS_PATH_MAX];
    OsStat st;

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    os_remove(path);
    ct_mem(NULL);
    CHECK_EQ(os_stat(path, &st), GE_OK);
    CHECK_EQ(rec_count(set()), 0);
    ct_cmd(CMD_CARDS_EDIT);
    ct_cmd(CMD_CARDS_DELETE);
    ct_end();
    /* A record file of another tool, which is not there. */
    ct_write("t.grf", "%gus rec 1\n%schema plan\n%field a text A\n");
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(app_module_use(&cards_module), GE_OK);
    {
        static const Step ok[] = { { SK_ENTER, NULL, 0 } };

        ASKING(ok, CHECK_EQ(cd_open("t.grf"), GE_UNSUPPORTED));
    }
    CHECK(cd_wins == NULL);
    ct_end();
}

/* Keys that come all at once, before any search has begun. */
static void ada_at_once(void)
{
    tk_key('a');
    tk_key('d');
    tk_key('a');
    tk_key(SK_ENTER);
}

static void nobody_at_once(void)
{
    tk_key('q');
    tk_key('q');
    tk_key(SK_ENTER);
}

static const char *ct_name(u32 id)
{
    static char buf[60];
    const RecSet *s = cd_wins->book->set;

    buf[0] = 0;
    rec_get(s, rec_find(s, id), rec_field(s, "name"), buf, sizeof buf);
    return buf;
}

/* Enter is not lost while the search still runs. */
static void test_hasty(void)
{
    static const Step ada[] = { { 0, NULL, ada_at_once } };
    static const Step nobody[] = {
        { 0, NULL, nobody_at_once }, { SK_ESC, NULL, 0 }
    };
    static const Step change[] = {
        { SK_END, NULL, 0 }, { 'x', NULL, 0 }, { SK_ENTER, NULL, 0 }
    };
    char path[GUS_PATH_MAX], buf[200];

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    ct_book(path, ct_people);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    SCRIPT(ada);
    CHECK_EQ(cards_pick(CARDS_REF, buf, sizeof buf), 1);
    CHECK_STR(buf, "3 Ada Lovelace");
    SCRIPT(nobody);
    CHECK_EQ(cards_pick(CARDS_REF, buf, sizeof buf), 0);
    CHECK_EQ(tk_left, 0);
    ct_end();
    /* In the window the second Enter opens what is found. */
    ct_book("h.grf", ct_people);
    ct_mem("h.grf");
    CHECK_EQ(tui_cmd(CMD_CARDS_FIND, NULL), GE_OK);
    ada_at_once();
    tk_key(SK_ENTER);
    RUN(change);
    ct_drain();
    CHECK(tui_modal() == NULL);
    CHECK_EQ(rec_count(cd_wins->book->set), 5);
    CHECK_STR(ct_name(3), "Lovelacex");
    ct_end();
}

/* Other modules show a contact, whatever hides it. */
static void test_show(void)
{
    char path[GUS_PATH_MAX];
    TuiArg arg;

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    ct_book(path, ct_people);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(cards_show(5), GE_OK);
    ct_drain();
    CHECK_EQ(rec_id(cd_wins->book->set, rec_list_at(&cd_wins->list)), 5);
    memset(&arg, 0, sizeof arg);
    arg.str = "zz";
    CHECK_EQ(tui_cmd(CMD_CARDS_FIND, &arg), GE_OK);
    ct_drain();
    CHECK_EQ(rec_view_count(cd_wins->view), 0);
    memset(&arg, 0, sizeof arg);
    arg.num = 3;
    CHECK_EQ(tui_cmd(CMD_CARDS_OPEN, &arg), GE_OK);
    ct_drain();
    CHECK_EQ(rec_view_count(cd_wins->view), 5);
    CHECK_EQ(rec_id(cd_wins->book->set, rec_list_at(&cd_wins->list)), 3);
    CHECK(cd_wins->next == NULL);       /* in the same window */
    CHECK_EQ(cards_show(99), GE_NOTFOUND);
    ct_end();
}

static void test_pick(void)
{
    static const Step ada[] = {
        { 'a', NULL, 0 }, { 'd', NULL, 0 }, { 'a', NULL, 0 },
        { SK_ENTER, NULL, 0 }
    };
    static const Step esc[] = { { SK_ESC, NULL, 0 } };
    char path[GUS_PATH_MAX], buf[200];

    CHECK_EQ(rec_default_path(path, sizeof path, "cards.grf"), GE_OK);
    ct_book(path, ct_people);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    SCRIPT(ada);
    CHECK_EQ(cards_pick(CARDS_REF, buf, sizeof buf), 1);
    CHECK_STR(buf, "3 Ada Lovelace");
    SCRIPT(ada);
    CHECK_EQ(cards_pick(CARDS_EMAIL, buf, sizeof buf), 1);
    CHECK_STR(buf, "Ada Lovelace <ada@example.org>");
    SCRIPT(ada);
    CHECK_EQ(cards_pick(CARDS_ADDRESS, buf, sizeof buf), 1);
    CHECK_STR(buf, "Ada Lovelace\n12 St James's Square\nSW1Y 4JH London\n"
              "England\n");
    SCRIPT(esc);
    CHECK_EQ(cards_pick(CARDS_NAME, buf, sizeof buf), 0);
    CHECK_EQ(tk_left, 0);
    CHECK(rec_book_find(path) == NULL);
    ct_end();
}

/* A job that has ended is in the notification centre (DK-10). */
static void type_name(void)
{
    const char *s = "x.vcf";

    for (; *s; s++)
        tk_key((u8)*s);
}

static void test_files(void)
{
    static const Step file[] = { { 0, NULL, type_name }, { SK_ENTER, NULL, 0 } };

    ct_book("n.grf", ct_people);
    ct_mem("n.grf");
    ASKING(file, tui_cmd(CMD_CARDS_EXPORT, NULL));
    CHECK(noted("Exported x.vcf"));
    ASKING(file, tui_cmd(CMD_CARDS_IMPORT, NULL));
    CHECK(noted("Added: 5"));
    ct_end();
}

/* The list, and labels, which nobody has chosen before, to a file: the job is
 * in the queue and the user goes on (PR-14). */
static void type_prn(void)
{
    const char *s = "x.prn";

    for (; *s; s++)
        tk_key((u8)*s);
}

static void test_print(void)
{
    static const Step list[] = {
        { SK_ALT | 'f', NULL, 0 }, { 0, NULL, type_prn }, { SK_ENTER, NULL, 0 }
    };
    static const Step labels[] = {
        { SK_ALT | 'b', NULL, 0 }, { SK_ALT | 'f', NULL, 0 },
        { 0, NULL, type_prn }, { SK_ENTER, NULL, 0 }
    };
    char street[40], name[40];
    RecNo no;

    ct_book("n.grf", ct_people);
    ct_mem("n.grf");
    app_print_init();
    no = rec_list_at(&cd_wins->list);
    cd_address(set(), &cd_wins->map, no, 1, street, sizeof street);
    CHECK(street[0] != 0);
    gus_strlcpy(name, cur(CF_NAME), sizeof name);
    SCRIPT(list);
    tui_cmd(CMD_FILE_PRINT, NULL);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(app_printing(), 1);
    CHECK_EQ(rec_delete(cd_wins->book->doc, rec_id(set(), no), 0), GE_OK);
    tk_drain();
    CHECK(ct_has("x.prn", name));
    CHECK(noted("Exported x.prn"));
    CHECK(ct_has("x.prn", "Contacts"));
    CHECK(!ct_has("x.prn", street));
    ct_cmd(CMD_EDIT_UNDO);
    SCRIPT(labels);
    tui_cmd(CMD_FILE_PRINT, NULL);
    CHECK_EQ(tk_left, 0);
    tk_drain();
    CHECK(ct_has("x.prn", street));
    ct_end();
    os_remove("x.prn");
}

int main(int argc, char **argv)
{
    ct_main(argc, argv);
    GT_RUN(test_list);
    GT_RUN(test_back);
    GT_RUN(test_find);
    GT_RUN(test_category);
    GT_RUN(test_form);
    GT_RUN(test_dial);
    GT_RUN(test_delete);
    GT_RUN(test_two_windows);
    GT_RUN(test_crash);
    GT_RUN(test_saves_itself);
    GT_RUN(test_saves_not_others);
#ifdef GUS_UNIX
    GT_RUN(test_cannot_save);
#endif
    GT_RUN(test_own_book);
    GT_RUN(test_pick);
    GT_RUN(test_hasty);
    GT_RUN(test_show);
    GT_RUN(test_files);
    GT_RUN(test_print);
    tk_end();
    return GT_END();
}
