/* t_wr_sug.c -- Write: suggest mode (WR-14) as a user works with it: the
 * mode, the list, whole documents, other views on the screen, on pages and in
 * files, replacing, and what is left after a crash at any moment. */
#include "gtest.h"
#include "t_wr.h"

static void open_letter(void)
{
    static const char letter[] =
        "%gus write 1\n@h1 The Mill\n"
        "@p The mill stood by the river for two hundred years.\n"
        "@p Nobody knows who built it.\n";

    CHECK_EQ(app_setting_set("spell.marks", "0"), GE_OK);
    CHECK_EQ(app_setting_set("user.name", "Ann Lee"), GE_OK);
    CHECK_EQ(app_setting_set("user.initials", ""), GE_OK);
    wr_spell_reset();
    wt_write("mill.gw", letter);
    os_remove(os_names_83() ? "mill.gwj" : ".mill.gw.gj");
    CHECK_EQ(app_open("mill.gw"), GE_OK);
    wt_pause();
}

static const TxDoc *tx(void)
{
    return wt_win()->d->tx;
}

static void type(const char *s)
{
    Step one;

    one.key = 0;
    one.fn = NULL;
    one.bytes = s;
    tk_run(&one, 1);
    wt_drain();
}

/* The usual changes: a word replaced, one put in, one deleted, a format. */
static void suggest(void)
{
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ed_select(wt_win()->v, 13, 17);
    type("tower");
    ed_goto(wt_win()->v, 0);
    type("Old ");
    ed_goto(wt_win()->v, tx_len(tx()->text) - 1);
    CHECK_EQ(wt_cmd(CMD_EDIT_DELWORDLEFT, NULL), GE_OK);
    ed_goto(wt_win()->v, 25);
    CHECK_EQ(wt_cmd(CMD_PARA_CENTER, NULL), GE_OK);
}

/* The text of the active window with [inserted] and (deleted). */
static const char *shown(void)
{
    static char buf[300];
    const TxStore *t = tx()->text;
    u32 pos;
    u16 n = 0, a;
    u8 ch;
    int on = 0, now;

    for (pos = 0; pos < tx_len(t) && n < sizeof buf - 4; pos++) {
        ch = tx_char(t, pos);
        a = tx_attr(t, pos);
        now = ch == '\n' ? (a & TXP_SUG_DEL ? 2 : a & TXP_SUG_INS ? 1 : 0)
                         : (a & TXA_SUG_DEL ? 2 : a & TXA_SUG_INS ? 1 : 0);
        if (now != on && on)
            buf[n++] = on == 2 ? ')' : ']';
        if (now != on && now)
            buf[n++] = now == 2 ? '(' : '[';
        on = now;
        if (pos + 1 < tx_len(t))
            buf[n++] = (char)(ch == '\n' ? '/' : ch);
    }
    buf[n] = 0;
    return buf;
}

#define ALL "[Old ]The Mill/The (mill)[tower] stood by the river for two " \
    "hundred years./Nobody knows who built it(.)"
#define YES "Old The Mill/The tower stood by the river for two hundred " \
    "years./Nobody knows who built it"
#define NO "The Mill/The mill stood by the river for two hundred years./" \
    "Nobody knows who built it."

/* ================= the mode ================= */

