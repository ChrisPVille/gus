/* t_peers.c -- colleagues in a shared document (docs/phase3/server.md, 5.5): their
 * marks in Write, Calc and Cards, how they follow the text, the list of them, and
 * what is painted when one moves. What the server would send is made here; the line
 * is in t_docrem.c, and gusd in t_gusd.c and tests/link. */
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "ed_int.h"
#include "wr_int.h"
#include "ca_ui.h"
#include "cd_int.h"
#include "gusedit.h"
#include "t_peer.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &write_module, &calc_module, &cards_module, &last_module
};

enum { WRITE, CALC, CARDS };

/* A batch of the others, as it comes from the server. */
static void remote(int slot, const u8 *op, u16 n)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    m.rev = doc_link(d)->srv_rev + 1;
    m.who = "x";
    CHECK_EQ(doc_ops_add(&m.ops, op, n, 0), GE_OK);
    pres->from = (u8)slot;
    CHECK_EQ(doc_link_msg(d, &m), GE_OK);
    pres->from = pres->own_slot;
    doc_ops_free(&m.ops);
    tk_drain();
}

static void acked(void)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_ACK;
    m.rev = doc_link(d)->srv_rev + 1;
    m.seq = seq;
    m.who = "";
    CHECK_EQ(doc_link_msg(d, &m), GE_OK);
}

/* ================= sessions ================= */

static void put_file(const char *path, const char *const *lines)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    for (; *lines != NULL; lines++)
        os_write(f, *lines, (u16)strlen(*lines));
    os_close(f);
}

static int stored;                      /* the session has stored screens */

static void begin(int type, int color)
{
    static const char *const text[] = {
        "%gus write 1\n", "@h1 Minutes\n", "@p One paragraph of some words that is "
        "long enough to be broken into two lines on the screen of a terminal.\n",
        "@p Present: Ann, Bob\n", "@p \n", "@p And the last.\n", NULL
    };
    static const char *const book[] = {
        "%gus calc 1\n", "%sheet 1 One\n", "A1\t\"Rent\n", "B3\t12\n", "C5\t3\n", "%sheet 2 Two\n", NULL
    };
    static const char *const cards[] = {
        "%gus rec 1\n", "%schema cards\n", "%sort name given\n",
        "%field name text:18 Last name\n", "%field given text:14 First name\n",
        "%field phone text:14 Phone\n", "%next 6\n",
        "@1\tBabbage\tCharles\t020\n", "@2\tHopper\tGrace\t555\n",
        "@3\tLovelace\tAda\t0002\n", "@4\tNaur\tPeter\t0199\n",
        "@5\tTuring\tAlan\t0123\n", NULL
    };
    static const char *const ends[] = { "gw", "gc", "grf" };
    static int made[2];                 /* no journal of the one before; and the
                                         * names on stored screens stay the same */
    char name[20];
    static const char *const *const files[] = { text, book, cards };

    CHECK(color ? tk_open_mem(80, 24) : tk_open_tty("vt100", 80, 24, 19200));
    gus_fmt(name, sizeof name, "%s%02d.%s", stored ? "peers" : "other", ++made[stored],
            ends[type]);
    app_apply_look();
    app_print_init();
    CHECK_EQ(app_module_use(gus_modules[type]), GE_OK);
    put_file(name, files[type]);
    CHECK_EQ(app_open(name), GE_OK);
    tk_drain();
    peer_begin(type == WRITE ? wr_docs->doc : type == CALC ? ca_docs->doc
               : cd_wins->book->doc);
}

static void end(int type)
{
    peer_end();
    if (type == CARDS) {
        cd_wins->book->drop = 1;
        cd_wins->book->drop_rev = doc_revision(d);
    }
    app_print_drop();
    tk_close();
    ed_clip_clear();
    app_reset();
    stored = 0;
}

static void gold(const char *name, int color)
{
    char full_name[40];
    int x, y, shape;

    gus_fmt(full_name, sizeof full_name, "%s%s", name, color ? "" : "_vt100");
    if (!color) {
        dt_gold(full_name);
        return;
    }
    tui_update();
    scr_mem_cursor(&x, &y, &shape);
    golden_check(full_name, scr_mem_cell, 80, 24, x, y, shape);
}

