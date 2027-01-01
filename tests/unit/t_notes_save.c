/* t_notes_save.c -- notes that are left while their files are not complete
 * (DR-18, ntkeep.c): what the user sees, what is on the disk, coming back,
 * commands that need the file, errors, and a power failure at every step. */
#include "gus.h"
#include "gtest.h"
#include "t_notes.h"

static void set_up(void)
{
    tn_clear();
    tn_note("a.gw", "%gus write 1\n@h1 Apple\n@p see [[Cherry]] now\n");
    tn_note("b.gw", "%gus write 1\n@h1 Banana\n@p yellow\n");
    tn_note("c.gw", "%gus write 1\n@h1 Cherry\n@p small\n");
    tn_note("d.gw", "%gus write 1\n@h1 Date\n@p sweet\n");
    tn_open(0);
}

/* One call of the window's idle function after a pause. */
static int step(void)
{
    tn_pause();
    return tui_win_class(nt_now->win)->idle(nt_now->win);
}

static char left[OS_NAME_MAX];          /* the note left last */

/* Types at the start of the note highlighted and goes to the next one (the one
 * before, from the last), which is shown; the file of the first is not
 * complete then. */
static void change_and_leave(const char *text)
{
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_cmd(CMD_EDIT_TOP, NULL);
    tn_type(text);
    tn_cmd(CMD_NOTES_OTHER, NULL);
    CHECK_EQ(doc_modified(nt_now->doc), 1);
    gus_strlcpy(left, os_path_base(doc_path(nt_now->doc)), sizeof left);
    tui_cmd(nt_now->cur + 1 < nt_rows(&nt_now->book) ? CMD_EDIT_DOWN
                                                     : CMD_EDIT_UP, NULL);
    CHECK_EQ(nt_show(nt_now, 0), 1);
}

/* emu2 keeps what was written to itself until a file is cut or closed. */
static void to_disk(void)
{
    Doc *d;

    if (os_names_83())
        for (d = doc_list; d != NULL; d = d->next)
            if (d->j.f >= 0)
                (void)os_truncate(d->j.f, d->j.size);
}

/* Whether the note is saved with this text, whatever its file says. */
static int saved_with(const char *path, const char *text)
{
    static char buf[200];
    void *model;
    u16 n;

    to_disk();
    if (doc_read(&model, &ed_doctype_write, path) != GE_OK)
        return 0;
    n = tx_read(((TxDoc *)model)->text, 0, (u8 *)buf, sizeof buf - 1);
    buf[n] = 0;
    tx_doc_free((TxDoc *)model);
    return strstr(buf, text) != NULL;
}

/* The record in the list is that of the file as it is. */
static int up_to_date(const char *name)
{
    static NtInfo info;
    OsStat st;

    return nt_get(&nt_now->book, nt_id_of(&nt_now->book, name), &info) ==
               GE_OK &&
           os_stat(tn_path(name), &st) == GE_OK && st.size == info.size &&
           st.mtime == info.mtime;
}

static void test_leave(void)
{
    DocLockInfo lock;

    set_up();
    change_and_leave("Red ");
    CHECK_STR(tn_text(), "Banana/yellow/");
    /* Saved, and shown so, before the file is written. */
    CHECK_EQ(nt_now->nkept, 1);
    CHECK_EQ(doc_modified(nt_now->kept[0].doc), 0);
    CHECK(!tn_has("a.gw", "Red"));
    CHECK(saved_with(tn_path("a.gw"), "Red Apple"));
    CHECK_STR(tn_titles(&nt_now->book), "Banana/Cherry/Date/Red Apple");
    /* The directory, read meanwhile, does not know better. */
    nt_book_refresh(&nt_now->book, 1);
    nt_book_finish(&nt_now->book);
    CHECK_STR(tn_titles(&nt_now->book), "Banana/Cherry/Date/Red Apple");
    tn_settle();
    CHECK_EQ(nt_now->nkept, 0);
    CHECK(tn_has("a.gw", "@h1 Red Apple"));
    CHECK(up_to_date("a.gw"));
    CHECK_EQ(doc_lock_query(tn_path("a.gw"), &lock), GE_NOTFOUND);
    CHECK_STR(tn_titles(&nt_now->book), "Banana/Cherry/Date/Red Apple");
    CHECK(tk_consistent());
    tn_close();
}

