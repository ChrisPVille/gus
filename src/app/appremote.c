/* appremote.c -- shared documents in the session: see appremote.h. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "gusres.h"
#include "tui_dlg.h"
#include "app_int.h"
#include "appremote.h"
#include "appshare.h"
#include "guslink.h"
#include "apppeers.h"
#include <string.h>

/* ================= what the user is told =================
 * On the last line, since he may be typing. */

static void say_loud(const char *text)
{
    app_notify(text);
    tui_status_loud();
}

static u16 part_of(u32 a, u32 b)
{
    if (b == 0 || a >= b)
        return (u16)(b == 0 ? 0 : 999);
    while (b > 4000000UL) {
        a >>= 1;
        b >>= 1;
    }
    return (u16)(a * 999 / b);
}

static u32 kb(u32 n)
{
    return (n + 1023) / 1024;
}

static void told(const DocRemTold *t)
{
    char buf[200];
    const char *why = *t->text ? t->text : tui_reason(t->rc);

    switch (t->what) {
    case DOC_RT_DOWN:
        gus_fmt(buf, sizeof buf, tui_str(STR_REM_DOWN), t->server);
        say_loud(buf);
        return;
    case DOC_RT_BACK:
        if (t->a + t->b == 0)
            app_notifyf(tui_str(STR_REM_BACK), t->server);
        else
            app_notifyf(tui_str(STR_REM_BACK_N), t->server, (unsigned long)t->a,
                        (unsigned long)t->b);
        return;
    case DOC_RT_JOINING:
        tui_status_msgf(tui_str(STR_REM_JOINING), (unsigned long)t->a,
                        (unsigned long)t->b);
        return;
    case DOC_RT_LOADING:
        tui_status_msgf(tui_str(STR_REM_LOADING), t->server, t->name,
                        (unsigned)(part_of(t->a, t->b) / 10));
        return;
    case DOC_RT_ANEW:
        tui_status_msgf(tui_str(STR_REM_FETCHING), t->name, t->server,
                        (unsigned long)kb(t->a), (unsigned long)kb(t->b));
        return;
    case DOC_RT_SERVED:
        app_notifyf(tui_str(STR_REM_SERVED), t->name, t->server);
        return;
    case DOC_RT_SHUT:
        gus_fmt(buf, sizeof buf, tui_str(STR_REM_SHUT), t->name, t->server, why);
        break;
    case DOC_RT_REFUSED:
        gus_fmt(buf, sizeof buf, tui_str(STR_REM_REFUSED), t->server, why);
        break;
    default:
        gus_fmt(buf, sizeof buf, tui_str(STR_REM_ALONE), t->name, why);
        break;
    }
    say_loud(buf);
}

static const DocRemHost host = { app_told, told, app_merge_ask };

void app_remote_start(void)
{
    doc_rem_begin(&host);
    doc_pres_host = app_peers_host;
#ifndef GUS_DOS
    tui_woken = doc_rem_woken;
#endif
}

void app_remote_end(void)
{
#ifndef GUS_DOS
    tui_woken = NULL;
#endif
    doc_pres_host = NULL;
    doc_rem_end();
}

/* ================= fetching ================= */

/* After doc_rem_get() or doc_rem_fetch(): the box, until the copy is there and opened,
 * or Esc. */
static int fetch(const char *what, int rc)
{
    DocRemGet g;
    char text[60];
    u32 n, shown = 0xFFFFFFFFUL;
    u16 due, at;
    int first;

    if (rc == GE_OK && (rc = doc_rem_got(&g)) == GE_BUSY) {
        gus_fmt(text, sizeof text, tui_str(STR_REM_CALLING), what);
        tui_progress_begin(tui_str(STR_REM_TITLE), text);
        while (rc == GE_BUSY) {
            if (!doc_rem_idle(&due))
                doc_rem_wait(50);
            rc = doc_rem_got(&g);
            first = g.size == 0 && g.of != 0;   /* the server reads it */
            at = first ? part_of(g.part, g.of) : part_of(g.done, g.size);
            n = first ? 0x80000000UL + at / 10 : kb(g.done);
            if (n != shown && (first || g.size != 0)) {
                shown = n;
                if (first)
                    gus_fmt(text, sizeof text, tui_str(STR_REM_LOADING), g.server,
                            g.name, at / 10);
                else
                    gus_fmt(text, sizeof text, tui_str(STR_REM_FETCHING), g.name,
                            g.server, (unsigned long)n, (unsigned long)kb(g.size));
                tui_progress_text(text);
            }
            if (rc == GE_BUSY && tui_progress_update(at) != GE_OK)
                rc = GE_CANCEL;
        }
        tui_progress_end();
    }
    if (rc == GE_OK)
        rc = app_open(g.path);
    else if (rc == GE_CANCEL)
        app_notify(tui_str(g.done > 0 ? STR_REM_KEPT : STR_REM_STOPPED));
    else {
        gus_fmt(text, sizeof text, tui_str(STR_CANNOT_OPEN), what);
        tui_error(text, rc);
    }
    doc_rem_get_end();
    return rc;
}

int app_remote_open(const char *arg)
{
    char addr[DOC_REM_ADDR];
    const char *p = strrchr(arg, '#');
    i32 no;
    u16 n;
    int k;

    if (p == NULL || gus_strnicmp(arg, "unix:", 5) != 0)
        return 0;
    n = (u16)(p - arg);
    if (n >= sizeof addr) {
        (void)fetch(arg, GE_TOOBIG);
        return 1;
    }
    memcpy(addr, arg, n);
    addr[n] = '\0';
    k = gus_atoi(++p, &no);             /* digits that it took */
    (void)fetch(p, k > 0 && no > 0 && p[k] == '.'
                        ? doc_rem_get(addr, (u32)no, p + k + 1) : GE_RANGE);
    return 1;
}

