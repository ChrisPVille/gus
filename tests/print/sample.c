/* sample.c -- writes the documents that tests/print/check.sh checks.
 *
 * Usage: sample ps|pdf|pcl|text [landscape | FILE.gw] > file
 * With a file it prints that document with its style sheet, as Write does.
 * The built-in sample document has about 20 pages of headings, body text, lists, tables and
 * footnotes. The number of pages goes to standard error. Every chapter has
 * phrases with its number, which check.sh looks for in the PDF.
 */
#include "gusprint.h"
#include "gusstyle.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include <stdio.h>
#include <string.h>

#define CHAPTERS 9

/* One line per paragraph: a kind, a space, the text. '#' in the text is the
 * chapter number. Kinds: 1 2 headings, p body, j justified body, b bullet,
 * n numbered item, h r table header and row, m preformatted, = page break.
 * *...* bold, /.../ italic, _..._ underlined, {...} footnote, @...@ field,
 * | next cell. */
static const char *const chapter[] = {
    "1 Chapter # opens here",
    "j The first words of chapter # say what it is about. A paragraph of "
    "plain text has to be broken into lines with the widths of the printer "
    "fonts, and the lines have to be spread so that both margins are even.",
    "j Some words are *set in bold*, some /in italics/, and others _are "
    "underlined with a rule_. Marks such as (round brackets), back\\slashes, "
    "'quotes' and `graves` need care{Note of chapter # on escapes: "
    "parentheses ( and ) end a string unless a backslash \\ comes first.} in "
    "both page languages. This is page @page@ of @pages@.",
    "2 What chapter # lists",
    "b The bullet stands in the hanging indent, and the text of the item is "
    "wrapped to the indent when it needs more than a single line on the "
    "page.",
    "b A short item.",
    "n The numbered item # has its number there instead.",
    "2 The table of chapter #",
    "h Item|Description|Amount",
    "r Paper|Eighty grams per square metre, white, in boxes of five reams "
    "each|12.50",
    "r Ribbon|Black, for the line printer in room #{Table note # sits at the "
    "foot of the page.}|7.25",
    "r Toner|One cartridge lasts for three thousand pages of text with a "
    "coverage of five per cent|89.00",
    "p After the table the text goes on, ragged at the right this time, "
    "because not every document wants justified lines.",
    "m preformatted   text keeps\tits columns",
    "1 Remarks on chapter #",
    "j Closing words of chapter # follow the remarks."
};

static const char filler[] =
    "j It was agreed that the work should start with the parts that carry "
    "the largest risk, so that a wrong guess is found while there is still "
    "time to choose another way. The first draft of the plan was read by "
    "everybody in the group, and the comments that came back were short but "
    "useful. Most of them asked for a table of the costs, a clearer account "
    "of who does what, and for dates that can be kept.";

typedef struct Src {
    u16 chap, line, fill;
    const char *at;
    u16 flags;
    char buf[512];
} Src;

static int s_rewind(void *ctx)
{
    memset(ctx, 0, sizeof(Src));
    return GE_OK;
}

static void style(PrPara *p, char kind)
{
    memset(p, 0, sizeof *p);
    p->font = PR_TIMES;
    p->size = PR_PT(11);
    p->leading = PR_PT(13);
    p->space_after = PR_PT(6);
    p->widow_ctl = 1;
    switch (kind) {
    case '1':
        p->font = PR_HELV + PR_F_BOLD;
        p->size = PR_PT(16);
        p->leading = PR_PT(20);
        p->space_before = PR_PT(12);
        p->keep_next = 1;
        break;
    case '2':
        p->font = PR_HELV + PR_F_BOLD;
        p->size = 12500;
        p->leading = PR_PT(15);
        p->space_before = PR_PT(8);
        p->keep_next = 1;
        break;
    case 'j':
        p->align = PR_ALIGN_JUSTIFY;
        break;
    case 'b':
    case 'n':
        strcpy(p->marker, kind == 'b' ? "\x95" : "1.");
        p->indent_left = PR_PT(18);
        p->indent_first = PR_PT(-18);
        p->space_after = PR_PT(3);
        break;
    case 'h':
    case 'r':
        p->kind = PR_PARA_ROW;
        p->ncols = 3;
        p->col_width[0] = PR_PT(80);
        p->col_width[2] = PR_PT(70);
        p->rules = 7;
        p->space_before = p->space_after = PR_PT(2);
        p->header_row = kind == 'h';
        if (kind == 'h')
            p->font = PR_TIMES + PR_F_BOLD;
        break;
    case 'm':
        p->font = PR_COURIER;
        p->size = PR_PT(10);
        break;
    default:
        break;
    }
}