/* The sign in the status line while the note is still shown. */
static void test_sign(void)
{
    set_up();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("Red ");
    CHECK(dt_sees("INS Changed"));
    tui_cmd(CMD_FILE_SAVE, NULL);
    CHECK_EQ(doc_saving(nt_now->doc), 1);
    CHECK(!tn_has("a.gw", "Red"));
    nt_now->due = 1;
    (void)step();
    while (nt_now->due)
        (void)step();
    tui_update();
    CHECK(doc_saving(nt_now->doc) ? dt_sees("INS+") : !dt_sees("INS Changed"));
    tn_settle();
    CHECK(!dt_sees("INS+"));
    CHECK(!dt_sees("INS Changed"));
    CHECK(tn_has("a.gw", "Red Apple"));
    CHECK(up_to_date("a.gw"));
    tn_close();
}

static void test_back(void)
{
    Doc *d;

    set_up();
    change_and_leave("Red ");
    d = nt_now->kept[0].doc;
    /* Back again: the same document, with its undo. */
    CHECK_EQ(nt_select(nt_now, "a.gw"), GE_OK);
    CHECK_EQ(nt_show(nt_now, 0), 1);
    CHECK(nt_now->doc == d);
    CHECK_EQ(nt_now->nkept, 0);
    CHECK_EQ(nt_now->write, 1);
    CHECK_STR(tn_text(), "Red Apple/see [[Cherry]] now/");
    tui_cmd(CMD_NOTES_SELECT, NULL);
    CHECK(nt_now->doc == d);
    tui_cmd(CMD_EDIT_UNDO, NULL);
    CHECK_STR(tn_text(), "Apple/see [[Cherry]] now/");
    CHECK_EQ(doc_modified(d), 1);
    tn_cmd(CMD_NOTES_OTHER, NULL);
    CHECK(tn_has("a.gw", "Red"));       /* the first save is complete */
    CHECK_EQ(doc_modified(nt_now->doc), 1);
    CHECK_EQ(nt_select(nt_now, "c.gw"), GE_OK);
    tn_settle();
    CHECK(!tn_has("a.gw", "Red"));
    CHECK(tn_has("a.gw", "@h1 Apple"));
    CHECK_STR(tn_titles(&nt_now->book), "Apple/Banana/Cherry/Date");
    tn_close();
}

/* Not more than two wait; the oldest is completed. */
static void test_many(void)
{
    set_up();
    app_setting_set("notes.sort", "title");
    tui_cmd(CMD_NOTES_SELECT, NULL);
    ed_goto(nt_now->v, 0);
    tk_type('A');
    CHECK_EQ(nt_select(nt_now, "b.gw"), GE_OK);
    CHECK_EQ(nt_show(nt_now, 1), 1);
    nt_focus(nt_now, NT_EDIT);
    tk_type('A');
    CHECK_EQ(nt_now->nkept, 1);
    CHECK_EQ(nt_select(nt_now, "c.gw"), GE_OK);
    CHECK_EQ(nt_show(nt_now, 1), 1);
    tk_type('A');
    CHECK_EQ(nt_now->nkept, 2);
    CHECK(!tn_has("a.gw", "AApple"));
    CHECK_EQ(nt_select(nt_now, "d.gw"), GE_OK);
    CHECK_EQ(nt_show(nt_now, 0), 1);
    CHECK_EQ(nt_now->nkept, 2);
    CHECK(tn_has("a.gw", "AApple"));
    CHECK(!tn_has("b.gw", "ABanana"));
    CHECK(!tn_has("c.gw", "ACherry"));
    CHECK_STR(tn_titles(&nt_now->book), "AApple/ABanana/ACherry/Date");
    tn_settle();
    CHECK(tn_has("b.gw", "ABanana"));
    CHECK(tn_has("c.gw", "ACherry"));
    CHECK(up_to_date("a.gw") && up_to_date("b.gw") && up_to_date("c.gw"));
    tn_close();
}

/* Closing the window, the end of the session, another notebook. */
static void test_end(void)
{
    set_up();
    change_and_leave("Red ");
    tui_cmd(CMD_WINDOW_CLOSE, NULL);
    CHECK(nt_now == NULL);
    CHECK(tn_has("a.gw", "Red Apple"));
    CHECK_EQ(app_new("notes"), GE_OK);
    tn_settle();
    change_and_leave("New ");
    CHECK_EQ(nt_now->nkept, 1);
    tn_cmd(CMD_NOTES_BOOK, "work");
    CHECK_EQ(nt_now->nkept, 0);
    CHECK_EQ(nt_now->book.n, 0);
    CHECK(tn_has(left, "@h1 New "));
    tn_cmd(CMD_NOTES_BOOK, "general");
    change_and_leave("Old ");
    CHECK_EQ(nt_now->nkept, 1);
    tui_cmd(CMD_APP_QUIT, NULL);
    CHECK_EQ(nt_now->nkept, 0);
    CHECK(tn_has(left, "@h1 Old "));
    tn_close();
}

