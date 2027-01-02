/* appmain.c -- the session: command line, start, end, notifications. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusdoc.h"
#include "gusos.h"
#include "app_int.h"
#include "tui_dlg.h"
#include "appclip.h"
#include "appprint.h"
#include "appacc.h"
#include "appparts.h"
#include "appremote.h"
#include "gusform.h"
#include "tui_int.h"
#include "gusres.h"
#include <stdarg.h>
#include <string.h>

#define MEM_LEAST 98304UL       /* less is not worth starting with */

/* CONTRACT NOTE: gusos has no call to set an environment variable, but the
 * serial driver takes the terminal type from one. This is the only use of a
 * libc function that docs/CODING.md does not list; both C libraries have
 * it. */
extern int putenv(char *);

/* ================= the command line ================= */

/* The module a program name such as "/usr/bin/guswrite" or "GUSCALC.EXE"
 * asks for, NULL if none. */
static const GusModule *by_program(const char *argv0)
{
    char name[24];
    const char *base = os_path_base(argv0);
    u16 n;

    if (gus_strnicmp(base, "gus", 3) != 0)
        return NULL;
    base += 3;
    for (n = 0; base[n] && base[n] != '.' && n < sizeof name - 1; n++)
        name[n] = base[n];
    name[n] = 0;
    return n ? app_module(name) : NULL;
}

/* Whether a word after the module's name asks for a list without a screen:
 * these make a line for login scripts (CL-8). */
static int lists(const GusModule *m, const char *word)
{
    static const char *const words[] = {
        "today", "tomorrow", "week", "agenda"
    };
    u16 i;

    if (strcmp(m->name, "cal") != 0)
        return 0;
    for (i = 0; i < GUS_COUNT(words); i++)
        if (strcmp(word, words[i]) == 0)
            return 1;
    return 0;
}

void app_parse(AppArgs *a, int argc, char **argv)
{
    int i, batch = 0;

    memset(a, 0, sizeof *a);
    a->mode = APP_RUN;
    a->first = 1;
    a->mod = argc > 0 && argv[0] != NULL ? by_program(argv[0]) : NULL;
    if (a->mod == NULL && argc > 1) {
        if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
            a->mode = APP_HELP;
            return;
        }
        if (strcmp(argv[1], "--version") == 0) {
            a->mode = APP_VERSION;
            return;
        }
        a->mod = app_module(argv[1]);
        if (a->mod != NULL)
            a->first = 2;
    }
    for (i = a->first; i < argc && !batch; i++)
        if (strncmp(argv[i], "--", 2) == 0) {
            batch = 1;
            a->bad = argv[i];
        }
    if (a->mod != NULL && a->first < argc && lists(a->mod, argv[a->first]))
        batch = 1;
    /* A command, not a program with windows: gus dump. */
    if (a->mod != NULL && a->mod->open == NULL)
        batch = 1;
    if (!batch)
        return;
    a->mode = a->mod == NULL ? APP_BAD :
        a->mod->batch == NULL ? APP_NOBATCH : APP_BATCH;
}

/* ================= output without a screen ================= */

/* Writes a text; lines end as the system wants it. */
static void say(OsFile f, const char *s)
{
    u16 n;

    while (*s) {
        for (n = 0; s[n] && s[n] != '\n'; n++)
            ;
        os_write(f, s, n);
        s += n;
        if (*s == '\n') {
            os_write(f, os_names_83() ? "\r\n" : "\n",
                     (u16)(os_names_83() ? 2 : 1));
            s++;
        }
    }
}

static void complain(const char *fmt, const char *what)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, fmt, what);
    say(OS_STDERR, buf);
}

static int show_help(void)
{
    char line[80];
    int i;

    say(OS_STDOUT, tui_str(STR_USAGE));
    for (i = 0; gus_modules[i]->name != NULL; i++) {
        if (!app_module_there(gus_modules[i]))
            continue;
        gus_fmt(line, sizeof line, "  %-8s %s\n", gus_modules[i]->name,
                gus_modules[i]->title);
        say(OS_STDOUT, line);
    }
    return 0;
}

static int show_version(void)
{
    say(OS_STDOUT, "GUS " GUS_VERSION_STR "\n");
    return 0;
}

/* ================= the session ================= */

static u32 note_time[APP_NOTES], note_count;
static char *notes[APP_NOTES];  /* newest first */

const char *app_note(int i)
{
    return i >= 0 && i < APP_NOTES ? notes[i] : NULL;
}

u32 app_note_time(int i)
{
    return note_time[i];
}

u32 app_note_count(void)
{
    return note_count;
}

void app_notes_clear(void)
{
    int i;

    for (i = 0; i < APP_NOTES; i++) {
        mem_pfree(notes[i]);
        notes[i] = NULL;
    }
    note_count++;
}

