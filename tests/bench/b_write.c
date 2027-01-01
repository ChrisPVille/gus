/* b_write.c -- cost of Write on the CMMC-68 (8 cycles per microsecond): the
 * whole program below the terminal line, whose bytes are thrown away.
 *
 *     make build/cmmc/bench/b_write, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "gusadmin.h"
#include "appprint.h"
#include "wr_int.h"
#include "ed_int.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &write_module, &last_module };

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

/* ---- the serial driver with keys that arrive without system calls ---- */

static ScrDriver drv;
static u16 next_key;
static int menu_open;           /* 2: menu() is measuring, 1: one more Esc */
static u32 menu_ms, menu_bytes; /* until it waits for a key */

static void menu_shown(void);

static int read_key(ScrEvent *ev, u16 timeout_ms)
{
    (void)timeout_ms;
    if (menu_open) {
        if (menu_open == 2)
            menu_shown();
        menu_open--;
        next_key = SK_ESC;
    }
    if (next_key == 0)
        return 0;
    memset(ev, 0, sizeof *ev);
    ev->type = SCR_EV_KEY;
    ev->key = next_key;
    next_key = 0;
    return 1;
}

/* ---- measuring ---- */

/* A profiling emulator starts and stops at these two addresses: around what
 * has $BENCH_PROF in the name it is started with. */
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

static int profiled;

static void profile(const char *what)
{
    const char *want = os_getenv("BENCH_PROF");

    profiled = want != NULL && strstr(what, want) != NULL;
    if (profiled)
        sim_on();
}

static void profile_end(void)
{
    if (profiled)
        sim_off();
    profiled = 0;
}

static u32 since, bytes;

static void start(const char *what)
{
    profile(what);
    bytes = scr_bytes_out();
    since = os_ticks();
}

static void stop(const char *what, int times)
{
    u32 t = os_ticks() - since;

    profile_end();
    printf("  %-42s %9lu cycles %5lu bytes\n", what,
           (unsigned long)(t * 8000UL / (u32)times),
           (unsigned long)((scr_bytes_out() - bytes) / (u32)times));
    fflush(stdout);
}

static WrWin *win;

static int cmd(u16 c, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(c, &a);
    tui_update();
    return rc;
}

static void press(u16 key)
{
    next_key = key;
    tui_step(0);
}

/* Longest and mean slice of some work, and its total. */
static void slices(const char *what, int (*fn)(void))
{
    u32 t, t0, most = 0, all = 0, n = 0, over = 0;
    int more;

    do {
        t0 = os_ticks();
        more = fn();
        t = os_ticks() - t0;
        most = GUS_MAX(most, t);
        if (t > 20 && ++over <= 12)
            printf("    slice %lu: %lu cycles\n", (unsigned long)n + 1,
                   (unsigned long)(t * 8000UL));
        all += t;
        n++;
    } while (more);
    printf("  %-24s %5lu slices, mean %7lu, longest %7lu, %lu over 20 ms, "
           "all %10lu cycles\n", what, (unsigned long)n,
           (unsigned long)(all * 8000UL / n), (unsigned long)(most * 8000UL),
           (unsigned long)over, (unsigned long)(all * 8000UL));
    fflush(stdout);
}

static int map_slice(void)
{
    return wr_pages_slice(win->d);
}

static int spell_slice(void)
{
    win->typed = win->pause = 0;
    return wr_spell_slice(win);
}

/* A document with paragraphs of about 240 characters and some headings. */
static int make(const char *path, u32 size)
{
    static const char words[] =
        "The office suite keeps its documents in plain text files that any "
        "editor can read and that survive the program which wrote them. ";
    TxDoc *tx;
    u32 pos = 0;
    int rc = tx_doc_new(&tx), i;

    for (i = 1; rc == GE_OK && pos < size; i++) {
        rc = tx_insert(tx->text, pos, (const u8 *)words, sizeof words - 1,
                       (u16)(i % 7 == 0 ? TXA_ITALIC : 0));
        pos += sizeof words - 1;
        if (rc == GE_OK && i % 2 == 0)
            rc = tx_insert(tx->text, pos++, (const u8 *)"\n", 1,
                           (u16)(i % 40 == 0 ? TXS_H1 : TXS_P));
    }
    if (rc == GE_OK)
        rc = tx_insert(tx->text, pos, (const u8 *)"The needle.", 11, 0);
    if (rc == GE_OK)
        rc = wr_write_file(tx, path, WF_GW, 0);
    tx_doc_free(tx);
    return rc;
}

/* ---- what is measured ---- */

/* Whether another session that wants to write the document at path is refused
 * now, and can read who has it: this process. As any program would find out,
 * without the document service. */