/* ================= a copy that cannot go on ================= */

/* NAME-1 beside the user's documents; the first number that is free. */
static int aside_name(char *buf, const char *path)
{
    char dir[GUS_PATH_MAX], name[24];
    const char *base = os_path_base(path), *ext = os_path_ext(path);
    const int stem = GUS_MIN((int)(ext - base) - 1, os_names_83() ? 5 : 8);
    OsStat st;
    unsigned i;
    int rc = os_dir_data(dir, sizeof dir);

    for (i = 1; rc == GE_OK && i < 100; i++) {
        /* On DOS the last digits of the number say more than the first. */
        memcpy(name, ext - 1 - stem, (u16)stem);
        gus_fmt(name + stem, (u16)(sizeof name - stem), "-%u.%s", i, ext);
        rc = os_path_join(buf, GUS_PATH_MAX, dir, name);
        if (rc == GE_OK && os_stat(buf, &st) == GE_NOTFOUND)
            return GE_OK;
    }
    return rc != GE_OK ? rc : GE_EXISTS;
}

/* Saves it elsewhere, with the command of its own module. */
static int save_aside(Doc *d, const char *path, char *to)
{
    TuiArg arg;
    int rc = aside_name(to, path);

    doc_rem_aside(d);
    if (rc == GE_OK)
        rc = app_open(path);         /* the module goes to its window */
    if (rc != GE_OK)
        return rc;
    if (gus_strnicmp(os_path_ext(path), "gr", 2) == 0)
        return GE_UNSUPPORTED;          /* Cards would ask for the name */
    arg.num = 0;
    arg.has_num = 0;
    arg.str = to;
    (void)tui_cmd(CMD_FILE_SAVEAS, &arg);
    return strcmp(doc_path(d), to) == 0 ? GE_OK : GE_IO;
}

/* A copy that cannot go on: it is saved elsewhere if there is work in it that only he
 * has, and the shared one is fetched again. He stays where he is. */
static void put_aside(Doc *d)
{
    TuiWin *was = tui_win_active();
    char path[GUS_PATH_MAX], to[GUS_PATH_MAX];
    const int why = doc_rem_why(d), renew = doc_rem_renew(d);
    int rc = GE_OK, i;

    gus_strlcpy(path, doc_path(d), sizeof path);
    if (!renew)
        rc = save_aside(d, path, to);
    else
        for (i = 0; i < 8 && rc == GE_OK && doc_rem_has(path); i++) {
            rc = app_open(path);
            if (tui_win_active() == was)
                was = NULL;
            if (rc == GE_OK)
                (void)tui_cmd(CMD_WINDOW_CLOSE, NULL);
        }
    if (rc == GE_OK)
        rc = fetch(os_path_base(path), doc_rem_fetch());
    else
        doc_rem_get_end();              /* the old copy stays where it is */
    if (was != NULL && tui_win_active() != was)
        tui_win_activate(was);
    /* Last, or a window takes it off the line. */
    if (renew) {
        if (rc == GE_OK)
            app_notifyf(tui_str(STR_REM_RENEWED), os_path_base(path));
        return;
    }
    if (strcmp(doc_path(d), to) == 0)
        app_notifyf(tui_str(why == LK_THEN_LOST ? STR_REM_ASIDE_LOST
                            : why == LK_THEN_UNKNOWN ? STR_REM_ASIDE_UNKNOWN
                                                     : STR_REM_ASIDE),
                    os_path_base(to), os_path_base(path));
    else
        app_notifyf(tui_str(STR_REM_ALONE), os_path_base(path), tui_reason(rc));
    tui_status_loud();
}

/* ================= the event loop ================= */

static void joining_text(char *buf, u16 size, int what, const char *name, u32 a, u32 b)
{
    if (what == 2)
        gus_fmt(buf, size, tui_str(STR_REM_PREPARES), name,
                (unsigned)(part_of(a, b) / 10));
    else
        gus_fmt(buf, size, tui_str(STR_REM_JOIN_BOX), name, (unsigned long)a,
                (unsigned long)b);
}

/* The catch-up of a document that was just opened. */
static void joining(void)
{
    const char *name;
    char text[60];
    u32 a, b, shown = 0xFFFFFFFFUL;
    u16 due;
    int stop = 0, was = 0, what = doc_rem_joining(&name, &a, &b);

    if (!what)
        return;
    joining_text(text, sizeof text, what, name, a, b);
    tui_progress_begin(tui_str(STR_REM_TITLE), text);
    while (!stop && (what = doc_rem_joining(&name, &a, &b)) != 0) {
        if (a != shown || what != was) {
            shown = a;
            was = what;
            joining_text(text, sizeof text, what, name, a, b);
            tui_progress_text(text);
        }
        stop = tui_progress_update(part_of(a, b)) != GE_OK;
        if (!stop && !doc_rem_idle(&due))
            doc_rem_wait(50);
    }
    tui_progress_end();
    if (stop) {
        doc_rem_offline(1);
        app_notify(tui_str(STR_REM_OFFLINE));
    }
}

int app_remote_idle(void)
{
    static u8 inside;           /* the boxes do no idle work, but what is opened may */
    u16 due = 0;
    Doc *d;
    int more;

    if (inside)
        return 0;
    inside = 1;
    more = doc_rem_idle(&due);
    if (!tui_in_modal()) {
        joining();
        d = doc_rem_lost();
        if (d != NULL) {
            put_aside(d);
            more = 1;
        }
    } else if (due == 0 || due > 1000) {
        due = 1000;                     /* when the box has gone */
    }
    if (due != 0)
        tui_idle_in(due);
    inside = 0;
    return more;
}
