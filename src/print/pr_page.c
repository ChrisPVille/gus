/* pr_page.c -- page setup (PR-2).
 *
 * A page specification is a list of words:
 *   a4 a5 letter legal            paper
 *   width=L height=L              other paper, given as for portrait
 *   portrait landscape
 *   margins=L top=L bottom=L left=L right=L
 *   header=L footer=L             baseline distances from the page edges
 *   first=N                       number of the first page
 *   kern hyphen                   PR_TYPE_*
 *   cpi=N lpi=N                   characters and lines per inch
 * where L is a number with up to three decimals and mm, in or pt.
 */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

typedef struct Paper {
    const char *name;
    PrLen width, height;
} Paper;

static const Paper papers[] = {
    { "a4", 595276L, 841890L },
    { "letter", 612000L, 792000L },
    { "legal", 612000L, 1008000L },
    { "a5", 419528L, 595276L }
};

#define MIN_PAPER 72000L
#define MAX_LEN 14400000L       /* 200 inches, the PDF limit */

static const Paper *find_paper(const char *name)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(papers); i++)
        if (gus_stricmp(papers[i].name, name) == 0)
            return &papers[i];
    return NULL;
}

int pr_page_default(PrPage *p, const char *paper)
{
    const Paper *a = paper == NULL || *paper == 0 ? papers : find_paper(paper);
    int err = GE_OK;

    if (a == NULL) {
        a = papers;
        err = GE_NOTFOUND;
    }
    memset(p, 0, sizeof *p);
    p->width = a->width;
    p->height = a->height;
    p->top = p->bottom = p->left = p->right = PR_MM(25);
    p->header_y = p->footer_y = PR_MM(25) / 2;
    p->header_font = p->footer_font = PR_TIMES;
    p->header_size = p->footer_size = PR_PT(10);
    p->first_page = 1;
    strcpy(p->footer[1], "&p");
    return err;
}

/* Parses "12.5mm". Returns 0 if s is not a length. */
static int parse_len(const char *s, PrLen *out)
{
    u32 v = 0;
    int digits = 0, dec = -1;

    for (; gus_isdigit((u8)*s) || (*s == '.' && dec < 0); s++) {
        if (*s == '.') {
            dec = 0;
            continue;
        }
        digits++;
        if (dec >= 3)
            continue;
        v = v * 10 + (u32)(*s - '0');
        if (dec >= 0)
            dec++;
        if (v > (u32)MAX_LEN)
            return 0;
    }
    if (digits == 0)
        return 0;
    for (dec = dec < 0 ? 0 : dec; dec < 3; dec++)
        v *= 10;
    if (v > (u32)MAX_LEN)
        return 0;
    if (gus_stricmp(s, "mm") == 0) {
        if (v > (u32)MAX_LEN / 3)
            return 0;
        v = v / 1000 * 2835 + v % 1000 * 2835 / 1000;
    } else if (gus_stricmp(s, "in") == 0) {
        if (v > (u32)MAX_LEN / 72)
            return 0;
        v *= 72;
    } else if (gus_stricmp(s, "pt") != 0) {
        return 0;
    }
    *out = (PrLen)v;
    return 1;
}

/* The length that a word sets, or NULL. */
static PrLen *len_field(PrPage *p, const char *key)
{
    if (gus_stricmp(key, "top") == 0)
        return &p->top;
    if (gus_stricmp(key, "bottom") == 0)
        return &p->bottom;
    if (gus_stricmp(key, "left") == 0)
        return &p->left;
    if (gus_stricmp(key, "right") == 0)
        return &p->right;
    if (gus_stricmp(key, "header") == 0)
        return &p->header_y;
    if (gus_stricmp(key, "footer") == 0)
        return &p->footer_y;
    if (gus_stricmp(key, "width") == 0)
        return &p->width;
    if (gus_stricmp(key, "height") == 0)
        return &p->height;
    return NULL;
}

PrLen pr_cell_w(const PrPage *p)
{
    return p->cpi == 12 ? 6000 : p->cpi == 15 ? 4800
           : p->cpi == 17 ? 4200 : PR_CELL_W;
}

PrLen pr_cell_h(const PrPage *p)
{
    return p->lpi == 8 ? 9000 : PR_CELL_H;
}

/* "first=", "cpi=" and "lpi=". Returns 0 if the value is not a possible one,
 * and -1 if it is another word. */
static int number_word(PrPage *p, const char *key, const char *val)
{
    const int first = gus_stricmp(key, "first") == 0;
    const int cpi = gus_stricmp(key, "cpi") == 0;
    i32 n;

    if (!first && !cpi && gus_stricmp(key, "lpi") != 0)
        return -1;
    if (*val == 0 || gus_atoi(val, &n) != (int)strlen(val) || n < 0 ||
        n > 32767)
        return 0;
    if (first)
        p->first_page = (i16)n;
    else if (cpi && (n == 10 || n == 12 || n == 15 || n == 17))
        p->cpi = (u8)n;
    else if (!cpi && (n == 6 || n == 8))
        p->lpi = (u8)n;
    else
        return 0;
    return 1;
}

