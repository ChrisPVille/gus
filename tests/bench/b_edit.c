/* b_edit.c -- cost of keystrokes in the text editor on the CMMC-68 (8 cycles
 * per microsecond), through the whole stack: kit, view, document service
 * (undo and journal records, no disk), text, screen engine for a VT100 with
 * the output thrown away.
 *
 *     make build/cmmc/bench/b_edit, then run it with tools/rig/simrun.py
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "gustui.h"
#include "gusres.h"
#include "gusedit.h"
#include "apppeers.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

/* ---- the serial driver with keys that arrive without system calls ---- */

static ScrDriver drv;
static u16 next_key;

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (next_key == 0)
        return 0;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = next_key;
    next_key = 0;
    return 1;
}

/* ---- the host window ---- */

static EdView *view;
static Doc *doc;

static void paint(TuiWin *w)
{
    (void)w;
    ed_paint(view);
}

static int event(TuiWin *w, const TuiEvent *ev)
{
    u8 due;

    (void)w;
    if (ev->type == TUI_EV_PEERS)
        return ed_peers(view, ev->key, &due);
    return ed_event(view, ev);
}

static int command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    (void)w;
    return ed_command(view, cmd, arg);
}

static const TuiWinClass editor = {
    "editor", KC_EDIT, MENU_DEMO, paint, event, command, NULL, NULL, NULL,
    NULL
};

/* ---- what is measured ---- */

static u16 the_key;
static int step;

static void press(void)
{
    next_key = the_key;
    tui_step(0);
}

static void type(void)
{
    next_key = (u16)(++step % 6 ? 'a' + step % 26 : ' ');
    tui_step(0);
}

/* One key several times, each after going to a place (not measured). */
static void measure(const char *what, void (*fn)(void), u16 key, int times,
                    u32 pos)
{
    u32 t, b;
    int i;

    the_key = key;
    ed_goto(view, pos);
    tui_update();
    b = scr_bytes_out();
    t = os_ticks();
    for (i = 0; i < times; i++)
        fn();
    t = (os_ticks() - t) * 8000UL / (u32)times;
    b = scr_bytes_out() - b;
    printf("  %-34s %8lu cycles %5lu bytes\n", what, (unsigned long)t,
           (unsigned long)(b / (u32)times));
}

/* The parts of a typed character. */
static void parts(TxStore *t, u32 pos)
{
    u8 op[32], ch = 'x';
    u16 n, cells;
    u32 t0;
    int i;

    t0 = os_ticks();
    for (i = 0; i < 100; i++)
        (void)tx_wrap_line(t, pos, 77, 77, &cells);
    printf("  %-34s %8lu cycles\n", "  tx_wrap_line",
           (unsigned long)((os_ticks() - t0) * 80UL));
    t0 = os_ticks();
    for (i = 0; i < 100; i++) {
        n = tx_op_insert(op, sizeof op, pos, &ch, 1, 0);
        (void)tx_op_apply((TxDoc *)doc_model(doc), op, n);
    }
    printf("  %-34s %8lu cycles\n", "  tx_op_insert, tx_op_apply",
           (unsigned long)((os_ticks() - t0) * 80UL));
    (void)tx_delete(t, pos, 100);
}

/* ---- a document that others have open, too (docs/phase3/server.md, 5.5) ---- */

#ifdef GUS_DOS
#define now() ((u32)os_ticks() * 1000UL)
#else
static u32 now(void)                    /* microseconds */
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u32)t.tv_sec * 1000000UL + (u32)(t.tv_nsec / 1000);
}
#endif

static DocPres *pres;
static u32 sent;
static int to_nobody(void *ctx, Doc *d, const DocMsg *m)
{
    if (m->kind == DOC_M_OP)
        sent = m->seq;
    return GE_OK;
}
static void told(void *ctx, Doc *d, const DocTold *t) { }
static const DocHost link_host = { to_nobody, told };