/* Export reads what was saved. */
static void test_export(void)
{
    set_up();
    change_and_leave("Red ");
    CHECK_EQ(nt_now->nkept, 1);
    to_disk();
    CHECK_EQ(nt_export_note(tn_path("a.gw"), "one.md", WF_MD), GE_OK);
    CHECK(strstr(tn_read("one.md"), "# Red Apple") != NULL);
    CHECK_EQ(nt_now->nkept, 1);
    CHECK_EQ(tn_cmd(CMD_NOTES_EXPORTALL, "all.gw"), GE_OK);
    CHECK(strstr(tn_read("all.gw"), "@h1 Red Apple") != NULL);
    CHECK(strstr(tn_read("all.gw"), "@h1 Date") != NULL);
    tn_close();
}

/* Commands that need the lock of a note that waits. */
static void test_locks(void)
{
    static const Step yes[] = { { 'y', 0, 0 } };
    DocLockInfo lock;
    TuiArg arg;

    set_up();
    change_and_leave("Red ");
    CHECK_EQ(nt_select(nt_now, "c.gw"), GE_OK);
    CHECK_EQ(nt_now->nkept, 1);
    memset(&arg, 0, sizeof arg);
    arg.str = "Plum";
    ASKING(yes, tui_cmd(CMD_NOTES_RENAME, &arg));
    CHECK(tn_has("c.gw", "@h1 Plum"));
    CHECK(tn_has("a.gw", "@h1 Red Apple"));
    CHECK(tn_has("a.gw", "see [[Plum]] now"));
    /* Into the trash goes what was saved. */
    CHECK_EQ(nt_select(nt_now, "b.gw"), GE_OK);
    change_and_leave("Old ");
    CHECK_EQ(nt_select(nt_now, "b.gw"), GE_OK);
    CHECK_EQ(nt_now->nkept, 1);
    SCRIPT(yes);
    CHECK_EQ(tui_cmd(CMD_NOTES_DELETE, NULL), GE_OK);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(nt_now->nkept, 0);
    CHECK_EQ(doc_lock_query(tn_path("b.gw"), &lock), GE_NOTFOUND);
    tn_settle();
    CHECK_EQ(nt_id_of(&nt_now->book, "b.gw"), NT_NONE);
    tn_close();
}

#ifdef GUS_HOST
extern int chmod(const char *, unsigned);

/* The file cannot be written: that is said once, nothing is lost. */
static void test_error(void)
{
    int i, told = 0;

    set_up();
    app_docs_start();           /* which tells the user */
    change_and_leave("Red ");
    chmod(tn_dir, 0555);
    for (i = 0; i < 20; i++) {
        (void)step();
        tui_update();
        if (dt_sees("your work is safe")) {
            told++;
            tui_status_msg("other");
            tui_update();
        }
    }
    app_docs_end();
    CHECK(told >= 1);           /* again when it is tried again, */
    CHECK(app_note(0) != NULL && app_note(1) == NULL);  /* noted once */
    CHECK_EQ(nt_now->nkept, 1);
    CHECK(!tn_has("a.gw", "Red"));
    CHECK(saved_with(tn_path("a.gw"), "Red Apple"));
    chmod(tn_dir, 0755);
    tn_close();
    CHECK(tn_has("a.gw", "Red Apple"));
    /* Not even at the end: it is there when the note is opened again. */
    set_up();
    change_and_leave("Red ");
    chmod(tn_dir, 0555);
    tn_close();
    chmod(tn_dir, 0755);
    CHECK(!tn_has("a.gw", "Red"));
    CHECK(saved_with(tn_path("a.gw"), "Red Apple"));
    CHECK_EQ(app_new("desk"), GE_OK);
    tn_open(0);
    CHECK_STR(tn_text(), "Red Apple/see [[Cherry]] now/");
    tn_close();
}