static int lock_written(const char *path)
{
    static char b[256];
    char name[GUS_PATH_MAX], want[24];
    OsFile f;
    i16 n;
    int rc, at;

    if (os_path_sidecar(name, sizeof name, path, 'j') != GE_OK)
        return 0;
    f = os_open(name, OS_RD);
    if (f < 0)
        return 0;
    rc = os_lock_try(f, 1);
    n = os_read(f, b, sizeof b - 1);
    os_close(f);
    if (rc != GE_LOCKED || n < 8 || memcmp(b, "GUSJ", 4) != 0)
        return 0;
    b[n] = '\0';
    at = 6 + b[5] + 2;                  /* behind the type and the CRC */
    gus_fmt(want, sizeof want, " %lu ", (unsigned long)os_pid());
    return at < n && strncmp(b + at, "gus-lock 1 ", 11) == 0 &&
           strstr(b + at, want) != NULL;
}

/* The event loop with no key waiting, for ms: what a key pressed in that
 * time may have to wait for. */
static void idle_for(const char *what, u32 ms)
{
    u32 t0 = os_ticks(), a, t, most = 0, busy = 0, over = 0;

    while ((a = os_ticks()) - t0 < ms) {
        tui_step(0);
        t = os_ticks() - a;
        most = GUS_MAX(most, t);
        over += t > 20;
        busy += t;
        if (t == 0)
            os_sleep(5);
    }
    printf("  %-42s %9lu cycles, %lu slices over 20 ms, %lu cycles of work\n",
           what, (unsigned long)(most * 8000UL), (unsigned long)over,
           (unsigned long)(busy * 8000UL));
    fflush(stdout);
}

/* Opening as a user meets it, from the command until the document is on the
 * screen and may be edited: its lock is held and says by whom.
 *
 * As in a session: the path is absolute (Desk and the file dialog pass such),
 * the screen shows something, and nothing of this document, of Write's
 * loader or of the lock has been used before: no opening for practice.
 * Chosen, and to be read with the number: the file is in the system's cache
 * and written out (a file read from the disk takes 0.5 s longer for 100 KB),
 * and with warm != 0 the working memory is resident, as it is when a session
 * has been idle for 8 s (DR-15); without, the session has just started.
 *
 * What opening leaves for later is measured next: the first key, the idle work
 * of the first second (status line, spelling, the list of recent documents,
 * the journal forced to disk) and, apart, closing an unchanged document. */
static void open_doc(const char *path, int warm)
{
    static char abs[GUS_PATH_MAX];
    OsFile f = os_open(path, OS_RDWR);
    int rc;

    if (f >= 0) {
        os_sync(f);
        os_close(f);
    }
    if (os_path_abs(abs, sizeof abs, path) != GE_OK)
        return;
    os_sleep(3000);
    tui_update();
    start("open in Write, on the screen");
    rc = app_open(abs);
    tui_update();
    stop(warm ? "open in Write, on the screen"
              : "open in Write, at the start of a session", 1);
    if (rc != GE_OK)
        printf("  %d\n", rc);
    printf("  the lock names its holder then: %s\n",
           lock_written(abs) ? "yes" : "NO");
    win = wr_wins;
    if (win == NULL || !warm)
        return;
    start("the first key after opening");
    press('x');
    stop("the first key after opening", 1);
    start("the second");
    press('y');
    stop("the second", 1);
    idle_for("longest wait in the second after it", 1000);
}

/* Closing a document that was opened and not changed. */
static void close_unchanged(const char *path)
{
    static char abs[GUS_PATH_MAX];

    if (os_path_abs(abs, sizeof abs, path) != GE_OK || app_open(abs) != GE_OK)
        return;
    tui_update();
    os_sleep(1000);
    start("close it unchanged");
    cmd(CMD_WINDOW_CLOSE, NULL);
    stop("close it unchanged", 1);
}

/* Where paragraph n begins, or that of the next one that is no heading. */
static u32 body(u32 *n)
{
    const TxStore *t = win->d->tx->text;
    u32 pos;

    for (;; ++*n) {
        pos = tx_para_pos(t, *n);
        if ((tx_attr(t, tx_para_end(t, pos)) & TXP_STYLE) == TXS_P)
            return pos;
    }
}

/* Types `times` characters into each of `places` paragraphs from n on: `at`
 * characters behind its beginning or, if below 0, before its end + 1.
 * The housekeeping of NetBSD counts as it comes: 100-200 K cycles once a
 * second and, about once a minute, 2.6 M for new random numbers, which puts
 * 26 K on the mean of 100 keys. So the row is the median of batches of 10 keys;
 * the mean and the worst batch are shown below it, and how many are over the
 * budget: a cost of our own that comes now and then must show, too. */
