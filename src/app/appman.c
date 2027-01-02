/* appman.c -- the help file as a book: title page, contents with page numbers,
 * the topics, an index.
 *
 * The order is that of the links. Chapters are the topics that the contents page
 * leads to, and then those of the modules: "calc", as there are "calc.keys" and
 * others. The rest follow the chapter they are named after, or the first one that
 * leads to them. The index is the topic
 * "index", which the resource compiler makes. Links lead to the page and name
 * its number behind them.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_int.h"            /* the help file */
#include "appman.h"
#include "gusres.h"
#include <string.h>

#define NONE 0xFFFFU
#define RUN_MAX 400
#define BODY PR_PT(10)
#define MONO PR_PT(9)

typedef struct Topic {
    char name[HLP_NAME];
    u32 at;
    u16 len;
    u8 level;                   /* 0: not placed yet, 1: a chapter, 2 */
} Topic;

/* What comes next. */
enum { M_TITLE, M_BODY, M_CONTENTS, M_LIST, M_TOPICS, M_COLUMNS, M_INDEX,
       M_WORDS, M_END };

struct Manual {
    OsFile f;
    u16 n;                      /* topics in the file */
    Topic *t;
    u16 *order;                 /* the book: numbers of topics, nplaced */
    u16 nplaced;
    u8 fixed;
    PrPage title_page, page;
    PrSection sect;
    /* where the source is */
    u8 part;
    u16 step;                   /* within the part */
    char *text;                 /* the topic loaded, */
    u16 loaded, len, pos;       /* which one, and what comes next in it */
    /* the paragraph: its runs */
    const char *run, *end;      /* what is left of its text */
    u8 asis;                    /* a line shown as it is */
    u8 stage;                   /* behind a link: 1 " (page ", 2 field, 3 ")" */
    u8 contents;                /* a row of the contents: 1 title, 2 page */
    u16 link;                   /* run is in this one, 0: none */
    u16 told;                   /* the page of this one comes, 0: none */
    u16 chapter;                /* of the row of the contents */
    char last;                  /* first letter of the last index entry */
    char field[12];
    char buf[90];
};

/* ================= topics ================= */

/* Reads a topic into m->text, with a NUL behind it. */
static int load(Manual *m, u16 i)
{
    const Topic *t = &m->t[i];
    char *s;

    if (m->loaded == i)
        return GE_OK;
    s = (char *)mem_palloc((u16)(t->len + 1));
    if (s == NULL)
        return GE_NOMEM;
    if (os_seek(m->f, (i32)t->at, OS_SEEK_SET) != (i32)t->at ||
        os_read(m->f, s, t->len) != (i16)t->len) {
        mem_pfree(s);
        return GE_IO;
    }
    s[t->len] = 0;
    mem_pfree(m->text);
    m->text = s;
    m->len = t->len;
    m->loaded = i;
    return GE_OK;
}

/* The number of a topic by its name, which `stop` ends; NONE. */
static u16 find(const Manual *m, const char *name, char stop)
{
    char key[HLP_NAME];
    u16 lo = 0, hi = m->n, mid, k = 0;
    int d;

    while (name[k] && name[k] != stop && k < HLP_NAME - 1) {
        key[k] = name[k];
        k++;
    }
    key[k] = 0;
    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        d = strcmp(key, m->t[mid].name);
        if (d == 0)
            return mid;
        if (d < 0)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return NONE;
}

static void place(Manual *m, u16 i, u8 level)
{
    if (i == NONE || m->t[i].level != 0)
        return;
    m->t[i].level = level;
    m->order[m->nplaced++] = i;
}

/* Places the topics that the one loaded leads to. */
static void place_links(Manual *m, u8 level)
{
    const char *s;

    for (s = m->text; *s; s++)
        if (*s == HLP_LINK)
            place(m, find(m, s + 1, HLP_SHOWN), level);
}

/* Whether topic i is named after topic c. */
static int is_part(const Manual *m, u16 c, u16 i)
{
    const u16 k = (u16)strlen(m->t[c].name);

    return strncmp(m->t[i].name, m->t[c].name, k) == 0 &&
        m->t[i].name[k] == '.';
}

