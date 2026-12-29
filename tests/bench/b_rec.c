/* b_rec.c -- a book of 2,000 contacts in Cards on the CMMC-68 (8 cycles per
 * microsecond), as a user at a VT100 on a 19,200 baud line works with it.
 *
 *     make build/cmmc/bench/b_rec, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 *
 * Each action is timed from the key to the end of the work it causes. If
 * that goes on in idle slices the time to the first answer on the screen and
 * the longest slice, in which a key would wait, are given too. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "tui_int.h"
#include "app_int.h"
#include "cd_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &cards_module, &last_module };

#define CONTACTS 2000

static u32 sent;                /* bytes to the terminal */
static const char *keys = "";

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    sent += n;
}

static i16 source(u8 *buf, u16 n, u16 timeout_ms)
{
    u16 k = (u16)GUS_MIN(strlen(keys), n);

    (void)timeout_ms;
    memcpy(buf, keys, k);
    keys += k;
    return (i16)k;
}

static void must(int rc, const char *what)
{
    if (rc == GE_OK)
        return;
    printf("FAILED: %s: %d\n", what, rc);
    os_exit(1);
}

static void say(const char *what, u32 ms, u16 times, u32 budget)
{
    u32 k = ms * 8 / times;

    printf("  %-46s %6lu K cycles", what, (unsigned long)k);
    if (budget)
        printf("  budget %5lu K%s", (unsigned long)budget,
               k > budget ? "  OVER" : "");
    printf("\n");
    fflush(stdout);
}

/* ---- the book ---- */