static void test_mode(void)
{
    WrWin *w;

    wt_open_tty();
    open_letter();
    CHECK(!(tui_cmd_state(CMD_SUG_ACCEPT) & TUI_CS_ENABLED));
    CHECK_EQ(wt_cmd(CMD_SUG_ACCEPTALL, "*"), GE_NOTFOUND);
    suggest();
    CHECK(tui_cmd_state(CMD_SUG_MODE) & TUI_CS_CHECKED);
    CHECK_STR(shown(), ALL);
    CHECK_EQ(tx_sug_count(tx()), 5);
    wt_pause();
    CHECK(tk_shows(23, "SUG"));
    /* A new window is in the mode, too. */
    CHECK_EQ(wt_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    w = wt_win();
    CHECK(ed_suggesting(w->v));
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    CHECK(!ed_suggesting(wr_wins->v) && !ed_suggesting(wr_wins->next->v));
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);

    /* From one to the next: the replacement is one. */
    ed_goto(wt_win()->v, 1);
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 13);
    tui_status_msg("");                 /* "Suggesting is off" */
    wt_pause();
    CHECK(tk_shows(23, "Ann Lee"));
    CHECK_EQ(wt_cmd(CMD_NOTE_NEXT, NULL), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 17);
    CHECK_EQ(wt_cmd(CMD_SUG_REJECT, NULL), GE_OK);
    CHECK_EQ(tx_sug_count(tx()), 3);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(tx_sug_count(tx()), 5);

    /* All, and those of one author. */
    CHECK_EQ(wt_cmd(CMD_SUG_ACCEPTALL, "Bob"), GE_NOTFOUND);
    CHECK_EQ(wt_cmd(CMD_SUG_ACCEPTALL, "Ann Lee"), GE_OK);
    CHECK_STR(shown(), YES);
    CHECK_EQ(tx_cmt_count(tx()), 0);
    CHECK_EQ(tx_para_attr(tx()->text, 25) & TXP_ALIGN, TXP_ALIGN_CENTER);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(shown(), ALL);
    CHECK_EQ(wt_cmd(CMD_SUG_REJECTALL, "*"), GE_OK);
    CHECK_STR(shown(), NO);
    CHECK_EQ(tx_para_attr(tx()->text, 25), TXS_P);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    /* Only what is selected. */
    ed_select(wt_win()->v, 0, 13);
    CHECK_EQ(wt_cmd(CMD_SUG_ACCEPT, NULL), GE_OK);
    CHECK_STR(shown(), "Old The Mill/The (mill)[tower] stood by the river "
              "for two hundred years./Nobody knows who built it(.)");
    /* It is in the file, and comes back from there. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK(gus_strstr(wt_read("mill.gw"), "\\sd{2}\\del{mill}", 0) != NULL ||
          gus_strstr(wt_read("mill.gw"), "\\del{", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    CHECK_EQ(app_open("mill.gw"), GE_OK);
    CHECK_EQ(tx_sug_count(tx()), 4);
    CHECK_EQ(wt_cmd(CMD_SUG_REJECTALL, "*"), GE_OK);
    CHECK_STR(shown(), "Old " NO);
    wt_close();
}

static void test_replace(void)
{
    static const Step steps[] = {
        { 0, "the\t", 0 }, { 0, "a\033a", 0 }, { 0, "\r", 0 }
    };

    wt_open_tty();
    open_letter();
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ASKING(steps, tui_cmd(CMD_EDIT_REPLACE, NULL));
    CHECK_STR(shown(), "(The)[a] Mill/(The)[a] mill stood by (the)[a] river "
              "for two hundred years./Nobody knows who built it.");
    /* Once more: what is to go is not found again. */
    ASKING(steps, tui_cmd(CMD_EDIT_REPLACE, NULL));
    CHECK_EQ(tx_sug_count(tx()), 6);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(shown(), NO);
    wt_close();
}

/* ================= the list ================= */

static void fixed_note(u16 id, u16 parent, u8 flags, u32 from, u32 to,
                       const char *who, const char *text)
{
    static u8 op[200];
    TxComment c;
    u16 n;

    c.id = id;
    c.parent = parent;
    c.flags = flags;
    c.time = 1767000000UL + id * 60UL;
    c.from = from;
    c.to = to;
    c.author = who;
    c.text = text;
    n = tx_op_attr(op, sizeof op, from, to - from, TXA_SUG | TXA_BOLD,
                   flags & TXC_INS ? TXA_SUG_INS
                   : flags & TXC_DEL ? TXA_SUG_DEL
                   : flags & TXC_FMT ? TXA_BOLD : 0);
    CHECK_EQ(doc_apply(wt_win()->d->doc, op, n, 0), GE_OK);
    CHECK_EQ(doc_apply(wt_win()->d->doc, op,
                       tx_op_cmt(op, sizeof op, &c), 0), GE_OK);
}

static void gold_list(void)
{
    dt_gold("write_suggest_list_vt100");
}