/* Everybody is somewhere: two at one place, one where the user is, one out of sight. */
static void four(int type)
{
    int i;

    for (i = 1; i <= 4; i++)
        who(i, 1);
    if (type == WRITE) {
        text_at(1, 20, 6, 0);           /* both in the second paragraph */
        text_at(2, 30, 4, 1);
        text_at(3, 0, 0, 0);            /* the user's own cursor */
        text_at(4, 100000UL, 0, 0);     /* behind the end: at it */
    } else if (type == CALC) {
        at(1, 0, 5, 1, 2, 1, 1, 1);     /* B3 */
        at(2, 0, 5, 1, 2, 1, 3, 2);     /* B3:C5 */
        at(3, 0, 5, 1, 0, 0, 1, 1);     /* A1, as the user */
        at(4, 0, 5, 2, 4, 4, 1, 1);     /* in the other sheet */
    } else {
        at(1, 0, 2, 3, 0, 0, 0, 0);
        at(2, 0, 2, 3, 2, 0, 0, 0);     /* two on Lovelace */
        at(3, 0, 2, 1, 0, 0, 0, 0);     /* the user's own */
        at(4, 0, 2, 77, 0, 0, 0, 0);    /* a record that is not there */
    }
    rest(600);
}

static void screens(int type, const char *one, const char *many, int color)
{
    stored = 1;
    begin(type, color);
    who(2, 1);
    if (type == WRITE)
        text_at(2, 30, 4, 1);
    else if (type == CALC)
        at(2, 0, 5, 1, 2, 1, 3, 2);
    else
        at(2, 0, 2, 2, 0, 0, 0, 0);
    rest(600);
    gold(one, color);
    four(type);
    gold(many, color);
    end(type);
}

/* ================= the tests ================= */

static const DocPeer *peer(int slot)
{
    const DocPeer *p = doc_peers(d);

    doc_pres_settle(d);
    while (p != NULL && p->slot != slot)
        p = p->next;
    return p;
}

static u32 pos(int slot) { return peer(slot)->at.at[0]; }

/* Places go with the text, whoever changes it. */
static void test_text_follows(void)
{
    u8 o[80];
    u16 n;

    begin(WRITE, 1);
    who(1, 1);
    who(2, 1);
    text_at(1, 20, 0, 0);
    text_at(2, 30, 4, 1);
    /* One's own change before them, and behind them. */
    n = tx_op_insert(o, sizeof o, 10, (const u8 *)"abc", 3, 0);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    CHECK_EQ(pos(1), 23);
    CHECK_EQ(pos(2), 33);
    n = tx_op_insert(o, sizeof o, 60, (const u8 *)"abc", 3, 0);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    CHECK_EQ(pos(1), 23);
    CHECK_EQ(pos(2), 33);
    /* At his cursor: his own text pushes it, that of another one does not. */
    n = tx_op_insert(o, sizeof o, 23, (const u8 *)"xy", 2, 0);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    CHECK_EQ(pos(1), 23);
    CHECK_EQ(pos(2), 35);
    doc_link_send(d);
    acked();
    n = tx_op_insert(o, sizeof o, 23, (const u8 *)"z", 1, 0);
    remote(1, o, n);
    CHECK_EQ(pos(1), 24);
    CHECK_EQ(pos(2), 36);
    /* What he had selected grows with what comes into it, and ends with it. */
    n = tx_op_insert(o, sizeof o, 38, (const u8 *)"mm", 2, 0);
    remote(1, o, n);
    CHECK_EQ(pos(2), 36);
    CHECK_EQ(peer(2)->at.at[1], 6);
    /* A place that the server sent before it had what is still on its way here. */
    n = tx_op_insert(o, sizeof o, 5, (const u8 *)"wwww", 4, 0);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    text_at(1, 20, 0, 0);
    CHECK_EQ(pos(1), 24);
    doc_link_send(d);
    text_at(1, 20, 0, 0);               /* under way, and one more behind it */
    CHECK_EQ(pos(1), 24);
    n = tx_op_insert(o, sizeof o, 2, (const u8 *)"v", 1, 0);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    text_at(1, 20, 0, 0);
    CHECK_EQ(pos(1), 25);
    /* What is taken out with them in it leaves them where it was. */
    n = tx_op_delete(o, sizeof o, 18, 32);
    CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
    CHECK_EQ(pos(1), 18);
    CHECK_EQ(pos(2), 18);
    CHECK_EQ(peer(2)->at.at[1], 0);
    end(WRITE);
}