#define BATCH 10
#define BATCHES 40
#define KEY_BUDGET 200000UL
static void type_in(const char *what, u32 n, int at, int times, int places)
{
    const TxStore *t = win->d->tx->text;
    u32 t0, pos, idle = 0, all = 0, sent = 0;
    const u32 keys = (u32)times * (u32)places;
    u32 batch[BATCHES], b, over = 0;
    int i, k, n_b = 0;

    for (; places > 0; places--, n++) {
        pos = body(&n);
        ed_goto(win->v, at >= 0 ? pos + (u32)at
                                : tx_para_end(t, pos) + 1 - (u32)-at);
        tui_update();
        press('x');
        start(what);
        for (i = 0; i < times; i++) {
            if (i % BATCH == 0) {
                all += os_ticks() - since;
                since = os_ticks();
            }
            press((u16)(i % 6 == 5 ? ' ' : 'a' + i % 26));
            /* The idle calls that follow a key are counted apart. */
            if (profiled)
                sim_off();
            t0 = os_ticks();
            (void)tui_win_class(win->win)->idle(win->win);
            (void)wr_idle(NULL);
            t0 = os_ticks() - t0;
            if (profiled)
                sim_on();
            idle += t0;
            since += t0;
            if (i % BATCH == BATCH - 1 && n_b < BATCHES) {
                b = os_ticks() - since;
                for (k = n_b++; k > 0 && batch[k - 1] > b; k--)
                    batch[k] = batch[k - 1];
                batch[k] = b;
                over += b * (8000UL / BATCH) > KEY_BUDGET;
            }
        }
        all += os_ticks() - since;
        profile_end();
        sent += scr_bytes_out() - bytes;
    }
    printf("  %-42s %9lu cycles %5lu bytes\n", what,
           (unsigned long)((batch[(n_b - 1) / 2] + batch[n_b / 2]) *
                           (4000UL / BATCH)), (unsigned long)(sent / keys));
    printf("  %-42s %9lu cycles, worst batch %lu, %lu of %d over budget\n",
           "    mean", (unsigned long)(all * 8000UL / keys),
           (unsigned long)(batch[n_b - 1] * (8000UL / BATCH)),
           (unsigned long)over, n_b);
    printf("  %-42s %9lu cycles\n", "    idle calls after it",
           (unsigned long)(idle * 8000UL / keys));
    fflush(stdout);
}

/* The places of b_edit.c, so that the numbers can be compared. */
static void keys(const char *title)
{
    const TxStore *t = win->d->tx->text;
    u32 mid = tx_para_index(t, tx_len(t) / 2);

    printf(" %s\n", title);
    type_in("type at the end of a line", mid, -1, 30, 5);
    type_in("the same, wrapping", mid, -1, 200, 1);
    type_in("type within the last line", mid + 10, -16, 20, 10);
    type_in("type within the first of 4 lines", mid + 10, 20, 10, 10);
    type_in("the same, wrapping", mid + 10, 40, 100, 1);
}

/* ---- the usage statistics (AD-8) ----
 * What they add to a typed letter is less than what the housekeeping of NetBSD
 * adds to some: batches of 10 keys without and with them take turns (off, on,
 * on, off in each paragraph), and medians are compared. */
#define PLACES 60

static u32 middle(u32 *v, int n)
{
    u32 t;
    int i, k;

    for (i = 1; i < n; i++) {
        t = v[i];
        for (k = i; k > 0 && v[k - 1] > t; k--)
            v[k] = v[k - 1];
        v[k] = t;
    }
    return (v[n / 2 - 1] + v[n / 2]) / 2;
}

static int stats_slice(void)
{
    return ad_stats_idle(NULL);
}

/* What the system takes for the steps of saving a small file: the mean and the
 * most of some. */
static void file_steps(void)
{
    static const char *const names[] = {
        "create", "write 512 bytes", "close", "copy the mode", "rename"
    };
    static char text[512];
    u32 t, sum[5], most[5];
    OsFile f = -1;
    int i, k;

    memset(sum, 0, sizeof sum);
    memset(most, 0, sizeof most);
    for (i = 0; i < 20; i++)
        for (k = 0; k < 5; k++) {
            t = os_ticks();
            switch (k) {
            case 0:
                f = os_open("step.tmp", OS_WR | OS_CREATE | OS_TRUNC);
                break;
            case 1:
                os_write(f, text, sizeof text);
                break;
            case 2:
                os_close(f);
                break;
            case 3:
                (void)os_copy_mode("step.txt", "step.tmp");
                break;
            default:
                os_rename("step.tmp", "step.txt");
            }
            t = os_ticks() - t;
            sum[k] += t;
            most[k] = GUS_MAX(most[k], t);
        }
    for (k = 0; k < 5; k++)
        printf("  %-20s mean %7lu, most %7lu cycles\n", names[k],
               (unsigned long)(sum[k] * 400UL),
               (unsigned long)(most[k] * 8000UL));
    os_remove("step.txt");
}

