/* appremind.c -- what outlasts the module that knows of it: two files in the
 * settings directory, one entry a line, that the session reads whether or not
 * the module is used in it.
 *
 *     remind   29710155 cal 2026-12-29 9:15 Dentist
 *     agenda   20816 plan 17 Paint the fence
 *
 * A line has a number, the module, the text. In <config>/remind the number is
 * a minute (since 1970, in local time): the session looks at the clock, shows
 * what is due and takes it out. In <config>/agenda it is a day, and the text
 * begins with the id of what it stands for: Desk's home window shows them. */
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
#define ALWAYS (-NEVER)

static u8 loaded;               /* next is right */
static i32 next = NEVER;        /* the first one in the file */
static i32 told;                /* those up to this minute were shown */
static u32 looked;
static const char REMIND[] = "remind", AGENDA[] = "agenda";
static u16 agenda_no;           /* counts its changes */

static i32 minute(void)
{
    u32 t = os_time();

    return (i32)((t + (u32)os_tz_offset(t)) / 60);
}

/* A file as text, to be freed; "" if there is none. NULL: no memory. */
static char *read_file(const char *name)
{
    char path[GUS_PATH_MAX], *s = (char *)mem_palloc(FILE_MAX + 1);
    OsFile f;
    i16 n = 0;

    if (s == NULL)
        return NULL;
    if (app_config_path(path, sizeof path, name) == GE_OK &&
        (f = os_open(path, OS_RD)) >= 0) {
        n = os_read(f, s, FILE_MAX);
        os_close(f);
    }
    s[GUS_MAX(n, 0)] = 0;
    return s;
}

static int write_file(const char *name, const char *s)
{
    char path[GUS_PATH_MAX];
    u16 n = (u16)strlen(s);
    OsFile f;
    int rc = app_config_path(path, sizeof path, name), rc2;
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

/* The number of a line, NEVER if it has none. */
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

/* Puts `lines` in the place of those that `source` has in a file. Its lines up
 * to number `past` are not looked at any more: old ones stay, new ones are
 * left out. *out gets the new text, to be freed. 1: it differs. */
static int merge(const char *name, const char *source, const char *lines,
                 i32 past, char **out)
{
    char *old = read_file(name), *all, *s, *e, *word;
    u16 n = 0, k = (u16)strlen(source), len;
    i32 t;
    int rc = GE_OK;

    *out = NULL;
    all = old != NULL ? (char *)mem_palloc(FILE_MAX + 1) : NULL;
    if (all == NULL) {
        mem_pfree(old);
        return GE_NOMEM;
    }
    for (s = old; *s; s = e) {
        e = line_end(s);
        t = line_time(s);
        word = strchr(s, ' ');
        if (t == NEVER || word == NULL || (t > past &&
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
        if (t <= past || t == NEVER || n + len + k + 4U > FILE_MAX)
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
    if (strcmp(all, old) != 0) {
        rc = write_file(name, all);
        if (rc == GE_OK)
            rc = 1;
    }
    mem_pfree(old);
    *out = all;
    return rc;
}

int app_remind_set(const char *source, const char *lines)
{
    char *all;
    i32 now = minute();
    int rc = merge(REMIND, source, lines, GUS_MAX(now, told), &all);

    if (all != NULL)
        find_next(all);
    mem_pfree(all);
    return GUS_MIN(rc, GE_OK);
}

/* ================= the agenda ================= */

int app_agenda_set(const char *source, const char *lines)
{
    char *all;
    int rc = merge(AGENDA, source, lines, ALWAYS, &all);

    mem_pfree(all);
    if (rc == 1)
        agenda_no++;
    return GUS_MIN(rc, GE_OK);
}

u16 app_agenda_changes(void)
{
    return agenda_no;
}

int app_agenda_each(const char *source, i32 to, AppAgendaFn fn, void *ctx)
{
    char *all = read_file(AGENDA), *s, *e, *text;
    const u16 k = (u16)strlen(source);
    i32 day, id;
    int n;

    if (all == NULL)
        return GE_NOMEM;
    for (s = all; *s; s = e) {
        e = line_end(s);
        day = line_time(s);
        text = strchr(s, ' ');
        if (day > to || text == NULL ||
            strncmp(text + 1, source, k) != 0 || text[k + 1] != ' ')
            continue;
        text += k + 2;
        n = gus_atoi(text, &id);
        if (n <= 0 || text[n] != ' ')
            continue;
        if (e[-1] == '\n')
            e[-1] = 0;
        fn(ctx, day, (u32)id, text + n + 1);
    }
    mem_pfree(all);
    return GE_OK;
}

/* ================= the clock ================= */

/* Shows what is due and takes it out of the file. */
static void ring(i32 now)
{
    char *all = read_file(REMIND), *s, *e, *text, *to;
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
    (void)write_file(REMIND, all);              /* if it fails they come again */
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
        s = read_file(REMIND);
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