/* What a colleague's move paints, in bytes to a VT100, and that it waits for the
 * user's hands to rest. */
static void test_paints_little(void)
{
    begin(WRITE, 0);
    who(1, 1);
    text_at(1, 20, 0, 0);
    rest(600);
    CHECK_EQ(shows, 1);
    dt_start();
    text_at(1, 60, 0, 0);
    still = 100;
    rest(1);
    CHECK_EQ(shows, 1);                 /* a key was pressed just now */
    dt_bytes("a colleague moves while one types", 1);
    rest(600);
    CHECK_EQ(shows, 2);
    dt_bytes("a colleague moves", 60);
    /* Twice a second at most. */
    text_at(1, 62, 0, 0);
    rest(100);
    CHECK_EQ(shows, 2);
    text_at(1, 64, 0, 0);
    rest(400);
    CHECK_EQ(shows, 3);
    CHECK_EQ(peer(1)->shown.at[0], 64);
    dt_bytes("and once more", 40);
    rest(600);
    dt_bytes("he stays", 1);
    who(1, 0);
    rest(600);
    dt_bytes("he leaves", 60);
    CHECK_EQ(doc_pres_any, 0);
    CHECK(vterm_matches_screen(&tt_vt));
    end(WRITE);
}

static int line_with(int ch, int y)     /* the column of a character, -1 */
{
    int x;

    for (x = 1; x < 78; x++)
        if (scr_mem_cell(x, y)->ch == ch)
            return x;
    return -1;
}

/* A key moves no colleague, and paints none: what it paints has no mark until he rests. */
static void test_key(void)
{
    u32 was;
    int i, x;

    begin(WRITE, 1);
    who(1, 1);
    text_at(1, 4, 0, 0);                /* the T of MINUTES */
    rest(600);
    x = line_with('T', 2);
    CHECK(scr_mem_cell(x, 2)->mono & SCR_UNDER);
    was = pres->first->at.at[0];
    tk_type('a');
    CHECK_EQ(pres->first->at.at[0], was);
    CHECK(pres->nlate > 0);
    CHECK_EQ(line_with('T', 2), x + 1);
    for (i = 1; i < 78; i++)
        CHECK_EQ(scr_mem_cell(i, 2)->mono & SCR_UNDER, 0);
    /* As soon as no key waits the place follows, but nothing is painted yet. */
    still = 0;
    rest(1);
    CHECK_EQ(pres->nlate, 0);
    CHECK_EQ(pres->first->at.at[0], was + 1);
    CHECK_EQ(scr_mem_cell(x + 1, 2)->mono & SCR_UNDER, 0);
    rest(600);
    CHECK(scr_mem_cell(x + 1, 2)->mono & SCR_UNDER);
    /* More than it has room for, without a moment in between. */
    for (i = 0; i < 90; i++)
        tk_type('b');
    CHECK_EQ(pos(1), was + 91);
    end(WRITE);
}

/* A slice paints one row of one colleague, and where nothing has changed no window is
 * asked. */
static void test_slices(void)
{
    int x;

    begin(WRITE, 1);
    who(1, 1);
    text_at(1, 0, 0, 0);
    rest(600);
    slices = 0;
    text_at(1, 128, 120, 0);            /* down to the fourth row */
    rest(600);
    CHECK_EQ(slices, 5);                /* four rows, and that there is no more */
    slices = 0;
    text_at(1, 129, 121, 0);            /* one more, in the last of them */
    rest(600);
    CHECK_EQ(slices, 2);
    asked = 0;
    rest(600);
    rest(600);
    CHECK_EQ(asked, 0);
    CHECK_EQ(pres->todo, 0);            /* such a pass ends at once */
    tk_type(SK_RIGHT);
    rest(600);
    CHECK(asked > 0);
    /* The letter in the border goes along when he moves and nothing else happens. */
    rest(600);
    CHECK_EQ(pres->todo, 0);
    text_at(1, 0, 0, 0);
    rest(600);
    CHECK_EQ(tui_win_active()->edge[0] & 0x7f, 'A');
    text_at(1, 128, 0, 0);
    rest(600);
    CHECK_EQ(tui_win_active()->edge[0], 0);
    /* What is selected no more looks as before, when only the other end moved. */
    text_at(1, 4, 3, 1);
    rest(600);
    x = line_with('T', 2);
    CHECK(scr_mem_cell(x + 2, 2)->mono & SCR_UNDER);
    text_at(1, 4, 1, 1);
    rest(600);
    CHECK(scr_mem_cell(x, 2)->mono & SCR_UNDER);
    CHECK_EQ(scr_mem_cell(x + 2, 2)->mono & SCR_UNDER, 0);
    end(WRITE);
}