/* Applies one word. Returns 0 if it means nothing. */
static int parse_word(PrPage *p, char *word)
{
    const Paper *a = find_paper(word);
    char *val = strchr(word, '=');
    PrLen v, *f;
    int n;

    if (a != NULL) {
        p->width = a->width;
        p->height = a->height;
        return 1;
    }
    if (gus_stricmp(word, "portrait") == 0) {
        p->landscape = 0;
        return 1;
    }
    if (gus_stricmp(word, "landscape") == 0) {
        p->landscape = 1;
        return 1;
    }
    if (gus_stricmp(word, "kern") == 0) {
        p->type |= PR_TYPE_KERN;
        return 1;
    }
    if (gus_stricmp(word, "hyphen") == 0) {
        p->type |= PR_TYPE_HYPHEN;
        return 1;
    }
    if (val == NULL)
        return 0;
    *val++ = 0;
    n = number_word(p, word, val);
    if (n >= 0)
        return n;
    if (!parse_len(val, &v))
        return 0;
    if (gus_stricmp(word, "margins") == 0) {
        p->top = p->bottom = p->left = p->right = v;
        return 1;
    }
    f = len_field(p, word);
    if (f == NULL || ((f == &p->width || f == &p->height) && v < MIN_PAPER))
        return 0;
    *f = v;
    return 1;
}

static void swap_paper(PrPage *p)
{
    PrLen t = p->width;

    p->width = p->height;
    p->height = t;
}

int pr_page_parse(PrPage *p, const char *spec)
{
    char word[32];
    u16 n;
    int unknown = 0;

    pr_page_default(p, NULL);
    for (;;) {
        while (gus_isspace((u8)*spec))
            spec++;
        if (*spec == 0)
            break;
        for (n = 0; *spec != 0 && !gus_isspace((u8)*spec); spec++)
            if (n < sizeof word)
                word[n++] = *spec;
        if (n == sizeof word) {
            unknown++;
            continue;
        }
        word[n] = 0;
        if (!parse_word(p, word))
            unknown++;
    }
    if (p->landscape)
        swap_paper(p);
    return unknown;
}

/* Appends " key=length" in the unit that shows the value exactly. */
static void add_len(char *buf, u16 size, const char *key, PrLen v)
{
    char num[20];
    u32 u = (u32)v;
    u32 mm10 = (u * 10 + 1417) / 2835;      /* nearest tenth of a mm */
    u16 n;

    gus_strlcat(buf, " ", size);
    gus_strlcat(buf, key, size);
    gus_strlcat(buf, "=", size);
    if (mm10 * 2835 / 10 == u) {
        n = pr_fix(num, (PrLen)(mm10 * 100));
        strcpy(num + n, "mm");
    } else if (u % 9000 == 0) {
        n = pr_fix(num, (PrLen)(u / 72));
        strcpy(num + n, "in");
    } else {
        n = pr_fix(num, v);
        strcpy(num + n, "pt");
    }
    gus_strlcat(buf, num, size);
}

static void add_num(char *buf, u16 size, const char *key, int v)
{
    char num[12];

    gus_strlcat(buf, key, size);
    gus_itoa(v, num);
    gus_strlcat(buf, num, size);
}

void pr_page_format(const PrPage *p, char *buf, u16 size)
{
    PrLen w = p->landscape ? p->height : p->width;
    PrLen h = p->landscape ? p->width : p->height;
    u16 i;

    if (size == 0)
        return;
    buf[0] = 0;
    for (i = 0; i < GUS_COUNT(papers); i++)
        if (papers[i].width == w && papers[i].height == h)
            break;
    if (i < GUS_COUNT(papers)) {
        gus_strlcat(buf, papers[i].name, size);
    } else {
        gus_strlcat(buf, "a4", size);
        add_len(buf, size, "width", w);
        add_len(buf, size, "height", h);
    }
    if (p->landscape)
        gus_strlcat(buf, " landscape", size);
    if (p->top == p->bottom && p->top == p->left && p->top == p->right) {
        add_len(buf, size, "margins", p->top);
    } else {
        add_len(buf, size, "top", p->top);
        add_len(buf, size, "bottom", p->bottom);
        add_len(buf, size, "left", p->left);
        add_len(buf, size, "right", p->right);
    }
    if (p->header_y != PR_MM(25) / 2)
        add_len(buf, size, "header", p->header_y);
    if (p->footer_y != PR_MM(25) / 2)
        add_len(buf, size, "footer", p->footer_y);
    if (p->first_page != 1)
        add_num(buf, size, " first=", p->first_page);
    if (p->type & PR_TYPE_KERN)
        gus_strlcat(buf, " kern", size);
    if (p->type & PR_TYPE_HYPHEN)
        gus_strlcat(buf, " hyphen", size);
    if (p->cpi != 0 && p->cpi != 10)
        add_num(buf, size, " cpi=", p->cpi);
    if (p->lpi != 0 && p->lpi != 6)
        add_num(buf, size, " lpi=", p->lpi);
}