/* What was typed has gone to the server, and is acknowledged. */
static void all_sent(void)
{
    DocMsg m;

    if (doc_link(doc) == NULL)
        return;
    while (doc_link(doc)->buf.n > 0 || doc_link(doc)->flying) {
        doc_link_send(doc);
        memset(&m, 0, sizeof m);
        m.kind = DOC_M_ACK;
        m.rev = doc_link(doc)->srv_rev + 1;
        m.seq = sent;
        m.who = "";
        if (doc_link_msg(doc, &m) != GE_OK)
            return;
    }
}

static void who(int slot)
{
    LkMsg m;

    memset(&m, 0, sizeof m);
    m.u.who.here = 1;
    m.u.who.slot = (u8)slot;
    m.u.who.mark = (u8)('A' + slot);
    m.u.who.name.p = (const u8 *)"bertram";
    m.u.who.name.n = 7;
    (void)doc_pres_who(&pres, doc, 1, &m);
}

/* PRESENCE, as docrem.c has it from the link. */
static void he_is_at(int slot, u32 pos, u32 selected)
{
    u8 buf[10];
    LkMsg m;
    u16 n = 0;

    memset(&m, 0, sizeof m);
    (void)lk_num_put(pos, buf, sizeof buf, &n);
    (void)lk_num_put(selected, buf, sizeof buf, &n);
    m.u.presence.slot = (u8)slot;
    m.u.presence.count = 2;
    m.u.presence.at.p = buf;
    m.u.presence.at.n = n;
    doc_pres_came(pres, doc, &m);
}

static u32 later;                       /* the clock of doc_pres_idle() */
static u32 total, largest;              /* microseconds */
static int slices;

static void took(u32 since)
{
    since = now() - since;
    total += since;
    largest = GUS_MAX(largest, since);
}

/* One slice after the other, until nothing is left to do. */
static void rest(void)
{
    LkMsg m;
    u8 buf[DOC_PRES_BUF];
    u16 due;
    u32 t;

    later += 1000;
    do {
        due = 0;
        t = now();
        (void)doc_pres_idle(pres, doc, later, &due, &m, buf);
        tui_update();
        took(t);
        slices++;
    } while (due == 1);
}

static u32 his;
static u32 of;                          /* characters selected */

static void he_moves(void)
{
    u32 t = now();

    he_is_at(2, his += 3, of);
    took(t);
    rest();
}

static void slowly(const char *what, void (*fn)(void), u32 selected)
{
    const int times = 20;
    u32 all = 0, most = 0, b = scr_bytes_out();
    int i, n = 0;

    of = selected;
    fn();
    for (i = 0; i < times; i++) {
        total = largest = 0;
        slices = 0;
        fn();
        all += total;
        most += largest;
        n += slices;
    }
    b = scr_bytes_out() - b;
    printf("  %-34s %8lu cycles %5lu bytes, %d slices, the largest %lu\n", what,
           (unsigned long)(all * 8 / (u32)times),
           (unsigned long)(b / (u32)(times + 1)), n / times,
           (unsigned long)(most * 8 / (u32)times));
}

/* Without a key for so long that colleagues are painted. */
static void pause(void)
{
    int i;

    for (i = 0; i < 6; i++) {
        os_sleep(60);
        tui_step(0);
    }
    rest();
}

/* In a paragraph that nobody has touched: all are of one length. */
static void keys(TxStore *t, u32 mid)
{
    const u32 end = tx_para_end(t, mid);

    measure("type at the end of a line", type, 0, 30, end);
    all_sent();
    if (pres != NULL)
        pause();
    measure("type within the last line", type, 0, 20, end - 15);
    all_sent();
    if (pres != NULL)
        pause();
    measure("cursor right", press, SK_RIGHT, 60, mid);
}

