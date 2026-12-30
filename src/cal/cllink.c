/* cllink.c -- what other modules have for the calendar: the tasks of Plan on
 * the days they are due (CL-9) and the birthdays in Cards (CD-9).
 *
 * Each is a calendar of its own that lies in memory only: read-only, with a
 * mark, and hidden or shown like any other. So the views, finding and printing
 * need not know of it. Its records have the ids of the tasks and contacts. It
 * is made in idle time, when the user's own calendars are on the screen, and
 * again when the window becomes active and the file has changed. */
#include "cal_int.h"
#include "gusplan.h"
#include "guscards.h"
#include "gusres.h"
#include <string.h>

#define TEXT 16000U             /* bytes of a calendar; what is beyond them is
                                 * left out */
#define ROOM 48000UL            /* a calendar takes some 10 KB, reading what it
                                 * is made of 40 KB for a while. Without this
                                 * much memory there is none: the rest is for
                                 * what the user opens */
#define NAME 60
#define ANNIVERSARY 1000000000UL        /* more than the id of the contact:
                                         * a record of its own */

typedef struct Text {           /* a record file being written */
    char *s;
    u16 n;
    u16 records;
} Text;

static const char *const modules[CL_LINKS] = { "plan", "cards" };
static const u16 files[CL_LINKS] = { STR_PL_FILE, STR_CD_FILE };
static const u16 titles[CL_LINKS] = { STR_CL_TASKS, STR_CL_BIRTHDAYS };

/* ================= writing the records ================= */

static void add(Text *t, u32 id, i32 day, const char *rule, const char *fmt,
                const char *title)
{
    char date[12], buf[NAME + 30];
    const char *s;

    if (t->n + sizeof buf + 60 > TEXT)
        return;
    gus_date_text(date, day);
    gus_fmt(buf, sizeof buf, fmt, title);
    /* start, end, repeat, and five more before the title */
    t->n = (u16)(t->n + gus_fmt(t->s + t->n, (u16)(TEXT - t->n),
                                "@%lu\t%s\t\t%s\t\t\t\t\t\t",
                                (unsigned long)id, date, rule));
    for (s = buf; *s; s++)              /* as docs/formats/grf.md wants it */
        if (*s == '\\') {
            t->s[t->n++] = '\\';
            t->s[t->n++] = '\\';
        } else {
            t->s[t->n++] = *s == '\t' ? ' ' : *s;
        }
    t->s[t->n++] = '\n';
    t->s[t->n] = 0;
    t->records++;
}

static void add_task(void *ctx, u32 id, const char *title, i32 due)
{
    add((Text *)ctx, id, due, "", "%s", title);
}

/* The birthdays or anniversaries of an address book. */
static void add_days(Text *t, const RecSet *s, const char *field, u16 words,
                     u32 more)
{
    const int f = rec_field(s, field), last = rec_field(s, "name");
    const int given = rec_field(s, "given");
    char fmt[40], name[NAME];
    RecNo no;
    i32 day;
    u16 n;

    if (f < 0)
        return;
    gus_strlcpy(fmt, tui_str(words), sizeof fmt);
    for (no = REC_NONE; (no = rec_next(s, no)) != REC_NONE; ) {
        if (!rec_get_num(s, no, f, &day))
            continue;
        n = 0;
        name[0] = 0;
        if (given >= 0)
            n = rec_get(s, no, given, name, sizeof name / 2);
        n = (u16)strlen(name);
        if (n > 0)
            name[n++] = ' ';
        name[n] = 0;
        if (last >= 0)
            (void)rec_get(s, no, last, name + n, (u16)(sizeof name - n));
        add(t, rec_id(s, no) + more, day, "FREQ=YEARLY", fmt, name);
    }
}

static void add_birthdays(Text *t, const RecSet *s)
{
    add_days(t, s, "bday", STR_CL_BIRTHDAY, 0);
    add_days(t, s, "anniv", STR_CL_ANNIVERSARY, ANNIVERSARY);
}

static int load_cards(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CD_SCHEMA));
}

static int create_cards(void **m)
{
    return rec_type_create(m, tui_str(STR_CD_SCHEMA));
}

static int read_cards(Text *t, const char *path)
{
    static const DocType type = {
        "cards", "grf", create_cards, load_cards, REC_TYPE_REST
    };
    const RecBook *b = rec_book_find(path);
    Doc *d;
    int rc;

    if (b != NULL) {
        add_birthdays(t, b->set);
        return GE_OK;
    }
    rc = rec_doc_open(&d, &type, path, DOC_READONLY, NULL);
    if (rc == GE_OK) {
        add_birthdays(t, rec_of(d));
        doc_close(d);
    }
    return rc == GE_NOTFOUND ? GE_OK : rc;
}

/* ================= the calendar ================= */

static const Text *source;      /* of the document being created */

static int create(void **m)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)source->s, source->n);
    return rec_type_load(m, &r, tui_str(STR_CL_SCHEMA));
}

static int load(void **m, IoRd *r)
{
    return rec_type_load(m, r, tui_str(STR_CL_SCHEMA));
}