/* Places what belongs to the chapter at place c: what it leads to, and what
 * they lead to. A topic that is a chapter itself stays one. */
static int place_chapter(Manual *m, u16 c)
{
    u16 i, at;
    int r;

    for (i = 0; i < m->n; i++)
        if (is_part(m, m->order[c], i))
            place(m, i, 2);
    for (at = c; at < m->nplaced; at++) {
        r = load(m, m->order[at]);
        if (r != GE_OK)
            return r;
        place_links(m, 2);
    }
    return GE_OK;
}

/* Brings the topics into the order of the book. The chapters are found first,
 * then taken one by one with all that is theirs. */
static int put_in_order(Manual *m)
{
    u16 *chapters, n, i, first = find(m, "contents", 0);
    const u16 index = find(m, "index", 0);
    int r = GE_OK;

    if (first == NONE)
        return GE_FORMAT;
    chapters = (u16 *)mem_palloc((u16)(m->n * sizeof(u16)));
    if (chapters == NULL)
        return GE_NOMEM;
    m->t[first].level = 1;      /* neither has a place in the book */
    if (index != NONE)
        m->t[index].level = 1;
    r = load(m, first);
    if (r == GE_OK)
        place_links(m, 1);
    for (i = 0; i + 1 < m->n && r == GE_OK; i++)
        if (strchr(m->t[i].name, '.') == NULL && is_part(m, i, (u16)(i + 1)))
            place(m, i, 1);
    n = m->nplaced;
    memcpy(chapters, m->order, n * sizeof(u16));
    m->nplaced = 0;
    for (i = 0; i < n && r == GE_OK; i++) {
        m->order[m->nplaced++] = chapters[i];
        r = place_chapter(m, (u16)(m->nplaced - 1));
        if (r == GE_OK)
            r = tui_progress_update((u16)((u32)m->nplaced * 1000 / m->n));
    }
    /* Whatever nobody leads to. */
    for (i = 0; i < m->n && r == GE_OK; i++)
        if (m->t[i].level == 0) {
            place(m, i, 1);
            r = place_chapter(m, (u16)(m->nplaced - 1));
        }
    mem_pfree(chapters);
    return r;
}

static int read_names(Manual *m)
{
    Topic *t;
    u16 i;
    int r;

    for (i = 0; i < m->n; i++) {
        t = &m->t[i];
        r = tui_hlp_entry(m->f, i, t->name, &t->at, &t->len);
        if (r != GE_OK)
            return r;
    }
    return GE_OK;
}

static void set_pages(Manual *m)
{
    const char *paper = app_setting("paper", "a4");

    (void)pr_page_default(&m->page, paper);
    if (m->fixed) {             /* 76 characters in a line shown as it is */
        m->page.left = m->page.right = PR_MM(6);
    }
    gus_fmt(m->page.title, sizeof m->page.title, "GUS %s", GUS_VERSION_STR);
    strcpy(m->page.header[0], "&t");
    gus_strlcpy(m->page.header[2], tui_str(STR_MN_MANUAL),
                sizeof m->page.header[2]);
    m->title_page = m->page;
    memset(m->title_page.header, 0, sizeof m->title_page.header);
    memset(m->title_page.footer, 0, sizeof m->title_page.footer);
}

int app_man_new(Manual **out, int fixed)
{
    Manual *m = (Manual *)mem_pcalloc(sizeof *m);
    int r;

    *out = NULL;
    if (m == NULL)
        return GE_NOMEM;
    m->fixed = (u8)fixed;
    m->loaded = NONE;
    m->f = tui_hlp_open();
    r = m->f < 0 ? m->f : tui_hlp_count(m->f);
    if (r > 0) {
        m->n = (u16)r;
        m->t = (Topic *)mem_pcalloc((u16)(m->n * sizeof(Topic)));
        m->order = (u16 *)mem_palloc((u16)(m->n * sizeof(u16)));
        r = m->t != NULL && m->order != NULL ? read_names(m) : GE_NOMEM;
    }
    if (r == GE_OK)
        r = put_in_order(m);
    if (r != GE_OK) {
        app_man_free(m);
        return r;
    }
    set_pages(m);
    *out = m;
    return GE_OK;
}

