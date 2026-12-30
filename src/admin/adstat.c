/* adstat.c -- usage statistics (AD-8). What is counted since the last save is
 * in memory; saving adds it to <config>/stats.txt:
 *
 *   %gus stats 1
 *   since 1798599090
 *   sessions 12 34567               number, seconds
 *   memory 181234                   most bytes in use
 *   open calc 2 14 5200 900         module, size class, number, ms in all, most
 *   cmd edit.copy 31
 *   wait 2300 file.save             longest waits, ms and the last command
 */
#include "gusadmin.h"
#include "app_int.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusres.h"
#include "gustui.h"
#include <string.h>

#define KINDS 12
#define CLASSES 5
#define WAITS 8
#define WAIT_MS 500U            /* shorter ones are not noted */
#define SAVE_MS 600000UL        /* every 10 minutes, for a crash */

typedef struct Opened {
    char kind[10];              /* the name of the module */
    u16 n[CLASSES], most[CLASSES];
    u32 ms[CLASSES];
} Opened;

typedef struct Stats {
    u32 since, seconds, peak;
    u16 sessions, ncmd;
    Opened open[KINDS];
    struct {
        u32 ms;
        u16 cmd;                /* 0: typing, or something else */
    } wait[WAITS];
    u16 cmd[1];                 /* ncmd + 1 */
} Stats;

static Stats *st;               /* since the last save; NULL: off */
static u32 input_at, open_at, saved_at, second_at;
static u16 last_cmd;

static Stats *make(void)
{
    const u16 n = tui_cmd_count();
    Stats *s = (Stats *)mem_pcalloc((u16)(sizeof *s + n * sizeof(u16)));

    if (s != NULL) {
        s->ncmd = n;
        s->since = os_time();
    }
    return s;
}

static u16 more(u16 a, u32 b)
{
    return (u16)(b > (u32)(0xFFFF - a) ? 0xFFFF : a + b);
}

/* ================= counting ================= */

static void add_wait(Stats *s, u32 ms, u16 cmd)
{
    int i, least = 0;

    for (i = 0; i < WAITS; i++) {
        if (s->wait[i].cmd == cmd && s->wait[i].ms > 0) {
            least = i;                  /* one for each command */
            break;
        }
        if (s->wait[i].ms < s->wait[least].ms)
            least = i;
    }
    if (ms > s->wait[least].ms) {
        s->wait[least].ms = ms;
        s->wait[least].cmd = cmd;
    }
}

static Opened *kind_of(Stats *s, const char *name)
{
    int i;

    for (i = 0; i < KINDS; i++) {
        if (s->open[i].kind[0] == 0)
            gus_strlcpy(s->open[i].kind, name, sizeof s->open[i].kind);
        if (gus_strnicmp(s->open[i].kind, name,
                         sizeof s->open[i].kind - 1) == 0)
            return &s->open[i];
    }
    return NULL;
}

static void add_open(const char *path, u32 ms)
{
    static const u32 limits[CLASSES - 1] = { 4096, 32768UL, 131072UL,
                                             1048576UL };
    const GusModule *m = app_module_for(path);
    Opened *o = m != NULL ? kind_of(st, m->name) : NULL;
    OsStat s;
    int c = 0;

    if (o == NULL || os_stat(path, &s) != GE_OK)
        return;
    while (c < CLASSES - 1 && s.size >= limits[c])
        c++;
    o->n[c] = more(o->n[c], 1);
    o->ms[c] += ms;
    o->most[c] = GUS_MAX(o->most[c], more(0, ms));
}

/* Counts from 0 again. */
static void nothing(void)
{
    memset(st->open, 0, sizeof st->open);
    memset(st->wait, 0, sizeof st->wait);
    memset(st->cmd, 0, (u16)((st->ncmd + 1) * sizeof(u16)));
    st->sessions = 0;
    st->seconds = 0;
}

static void watch(int what, u16 cmd, const char *path)
{
    const u32 now = os_ticks();

    if (st == NULL)
        return;
    switch (what) {
    case TUI_W_INPUT:
        input_at = now;
        last_cmd = 0;
        break;
    case TUI_W_CMD:
        last_cmd = cmd;
        if (cmd <= st->ncmd)
            st->cmd[cmd] = more(st->cmd[cmd], 1);
        break;
    case TUI_W_REST:
        if (now - input_at >= WAIT_MS)
            add_wait(st, now - input_at, last_cmd);
        if (now - saved_at >= SAVE_MS)
            (void)ad_stats_save();
        break;
    case TUI_W_OPEN:
        open_at = now;
        break;
    case TUI_W_OPENED:
        add_open(path, now - open_at);
        break;
    case TUI_W_END:
        (void)ad_stats_save();
        ad_stats_drop();
        break;
    }
}

