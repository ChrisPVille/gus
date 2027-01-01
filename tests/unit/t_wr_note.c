/* t_wr_note.c -- Write: comments and versions, as a user works with them. */
#include "gtest.h"
#include "t_wr.h"
#include "doc_int.h"
#include "tui_dlg.h"

static const Step enter[] = { { 0, "\r", 0 } };

static void open_letter(void)
{
    static const char letter[] =
        "%gus write 1\n@h1 The Mill\n"
        "@p The mill stood by the river for two hundred years.\n"
        "@p Nobody knows who built it.\n";

    CHECK_EQ(app_setting_set("spell.marks", "0"), GE_OK);
    wr_spell_reset();
    wt_write("mill.gw", letter);
    os_remove(os_names_83() ? "mill.gwj" : ".mill.gw.gj");
    CHECK_EQ(app_open("mill.gw"), GE_OK);
    wt_pause();
}

/* Types on the terminal. */
static void type(const char *s)
{
    Step one;

    one.key = 0;
    one.fn = NULL;
    one.bytes = s;
    tk_run(&one, 1);
    wt_drain();
}

static const TxDoc *tx(void)
{
    return wt_win()->d->tx;
}

/* "from-to author? text", '#' in front if resolved, '>' for a reply. */
static const char *note(int i)
{
    static char buf[100];
    TxComment c;

    if (tx_cmt_get(tx(), i, &c) != GE_OK)
        return "none";
    gus_fmt(buf, sizeof buf, "%s%s%lu-%lu %s", c.flags & TXC_DONE ? "#" : "",
            c.parent ? ">" : "", (unsigned long)c.from, (unsigned long)c.to,
            c.text);
    return buf;
}