static void test_list(void)
{
    static const Step look[] = { { 0, 0, gold_list }, { 0, "\033", 0 } };
    static const Step yes[] = { { 0, "\033a", 0 }, { 0, "\033", 0 } };
    static const Step no[] = { { 0, "\033j", 0 }, { 0, "\033", 0 } };

    wt_open_tty();
    open_letter();
    fixed_note(1, 0, TXC_DEL, 13, 17, "Ann Lee", "");
    fixed_note(2, 1, TXC_INS, 17, 23, "Ann Lee", "");
    fixed_note(3, 0, 0, 24, 26, "Bob", "Is this right?");
    fixed_note(4, 0, TXC_FMT, 27, 36, "Bob", "-b");
    ed_goto(wt_win()->v, 14);
    wt_pause();
    dt_gold("write_suggest_vt100");
    ASKING(look, tui_cmd(CMD_NOTE_LIST, NULL));
    ASKING(yes, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(tx_cmt_count(tx()), 2);
    CHECK_EQ(tx_char(tx()->text, 13), ' ');
    ed_goto(wt_win()->v, 30);
    ASKING(no, tui_cmd(CMD_NOTE_LIST, NULL));
    CHECK_EQ(tx_cmt_count(tx()), 1);
    CHECK_EQ(tx_attr(tx()->text, 25), 0);
    wt_close();
}

/* ================= finding and counting ================= */

static const Step enter[] = { { 0, "\r", 0 } };

/* What is suggested to be deleted is not found, unless it is wanted. */
static void test_find(void)
{
    static const Step no[] = { { 0, "n", 0 } };
    static const Step wanted[] = {
        { 0, "mill", 0 }, { 0, "\033l", 0 }, { 0, "\r", 0 }
    };
    static const Step bold[] = {
        { 0, "\177", 0 }, { 0, "\033l", 0 }, { 0, "\033f", 0 },
        { 0, "b", 0 }, { 0, "\r", 0 }
    };

    wt_open_tty();
    open_letter();
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ed_select(wt_win()->v, 13, 17);         /* "mill" */
    CHECK_EQ(wt_cmd(CMD_EDIT_DELETE, NULL), GE_OK);
    ed_select(wt_win()->v, 24, 26);         /* "by" */
    CHECK_EQ(wt_cmd(CMD_EDIT_DELETE, NULL), GE_OK);
    wt_cmd(CMD_EDIT_TOP, NULL);
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "mill"), GE_OK);
    CHECK_EQ(ed_pos(wt_win()->v), 8);       /* the heading's */
    ASKING(no, CHECK_EQ(tui_cmd(CMD_EDIT_FINDNEXT, NULL), GE_CANCEL));
    CHECK_EQ(ed_pos(wt_win()->v), 8);
    /* Text around a deletion does not match either. */
    wt_cmd(CMD_EDIT_TOP, NULL);
    ASKING(enter, CHECK_EQ(wr_find_text(wt_win(), "stood by the"),
                           GE_NOTFOUND));
    wt_cmd(CMD_EDIT_TOP, NULL);
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "the river"), GE_OK);
    ed_goto(wt_win()->v, 9);
    ASKING(wanted, tui_cmd(CMD_EDIT_FIND, NULL));
    CHECK_STR(wt_sel(), "mill");
    CHECK_EQ(ed_pos(wt_win()->v), 17);
    /* Bold that goes on into a deletion is found up to there. */
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ed_select(wt_win()->v, 18, 35);
    CHECK_EQ(wt_cmd(CMD_TEXT_BOLD, NULL), GE_OK);
    ed_goto(wt_win()->v, 0);
    ASKING(bold, tui_cmd(CMD_EDIT_FIND, NULL));
    CHECK_STR(wt_sel(), "stood ");
    wt_close();
}

/* The key takes back the suggestion at the cursor. */
static void test_reject_key(void)
{
    wt_open_tty();
    open_letter();
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ed_goto(wt_win()->v, 0);
    type("Old ");
    CHECK_EQ(tx_sug_count(tx()), 1);
    ed_goto(wt_win()->v, 1);
    type("\033:");
    CHECK_EQ(tx_sug_count(tx()), 0);
    CHECK_EQ(tx_char(tx()->text, 0), 'T');
    wt_close();
}

static char seen[14][81];

static void look_at(void)
{
    int y, i;

    y = dt_find("Shown");
    for (i = 0; i < 14; i++)
        gus_strlcpy(seen[i], y < 0 ? "" : tk_row(y + i), sizeof seen[0]);
}

static void test_count(void)
{
    static const Step look[] = { { 0, 0, look_at }, { 0, "\033", 0 } };

    wt_open_tty();
    open_letter();
    CHECK_EQ(wt_cmd(CMD_SUG_MODE, NULL), GE_OK);
    ed_select(wt_win()->v, 13, 17);         /* mill -> water mill */
    type("water mill");
    ed_goto(wt_win()->v, 0);
    type("Old. ");
    ASKING(look, CHECK_EQ(tui_cmd(CMD_DOC_COUNT, NULL), GE_OK));
    CHECK(strstr(seen[1], "Words ") != NULL);
    CHECK(strstr(seen[1], "19          19          17") != NULL);
    CHECK(strstr(seen[4], "4           4           3") != NULL);
    CHECK(strstr(seen[5], "3           3           3") != NULL);
    wt_close();
}