/* ================= the file ================= */

/* The next word of a line, which ends there. */
static char *word(char **p)
{
    char *s = *p, *e;

    while (*s == ' ')
        s++;
    for (e = s; *e && *e != ' '; e++)
        ;
    *p = *e ? e + 1 : e;
    *e = 0;
    return s;
}

static u32 number(char **p)
{
    const char *s = word(p);
    u32 n = 0;

    for (; gus_isdigit((u8)*s); s++)
        n = n * 10 + (u32)(*s - '0');
    return n;
}

static void take(Stats *s, char *line)
{
    char *p = line, *what = word(&p), *name;
    Opened *o;
    u32 n, ms;
    u16 c;

    if (strcmp(what, "since") == 0) {
        s->since = number(&p);
    } else if (strcmp(what, "sessions") == 0) {
        s->sessions = more(s->sessions, number(&p));
        s->seconds += number(&p);
    } else if (strcmp(what, "memory") == 0) {
        n = number(&p);
        s->peak = GUS_MAX(s->peak, n);
    } else if (strcmp(what, "cmd") == 0) {
        c = tui_cmd_find(word(&p));     /* 0: of another version */
        if (c != 0 && c <= s->ncmd)
            s->cmd[c] = more(s->cmd[c], number(&p));
    } else if (strcmp(what, "wait") == 0) {
        ms = number(&p);
        add_wait(s, ms, tui_cmd_find(word(&p)));
    } else if (strcmp(what, "open") == 0) {
        name = word(&p);
        o = kind_of(s, name);
        c = (u16)number(&p);
        if (o != NULL && c < CLASSES) {
            o->n[c] = more(o->n[c], number(&p));
            o->ms[c] += number(&p);
            n = number(&p);
            o->most[c] = GUS_MAX(o->most[c], more(0, n));
        }
    }
}

/* Adds what the file has. GE_NOTFOUND: there is none. */
static int load(Stats *s)
{
    char path[GUS_PATH_MAX], text[100];
    u8 buf[256];
    OsFile f;
    IoRd r;
    int rc = app_config_path(path, sizeof path, "stats.txt"), n, cut;

    if (rc != GE_OK)
        return rc;
    f = os_open(path, OS_RD);
    if (f < 0)
        return (int)f;
    io_rd_file(&r, f, buf, sizeof buf);
    if (io_get_line(&r, text, sizeof text, &cut) < 0 ||
        strcmp(text, "%gus stats 1") != 0)
        rc = GE_FORMAT;
    while (rc == GE_OK && (n = io_get_line(&r, text, sizeof text, &cut)) >= 0)
        take(s, text);
    os_close(f);
    return rc;
}

static void put(const Stats *s, IoWr *w)
{
    const Opened *o;
    u16 i, c;

    io_puts(w, "%gus stats 1\n");
    io_printf(w, "since %lu\nsessions %u %lu\nmemory %lu\n",
              (unsigned long)s->since, (unsigned)s->sessions,
              (unsigned long)s->seconds, (unsigned long)s->peak);
    for (i = 0; i < KINDS; i++)
        for (c = 0, o = &s->open[i]; c < CLASSES; c++)
            if (o->n[c] > 0)
                io_printf(w, "open %s %u %u %lu %u\n", o->kind, (unsigned)c,
                          (unsigned)o->n[c], (unsigned long)o->ms[c],
                          (unsigned)o->most[c]);
    for (i = 0; i < WAITS; i++)
        if (s->wait[i].ms > 0)
            io_printf(w, "wait %lu %s\n", (unsigned long)s->wait[i].ms,
                      s->wait[i].cmd ? tui_cmd_name(s->wait[i].cmd) : "-");
    for (i = 1; i <= s->ncmd; i++)
        if (s->cmd[i] > 0)
            io_printf(w, "cmd %s %u\n", tui_cmd_name(i), (unsigned)s->cmd[i]);
}

int ad_stats_save(void)
{
    const u32 now = os_ticks();
    AppSave *f;
    Stats *s;
    int rc;

    if (st == NULL)
        return GE_OK;
    saved_at = now;
    st->seconds += (now - second_at) / 1000;
    second_at += (now - second_at) / 1000 * 1000;
    st->peak = mem_peak();
    s = make();
    if (s == NULL)
        return GE_NOMEM;
    memcpy(s, st, sizeof *s + s->ncmd * sizeof(u16));
    rc = load(s);
    if (rc == GE_NOTFOUND || rc == GE_FORMAT)
        rc = GE_OK;
    f = rc == GE_OK ? app_save_begin("stats.txt", &rc) : NULL;
    if (f != NULL) {
        put(s, &f->w);
        rc = app_save_end(f);
    }
    mem_pfree(s);
    if (rc == GE_OK)
        nothing();
    return rc;
}