void app_man_free(Manual *m)
{
    if (m == NULL)
        return;
    if (m->f >= 0)
        os_close(m->f);
    mem_pfree(m->text);
    mem_pfree(m->order);
    mem_pfree(m->t);
    mem_pfree(m);
}

/* ================= paragraphs ================= */

static void plain(PrPara *p, int font, PrLen size)
{
    p->font = (u8)font;
    p->size = size;
    p->leading = size + size / 5;
    p->widow_ctl = PR_WIDOW_ALL;
}

static void use(Manual *m, const char *s)
{
    m->run = s;
    m->end = s + strlen(s);
}

static void heading(Manual *m, PrPara *p, int level)
{
    plain(p, PR_HELV + PR_F_BOLD, PR_PT(level == 1 ? 18 : 13));
    p->space_before = PR_PT(level == 1 ? 0 : 16);
    p->space_after = PR_PT(level == 1 ? 12 : 6);
    p->keep_next = 1;
    p->break_before = (u8)(level == 1 ? PR_BREAK_PAGE : 0);
    p->outline = (u8)level;
    (void)m;
}

/* The title page, line by line. */
static int title(Manual *m, PrPara *p)
{
    p->align = PR_ALIGN_CENTER;
    switch (m->step++) {
    case 0:
        p->kind = PR_PARA_SECTION;
        memset(&m->sect, 0, sizeof m->sect);
        m->sect.page = &m->title_page;
        p->section = &m->sect;
        break;
    case 1:
        plain(p, PR_HELV + PR_F_BOLD, PR_PT(48));
        p->space_before = PR_PT(m->fixed ? 0 : 180);
        use(m, "GUS");
        break;
    case 2:
        plain(p, PR_HELV, PR_PT(24));
        p->space_before = PR_PT(24);
        gus_strlcpy(m->buf, tui_str(STR_MN_MANUAL), sizeof m->buf);
        use(m, m->buf);
        break;
    case 3:
        plain(p, PR_HELV, PR_PT(12));
        p->space_before = PR_PT(24);
        gus_fmt(m->buf, sizeof m->buf, tui_str(STR_MN_VERSION),
                GUS_VERSION_STR);
        use(m, m->buf);
        break;
    default:
        plain(p, PR_TIMES + PR_F_ITALIC, BODY);
        p->space_before = PR_PT(24);
        gus_strlcpy(m->buf, tui_str(STR_MN_ABOUT), sizeof m->buf);
        use(m, m->buf);
        m->part = M_BODY;
        break;
    }
    return GE_OK;
}

/* A new section with this many columns. */
static void section(Manual *m, PrPara *p, u8 cols, u8 start)
{
    memset(&m->sect, 0, sizeof m->sect);
    m->sect.page = &m->page;
    m->sect.cols = cols;
    m->sect.balance = 1;
    m->sect.start = start;
    p->kind = PR_PARA_SECTION;
    p->section = &m->sect;
}

/* The heading of the contents or the index. */
static void part_title(Manual *m, PrPara *p, u16 str)
{
    heading(m, p, 1);
    p->break_before = 0;        /* the section has begun a page */
    gus_strlcpy(m->buf, tui_str(str), sizeof m->buf);
    use(m, m->buf);
}

/* The title of a topic, which is its first line, into m->buf. */
static int topic_title(Manual *m, u16 i)
{
    int r = load(m, i);
    u16 n;

    if (r != GE_OK)
        return r;
    for (n = 0; m->text[n] && m->text[n] != '\n'; n++)
        ;
    gus_strlcpy(m->buf, m->text, (u16)GUS_MIN(n + 1, (int)sizeof m->buf));
    m->pos = (u16)(n + (m->text[n] != 0));
    return GE_OK;
}

/* The title of topic i for the contents. One that stands in the chapter of
 * another program has that of its own behind it: "Import and Export (Cards)". */
static int contents_title(Manual *m, u16 i)
{
    const u16 own = find(m, m->t[i].name, '.');
    char title[80], chapter[40];
    int r = topic_title(m, i);

    if (m->t[i].level == 1)
        m->chapter = i;
    if (r != GE_OK || own == NONE || own == i || own == m->chapter)
        return r;
    gus_strlcpy(title, m->buf, sizeof title);
    r = topic_title(m, own);
    if (r == GE_OK) {
        gus_strlcpy(chapter, m->buf, sizeof chapter);
        gus_fmt(m->buf, sizeof m->buf, tui_str(STR_MAN_OWN), title, chapter);
    }
    return r;
}