static const DocType link_type = {
    "cal", "grf", create, load, REC_TYPE_REST
};

/* Makes calendar k. *out is NULL if there is nothing for it. */
static int make(int k, const char *path, ClCal **out)
{
    Text t;
    int rc;

    *out = NULL;
    t.records = 0;
    t.s = (char *)mem_palloc(TEXT);
    if (t.s == NULL)
        return GE_NOMEM;
    t.n = gus_fmt(t.s, TEXT, "%%gus rec 1\n%s\n%%title %s\n",
                  tui_str(STR_CL_SCHEMA), tui_str(titles[k]));
    rc = k == CL_TASKS && app_module("plan") == NULL ? GE_OK
        : k == CL_TASKS
        ? plan_each_due(PLAN_NO_DATE + 1, -PLAN_NO_DATE, add_task, &t)
        : read_cards(&t, path);
    if (rc == GE_OK && t.records > 0) {
        source = &t;
        rc = cl_cal_new(out, &link_type);
        source = NULL;
        if (rc == GE_OK)
            (*out)->link = (u8)(k + 1);
    }
    mem_pfree(t.s);
    return rc;
}

/* A number that is another one when the file has changed. */
static u32 stamp_of(const char *path)
{
    const RecBook *b = rec_book_find(path);
    OsStat st;

    if (b != NULL)
        return doc_revision(b->doc) * 2 + 1;
    return os_stat(path, &st) == GE_OK ? (st.mtime ^ (st.size << 12)) * 2 : 0;
}

/* Takes the calendars of the others out of a window, or puts new ones in. */
static void replace(ClWin *w, ClCal **fresh)
{
    ClCal *old[CL_LINKS];
    int n = cl_files(w), i, nold = 0;

    /* The highlight and what is gathered go by the number of a calendar. */
    cl_gather_free(&w->g);
    if (w->want != 0 && (int)w->want_cal >= n)
        w->want = 0;
    for (i = n; i < (int)w->ncal; i++)
        old[nold++] = w->cal[i];
    w->ncal = (u8)n;
    for (i = 0; i < CL_LINKS; i++)
        if (fresh[i] != NULL) {
            if (w->ncal < CL_CALS) {
                w->seen[w->ncal] = 0;
                w->cal[w->ncal++] = fresh[i];
            } else {
                cl_cal_release(fresh[i]);
            }
        }
    w->hidden = cl_hidden_get(w->cal, w->ncal);
    w->stale = 1;
    cl_reload(w);
    for (i = 0; i < nold; i++)
        cl_cal_release(old[i]);
}

void cl_link_drop(ClWin *w)
{
    static ClCal *none[CL_LINKS];

    if (cl_files(w) == (int)w->ncal)
        return;
    replace(w, none);
    memset(w->link_stamp, 0, sizeof w->link_stamp);
    w->relink = 1;
}

int cl_link_slice(ClWin *w)
{
    ClCal *fresh[CL_LINKS];
    char path[CL_LINKS][GUS_PATH_MAX];
    u32 stamp[CL_LINKS];
    int k, i, rc, changed = 0;

    if (!w->relink)
        return 0;
    w->relink = 0;
    for (k = 0; k < CL_LINKS; k++) {
        stamp[k] = 0;
        fresh[k] = NULL;
        if (app_module(modules[k]) != NULL &&
            rec_default_path(path[k], sizeof path[k], tui_str(files[k])) ==
            GE_OK)
            stamp[k] = stamp_of(path[k]);
        changed |= stamp[k] != w->link_stamp[k];
    }
    if (!changed)
        return 0;
    for (k = 0; k < CL_LINKS; k++) {
        if (stamp[k] == w->link_stamp[k]) {     /* that one stays */
            for (i = cl_files(w); i < (int)w->ncal; i++)
                if (w->cal[i]->link == k + 1) {
                    fresh[k] = w->cal[i];
                    fresh[k]->uses++;
                }
            continue;
        }
        w->link_stamp[k] = 0;           /* tried again if it fails */
        if (stamp[k] == 0)
            continue;
        rc = mem_avail() >= ROOM ? make(k, path[k], &fresh[k]) : GE_NOMEM;
        if (rc == GE_OK)
            w->link_stamp[k] = stamp[k];
        else if (rc == GE_NOMEM)        /* it is not that there are none */
            tui_status_msgf(tui_str(STR_CL_NO_ROOM), tui_str(titles[k]));
    }
    replace(w, fresh);
    return 1;
}

/* CONTRACT NOTE: the calendars go while the other module opens, which may
 * need the memory; they come back when there is time and room. */
void cl_link_open(ClWin *w, const ClItem *t)
{
    const int k = w->cal[t->cal]->link - 1;
    const u32 id = rec_id(w->cal[t->cal]->set, t->no);

    cl_link_drop(w);
    if (app_module(k == CL_TASKS ? "plan" : "cards") == NULL)
        scr_bell();
    else if (k == CL_TASKS)
        (void)plan_show(id);
    else
        (void)cards_show(id >= ANNIVERSARY ? id - ANNIVERSARY : id);
}
