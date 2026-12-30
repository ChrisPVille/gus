/* t_cw.h -- for the tests of Calc's windows: the module on a test screen,
 * cells and what they show. Include after gtest.h. */
#ifndef T_CW_H
#define T_CW_H

#include "tui_dt.h"
#include "app_int.h"
#include "doc_int.h"
#include "gusedit.h"
#include "ca_ui.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &calc_module, &last_module };

static void cw_open_mem(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    CHECK_EQ(app_module_use(&calc_module), GE_OK);
}

static void cw_open_tty(void)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    app_apply_look();
    CHECK_EQ(app_module_use(&calc_module), GE_OK);
}

static void cw_close(void)
{
    tk_close();
    CHECK(ca_docs == NULL && ca_wins == NULL);
    ed_clip_clear();
    app_reset();
}

/* Handles all input and does all idle work. */
static void cw_drain(void)
{
    TuiWin *w;
    int busy;

    tk_drain();
    do {
        busy = ca_idle(NULL);
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    } while (busy);
    tui_update();
    while (tui_paint_slice())   /* rows that wait to be painted */
        ;
}

static CaWin *cw_win(void)
{
    return tui_win_data(tui_win_active());
}

static int cw_cmd(u16 cmd, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    if (arg != NULL && gus_isdigit(arg[0])) {
        (void)gus_atoi(arg, &a.num);
        a.has_num = 1;
    }
    rc = tui_cmd(cmd, &a);
    cw_drain();
    return rc;
}

/* A command with a dialog or more, answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); cw_drain(); } while (0)

/* Types; '\n' is Enter, '\t' Tab. */
static void cw_type(const char *s)
{
    for (; *s; s++)
        tk_type((u16)(*s == '\n' ? SK_ENTER : *s == '\t' ? SK_TAB
                      : (u8)*s));
    cw_drain();
}

static void cw_go(const char *cell)
{
    CHECK_EQ(cw_cmd(CMD_EDIT_GOTO, cell), GE_OK);
}

/* What a cell of the active window's sheet shows. */
static const char *cw_show(const char *cell)
{
    static char buf[2][100];
    static int i;
    CaWin *w = cw_win();
    FmRange r;
    CaCell c;

    i ^= 1;
    CHECK_EQ(ca_range_parse(w->d->b, cell, w->sheet, &r), GE_OK);
    (void)ca_st_value(&ca_sheet(w->d->b, r.sheet)->st, r.r0, r.c0, &c);
    (void)ca_show(w->d->b, ca_sheet(w->d->b, r.sheet), r.c0, &c, 0, buf[i],
                  sizeof buf[i], NULL);
    return buf[i];
}

/* What was typed into it. */
static const char *cw_text(const char *cell)
{
    static char buf[FM_SRC_MAX];
    CaWin *w = cw_win();
    FmRange r;
    FmCell at;
    CaCell c;

    CHECK_EQ(ca_range_parse(w->d->b, cell, w->sheet, &r), GE_OK);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    (void)ca_st_read(&ca_sheet(w->d->b, r.sheet)->st, r.r0, r.c0, &c);
    ca_edit_text(w->d->b, &at, &c, buf);
    return buf;
}

/* The selection as text. */
static const char *cw_sel(void)
{
    static char buf[40];
    FmRange r;

    ca_sel(cw_win(), &r);
    (void)ca_range_text(cw_win()->d->b, &r, 0, 0, buf, sizeof buf);
    return buf;
}

static void cw_write(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

/* Beginning of a file, CR left out. */
static const char *cw_read(const char *path)
{
    static char buf[2500];
    OsFile f = os_open(path, OS_RD);
    i16 n, i, k = 0;

    if (f < 0)
        return "(no file)";
    n = os_read(f, buf, sizeof buf - 1);
    os_close(f);
    for (i = 0; i < n; i++)
        if (buf[i] != '\r')
            buf[k++] = buf[i];
    buf[k] = 0;
    return buf;
}

/* What a crash now would leave of the document at path, as another one: its
 * file and its journal. */
static void cw_crash(const char *path, const char *to)
{
    char from[GUS_PATH_MAX], side[GUS_PATH_MAX];
    Doc *doc = cw_win()->d->doc;

    CHECK_EQ(doc_flush(doc), GE_OK);
    if (os_names_83()) {
        /* emu2 shows the size of an open file one write late. */
        CHECK_EQ(jr_append(&doc->j, JR_NAME, 0, doc->rev, 0, 1,
                           (const u8 *)"\1x", 2), GE_OK);
        CHECK_EQ(doc_flush(doc), GE_OK);
    }
    CHECK_EQ(app_copy_file(path, to, NULL, NULL), GE_OK);
    CHECK_EQ(os_path_sidecar(from, sizeof from, path, 'j'), GE_OK);
    CHECK_EQ(os_path_sidecar(side, sizeof side, to, 'j'), GE_OK);
    CHECK_EQ(app_copy_file(from, side, NULL, NULL), GE_OK);
}

static void cw_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    /* Not every test uses all of this. */
    (void)cw_open_mem;
    (void)cw_open_tty;
    (void)cw_close;
    (void)cw_type;
    (void)cw_go;
    (void)cw_show;
    (void)cw_text;
    (void)cw_sel;
    (void)cw_write;
    (void)cw_read;
    (void)cw_crash;
}

#endif
