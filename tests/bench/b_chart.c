/* b_chart.c -- cost of charts on the CMMC-68 (8 cycles per microsecond):
 * three series of twelve points in a window of Calc, on a slide, on paper.
 *
 *     make build/cmmc/bench/b_chart, then run it with tools/rig/simrun.py in
 *     a directory that can be written, with GUSLIB and a HOME of its own.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusscr.h"
#include "scr_int.h"
#include "app_int.h"
#include "ca_ui.h"
#include "ca_chart.h"
#include "gusshow.h"
#include "gusres.h"
#include <stdio.h>
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &calc_module, &last_module };

static void sink(const u8 *bytes, u16 n)
{
    (void)bytes;
    (void)n;
}

static void show(const char *what, u32 ms, u32 limit)
{
    const unsigned long c = (unsigned long)ms * 8000UL;

    printf("  %-44s %9lu cycles%s\n", what, c,
           limit && c > limit ? "  OVER" : "");
    fflush(stdout);
}

static int cmd(u16 c, const char *arg)
{
    TuiArg a;

    memset(&a, 0, sizeof a);
    a.str = arg;
    return tui_cmd(c, &a);
}

/* The idle work until all is on the screen. The longest slice, with one look
 * at the clock in each as in tui_run, goes to *slice, the longest one that
 * also painted to *paint. */
static void settle(u32 *slice, u32 *paint)
{
    TuiWin *w;
    u32 bytes;
    u32 t = os_ticks(), now;
    int more, drawn;

    *slice = *paint = 0;
    do {
        more = ca_idle(NULL);
        bytes = scr_bytes_out();
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            more |= tui_win_class(w)->idle(w);
        tui_update();
        drawn = scr_bytes_out() != bytes;
        now = os_ticks();
        if (drawn)
            *paint = GUS_MAX(*paint, now - t);
        else
            *slice = GUS_MAX(*slice, now - t);
        t = now;
    } while (more);
}

static void put(CaEdit *e, u16 row, u16 col, const char *text)
{
    FmCell at;

    at.sheet = 0;
    at.row = row;
    at.col = (u8)col;
    if (ca_type(e, &at, text, NULL) != GE_OK)
        printf("  bad entry %s\n", text);
}

/* Titles, then twelve rows: a month and three numbers with a formula. */
static void fill(Doc *doc)
{
    char s[24];
    CaEdit e;
    u16 r, c;

    ca_begin(&e, doc);
    put(&e, 0, 1, "North");
    put(&e, 0, 2, "South");
    put(&e, 0, 3, "East");
    for (r = 1; r <= 12; r++) {
        gus_fmt(s, sizeof s, "M%u", (unsigned)r);
        put(&e, r, 0, s);
        for (c = 1; c <= 2; c++) {
            gus_fmt(s, sizeof s, "%u.%u", 40U + (r * 37U + c * 53U) % 97U,
                    (unsigned)r % 10);
            put(&e, r, c, s);
        }
        gus_fmt(s, sizeof s, "=B%u*0.7", (unsigned)r + 1);
        put(&e, r, 3, s);
    }
    if (ca_end(&e) != GE_OK)
        printf("  cells not entered\n");
}

static void more_cells(Doc *doc)
{
    CaEdit e;
    u16 r, c;

    ca_begin(&e, doc);
    for (r = 0; r < 100; r++)
        for (c = 10; c < 20; c++)
            put(&e, r, c, "1.5");
    if (ca_end(&e) != GE_OK)
        printf("  cells not entered\n");
}

static void window(const char *kind)
{
    static char what[80];
    u32 t, slice, paint;
    CaEdit e;
    static char value[] = "77";

    t = os_ticks();
    /* a range in kind counts more */
    gus_fmt(what, sizeof what, "range=%s kind=%s",
            strcmp(kind, "scatter") == 0 ? "B1:D13" : "A1:D13", kind);
    if (cmd(CMD_CALC_CHART_NEW, what) != GE_OK)
        printf("  no chart\n");
    settle(&slice, &paint);
    gus_fmt(what, sizeof what, "%s: new, until it is shown", kind);
    show(what, os_ticks() - t, 2400000UL);
    show("    longest slice", slice, 160000UL);

    value[1] ^= 1;
    ca_begin(&e, ca_docs->doc);
    put(&e, 5, 1, value);
    (void)ca_end(&e);
    t = os_ticks();
    settle(&slice, &paint);
    show("    after a change of a cell, in all", os_ticks() - t, 2400000UL);
    show("    longest slice", slice, 160000UL);
    show("    longest slice that paints", paint, 0);
    t = os_ticks();
    tui_win_invalidate(tui_win_active(), 0, 0, 0, 0);
    tui_update();
    show("    painted again", os_ticks() - t, 0);
}