void app_note_keep(const char *text)
{
    u16 n;
    char *s;

    text += *text == '!';       /* see tui_status_msg() */
    n = (u16)(strlen(text) + 1);
    s = (char *)mem_palloc(n);
    if (s == NULL)
        return;
    memcpy(s, text, n);
    mem_pfree(notes[APP_NOTES - 1]);
    memmove(notes + 1, notes, (APP_NOTES - 1) * sizeof notes[0]);
    notes[0] = s;
    memmove(note_time + 1, note_time, (APP_NOTES - 1) * sizeof note_time[0]);
    note_time[0] = os_time();
    note_count++;
}

void app_notify(const char *text)
{
    tui_status_msg(text);
    tui_status_hold();
    app_note_keep(text);
}

void app_notifyf(const char *fmt, ...)
{
    char buf[160];
    va_list ap;

    va_start(ap, fmt);
    gus_vfmt(buf, sizeof buf, fmt, ap);
    va_end(ap);
    app_notify(buf);
}

void app_reset(void)
{
    app_notes_clear();
    app_clip_forget();
    app_acc_forget();
    app_settings_free();
    app_recent_free();
    app_remind_reset();
    app_modules_reset();
    app_kept_free();
    tui_file_at(NULL);
    app_no_file = 0;
}

/* Passes the setting "term" on to the serial driver, unless the user has
 * set $GUSTERM for this session. */
static void set_term(void)
{
    static char env[40];        /* stays part of the environment */
    const char *term = app_setting("term", "auto"), *now;

    now = os_getenv("GUSTERM");
    if (gus_stricmp(term, "linear") == 0 && (now == NULL || *now == 0))
        tui_linear = 1;         /* on DOS there is no variable to set */
    if (gus_stricmp(term, "auto") == 0 || (now != NULL && *now) ||
        strlen(term) > sizeof env - 9)
        return;
    gus_fmt(env, sizeof env, "GUSTERM=%s", term);
    putenv(env);
}

#ifndef GUS_DOS
/* 1 or 2 if a setting has one of the two values, else 0: SCR_FLOW_*, TUI_ESC_*. */
static int one_of(const char *value, const char *a, const char *b)
{
    return gus_stricmp(value, a) == 0 ? 1 : gus_stricmp(value, b) == 0 ? 2 : 0;
}
#endif

static void set_charset(void)
{
    (void)scr_charset_set(app_setting("screen.charset", "auto"));
    scr_marks_set(app_setting_num("screen.marks", 1) != 0);
}

void app_apply_look(void)
{
    const ScrCaps *c = scr_caps();

    if (tui_theme_set(app_setting("theme", "auto")) != GE_OK)
        tui_theme_set(c->colors ? "blue" : "mono");
#ifndef GUS_DOS
    scr_tty_flow(one_of(app_setting("flow", "auto"), "on", "off"));
    tui_esc_set(one_of(app_setting("esc", "auto"), "prefix", "plain"));
#endif
    if (tui_keymap_set(app_setting("keymap", "auto")) != GE_OK)
        tui_keymap_set("modern");       /* "auto" */
    tui_date_dmy = app_setting("date.order", "")[0] == 'd';
    set_charset();
}

/* Start-up reserves the working memory; making it resident takes seconds
 * on a CMMC-68 and is done here, a page at a time (DR-15). */
static int warm_idle(void *ctx)
{
    int n = 3;                  /* the way round the loop costs as much */

    (void)ctx;
    if (app_printing())         /* the user waits for that; a tick asks again */
        return 0;
    while (mem_warm())
        if (--n == 0)
            return 1;
    return 0;
}

static int recent_idle(void *ctx)
{
    (void)ctx;
    if (tui_ctrl_w) {
        tui_ctrl_w = 0;
        app_key_note(APP_NOTE_CLOSE);
    }
    if (app_recent_due() && tui_resting())
        app_recent_flush();
    app_remind_look();
    return doc_rem_on ? app_remote_idle() : 0;
}

/* A box for what the document service does in the foreground. */
int app_doc_progress(int what, u16 permille)
{
    static u8 open;

    if (permille >= 1000) {
        if (open)
            tui_progress_end();
        open = 0;
        return 0;
    }
    if (!open)
        tui_progress_begin(tui_str(what == DOC_P_OPEN ? STR_DOC_OPEN
                                   : what == DOC_P_RESYNC || what >= DOC_P_MERGE
                                         ? STR_DOC_SHARED
                                   : STR_DOC_SAVE),
                           tui_str(what == DOC_P_SAVE ? STR_DOC_SAVING
                                   : what == DOC_P_OPEN ? STR_DOC_READING
                                   : what == DOC_P_REPLAY ? STR_DOC_REPLAY
                                   : what == DOC_P_VERSION ? STR_DOC_VERSION
                                   : what == DOC_P_RESYNC ? STR_DOC_RESYNC
                                   : what == DOC_P_MERGE ? STR_DOC_MERGE
                                   : what == DOC_P_JOIN ? STR_DOC_JOIN
                                   : STR_DOC_SHRINK));
    open = 1;
    return tui_progress_update(permille) != GE_OK;
}