static void counting(void)
{
    static u32 took[2][2 * PLACES];
    const TxStore *t = win->d->tx->text;
    u32 n = tx_para_index(t, tx_len(t) / 2), pos, sum[2], t0;
    int place, b, i, on, have[2];

    sum[0] = sum[1] = 0;
    have[0] = have[1] = 0;
    for (place = 0; place < PLACES; place++, n++) {
        pos = body(&n);
        ed_goto(win->v, tx_para_end(t, pos));
        tui_update();
        press('x');
        for (b = 0; b < 4; b++) {
            on = b == 1 || b == 2;
            if (on)
                (void)ad_stats_start();
            else
                ad_stats_drop();
            t0 = os_ticks();
            for (i = 0; i < BATCH; i++)
                press((u16)(i % 6 == 5 ? ' ' : 'a' + i));
            t0 = os_ticks() - t0;
            took[on][have[on]++] = t0;
            sum[on] += t0;
            (void)tui_win_class(win->win)->idle(win->win);
            (void)wr_idle(NULL);
        }
    }
    (void)ad_stats_start();
    for (i = 1; i <= 60; i++)
        tui_watch(TUI_W_CMD, (u32)i, NULL);
    ad_stats_every = 0;
    ad_stats_pause = 0;
    for (i = 0; i < 2; i++) {
        os_sleep(1000);             /* a pause in typing */
        slices("adding 60 commands to the file", stats_slice);
        tui_watch(TUI_W_CMD, CMD_FILE_SAVE, NULL);
    }
    file_steps();
    ad_stats_drop();
    for (on = 0; on < 2; on++)
        printf("  a letter, statistics %-3s  median %7lu, mean %7lu cycles\n",
               on ? "on" : "off",
               (unsigned long)(middle(took[on], have[on]) * 8000UL / BATCH),
               (unsigned long)(sum[on] * 800UL / (u32)have[on]));
}

static void status(void)
{
    EdInfo in;
    int i;

    for (i = 0; i < 2; i++) {
        win->typed = win->pause = 0;
        win->due = 1;
        start("the status line");
        (void)tui_win_class(win->win)->idle(win->win);
        tui_update();
        stop("the status line", 1);
        start("    ed_info in it");
        ed_info(win->v, &in);
        stop("    ed_info in it", 1);
        press(SK_LEFT);
    }
}

/* ---- the fields of the last line ----
 * Reading the clock costs as much as what is measured here, so each row is a
 * loop less the same loop without the call. The cursor goes back through
 * some paragraphs, and with `away` text at the top of the document is read
 * before, as the spelling and the list of pages do in idle time. */
#ifdef GUS_HOST
#define FIELD_TIMES 2000000L
#define FIELD_UNITS 1000000L
#define FIELD_UNIT "ns"
#else
#define FIELD_TIMES 60
#define FIELD_UNITS 8000L
#define FIELD_UNIT "cycles"
#endif

static u32 sunk;                /* or a compiler may leave calls out */

static void field_call(int what, EdView *v)
{
    EdInfo in;

    switch (what) {
    case 1:
        ed_info(v, &in);
        sunk += in.para + in.col;
        break;
    case 2:
        sunk += tx_para_index(v->t, v->cur);
        break;
    case 3:
        sunk += tx_para_attr(v->t, v->cur);
        break;
    case 4:
        sunk += ed_typing_attr(v);
        break;
    case 5:
        sunk += (u32)ed_row_at(v, v->cur);
        break;
    case 6:
        sunk += (u32)ed_col(v, ed_row_at(v, v->cur), v->cur);
        break;
    case 7:
        sunk += tx_para_start(v->t, v->cur);
        break;
    }
}

static u32 field_loop(int what, int away, u32 from)
{
    EdView *v = win->v;
    u32 t0;
    long i;

    ed_goto(v, from);
    tui_update();
    t0 = os_ticks();
    for (i = 0; i < FIELD_TIMES; i++) {
        ed_goto(v, from - (u32)(i % 60) * 7);
        if (away)
            sunk += tx_char(v->t, 0);
        field_call(what, v);
    }
    return os_ticks() - t0;
}

