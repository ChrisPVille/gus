/* appremind.c -- reminders that outlast the module that knows of them: the
 * file <config>/remind, one a line,
 *
 *     29710155 cal 2026-12-29 9:15 Dentist
 *
 * the minute (since 1970, in local time), the module, the text. The session
 * looks at the clock and shows what is due, whether or not the module is used
 * in it. A line shown is taken out. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include <string.h>

#define LOOK_MS 5000            /* between looks at the clock */
#define FILE_MAX 12000U
#define TOO_OLD 2880            /* minutes: not worth telling any more */
#define NEVER 0x7FFFFFFFL

static u8 loaded;               /* next is right */
static i32 next = NEVER;        /* the first one in the file */
static i32 told;                /* those up to this minute were shown */
static u32 looked;

static i32 minute(void)
{
    u32 t = os_time();

    return (i32)((t + (u32)os_tz_offset(t)) / 60);
}

/* The file as text, to be freed; "" if there is none. NULL: no memory. */
static char *read_file(void)
{
    char path[GUS_PATH_MAX], *s = (char *)mem_palloc(FILE_MAX + 1);
    OsFile f;
    i16 n = 0;

    if (s == NULL)
        return NULL;
    if (app_config_path(path, sizeof path, "remind") == GE_OK &&
        (f = os_open(path, OS_RD)) >= 0) {
        n = os_read(f, s, FILE_MAX);
        os_close(f);
    }
    s[GUS_MAX(n, 0)] = 0;
    return s;
}

static int write_file(const char *s)
{
    char path[GUS_PATH_MAX];
    u16 n = (u16)strlen(s);
    OsFile f;
    int rc = app_config_path(path, sizeof path, "remind"), rc2;
    i16 k;

    if (rc != GE_OK)
        return rc;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0)
        return (int)f;
    k = n ? os_write(f, s, n) : (i16)0;
    rc2 = os_close(f);
    return k < 0 ? (int)k : rc2;
}

/* The minute of a line, NEVER if it has none. */
static i32 line_time(const char *s)
{
    i32 v;
    int n = gus_atoi(s, &v);

    return n > 0 && s[n] == ' ' ? v : NEVER;
}

/* Behind the line at s. */
static char *line_end(char *s)
{
    while (*s && *s != '\n')
        s++;
    return *s ? s + 1 : s;
}

static void find_next(char *s)
{
    i32 t;

    next = NEVER;
    for (; *s; s = line_end(s)) {
        t = line_time(s);
        next = GUS_MIN(next, t);
    }
    loaded = 1;
}

int app_remind_set(const char *source, const char *lines)
{
    char *old = read_file(), *all, *s, *e, *word;
    u16 n = 0, k = (u16)strlen(source), len;
    i32 t;
    int rc;

    if (old == NULL)
        return GE_NOMEM;
    all = (char *)mem_palloc(FILE_MAX + 1);
    if (all == NULL) {
        mem_pfree(old);
        return GE_NOMEM;
    }
    /* The lines of the others, and those of this one that are due just now. */
    for (s = old; *s; s = e) {
        e = line_end(s);
        t = line_time(s);
        word = strchr(s, ' ');
        if (t == NEVER || word == NULL || (t > minute() &&
            strncmp(word + 1, source, k) == 0 && word[k + 1] == ' '))
            continue;
        memcpy(all + n, s, (u16)(e - s));
        n = (u16)(n + (e - s));
    }
    all[n] = 0;
    for (; *lines; lines += len) {
        for (len = 0; lines[len] && lines[len] != '\n'; len++)
            ;
        len = (u16)(len + (lines[len] == '\n'));
        t = line_time(lines);
        word = strchr(lines, ' ');
        if (t <= minute() || t <= told || t == NEVER ||
            n + len + k + 4U > FILE_MAX)
            continue;
        n = (u16)(n + gus_fmt(all + n, (u16)(FILE_MAX - n), "%ld %s",
                              (long)t, source));
        len = (u16)(len - (word - lines));
        lines = word;
        memcpy(all + n, lines, len);
        n = (u16)(n + len);
        if (all[n - 1] != '\n')
            all[n++] = '\n';
        all[n] = 0;
    }
    rc = strcmp(all, old) != 0 ? write_file(all) : GE_OK;
    find_next(all);
    mem_pfree(all);
    mem_pfree(old);
    return rc;
}

/* Shows what is due and takes it out of the file. */
static void ring(i32 now)
{
    char *all = read_file(), *s, *e, *text, *to;
    int rung = 0;
    i32 t;

    if (all == NULL)
        return;
    for (s = to = all; *s; s = e) {
        e = line_end(s);
        t = line_time(s);
        if (t <= now) {
            text = strchr(s, ' ');
            text = text != NULL ? strchr(text + 1, ' ') : NULL;
            if (t > now - TOO_OLD && text != NULL && text < e) {
                char last = e[-1], after = *e;

                if (last == '\n')
                    e[-1] = 0;
                else
                    *e = 0;
                app_notify(text + 1);
                e[-1] = last;
                *e = after;
                rung = 1;
            }
            continue;
        }
        memmove(to, s, (u16)(e - s));
        to += e - s;
    }
    *to = 0;
    told = now;
    (void)write_file(all);              /* if it fails they come again */
    find_next(all);
    mem_pfree(all);
    if (rung)
        scr_bell();
}

void app_remind_look(void)
{
    u32 t = os_ticks();
    char *s;
    i32 now;

    if (loaded && t - looked < LOOK_MS)
        return;
    looked = t;
    if (!loaded) {
        s = read_file();
        if (s == NULL)
            return;
        find_next(s);
        mem_pfree(s);
        told = 0;
    }
    if (next == NEVER)
        return;
    now = minute();
    if (next <= now)
        ring(now);
}

void app_remind_reset(void)
{
    loaded = 0;
    next = NEVER;
    told = 0;
}
