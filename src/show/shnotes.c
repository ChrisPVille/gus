/* shnotes.c -- the presenter's view (SH-6): on a second terminal of the same
 * user, another session of GUS shows the notes, the next slide and the time.
 *
 * The session that presents writes a small file after each step, in idle
 * time; the other one reads it once a second. Not on DOS, which has one
 * screen and runs one program. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

#ifndef GUS_DOS

#define FILE_NAME "presenting"
#define MAGIC "%gus presenting 1"
#define NOTES_MAX 3000U
#define STATE_MAX (NOTES_MAX + 400U)

typedef struct Told {           /* what to write next */
    ShDeck *k;                  /* NULL: nothing */
    ShSlide s;
    u16 shown, units;
    u32 start;
    OsFile f;                   /* -1: not open */
    u8 *buf;                    /* the text of the file, or NULL */
    u16 len;
} Told;

static Told told = { NULL, { 0 }, 0, 0, 0, -1, NULL, 0 };

/* ================= telling ================= */

static int file_path(char *buf)
{
    int rc = os_dir_config(buf, GUS_PATH_MAX);

    return rc != GE_OK ? rc
                       : os_path_join(buf, GUS_PATH_MAX, buf, FILE_NAME);
}

static void forget_text(void)
{
    mem_pfree(told.buf);
    told.buf = NULL;
}

void sh_tell(ShDeck *k, const ShSlide *s, u16 shown, u16 units, u32 start)
{
    forget_text();              /* it is about another step */
    told.k = k;
    told.s = *s;
    told.shown = shown;
    told.units = units;
    told.start = start;
}

static void put_title(IoWr *w, ShDeck *k, u16 no)
{
    ShSlide s;
    char title[100];

    title[0] = 0;
    if (no < sh_count(k)) {
        sh_slide(k, no, &s);
        (void)sh_title(k, &s, title, sizeof title);
        if (title[0] == 0)
            gus_strlcpy(title, tui_str(STR_SH_EMPTY), sizeof title);
    }
    io_puts(w, title);
    io_putc(w, '\n');
}

/* The lines of the file: numbers, this title, the next one, the notes. */
static void put_state(IoWr *w)
{
    static u8 text[256];
    char buf[80];
    ShDeck *k = told.k;
    ShPara p;
    u32 pos, left = NOTES_MAX;
    u16 n;

    gus_fmt(buf, sizeof buf, "%s\n%u %u %u %u %lu\n", MAGIC,
            (unsigned)told.s.no + 1, (unsigned)sh_count(k),
            (unsigned)told.shown, (unsigned)told.units,
            (unsigned long)told.start);
    io_puts(w, buf);
    put_title(w, k, told.s.no);
    put_title(w, k, (u16)(told.s.no + 1));
    for (pos = told.s.from; sh_para(k, &pos, told.s.to, &p); ) {
        if (p.kind != SK_NOTE)
            continue;
        for (; p.from < p.end && left > 0; p.from += n, left -= n) {
            n = (u16)GUS_MIN(GUS_MIN(p.end - p.from, left), sizeof text);
            n = tx_read(k->tx->text, p.from, text, n);
            if (n == 0)
                break;
            (void)io_write(w, text, n);
        }
        io_putc(w, '\n');
    }
}

/* Writes the state over the last one, in one piece: a reader gets the old one
 * or the new one. Opening the file, making the text and writing it are a slice
 * each. The file stays open while somebody presents: creating or removing a file
 * takes as long as showing a slide. A presentation goes on without it. */
