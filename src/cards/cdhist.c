/* cdhist.c -- what there is about a contact elsewhere (CD-11): events with him,
 * and notes and documents that link to his card or name him. Nothing is kept:
 * it is looked for in idle time while the list is shown. Messages will come
 * with Post. */
#include "cd_int.h"
#include "guscal.h"
#include "gusdate.h"
#include "gusfind.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define ROWS 60

typedef struct Line {
    i32 day;                    /* GUS_DAY_NONE: a file */
    char title[56];
    char path[GUS_PATH_MAX];
    char pos[24];
} Line;

enum { H_EVENTS, H_LINKS, H_NAME, H_DONE };

typedef struct Hist {
    TuiDlg *d;
    Line *line;                 /* ROWS */
    u16 n;
    u8 stage;
    u8 told;                    /* the title says that it is ready */
    CalWith *cal;
    Find *find;
    char name[60];
    char link[32];              /* "cards.grf#17", for links to the card */
    char data[GUS_PATH_MAX], home[GUS_PATH_MAX];
} Hist;

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    const Line *l = &((const Hist *)ctx)->line[row];
    char when[12];

    if (l->day != GUS_DAY_NONE)
        rec_num_text(REC_T_DATE, "", l->day, when, sizeof when);
    else
        gus_strlcpy(when, os_path_ext(l->path), sizeof when);
    gus_fmt(buf, size, "%-10s  %s", when, l->title);
}

/* Whether a is above b: dates first, the latest at the top, then files by
 * name. */
static int above(const Line *a, const Line *b)
{
    int c;

    if (a->day != b->day)
        return b->day == GUS_DAY_NONE ||
            (a->day != GUS_DAY_NONE && a->day > b->day);
    if (a->day != GUS_DAY_NONE)
        return 0;
    c = gus_stricmp(os_path_base(a->path), os_path_base(b->path));
    return c != 0 ? c < 0 : strcmp(a->path, b->path) < 0;
}

/* A row more. */
static void add(Hist *h, const Line *l)
{
    u16 i, at;

    for (i = 0; i < h->n; i++)
        if (l->day == GUS_DAY_NONE && h->line[i].day == GUS_DAY_NONE &&
            strcmp(l->path, h->line[i].path) == 0)
            return;
    for (at = h->n; at > 0 && above(l, &h->line[at - 1]); at--)
        ;
    if (at >= ROWS)
        return;
    if (h->n == ROWS)
        h->n--;
    memmove(h->line + at + 1, h->line + at, (size_t)(h->n - at) * sizeof *l);
    h->line[at] = *l;
    h->n++;
    if (h->n == 1)
        tui_dlg_list(h->d, ID_CD_HIST_LIST, h->n, row_text, h);
    else
        tui_dlg_list_more(h->d, ID_CD_HIST_LIST, h->n);
    tui_dlg_refresh(h->d, ID_CD_HIST_LIST);
}

/* Looks for a phrase in the user's documents. */
static int look(Hist *h, const char *text)
{
    const char *root[2];
    FindQuery q;

    memset(&q, 0, sizeof q);
    gus_strlcpy(q.text, text, sizeof q.text);
    gus_strlcpy(q.exts, "gw;gs;txt;md", sizeof q.exts);
    q.flags = FQ_PHRASE;
    q.per_file = 1;
    root[0] = h->data;
    root[1] = h->home;
    return find_begin(&h->find, &q, root, h->home[0] ? 2 : 1);
}

/* The hit "cards.grf#17" is one in "cards.grf#170" too. */
static int right_link(const Hist *h, const FindHit *hit)
{
    const char *p = hit->snip + hit->at + strlen(h->link);

    return h->stage != H_LINKS || hit->n < strlen(h->link) ||
        !gus_isdigit((u8)*p);
}

static void take_file(Hist *h, const FindHit *hit)
{
    Line *l;
    const char *path = find_path(h->find);

    if (!right_link(h, hit) ||
        (l = (Line *)mem_pcalloc(sizeof *l)) == NULL)
        return;
    l->day = GUS_DAY_NONE;
    gus_strlcpy(l->path, path, sizeof l->path);
    if (!app_title(path, l->title, sizeof l->title))
        gus_strlcpy(l->title, os_path_base(path), sizeof l->title);
    if (gus_strstr(l->title, ".", 0) == NULL ||
        strcmp(l->title, os_path_base(path)) != 0) {
        gus_strlcat(l->title, "  ", sizeof l->title);
        gus_strlcat(l->title, os_path_base(path), sizeof l->title);
    }
    add(h, l);
    mem_pfree(l);
}

