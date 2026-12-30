/* t_notes.h -- for the tests of Notes: the module table, a notebook made
 * from files, the window on a test screen. Include after gtest.h. */
#ifndef T_NOTES_H
#define T_NOTES_H

#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "desk_int.h"
#include "doc_int.h"
#include "wr_int.h"
#include "nt_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &desk_module, &write_module, &notes_module, &view_module, &last_module
};

static char tn_dir[GUS_PATH_MAX];       /* the notebook "general" */

/* ---- files ---- */

static const char *tn_path(const char *name)
{
    static char path[GUS_PATH_MAX];

    os_path_join(path, sizeof path, tn_dir, name);
    return path;
}

static void tn_put(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), (i16)strlen(text));
    os_close(f);
}

static void tn_note(const char *name, const char *text)
{
    tn_put(tn_path(name), text);
}

/* The start of a file; "" if there is none. */
static const char *tn_read(const char *path)
{
    static char buf[900];
    OsFile f = os_open(path, OS_RD);
    i16 n = 0;

    if (f >= 0) {
        n = os_read(f, buf, sizeof buf - 1);
        os_close(f);
    }
    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

static int tn_has(const char *name, const char *text)
{
    return strstr(tn_read(tn_path(name)), text) != NULL;
}

/* Removes all files of the notebook. */
static void tn_clear(void)
{
    OsDir d;
    OsDirEnt e;
    int again;

    CHECK_EQ(nt_book_dir(tn_dir, sizeof tn_dir, "general"), GE_OK);
    do {
        again = 0;
        CHECK_EQ(os_opendir(&d, tn_dir), GE_OK);
        while (!again && os_readdir_quick(&d, &e) == GE_OK)
            again = strcmp(e.name, ".") != 0 && strcmp(e.name, "..") != 0;
        os_closedir(&d);
        if (again)
            CHECK_EQ(os_remove(tn_path(e.name)), GE_OK);
    } while (again);
}

/* ---- the list ---- */

/* The titles in their order, separated by '/'. */
static const char *tn_titles(const NtBook *b)
{
    static char buf[300];
    static NtInfo info;
    u16 i;

    buf[0] = 0;
    for (i = 0; i < nt_rows(b); i++) {
        CHECK_EQ(nt_get(b, nt_row(b, i), &info), GE_OK);
        gus_strlcat(buf, i > 0 ? "/" : "", sizeof buf);
        gus_strlcat(buf, info.title, sizeof buf);
    }
    return buf;
}

/* ---- the session ---- */

/* 2026-03-05 12:00, a Thursday. */
static u32 tn_clock(void)
{
    return 1772712000UL;
}

/* As if the user had paused for five seconds. */
static void tn_pause(void)
{
    Doc *d;
    int i;

    for (d = doc_list; d != NULL; d = d->next) {
        d->j.last -= 5000;
        d->tick -= 5000;
    }
    if (nt_now == NULL)
        return;
    (void)tui_settled();     /* a pause */
    nt_now->tick_at = os_ticks() - 5000;
    for (i = 0; i < nt_now->nkept; i++)
        nt_now->kept[i].tick_at -= 5000;
}

/* All input and idle work after such a pause, files that are saved in idle
 * time included. */
static void tn_settle(void)
{
    TuiWin *w;
    int busy, saving;

    tk_drain();
    do {
        busy = 0;
        tn_pause();
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
        saving = nt_now != NULL &&
            (nt_now->nkept > 0 ||
             (nt_now->doc != NULL && doc_saving(nt_now->doc) &&
              doc_save_error(nt_now->doc) == GE_OK));
        if (saving && nt_now->nkept > 0 &&
            doc_save_error(nt_now->kept[0].doc) != GE_OK)
            saving = 0;
    } while (busy || saving);
    tui_update();
}

static void tn_start(int tty)
{
    CHECK(tty ? tk_open_tty("vt100", 80, 24, 19200) : tk_open_mem(80, 25));
    app_apply_look();
    app_print_init();
    app_setting_set("user.name", "Ada");
    app_setting_set("notes.book", "general");
    app_setting_set("notes.sort", "title");
    CHECK_EQ(app_new("desk"), GE_OK);
}

static void tn_open(int tty)
{
    tn_start(tty);
    CHECK_EQ(app_new("notes"), GE_OK);
    CHECK(nt_now != NULL);
    tn_settle();
}

static void tn_close(void)
{
    tk_close();
    CHECK(nt_now == NULL);
    ed_clip_clear();
    app_reset();
}

static int tn_cmd(u16 cmd, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(cmd, &a);
    tn_settle();
    return rc;
}

#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); tn_settle(); } while (0)

static void tn_type(const char *s)
{
    for (; *s; s++)
        tk_type((u16)(*s == '\n' ? SK_ENTER : (u8)*s));
    tn_settle();
}

/* The text of the note shown, '/' for paragraph marks. */
static const char *tn_text(void)
{
    static char buf[400];
    u16 n, i;

    if (nt_now->doc == NULL)
        return "(none)";
    n = tx_read(nt_now->tx->text, 0, (u8 *)buf, sizeof buf - 1);
    for (i = 0; i < n; i++)
        if (buf[i] == '\n')
            buf[i] = '/';
    buf[n] = 0;
    return buf;
}

static const char *tn_sel(void)
{
    static NtInfo info;

    return nt_get(&nt_now->book, nt_now->sel, &info) == GE_OK ? info.title
                                                              : "(none)";
}

static void tn_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    nt_clock = tn_clock;
    dk_now = tn_clock;
    (void)tn_note;
    (void)tn_has;
    (void)tn_clear;
    (void)tn_titles;
    (void)tn_open;
    (void)tn_close;
    (void)tn_cmd;
    (void)tn_type;
    (void)tn_pause;
    (void)tn_text;
    (void)tn_sel;
}

#endif
