/* b_print.c -- time to lay out and print one page of body text: 45 lines of
 * Times 11/13, justified, 453 points wide. The output goes to memory.
 *
 * Usage: b_print [pages [name]]        (default 5 pages, all lines of the list)
 * Prints cycles (8 MHz) per page and of the longest step of one line: layout
 * alone (the page map), and each driver; then with one more thing at a time:
 * compression, kerning, two columns, hyphenation in them, columns made even;
 * and all of it (the lines of two columns are shorter: more of them).
 */
#include "gusprint.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include <stdio.h>
#include <string.h>

#define LINES_PER_PAGE 45
#define PARAS_PER_PAGE 5

static const char *const text[] = {
    "The first draft of the plan was read by everybody in the group, and ",
    "the comments that came back were short but useful. Most of them asked ",
    "for a table of the costs, a clearer account of who does what, and for ",
    "dates that can be kept. ",
    "It was agreed that the work should start with the parts that carry the ",
    "largest risk, so that a wrong guess is found while there is still time ",
    "to choose another way. ",
    "A page of this kind holds some six hundred words, which is close to ",
    "what an ordinary letter or report has on it. "
};

#define KERN 1
#define HYPHEN 2
#define COLS 4
#define EVEN 8
#define ZIP 16

typedef struct Src {
    u16 paras, para, run;
    u8 cols;                    /* a section is still to come */
    PrSection sect;
} Src;

static int s_rewind(void *ctx)
{
    ((Src *)ctx)->para = 0;
    return GE_OK;
}

static int s_para(void *ctx, PrPara *p)
{
    Src *s = (Src *)ctx;

    if (s->para >= s->paras)
        return GE_EOF;
    s->run = 0;
    memset(p, 0, sizeof *p);
    if (s->para == 0 && s->cols) {
        s->cols = 0;
        p->kind = PR_PARA_SECTION;
        p->section = &s->sect;
        return GE_OK;
    }
    s->para++;
    p->font = PR_TIMES;
    p->size = PR_PT(11);
    p->leading = PR_PT(13);
    p->align = PR_ALIGN_JUSTIFY;
    p->widow_ctl = 1;
    return GE_OK;
}

/* A paragraph has 16 runs, which fill 9 lines. */
static int s_run(void *ctx, PrRun *r)
{
    Src *s = (Src *)ctx;

    if (s->run == 16)
        return GE_EOF;
    r->text = (const u8 *)text[s->run % GUS_COUNT(text)];
    r->len = (u16)strlen((const char *)r->text);
    r->flags = 0;
    s->run++;
    return GE_OK;
}

static int on_line(void *ctx, u16 page, u32 para, u32 off)
{
    ++*(u16 *)ctx;
    return 0;
}

static const char *only;        /* the one to measure, or NULL */

static u32 sum_bytes;

/* Prints it once and returns the pages. max: the longest step of one line, in
 * milliseconds, after the first page, on which memory is touched for the first
 * time; NULL: larger steps, and no time is lost with measuring. */
static u16 run(const PrDriver *drv, u16 want, int with, u32 *max)
{
    static u8 buf[8192];
    PrSource src;
    PrPage page;
    PrJob *j;
    IoWr w;
    Src s;
    u32 t = 0;
    u16 pages, lines = 0;
    int err;

    s.paras = (u16)(want * PARAS_PER_PAGE);
    src.ctx = &s;
    src.rewind = s_rewind;
    src.next_para = s_para;
    src.next_run = s_run;
    memset(&s.sect, 0, sizeof s.sect);
    s.cols = (with & (COLS | EVEN)) != 0;
    s.sect.cols = 2;
    s.sect.balance = (with & EVEN) != 0;
    pr_page_default(&page, "a4");
    page.type = (u8)((with & KERN ? PR_TYPE_KERN : 0) |
                     (with & HYPHEN ? PR_TYPE_HYPHEN : 0));
    pr_compress = (with & ZIP) != 0;
    page.bottom = page.height - page.top - LINES_PER_PAGE * PR_PT(13);
    io_wr_mem(&w, buf, sizeof buf);
    sum_bytes = 0;
    if (drv != NULL)
        err = pr_job_begin(&j, &src, &page, drv, &w, NULL, 0);
    else
        err = pr_map_begin(&j, &src, &page, on_line, &lines);
    while (err == GE_OK) {
        if (max != NULL)
            t = os_ticks();
        err = pr_job_step(j, (u16)(max != NULL ? 1 : 10));
        if (max != NULL) {
            t = os_ticks() - t;
            if (pr_job_pages(j) > 0)
                *max = GUS_MAX(*max, t);
        }
        sum_bytes += w.len;
        w.len = 0;
        if (err != GE_BUSY)
            break;
        err = GE_OK;
    }
    pages = j != NULL ? pr_job_pages(j) : 0;
    pr_job_end(j);
    if (err != GE_OK)
        printf("error %d\n", err);
    return pages;
}

static void measure(const char *name, const PrDriver *drv, u16 want, int with)
{
    u32 t, longest = 0;
    u16 pages;

    if (only != NULL && strcmp(only, name) != 0)
        return;
    t = os_ticks();
    pages = run(drv, want, with, NULL);
    t = os_ticks() - t;
    if (pages == 0)
        return;
    printf("%-10s %3u pages %6lu bytes, %9lu cycles a page", name,
           (unsigned)pages, (unsigned long)(sum_bytes / pages),
           (unsigned long)(t * 8000 / pages));
    run(drv, 3, with, &longest);
    printf("; longest step %4lu 000\n", (unsigned long)(longest * 8));
}

int main(int argc, char **argv)
{
    i32 want = 5;

    os_init(argc, argv);
    if (argc > 1)
        gus_atoi(argv[1], &want);
    if (argc > 2)
        only = argv[2];
    if (mem_init(140000UL, 60000UL, 256) != GE_OK)
        return 1;
    measure("layout", NULL, (u16)want, 0);
    measure("ps", &pr_drv_ps, (u16)want, 0);
    measure("pdf", &pr_drv_pdf, (u16)want, 0);
    measure("pcl", &pr_drv_pcl, (u16)want, 0);
    measure("text", &pr_drv_text, (u16)want, 0);
    measure("fx", &pr_drv_fx, (u16)want, 0);
    measure("lq", &pr_drv_lq, (u16)want, 0);
    measure("pdf-zip", &pr_drv_pdf, (u16)want, ZIP);
    measure("lay-kern", NULL, (u16)want, KERN);
    measure("lay-cols", NULL, (u16)want, COLS);
    measure("lay-hyph", NULL, (u16)want, COLS | HYPHEN);
    measure("ps-kern", &pr_drv_ps, (u16)want, KERN);
    measure("pcl-kern", &pr_drv_pcl, (u16)want, KERN);
    measure("ps-cols", &pr_drv_ps, (u16)want, COLS);
    measure("ps-hyph", &pr_drv_ps, (u16)want, COLS | HYPHEN);
    measure("ps-even", &pr_drv_ps, (u16)want, EVEN);
    measure("ps-all", &pr_drv_ps, (u16)want, COLS | KERN | HYPHEN);
    measure("pcl-all", &pr_drv_pcl, (u16)want, COLS | KERN | HYPHEN);
    measure("pdf-all", &pr_drv_pdf, (u16)want, COLS | KERN | HYPHEN | ZIP);
    mem_shutdown();
    return 0;
}
