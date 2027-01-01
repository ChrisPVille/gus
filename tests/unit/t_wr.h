/* t_wr.h -- for the tests of Write: the module on a test screen, documents
 * and what they hold. Include after gtest.h. */
#ifndef T_WR_H
#define T_WR_H

#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "ed_int.h"
#include "doc_int.h"
#include "wr_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
#ifndef WT_MODULES              /* for modules that build on Write */
#define WT_MODULES &write_module
#endif
const GusModule *const gus_modules[] = { WT_MODULES, &last_module };

/* ---- the session ---- */

static void wt_open_mem(void)
{
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    app_print_init();
    CHECK_EQ(app_module_use(&write_module), GE_OK);
}

static void wt_open_tty(void)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    app_apply_look();
    app_print_init();
    CHECK_EQ(app_module_use(&write_module), GE_OK);
}

static void wt_close(void)
{
    app_print_drop();
    tk_close();
    CHECK(wr_docs == NULL && wr_wins == NULL);
    ed_clip_clear();
    app_reset();
}

/* Handles all input and does all idle work that is due now. */
static void wt_drain(void)
{
    TuiWin *w;
    int busy;

    tk_drain();
    do {
        busy = wr_idle(NULL);
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    } while (busy);
    tui_update();
}

/* As if the user had paused for some seconds. */
static void wt_pause(void)
{
    WrDoc *d;

    wt_drain();
    for (d = wr_docs; d != NULL; d = d->next) {
        d->edited = 0;
        d->edit_at = os_ticks() - 60000UL;
    }
    wt_drain();
}

/* The active document window. */
static WrWin *wt_win(void)
{
    return (WrWin *)tui_win_data(tui_win_active());
}

static int wt_cmd(u16 cmd, const char *arg)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.str = arg;
    rc = tui_cmd(cmd, &a);
    wt_drain();
    return rc;
}

static int wt_cmd_num(u16 cmd, i32 num)
{
    TuiArg a;
    int rc;

    memset(&a, 0, sizeof a);
    a.num = num;
    a.has_num = 1;
    rc = tui_cmd(cmd, &a);
    wt_drain();
    return rc;
}

/* A command with a dialog or more, answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); wt_drain(); } while (0)

static void wt_type(const char *s)
{
    for (; *s; s++)
        tk_type((u16)(*s == '\n' ? SK_ENTER : (u8)*s));
}

/* As a crash and the next start: the active document has no name; what is on the
 * disk of it is copied to another place for such documents and opened there. */
static void wt_lost(void)
{
    static const Step ok[] = { { SK_ENTER, 0, 0 } };
    static u8 buf[512];
    static u32 t = 100000UL;
    const Doc *d = wt_win()->d->doc;
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX], name[DOC_UNSAVED_NAME];
    char path[GUS_PATH_MAX], journal[GUS_PATH_MAX];
    OsFile f, g;
    int i;
    i16 n;

    CHECK(d->stray);
    for (i = 0; i < 2; i++)
        doc_tick(wt_win()->d->doc, os_ticks() + (t += 1000));
    while (doc_idle(wt_win()->d->doc) > 0)
        ;
    /* emu2 has no call that commits a file (os_sync), and shows others what was
     * written only when the file is cut or closed. */
    if (os_names_83())
        CHECK_EQ(os_truncate(d->j.f, d->j.size), GE_OK);
    gus_fmt(name, sizeof name, "unsav15.%s", d->type->ext);
    CHECK_EQ(doc_unsaved_path(path, sizeof path, name), GE_OK);
    CHECK_EQ(os_path_sidecar(journal, sizeof journal, path, 'j'), GE_OK);
    for (i = 0; i < 2; i++) {           /* the journal, the snapshot */
        gus_strlcpy(from, d->jpath, sizeof from);
        gus_strlcpy(to, journal, sizeof to);
        if (i == 1) {
            CHECK_EQ(jr_alt_path(from, sizeof from, d->jpath, 's'), GE_OK);
            CHECK_EQ(jr_alt_path(to, sizeof to, journal, 's'), GE_OK);
        }
        f = os_open(from, OS_RD);
        if (f < 0)
            continue;
        g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
        while ((n = os_read(f, buf, sizeof buf)) > 0)
            CHECK_EQ(os_write(g, buf, (u16)n), n);
        os_close(f);
        os_close(g);
    }
    ASKING(ok, CHECK_EQ(app_open(path), GE_OK));
    CHECK(doc_modified(wt_win()->d->doc));
    CHECK_STR(doc_path(wt_win()->d->doc), "");
}