static void fields(void)
{
    static const char *const names[] = {
        "", "ed_info", "  tx_para_index", "  tx_para_attr",
        "  ed_typing_attr", "  ed_row_at", "  that and ed_col",
        "  tx_para_start (for the page)"
    };
    const TxStore *t = win->d->tx->text;
    const u32 from = tx_para_end(t, tx_len(t) / 2);
    u32 none, all;
    int away, i;

    for (away = 0; away < 2; away++) {
        printf(" the fields of the last line%s\n",
               away ? ", after other text was read" : "");
        none = field_loop(0, away, from);
        for (i = 1; i < (int)GUS_COUNT(names); i++) {
            all = field_loop(i, away, from);
            printf("  %-42s %9ld %s\n", names[i],
                   ((long)all - (long)none) * FIELD_UNITS / FIELD_TIMES,
                   FIELD_UNIT);
        }
    }
    ed_goto(win->v, from);
    tui_update();
    start("a cursor key");
    for (i = 0; i < 40; i++)
        press(SK_LEFT);
    stop("a cursor key", 40);
    start("a cursor key with its fields, and idle work");
    for (i = 0; i < 40; i++) {
        press(SK_LEFT);
        win->typed = win->pause = 0;
        (void)tui_win_class(win->win)->idle(win->win);
        tui_update();
    }
    stop("a cursor key with its fields, and idle work", 40);
    start("a cursor key with its fields alone");
    for (i = 0; i < 40; i++) {
        press(SK_LEFT);
        win->d->kind->status(win);
        tui_update();
    }
    stop("a cursor key with its fields alone", 40);
}

static void menu_shown(void)
{
    menu_ms = os_ticks() - since;
    menu_bytes = scr_bytes_out() - bytes;
    profile_end();
}

/* Until the menu is painted and waits for a key: see read_key(). The row is
 * the median of some openings with the bytes of the first, for the reason
 * given at type_in(): one opening may have a stall of the system in it, up to
 * 2.6 M cycles, and which one that is changes with every build. The first,
 * whose code comes from the disk, and the worst are shown below. */
#define MENUS 7
#define MENU_BUDGET 1200000UL
static void menus(void)
{
    u32 ms[MENUS], first_ms = 0, sent = 0, all = 0, over = 0;
    int i, k;

    for (i = 0; i < MENUS; i++) {
        menu_open = 2;
        start("open the File menu");
        tui_menu_bar('f');
        if (i == 0) {
            first_ms = menu_ms;
            sent = menu_bytes;
        }
        all += menu_ms;
        over += menu_ms * 8000UL > MENU_BUDGET;
        for (k = i; k > 0 && ms[k - 1] > menu_ms; k--)
            ms[k] = ms[k - 1];
        ms[k] = menu_ms;
    }
    printf("  %-42s %9lu cycles %5lu bytes\n", "open the File menu",
           (unsigned long)(ms[MENUS / 2] * 8000UL), (unsigned long)sent);
    printf("  %-42s %9lu cycles, worst batch %lu, %lu of %d over budget\n",
           "    mean", (unsigned long)(all * 8000UL / MENUS),
           (unsigned long)(ms[MENUS - 1] * 8000UL), (unsigned long)over,
           MENUS);
    printf("  %-42s %9lu cycles\n", "    the first time",
           (unsigned long)(first_ms * 8000UL));
    fflush(stdout);
}

static void pages(void)
{
    int fmt;
    WrOutput o;
    TxDoc *copy;

    slices("background page breaks", map_slice);
    start("copy the document");
    if (tx_doc_copy(&copy, win->d->tx, NULL) == GE_OK)
        tx_doc_free(copy);
    stop("copy the document", 1);
    printf("  %u pages\n", (unsigned)win->d->npages);
    for (fmt = WF_PS; fmt <= WF_PDF; fmt++) {
        memset(&o, 0, sizeof o);
        o.fmt = fmt;
        o.path = "out.prn";
        o.from = o.to = 2;
        start("start PostScript");
        if (wr_print_start(win->d, &o) != GE_OK)
            return;
        stop(fmt == WF_PS ? "start PostScript" : "start PDF", 1);
        start("all pages, one written");
        (void)app_print_wait();
        stop(fmt == WF_PS ? "all pages, one written" : "the same as PDF", 1);
    }
}

/* A document of one page through the whole of Write, first to last. */
static void one_page(void)
{
    static const char *const out[] = { "one.ps", "one.pdf" };
    WrDoc *d;
    WrOutput o;
    int i;

    if (make("one.gw", 2600) != GE_OK || app_open("one.gw") != GE_OK)
        return;
    d = wr_docs;
    for (i = 0; i < 2; i++) {
        memset(&o, 0, sizeof o);
        o.fmt = WF_PS + i;
        o.path = out[i];
        start(i ? "export one page as PDF" : "export one page as PostScript");
        if (wr_print_start(d, &o) != GE_OK)
            return;
        (void)app_print_wait();
        stop(i ? "export one page as PDF" : "export one page as PostScript",
             1);
    }
    cmd(CMD_WINDOW_CLOSE, NULL);
}