static void shared(TxStore *t, u32 mid)
{
    u32 end;
    int i;

    mid = tx_para_end(t, mid) + 1;
    printf("another paragraph, not attached\n");
    keys(t, mid);
    if (doc_link_open(doc, &link_host, NULL, 0, 0) != GE_OK)
        return;
    mid = tx_para_end(t, mid) + 1;
    printf("attached\n");
    keys(t, mid);
    doc_pres_host = app_peers_host;
    later = os_ticks();
    for (i = 2; i < 5; i++) {
        who(i);
        he_is_at(i, 10, 0);
    }
    pause();
    mid = tx_para_end(t, mid) + 1;
    printf("attached, with three colleagues elsewhere\n");
    keys(t, mid);
    mid = tx_para_end(t, mid) + 1;
    end = tx_para_end(t, mid);
    ed_goto(view, mid);
    tui_update();
    his = mid + 20;
    he_is_at(2, his, 0);
    he_is_at(3, end - 25, 30);
    pause();
    printf("attached, two of the three in this paragraph\n");
    keys(t, mid);
    pause();
    slowly("a colleague's cursor comes", he_moves, 0);
    slowly("the same, with 40 characters", he_moves, 40);
    slowly("the same, with 400 characters", he_moves, 400);
    slowly("none has moved", rest, 0);
    doc_pres_end(&pres, doc);
    doc_pres_host = NULL;
    doc_link_close(doc);
}

/* Paragraphs of about 240 characters. */
static int fill(TxStore *t, u32 size)
{
    static const char words[] =
        "The office suite keeps its documents in plain text files that any "
        "editor can read and that survive the program which wrote them. ";
    u32 pos = 0;
    int rc = GE_OK, i;

    for (i = 1; rc == GE_OK && pos < size; i++) {
        rc = tx_insert(t, pos, (const u8 *)words, sizeof words - 1, 0);
        pos += sizeof words - 1;
        if (rc == GE_OK && i % 2 == 0)
            rc = tx_insert(t, pos++, (const u8 *)"\n", 1, 0);
    }
    return rc;
}

static int run(u32 size)
{
    GssSheet *sheet;
    TxStore *t;
    TuiWin *w;
    u32 mid, end;

    if (doc_open(&doc, &ed_doctype_write, NULL, DOC_CREATE, NULL) != GE_OK ||
        gss_new(&sheet) != GE_OK)
        return 1;
    t = ((TxDoc *)doc_model(doc))->text;
    if (fill(t, size) != GE_OK || ed_new(&view, doc, sheet) != GE_OK) {
        printf("does not fit\n");
        return 1;
    }
    w = tui_win_open(&editor, "LETTER.GW", 0, 1, 80, 22, TW_DOC, NULL);
    if (w == NULL || ed_place(view, w, 0, 0, 78, 20) != GE_OK)
        return 1;
    printf("a document of %lu characters\n", (unsigned long)tx_len(t));
    mid = tx_para_start(t, tx_len(t) / 2);
    end = tx_para_end(t, mid);
    measure("cursor right", press, SK_RIGHT, 60, mid);
    measure("cursor down", press, SK_DOWN, 10, mid);
    measure("cursor down, scrolling", press, SK_DOWN, 100, mid);
    measure("page down", press, SK_PGDN, 20, mid);
    measure("page up", press, SK_PGUP, 20, mid);
    measure("type at the end of a line", type, 0, 30, end);
    end = tx_para_end(t, mid);
    measure("the same, wrapping", type, 0, 200, end);
    mid = tx_para_end(t, mid) + 1;
    end = tx_para_end(t, mid);
    measure("type within the last line", type, 0, 20, end - 15);
    measure("Backspace there", press, SK_BKSP, 20, end - 15);
    measure("type within the first of 4 lines", type, 0, 10, mid + 20);
    measure("the same, wrapping", type, 0, 100, mid + 40);
    mid = tx_para_end(t, mid) + 1;
    measure("Backspace", press, SK_BKSP, 30, tx_para_end(t, mid));
    measure("Enter", press, SK_ENTER, 10, tx_para_end(t, mid));
    measure("undo", press, SK_CTRL | 'Z', 10, tx_para_end(t, mid));
    shared(t, mid);
    parts(t, mid);
    tui_win_close(w);
    ed_free(view);
    doc_close(doc);
    gss_free(sheet);
    return 0;
}

int main(int argc, char **argv)
{
    ScrCaps caps;
    int rc;

    os_init(argc, argv);
    if (mem_init(700000UL, 60000UL, 0) != GE_OK)
        return 1;
    scr_tty_caps("vt100", &caps);
    caps.baud = 38400UL;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = read_key;
    if (tui_init(&drv) != GE_OK)
        return 1;
    rc = run(100000UL);
    if (rc == 0)
        rc = run(250000UL);
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return rc;
}