/* A row of the contents: a topic and its page. */
static int contents_row(Manual *m, PrPara *p)
{
    const u16 i = m->order[m->step];
    int r = contents_title(m, i);

    if (r != GE_OK)
        return r;
    if (++m->step == m->nplaced) {
        m->part = M_TOPICS;
        m->step = 0;
    }
    plain(p, m->t[i].level == 1 ? PR_TIMES + PR_F_BOLD : PR_TIMES, BODY);
    p->kind = PR_PARA_ROW;
    p->ncols = 2;
    p->col_width[1] = PR_PT(40);
    p->cell_align[1] = 1 + PR_ALIGN_RIGHT;
    p->space_before = PR_PT(m->t[i].level == 1 ? 5 : 0);
    p->indent_left = PR_PT(m->t[i].level == 1 ? 0 : 14);
    m->contents = 1;
    m->link = (u16)(i + 1);
    return GE_OK;
}

/* The next paragraph of the topics. */
static int topic_para(Manual *m, PrPara *p)
{
    const u16 i = m->order[m->step];
    const char *s, *e;
    int r = load(m, i);

    if (r != GE_OK)
        return r;
    if (m->pos == 0) {
        r = topic_title(m, i);
        heading(m, p, m->t[i].level);
        p->dest = (u16)(i + 1);
        use(m, m->buf);
        return r;
    }
    s = m->text + m->pos;
    for (e = s; *e && *e != '\n'; e++)
        ;
    m->run = s;
    m->end = e;
    if (*e)
        e++;
    m->asis = *s == ' ';
    if (m->asis) {
        plain(p, PR_COURIER, MONO);
        p->hyphen = PR_HYPHEN_OFF;
    } else {
        plain(p, PR_TIMES, BODY);
    }
    if (*e == '\n' || *e == 0) {    /* an empty line, or the end */
        p->space_after = PR_PT(6);
        while (*e == '\n')
            e++;
    }
    m->pos = (u16)(e - m->text);
    if (*e == 0) {
        m->pos = 0;
        if (++m->step == m->nplaced)
            m->part = M_COLUMNS;
    }
    return GE_OK;
}

/* The next entry of the index: a line of the topic with a link. */
static int index_entry(Manual *m, PrPara *p)
{
    const char *s, *e;
    const u16 i = find(m, "index", 0);
    int r = i == NONE ? GE_EOF : load(m, i);

    if (r != GE_OK)
        return r;
    /* The contents have no page as a topic. */
    for (s = m->text + m->pos;
         *s && (*s != HLP_LINK || strncmp(s + 1, "contents\2", 9) == 0); s++)
        ;
    if (*s == 0) {
        m->part = M_END;
        return GE_EOF;
    }
    for (e = s; *e && *e != '\n'; e++)
        ;
    m->pos = (u16)(e - m->text);
    m->run = s;
    m->end = e;
    plain(p, PR_TIMES, BODY);
    p->indent_left = PR_PT(12);
    p->indent_first = -PR_PT(12);
    p->hyphen = PR_HYPHEN_OFF;
    while (*s && *s != HLP_SHOWN)
        s++;
    if (gus_tolower((u8)s[1]) != m->last && m->last != 0)
        p->space_before = PR_PT(6);
    m->last = (char)gus_tolower((u8)s[1]);
    m->asis = 2;
    return GE_OK;
}

/* ================= the source ================= */

static int man_rewind(void *ctx)
{
    Manual *m = (Manual *)ctx;

    m->part = M_TITLE;
    m->step = m->pos = 0;
    m->last = 0;
    return GE_OK;
}

