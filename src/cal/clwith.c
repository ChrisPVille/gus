/* clwith.c -- the events with a person, for the history of a contact in Cards
 * (CD-11): those he takes part in, and those that name him. */
#include "cal_int.h"
#include "gusres.h"
#include <string.h>

#define STEP 12                 /* records of a call */

struct CalWith {
    ClCal *cal[CL_CALS];
    int n, c;
    RecNo no;
    i32 today;
    char name[60], mail[80];
};

CalWith *cal_with(const char *name, const char *mail)
{
    CalWith *w = (CalWith *)mem_pcalloc(sizeof *w);

    if (w == NULL || app_module_use(&cal_module) != GE_OK) {
        mem_pfree(w);
        return NULL;
    }
    gus_strlcpy(w->name, name, sizeof w->name);
    gus_strlcpy(w->mail, mail, sizeof w->mail);
    w->no = REC_NONE;
    w->today = tui_today();
    (void)cl_own_cals(w->cal, &w->n, 0);
    return w;
}

static int names(const CalWith *w, const ClCal *c, RecNo no)
{
    u8 f[5];

    f[0] = c->map.f[CF_PEOPLE];
    f[1] = c->map.f[CF_ORGANIZER];
    f[2] = c->map.f[CF_TITLE];
    f[3] = c->map.f[CF_NOTE];
    f[4] = c->map.f[CF_PLACE];
    return (w->mail[0] && rec_contains(c->set, no, f, 4, w->mail)) ||
        (w->name[0] && rec_contains(c->set, no, f, 5, w->name));
}

int cal_with_next(CalWith *w, CalHit *hit)
{
    const ClCal *c;
    char date[12];
    ClEvent e;
    i32 day;
    int k;

    for (k = 0; k < STEP; k++) {
        if (w->c >= w->n)
            return GE_EOF;
        c = w->cal[w->c];
        w->no = rec_next(c->set, w->no);
        if (w->no == REC_NONE) {
            w->c++;
            continue;
        }
        if (!names(w, c, w->no) || !cl_nearest(c, w->no, w->today, &day) ||
            !cl_times(c, w->no, &e))
            continue;
        gus_strlcpy(hit->path, doc_path(c->doc), sizeof hit->path);
        gus_date_text(date, day);
        gus_fmt(hit->pos, sizeof hit->pos, "%lu@%s",
                (unsigned long)rec_id(c->set, w->no), date);
        (void)cl_here(c, w->no, &e, day);
        hit->day = e.day;
        if (cl_get(c, w->no, CF_TITLE, hit->title, sizeof hit->title) == 0)
            gus_strlcpy(hit->title, tui_str(STR_CL_NO_TITLE),
                        sizeof hit->title);
        return GE_OK;
    }
    return GE_BUSY;
}

void cal_with_end(CalWith *w)
{
    int i;

    if (w == NULL)
        return;
    for (i = 0; i < w->n; i++)
        cl_cal_release(w->cal[i]);
    mem_pfree(w);
}
