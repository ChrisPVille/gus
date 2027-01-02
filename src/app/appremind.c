/* appremind.c -- what outlasts the module that knows of it: two files in the
 * settings directory, one entry a line, that the session reads whether or not
 * the module is used in it.
 *
 *     remind   29710155 cal 2026-12-29 9:15 Dentist
 *     agenda   20816 plan 17 Paint the fence
 *
 * A line has a number, the module, the text. In <config>/remind the number is
 * a minute (since 1970, in local time): the session looks at the clock, shows
 * what is due and takes it out. It stays on the last line until the user has had
 * time to read it, whatever he does and wherever he is: see tui_status_stay().
 * In <config>/agenda it is a day, and the text begins with the id of what it
 * stands for: Desk's home window shows them. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_int.h"
#include "app_int.h"
#include <string.h>

#define LOOK_MS 5000            /* between looks at the clock */
#define FILE_MAX 12000U
#define UNREAD_MAX 4000U
#define TOO_OLD 2880            /* minutes: not worth telling any more */
#define NEVER 0x7FFFFFFFL
#define ALWAYS (-NEVER)

static u8 loaded;               /* next is right */
static i32 next = NEVER;        /* the first one in the file */
static i32 told;                /* those up to this minute were shown */
static u32 looked;
static u32 ring_at;             /* the full minute it waits for, if waiting */
static u8 waiting;
static char *unread;            /* a line each, the first is shown; or NULL */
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
    char path[GUS_PATH_MAX], *s;
    OsFile f = -1;
    i32 size = 0;
    i16 n = 0;

    if (app_config_path(path, sizeof path, name) == GE_OK &&
        (f = os_open(path, OS_RD)) >= 0) {
        size = os_seek(f, 0, OS_SEEK_END);
        size = GUS_MIN(GUS_MAX(size, 0), (i32)FILE_MAX);
        (void)os_seek(f, 0, OS_SEEK_SET);
    }
    s = (char *)mem_palloc((u16)(size + 1));
    if (f >= 0) {
        n = s != NULL && size > 0 ? os_read(f, s, (u16)size) : (i16)0;
        os_close(f);
    }
    if (s != NULL)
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

/* The index of the source a line names, whose text begins at s; -1 if it is
 * none of the n. */
static int source_of(const char *s, const char *const *sources, int n)
{
    int k;
    u16 len;

    for (k = 0; k < n; k++) {
        len = (u16)strlen(sources[k]);
        if (strncmp(s, sources[k], len) == 0 && s[len] == ' ')
            return k;
    }
    return -1;
}

int app_agenda_all(const char *const *sources, int n, i32 to,
                   AppAgendaAllFn fn, void *ctx)
{
    char *all = read_file(AGENDA), *s, *e, *text;
    i32 day, id;
    int k, len;

    if (all == NULL)
        return GE_NOMEM;
    for (s = all; *s; s = e) {
        e = line_end(s);
        day = line_time(s);
        if (day > to)
            continue;           /* or no number */
        text = strchr(s, ' ') + 1;
        k = source_of(text, sources, n);
        if (k < 0)
            continue;
        text += strlen(sources[k]) + 1;
        len = gus_atoi(text, &id);
        if (len <= 0 || text[len] != ' ')
            continue;
        if (e[-1] == '\n')
            e[-1] = 0;
        fn(ctx, k, day, (u32)id, text + len + 1);
    }
    mem_pfree(all);
    return GE_OK;
}

typedef struct Each {
    AppAgendaFn fn;
    void *ctx;
} Each;

static void each(void *ctx, int k, i32 day, u32 id, const char *text)
{
    const Each *e = (const Each *)ctx;

    (void)k;
    e->fn(e->ctx, day, id, text);
}

int app_agenda_each(const char *source, i32 to, AppAgendaFn fn, void *ctx)
{
    Each e;

    e.fn = fn;
    e.ctx = ctx;
    return app_agenda_all(&source, 1, to, each, &e);
}

/* ================= the clock ================= */

static void show_first(void)
{
    char buf[100];
    u16 n;

    for (n = 0; unread[n] != '\n' && n + 1U < sizeof buf; n++)
        buf[n] = unread[n];
    buf[n] = 0;
    tui_status_msg(buf);
    tui_status_stay();
}

/* One more that is due. If there is no room it is in the notification centre
 * only. */
static void add_unread(const char *text)
{
    const u16 was = (u16)(unread != NULL ? strlen(unread) : 0);
    const u16 n = (u16)strlen(text);
    char *s;

    app_note_keep(text);
    s = was + n > UNREAD_MAX ? NULL : (char *)mem_palloc((u16)(was + n + 2));
    if (s == NULL) {
        if (was == 0)
            tui_status_msg(text);
        return;
    }
    if (was)
        memcpy(s, unread, was);
    memcpy(s + was, text, n);
    strcpy(s + was + n, "\n");
    mem_pfree(unread);
    unread = s;
    if (was == 0)
        show_first();
}

/* The next one when the first has been read, or the first again when another
 * message had taken its place. */
static void look_unread(void)
{
    char *s;

    if (tui_stays == TUI_STAY_ON)
        return;
    if (tui_stays == TUI_STAY_READ) {
        tui_stays = TUI_STAY_OFF;
        s = line_end(unread);
        memmove(unread, s, strlen(s) + 1);
        if (*unread == 0) {
            mem_pfree(unread);
            unread = NULL;
            return;
        }
    }
    if (tui_quiet() && !tui_status_said())
        show_first();
    else
        tui_idle_in(1000);
}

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
                add_unread(text + 1);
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
    u32 t = tui_clock();
    char *s;
    i32 now;

    if (unread != NULL)
        look_unread();
    if (loaded && t - looked < LOOK_MS) {
        /* Somebody else's earlier wish has taken the place of this one. */
        if (waiting && (i32)(ring_at - t) > 0) {
            tui_idle_in((u16)(ring_at - t));
            return;
        }
        if (!waiting)
            return;
    }
    looked = t;
    waiting = 0;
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
    else if (next == now + 1) {         /* the session may sleep until then */
        ring_at = t + (60 - os_time() % 60) * 1000;
        waiting = 1;
        tui_idle_in((u16)(ring_at - t));
    }
}

void app_remind_reset(void)
{
    loaded = 0;
    next = NEVER;
    told = 0;
    waiting = 0;
    mem_pfree(unread);
    unread = NULL;
}
