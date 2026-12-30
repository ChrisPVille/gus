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

static u32 form_bytes, form_shown;      /* see form() */
static int form_wait;
void sim_on(void);
void sim_off(void);

static i16 source(u8 *buf, u16 n, u16 timeout_ms)
{
    u16 k;

    (void)timeout_ms;
    if (form_wait && sent != form_bytes) {
        sim_off();
        form_shown = os_ticks();
        form_wait = 0;
        keys = "\033";
    }
    k = (u16)GUS_MIN(strlen(keys), n);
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

    must(doc_open(&d, &cd_type, path, DOC_CREATE, NULL), "create");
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
    must(doc_open(&d, &cd_type, path, 0, NULL), "open");
    cd_map(&m, rec_of(d));
    must(rec_draft_new(&r, rec_of(d), rec_find(rec_of(d), 1)), "draft");
    must(rec_draft_set(r, m.f[CF_TITLE], "Boss"), "set");
    must(rec_draft_commit(d, r, 0, NULL), "commit");
    rec_draft_free(r);
    must(doc_save(d), "save");
    doc_close(d);
}

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses. */
volatile int prof_marks;
#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_on(void)
{
    prof_marks++;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
void sim_off(void)
{
    prof_marks += 2;
}

/* The list has rows to be painted in idle time. */
#ifndef PENDING
#define PENDING(l) ((l).from < (l).to)
#endif

static u32 begun;
static u32 row_ms;              /* until the first row was on the screen */

/* Pieces of idle work, and those longer than 20 ms. */
static u16 pieces, over;

static void piece(u32 ms)
{
    pieces++;
    over = (u16)(over + (ms > 20));
}

static void say_pieces(void)
{
    printf("    %u slices, %u over 160 K\n", pieces, over);
    pieces = over = 0;
}

static void begin(void)
{
    mem_peak_reset();
    begun = os_ticks();
    sim_on();
}

static u32 end(void)
{
    sim_off();
    return os_ticks() - begun;
}

#ifdef SLICES
static u16 slow[200][4], nlong;
#endif

/* Runs a key to the end of the work, but for the card: that waits for a
 * pause. *first: when the screen changed. */
static u32 key(const char *k, u32 *first, u32 *slice)
{
    u32 t0, t, now, bytes = sent;

    begin();
    t0 = t = begun;
    keys = k;
    *first = *slice = row_ms = 0;
    do {
        (void)tui_step(0);
        now = os_ticks();
        if (row_ms == 0 && rec_view_count(cd_wins->view) > 0 && sent != bytes &&
            cd_wins->list.from > 0)
            row_ms = now - t0;
        *slice = GUS_MAX(*slice, now - t);
        piece(now - t);
#ifdef SLICES                   /* which ones are long */
        if (now - t > 20 && nlong < 200) {
            slow[nlong][0] = (u16)(now - t);
            slow[nlong][1] = (u16)(t - t0);
            slow[nlong][2] = rec_view_count(cd_wins->view);
            slow[nlong++][3] = cd_wins->list.from;
        }
#endif
        t = now;
        if (sent != bytes && *first == 0)
            *first = now - t0;
    } while (*keys || rec_view_busy(cd_wins->view) || cd_wins->list.stale ||
             PENDING(cd_wins->list));
    (void)end();
#ifdef SLICES
    for (; nlong > 0; nlong--)
        printf("[%u ms at %u: rows %u, line %u]", slow[nlong - 1][0],
               slow[nlong - 1][1], slow[nlong - 1][2], slow[nlong - 1][3]);
#endif
    return t - t0;
}

/* Lets idle work end. Returns the longest piece of it. */
static u32 settle(void)
{
    u32 from = os_ticks(), t = from, now, slice = 0;
    int more;

    do {
        more = tui_step(0);
        now = os_ticks();
        slice = GUS_MAX(slice, now - t);
        t = now;
    } while (more || now - from < 700);
    return slice;
}

static void action(const char *what, const char *k, u32 budget)
{
    u32 first, slice, all = key(k, &first, &slice), bytes;

    bytes = sent;
    say(what, all, 1, 0);
    say("    the key on the screen", first, 1, budget);
    say("    the first record found on the screen", row_ms, 1, 0);
    say("    longest slice", slice, 1, 160);
    say_pieces();
    settle();
    printf("    (the card then: %lu bytes)\n", (unsigned long)(sent - bytes));
}

static void open_book(const char *what)
{
    u32 t0, t, now, slice = 0;
    int more;

    begin();
    t0 = begun;
    must(cd_open("bench.grf"), "open");
    tui_update();
    say(what, end(), 1, 8000);
    begin();
    t = t0 = begun;
    do {
        more = tui_step(0);
        now = os_ticks();
        slice = GUS_MAX(slice, now - t);
        piece(now - t);
        t = now;
    } while (more || rec_view_busy(cd_wins->view));
    sim_off();
    say("    work in idle time after that", t - t0, 1, 0);
    say("    longest slice", slice, 1, 160);
    say_pieces();
    printf("    %u rows; heap: %lu bytes, at most %lu\n",
           (unsigned)rec_view_count(cd_wins->view),
           (unsigned long)mem_used(), (unsigned long)mem_peak());
    settle();
}

/* What opening consists of. */
static void stages(void)
{
    static u32 io[6144];
    DocOpenInfo info;
    IoRd r;
    void *m;
    Doc *d;
    RecView *v;
    u32 used, bytes = 0;
    i16 n;
    int sum;
    OsFile f = os_open("bench.grf", OS_RD);

    begin();
    while ((n = os_read(f, io, sizeof io)) > 0)
        bytes += (u32)n;
    say("  the file, read only", end(), 1, 0);
    printf("    %lu bytes\n", (unsigned long)bytes);
    for (sum = 0; sum < 2; sum++) {
        os_seek(f, 0, OS_SEEK_SET);
        used = mem_used();
        begin();
        io_rd_file(&r, f, (u8 *)io, sizeof io);
        io_rd_sum(&r, sum);
        must(cd_type.load(&m, &r), "load");
        say(sum ? "  loaded, with checksum" : "  loaded", end(), 1, 0);
        used = mem_used() - used;
        begin();
        rec_type_destroy(m);
        say("  freed", end(), 1, 0);
    }
    os_close(f);
    printf("    %lu bytes in memory, %lu a record\n", (unsigned long)used,
           (unsigned long)(used / CONTACTS));
    begin();
    must(doc_open(&d, &cd_type, "bench.grf", 0, &info), "open");
    say("  doc_open", end(), 1, 0);
    begin();
    must(rec_view_new(&v, rec_of(d), NULL), "view");
    say("  a view", end(), 1, 0);
    begin();
    rec_view_finish(v);
    say("  the rest of it", end(), 1, 0);
    rec_view_free(v);
    doc_close(d);
}

/* End as the first key after opening: the last row. */
static void end_at_once(void)
{
    u32 t0;
    RecView *v;

    must(cd_open("bench.grf"), "open");
    tui_update();
    v = cd_wins->view;
    t0 = os_ticks();
    sim_on();
    keys = "\033[4~";
    do
        (void)tui_step(0);
    while (*keys || cd_wins->list.cur + 1U != CONTACTS || cd_wins->list.stale ||
           PENDING(cd_wins->list));
    sim_off();
    say("End, at once after opening", os_ticks() - t0, 1, 2400);
    if (rec_view_at(v, CONTACTS - 1) != rec_list_at(&cd_wins->list))
        printf("    NOT the last row\n");
    settle();
}

static void close_book(void)
{
    cd_wins->book->drop = 1;
    cd_wins->book->drop_rev = doc_revision(cd_wins->book->doc);
    tui_win_destroy(cd_wins->win);
}

/* The mean of `times` strokes of one key. */
static void many(const char *what, const char *k, u16 times, u32 budget)
{
    u32 bytes = sent, first, slice, shown = 0, most = 0;
    u16 i;

    for (i = 0; i < times; i++) {
        (void)key(k, &first, &slice);
        shown += first;
        most = GUS_MAX(most, first);
    }
    say(what, shown, times, budget);
    say("    the longest", most, 1, 0);
    printf("    %lu bytes each\n", (unsigned long)((sent - bytes) / times));
    settle();
}

static void moving(void)
{
    many("highlight one row down (mean of 10)", "\033[B", 10, 200);
    many("one row down, scrolling (mean of 40)", "\033[B", 40, 0);
    many("a page down (mean of 10)", "\033[6~", 10, 2400);
    many("a letter, to the record (mean of 5)", "m", 5, 2400);
    settle();
    (void)os_sleep(1600);
    many("  next letter of the name", "a", 1, 2400);
    (void)tui_cmd(CMD_EDIT_BOTTOM, NULL);
    settle();
    many("a letter, from the last row", "c", 1, 2400);
}

static void finding(void)
{
    static const char *const text[] = { "m", "a", "r", "t", "o" };
    static const char *const label[] = {
        "find: 1st letter, to the last row found",
        "find: 2nd letter", "find: 3rd letter", "find: 4th letter",
        "find: 5th letter" };
    u16 i;

    (void)tui_cmd(CMD_CARDS_FIND, NULL);
    settle();
    for (i = 0; i < 5; i++) {
        pieces = over = 0;
        action(label[i], text[i], 200);
        printf("    %u found\n", (unsigned)rec_view_count(cd_wins->view));
    }
    action("find: Backspace", "\177", 200);
}

/* The form comes up in a loop of its own: `source` sees when it is there,
 * and presses Esc. */
static void form(const char *what)
{
    form_bytes = sent;
    form_shown = 0;
    form_wait = 1;
    begin();
    (void)tui_cmd(CMD_CARDS_EDIT, NULL);
    say(what, form_shown - begun, 1, 2400);
    settle();
}

static u32 file_size(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

/* A save: the time until the document is safe on the disk, which the user
 * waits for, and until its file and the index are written, in idle slices. */
static void save_it(RecBook *b, const char *name)
{
    char line[60];
    u32 t, most = 0, all = 0;
    u16 n = 0, many = 0;
    int more;

    begin();
    must(rec_book_save(b), "save");
    tui_update();
    say(name, end(), 1, 2400);
    while (doc_saving(b->doc)) {
        begin();
        more = doc_idle(b->doc);
        t = end();
        if (!more)
            doc_tick(b->doc, os_ticks());   /* it waits for a pause */
        all += t;
        most = GUS_MAX(most, t);
        many = (u16)(many + (t > 160));
        n++;
    }
    gus_fmt(line, sizeof line, "    its file written, in %u slices", n);
    say(line, all, 1, 0);
    say("    longest slice", most, 1, 160);
    printf("    %u over 160 K\n", many);
}

static void changes(void)
{
    RecBook *b = cd_wins->book;
    u32 id = rec_id(b->set, rec_list_at(&cd_wins->list)), was, slice;
    int f = cd_wins->map.f[CF_NAME];
    RecDraft *r;

    begin();
    must(rec_set(b->doc, id, f, "Zimmermann", 0), "set");
    (void)rec_list_show(&cd_wins->list, id);
    tui_update();
    say("change a name, list in order again", end(), 1, 2400);
    slice = settle();
    say("    longest slice after it", slice, 1, 0);
    begin();
    must(rec_set(b->doc, id, cd_wins->map.f[CF_CITY], "Bern", 0), "set");
    tui_update();
    say("change a town", end(), 1, 2400);
    settle();
    begin();
    must(doc_undo(b->doc), "undo");
    tui_update();
    say("undo it", end(), 1, 2400);
    settle();
    was = file_size(doc_path(b->doc));
    must(rec_draft_new(&r, b->set, REC_NONE), "draft");
    must(rec_draft_set(r, f, "Lovelace"), "draft");
    must(rec_draft_set(r, cd_wins->map.f[CF_GIVEN], "Ada"), "draft");
    begin();
    must(rec_draft_commit(b->doc, r, 0, &id), "add");
    (void)rec_list_show(&cd_wins->list, id);
    tui_update();
    say("add a contact", end(), 1, 2400);
    rec_draft_free(r);
    begin();
    must(doc_flush(b->doc), "flush");
    say("    the change forced to the disk", end(), 1, 0);
    settle();
    printf("    the file %s\n", was == file_size(doc_path(b->doc)) ?
           "was not written" : "WAS WRITTEN");
    begin();
    must(rec_delete(b->doc, id, 0), "delete");
    tui_update();
    say("delete it", end(), 1, 2400);
    settle();
    save_it(b, "save");
    settle();
    must(rec_set(b->doc, id = rec_id(b->set, 7), cd_wins->map.f[CF_CITY],
                 "Bern", 0), "set");
    settle();
    save_it(b, "save again, one record changed");
}

/* What the system does to pieces of work that are all the same. */
static void control(void)
{
    volatile u16 v = 0;
    u32 t, most = 0;
    u16 i, k;

    pieces = over = 0;
    for (i = 0; i < 300; i++) {
        t = os_ticks();
        for (k = 0; k < 1100; k++)
            v = (u16)(v + k);
        t = os_ticks() - t;
        most = GUS_MAX(most, t);
        piece(t);
    }
    say("the same work 300 times: the longest", most, 1, 0);
    say_pieces();
}

static void sort_by(const char *what, int f, int f2)
{
    RecView *v = cd_wins->view;
    RecSort o;
    u32 t, slow = 0, first;

    memset(&o, 0, sizeof o);
    /* As the command does it. */
    o.field[o.n++] = cd_wins->map.f[f];
    o.field[o.n++] = cd_wins->map.f[f2];
    if (f2 != CF_GIVEN)
        o.field[o.n++] = cd_wins->map.f[CF_GIVEN];
    pieces = over = 0;
    begin();
    must(rec_view_sort(v, &o), "sort");
    first = os_ticks() - begun;
    while (rec_view_busy(v)) {
        t = os_ticks();
        (void)rec_view_slice(v, 8);
        t = os_ticks() - t;
        slow = GUS_MAX(slow, t);
        piece(t);
    }
    say(what, end(), 1, 0);
    say("    begun after", first, 1, 160);
    say("    longest slice", slow, 1, 160);
    say_pieces();
    printf("    heap: %lu bytes, at most %lu\n", (unsigned long)mem_used(),
           (unsigned long)mem_peak());
}

static void sorting(void)
{
    sort_by("sort by company", CF_ORG, CF_NAME);
    sort_by("sort by name (order of the file)", CF_NAME, CF_GIVEN);
    sort_by("sort by company again", CF_ORG, CF_NAME);
    sort_by("sort by postcode", CF_POSTCODE, CF_NAME);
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
    close_book();
    end_at_once();
    close_book();
    open_book("open again (file in the system's cache)");
    moving();
    form("the form of a contact");
    form("the form again");
    finding();
    (void)tui_cmd(CMD_CARDS_ALL, NULL);
    settle();
    changes();
    control();
    sorting();
    close_book();
    /* Orders that were used before the book was closed. */
    must(cd_open("bench.grf"), "open");
    settle();
    sort_by("sort by company, after opening again", CF_ORG, CF_NAME);
    close_book();
    tui_shutdown();
    mem_shutdown();
    os_shutdown();
    return 0;
}