/* ================= other views ================= */

static const char *exported(const char *name, const char *view,
                            const char *format)
{
    static char *argv[8];
    static char a[] = "write", b[] = "--suggestions", c[] = "--export",
        d[] = "-o", e[] = "mill.gw";
    static char v[12], f[12], p[16];

    (void)doc_finish_all();     /* see to_disk() in t_doctoy.h */
    gus_strlcpy(v, view, sizeof v);
    gus_strlcpy(f, format, sizeof f);
    gus_strlcpy(p, name, sizeof p);
    argv[0] = a;
    argv[1] = b;
    argv[2] = v;
    argv[3] = c;
    argv[4] = f;
    argv[5] = d;
    argv[6] = p;
    argv[7] = e;
    CHECK_EQ(wr_batch(8, argv), 0);
    return wt_read(name);
}

static void test_views(void)
{
    WrDoc *d;
    WrWin *w;

    wt_open_tty();
    open_letter();
    suggest();
    CHECK_EQ(wt_cmd(CMD_VIEW_ACCEPTED, NULL), GE_OK);
    CHECK_STR(shown(), YES);
    CHECK_EQ(tx_cmt_count(tx()), 0);
    CHECK_EQ(tx_para_attr(tx()->text, 25) & TXP_ALIGN, TXP_ALIGN_CENTER);
    CHECK(doc_read_only(wt_win()->d->doc) && !doc_modified(wt_win()->d->doc));
    CHECK(!(tui_cmd_state(CMD_SUG_MODE) & TUI_CS_ENABLED));
    ed_goto(wt_win()->v, 0);
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "tower stood"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_VIEW_ORIGINAL, NULL), GE_OK);
    CHECK_STR(shown(), NO);
    CHECK_EQ(tx_para_attr(tx()->text, 25), TXS_P);
    w = wt_win();
    d = w->d;
    CHECK_EQ(wr_pages_wait(d), GE_OK);
    CHECK_EQ(d->npages, 1);
    CHECK_EQ(wt_cmd(CMD_FILE_CLOSE, NULL), GE_OK);
    CHECK_STR(shown(), ALL);

    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK_STR(exported("a.txt", "accepted", "txt"),
              "Old The Mill\nThe tower stood by the river for two hundred "
              "years.\nNobody knows who built it\n");
    CHECK_STR(exported("b.txt", "original", "txt"),
              "The Mill\nThe mill stood by the river for two hundred "
              "years.\nNobody knows who built it.\n");
    CHECK_STR(exported("c.txt", "shown", "txt"),
              "{++Old ++}The Mill\nThe {--mill--}{++tower++} stood by the "
              "river for two hundred years.\nNobody knows who built it"
              "{--.--}\n");
    CHECK(gus_strstr(exported("d.md", "shown", "md"),
                     "The {--mill--}{++tower++} stood", 0) != NULL);
    CHECK(gus_strstr(exported("e.gw", "shown", "gw"), "\n@sg ", 0) != NULL);
    CHECK(gus_strstr(exported("f.gw", "accepted", "gw"), "\n@sg ", 0) ==
          NULL);
    CHECK(gus_strstr(wt_read("f.gw"), "The tower stood", 0) != NULL);
    wt_close();
}

/* On paper: struck through, underlined, a bar at the side; or neither. */
static void test_pages(void)
{
    const char *s;

    wt_open_tty();
    open_letter();
    suggest();
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    s = exported("a.prn", "shown", "text");
    CHECK(gus_strstr(s, "millTower", 0) != NULL ||
          gus_strstr(s, "milltower", 0) != NULL);
    CHECK(gus_strstr(s, "----", 0) != NULL && gus_strstr(s, "|", 0) != NULL);
    s = exported("b.prn", "accepted", "text");
    CHECK(gus_strstr(s, "The tower stood", 0) != NULL);
    CHECK(gus_strstr(s, "|", 0) == NULL);
    s = exported("c.prn", "original", "text");
    CHECK(gus_strstr(s, "The mill stood", 0) != NULL);
    CHECK(gus_strstr(s, "|", 0) == NULL);
    (void)exported("a.ps", "shown", "ps");
    (void)exported("b.ps", "accepted", "ps");
    CHECK(!wt_same("a.ps", "b.ps"));
    wt_close();
}

