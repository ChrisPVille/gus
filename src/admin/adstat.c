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
 *
 * Counting a command is an addition; a typed letter is not even looked at, and
 * nothing here reads the clock for a key. Waits are those somebody has timed
 * anyway: opening a document, and what showed a progress box. The file is
 * written in idle time and at the end.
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
static u32 open_at, saved_at, second_at;
static u16 last_cmd;
static u8 changed;              /* something was counted since the last save */
u32 ad_stats_every = 600000UL;
u16 ad_stats_pause = 3000;      /* ms without a key before the file is made */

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

static void waited(u32 ms)
{
    changed = 1;
    if (ms >= WAIT_MS)
        add_wait(st, ms, last_cmd);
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
    changed = 0;
}

static void watch(int what, u32 n, const char *path)
{
    if (st == NULL)
        return;
    switch (what) {
    case TUI_W_CMD:
        last_cmd = (u16)n;
        changed = 1;
        if (last_cmd <= st->ncmd && st->cmd[last_cmd] < 0xFFFF)
            st->cmd[last_cmd]++;
        break;
    case TUI_W_TASK:
        waited(n);
        break;
    case TUI_W_OPEN:
        open_at = os_ticks();
        break;
    case TUI_W_OPENED:
        n = os_ticks() - open_at;
        waited(n);
        add_open(path, n);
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

/* Reading the file, some lines at a time. */
typedef struct In {
    OsFile f;                   /* below 0: closed */
    IoRd r;
    u8 buf[256];
} In;

static void in_close(In *in)
{
    if (in->f >= 0)
        os_close(in->f);
    in->f = -1;
}

/* GE_NOTFOUND: there is none. */
static int in_open(In *in)
{
    char path[GUS_PATH_MAX], text[40];
    int rc = app_config_path(path, sizeof path, "stats.txt"), cut;

    in->f = -1;
    if (rc != GE_OK)
        return rc;
    in->f = os_open(path, OS_RD);
    if (in->f < 0)
        return (int)in->f;
    io_rd_file(&in->r, in->f, in->buf, sizeof in->buf);
    if (io_get_line(&in->r, text, sizeof text, &cut) < 0 ||
        strcmp(text, "%gus stats 1") != 0) {
        in_close(in);
        return GE_FORMAT;
    }
    return GE_OK;
}

/* Adds what the next lines have. 1: there may be more; 0: closed. */
static int in_some(In *in, Stats *s, int lines)
{
    char text[100];
    int cut;

    for (; lines > 0; lines--) {
        if (io_get_line(&in->r, text, sizeof text, &cut) < 0) {
            in_close(in);
            return 0;
        }
        take(s, text);
    }
    return 1;
}

/* The lines of the file, numbered: the head, the documents, the waits, the
 * commands. Returns 0 if a line has nothing to say. */
#define WAIT_LINE (1 + KINDS * CLASSES)
#define CMD_LINE (WAIT_LINE + WAITS)        /* command 0, which has none */

static int put_line(const Stats *s, u16 line, IoWr *w)
{
    const Opened *o;
    u16 i, c;

    if (line == 0) {
        io_puts(w, "%gus stats 1\n");
        io_printf(w, "since %lu\nsessions %u %lu\nmemory %lu\n",
                  (unsigned long)s->since, (unsigned)s->sessions,
                  (unsigned long)s->seconds, (unsigned long)s->peak);
    } else if (line < WAIT_LINE) {
        o = &s->open[(line - 1) / CLASSES];
        c = (u16)((line - 1) % CLASSES);
        if (o->n[c] == 0)
            return 0;
        io_printf(w, "open %s %u %u %lu %u\n", o->kind, (unsigned)c,
                  (unsigned)o->n[c], (unsigned long)o->ms[c],
                  (unsigned)o->most[c]);
    } else if (line < CMD_LINE) {
        i = (u16)(line - WAIT_LINE);
        if (s->wait[i].ms == 0)
            return 0;
        io_printf(w, "wait %lu %s\n", (unsigned long)s->wait[i].ms,
                  s->wait[i].cmd ? tui_cmd_name(s->wait[i].cmd) : "-");
    } else {
        i = (u16)(line - CMD_LINE);
        if (i == 0 || s->cmd[i] == 0)
            return 0;
        io_printf(w, "cmd %s %u\n", tui_cmd_name(i), (unsigned)s->cmd[i]);
    }
    return 1;
}

/* ---- saving ----
 * In slices, for idle time: a line takes the 68010 about 3 ms to read or to
 * write. Making the file and giving it its name wait for the disk, 60 and 150
 * ms that cannot be divided: they come after a longer pause. What was
 * counted stays in st until the file is there; if more is counted meanwhile,
 * the work begins again.
 * The file gets its name when it is complete, but nobody waits until it is on
 * the disk: that takes the 68010 0.3 s, and a crash may cost the counts. Its
 * first name is its own, for gus.ini may be saved between two slices. */
#define SLICE 2                 /* lines */
#define PIECE 512               /* bytes written at a time */
#define TMP "stats.tmp"
#define LINE_ROOM 64             /* bytes of a line, and 3 such for the head */

typedef struct Job {
    Stats *s;                   /* st and what the file has */
    In in;
    char *text;                 /* what will be in the file, or NULL */
    IoWr w;
    u16 line;
    u8 opened;                  /* in was looked for */
    OsFile out;                 /* below 0: not open */
    u16 put;                    /* bytes of text in it */
    u8 made, named;             /* there is a stats.tmp; it is ready */
} Job;

static Job *job;

static void job_drop(void)
{
    char tmp[GUS_PATH_MAX];

    if (job == NULL)
        return;
    in_close(&job->in);
    if (job->out >= 0)
        os_close(job->out);
    if (job->made && app_config_path(tmp, sizeof tmp, TMP) == GE_OK)
        os_remove(tmp);
    mem_pfree(job->text);
    mem_pfree(job->s);
    mem_pfree(job);
    job = NULL;
}

static int job_begin(void)
{
    const u32 now = os_ticks();

    job_drop();
    saved_at = now;
    st->seconds += (now - second_at) / 1000;
    second_at += (now - second_at) / 1000 * 1000;
    st->peak = mem_peak();
    job = (Job *)mem_pcalloc(sizeof *job);
    if (job == NULL)
        return GE_NOMEM;
    job->in.f = job->out = -1;
    job->s = make();
    if (job->s == NULL) {
        job_drop();
        return GE_NOMEM;
    }
    memcpy(job->s, st, sizeof *st + st->ncmd * sizeof(u16));
    changed = 0;
    return GE_OK;
}

/* Room for the text of the file. */
static int text_begin(void)
{
    u32 size = 4 * LINE_ROOM;
    u16 i;

    for (i = 1; i <= CMD_LINE; i++)
        size += LINE_ROOM;
    for (i = 1; i <= job->s->ncmd; i++)
        size += job->s->cmd[i] > 0 ? LINE_ROOM : 0;
    if (size > 32000)
        size = 32000;
    job->text = (char *)mem_palloc((u16)size);
    if (job->text == NULL)
        return GE_NOMEM;
    io_wr_mem(&job->w, (u8 *)job->text, (u16)size);
    return GE_OK;
}

/* The next call for the file. 1: there is more to do. */
static int write_file(void)
{
    char tmp[GUS_PATH_MAX], path[GUS_PATH_MAX];
    OsStat is, was;
    int rc = io_wr_err(&job->w);
    u16 n;

    if (rc == GE_OK)
        rc = app_config_path(tmp, sizeof tmp, TMP);
    if (rc == GE_OK)
        rc = app_config_path(path, sizeof path, "stats.txt");
    if (rc != GE_OK)
        return rc;
    if (!job->made) {
        job->out = os_open(tmp, OS_WR | OS_CREATE | OS_TRUNC);
        if (job->out < 0)
            return (int)job->out;
        job->made = 1;
        return 1;
    }
    if (job->put < job->w.len) {
        n = (u16)GUS_MIN(job->w.len - job->put, PIECE);
        rc = os_write(job->out, job->text + job->put, n);
        job->put = (u16)(job->put + n);
        return rc < 0 ? rc : 1;
    }
    if (job->out >= 0) {
        rc = os_close(job->out);
        job->out = -1;
        return rc == GE_OK ? 1 : rc;
    }
    if (!job->named) {          /* what the user made private stays private */
        job->named = 1;
        if (os_stat(path, &was) == GE_OK && os_stat(tmp, &is) == GE_OK &&
            was.perm == is.perm)
            return 1;
        rc = os_copy_mode(path, tmp);
        return rc == GE_OK || rc == GE_NOTFOUND ? 1 : rc;
    }
    rc = os_rename(tmp, path);
    if (rc == GE_OK)
        job->made = 0;
    return rc;
}

/* One slice. 1: there is more to do. */
#define TEXT_END (CMD_LINE + job->s->ncmd + 1)

static int job_step(void)
{
    const u16 end = (u16)TEXT_END;
    int n = 0;

    if (!job->opened) {
        job->opened = 1;
        n = in_open(&job->in);
        return n == GE_OK || n == GE_NOTFOUND || n == GE_FORMAT ? 1 : n;
    }
    if (job->in.f >= 0)
        return in_some(&job->in, job->s, SLICE) >= 0;
    if (job->text == NULL) {
        n = text_begin();
        return n == GE_OK ? 1 : n;
    }
    if (job->line >= end)
        return write_file();
    while (job->line < end && n < SLICE)
        n += put_line(job->s, job->line++, &job->w);
    return 1;
}

/* The end of a job, or of an attempt. */
static int job_end(int rc)
{
    job_drop();
    if (rc == GE_OK)
        nothing();
    else
        changed = 1;
    return rc;
}

int ad_stats_save(void)
{
    int rc;

    if (st == NULL)
        return GE_OK;
    rc = job_begin();
    if (rc == GE_OK)
        while ((rc = job_step()) > 0)
            ;
    return job_end(rc);
}

/* Nothing of this while the user types: tui_quiet() and tui_clock() use the
 * time the event loop has read. */
int ad_stats_idle(void *ctx)
{
    int rc;

    (void)ctx;
    if (st == NULL || (job == NULL && !changed) || !tui_quiet())
        return 0;
    if (job != NULL && !changed) {
        if (job->line >= TEXT_END && !tui_paused(ad_stats_pause))
            return 0;
        rc = job_step();
    } else if (job != NULL || tui_clock() - saved_at >= ad_stats_every)
        rc = job_begin() == GE_OK ? 1 : GE_NOMEM;
    else
        return 0;
    if (rc <= 0)
        (void)job_end(rc);
    return rc > 0;
}

/* ================= on, off, and what was found ================= */

int ad_stats_on(void)
{
    return gus_stricmp(app_setting("stats", "on"), "off") != 0;
}

int ad_stats_start(void)
{
    if (st != NULL)
        return GE_OK;
    st = make();
    if (st == NULL)
        return GE_NOMEM;
    st->sessions = 1;
    last_cmd = 0;
    changed = 0;
    saved_at = second_at = os_ticks();
    tui_watch = watch;
    return GE_OK;
}

void ad_stats_drop(void)
{
    job_drop();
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
    job_drop();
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
    Stats *s;
    const Opened *o;
    In *in;
    char day[11];
    GusDate d;
    u16 i, c, best;
    int rc;

    rc = ad_stats_save();
    if (rc != GE_OK)
        return rc;
    s = make();
    in = (In *)mem_palloc(sizeof *in);
    rc = s == NULL || in == NULL ? GE_NOMEM : in_open(in);
    while (rc == GE_OK && in_some(in, s, SLICE))
        ;
    mem_pfree(in);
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
