/* parts.c -- a document with everything that Phase 2 has added to the print
 * core, for tests/print/parts.sh: sections with one to three columns, footnotes
 * in them, tables over a page break, a picture, links, an outline, kerning and
 * hyphenation.
 *
 * Usage: parts ps|pdf|pcl|text|fx|lq PICTURE.eps [plain] > file
 * plain: without compression, kerning and hyphenation. The number of pages goes
 * to standard error. */
#include "gusprint.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "t_prsrc.h"
#include <stdio.h>

static TPara para[80];
static u16 npara;
static PrSection sect[8];
static PrPage wide;
static u16 nsect;

static PrPara *add(const char *text, u16 rep)
{
    PrPara *p = &ts_para(&para[npara++], text, rep)->p;

    p->space_after = PR_PT(6);
    p->widow_ctl = PR_WIDOW_ALL;
    return p;
}

static void heading(const char *text, int level, u16 dest)
{
    PrPara *p = add(text, 1);

    p->font = PR_HELV + PR_F_BOLD;
    p->size = level == 1 ? PR_PT(16) : PR_PT(12);
    p->leading = p->size + PR_PT(3);
    p->space_before = PR_PT(10);
    p->keep_next = 1;
    p->outline = (u8)level;
    p->dest = dest;
}

static PrSection *section(int cols, int start)
{
    PrPara *p = add(NULL, 0);
    PrSection *s = &sect[nsect++];

    p->kind = PR_PARA_SECTION;
    p->section = s;
    s->cols = (u8)cols;
    s->start = (u8)start;
    return s;
}

static void body(const char *text, u16 rep)
{
    add(text, rep)->align = PR_ALIGN_JUSTIFY;
}

static void row(const char *text, int header, int split)
{
    PrPara *p = add(text, 1);

    p->kind = PR_PARA_ROW;
    p->ncols = 3;
    p->rules = 7;
    p->space_before = p->space_after = PR_PT(2);
    p->header_row = (u8)header;
    p->row_split = (u8)split;
    p->col_part[1] = 3;
    p->col_width[2] = PR_PT(60);
    p->cell_align[2] = 1 + PR_ALIGN_RIGHT;
}

static void link_to(const char *text, u16 dest)
{
    add(text, 1)->space_after = 0;
    para[npara - 1].link = dest;
}

static const char filler[] =
    "The considerations regarding typographical characteristics necessitate "
    "comprehensive investigations of hyphenation, particularly within narrow "
    "columns. |b:Wolves| and |i:Tory Voters| want kerning. ";

static void document(PrPage *page, const char *picture, int plain)
{
    PrPara *p;
    u16 i;

    pr_page_parse(page, plain ? "a4 margins=20mm"
                              : "a4 margins=20mm kern hyphen");
    strcpy(page->title, "Parts (print core)");
    strcpy(page->date, "2026-12-29");
    strcpy(page->header[0], "&t");
    strcpy(page->header[2], "&d");
    strcpy(page->footer[1], "Page &p of &P");

    heading("AWAY WITH Two Columns", 1, 1);
    link_to("Columns, page |f:page:1", 1);
    link_to("A table, page |f:page:2", 2);
    link_to("A picture, page |f:page:3", 3);
    link_to("Three columns, page |f:page:4", 4);

    section(2, PR_SEC_HERE);
    sect[0].balance = 1;
    sect[0].line = 300;
    body(filler, 5);
    body("Here a footnote|n:Alpha note at the foot of its column.| is called. "
         "The considerations go on for a while, with another one"
         "|n:Beta note after it.| at the end.", 1);
    heading("Balance", 2, 5);
    body(filler, 4);

    section(1, PR_SEC_HERE);
    heading("One Column Again", 2, 6);
    body(filler, 6);
    heading("The Table", 1, 2);
    row("Item\tDescription\tAmount", 1, 0);
    for (i = 0; i < 24; i++)
        row("Paper\tEighty grams per square metre, white, in boxes of five "
            "reams each, for the |u:line printer| in the hall\t12.50", 0,
            i % 2);
    p = add("After the table.", 1);
    p->space_before = PR_PT(6);

    wide = *page;
    wide.landscape = 1;
    wide.width = page->height;
    wide.height = page->width;
    wide.title[0] = wide.date[0] = 0;
    strcpy(wide.footer[1], "Sideways &p of &P");
    section(1, PR_SEC_ODD)->page = &wide;
    heading("The Picture", 1, 3);
    p = add(NULL, 0);
    p->kind = PR_PARA_EPS;
    p->eps = picture;
    p->width = PR_PT(300);
    p->align = PR_ALIGN_CENTER;
    p->keep_next = 1;
    add("Figure 1. A picture from a file.", 1)->align = PR_ALIGN_CENTER;

    section(3, PR_SEC_PAGE)->page = page;
    sect[nsect - 1].balance = 1;
    sect[nsect - 1].gutter = PR_PT(14);
    heading("Three Columns", 1, 4);
    body(filler, 26);
    body("See the picture on page |f:page:3|, and page |f:page:99|.", 1);
    para[npara - 1].link = 3;
}

int main(int argc, char **argv)
{
    static u8 buf[4096];
    const PrDriver *drv;
    PrSource src;
    TSrc ts;
    PrPage page;
    IoWr w;
    u16 pages = 0;
    int err;

    os_init(argc, argv);
    if (argc < 3 || (drv = pr_driver(argv[1])) == NULL)
        return 2;
    if (mem_init(200000UL, 100000UL, 256) != GE_OK)
        return 1;
    pr_compress = argc == 3;
    document(&page, argv[2], argc > 3);
    io_wr_file(&w, 1, buf, sizeof buf);
    ts_init(&src, &ts, para, npara);
    err = pr_print(&src, &page, drv, &w, NULL, PR_JOB_TWO_PASS, &pages);
    mem_shutdown();
    if (err != GE_OK) {
        fprintf(stderr, "parts: error %d\n", err);
        return 1;
    }
    fprintf(stderr, "%u\n", (unsigned)pages);
    return 0;
}