/* ================= on, off, and what was found ================= */

int ad_stats_on(void)
{
    return gus_stricmp(app_setting("stats", "off"), "on") == 0;
}

int ad_stats_start(void)
{
    if (st != NULL)
        return GE_OK;
    st = make();
    if (st == NULL)
        return GE_NOMEM;
    st->sessions = 1;
    input_at = saved_at = second_at = os_ticks();
    tui_watch = watch;
    return GE_OK;
}

void ad_stats_drop(void)
{
    mem_pfree(st);
    st = NULL;
    tui_watch = NULL;
}

int ad_stats_set(int on)
{
    int rc = app_setting_set("stats", on ? "on" : "off");

    if (rc == GE_OK && on)
        rc = ad_stats_start();
    else if (st != NULL)
        watch(TUI_W_END, 0, NULL);
    return rc;
}

int ad_stats_reset(void)
{
    char path[GUS_PATH_MAX];
    int rc = app_config_path(path, sizeof path, "stats.txt");

    if (rc == GE_OK)
        rc = os_remove(path);
    if (st != NULL) {
        nothing();
        st->since = os_time();
        st->sessions = 1;
        second_at = os_ticks();
        mem_peak_reset();
    }
    return rc == GE_NOTFOUND ? GE_OK : rc;
}

static void say_ms(IoWr *w, u32 ms)
{
    io_printf(w, "%lu.%lu s", (unsigned long)(ms / 1000),
              (unsigned long)(ms % 1000 / 100));
}

int ad_stats_print(IoWr *w)
{
    static const u16 sizes[CLASSES] = {
        STR_AD_SIZE0, STR_AD_SIZE1, STR_AD_SIZE2, STR_AD_SIZE3, STR_AD_SIZE4
    };
    Stats *s = make();
    const Opened *o;
    char day[11];
    GusDate d;
    u16 i, c, best;
    int rc;

    if (s == NULL)
        return GE_NOMEM;
    rc = st != NULL ? ad_stats_save() : GE_OK;
    if (rc == GE_OK)
        rc = load(s);
    if (rc != GE_OK) {
        mem_pfree(s);
        if (rc == GE_NOTFOUND)
            io_puts(w, tui_str(STR_AD_NOTHING));
        return rc == GE_NOTFOUND ? GE_OK : rc;
    }
    gus_date_from_time(s->since + (u32)os_tz_offset(s->since), &d);
    gus_fmt_date(day, &d);
    io_printf(w, tui_str(STR_AD_SINCE), day, (unsigned)s->sessions,
              (unsigned long)(s->seconds / 3600),
              (unsigned)(s->seconds / 60 % 60));
    io_printf(w, tui_str(STR_AD_MEMORY), (unsigned long)(s->peak / 1024));
    io_puts(w, tui_str(STR_AD_OPENED));
    for (i = 0; i < KINDS; i++)
        for (c = 0, o = &s->open[i]; c < CLASSES; c++) {
            if (o->n[c] == 0)
                continue;
            io_printf(w, "  %-9s %-15s %5u  ", o->kind, tui_str(sizes[c]),
                      (unsigned)o->n[c]);
            say_ms(w, o->ms[c] / o->n[c]);
            io_puts(w, " / ");
            say_ms(w, o->most[c]);
            io_putc(w, '\n');
        }
    io_puts(w, tui_str(STR_AD_WAITS));
    for (i = 0; i < WAITS; i++) {
        for (best = c = 0; c < WAITS; c++)
            if (s->wait[c].ms > s->wait[best].ms)
                best = c;
        if (s->wait[best].ms == 0)
            break;
        io_puts(w, "  ");
        say_ms(w, s->wait[best].ms);
        io_printf(w, "  %s\n", s->wait[best].cmd
                  ? tui_cmd_name(s->wait[best].cmd) : tui_str(STR_AD_TYPING));
        s->wait[best].ms = 0;
    }
    io_puts(w, tui_str(STR_AD_COMMANDS));
    for (;;) {
        for (best = 0, i = 1; i <= s->ncmd; i++)
            if (s->cmd[i] > (best ? s->cmd[best] : 0))
                best = i;
        if (best == 0)
            break;
        io_printf(w, "  %5u  %s\n", (unsigned)s->cmd[best],
                  tui_cmd_name(best));
        s->cmd[best] = 0;
    }
    mem_pfree(s);
    return io_wr_err(w);
}