static u16 rnd(u16 n)
{
    static u32 seed = 1;

    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

static void name(char *p)
{
    static const char *const a[] = { "Bar", "Cas", "Dor", "El", "Fen", "Gar",
        "Hol", "Jen", "Kel", "Lan", "Mar", "Nor", "Os", "Pat", "Quin", "Ros",
        "Sten", "Tol", "Ver", "Wal" };
    static const char *const b[] = { "a", "ber", "den", "e", "i", "man",
        "o", "ri", "ta", "win" };
    static const char *const c[] = { "ton", "son", "ley", "berg", "well",
        "er", "ford", "s", "ini", "ova" };

    gus_fmt(p, 24, "%s%s%s", a[rnd(20)], b[rnd(10)], c[rnd(10)]);
}

static void make(const char *path)
{
    static u8 buf[4096];
    char n[24], g[24], o[24], t[24], line[200];
    RecDraft *r;
    CdMap m;
    Doc *d;
    u16 i;
    IoWr w;
    OsFile f;

    must(rec_open(&d, &cd_type, path, DOC_CREATE, NULL), "create");
    must(doc_save(d), "save the empty book");
    doc_close(d);
    f = os_open(path, OS_WR | OS_CREATE | OS_APPEND);
    must(f < 0 ? (int)f : GE_OK, "append");
    io_wr_file(&w, f, buf, sizeof buf);
    for (i = 1; i <= CONTACTS; i++) {
        name(n);
        name(g);
        name(o);
        gus_fmt(t, sizeof t, "555 %04u", rnd(10000));
        gus_fmt(line, sizeof line, "@%u\t%s\t%s\t%s Ltd\t\t%s\t\t\t\t"
                "%s@example.org\t\t%u High Street\tTown\t\t%05u\t\t\t%s\n",
                i, n, g, o, t, n, rnd(200) + 1, rnd(30000),
                i % 3 ? "customer" : "supplier,press");
        io_puts(&w, line);
    }
    must(io_flush(&w), "write");
    os_close(f);
    /* Saved once by Cards, it is in order. */
    must(rec_open(&d, &cd_type, path, 0, NULL), "open");
    cd_map(&m, rec_of(d));
    must(rec_draft_new(&r, rec_of(d), rec_find(rec_of(d), 1)), "draft");
    must(rec_draft_set(r, m.f[CF_TITLE], "Boss"), "set");
    must(rec_draft_commit(d, r, 0, NULL), "commit");
    rec_draft_free(r);
    must(doc_save(d), "save");
    doc_close(d);
}

/* ---- measuring ---- */

/* Runs a key to the end of the work, but for the card: that waits for a
 * pause. *first: when the screen changed. */
static u32 key(const char *k, u32 *first, u32 *slice)
{
    u32 t0 = os_ticks(), t = t0, now, bytes = sent;

    keys = k;
    *first = *slice = 0;
    do {
        (void)tui_step(0);
        now = os_ticks();
        *slice = GUS_MAX(*slice, now - t);
        t = now;
        if (sent != bytes && *first == 0)
            *first = now - t0;
    } while (*keys || rec_view_busy(cd_wins->view) || cd_wins->list.stale);
    return t - t0;
}

static void settle(void)
{
    u32 from = os_ticks();

    while (tui_step(0) || os_ticks() - from < 300)
        ;
}

static void action(const char *what, const char *k, u32 budget)
{
    u32 first, slice, all = key(k, &first, &slice), bytes;

    bytes = sent;
    say(what, all, 1, budget);
    say("    the key on the screen", first, 1, 0);
    say("    longest slice", slice, 1, 0);
    settle();
    printf("    (the card then: %lu bytes)\n", (unsigned long)(sent - bytes));
}

static void open_book(const char *what)
{
    u32 t0 = os_ticks();

    must(cd_open("bench.grf"), "open");
    tui_update();
    say(what, os_ticks() - t0, 1, 8000);
    while (tui_step(0) && rec_view_busy(cd_wins->view))
        ;
    settle();
}

/* What opening consists of. */
static void stages(void)
{
    static u32 io[4096];
    DocOpenInfo info;
    IoRd r;
    void *m;
    Doc *d;
    RecView *v;
    u32 t0;
    int sum;
    OsFile f = os_open("bench.grf", OS_RD);

    t0 = os_ticks();
    while (os_read(f, io, sizeof io) > 0)
        ;
    say("  the file, read only", os_ticks() - t0, 1, 0);
    for (sum = 0; sum < 2; sum++) {
        os_seek(f, 0, OS_SEEK_SET);
        t0 = os_ticks();
        io_rd_file(&r, f, (u8 *)io, sizeof io);
        io_rd_sum(&r, sum);
        must(cd_type.load(&m, &r), "load");
        say(sum ? "  loaded, with checksum" : "  loaded",
            os_ticks() - t0, 1, 0);
        t0 = os_ticks();
        rec_type_destroy(m);
        say("  freed", os_ticks() - t0, 1, 0);
    }
    os_close(f);
    t0 = os_ticks();
    must(rec_open(&d, &cd_type, "bench.grf", 0, &info), "open");
    say("  rec_open", os_ticks() - t0, 1, 0);
    t0 = os_ticks();
    must(rec_view_new(&v, rec_of(d), NULL), "view");
    say("  a view", os_ticks() - t0, 1, 0);
    printf("    %s\n", rec_view_busy(v) ? "SORTING" : "in order");
    rec_view_free(v);
    doc_close(d);
}

static void close_book(void)
{
    cd_wins->book->drop = 1;
    cd_wins->book->drop_rev = doc_revision(cd_wins->book->doc);
    tui_win_destroy(cd_wins->win);
}

static void rows(void)
{
    u32 bytes, first, slice, shown = 0;
    u16 i;

    bytes = sent;
    for (i = 0; i < 10; i++) {
        (void)key("\033[B", &first, &slice);
        shown += first;
    }
    say("highlight one row down (mean of 10)", shown, 10, 200);
    printf("    %lu bytes each\n", (unsigned long)((sent - bytes) / 10));
    settle();
}

static void finding(void)
{
    static const char *const text[] = { "m", "a", "r", "t", "o" };
    static const char *const label[] = { "find: 1st letter, to the last row found",
        "find: 2nd letter", "find: 3rd letter", "find: 4th letter",
        "find: 5th letter" };
    u32 first, slice, all;
    u16 i;

    (void)tui_cmd(CMD_CARDS_FIND, NULL);
    settle();
    for (i = 0; i < 5; i++) {
        all = key(text[i], &first, &slice);
        say(label[i], all, 1, 0);
        say("    the key on the screen", first, 1, 200);
        say("    longest slice", slice, 1, 200);
        settle();
        printf("    %u found\n", (unsigned)rec_view_count(cd_wins->view));
    }
    action("find: Backspace", "\177", 2400);
}

static void changes(void)
{
    RecBook *b = cd_wins->book;
    u32 t0, id = rec_id(b->set, rec_list_at(&cd_wins->list));
    int f = cd_wins->map.f[CF_NAME];

    t0 = os_ticks();
    must(rec_set(b->doc, id, f, "Zimmermann", 0), "set");
    (void)rec_list_show(&cd_wins->list, id);
    tui_update();
    say("change a name, list in order again", os_ticks() - t0, 1, 2400);
    settle();
    t0 = os_ticks();
    must(doc_undo(b->doc), "undo");
    tui_update();
    say("undo it", os_ticks() - t0, 1, 2400);
    settle();
    must(rec_set(b->doc, id, f, "Zimmermann", 0), "set");
    settle();
    t0 = os_ticks();
    must(doc_save(b->doc), "save");
    say("save", os_ticks() - t0, 1, 0);
}

static void sorting(void)
{
    RecView *v = cd_wins->view;
    RecSort o;
    u32 t0 = os_ticks(), t, slow = 0;

    memset(&o, 0, sizeof o);
    o.n = 2;
    o.field[0] = cd_wins->map.f[CF_ORG];
    o.field[1] = cd_wins->map.f[CF_NAME];
    must(rec_view_sort(v, &o), "sort");
    while (rec_view_busy(v)) {
        t = os_ticks();
        (void)rec_view_slice(v, 10);
        t = os_ticks() - t;
        slow = GUS_MAX(slow, t);
    }
    say("sort by company", os_ticks() - t0, 1, 2400);
    say("    longest slice", slow, 1, 200);
}

int main(int argc, char **argv)
{
    ScrCaps caps;

    must(os_init(argc, argv), "os_init");
    must(mem_init(os_mem_budget(), 100000UL, 0), "mem_init");
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, source, &caps);
    must(tui_init(&scr_drv_tty), "tui_init");
    app_apply_look();
    must(app_module_use(&cards_module), "module");
    make("bench.grf");
    stages();
    printf("%u contacts, %u KB of heap\n", (unsigned)CONTACTS,
           (unsigned)(mem_used() >> 10));
    open_book("open, to the first screen");
    printf("    %u KB of heap\n", (unsigned)(mem_used() >> 10));
    close_book();
    open_book("open again (file in the system's cache)");
    rows();
    finding();
    (void)tui_cmd(CMD_CARDS_ALL, NULL);
    settle();
    changes();
    sorting();
    close_book();
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