static void next_stage(Hist *h)
{
    int rc = GE_OK;

    cal_with_end(h->cal);
    find_end(h->find);
    h->cal = NULL;
    h->find = NULL;
    h->stage++;
    if (h->stage == H_LINKS && h->link[0])
        rc = look(h, h->link);
    if (h->stage == H_NAME && strchr(h->name, ' ') != NULL)
        rc = look(h, h->name);
    if (rc != GE_OK)
        h->find = NULL;
}

static int hist_idle(void *ctx)
{
    Hist *h = (Hist *)ctx;
    Line *l;
    CalHit *c;
    FindHit hit;
    int rc = GE_EOF;

    if (h->stage == H_DONE) {
        if (!h->told) {
            h->told = 1;
            tui_dlg_set_text(h->d, ID_CD_HIST_STATE,
                             tui_str(h->n ? STR_CD_HIST_ALL
                                     : STR_CD_HIST_NONE));
        }
        return 0;
    }
    if (h->stage == H_EVENTS && h->cal != NULL) {
        c = (CalHit *)mem_pcalloc(sizeof *c);
        l = (Line *)mem_pcalloc(sizeof *l);
        if (c != NULL && l != NULL) {
            rc = cal_with_next(h->cal, c);
            if (rc == GE_OK) {
                l->day = c->day;
                gus_strlcpy(l->title, c->title, sizeof l->title);
                gus_strlcpy(l->path, c->path, sizeof l->path);
                gus_strlcpy(l->pos, c->pos, sizeof l->pos);
                add(h, l);
            }
        }
        mem_pfree(c);
        mem_pfree(l);
    } else if (h->find != NULL) {
        rc = find_next(h->find, FIND_SLICE_MS, &hit);
        if (rc == GE_OK)
            take_file(h, &hit);
    }
    if (rc != GE_OK && rc != GE_BUSY)
        next_stage(h);
    return 1;
}

static int hist_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const Hist *h = (const Hist *)ctx;

    if (msg == TUI_DM_INIT) {
        tui_dlg_set_text(d, ID_CD_HIST_STATE, tui_str(STR_CD_HIST_LOOK));
        tui_dlg_list(d, ID_CD_HIST_LIST, 0, row_text, ctx);
    }
    if (msg == TUI_DM_BUTTON && id == IDOK && h->n == 0) {
        scr_bell();
        return 1;
    }
    return 0;
}

/* Goes to a row: an event, or the first place in a file with the name. */
static void open_line(const Line *l, const char *name)
{
    TuiArg arg;
    int rc = app_open_at(l->path, l->pos);

    if (rc != GE_OK || l->day != GUS_DAY_NONE)
        return;
    memset(&arg, 0, sizeof arg);
    arg.str = name;
    (void)tui_cmd(CMD_EDIT_FIND, &arg);
}

void cd_history(CdWin *w, RecNo no)
{
    const RecSet *s = w->book->set;
    char mail[80], title[90], own[GUS_PATH_MAX];
    const char *topic;
    Hist *h = (Hist *)mem_pcalloc(sizeof *h);
    int sel = -1;

    if (h != NULL)
        h->line = (Line *)mem_palloc(ROWS * sizeof(Line));
    if (h == NULL || h->line == NULL) {
        mem_pfree(h);
        (void)rec_book_did(w->book, GE_NOMEM);
        return;
    }
    cd_name(s, &w->map, no, h->name, sizeof h->name);
    rec_get(s, no, w->map.f[CF_EMAIL], mail, sizeof mail);
    /* Links are made to the user's own book. */
    if (rec_default_path(own, sizeof own, tui_str(STR_CD_FILE)) == GE_OK &&
        rec_book_find(own) == w->book)
        gus_fmt(h->link, sizeof h->link, "%s#%lu", tui_str(STR_CD_FILE),
                (unsigned long)rec_id(s, no));
    (void)os_dir_data(h->data, sizeof h->data);
    if (os_dir_home(own, sizeof own) != GE_OK)
        own[0] = 0;
    gus_strlcpy(h->home, app_setting("home.dir", own), sizeof h->home);
    h->cal = cal_with(h->name, mail);
    h->d = tui_dlg_create(DLG_CD_HISTORY, hist_proc, h);
    if (h->d != NULL) {
        gus_fmt(title, sizeof title, tui_str(STR_CD_HISTORY), h->name);
        tui_dlg_title(h->d, title);
        h->d->idle = hist_idle;
        topic = tui_help_context("cards.history");
        if (tui_dlg_run(h->d) == IDOK && h->n > 0)
            sel = (int)tui_dlg_get_sel(h->d, ID_CD_HIST_LIST);
        tui_help_context(topic);
    }
    tui_dlg_free(h->d);
    cal_with_end(h->cal);
    find_end(h->find);
    if (sel >= 0)
        open_line(&h->line[sel], h->name);
    mem_pfree(h->line);
    mem_pfree(h);
}
