/* castat.c -- the fields of the last line for a sheet: the cell or what is
 * selected, its size and sum, the sheet, the mode and the state
 * (docs/phase2a/lastline.md). */
#include "ca_ui.h"
#include "gusapp.h"
#include "guscore.h"
#include "gusres.h"
#include <string.h>

#define CELLS 500               /* as many are added up */
#define CELL 24                 /* characters for the cells */
#define ROOM CA_ROOM

/* "  Sum 1,284.50", "" if there are no numbers, or too many cells. */
static void sum_text(CaWin *w, const FmRange *r, char *buf, u16 size)
{
    CaSheet *s = ca_sheet(w->d->b, w->sheet);
    FmCell at;
    FmVal v, all;
    FmNum sum, one;
    u16 n = 0, got = 0;

    buf[0] = 0;
    at.sheet = r->sheet;
    at.row = r->r0;
    at.col = r->c0;
    all.type = FMV_INT;
    all.err = 0;
    all.u.i = 0;
    fm_val_num(&all, &sum);
    while (s != NULL && ca_st_fetch(&s->st, r, &at, &v) != FM_END) {
        if (++n > CELLS || v.type == FMV_ERR)
            return;
        if (v.type == FMV_INT || v.type == FMV_NUM) {
            fm_val_num(&v, &one);
            if (fm_add(&sum, &sum, &one) != 0)
                return;
            got = 1;
        }
        if (at.col < r->c1) {
            at.col++;
        } else if (at.row < r->r1) {
            at.row++;
            at.col = r->c0;
        } else {
            break;
        }
    }
    if (!got)
        return;
    fm_val_set(&all, &sum);
    n = gus_strlcpy(buf, tui_str(STR_CA_SUM), size);
    fm_format(&all, all.type == FMV_INT ? "#,##0" : "#,##0.00",
              (u16)(size - 1 - n), buf + n, (u16)(size - n), NULL);
}

static void waits(const CaDoc *d, char *what)
{
    static char stale[16];

    if (!stale[0])
        gus_strlcpy(stale, tui_str(STR_CA_STALE), sizeof stale);
    gus_strlcpy(what, d->busy_shown ? tui_str(STR_CA_CALC) : stale, ROOM + 1);
}

/* What is selected, with its size and sum, or that it is being calculated. */
static void more_text(CaWin *w, int sum, char *cell, char *what)
{
    const CaDoc *d = w->d;
    FmRange r;
    u16 n = 0;

    ca_sel(w, &r);
    if (w->sel && w->mode == CM_READY) {
        ca_range_text(d->b, &r, 0, 0, cell, CELL);
        n = gus_fmt(what, ROOM + 1, "%ux%u", (unsigned)(r.r1 - r.r0 + 1),
                    (unsigned)(r.c1 - r.c0 + 1));
    }
    if (d->busy_shown || d->stale_shown) {
        if (n == 0)
            waits(d, what);
    } else if (sum && n > 0) {
        sum_text(w, &r, what + n, (u16)(ROOM + 1 - n));
    }
}

static void new_state(CaWin *w, char key)
{
    w->state_key = key;
    gus_strlcpy(w->state, app_state(w->d->doc, 0), sizeof w->state);
}

/* After each entry and movement. On DOS these must not load anything, and the
 * sections they need fill the overlay area to some hundred bytes. */
void ca_stat_show(CaWin *w, int sum)
{
    /* Kept: the texts of the helper push them out of the kit's store, and on DOS
     * each Enter would read all texts of Calc again. */
    static char fields[48], modes[CM_POINT + 1][8];
    CaDoc *d = w->d;
    const char *s = ca_sheet(d->b, w->sheet)->name;
    char buf[100], cell[CELL], what[ROOM + 1], name[10];
    const char key = APP_STATE_KEY(d->doc);
    int mode = 0, i;            /* of SELECT and the like, 0: that of the entry line */

    if (w->state_key != key)
        new_state(w, key);
    d->stale_shown = (u8)(!d->busy && ca_calc_pending(d->b));
    gus_utoa(w->row + 1UL, cell + fm_col_name(w->col, cell));
    what[0] = 0;
    if (w->sel)
        more_text(w, sum, cell, what);
    else if (d->busy_shown || d->stale_shown)
        waits(d, what);             /* comes up while numbers are entered */
    gus_strlcpy(name, s, sizeof name);
    if (strlen(s) >= sizeof name)
        name[sizeof name - 2] = '>';
    if (w->mode == CM_READY && (w->extend || w->sel))
        mode = STR_CA_EXT;
    else if (doc_read_only(d->doc))
        mode = STR_CA_NOTHING;
    if (w->peers)
        ca_peers_stat(w, what);
    if (!fields[0]) {
        gus_strlcpy(fields, tui_str(STR_CA_FIELDS), sizeof fields);
        for (i = 0; i <= CM_POINT; i++)
            gus_strlcpy(modes[i], tui_str((u16)(STR_CA_READY + i)), sizeof modes[i]);
    }
    gus_fmt(buf, sizeof buf, fields, cell, what, name,
            mode ? tui_str((u16)mode) : modes[w->mode], w->state);
    tui_status_info(buf);
}