/* ================= a crash at any moment ================= */

#define STATES 200

static u32 state[STATES];
static u16 states;

static u32 sum_of(const TxDoc *d)
{
    TxComment c;
    u32 sum = tx_checksum(d->text);
    int i;

    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++)
        if (c.from != c.to)
            sum = (sum * 31 + c.id * 7UL + c.from * 3 + c.to + c.flags) &
                0xFFFFFFFFUL;
    return sum;
}

static void note_state(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    (void)ctx;
    (void)op;
    (void)n;
    (void)origin;
    if (states < STATES)
        state[states++] = sum_of((const TxDoc *)doc_model(d));
}

/* Every character with a mark has its record. */
static int whole(const TxDoc *d)
{
    u32 pos;
    u16 a;

    for (pos = 0; pos < tx_len(d->text); pos++) {
        a = tx_attr(d->text, pos);
        if (tx_char(d->text, pos) == '\n')
            a = (u16)((a & TXP_SUG_INS ? TXA_SUG_INS : 0) |
                      (a & TXP_SUG_DEL ? TXA_SUG_DEL : 0));
        if (((a & TXA_SUG_INS) && tx_sug_at(d, pos, TXC_INS) < 0) ||
            ((a & TXA_SUG_DEL) && tx_sug_at(d, pos, TXC_DEL) < 0))
            return 0;
    }
    return 1;
}

/* Cuts a journal off after n bytes. */
static int cut(const char *from, const char *to, u32 n)
{
    static u8 buf[512];
    OsFile f = os_open(from, OS_RD);
    OsFile g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    i16 k = 1;

    CHECK(f >= 0 && g >= 0);
    while (n > 0 && (k = os_read(f, buf, (u16)GUS_MIN(n, sizeof buf))) > 0) {
        CHECK_EQ(os_write(g, buf, (u16)k), k);
        n -= (u32)k;
    }
    os_close(f);
    os_close(g);
    return k > 0;
}

static void test_crash(void)
{
#ifdef GUS_HOST
    const u32 by = 29;
#else
    const u32 by = 397;
#endif
    const char *all = os_names_83() ? "all.gwj" : ".all.gw.gj";
    const char *part = os_names_83() ? "part.gwj" : ".part.gw.gj";
    DocOpenInfo info;
    OsStat st;
    Doc *d;
    u32 n, sum;
    u16 i, most = 0;

    wt_open_tty();
    open_letter();
    states = 0;
    state[states++] = sum_of(tx());
    CHECK_EQ(doc_listen(wt_win()->d->doc, note_state, NULL), GE_OK);
    suggest();
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    ed_goto(wt_win()->v, 18);
    CHECK_EQ(wt_cmd(CMD_SUG_ACCEPT, NULL), GE_OK);
    ed_goto(wt_win()->v, 30);
    type("one\rtwo");
    CHECK_EQ(wt_cmd(CMD_SUG_REJECTALL, "*"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(states < STATES);
    wt_crash_copy("mill.gw", "all.gw");
    CHECK_EQ(app_copy_file("mill.gw", "part.gw", NULL, NULL), GE_OK);
    CHECK_EQ(os_stat(all, &st), GE_OK);
    for (n = 0; n <= st.size && gt_fails < 10; n += by) {
        (void)cut(all, part, n);
        CHECK_EQ(doc_open(&d, &ed_doctype_write, "part.gw", 0, &info), GE_OK);
        if (d == NULL)
            break;
        sum = sum_of((const TxDoc *)doc_model(d));
        for (i = 0; i < states && state[i] != sum; i++)
            ;
        CHECK(i < states);
        most = GUS_MAX(most, i);
        CHECK(whole((const TxDoc *)doc_model(d)));
        CHECK_EQ(tx_check(((const TxDoc *)doc_model(d))->text), GE_OK);
        doc_discard(d);
    }
    CHECK(most > states / 2);
    wt_close();
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    GT_RUN(test_mode);
    GT_RUN(test_replace);
    GT_RUN(test_list);
    GT_RUN(test_find);
    GT_RUN(test_reject_key);
    GT_RUN(test_count);
    GT_RUN(test_views);
    GT_RUN(test_pages);
    GT_RUN(test_crash);
    tk_end();
    return GT_END();
}