/* The sign of the note that is shown tells the truth, too. */
static void test_error_sign(void)
{
    int i;

    set_up();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("Red ");
    chmod(tn_dir, 0555);
    tui_cmd(CMD_FILE_SAVE, NULL);
    for (i = 0; i < 20; i++)
        (void)step();
    tui_update();
    CHECK(!tn_has("a.gw", "Red"));
    tui_status_msg("");                 /* "... not written yet ..." */
    tui_update();
    CHECK(dt_sees("INS Not saved"));
    chmod(tn_dir, 0755);
    tui_cmd(CMD_FILE_SAVE, NULL);
    tn_settle();
    CHECK(!dt_sees("INS Not saved"));
    CHECK(tn_has("a.gw", "Red Apple"));
    tn_close();
}

/* Another session has taken the note over. */
static void test_taken(void)
{
    char journal[GUS_PATH_MAX];
    int i, told = 0;

    set_up();
    app_docs_start();
    change_and_leave("Red ");
    CHECK_EQ(os_path_sidecar(journal, sizeof journal, tn_path("a.gw"), 'j'),
             GE_OK);
    os_remove(journal);
    tn_note("a.gw", "%gus write 1\n@h1 Apricot\n");
    for (i = 0; i < 20; i++) {
        (void)step();
        tui_update();
        if (dt_sees("was taken over")) {
            told++;
            tui_status_msg("other");
            tui_update();
        }
    }
    app_docs_end();
    CHECK_EQ(told, 1);
    CHECK_EQ(nt_now->nkept, 0);
    tn_settle();
    CHECK(tn_has("a.gw", "Apricot"));
    CHECK_STR(tn_titles(&nt_now->book), "Apricot/Banana/Cherry/Date");
    tn_close();
}
#endif

/* The window's idle work saves a changed note in one slice and shows the next
 * in another. */
static void test_slices(void)
{
    set_up();
    tn_cmd(CMD_NOTES_SELECT, NULL);
    tn_type("Red ");
    tn_cmd(CMD_NOTES_OTHER, NULL);
    tui_cmd(CMD_EDIT_DOWN, NULL);
    CHECK_EQ(step(), 1);
    CHECK_EQ(doc_modified(nt_now->doc), 0);
    CHECK_STR(tn_text(), "Red Apple/see [[Cherry]] now/");
    CHECK_EQ(nt_now->nkept, 0);
    CHECK_EQ(step(), 1);
    CHECK_STR(tn_text(), "Banana/yellow/");
    CHECK_EQ(nt_now->nkept, 1);
    /* The cache waits for the file. */
    CHECK_EQ(nt_now->book.dirty, 1);
    while (nt_now->nkept > 0) {
        (void)step();
        CHECK(nt_now->book.f < 0 || nt_now->book.state != 4);
    }
    CHECK_EQ(nt_now->book.dirty, 1);
    tn_settle();
    CHECK_EQ(nt_now->book.dirty, 0);
    tn_close();
}

/* ---- a power failure ---- */

static char other[GUS_PATH_MAX];        /* a directory for copies */

static void copy(const char *from, const char *to)
{
    static u8 buf[512];
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    if (f < 0) {
        os_remove(to);
        return;
    }
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(g >= 0);
    while ((n = os_read(f, buf, sizeof buf)) > 0)
        CHECK_EQ(os_write(g, buf, (u16)n), n);
    os_close(f);
    os_close(g);
}

/* Copies the note and what belongs to it as a machine that stopped now would
 * have them (the locks end with it), and opens the copy. */
static void stopped(const char *text)
{
    static const char sides[] = "jts";
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX], j1[GUS_PATH_MAX];
    char j2[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *d;
    const char *p;
    static char buf[GUS_PATH_MAX];
    u16 n;

    gus_strlcpy(from, tn_path("a.gw"), sizeof from);
    os_path_join(to, sizeof to, other, "a.gw");
    copy(from, to);
    CHECK_EQ(os_path_sidecar(j1, sizeof j1, from, 'j'), GE_OK);
    CHECK_EQ(os_path_sidecar(j2, sizeof j2, to, 'j'), GE_OK);
    to_disk();
    copy(j1, j2);
    for (p = sides + 1; *p; p++) {
        CHECK_EQ(jr_alt_path(from, sizeof from, j1, *p), GE_OK);
        CHECK_EQ(jr_alt_path(buf, sizeof buf, j2, *p), GE_OK);
        copy(from, buf);
    }
    CHECK(saved_with(to, text));
    CHECK_EQ(nt_doc_open(&d, to, 0, &info), GE_OK);
    CHECK_EQ(info.journal_dropped, 0);
    n = tx_read(((TxDoc *)doc_model(d))->text, 0, (u8 *)buf, sizeof buf - 1);
    buf[n] = 0;
    CHECK(strstr(buf, text) != NULL);
    CHECK_EQ(doc_modified(d), 0);
    doc_close(d);
}