static TxFind prog;

static void find(void)
{
    if (make("big.gw", 250000UL) != GE_OK || app_open("big.gw") != GE_OK)
        return;
    win = wr_wins;
    start("find at the end of 250 KB");
    (void)cmd(CMD_EDIT_FIND, "needle");
    stop("find at the end of 250 KB", 1);
    start("    tx_find_next alone");
    if (tx_find_init(&prog, "needle", TXF_NOCASE) == GE_OK) {
        tx_find_start(&prog, 0);
        while (tx_find_next(&prog, win->d->tx->text, 8192) == GE_BUSY)
            ;
    }
    stop("    tx_find_next alone", 1);
    printf("  found at %lu of %lu\n", (unsigned long)ed_pos(win->v),
           (unsigned long)tx_len(win->d->tx->text));
}

/* Characters that a VT100 has not: it gets a letter like each, underlined. Two
 * kinds of paragraphs with 20 of them: in 4 lines, as in a language with accents,
 * and all in the one line that is typed in. */
#define MARKS 20
#define MARK_PARAS 12           /* of each kind */
static int make_marked(const char *path)
{
    static const char words[] =
        "The office suite keeps its documents in plain text files that any "
        "editor can read and that survive the program which wrote them. "
        "The office suite keeps its documents in plain text files that any "
        "editor can read and that survive the program which wrote them.";
    static const u8 marks[] = { 0xE9, 0xE8, 0xFC, 0xF1, 0xE7 };
    u8 text[sizeof words];
    TxDoc *tx;
    u32 pos = 0;
    int rc = tx_doc_new(&tx), i, k, x;

    for (i = 0; rc == GE_OK && i < 2 * MARK_PARAS; i++) {
        const int n = i < MARK_PARAS ? (int)sizeof words - 1 : 70;
        const int every = n / MARKS;

        memcpy(text, words, (u16)n);
        for (k = 0; k < MARKS; k++) {
            x = k * every + 1;
            text[x] = marks[k % (int)sizeof marks];
        }
        rc = tx_insert(tx->text, pos, text, (u16)n, 0);
        pos += (u32)n;
        if (rc == GE_OK)
            rc = tx_insert(tx->text, pos++, (const u8 *)"\n", 1, TXS_P);
    }
    if (rc == GE_OK)
        rc = wr_write_file(tx, path, WF_GW, 0);
    tx_doc_free(tx);
    return rc;
}

static void marked(void)
{
    if (make_marked("marks.gw") != GE_OK || app_open("marks.gw") != GE_OK)
        return;
    win = wr_wins;
    tui_update();
    if (wr_spell_marks_on())
        slices("spelling of the screen", spell_slice);
    type_in("type before 20 stand-ins in 4 lines", 0, 0, 10, 10);
    type_in("type before 20 stand-ins in a line", MARK_PARAS, 0, 10, 10);
}

/* A comment on every third paragraph, the ones typed in among them. */
static void comments(void)
{
    static u8 op[120];
    const TxStore *t = win->d->tx->text;
    u32 n = tx_para_count(t), i;
    TxComment c;

    memset(&c, 0, sizeof c);
    c.author = "Ann";
    c.text = "Is this still so? It was written a year ago.";
    for (i = tx_para_index(t, tx_len(t) / 2) % 3; i < n; i += 3) {
        c.id = tx_cmt_new_id(win->d->tx);
        c.from = tx_para_pos(t, i);
        c.to = tx_para_end(t, c.from);
        (void)doc_apply(win->d->doc, op, tx_op_cmt(op, sizeof op, &c), 0);
        c.from = tx_para_pos(t, i + 1);
        c.to = tx_para_end(t, c.from);
        c.id++;
        (void)doc_apply(win->d->doc, op, tx_op_cmt(op, sizeof op, &c), 0);
    }
    printf("%d comments:\n", tx_cmt_count(win->d->tx));
    ed_marks_changed(win->v, 0, tx_len(t));
    keys("inside of comments, with spelling marks");
}

/* ---- saving ---- */

/* Saves, and lets the program complete the file in its idle time. With
 * `every`, a key is due each so many ms; what it waits is the time from then
 * until it is on the screen, with the slice that was running. */