int sh_tell_slice(void)
{
    static char path[GUS_PATH_MAX];
    IoWr w;

    if (told.k == NULL)
        return 0;
    if (told.f < 0) {
        if (file_path(path) == GE_OK)
            told.f = os_open(path, OS_RDWR | OS_CREATE);
        if (told.f >= 0)
            return 1;
    } else if (told.buf == NULL) {
        told.buf = (u8 *)mem_palloc(STATE_MAX);
        if (told.buf != NULL) {
            io_wr_mem(&w, told.buf, STATE_MAX);
            put_state(&w);
            io_putc(&w, 0);     /* an older one may be longer */
            told.len = w.err == GE_OK ? w.len : 0;
            return 1;
        }
    } else if (told.len > 0 && os_seek(told.f, 0, OS_SEEK_SET) == 0) {
        (void)os_write(told.f, told.buf, told.len);
    }
    forget_text();
    told.k = NULL;
    return 0;
}

/* Also what a presentation that a crash ended has left goes, as the next one
 * uses the same file. */
void sh_tell_end(void)
{
    char path[GUS_PATH_MAX];

    forget_text();
    told.k = NULL;
    if (told.f < 0)
        return;
    (void)os_truncate(told.f, 0);       /* for who reads it just now */
    os_close(told.f);
    told.f = -1;
    if (file_path(path) == GE_OK)
        (void)os_remove(path);
}

/* ================= following ================= */

typedef struct Follow {
    TuiWin *win;
    u8 running;                 /* a presentation was found */
    u32 num[5];                 /* slide, slides, step, steps, start */
    char now[100], next[100];
    u16 n;
    char notes[NOTES_MAX + 1];
} Follow;

static Follow *follow;

static u32 checksum(const Follow *f)
{
    return gus_crc32(0, (const u8 *)&f->running,
                     (u16)(sizeof *f - offsetof(Follow, running)));
}

static int read_line(IoRd *r, char *buf, u16 size)
{
    int more;

    return io_get_line(r, buf, size, &more) >= 0;
}

/* Nobody presents any more if the file is empty for a minute, or had no step
 * for half a day: the session was ended by a crash, or is an older GUS. */
static int remove_old(const char *path)
{
    OsStat st;

    if (os_stat(path, &st) != GE_OK ||
        os_time() < st.mtime + (st.size ? 43200UL : 60UL))
        return 0;
    return os_remove(path) == GE_OK;
}

static void read_state(Follow *f)
{
    static char path[GUS_PATH_MAX];
    static u8 buf[512];
    char line[100];
    const char *s = line;
    OsFile h;
    IoRd r;
    i32 v;
    int i, n;

    memset(&f->running, 0, sizeof *f - offsetof(Follow, running));
    if (file_path(path) != GE_OK || remove_old(path) ||
        (h = os_open(path, OS_RD)) < 0)
        return;
    io_rd_file(&r, h, buf, sizeof buf);
    if (read_line(&r, line, sizeof line) && strcmp(line, MAGIC) == 0 &&
        read_line(&r, line, sizeof line)) {
        for (i = 0; i < 5; i++) {
            n = gus_atoi(s, &v);
            f->num[i] = (u32)(n ? v : 0);
            s += n;
            s += *s == ' ';
        }
        f->running = (u8)(read_line(&r, f->now, sizeof f->now) &&
                          read_line(&r, f->next, sizeof f->next));
        while (f->n < NOTES_MAX && (n = io_getc(&r)) > 0)
            f->notes[f->n++] = (char)n;
        f->notes[f->n] = 0;
    }
    os_close(h);
}

/* ---- the window ---- */

static void put_time(const Follow *f, char *buf, u16 size)
{
    const u32 t = f->num[4] <= os_time() ? os_time() - f->num[4] : 0;

    gus_fmt(buf, size, "%lu:%02lu:%02lu", (unsigned long)(t / 3600),
            (unsigned long)(t / 60 % 60), (unsigned long)(t % 60));
}