static void test_power(void)
{
    int steps = 0;

    CHECK_EQ(nt_book_dir(other, sizeof other, "other"), GE_OK);
    set_up();
    change_and_leave("Red ");
    stopped("Red Apple\nsee");
    while (nt_now->nkept > 0 && steps < 50) {
        (void)step();
        stopped("Red Apple\nsee");
        steps++;
    }
    CHECK(steps > 4 && steps < 50);
    CHECK(tn_has("a.gw", "Red Apple"));
    stopped("Red Apple\nsee");
    tn_close();
}

/* ---- the list ---- */

/* The list gets the same from the document as from its file. */
static void test_scan(void)
{
    static const char *const notes[] = {
        "%gus write 1\n",
        "%gus write 1\n%tags  red   big \n%pin 1\n@p \n@p  \n@h1 A \\b{bold} "
            "title\n@p x [[One]] [[two]] [[one]]\n",
        "%gus write 1\n@p \\f{page} of \\foo{raw} text \\{x\\}\n",
        "%gus write 1\n@h1 See [[Li\\b{nk} it]] and [[ not ]\n"
            "@p this]] [x] [[[y]] [[]] [[a[b]]\n@tr a\tb\n",
        "%gus write 1\n@h1 \\cs{1}Said\\ce{1} \\ins{new}\\del{old} \\i{end}"
            "\n@cm 1 0 open 5 Ann\tWhy [[no]]?\n",
        "%gus write 1\n@h1 A title that goes on for much longer than there is "
            "room in the list, and then some more of it so that it is cut\n"
    };
    static NtInfo a, b;
    static u32 buf[NT_BUF / 4];
    char path[GUS_PATH_MAX];
    void *model;
    u16 i;

    tn_clear();
    gus_strlcpy(path, tn_path("s.gw"), sizeof path);
    for (i = 0; i < GUS_COUNT(notes); i++) {
        tn_put(path, notes[i]);
        CHECK_EQ(nt_scan(path, &a, (u8 *)buf), GE_OK);
        CHECK_EQ(doc_read(&model, &ed_doctype_write, path), GE_OK);
        nt_scan_text((TxDoc *)model, &b);
        tx_doc_free((TxDoc *)model);
        CHECK_STR(b.title, a.title);
        CHECK_STR(b.tags, a.tags);
        CHECK_EQ(b.flags, a.flags);
        CHECK_EQ(b.nlink, a.nlink);
        CHECK(memcmp(b.link, a.link, a.nlink * sizeof(u32)) == 0);
    }
}

/* Looking ahead ends, at the ends of the list, too. */
static void test_ahead(void)
{
    u16 i;

    set_up();
    CHECK_EQ(nt_now->ahead, 0);
    for (i = 1; i < 4; i++) {
        nt_go(nt_now, i);
        CHECK_EQ(nt_show(nt_now, 0), 1);
        CHECK_EQ(nt_now->ahead, os_names_83() ? 0 : 1);
        tn_settle();
        CHECK_EQ(nt_now->ahead, 0);
    }
    nt_go(nt_now, 0);
    CHECK_EQ(nt_now->dir, -1);
    CHECK_EQ(nt_show(nt_now, 0), 1);
    tn_settle();
    CHECK_EQ(nt_now->ahead, 0);
    tn_close();
}

int main(int argc, char **argv)
{
    tn_main(argc, argv);
    GT_RUN(test_leave);
    GT_RUN(test_sign);
    GT_RUN(test_back);
    GT_RUN(test_many);
    GT_RUN(test_end);
    GT_RUN(test_export);
    GT_RUN(test_locks);
#ifdef GUS_HOST
    GT_RUN(test_error);
    GT_RUN(test_error_sign);
    GT_RUN(test_taken);
#endif
    GT_RUN(test_slices);
    GT_RUN(test_power);
    GT_RUN(test_scan);
    GT_RUN(test_ahead);
    tk_end();
    return GT_END();
}
