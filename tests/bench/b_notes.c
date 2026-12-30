/* b_notes.c -- Notes and the search on the CMMC-68 (8 cycles per
 * microsecond).
 *
 *     make build/cmmc/bench/b_notes, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusfind.h"
#include "app_int.h"
#include "desk_int.h"
#include "wr_int.h"
#include "nt_int.h"
#include "scr_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &notes_module, &view_module, &last_module
};

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses: around what
 * has the first argument of the program in its name. */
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

static const char *profile = "none";
static u8 profiling;
static u32 since;

static void start(const char *what)
{
    since = os_ticks();
    if (strstr(what, profile) != NULL) {
        profiling = 1;
        sim_on();
    }
}

static u32 stop(const char *what, u16 times)
{
    const u32 ms = os_ticks() - since;

    if (profiling)
        sim_off();
    profiling = 0;

    printf("%-40s %8lu ms %9lu K cycles\n", what, (unsigned long)(ms / times),
           (unsigned long)(ms * 8 / times));
    fflush(stdout);
    return ms;
}

/* ---- text ---- */

static u16 rnd(u16 n)
{
    static u32 seed = 1;

    seed = seed * 1103515245UL + 12345;
    return (u16)(((u16)(seed >> 16) & 0x7FFF) % n);
}

static u16 sentence(char *p, u16 words)
{
    static const char *const word[] = {
        "the", "of", "and", "to", "in", "a", "is", "that", "for", "it",
        "was", "on", "with", "report", "budget", "meeting", "customer",
        "delivery", "machine", "question", "answer", "between", "through",
        "important", "department", "schedule", "yesterday", "tomorrow"
    };
    char *q = p;

    while (words-- != 0) {
        strcpy(q, word[rnd(GUS_COUNT(word))]);
        q += strlen(q);
        *q++ = ' ';
    }
    q[-1] = '.';
    *q = 0;
    return (u16)(q - p);
}

/* ---- the search ---- */

static void make_tree(u16 files, u32 size)
{
    char name[40], line[600];
    u16 i, n;
    u32 done;
    OsFile f;

    os_mkdir("tree");
    for (i = 0; i < files; i++) {
        gus_fmt(name, sizeof name, "tree/doc%03u.gw", i);
        f = os_open(name, OS_WR | OS_CREATE | OS_TRUNC);
        os_write(f, "%gus write 1\n", 13);
        if (i == 0 || i == files - 1)
            os_write(f, "@p A needle.\n", 13);
        for (done = 0; done < size; done += n) {
            strcpy(line, "@p ");
            n = (u16)(3 + sentence(line + 3, 45));
            /* One paragraph in eight has a mark in it. */
            if (rnd(8) == 0) {
                strcpy(line + n, " \\b{bold words} end.");
                n = (u16)strlen(line);
            }
            line[n++] = '\n';
            os_write(f, line, n);
        }
        os_close(f);
    }
}

static void search(const char *what, const char *text, u16 flags)
{
    static FindQuery q;
    static const char *const roots[] = { "tree" };
    Find *f;
    FindHit h;
    FindStats st;
    u32 t, ms, slow = 0, over = 0, opening = 0, first = 0, begun;
    u16 hits = 0, files = 0;
    int rc;

    memset(&q, 0, sizeof q);
    strcpy(q.text, text);
    q.flags = flags;
    start(what);
    begun = os_ticks();
    if ((rc = find_begin(&f, &q, roots, 1)) != GE_OK) {
        printf("%s: error %d\n", what, rc);
        return;
    }
    do {
        t = os_ticks();
        rc = find_next(f, FIND_SLICE_MS, &h);
        t = os_ticks() - t;
        slow = GUS_MAX(slow, t);
        over += t > 20;
        if (rc == GE_OK && hits++ == 0)
            first = os_ticks() - begun;
        if (t > 20) {
            find_stats(f, &st);
            opening += st.files != files;
            files = (u16)st.files;
        }
    } while (rc != GE_EOF);
    find_stats(f, &st);
    find_end(f);
    ms = stop(what, 1);
    printf("    %u hits, the first after %lu ms; %lu KB, %lu KB/s, slowest "
           "slice %lu ms, %lu over 20 ms (%lu with a file opened)\n",
           hits, (unsigned long)first, (unsigned long)st.kb,
           (unsigned long)(st.kb * 1000 / GUS_MAX(ms, 1)),
           (unsigned long)slow, (unsigned long)over, (unsigned long)opening);
}

/* What the system takes to read the same files. */
static void read_all(u16 files)
{
    static u32 buf[1024];
    char name[40];
    u32 t, slow = 0, over = 0;
    u16 i;
    i16 n;
    OsFile f;

    start("only reading them");
    for (i = 0; i < files; i++) {
        gus_fmt(name, sizeof name, "tree/doc%03u.gw", i);
        f = os_open(name, OS_RD | OS_PLAIN);
        do {
            t = os_ticks();
            n = os_read(f, buf, sizeof buf);
            t = os_ticks() - t;
            slow = GUS_MAX(slow, t);
            over += t > 20;
        } while (n > 0);
        os_close(f);
    }
    stop("only reading them", 1);
    printf("    slowest read %lu ms, %lu over 20 ms\n", (unsigned long)slow,
           (unsigned long)over);
}