static int man_para(void *ctx, PrPara *p)
{
    Manual *m = (Manual *)ctx;

    m->run = m->end = NULL;
    m->stage = m->contents = m->asis = 0;
    m->link = m->told = 0;
    switch (m->part) {
    case M_TITLE:
        return title(m, p);
    case M_BODY:
        section(m, p, 1, PR_SEC_PAGE);
        m->part = M_CONTENTS;
        return GE_OK;
    case M_CONTENTS:
        part_title(m, p, STR_MN_CONTENTS);
        m->part = M_LIST;
        m->step = 0;
        return GE_OK;
    case M_LIST:
        if (m->nplaced == 0)
            return GE_EOF;
        /* The topics begin at the title. */
        m->pos = 0;
        {
            const int r = contents_row(m, p);

            m->pos = 0;
            return r;
        }
    case M_TOPICS:
        return topic_para(m, p);
    case M_COLUMNS:
        section(m, p, 2, PR_SEC_PAGE);
        m->part = M_INDEX;
        return GE_OK;
    case M_INDEX:
        part_title(m, p, STR_MN_INDEX);
        m->part = M_WORDS;
        m->pos = 0;
        return GE_OK;
    case M_WORDS:
        return index_entry(m, p);
    }
    return GE_EOF;
}

/* The number of a page, as a field. */
static int page_field(Manual *m, PrRun *r, u16 link)
{
    gus_fmt(m->field, sizeof m->field, "page:%u", link);
    r->text = (const u8 *)m->field;
    r->len = (u16)strlen(m->field);
    r->flags = PR_R_FIELD;
    r->link = link;
    return GE_OK;
}

static int some_text(PrRun *r, const char *s, u16 n, u16 link)
{
    r->text = (const u8 *)s;
    r->len = n;
    r->flags = 0;
    r->link = link;
    return GE_OK;
}

/* " (page 12)" behind a link, ", 12" in the index. */
static int behind_link(Manual *m, PrRun *r)
{
    const u16 link = m->told;

    switch (m->stage++) {
    case 1:
        if (m->asis == 2)
            return some_text(r, ", ", 2, 0);
        gus_strlcpy(m->buf, tui_str(STR_MN_PAGE), sizeof m->buf);
        return some_text(r, m->buf, (u16)strlen(m->buf), 0);
    case 2:
        if (m->asis == 2)
            m->stage = 0;
        return page_field(m, r, link);
    }
    m->stage = 0;
    return some_text(r, ")", 1, 0);
}

static int contents_run(Manual *m, PrRun *r)
{
    switch (m->contents++) {
    case 1:
        gus_strlcat(m->buf, "\t", sizeof m->buf);
        return some_text(r, m->buf, (u16)strlen(m->buf), m->link);
    case 2:
        return page_field(m, r, m->link);
    }
    return GE_EOF;
}

static int man_run(void *ctx, PrRun *r)
{
    Manual *m = (Manual *)ctx;
    const char *s;
    u16 n, i;

    if (m->contents)
        return contents_run(m, r);
    if (m->stage)
        return behind_link(m, r);
    while (m->run != NULL && m->run < m->end) {
        if (*m->run == HLP_LINK) {
            i = find(m, m->run + 1, HLP_SHOWN);
            /* The contents and the index have no page as topics. */
            m->link = (u16)(i == NONE || strcmp(m->t[i].name, "index") == 0 ||
                            strcmp(m->t[i].name, "contents") == 0 ? 0
                            : i + 1);
            while (m->run < m->end && *m->run != HLP_SHOWN)
                m->run++;
            m->run++;
            continue;
        }
        if (*m->run == HLP_ENDLINK) {
            m->run++;
            m->told = m->link;
            m->link = 0;
            /* Not within a line whose columns stand below others. */
            if (m->told != 0 && (m->asis != 1 || m->run == m->end)) {
                m->stage = 1;
                return behind_link(m, r);
            }
            continue;
        }
        s = m->run;
        for (n = 0; s + n < m->end && (u8)s[n] >= ' ' && n < RUN_MAX; n++)
            ;
        if (n == 0) {           /* no such byte is in a help file */
            m->run++;
            continue;
        }
        m->run += n;
        return some_text(r, s, n, m->link);
    }
    return GE_EOF;
}

void app_man_job(Manual *m, PrSource *src, const PrPage **page)
{
    src->ctx = m;
    src->rewind = man_rewind;
    src->next_para = man_para;
    src->next_run = man_run;
    *page = &m->page;
    (void)man_rewind(m);
}