static void save_once(const char *title, u32 every)
{
    u32 t0, t, due, saved, most = 0, over = 0, n = 0, wait = 0, all = 0, k = 0;
    u32 own = 0;

    printf(" %s\n", title);
    press('x');
    os_sleep(100);
    start("Saved");
    cmd(CMD_FILE_SAVE, NULL);
    stop("\"Saved\" is shown", 1);
    saved = os_ticks();
    due = saved + every;
    while (doc_saving(win->d->doc) && os_ticks() - saved < 90000UL) {
        t0 = os_ticks();
        if (every != 0 && (i32)(t0 - due) >= 0) {
            profile("a key while saving");
            press((u16)('a' + k % 26));
            profile_end();
            t = os_ticks() - due;
            own += os_ticks() - t0;
            wait = GUS_MAX(wait, t);
            all += t;
            k++;
            due = GUS_MAX(due + every, os_ticks());
            continue;
        }
        tui_step(0);
        t = os_ticks() - t0;
        most = GUS_MAX(most, t);
        over += t > 20;
        n += t > 1;
    }
    printf("  the file is complete after %lu ms: %lu slices, longest %lu "
           "cycles, %lu over 20 ms\n", (unsigned long)(os_ticks() - saved),
           (unsigned long)n, (unsigned long)(most * 8000UL),
           (unsigned long)over);
    if (k)
        printf("  %lu keys typed meanwhile: wait %lu cycles at most, %lu on "
               "average, %lu of it the key's own work\n", (unsigned long)k,
               (unsigned long)(wait * 8000UL),
               (unsigned long)(all * 8000UL / k),
               (unsigned long)(own * 8000UL / k));
    printf("  status %d\n", doc_save_error(win->d->doc));
    fflush(stdout);
}

/* The recovery snapshot after 1,000 unsaved operations. */
static void snapshot(void)
{
    static u8 op[20];
    Doc *d = win->d->doc;
    u16 n = tx_op_insert(op, sizeof op, 5, (const u8 *)"s", 1, 0);
    int i;

    for (i = 0; i < 1001; i++)
        (void)doc_apply(d, op, n, DOC_JOIN);
    (void)doc_flush(d);
    tui_update();
    idle_for("the recovery snapshot, longest slice", 12000);
}

static void saving(void)
{
    u32 t;

    idle_for("before: everything else in idle time", 20000);
    save_once("Save, then a pause", 0);
    save_once("Save, then a key every 200 ms", 200);
    save_once("Save, then a key every 2 s", 2000);
    snapshot();
    press('x');
    cmd(CMD_FILE_SAVE, NULL);
    start("save and close");
    cmd(CMD_WINDOW_CLOSE, NULL);
    t = os_ticks() - since;
    printf("  save and close at once %lu cycles\n",
           (unsigned long)(t * 8000UL));
}

/* ---- suggestions ---- */

#define SUGGESTED 500

static int bare(void *ctx, const u8 *op, u16 n)
{
    return n ? tx_op_apply((TxDoc *)ctx, op, n) : GE_TOOBIG;
}

/* The same document with 500 suggestions of two authors spread over it:
 * insertions, deletions and formats in turn. */
static int make_suggested(const char *from, const char *path)
{
    static u8 op[200];
    TxDoc *tx;
    TxSug s;
    u32 pos, end;
    int i, rc = wr_read_file(&tx, from, WF_GW, 0);

    if (rc != GE_OK)
        return rc;
    memset(&s, 0, sizeof s);
    s.d = tx;
    s.emit = bare;
    s.ctx = tx;
    for (i = 0; i < SUGGESTED && rc == GE_OK; i++) {
        pos = tx_len(tx->text) / SUGGESTED * (u32)i + 30;
        s.author = i & 4 ? "Bob" : "Ann";
        s.time = 1767000000UL + (u32)i * 1000;
        if (i % 3 == 0)
            rc = bare(tx, op, tx_sug_claim(&s, op, tx_op_insert(op, 200, pos,
                      (const u8 *)"put in ", 7, TXA_SUG_INS), 200, pos, 7));
        else if (i % 3 == 1)
            rc = tx_sug_delete(&s, pos, pos + 8, &end);
        else
            rc = tx_sug_format(&s, pos, pos + 8, TXA_BOLD, TXA_BOLD, 0);
    }
    printf("%d suggestions: %d\n", tx_sug_count(tx), rc);
    if (rc == GE_OK)
        rc = wr_write_file(tx, path, WF_GW, 0);
    tx_doc_free(tx);
    return rc;
}

static u32 longest, last_at;

static int count_slice(u16 permille)
{
    u32 now = os_ticks();

    longest = GUS_MAX(longest, now - last_at);
    (void)tui_progress_update(permille);
    last_at = os_ticks();
    return GE_OK;
}