/* ---- text ---- */

/* The text of the active document, '/' for paragraph marks. */
static const char *wt_text(void)
{
    static char buf[600];
    const TxStore *t = wt_win()->d->tx->text;
    u16 n = tx_read(t, 0, (u8 *)buf, sizeof buf - 1), i;

    if (n > 0 && tx_len(t) == n)
        n--;                    /* the last mark is always there */
    for (i = 0; i < n; i++)
        if (buf[i] == '\n')
            buf[i] = '/';
    buf[n] = 0;
    return buf;
}

/* The selected text. */
static const char *wt_sel(void)
{
    static char buf[200];
    u32 a, b;
    u16 n = 0;

    if (ed_get_selection(wt_win()->v, &a, &b))
        n = tx_read(wt_win()->d->tx->text, a, (u8 *)buf,
                    (u16)GUS_MIN(b - a, sizeof buf - 1));
    buf[n] = 0;
    return buf;
}

/* Adds n paragraphs of about 200 characters each. */
static void wt_fill(WrDoc *d, int n)
{
    static u8 op[300];
    char s[260];
    int i;
    u16 k;

    for (i = 1; i <= n; i++) {
        k = gus_fmt(s, sizeof s, "Paragraph %d of the text begins here and "
                    "goes on for some lines, so that the pages fill up: "
                    "the quick brown fox jumps over the lazy dog, and the "
                    "dog does not mind that at all, being lazy.", i);
        CHECK_EQ(doc_apply(d->doc, op, tx_op_insert(op, sizeof op,
                           tx_len(d->tx->text) - 1, (const u8 *)s, k, 0), 0),
                 GE_OK);
        CHECK_EQ(doc_apply(d->doc, op, tx_op_insert(op, sizeof op,
                           tx_len(d->tx->text) - 1, (const u8 *)"\n", 1, 0),
                           0), GE_OK);
    }
}

/* ---- files ---- */

static void wt_write(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    os_write(f, text, (u16)strlen(text));
    os_close(f);
}

static int wt_exists(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK;
}

/* Beginning of a file, CR left out. */
static const char *wt_read(const char *path)
{
    static char buf[1500];
    OsFile f;
    i16 n, i, k = 0;

    (void)doc_finish_all();     /* idle work, which tests do not wait for */
    f = os_open(path, OS_RD);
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

/* 1 if two files hold the same bytes and are not empty. */
static int wt_same(const char *a, const char *b)
{
    static u8 x[512], y[512];
    OsFile f = os_open(a, OS_RD), g = os_open(b, OS_RD);
    i16 n = 0, m = 0;
    u32 all = 0;
    int same = f >= 0 && g >= 0;

    while (same) {
        n = os_read(f, x, sizeof x);
        m = os_read(g, y, sizeof y);
        same = n == m && n >= 0 && memcmp(x, y, (u16)n) == 0;
        if (n <= 0)
            break;
        all += (u32)n;
    }
    if (f >= 0)
        os_close(f);
    if (g >= 0)
        os_close(g);
    return same && all > 0;
}

/* What a crash now would leave of the document at path, as another one: its
 * file and its journal. */
static void wt_crash_copy(const char *path, const char *to)
{
    char from[GUS_PATH_MAX], side[GUS_PATH_MAX];
    Doc *doc = wt_win()->d->doc;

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

static void wt_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC", term[] = "GUSTERM=vt100";

    putenv(tz);
    putenv(term);
#endif
    dt_main(argc, argv);
    /* Not every test uses all of this. */
    (void)wt_open_mem;
    (void)wt_open_tty;
    (void)wt_close;
    (void)wt_pause;
    (void)wt_cmd;
    (void)wt_cmd_num;
    (void)wt_type;
    (void)wt_lost;
    (void)wt_text;
    (void)wt_sel;
    (void)wt_fill;
    (void)wt_write;
    (void)wt_exists;
    (void)wt_read;
    (void)wt_same;
    (void)wt_crash_copy;
}

#endif
