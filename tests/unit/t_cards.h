/* t_cards.h -- for the tests of Cards: a book on a test screen. Include after
 * gtest.h. */
#ifndef T_CARDS_H
#define T_CARDS_H

#include "tui_dt.h"
#include "cd_int.h"
#include "app_int.h"
#include "gusedit.h"
#include "ed_int.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &cards_module, &last_module
};

/* A book as lines: C89 has no longer strings. */
static const char *const ct_people[] = {
    "%gus rec 1\n",
    "%schema cards\n",
    "%sort name given\n",
    "%field name text:18 Last name\n",
    "%field given text:14 First name\n",
    "%field org text:20 Company\n",
    "%field title text Job title\n",
    "%field phone text:14 Phone\n",
    "%field home text:14 Home phone\n",
    "%field mobile text:14 Mobile\n",
    "%field fax text:14 Fax\n",
    "%field email text:24 E-mail\n",
    "%field web text Web page\n",
    "%field street text Street\n",
    "%field city text:14 City\n",
    "%field region text State\n",
    "%field postcode text:9 Postcode\n",
    "%field country text Country\n",
    "%field bday date Birthday\n",
    "%field cat tags:14 Categories\n",
    "%field note memo Notes\n",
    "%next 9\n",
    "@1\tBabbage\tCharles\tDifference Engines\tDirector\t020 7946 0001"
    "\t\t\t\tcharles@example.org\t\t1 Dorset Street\tLondon\t\tW1U 4EG"
    "\tEngland\t1791-12-26\tmaths,friends\tOwes me a machine.\\nAsk aga"
    "in.\n",
    "@2\tHopper\tGrace\tNavy\t\t555 0100\t\t555 0101\t\tgrace@example.o"
    "rg\t\t\tArlington\tVA\t22201\tUSA\t1906-12-09\tcompilers\n",
    "@3\tLovelace\tAda\t\t\t020 7946 0002\t\t\t\tada@example.org\t\t12 "
    "St James's Square\tLondon\t\tSW1Y 4JH\tEngland\t1815-12-10\tmaths,"
    "friends\n",
    "@4\tNaur Press\t\tNaur Press\t\t555 0199\n",
    "@5\tTuring\tAlan\tBletchley Park\t\t555 0123\t\t\t\t\t\t\tManchest"
    "er\n",
    NULL
};

/* Creates a file of these lines. */
static void ct_book(const char *path, const char *const *lines)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    for (; *lines != NULL; lines++)
        CHECK_EQ(os_write(f, *lines, (u16)strlen(*lines)),
                 strlen(*lines));
    os_close(f);
}

static void ct_write(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    u16 n, len = (u16)strlen(text);

    CHECK(f >= 0);
    for (; len > 0; text += n, len = (u16)(len - n)) {
        n = GUS_MIN(len, 2000);
        CHECK_EQ(os_write(f, text, n), n);
    }
    os_close(f);
}

/* The start of a file, up to 4000 bytes. */
static const char *ct_file(const char *path)
{
    static char buf[4001];
    OsFile f = os_open(path, OS_RD);
    i16 n = f < 0 ? 0 : os_read(f, buf, 4000);

    if (f >= 0)
        os_close(f);
    buf[GUS_MAX(n, 0)] = 0;
    return buf;
}

static int ct_has(const char *path, const char *text)
{
    return gus_strstr(ct_file(path), text, 0) != NULL;
}

/* ---- the session ---- */

/* Handles all input and does all idle work that is due now. */
static void ct_drain(void)
{
    TuiWin *w;
    u32 from = os_ticks();
    int busy;

    tk_drain();
    do {
        busy = 0;
        for (w = tui_win_first(); w != NULL; w = tui_win_next(w))
            if (tui_win_class(w)->idle != NULL)
                busy |= tui_win_class(w)->idle(w);
    } while (busy && os_ticks() - from < 20000UL);
    tui_update();
}

static void ct_begin(const char *path)
{
    app_apply_look();
    CHECK_EQ(app_module_use(&cards_module), GE_OK);
    CHECK_EQ(cd_open(path), GE_OK);
    ct_drain();
}

static void ct_mem(const char *path)
{
    CHECK(tk_open_mem(80, 25));
    ct_begin(path);
}

static void ct_tty(const char *path)
{
    CHECK(tk_open_tty("vt100", 80, 24, 19200));
    ct_begin(path);
}

/* Ends the session; changes are dropped as if the user had said so. */
static void ct_end(void)
{
    while (cd_wins != NULL) {
        cd_wins->book->drop = 1;
        cd_wins->book->drop_rev = doc_revision(cd_wins->book->doc);
        tui_win_destroy(cd_wins->win);
    }
    tk_close();
    ed_clip_clear();
    app_reset();
}

static int ct_cmd(u16 cmd)
{
    int r = tui_cmd(cmd, NULL);

    ct_drain();
    return r;
}

static void ct_type(const char *s)
{
    for (; *s; s++)
        tk_key((u8)*s);
    ct_drain();
}

static void ct_key(u16 key)
{
    tk_key(key);
    ct_drain();
}

/* A command that shows a dialog answered by a script. */
#define ASKING(steps, call) \
    do { SCRIPT(steps); call; CHECK_EQ(tk_left, 0); ct_drain(); } while (0)

/* Runs a command line; words are separated by one blank. */
static int ct_batch(const char *line)
{
    static char buf[200], name[] = "cards";
    char *argv[16], *p = buf;
    int argc = 1;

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
    return cards_module.batch(argc, argv);
}

static void ct_main(int argc, char **argv)
{
    dt_main(argc, argv);
    (void)ct_people;
    (void)ct_book;
    (void)ct_write;
    (void)ct_has;
    (void)ct_mem;
    (void)ct_tty;
    (void)ct_end;
    (void)ct_cmd;
    (void)ct_type;
    (void)ct_key;
    (void)ct_batch;
}

#endif