/* Text from row y on, broken at blanks; returns the row behind it. */
static int put_text(TuiWin *win, const char *s, int y, ScrAttr a)
{
    const int w = tui_win_width(win) - 4, h = tui_win_height(win);
    int n, k;

    for (; *s && y < h; y++) {
        for (n = k = 0; s[n] && s[n] != '\n' && n < w; n++)
            if (s[n] == ' ')
                k = n;
        if (n == w && s[n] && s[n] != '\n' && s[n] != ' ' && k > 0)
            n = k;
        tw_putn(win, 2, y, (const u8 *)s, n, a);
        s += n;
        s += *s == ' ' || *s == '\n';
    }
    return y;
}

static void paint(TuiWin *win)
{
    const Follow *f = (const Follow *)tui_win_data(win);
    const ScrAttr text = tui_attr(TR_TEXT), head = tui_attr(TR_HEADING);
    const int w = tui_win_width(win);
    char buf[120];
    int n;

    tw_fill(win, 0, 0, w, tui_win_height(win), ' ', text);
    if (!f->running) {
        (void)put_text(win, tui_str(STR_SH_WAITING), 1, text);
        return;
    }
    n = (int)gus_fmt(buf, sizeof buf, tui_str(STR_SH_F_SLIDE),
                     (unsigned)f->num[0], (unsigned)f->num[1]);
    tw_puts(win, 2, 1, buf, head);
    if (f->num[3]) {
        gus_fmt(buf, sizeof buf, tui_str(STR_SH_F_STEP), (unsigned)f->num[2],
                (unsigned)f->num[3]);
        tw_puts(win, 2 + n + 3, 1, buf, text);
    }
    put_time(f, buf, sizeof buf);
    tw_puts(win, w - 2 - (int)strlen(buf), 1, buf, head);
    tw_puts(win, 2, 3, f->now, text);
    gus_fmt(buf, sizeof buf, tui_str(STR_SH_F_NEXT),
            f->next[0] ? f->next : tui_str(STR_SH_F_LAST));
    tw_puts(win, 2, 4, buf, tui_attr(TR_TEXT_DIM));
    tw_puts(win, 2, 6, tui_str(STR_SH_F_NOTES), head);
    (void)put_text(win, f->notes, 7, text);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    Follow *f = (Follow *)tui_win_data(win);
    u32 old;

    if (ev->type == TUI_EV_RESIZE)
        tui_win_invalidate(win, 0, 0, 0, 0);
    if (ev->type != TUI_EV_TICK)
        return 0;
    tui_idle_in(1000);          /* another session goes on, not this one */
    old = checksum(f);
    read_state(f);
    if (checksum(f) != old)
        tui_win_invalidate(win, 0, 0, 0, 0);
    else if (f->running)
        tui_win_invalidate(win, tui_win_width(win) - 12, 1, 12, 1);
    return 1;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    (void)arg;
    if (cmd != CMD_FILE_CLOSE)
        return GE_UNSUPPORTED;
    (void)tui_win_close(win);
    return GE_OK;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    (void)win;
    return (u8)(cmd == CMD_FILE_CLOSE ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

static void destroy(TuiWin *win)
{
    (void)win;
    mem_pfree(follow);
    follow = NULL;
}

static const TuiWinClass follow_class = {
    "presenter", KC_VIEW, 0, paint, event, command, cmd_state, NULL, destroy,
    NULL
};

int sh_follow(void)
{
    if (follow != NULL) {
        tui_win_activate(follow->win);
        return GE_OK;
    }
    follow = (Follow *)mem_pcalloc(sizeof *follow);
    if (follow != NULL) {
        read_state(follow);
        follow->win = tui_win_open(&follow_class,
                                   tui_cmd_title(CMD_SHOW_FOLLOW), 0, 0, 0, 0,
                                   TW_FRAME | TW_MOVABLE | TW_SIZABLE |
                                   TW_TICK, follow);
        if (follow->win != NULL)
            return GE_OK;
        mem_pfree(follow);
        follow = NULL;
    }
    tui_error(tui_str(STR_SH_CANNOT_FOLLOW), GE_NOMEM);
    return GE_NOMEM;
}

#endif