static void suggestions(void)
{
    TxComment c;
    u16 n;
    int i;

    keys("among 500 suggestions, the mode off");
    cmd(CMD_SUG_MODE, NULL);
    keys("in suggest mode");
    (void)doc_save(win->d->doc);
    ed_goto(win->v, tx_len(win->d->tx->text) / 2);
    tui_update();
    for (i = 0; i < 2; i++) {
        (void)ed_review_step(win->v, 0);
        tui_update();
        start(i ? "reject one" : "accept one");
        (void)cmd(i ? CMD_SUG_REJECT : CMD_SUG_ACCEPT, NULL);
        stop(i ? "reject one" : "accept one", 1);
    }
    start("go to the next one");
    (void)ed_review_step(win->v, 0);
    tui_update();
    stop("go to the next one", 1);
    for (i = 0; i < 10; i++)
        press(SK_DEL);
    start("Del, which marks a character");
    for (i = 0; i < 10; i++)
        press(SK_DEL);
    stop("Del, which marks a character", 10);
    (void)tx_cmt_get(win->d->tx, 0, &c);
    tui_progress_begin("Bench", "Accepting ...");
    start("accept all");
    last_at = since;
    i = ed_settle_all(win->v, NULL, 0, 1, count_slice, &n);
    stop("accept all", 1);
    tui_progress_end();
    printf("  %u accepted (%d), longest slice %lu cycles\n", (unsigned)n, i,
           (unsigned long)(longest * 8000UL));
    start("undo that");
    (void)cmd(CMD_EDIT_UNDO, NULL);
    stop("undo that", 1);
}

/* The session writes its list of recent documents when it has nothing else
 * to do (appmain.c). */
static int recent_idle(void *ctx)
{
    (void)ctx;
    app_recent_flush();
    return 0;
}

/* b_write: everything. b_write start: only opening the document, in a session
 * that has just started, whose memory is not resident yet, and closing one.
 * b_write quick: the same with resident memory. b_write notes: typing in a
 * text with comments. b_write suggest: opening one with 500 suggestions,
 * typing there, accepting; b_write suggest quick: only opening it.
 * b_write save: saving, the recovery snapshot, and typing meanwhile.
 * b_write fields: only what the fields of the last line cost.
 * b_write stats: typing without and with the usage statistics. */
int main(int argc, char **argv)
{
    ScrCaps caps;
    int warm = argc < 2 || strcmp(argv[1], "start") != 0;
    int notes = argc > 1 && strcmp(argv[1], "notes") == 0;
    int sugg = argc > 1 && strcmp(argv[1], "suggest") == 0;
    int save = argc > 1 && strcmp(argv[1], "save") == 0;
    int place = argc > 1 && strcmp(argv[1], "fields") == 0;
    int stats = argc > 1 && strcmp(argv[1], "stats") == 0;
    int only = (argc > 1 && !notes && !sugg && !save && !place && !stats) ||
        argc > 2;

    os_init(argc, argv);
    if (mem_init(2500000UL, 1000000UL, 0) != GE_OK)
        return 1;
    while (warm && mem_warm())
        ;
    scr_tty_caps("vt100", &caps);
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    drv = scr_drv_tty;
    drv.read = read_key;
    if (tui_init(&drv) != GE_OK)
        return 1;
    app_apply_look();
    if (app_module_use(&write_module) != GE_OK)
        return 1;
    tui_idle_add(recent_idle, NULL);
    printf("Write, a document of 100 KB:\n");
    if (make("doc.gw", 100000UL) != GE_OK)
        return 1;
    if (sugg && make_suggested("doc.gw", "sugg.gw") != GE_OK)
        return 1;
    open_doc(sugg ? "sugg.gw" : "doc.gw", warm);
    if (win == NULL)
        return 1;
    if (save) {
        saving();
        tui_shutdown();
        mem_shutdown();
        return 0;
    }
    if (place) {
        /* Or a slice of spelling would be counted into one of the rows. Without
         * a dictionary the command would ask for a key. */
        if (wr_spell_marks_on())
            cmd(CMD_VIEW_SPELLING, NULL);
        status();
        fields();
        tui_shutdown();
        mem_shutdown();
        return 0;
    }
    if (stats) {
        cmd(CMD_VIEW_SPELLING, NULL);
        counting();
        tui_shutdown();
        mem_shutdown();
        return 0;
    }
    if (only) {
        if (warm)
            (void)doc_save(win->d->doc);
        cmd(CMD_WINDOW_CLOSE, NULL);
        close_unchanged("doc.gw");
        tui_shutdown();
        mem_shutdown();
        return 0;
    }
    slices("spelling of the screen", spell_slice);
    if (notes || sugg) {
        if (notes)
            comments();
        else
            suggestions();
        tui_shutdown();
        mem_shutdown();
        return 0;
    }
    keys("with spelling marks");
    cmd(CMD_VIEW_SPELLING, NULL);
    keys("without");
    status();
    fields();
    menus();
    pages();
    one_page();
    find();
    cmd(CMD_VIEW_SPELLING, NULL);       /* as it is for a user */
    marked();
    tui_shutdown();
    mem_shutdown();
    return 0;
}