/* ---- notes ---- */

#define NOTES 500

/* 500 notes of about 1 KB, one in ten with a link and tags. */
static void make_notes(void)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], name[16], line[600];
    u16 i, k, n;
    OsFile f;

    nt_book_dir(dir, sizeof dir, "general");
    start("making a note file");
    for (i = 0; i < NOTES; i++) {
        gus_fmt(name, sizeof name, "note%03u.gw", i);
        os_path_join(path, sizeof path, dir, name);
        f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
        n = gus_fmt(line, sizeof line, "%%gus write 1\n%s@h1 Note %u ",
                    i % 10 == 0 ? "%tags home work\n" : "", i * 37 % NOTES);
        n = (u16)(n + sentence(line + n, 3));
        line[n++] = '\n';
        os_write(f, line, n);
        for (k = 0; k < 4; k++) {
            strcpy(line, "@p ");
            n = (u16)(3 + sentence(line + 3, 40));
            if (k == 1 && i % 10 == 0)
                n = (u16)(n + gus_fmt(line + n, 60, " See [[Note %u]]", i));
            line[n++] = '\n';
            os_write(f, line, n);
        }
        os_close(f);
    }
    stop("making a note file", NOTES);
}

/* A slice; slow ones are counted by what it began with: the state of the
 * notebook, 5: writing the cache. */
#define BOOK_SLICE \
    do { \
        at = (u8)(b.state == 4 && b.f >= 0 ? 5 : b.state); \
        t = os_ticks(); \
        first = nt_book_slice(&b, 8); \
        t = os_ticks() - t; \
        slow = GUS_MAX(slow, t); \
        over[at] += t > 60; \
    } while (0)

static void run_book(const char *what, int sort)
{
    static NtBook b;
    char dir[GUS_PATH_MAX];
    u32 t, slow = 0;
    int first = 1;
    u16 over[6];
    u8 at;

    memset(over, 0, sizeof over);
    nt_book_dir(dir, sizeof dir, "general");
    printf("%s\n", what);
    start("    the first of them");
    nt_book_open(&b, dir, sort);
    do {
        BOOK_SLICE;
    } while (b.n == 0 && (first & NT_MORE));
    stop("    the first of them", 1);
    while (nt_book_loading(&b) && b.n < NOTES)
        BOOK_SLICE;
    stop("    all in the list", 1);
    while (nt_book_loading(&b))
        BOOK_SLICE;
    stop("    the directory compared", 1);
    do
        BOOK_SLICE;
    while (first & NT_MORE);
    stop("    the cache written, if it was", 1);
    printf("    slowest slice %lu ms, over 60:", (unsigned long)slow);
    for (at = 0; at < 6; at++)
        printf(" %u in state %u,", over[at], at);
    printf("\n");
    nt_book_close(&b);
}

/* The window's idle work: how much, and the longest slice of it. */
static u32 idle_ms, idle_slow;

static int idle_slice(void)
{
    const u32 t0 = os_ticks();
    const int more = tui_win_class(nt_now->win)->idle(nt_now->win);
    const u32 ms = os_ticks() - t0;

    if (more) {
        idle_ms += ms;
        idle_slow = GUS_MAX(idle_slow, ms);
    }
    return more;
}

static void idle(void)
{
    while (idle_slice() & NT_MORE)
        ;
    tui_update();
}

/* The same without looking at the clock before and after each slice: over the
 * 550 of a notebook that would be 10 M cycles. */
static void idle_all(void)
{
    const TuiWinClass *c = tui_win_class(nt_now->win);

    while (c->idle(nt_now->win) & NT_MORE)
        ;
    tui_update();
}

static void idle_row(const char *what)
{
    printf("    %s: %lu ms of idle work, slowest slice %lu ms\n", what,
           (unsigned long)idle_ms, (unsigned long)idle_slow);
    idle_ms = idle_slow = 0;
}

/* Until the files of the notes left are complete, which begins after a
 * pause. */
static void idle_files(void)
{
    const u32 t0 = os_ticks();

    while (nt_now->nkept > 0 && os_ticks() - t0 < 20000)
        (void)idle_slice();
    idle();
}

static void sink(const u8 *p, u16 n)
{
    (void)p;
    (void)n;
}

