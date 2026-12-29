/* b_print.c -- time to lay out and print one page of body text: 45 lines of
 * Times 11/13, justified, 453 points wide. The output goes to memory.
 *
 * Usage: b_print [pages [layout|ps|pdf|pcl|text]]      (default 5 pages, all)
 * Prints microseconds and cycles (8 MHz) per page: layout alone (the page
 * map), PostScript, PDF and line printer.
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

typedef struct Src {
    u16 paras, para, run;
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
    s->para++;
    s->run = 0;
    memset(p, 0, sizeof *p);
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

static void measure(const char *name, const PrDriver *drv, u16 want)
{
    static u8 buf[8192];
    PrSource src;
    PrPage page;
    PrJob *j;
    IoWr w;
    Src s;
    u32 t, us, bytes = 0;
    u16 pages, lines = 0;
    int err;

    if (only != NULL && strcmp(only, name) != 0)
        return;
    s.paras = (u16)(want * PARAS_PER_PAGE);
    src.ctx = &s;
    src.rewind = s_rewind;
    src.next_para = s_para;
    src.next_run = s_run;
    pr_page_default(&page, "a4");
    page.bottom = page.height - page.top - LINES_PER_PAGE * PR_PT(13);
    io_wr_mem(&w, buf, sizeof buf);
    t = os_ticks();
    if (drv != NULL)
        err = pr_job_begin(&j, &src, &page, drv, &w, NULL, 0);
    else
        err = pr_map_begin(&j, &src, &page, on_line, &lines);
    while (err == GE_OK && (err = pr_job_step(j, 10)) == GE_BUSY) {
        bytes += w.len;
        w.len = 0;
        err = GE_OK;
    }
    t = os_ticks() - t;
    pages = j != NULL ? pr_job_pages(j) : 0;
    pr_job_end(j);
    if (err != GE_OK || pages == 0) {
        printf("%s: error %d\n", name, err);
        return;
    }
    us = t * 1000 / pages;
    printf("%-8s %3u pages %3u lines %6lu bytes/page %8lu us %10lu cycles "
           "per page\n", name, (unsigned)pages, (unsigned)lines,
           (unsigned long)(bytes / pages), (unsigned long)us,
           (unsigned long)(us * 8));
}

int main(int argc, char **argv)
{
    i32 want = 5;

    os_init(argc, argv);
    if (argc > 1)
        gus_atoi(argv[1], &want);
    if (argc > 2)
        only = argv[2];
    if (mem_init(100000UL, 60000UL, 256) != GE_OK)
        return 1;
    measure("layout", NULL, (u16)want);
    measure("ps", &pr_drv_ps, (u16)want);
    measure("pdf", &pr_drv_pdf, (u16)want);
    measure("pcl", &pr_drv_pcl, (u16)want);
    measure("text", &pr_drv_text, (u16)want);
    mem_shutdown();
    return 0;
}