static void test_comment(void)
{
    static const Step typed[] = { { 0, "Which one?\r", 0 } };
    static const Step esc[] = { { 0, "\033", 0 } };
    char me[32];

    wt_open_tty();
    open_letter();
    CHECK(!(tui_cmd_state(CMD_NOTE_LIST) & TUI_CS_ENABLED));
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_NOTFOUND);
    /* The word at the cursor. */
    ed_goto(wt_win()->v, 15);
    ASKING(typed, CHECK_EQ(tui_cmd(CMD_NOTE_ADD, NULL), GE_OK));
    CHECK_STR(note(0), "13-17 Which one?");
    ASKING(esc, CHECK_EQ(tui_cmd(CMD_NOTE_ADD, NULL), GE_CANCEL));
    CHECK_EQ(tx_cmt_count(tx()), 1);
    /* The selection. */
    ed_select(wt_win()->v, 27, 36);
    CHECK_EQ(wt_cmd(CMD_NOTE_ADD, "Name it"), GE_OK);
    CHECK_STR(note(1), "27-36 Name it");
    CHECK(doc_modified(wt_win()->d->doc));

    /* The status line shows it when the cursor rests in it. */
    CHECK_EQ(os_user_name(me, sizeof me), GE_OK);
    ed_goto(wt_win()->v, 0);
    wt_pause();
    CHECK(!tk_shows(23, "Which one?"));
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 13);
    wt_pause();
    CHECK(tk_shows(23, "Which one?"));
    CHECK(tk_shows(23, me));
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 27);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 13);
    CHECK_EQ(wt_cmd(CMD_NOTE_PREV, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 27);

    /* It follows the text; undo takes it back. */
    ed_goto(wt_win()->v, 0);
    type("Old ");
    CHECK_STR(note(0), "17-21 Which one?");
    while (wt_cmd(CMD_EDIT_UNDO, NULL) == GE_OK)
        ;
    CHECK_EQ(tx_cmt_count(tx()), 0);
    while (wt_cmd(CMD_EDIT_REDO, NULL) == GE_OK)
        ;
    CHECK_STR(note(1), "31-40 Name it");
    /* It is in the file. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(gus_strstr(wt_read("mill.gw"), "The \\cs{1}mill\\ce{1} stood", 0)
          != NULL);
    CHECK(gus_strstr(wt_read("mill.gw"), "\tName it\n", 0) != NULL);
    wt_close();
}

static void test_list(void)
{
    static const Step reply[] = {
        { 0, "\033r", 0 }, { 0, "The old one\r", 0 }, { 0, "\033", 0 }
    };
    static const Step change[] = {
        { 0, "\033h", 0 }, { 0, "! ", 0 }, { 0, "\r", 0 }, { 0, "\033", 0 }
    };
    static const Step resolve[] = { { 0, "\033s", 0 }, { 0, "\033", 0 } };
    static const Step go[] = { { 0, "\033[B", 0 }, { 0, "\033[B", 0 },
                               { 0, "\r", 0 } };
    static const Step no[] = { { 0, "\033d", 0 }, { 0, "n", 0 },
                               { 0, "\033", 0 } };
    static const Step yes[] = { { 0, "\033d", 0 }, { 0, "y", 0 },
                                { 0, "\033", 0 } };
    static const Step last[] = { { 0, "\033d", 0 }, { 0, "y", 0 } };

    wt_open_tty();
    open_letter();
    ed_goto(wt_win()->v, 28);
    CHECK_EQ(wt_cmd(CMD_NOTE_ADD, "Name it"), GE_OK);
    ed_goto(wt_win()->v, 15);
    CHECK_EQ(wt_cmd(CMD_NOTE_ADD, "Which one?"), GE_OK);
    ASKING(reply, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_STR(note(2), ">13-17 The old one");
    ASKING(change, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK(gus_strstr(note(1), "! ", 0) != NULL);
    ASKING(go, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(ed_pos(wt_win()->v), 27);
    ed_goto(wt_win()->v, 14);
    ASKING(resolve, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(note(1)[0], '#');
    wt_cmd(CMD_NOTE_NEXT, NULL);
    CHECK_EQ(ed_pos(wt_win()->v), 27);
    wt_cmd(CMD_NOTE_NEXT, NULL);        /* resolved ones are passed over */
    CHECK_EQ(ed_pos(wt_win()->v), 27);
    ed_goto(wt_win()->v, 14);
    ASKING(resolve, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(note(1)[0], '1');
    ASKING(no, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(tx_cmt_count(tx()), 3);
    ASKING(yes, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(tx_cmt_count(tx()), 1);    /* with its reply */
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(tx_cmt_count(tx()), 3);
    CHECK_EQ(wt_cmd(CMD_EDIT_REDO, NULL), GE_OK);
    ASKING(last, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(tx_cmt_count(tx()), 0);
    wt_close();
}

static void gold_notes(void)
{
    dt_gold("write_notes_vt100");
}

static void gold_versions(void)
{
    dt_gold("write_versions_vt100");
}

/* The time and the user are not the same twice: fixed ones. */
static void put_note(u16 id, u16 parent, u32 from, u32 to, const char *who,
                     const char *text)
{
    static u8 op[200];
    TxComment c;

    c.id = id;
    c.parent = parent;
    c.flags = (u8)(id == 3 ? TXC_DONE : 0);
    c.time = 1767000000UL + id * 60UL;
    c.from = from;
    c.to = to;
    c.author = who;
    c.text = text;
    CHECK_EQ(doc_apply(wt_win()->d->doc, op,
                       tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
}

static void test_screens(void)
{
    static const Step list[] = { { 0, 0, gold_notes }, { 0, "\033", 0 } };

    wt_open_tty();
    open_letter();
    put_note(1, 0, 13, 17, "Ann", "Which mill is this? There are two of "
             "them, and only one is that old.");
    put_note(2, 1, 0, 0, "Bob", "The upper one");
    put_note(3, 0, 27, 36, "Ann", "Name the river");
    ed_goto(wt_win()->v, 14);
    wt_pause();
    dt_gold("write_comment_vt100");
    ASKING(list, tui_cmd(CMD_NOTE_LIST, NULL));
    wt_close();
}

/* Comments that touch become one mark. */
static void test_marks(void)
{
    EdMark m[4];
    WrWin *w;

    wt_open_mem();
    open_letter();
    w = wt_win();
    put_note(1, 0, 13, 17, "A", "a");
    put_note(2, 0, 20, 25, "A", "b");
    put_note(4, 0, 15, 21, "A", "c");
    put_note(5, 0, 30, 35, "A", "d");
    CHECK_EQ(wr_marks(w, w->v, 9, 60, m, 4), 2);
    CHECK(m[0].from == 13 && m[0].to == 25 && m[0].note);
    CHECK(m[1].from == 30 && m[1].to == 35);
    CHECK_EQ(wr_marks(w, w->v, 16, 32, m, 1), 1);
    CHECK_EQ(wr_marks(w, w->v, 14, 16, m, 4), 1);
    CHECK(m[0].from == 14 && m[0].to == 16);
    CHECK_EQ(wr_marks(w, w->v, 35, 60, m, 4), 0);
    wt_close();
}

/* ================= versions ================= */

/* The beginning of the active document, with what is new in {} and what is
 * gone in []. */
static const char *changes(void)
{
    static char buf[43];
    const TxStore *t = tx()->text;
    u32 pos;
    u16 a, last = 0, k = 0;

    for (pos = 0; k < sizeof buf - 3; pos++) {
        a = (u16)(tx_attr(t, pos) & (TXA_SUG_INS | TXA_SUG_DEL));
        if (tx_char(t, pos) == '\n')
            a = 0;
        if (a != last && last)
            buf[k++] = last == TXA_SUG_INS ? '}' : ']';
        if (a != last && a)
            buf[k++] = a == TXA_SUG_INS ? '{' : '[';
        last = a;
        buf[k++] = (char)(tx_char(t, pos) == '\n' ? '/'
                                                  : tx_char(t, pos));
    }
    buf[k] = 0;
    return buf;
}

static void see_version(void)
{
    CHECK(dt_sees("is an earlier version"));
}

static int limit_seen;

static void see_limit(void)
{
    limit_seen = dt_sees("(KB):  37 ");
}

static void test_versions(void)
{
    static const Step usual[] = { { 0, 0, see_limit }, { 0, "\033", 0 } };
    static const Step view[] = { { 0, "\033[B", 0 }, { 0, "\r", 0 } };
    static const Step keep_no[] = {
        { 0, 0, see_version }, { 0, "\033", 0 }
    };
    static const Step keep_as[] = {
        { 0, "n", 0 }, { 0, "first.gw\r", 0 }
    };
    static const Step keep_yes[] = { { 0, "y", 0 } };
    static const Step compare[] = {
        { 0, "\033[B", 0 }, { 0, "\033[B", 0 }, { 0, "\033m", 0 }
    };
    static const Step first[] = { { 0, "\033m", 0 }, { 0, "\r", 0 } };
    static const Step restore[] = {
        { 0, "\033[B", 0 }, { 0, "\033[B", 0 }, { 0, "\033r", 0 }
    };
    static const Step save[] = { { 0, "\033s", 0 }, { 0, "to Bob\r", 0 } };
    static const Step limit[] = {
        { 0, "\033k", 0 }, { 0, "\b\b\b\b\r", 0 }, { 0, "\r", 0 },
        { 0, "99", 0 }, { 0, "\033", 0 }
    };
    DocHist *h;
    DocVersion v;

    wt_open_tty();
    open_letter();
    ASKING(enter, tui_cmd(CMD_FILE_VERSIONS, NULL));    /* there is none */
    ed_goto(wt_win()->v, 9);
    type("Once ");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEVERSION, "first draft"), GE_OK);
    CHECK(!doc_modified(wt_win()->d->doc));
    ed_goto(wt_win()->v, 18);
    type("wind");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);

    ASKING(view, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK(gus_strstr(tui_win_title(tui_win_active()), "mill.gw of ", 0)
          != NULL || gus_strstr(tui_win_title(tui_win_active()),
                                "MILL.GW of ", 0) != NULL);
    CHECK(strncmp(wt_text(), "The Mill/Once The mill stood", 28) == 0);
    type("x");
    CHECK(strncmp(wt_text(), "The Mill/Once", 13) == 0);
    CHECK(tui_cmd_state(CMD_FILE_SAVE) & TUI_CS_ENABLED);
    CHECK(!(tui_cmd_state(CMD_FILE_VERSIONS) & TUI_CS_ENABLED));
    /* Save cannot save it, but offers what can be done. */
    ASKING(keep_no, tui_cmd(CMD_FILE_SAVE, NULL));
    CHECK(doc_read_only(wt_win()->d->doc));
    ASKING(keep_as, tui_cmd(CMD_FILE_SAVE, NULL));
    CHECK(wt_exists("first.gw"));
    CHECK(!doc_read_only(wt_win()->d->doc));
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    ASKING(view, tui_cmd(CMD_FILE_VERSIONS, NULL));
    ASKING(keep_yes, tui_cmd(CMD_FILE_SAVE, NULL));
    CHECK(!doc_read_only(wt_win()->d->doc));
    CHECK(strncmp(wt_text(), "The Mill/Once The mill stood", 28) == 0);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(strncmp(wt_text(), "The Mill/Once The windmill", 26) == 0);
    CHECK_EQ(wt_cmd(CMD_WINDOW_NEXT, NULL), GE_OK);
    CHECK(doc_read_only(wt_win()->d->doc));
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);

    ASKING(compare, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK_STR(changes(), "The Mill/{Once }The [mill]{windmill} sto");
    CHECK_EQ(ed_pos(wt_win()->v), 0);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 9);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 18);
    CHECK_EQ(wt_cmd(CMD_NOTE_PREV, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 9);
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    ASKING(first, tui_cmd(CMD_FILE_VERSIONS, NULL));    /* the same */
    CHECK(!doc_read_only(wt_win()->d->doc));

    ASKING(restore, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK(strncmp(wt_text(), "The Mill/The mill stood", 23) == 0);
    CHECK(doc_modified(wt_win()->d->doc));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(strncmp(wt_text(), "The Mill/Once The windmill", 26) == 0);
    CHECK(!doc_modified(wt_win()->d->doc));

    ASKING(save, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK_EQ(doc_hist_open(&h, wt_win()->d->doc), GE_OK);
    CHECK_EQ(doc_hist_count(h), 4);
    CHECK_EQ(doc_hist_get(h, 0, &v), GE_OK);
    CHECK_STR(v.label, "to Bob");
    CHECK_EQ(doc_hist_get(h, 2, &v), GE_OK);
    CHECK_STR(v.label, "first draft");
    doc_hist_close(h);

    ASKING(limit, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK_STR(tx_prop_get(tx(), "history"), "99");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(tx_prop_get(tx(), "history") == NULL);
    /* Without one of its own the document has that of History Settings. */
    CHECK_EQ(app_setting_set("history.kb", "37"), GE_OK);
    ASKING(usual, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK(limit_seen);
    CHECK_EQ(app_setting_set("history.kb", ""), GE_OK);
    wt_close();
}

/* The dialog and a comparison, with times and names that stay the same. */
/* The next changes of this document are by somebody else, as if he had opened
 * it on his machine. */
static void as_user(u16 index, const char *name)
{
    Doc *d = wt_win()->d->doc;
    u8 b[40];
    u16 n = gus_vput(b, index);

    n = (u16)(n + gus_vput(b + n, strlen(name)));
    memcpy(b + n, name, strlen(name));
    CHECK_EQ(jr_append(&d->j, JR_AUTHOR, 0, d->rev, d->clock, 0, b,
                       (u16)(n + strlen(name))), GE_OK);
    d->author = index;
}

/* "INS Bob 12:00 Once /DEL Ann ..." of the active window. */
static const char *makers(void)
{
    static char buf[300];
    char one[40];
    TxComment c;
    int i;
    u16 k, n;

    buf[0] = 0;
    for (i = 0; tx_cmt_get(tx(), i, &c) == GE_OK; i++) {
        gus_fmt(one, sizeof one, "%s %s ", c.flags & TXC_DEL ? "-" : "+",
                c.author);
        gus_strlcat(buf, one, sizeof buf);
        n = (u16)strlen(buf);
        k = (u16)GUS_MIN(c.to - c.from, 20);
        k = tx_read(tx()->text, c.from, (u8 *)buf + n, k);
        buf[n + k] = 0;
        gus_strlcat(buf, "/", sizeof buf);
    }
    return buf;
}

/* The time of what is done, which goes on only when a test says so. */
static u32 noted;

static u32 noted_time(void)
{
    return noted;
}

/* From here on a change, a save and a version have this time, however long the
 * test takes and however often the document looks at the clock. */
static void clock_at(Doc *d, u32 t)
{
    noted = t;
    doc_clock = noted_time;
    d->clock = t;
}

/* A comparison says of each passage who changed it, and when that was saved
 * (SY-6). */
static void test_authorship(void)
{
    static const Step compare[] = {
        { 0, "\033[B", 0 }, { 0, "\033[B", 0 }, { 0, "\033m", 0 }
    };
    TxComment c;
    Doc *d;
    char when[20], line[80];
    u32 bob, cy;

    wt_open_tty();
    open_letter();
    d = wt_win()->d->doc;
    bob = os_time();
    cy = bob + 3600;
    clock_at(d, bob);
    ed_goto(wt_win()->v, 9);
    type("O");                          /* the journal begins */
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    as_user(8, "Bob");
    type("Once ");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    clock_at(d, cy);
    as_user(9, "Cy");
    ed_goto(wt_win()->v, 11);           /* in what Bob has written */
    type("--");
    ed_goto(wt_win()->v, 24);
    type("!");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    ASKING(compare, tui_cmd(CMD_FILE_VERSIONS, NULL));
    CHECK_STR(makers(), "+ Bob On/+ Cy --/+ Bob ce /+ Cy !/");
    CHECK_EQ(tx_cmt_get(tx(), 0, &c), GE_OK);
    CHECK_EQ(c.time, bob);
    CHECK_EQ(tx_cmt_get(tx(), 1, &c), GE_OK);
    CHECK_EQ(c.time, cy);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    wr_when(when, sizeof when, cy);
    gus_fmt(line, sizeof line, "Cy, %s: Insert \"--\"", when);
    tui_status_msg("");                 /* "Saved mill.gw" */
    wt_pause();
    CHECK(dt_sees(line));
    wt_close();
    doc_clock = os_time;
}

static void test_version_screens(void)
{
    static const Step dialog[] = { { 0, 0, gold_versions }, { 0, "\033", 0 }
    };
    static const Step compare[] = {
        { 0, "\033[B", 0 }, { 0, "\033m", 0 }
    };
    char path[GUS_PATH_MAX];
    WrWin *w;
    Doc *doc;
    u8 b[JR_ID];
    int i;

    wt_open_tty();
    open_letter();
    w = wt_win();
    doc = w->d->doc;
    if (doc->j.f < 0) {
        wt_close();             /* DOS makes the journal later; and the */
        return;                 /* screens are compared on the host */
    }
    CHECK_EQ(os_path_sidecar(path, sizeof path, "mill.gw", 'j'), GE_OK);
    gus_put32(b, doc->file.size);
    gus_put32(b + 4, doc->file.a);
    gus_put32(b + 8, doc->file.b);
    CHECK_EQ(jr_append(&doc->j, JR_AUTHOR, 0, 0, 0, 1,
                       (const u8 *)"\1\3Ann", 5), GE_OK);
    CHECK_EQ(jr_append(&doc->j, JR_SNAPSHOT, 0, 0, 1767000000UL, 1, b,
                       JR_ID), GE_OK);
    doc->author = 1;
    doc->later = 0;
    doc->snap_end = doc_journal_end(doc);
    for (i = 0; i < 3; i++) {
        clock_at(doc, 1767003600UL + 7200UL * (u32)i);
        ed_goto(w->v, i == 1 ? 22 : 9);
        if (i == 1)
            wt_cmd(CMD_EDIT_DELWORDRIGHT, NULL);
        type(i == 1 ? "fell " : "Long ago ");
        CHECK_EQ(wt_cmd(CMD_FILE_SAVEVERSION, i == 1 ? "for the printer"
                                                     : ""), GE_OK);
        CHECK_EQ(doc_finish(doc), GE_OK);
    }
    ed_goto(w->v, 9);                           /* a new status line */
    wt_pause();
    ASKING(dialog, tui_cmd(CMD_FILE_VERSIONS, NULL));
    ASKING(compare, tui_cmd(CMD_FILE_VERSIONS, NULL));
    tui_status_msg("");
    dt_gold("write_compare_vt100");
    wt_close();
    doc_clock = os_time;
}

/* The first command that the palette has found. */
static void see_first(void)
{
    TuiDlg *d = (TuiDlg *)tui_win_data(tui_win_active());
    int y, at = 0;

    while (d->idle(d->ctx))
        ;
    tui_update();
    for (y = 0; y < scr_rows() && at == 0; y++)
        if (gus_strstr(tk_row(y), "note.list", 0) != NULL)
            at = y;
    CHECK(at > 0 && gus_strstr(tk_row(at), "calc.note.list", 0) == NULL);
}

/* note.list is part of the name of calc.note.list, which is before it: a name
 * typed in full is that of its command. */
static void test_palette(void)
{
    static const Step list[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'n', 0, 0 }, { 'o', 0, 0 },
        { 't', 0, 0 }, { 'e', 0, 0 }, { '.', 0, 0 }, { 'l', 0, 0 },
        { 'i', 0, 0 }, { 's', 0, 0 }, { 't', 0, 0 }, { 0, 0, see_first },
        { '9', 0, 0 }, { SK_BKSP, 0, 0 }, { 0, 0, see_first },
        { SK_ESC, 0, 0 }
    };

    wt_open_mem();
    open_letter();
    RUN(list);
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_comment);
    GT_RUN(test_list);
    GT_RUN(test_screens);
    GT_RUN(test_marks);
    GT_RUN(test_versions);
    GT_RUN(test_authorship);
    GT_RUN(test_version_screens);
    GT_RUN(test_palette);
    tk_end();
    return GT_END();
}
