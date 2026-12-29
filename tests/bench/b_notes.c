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

static u32 since;

static void start(void)
{
    since = os_ticks();
}

static u32 stop(const char *what, u16 times)
{
    const u32 ms = os_ticks() - since;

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
    u32 t, ms, slow = 0;
    u16 hits = 0;
    int rc;

    memset(&q, 0, sizeof q);
    strcpy(q.text, text);
    q.flags = flags;
    start();
    if ((rc = find_begin(&f, &q, roots, 1)) != GE_OK) {
        printf("%s: error %d\n", what, rc);
        return;
    }
    do {
        t = os_ticks();
        rc = find_next(f, FIND_SLICE_MS, &h);
        t = os_ticks() - t;
        slow = GUS_MAX(slow, t);
        hits = (u16)(hits + (rc == GE_OK));
    } while (rc != GE_EOF);
    find_stats(f, &st);
    find_end(f);
    ms = stop(what, 1);
    printf("    %u hits, %lu files, %lu KB, %lu KB/s, slowest slice %lu ms\n",
           hits, (unsigned long)st.files, (unsigned long)st.kb,
           (unsigned long)(st.kb * 1000 / GUS_MAX(ms, 1)),
           (unsigned long)slow);
}

/* What the system takes to read the same files. */
static void read_all(u16 files)
{
    static u32 buf[1024];
    char name[40];
    u16 i;
    OsFile f;

    start();
    for (i = 0; i < files; i++) {
        gus_fmt(name, sizeof name, "tree/doc%03u.gw", i);
        f = os_open(name, OS_RD | OS_PLAIN);
        while (os_read(f, buf, sizeof buf) > 0)
            ;
        os_close(f);
    }
    stop("only reading them", 1);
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
    start();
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

static void run_book(const char *what, int sort)
{
    static NtBook b;
    char dir[GUS_PATH_MAX];
    u32 t, slow = 0;
    int first = 1;

    nt_book_dir(dir, sizeof dir, "general");
    printf("%s\n", what);
    start();
    nt_book_open(&b, dir, sort);
    do {
        t = os_ticks();
        first = nt_book_slice(&b, 8);
        slow = GUS_MAX(slow, os_ticks() - t);
    } while (b.n == 0 && (first & NT_MORE));
    stop("    the first of them", 1);
    while (nt_book_loading(&b) && b.n < NOTES) {
        t = os_ticks();
        nt_book_slice(&b, 8);
        slow = GUS_MAX(slow, os_ticks() - t);
    }
    stop("    all in the list", 1);
    while (nt_book_loading(&b)) {
        t = os_ticks();
        nt_book_slice(&b, 8);
        slow = GUS_MAX(slow, os_ticks() - t);
    }
    stop("    the directory compared", 1);
    while (nt_book_slice(&b, 8) & NT_MORE)
        ;
    stop("    the cache written, if it was", 1);
    printf("    slowest slice %lu ms\n", (unsigned long)slow);
    nt_book_close(&b);
}

static void idle(void)
{
    const TuiWinClass *c = tui_win_class(nt_now->win);

    while (c->idle(nt_now->win) & NT_MORE)
        ;
    tui_update();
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
    start();
    nt_open(NULL);
    tui_update();
    stop("opening the window, first notes shown", 1);
    idle();
    stop("    until all is done", 1);
    idle();
    /* The highlight alone, then the note beside it. */
    start();
    for (i = 0; i < 10; i++) {
        tui_cmd(CMD_EDIT_DOWN, NULL);
        tui_update();
    }
    stop("highlight one note down", 10);
    for (i = 0; i < 10; i++) {
        tui_cmd(CMD_EDIT_DOWN, NULL);
        tui_update();
        if (i == 0)
            start();
        nt_show(nt_now, 0);
        tui_update();
        if (i == 0)
            stop("show a note (first)", 1);
        if (i == 0)
            start();
    }
    stop("one down and show the note", 9);
    start();
    for (i = 0; i < 9; i++) {
        tui_cmd(CMD_EDIT_UP, NULL);
        tui_update();
        nt_show(nt_now, 0);
        tui_update();
    }
    stop("the same back up, files in the cache", 9);
    start();
    for (i = 0; i < 10; i++) {
        nt_go(nt_now, nt_now->cur + 1);
        nt_show(nt_now, 0);
    }
    stop("    of this: opening", 10);
    tui_update();
    start();
    for (i = 0; i < 10; i++) {
        nt_damage_note(nt_now);
        tui_update();
    }
    stop("    painting, unchanged", 10);
    idle();
    start();
    nt_show(nt_now, 1);
    nt_focus(nt_now, NT_EDIT);
    tui_update();
    stop("into the text (lock, journal)", 1);
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_CHAR;
    ev.key = 'x';
    ed_event(nt_now->v, &ev);
    tui_update();
    start();
    tui_cmd(CMD_NOTES_OTHER, NULL);
    tui_cmd(CMD_EDIT_DOWN, NULL);
    tui_update();
    nt_show(nt_now, 0);
    tui_update();
    stop("leave it changed (save), show the next", 1);
    idle();
    start();
    nt_capture("Remember the milk\nand the bread");
    tui_update();
    stop("quick note, after Enter", 1);
    idle();
    start();
    nt_filter(&nt_now->book, "home");
    idle();
    stop("filter 500 notes", 1);
    start();
    tui_cmd(CMD_NOTES_UNFILTER, NULL);
    tui_cmd(CMD_NOTES_SORT, NULL);
    stop("sort by title", 1);
    idle();
    start();
    tui_cmd(CMD_WINDOW_CLOSE, NULL);
    stop("close the window", 1);
    tui_shutdown();
    app_reset();
}

int main(int argc, char **argv)
{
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
