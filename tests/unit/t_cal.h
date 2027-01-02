/* t_cal.h -- for the tests of Cal: calendars on a test screen. Today is
 * Tuesday, 2026-12-29. Include after gtest.h. */
#ifndef T_CAL_H
#define T_CAL_H

#include "tui_dt.h"
#include "cal_int.h"
#include "tui_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &cal_module, &last_module
};

#define TODAY 20816L            /* 2026-12-29 */

/* A calendar as lines: C89 has no longer strings. */
static const char *const ca_head[] = {
    "%gus rec 1\n",
    "%schema cal\n",
    "%sort start\n",
    "%field start stamp:16 Starts\n",
    "%field end stamp:16 Ends\n",
    "%field repeat text Repeats\n",
    "%field skip text Except\n",
    "%field remind int Reminder\n",
    "%field private bool Private\n",
    "%field series int Series\n",
    "%field instead date Instead of\n",
    "%field title text:30 Title\n",
    "%field place text:20 Place\n",
    "%field uid text UID\n",
    "%field note memo Notes\n",
    NULL
};
static const char *const ca_events[] = {
    "%next 20\n",
    "@4\t1815-12-10\t\tFREQ=YEARLY\t\t\t\t\t\tAda's birthday\n",
    "@8\t2026-01-30\t\tFREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1"
    "\t\t\t\t\t\tPayday\n",
    "@1\t2026-12-01 09:00\t2026-12-01 10:00\tFREQ=WEEKLY\t"
    "2026-12-22,2026-12-15\t15\t\t\t\tTeam meeting\tRoom 4\n",
    "@6\t2026-12-16 11:00\t2026-12-16 12:00\t\t\t\t\t1\t2026-12-15\t"
    "Team meeting (moved)\tRoom 7\n",
    "@3\t2026-12-24\t2026-12-27\t\t\t\t\t\t\tWinter break\n",
    "@9\t2026-12-29 12:00\t2026-12-29 13:00\t\t\t\t\t\t\tLunch with Grace"
    "\tCanteen\n",
    "@2\t2026-12-29 14:30\t2026-12-29 15:15\t\t\t60\t1\t\t\tDentist\t"
    "12 Dorset Street\t\tTake the x-rays along.\\nAsk about the bill.\n",
    "@10\t2026-12-29 17:00\t\t\t\t\t\t\t\tCall Alan\n",
    "@5\t2026-12-30 22:15\t2026-12-31 07:40\t\t\t1440\t\t\t\tNight train\t"
    "Main station\n",
    "@7\t2027-01-01\t\tFREQ=YEARLY\t\t\t\t\t\tNew Year\n",
    NULL
};

/* Creates a file of these lines. */
static void ca_lines(OsFile f, const char *const *lines)
{
    for (; *lines != NULL; lines++)
        CHECK_EQ(os_write(f, *lines, (u16)strlen(*lines)),
                 strlen(*lines));
}

/* A new file, without the journal of one that had this name: with that, a file
 * that is as it was before a save looks like one that a crash left. */
static void ca_write(const char *path, const char *const *a,
                     const char *const *b)
{
    char journal[GUS_PATH_MAX];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_path_sidecar(journal, sizeof journal, path, 'j'), GE_OK);
    (void)os_remove(journal);
    ca_lines(f, a);
    if (b != NULL)
        ca_lines(f, b);
    os_close(f);
}

static void ca_book(const char *path)
{
    ca_write(path, ca_head, ca_events);
}

/* A file that is not looked through when it is opened (over 16 KB): BIG events,
 * one a day at 8:00 until 2027-08-10, the last ones in today's view; ids go
 * down, so that it is not the order of the ids that helps. */
#define BIG 600
static void ca_big(const char *path)
{
    static char line[120];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    char day[12];
    u16 i;

    CHECK(f >= 0);
    ca_lines(f, ca_head);
    for (i = 0; i < BIG; i++) {
        gus_date_text(day, TODAY - 376 + (i32)i);
        gus_fmt(line, sizeof line, "@%u\t%s 08:00\t%s 08:30\t\t\t\t\t\t\t"
                "Event %u\tBuilding %u\tu%u@big\n", BIG - i, day, day, i,
                i % 7, i);
        CHECK_EQ(os_write(f, line, (u16)strlen(line)), strlen(line));
    }
    os_close(f);
}

/* A zone database of our own, whatever the system has: Europe/Berlin with the
 * changes of a few years, as zic writes it (TZif 2). 0: this system has none. */