static void notes(void)
{
    TuiEvent ev;
    ScrCaps caps;
    u16 i;

    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    if (tui_init(&scr_drv_tty) != GE_OK)
        return;
    app_apply_look();
    app_new("desk");
    app_module_use(app_module("write"));
    start("opening the window, first notes shown");
    nt_open(NULL);
    tui_update();
    stop("opening the window, first notes shown", 1);
    idle_all();
    stop("    until all is done", 1);
    /* The highlight alone, then the note beside it. */
    start("highlight one note down");
    for (i = 0; i < 10; i++) {
        tui_cmd(CMD_EDIT_DOWN, NULL);
        tui_update();
    }
    stop("highlight one note down", 10);
    for (i = 0; i < 10; i++) {
        tui_cmd(CMD_EDIT_DOWN, NULL);
        tui_update();
        if (i == 0)
            start("show a note (first)");
        nt_show(nt_now, 0);
        tui_update();
        if (i == 0)
            stop("show a note (first)", 1);
        if (i == 0)
            start("one down and show the note");
    }
    stop("one down and show the note", 9);
    start("the same back up, files in the cache");
    for (i = 0; i < 9; i++) {
        tui_cmd(CMD_EDIT_UP, NULL);
        tui_update();
        nt_show(nt_now, 0);
        tui_update();
    }
    stop("the same back up, files in the cache", 9);
    /* With a moment on every note: what is done then is not hidden. */
    nt_go(nt_now, 100);
    nt_go(nt_now, 90);          /* the list does not scroll then */
    nt_show(nt_now, 0);
    tui_cmd(CMD_EDIT_DOWN, NULL);
    nt_show(nt_now, 0);
    tui_update();
    idle();
    idle_ms = idle_slow = 0;
    for (i = 0; i < 8; i++) {
        start("one down after a pause");
        tui_cmd(CMD_EDIT_DOWN, NULL);
        tui_update();
        nt_show(nt_now, 0);
        tui_update();
        stop("one down after a pause", 1);
        idle();
    }
    idle_row("the 8 pauses");
    nt_go(nt_now, 0);
    nt_show(nt_now, 0);
    tui_update();
    idle();
    start("    of this: opening");
    for (i = 0; i < 10; i++) {
        nt_go(nt_now, nt_now->cur + 1);
        nt_show(nt_now, 0);
    }
    stop("    of this: opening", 10);
    tui_update();
    start("    painting, unchanged");
    for (i = 0; i < 10; i++) {
        nt_damage_note(nt_now);
        tui_update();
    }
    stop("    painting, unchanged", 10);
    idle();
    start("into the text (lock, journal)");
    nt_show(nt_now, 1);
    nt_focus(nt_now, NT_EDIT);
    tui_update();
    stop("into the text (lock, journal)", 1);
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_CHAR;
    ev.key = 'x';
    ed_event(nt_now->v, &ev);
    tui_update();
    start("leave it changed (save), show the next");
    tui_cmd(CMD_NOTES_OTHER, NULL);
    tui_cmd(CMD_EDIT_DOWN, NULL);
    tui_update();
    nt_show(nt_now, 0);
    tui_update();
    stop("leave it changed (save), show the next", 1);
    idle_ms = idle_slow = 0;
    idle_files();
    idle_row("its file");
    /* Again in parts, with a pause before. */
    nt_show(nt_now, 1);
    nt_focus(nt_now, NT_EDIT);
    ed_event(nt_now->v, &ev);
    tui_update();
    idle();
    tui_cmd(CMD_NOTES_OTHER, NULL);
    idle();
    start("    as idle work: highlight");
    tui_cmd(CMD_EDIT_DOWN, NULL);
    tui_update();
    stop("    as idle work: highlight", 1);
    start("    as idle work: saving");
    (void)idle_slice();
    tui_update();
    stop("    as idle work: saving", 1);
    start("    as idle work: the next");
    (void)idle_slice();
    tui_update();
    stop("    as idle work: the next", 1);
    idle_ms = idle_slow = 0;
    idle_files();
    idle_row("its file");
    start("quick note, after Enter");
    nt_capture("Remember the milk\nand the bread");
    tui_update();
    stop("quick note, after Enter", 1);
    idle();
    start("filter 500 notes");
    nt_filter(&nt_now->book, "home");
    idle();
    stop("filter 500 notes", 1);
    start("sort by title");
    tui_cmd(CMD_NOTES_UNFILTER, NULL);
    tui_cmd(CMD_NOTES_SORT, NULL);
    stop("sort by title", 1);
    idle();
    start("close the window");
    tui_cmd(CMD_WINDOW_CLOSE, NULL);
    stop("close the window", 1);
    tui_shutdown();
    app_reset();
}

int main(int argc, char **argv)
{
    if (argc > 1)
        profile = argv[1];
    os_init(argc, argv);
    if (mem_init(1500000UL, 100000UL, 0) != GE_OK)
        return 1;
    make_notes();
    run_book("500 notes from scratch, by date", NT_BY_DATE);
    run_book("500 notes from the cache", NT_BY_DATE);
    run_book("500 notes from a cache with another order", NT_BY_TITLE);
    app_setting_set("notes.sort", "title");
    notes();
    make_tree(32, 32768UL);
    read_all(32);
    read_all(32);
    read_all(4);
    read_all(4);
    search("search 1 MB, a needle at both ends", "needle", 0);
    search("search 1 MB, first time (disk)", "zebra crossing", FQ_PHRASE);
    search("search 1 MB, a long word", "zebra crossing", FQ_PHRASE);
    search("search 1 MB, a short word", "fox", 0);
    search("search 1 MB, 4500 hits", "customer", 0);
    search("search 1 MB, two words", "yesterday zebra", 0);
    search("search 1 MB, regex", "zeb[a-z]+", FQ_REGEX);
    mem_shutdown();
    os_shutdown();
    return 0;
}
