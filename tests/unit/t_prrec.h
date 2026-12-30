/* t_prrec.h -- a print driver that records all calls, and paragraphs to print
 * with it: for the tests of the layout engine. */
#ifndef T_PRREC_H
#define T_PRREC_H

#include "gtest.h"
#include "t_prsrc.h"
#include "gusmem.h"

#define MAX_EV 900
#define TEXT_CAP 14000U

typedef struct Ev {
    PrLen x, y, x1, y1;         /* text: x1 is the end of the text */
    PrLen size;
    u16 at, len;                /* text */
    u8 page, font, rule;
} Ev;

static Ev ev[MAX_EV];
static u8 store[TEXT_CAP];
static u16 nev, nstore, cur_page, ended_pages;
static int docs_begun, docs_ended;

static int r_begin(PrOut *o)
{
    docs_begun++;
    nev = nstore = 0;
    return GE_OK;
}

static int r_page(PrOut *o, u16 number)
{
    cur_page = number;
    return GE_OK;
}

static int r_text(PrOut *o, PrLen x, PrLen y, int font, PrLen size,
                  const u8 *s, u16 n)
{
    Ev *e = &ev[nev];

    if (nev >= MAX_EV || nstore + n >= TEXT_CAP)
        return GE_TOOBIG;
    nev++;
    memset(e, 0, sizeof *e);
    e->x = x;
    e->y = y;
    e->x1 = x + pr_text_width(font, size, s, n);
    e->font = (u8)font;
    e->size = size;
    e->page = (u8)cur_page;
    e->at = nstore;
    e->len = n;
    memcpy(store + nstore, s, n);
    nstore = (u16)(nstore + n);
    store[nstore++] = 0;
    return GE_OK;
}

static int r_rule(PrOut *o, PrLen x0, PrLen y0, PrLen x1, PrLen y1, PrLen w)
{
    Ev *e = &ev[nev];

    if (nev >= MAX_EV)
        return GE_TOOBIG;
    nev++;
    memset(e, 0, sizeof *e);
    e->rule = 1;
    e->x = x0;
    e->y = y0;
    e->x1 = x1;
    e->y1 = y1;
    e->size = w;
    e->page = (u8)cur_page;
    return GE_OK;
}

static int r_end_page(PrOut *o)
{
    ended_pages++;
    return GE_OK;
}

static int r_end(PrOut *o, u16 pages)
{
    docs_ended++;
    return GE_OK;
}

static const PrDriver rec_drv = {
    "rec", 0, r_begin, r_page, r_text, r_rule, r_end_page, r_end, NULL
};
static const PrDriver rec_fixed = {
    "recf", 1, r_begin, r_page, r_text, r_rule, r_end_page, r_end, NULL
};

static TPara para[40];
static u16 npara;
static PrPage page;
static u16 pages;
static u32 peak;

/* A page with a body of 300 x 120 points (10 lines of 12) at (50, 40). */
static void setup(void)
{
    npara = 0;
    pr_page_default(&page, "a4");
    page.width = PR_PT(400);
    page.height = PR_PT(200);
    page.top = page.bottom = PR_PT(40);
    page.left = page.right = PR_PT(50);
    page.footer[1][0] = 0;
}

static PrPara *add(const char *text, u16 rep)
{
    return &ts_para(&para[npara++], text, rep)->p;
}

static int run_with(const PrDriver *drv, int flags, u16 step)
{
    PrSource src;
    TSrc ts;
    PrJob *j;
    u32 used = mem_used();
    int err;

    docs_begun = docs_ended = 0;
    ended_pages = pages = 0;
    mem_peak_reset();
    ts_init(&src, &ts, para, npara);
    err = pr_job_begin(&j, &src, &page, drv, NULL, NULL, flags);
    if (err != GE_OK) {
        CHECK_EQ(mem_used(), used);
        return err;
    }
    while ((err = pr_job_step(j, step)) == GE_BUSY)
        CHECK_EQ(mem_locks(), 0);
    pages = pr_job_pages(j);
    pr_job_end(j);
    if (mem_peak() - used > peak)
        peak = mem_peak() - used;
    CHECK_EQ(mem_used(), used);
    CHECK_EQ(mem_locks(), 0);
    return err;
}

static int run(void)
{
    return run_with(&rec_drv, 0, 100);
}

static const char *txt(u16 i)
{
    return i < nev && !ev[i].rule ? (const char *)store + ev[i].at : "(none)";
}

/* Event of the first text that starts with s, or MAX_EV. */
static u16 find(const char *s)
{
    u16 i;

    for (i = 0; i < nev; i++)
        if (!ev[i].rule && strncmp(txt(i), s, strlen(s)) == 0)
            return i;
    printf("not found: %s\n", s);
    CHECK(0);
    return 0;
}

static u16 page_of(const char *s)
{
    return ev[find(s)].page;
}

#endif