static int s_para(void *ctx, PrPara *p)
{
    Src *s = (Src *)ctx;
    const char *t;

    if (s->chap == CHAPTERS)
        return GE_EOF;
    if (s->line == 4 && s->fill < 16) {
        s->fill++;
        t = filler;
    } else {
        t = chapter[s->line++];
        if (s->line == GUS_COUNT(chapter)) {
            s->line = s->fill = 0;
            s->chap++;
        }
    }
    style(p, t[0]);
    p->break_before = t == chapter[0] && s->chap % 3 == 2;
    s->at = t + 2;
    s->flags = 0;
    return GE_OK;
}

static int s_run(void *ctx, PrRun *r)
{
    static const char marks[] = "*/_{}@";
    static const u16 bits[] = {
        PR_R_BOLD, PR_R_ITALIC, PR_R_UNDER, PR_R_NOTE, PR_R_NOTE, PR_R_FIELD
    };
    Src *s = (Src *)ctx;
    u16 n = 0, chap;
    const char *m;

    /* The last line of a chapter has moved on to the next one. */
    chap = (u16)(s->chap + (s->line != 0 || s->fill != 0));
    r->flags = s->flags;
    while (*s->at != 0 && n < sizeof s->buf) {
        m = strchr(marks, *s->at);
        if (m != NULL) {
            s->at++;
            s->flags ^= bits[m - marks];
            break;
        }
        s->buf[n++] = (char)(*s->at == '|' ? '\t'
                             : *s->at == '#' ? '0' + chap : *s->at);
        s->at++;
    }
    r->text = (const u8 *)s->buf;
    r->len = n;
    return n == 0 && *s->at == 0 ? GE_EOF : GE_OK;
}

/* The built-in document as a source, and its page. */
static void sample_doc(PrSource *src, PrPage *page, int landscape)
{
    static Src s;

    pr_page_parse(page, landscape ? "letter landscape margins=20mm" : "a4");
    strcpy(page->header[0], "&t");
    strcpy(page->header[2], "&d");
    strcpy(page->footer[1], "Page &p of &P");
    strcpy(page->title, "Sample (print core)");
    strcpy(page->date, "2026-12-29");
    src->ctx = &s;
    src->rewind = s_rewind;
    src->next_para = s_para;
    src->next_run = s_run;
}

/* Prints a .gw file with the style sheet that it names. */
static int print_file(const char *path, const PrDriver *drv, IoWr *w,
                      u16 *pages)
{
    static u8 buf[512];
    TxDoc *doc = NULL;
    GssSheet *sheet = NULL;
    GssSource *g = NULL;
    PrSource src;
    PrPage page;
    IoRd r;
    OsFile f = os_open(path, OS_RD);
    int err;

    if (f < 0)
        return f;
    io_rd_file(&r, f, buf, sizeof buf);
    err = tx_gw_load(&doc, &r);
    os_close(f);
    if (err == GE_OK)
        err = gss_new(&sheet);
    if (err == GE_OK)
        err = gss_load_for(sheet, doc, path);
    if (err == GE_OK)
        err = gss_page_setup(doc, &page, "2026-12-29");
    if (err == GE_OK)
        err = gss_source_new(&g, doc, sheet, &src);
    if (err == GE_OK)
        err = pr_print(&src, &page, drv, w, NULL, PR_JOB_TWO_PASS, pages);
    gss_source_free(g);
    gss_free(sheet);
    tx_doc_free(doc);
    return err;
}

int main(int argc, char **argv)
{
    static u8 buf[4096];
    const PrDriver *drv;
    PrSource src;
    PrPage page;
    IoWr w;
    u16 pages = 0;
    int err;

    os_init(argc, argv);
    if (argc < 2)
        return 2;
    drv = strcmp(argv[1], "ps") == 0 ? &pr_drv_ps
        : strcmp(argv[1], "pdf") == 0 ? &pr_drv_pdf
        : strcmp(argv[1], "pcl") == 0 ? &pr_drv_pcl : &pr_drv_text;
    if (mem_init(200000UL, 60000UL, 256) != GE_OK)
        return 1;
    io_wr_file(&w, 1, buf, sizeof buf);
    if (argc > 2 && strcmp(os_path_ext(argv[2]), "gw") == 0) {
        err = print_file(argv[2], drv, &w, &pages);
    } else {
        sample_doc(&src, &page, argc > 2);
        err = pr_print(&src, &page, drv, &w, NULL, PR_JOB_TWO_PASS, &pages);
    }
    mem_shutdown();
    if (err != GE_OK) {
        fprintf(stderr, "sample: error %d\n", err);
        return 1;
    }
    fprintf(stderr, "%u\n", (unsigned)pages);
    return 0;
}