static int ca_zones(void)
{
#ifdef GUS_UNIX
    static const struct {
        u32 at;
        u8 kind;
    } turn[] = {
        { 323830800UL, 1 }, { 338950800UL, 0 },     /* 1980 */
        { 796179600UL, 1 }, { 811904400UL, 0 },     /* 1995: in September */
        { 828234000UL, 1 }, { 846378000UL, 0 }      /* 1996: in October */
    };
    static const u8 kinds[] = {
        0, 0, 0x0E, 0x10, 0, 0, 0, 0, 0x1C, 0x20, 1, 4,
        'C', 'E', 'T', 0, 'C', 'E', 'S', 'T', 0
    };
    static const char rule[] = "\nCET-1CEST,M3.5.0,M10.5.0/3\n";
    static char env[GUS_PATH_MAX + 8];
    u8 b[44 + 8];
    OsFile f;
    u16 i, part;

    (void)os_mkdir("zones");
    (void)os_mkdir("zones/Europe");
    f = os_open("zones/Europe/Berlin", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    for (part = 0; part < 2; part++) {      /* the first is for old readers */
        memset(b, 0, sizeof b);
        memcpy(b, "TZif2", 5);
        gus_put32(b + 32, part ? GUS_COUNT(turn) : 0);
        gus_put32(b + 36, 2);
        gus_put32(b + 40, 9);
        os_write(f, b, 44);
        for (i = 0; part && i < GUS_COUNT(turn); i++) {
            gus_put32(b + 44, 0);
            gus_put32(b + 48, turn[i].at);
            os_write(f, b + 44, 8);
        }
        for (i = 0; part && i < GUS_COUNT(turn); i++)
            os_write(f, &turn[i].kind, 1);
        os_write(f, kinds, sizeof kinds);
    }
    os_write(f, rule, sizeof rule - 1);
    os_close(f);
    gus_strlcpy(env, "TZDIR=", sizeof env);
    CHECK_EQ(os_path_abs(env + 6, GUS_PATH_MAX, "zones"), GE_OK);
    CHECK_EQ(putenv(env), 0);
    return 1;
#else
    return 0;
#endif
}

/* The start of a file, up to 6000 bytes. */
static const char *ca_file(const char *path)
{
    static char buf[6001];
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, buf, 6000);

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

static int ca_has(const char *path, const char *text)
{
    return gus_strstr(ca_file(path), text, 0) != NULL;
}

/* ---- the session ---- */

/* Handles all input and does all idle work that is due now. */
static void ca_drain(void)
{
    tk_drain();
}

static void ca_begin(const char *path)
{
    tui_day_fixed = TODAY;
    app_apply_look();
    CHECK_EQ(app_module_use(&cal_module), GE_OK);
    CHECK_EQ(cl_open(path), GE_OK);
    ca_drain();
}

static void ca_mem(const char *path)
{
    CHECK(tk_open_mem(80, 25));
    ca_begin(path);
}

static void ca_tty(const char *path)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    ca_begin(path);
}

/* Ends the session; changes are dropped as if the user had said so. */
static void ca_end(void)
{
    int i;

    while (cl_wins != NULL) {
        for (i = 0; i < cl_wins->ncal; i++) {
            cl_wins->cal[i]->book->drop = 1;
            cl_wins->cal[i]->book->drop_rev =
                doc_revision(cl_wins->cal[i]->doc);
        }
        tui_win_destroy(cl_wins->win);
    }
    CHECK(cl_cals == NULL);
    cl_watch_drop();
    tk_close();
    app_reset();
}

static int ca_cmd(u16 cmd)
{
    int r = tui_cmd(cmd, NULL);

    ca_drain();
    return r;
}

static void ca_goto(const char *date)
{
    TuiArg a;

    memset(&a, 0, sizeof a);
    a.str = date;
    CHECK_EQ(tui_cmd(CMD_CAL_GOTO, &a), GE_OK);
    ca_drain();
}

/* A key as a VT100 sends it. */
static void ca_key(u16 key)
{
    static const struct {
        u16 key;
        const char *bytes;
    } keys[] = {
        { SK_UP, "\033[A" }, { SK_DOWN, "\033[B" }, { SK_RIGHT, "\033[C" },
        { SK_LEFT, "\033[D" }, { SK_PGUP, "\033[5~" },
        { SK_PGDN, "\033[6~" }, { SK_HOME, "\033<" }, { SK_END, "\033>" },
        { SK_ENTER, "\r" }
    };
    char c[2];
    Step s;
    u16 i;

    memset(&s, 0, sizeof s);
    c[0] = (char)key;
    c[1] = 0;
    s.bytes = c;
    for (i = 0; i < GUS_COUNT(keys); i++)
        if (keys[i].key == key)
            s.bytes = keys[i].bytes;
    tk_run(&s, 1);
    ca_drain();
}

/* A command that shows a dialog answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); ca_drain(); } while (0)

/* A field of an event of the first calendar. */
static const char *ca_get(u32 id, int f)
{
    static char buf[400];
    const ClCal *c = cl_wins->cal[0];
    RecNo no = rec_find(c->set, id);

    buf[0] = 0;
    if (no != REC_NONE)
        rec_get(c->set, no, c->map.f[f], buf, sizeof buf);
    return buf;
}

/* Title of the highlighted event. */
static const char *ca_cur(void)
{
    static char buf[100];
    const ClItem *t = cl_marked(cl_wins);

    buf[0] = 0;
    if (t != NULL)
        cl_get(cl_wins->cal[t->cal], t->no, CF_TITLE, buf, sizeof buf);
    return buf;
}

/* Runs a command line; words are separated by one blank. */
static int ca_batch(const char *line)
{
    static char buf[200], name[] = "cal";
    char *argv[16], *p = buf;
    int argc = 1;

    tui_day_fixed = TODAY;
    argv[0] = name;
    gus_strlcpy(buf, line, sizeof buf);
    while (*p) {
        argv[argc++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    argv[argc] = NULL;
    return cal_module.batch(argc, argv);
}

static void ca_main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char tz[] = "TZ=UTC";

    putenv(tz);
#endif
    dt_main(argc, argv);
    rec_rest_ms = REC_REST_NEVER;
    (void)ca_zones;
    (void)ca_book;
    (void)ca_big;
    (void)ca_has;
    (void)ca_mem;
    (void)ca_tty;
    (void)ca_end;
    (void)ca_cmd;
    (void)ca_goto;
    (void)ca_key;
    (void)ca_get;
    (void)ca_cur;
    (void)ca_batch;
}

#endif