/* A window that fills the screen has no left border: the letters are where its scroll
 * bar is. */
/* While the line to the server is full nothing is sent, but he is painted. */
static void test_full_line(void)
{
    u16 due;
    int x;

    begin(WRITE, 1);
    who(1, 1);
    text_at(1, 4, 0, 0);
    x = line_with('T', 2);
    tk_type(SK_RIGHT);
    still += 600;
    now += 600;
    outs = 0;
    do {
        due = 0;
        CHECK_EQ(doc_pres_idle(pres, d, now, &due, NULL, NULL), 0);
        tk_drain();
    } while (due == 1);
    CHECK(scr_mem_cell(x, 2)->mono & SCR_UNDER);
    rest(1);                            /* there is room: it is made up for */
    CHECK_EQ(outs, 1);
    end(WRITE);
}

static void gold_zoomed(void)
{
    gold("peers_zoomed", 0);
}

static void test_zoomed(int color)
{
    static const Step steps[] = { { 0, NULL, gold_zoomed } };

    stored = 1;
    begin(WRITE, color);
    CHECK_EQ(tui_cmd(CMD_WINDOW_ZOOM, NULL), GE_OK);
    tk_drain();
    four(WRITE);
    if (color)
        gold("peers_zoomed", 1);
    else
        RUN(steps);
    end(WRITE);
}

/* One's own place: when it is sent, and what it says. */
static void test_own(void)
{
    u8 o[20];
    u16 n;

    begin(WRITE, 1);
    rest(600);
    CHECK_EQ(outs, 0);                  /* nobody is there to be told */
    who(1, 1);
    rest(600);
    CHECK_EQ(outs, 1);
    CHECK_EQ(mine.u.presence.count, 2);
    CHECK_EQ(mine.u.presence.state, 0);
    rest(600);
    CHECK_EQ(outs, 1);                  /* it has not moved */
    tk_type(SK_RIGHT);
    still = 0;
    rest(100);
    CHECK_EQ(outs, 1);
    tk_type(SK_RIGHT);
    rest(500);
    CHECK_EQ(outs, 2);                  /* both in one */
    CHECK_EQ(mine.u.presence.at.n, 2);
    CHECK_EQ(mine.u.presence.at.p[0], 2);
    /* What he types tells them by itself. */
    tk_type('x');
    still = 0;
    rest(600);
    CHECK_EQ(outs, 2);
    doc_link_send(d);
    acked();
    doc_link(d)->sent_at = now - 600;
    rest(1);
    CHECK_EQ(outs, 2);
    /* Where he is in what the others do not have yet says nothing to them. */
    tk_type('y');
    tk_type(SK_LEFT);
    doc_link(d)->sent_at = now - 600;
    still = 0;
    rest(600);
    CHECK_EQ(outs, 2);
    doc_link_send(d);
    acked();
    doc_link(d)->sent_at = now - 600;
    rest(1);
    CHECK_EQ(outs, 3);
    outs = 2;
    /* The others' changes may have crossed the last one: once more, when it is quiet. */
    tk_type(SK_LEFT);
    still = 0;
    rest(600);
    CHECK_EQ(outs, 3);
    n = tx_op_insert(o, sizeof o, 1, (const u8 *)"z", 1, 0);
    pres->sent_at = os_ticks();
    remote(1, o, n);
    CHECK_EQ(pres->crossed, 1);
    now = os_ticks();
    rest(600);
    CHECK_EQ(outs, 3);
    rest(600);
    CHECK_EQ(outs, 4);
    rest(1200);
    CHECK_EQ(outs, 4);
    /* Five minutes without a key, and back. */
    rest(DOC_PRES_AWAY);
    CHECK_EQ(outs, 5);
    CHECK_EQ(mine.u.presence.state, LK_PRES_IDLE);
    still = 0;
    rest(600);
    CHECK_EQ(outs, 6);
    CHECK_EQ(mine.u.presence.state, 0);
    /* Somebody new has to be told, too. */
    who(2, 1);
    rest(600);
    CHECK_EQ(outs, 7);
    end(WRITE);
}