static void page(u16 no, const char *kind, int fmt, const char *name)
{
    static u8 buf[4096];
    static char what[60];
    CaPages *p = mem_palloc(sizeof *p);
    IoWr w;
    const OsFile f = os_open("/dev/null", OS_WR);
    u32 t = os_ticks();
    int rc;

    if (f < 0)
        return;
    io_wr_file(&w, f, buf, sizeof buf);
    rc = ca_pages_begin(p, ca_docs->b, 0, NULL, "2026-01-02",
                        ca_driver(fmt)->fixed_pitch);
    if (rc == GE_OK) {
        ca_pages_chart(p, no);
        rc = pr_print(&p->src, &p->page, ca_driver(fmt), &w, NULL,
                      ca_pages_flags(p), NULL);
    }
    os_close(f);
    ca_pages_end(p);
    mem_pfree(p);
    gus_fmt(what, sizeof what, "%s: a page of %s (%d)", kind, name, rc);
    show(what, os_ticks() - t, 16000000UL);
}

static void slide(const char *kind)
{
    static u8 ch[74 * 16], look[74 * 16];
    static char args[400], what[60];
    ShCanvas c;
    ShObject ob;
    u32 t;
    int rc;

    gus_fmt(args, sizeof args, "kind=%s names=\"North;South;East\" "
            "labels=\"Jan;Feb;Mar;Apr;May;Jun;Jul;Aug;Sep;Oct;Nov;Dec\" "
            "v1=40;52;61;70.5;88;93;101;99;85;72;55;43 "
            "v2=20;32;41;50;68;73.5;81;79;65;52;35;23 "
            "v3=30;42;51;60;78;83;91;89;75;62;45.5;33", kind);
    memset(&c, 0, sizeof c);
    c.cols = 74;
    c.rows = 16;
    c.ch = ch;
    c.look = look;
    ob.args = args;
    ob.deck = "";
    t = os_ticks();
    rc = ca_show_type.cells(&ob, &c, 0, 0, 74, 16);
    gus_fmt(what, sizeof what, "%s: on a slide (%d)", kind, rc);
    show(what, os_ticks() - t, 2400000UL);
}

int main(int argc, char **argv)
{
    static const char *const kinds[] = { "bar", "line", "scatter", "pie" };
    ScrCaps caps;
    u32 slice, paint;
    u16 i;

    os_init(argc, argv);
    if (mem_init(2500000UL, 1000000UL, 0) != GE_OK)
        return 1;
    while (mem_warm())
        ;
    scr_tty_caps("vt100", &caps);
    caps.cols = 80;
    caps.rows = 24;
    caps.baud = 19200;
    scr_tty_redirect(sink, NULL, &caps);
    if (tui_init(&scr_drv_tty) != GE_OK)
        return 1;
    app_apply_look();
    if (app_module_use(&calc_module) != GE_OK || app_new("calc") != GE_OK)
        return 1;
    fill(ca_docs->doc);
    settle(&slice, &paint);
    for (i = 0; i < GUS_COUNT(kinds); i++) {
        window(kinds[i]);
        (void)tui_win_close(tui_win_active());
    }
    /* the same on a sheet with 1,000 cells more, whole columns */
    more_cells(ca_docs->doc);
    settle(&slice, &paint);
    window("bar range=A1:D8192");
    (void)tui_win_close(tui_win_active());
    for (i = 0; i < GUS_COUNT(kinds); i++) {
        page((u16)(i + 1), kinds[i], CF_PS, "PostScript");
        page((u16)(i + 1), kinds[i], CF_PCL, "PCL");
        page((u16)(i + 1), kinds[i], CF_PDF, "PDF");
        page((u16)(i + 1), kinds[i], CF_TEXT, "text");
    }
    for (i = 0; i < GUS_COUNT(kinds); i++)
        slide(kinds[i]);
    tui_shutdown();
    return 0;
}