int app_start(const ScrDriver *drv)
{
    const GusModule *desk = app_module("desk");
    const int asked = tui_linear;       /* gus --linear */
    int r;

    set_term();
    set_charset();
    r = tui_init(drv);
    if (r != GE_OK)
        return r;
    app_apply_look();
    if (tui_linear && !asked)           /* by a setting, and maybe by mistake */
        app_key_note(APP_NOTE_LINES);
    tui_file_names(app_title, app_make_name);
    r = desk != NULL ? app_new("desk") : GE_OK;
    if (r != GE_OK) {
        tui_shutdown();
        return r;
    }
    tui_update();
    tui_idle_add(recent_idle, NULL);
    tui_idle_add(warm_idle, NULL);
    app_clip_open();
    tui_field_clip(app_clip_line_put, app_clip_line_get);
    tui_idle_add(app_clip_idle, NULL);
    app_docs_start();
    app_print_init();
    app_acc_init();
    return GE_OK;
}

void app_find_fpu(void)
{
    static FmArith unit;
    const FmArith *card;

    if (gus_stricmp(app_setting("fpu", "auto"), "off") == 0)
        return;     /* called only when a formula is first evaluated */
    card = os_fpu_arith();
    if (card == NULL)
        return;
    unit = *card;
    if (gus_stricmp(app_setting("fpu.functions", "on"), "off") == 0) {
        unit.func = NULL;
        unit.power = NULL;
    }
    fm_arith_set(&unit);
}

static int run_session(const AppArgs *a, int argc, char **argv)
{
    int r = app_start(NULL), i;

    app_no_file = a->first >= argc;
    if (r != GE_OK) {
        complain(tui_str(STR_NO_SCREEN), "");
        return 1;
    }
    if (a->mod != NULL && a->first >= argc &&
        gus_stricmp(a->mod->name, "desk") != 0 && !app_unsaved_offer(a->mod))
        app_new(a->mod->name);
    for (i = a->first; i < argc; i++) {
        if (app_remote_open(argv[i]))
            continue;
        if (a->mod != NULL && a->mod != app_module("desk"))
            app_open_in(a->mod, argv[i]);
        else
            app_open(argv[i]);
    }
    /* Leaving goes through the command app.quit, which asks every window
     * first. A negative code means that the terminal is gone. */
    if (app_module("admin") != NULL)
        app_module_use(app_module("admin"));    /* counts from now on */
#ifndef GUS_DOS
    if (tui_esc_first() && !tui_linear && !tui_status_said())
        app_key_note(APP_NOTE_ESC);
#endif
    r = tui_run();
    if (tui_watch != NULL)
        tui_watch(TUI_W_END, 0, NULL);
    app_print_drop();
    app_docs_end();
    app_clip_close();
    tui_shutdown();                     /* closes what is open */
    app_remote_end();
    return r < 0 ? 1 : r;
}

static int run_batch(const AppArgs *a, int argc, char **argv)
{
    static char name[24];
    int r = app_module_use(a->mod);

    if (r != GE_OK) {
        complain(tui_str(STR_NO_MEMORY), "");
        return 1;
    }
    /* argv[first - 1] is the program or the module name. */
    gus_strlcpy(name, a->mod->name, sizeof name);
    argv[a->first - 1] = name;
    app_docs_types();
    return a->mod->batch(argc - a->first + 1, argv + a->first - 1);
}

static u16 swap_limit(void)
{
    const char *s = os_getenv("GUSSWAP");
    i32 n = 2048;

    if (s != NULL && *s && gus_atoi(s, &n) <= 0)
        n = 0;
    return (u16)GUS_MIN(GUS_MAX(n, 0), 2048);
}

/* "gus --linear ...": linear mode (TK-15) for this session. */
static int take_linear(int argc, char **argv)
{
    int i;

    if (argc < 2 || strcmp(argv[1], "--linear") != 0)
        return argc;
    tui_linear = 1;
    for (i = 1; i + 1 < argc; i++)
        argv[i] = argv[i + 1];
    argv[argc - 1] = NULL;
    return argc - 1;
}

int app_main(int argc, char **argv)
{
    AppArgs a;
    int r;

    argc = take_linear(argc, argv);
    app_parse(&a, argc, argv);
    switch (a.mode) {
    case APP_HELP:
        return show_help();
    case APP_VERSION:
        return show_version();
    case APP_BAD:
        complain(tui_str(STR_BAD_OPTION), a.bad);
        return 2;
    case APP_NOBATCH:
        complain(tui_str(STR_NO_BATCH), a.mod->name);
        return 2;
    }
    if (mem_init(os_mem_budget(), MEM_LEAST, 0) != GE_OK) {
        complain(tui_str(STR_NO_MEMORY), "");
        mem_shutdown();
        return 1;
    }
    /* LT-9. GUSSWAP=off: none; else the most it may take, in KB. */
    if (os_names_83())
        mem_swap_start(swap_limit());
    fm_arith_find(app_find_fpu);
    (void)pr_charset_set(app_setting("print.charset", "auto"));
    io_text_set(app_setting("export.charset", "utf8"));
    r = a.mode == APP_BATCH ? run_batch(&a, argc, argv)
                            : run_session(&a, argc, argv);
    app_reset();
    mem_shutdown();
    return r;
}