/* The letters in the last line. */
static void test_marks(void)
{
    char buf[DOC_PRES_MARKS];
    int i;

    begin(WRITE, 1);
    doc_pres_marks(d, buf);
    CHECK_STR(buf, "");
    for (i = 4; i > 0; i--)
        who(i, 1);
    doc_pres_marks(d, buf);
    CHECK_STR(buf, "ABCD");
    who(5, 1);
    doc_pres_marks(d, buf);
    CHECK_STR(buf, "ABC+2");
    CHECK_STR(doc_pres_name(pres, 2), "bertram");
    CHECK_STR(doc_pres_name(pres, 7), "");
    who(1, 0);
    who(3, 0);
    doc_pres_marks(d, buf);
    CHECK_STR(buf, "BDE");
    /* The link goes, and with it all of them. */
    doc_pres_end(&pres, d);
    doc_pres_marks(d, buf);
    CHECK_STR(buf, "");
    CHECK_EQ(hides, 5);
    end(WRITE);
}

/* Cells go with rows and columns; what has gone leaves the place where it was. */
static void test_cells_follow(void)
{
    begin(CALC, 1);
    who(1, 1);
    at(1, 0, 5, 1, 4, 2, 2, 2);         /* C5:D6 */
    tk_type(SK_DOWN);
    CHECK_EQ(tui_cmd(CMD_CALC_INSERT_ROWS, NULL), GE_OK);
    tk_drain();
    CHECK_EQ(peer(1)->at.at[1], 5);
    CHECK_EQ(peer(1)->at.at[2], 2);
    CHECK_EQ(peer(1)->at.at[3], 2);
    CHECK_EQ(tui_cmd(CMD_CALC_INSERT_COLS, NULL), GE_OK);
    tk_drain();
    CHECK_EQ(peer(1)->at.at[2], 3);
    /* A row goes; who is in the other sheet stays where he is. */
    who(2, 1);
    at(2, 0, 5, 2, 7, 4, 1, 1);
    CHECK_EQ(peer(2)->at.at[1], 7);     /* the row above is not in his sheet */
    CHECK_EQ(tui_cmd(CMD_CALC_DELETE_ROWS, NULL), GE_OK);
    tk_drain();
    CHECK_EQ(peer(1)->at.at[1], 4);
    CHECK_EQ(peer(1)->at.at[3], 2);
    CHECK_EQ(peer(2)->at.at[1], 7);
    end(CALC);
}

static const char *people_name;

static void gold_people(void)
{
    if (people_name != NULL)
        gold(people_name, 0);
}

static const Step people_steps[] = {
    { SK_DOWN, NULL, 0 }, { SK_ENTER, NULL, 0 }
};
static const Step people_tty[] = {
    { 0, NULL, gold_people }, { 0, "\033[B", 0 }, { 0, "\r", 0 }
};

static u16 look_at(int x, int y)
{
    return (u16)(scr_mem_cell(x, y)->mono << 8 | scr_mem_cell(x, y)->color);
}

/* The user's cursor comes to a colleague's cell, and goes: when it rests, the cell
 * looks as it did. */
static void test_cell_look(void)
{
    u16 there;
    int i;

    begin(CALC, 1);
    who(1, 1);
    at(1, 0, 5, 1, 2, 1, 1, 1);         /* B3 */
    rest(600);
    there = look_at(17, 6);
    CHECK_EQ(scr_mem_cell(17, 6)->ch, 'A');
    for (i = 0; i < 2; i++)
        tk_type(SK_DOWN);
    tk_type(SK_RIGHT);
    rest(600);
    CHECK_EQ(look_at(20, 6) >> 8 & SCR_UNDER, SCR_UNDER);
    CHECK(look_at(20, 6) != there);
    tk_type(SK_DOWN);
    rest(600);
    CHECK(look_at(17, 6) == there);
    CHECK_EQ(look_at(20, 6) >> 8 & SCR_UNDER, SCR_UNDER);
    /* In the other sheet he is not to be seen here. */
    at(1, 0, 5, 2, 2, 1, 1, 1);
    rest(600);
    tui_win_invalidate(ca_wins->win, 0, 0, 0, 0);
    tui_update();
    CHECK_EQ(scr_mem_cell(17, 6)->ch, ' ');
    CHECK_EQ(look_at(20, 6) >> 8 & SCR_UNDER, 0);
    end(CALC);
}

/* Cells of the first line with an underline, and what is in the first of them. */
static int lined(int *ch)
{
    int x, n = 0;

    for (x = 1; x < 79; x++)
        if (scr_mem_cell(x, 2)->mono & SCR_UNDER && n++ == 0)
            *ch = scr_mem_cell(x, 2)->ch;
    return n;
}

/* A line that does not begin at the left; and a cursor in what the user selected. */
static void test_text_look(void)
{
    int i, ch = 0;

    begin(WRITE, 1);
    who(1, 1);
    CHECK_EQ(tui_cmd(CMD_PARA_CENTER, NULL), GE_OK);
    tk_drain();
    text_at(1, 4, 0, 0);
    rest(600);
    CHECK_EQ(lined(&ch), 1);
    CHECK_EQ(ch, 'T');                  /* MINUTES */
    for (i = 0; i < 6; i++)
        tk_type(SK_SHIFT | SK_RIGHT);
    rest(600);
    for (i = 1; i < 78 && scr_mem_cell(i, 2)->ch != 'T'; i++)
        ;
    CHECK(scr_mem_cell(i, 2)->mono & SCR_UNDER);
    CHECK(scr_mem_cell(i, 2)->mono & SCR_REVERSE);
    end(WRITE);
}

/* View, People: the second of them is chosen. */
static void test_people(int type, const char *name, int color)
{
    stored = name != NULL;
    begin(type, color);
    four(type);
    people_name = name;
    if (color)
        SCRIPT(people_steps);
    else
        SCRIPT(people_tty);
    CHECK_EQ(app_peers_cmd(CMD_VIEW_PEOPLE, 1), GE_OK);
    tk_drain();
    if (type == WRITE)
        CHECK_EQ(wr_wins->v->cur, 30);
    else if (type == CALC)
        CHECK_EQ(ca_wins->row, 2);
    else
        CHECK_EQ(cd_wins->list.cur_id, 3);
    end(type);
}

/* A colleague in a field of the card that one has open. */
static void look(int field)
{
    at(2, 0, 2, 1, (u32)field, 0, 0, 0);
    rest_with(600, tui_update);
}

static void gold_form(void)
{
    look(1 + 1);
    dt_gold("peers_form_vt100");
    CHECK_EQ(mine.u.presence.at.p[0], 1);        /* one's own: the card, and a field */
    CHECK_EQ(mine.u.presence.at.p[1], 1 + 0);
}

static void form_left(void)
{
    look(0);
    dt_gold("peers_form_list_vt100");
}

static void test_form(void)
{
    static const Step steps[] = {
        { 0, "\r", NULL }, { 0, NULL, gold_form }, { 0, NULL, form_left }, { 0, "\033", NULL }
    };

    stored = 1;
    begin(CARDS, 0);
    who(2, 1);
    rest(600);
    RUN(steps);
    CHECK(rec_form_doc == NULL);
    end(CARDS);
}

int main(int argc, char **argv)
{
    int c;

    dt_main(argc, argv);
    test_text_follows();
    test_cells_follow();
    test_cell_look();
    test_text_look();
    test_key();
    test_slices();
    test_full_line();
    test_marks();
    test_own();
    test_paints_little();
    test_people(WRITE, "peers_people", 0);
    test_people(CALC, NULL, 1);
    test_people(CARDS, NULL, 1);
    test_form();
    for (c = 0; c < 2; c++) {
        screens(WRITE, "peers_write1", "peers_write4", c);
        screens(CALC, "peers_calc1", "peers_calc4", c);
        screens(CARDS, "peers_cards1", "peers_cards4", c);
    }
    test_zoomed(0);
    test_zoomed(1);
    tk_end();
    return GT_END();
}
