/* appkeys.c -- key maps from the command line, "gus keys" (TK-6): checks one of
 * the user's own, and prints the built-in ones in the same form, so that a part
 * of one can be copied and changed. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "gusio.h"
#include "tui_int.h"            /* key maps */
#include "app_int.h"
#include "appman.h"
#include "gusres.h"
#include <string.h>

#define BUF 512

typedef struct Seen {           /* a key of a line before */
    u16 context, first, key, line;
} Seen;

typedef struct Check {
    IoWr w;
    const char *path;
    Seen *seen;
    u16 n;                      /* keys */
    u16 bad;                    /* mistakes */
    u8 flow;                    /* told about Ctrl+S */
    u8 out[BUF], in[BUF];
} Check;

/* A text of the resources to a stream, with one number in it. */
static void put(IoWr *w, const char *s, u16 v)
{
    char buf[700];
    const char *p = buf;

    if (v != 0) {
        gus_fmt(buf, sizeof buf, s, v);
        s = p;
    }
    for (; *s; s++) {
        if (*s == '\n' && os_names_83())
            io_putc(w, '\r');
        io_putc(w, (u8)*s);
    }
}

static int complain(u16 fmt, const char *what)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

/* ================= what has to be said once ================= */

void app_key_note(int what)
{
#ifdef GUS_DOS
    const char *const key = "told.close";
#else
    const char *const key = what == APP_NOTE_ESC ? "told.esc" : "told.close";
#endif
    char close[16], save[16];

    if (what == APP_NOTE_LINES) {
        tui_key_label(CMD_DESK_SETTINGS, KC_GLOBAL, close, sizeof close);
        tui_sayf(tui_str(STR_KY_NOTE_LINES), close);
        return;
    }
    if (app_setting_num(key, 0) != 0)
        return;
    if (app_setting_set(key, "1") != GE_OK)
        return;                 /* or it would be said every time */
    if (what == APP_NOTE_ESC) {
        tui_status_msg(tui_str(STR_KY_NOTE_ESC));
        return;
    }
    tui_key_label(CMD_WINDOW_CLOSE, KC_GLOBAL, close, sizeof close);
    tui_key_label(CMD_FILE_SAVE, KC_GLOBAL, save, sizeof save);
    tui_status_msgf(tui_str(STR_KY_NOTE_CLOSE), close, save);
}

/* ================= checking ================= */

static void say(Check *c, u16 line, u16 what, u16 v)
{
    char why[100], buf[GUS_PATH_MAX + 120];

    gus_fmt(why, sizeof why, tui_str(what), v);
    gus_fmt(buf, sizeof buf, tui_str(STR_KY_LINE), c->path, line, why);
    put(&c->w, buf, 0);
}

static void wrong(Check *c, u16 line, u16 what, u16 v)
{
    say(c, line, what, v);
    c->bad++;
}

/* Compares a key with those before it. */
static void compare(Check *c, const TuiKeyLine *b, u16 line)
{
    const Seen *s;
    u16 i;

    for (i = 0; i < c->n; i++) {
        s = &c->seen[i];
        if (s->context != b->context)
            continue;
        if (s->first == b->first && s->key == b->key) {
            say(c, line, STR_KY_TWICE, s->line);
            return;
        }
        if ((b->first == 0 && s->first == b->key) ||
            (s->first == 0 && b->first == s->key)) {
            wrong(c, line, STR_KY_FIRST, s->line);
            return;
        }
    }
}

static int is_flow(u16 key)
{
    return key == (SK_CTRL | 'S') || key == (SK_CTRL | 'Q');
}

static void check_line(Check *c, char *line, u16 no)
{
    TuiKeyLine b;
    int r = tui_key_line(line, &b);
    Seen *s;

    if (r == GE_EOF)
        return;
    if (r != GE_OK) {
        wrong(c, no, (u16)(r == GE_RANGE ? STR_KY_KEY
              : r == GE_NOTFOUND ? STR_KY_CONTEXT
              : r == GE_UNSUPPORTED ? STR_KY_COMMAND : STR_KY_FORM), 0);
        return;
    }
    if (c->n == TUI_KEYS_MAX) {
        wrong(c, no, STR_KY_MANY, TUI_KEYS_MAX);
        return;
    }
    compare(c, &b, no);
    if (!c->flow && (is_flow(b.key) || is_flow(b.first))) {
        c->flow = 1;
        say(c, no, STR_KY_FLOW, 0);
    }
    s = &c->seen[c->n++];
    s->context = b.context;
    s->first = b.first;
    s->key = b.key;
    s->line = no;
}

static int check_file(Check *c, OsFile f)
{
    char line[TUI_KEYS_LINE];
    u16 no = 0;
    int more;
    i16 n;
    IoRd r;

    io_rd_file(&r, f, c->in, BUF);
    for (;;) {
        n = io_get_line(&r, line, sizeof line, &more);
        if (n < 0 && n != GE_TOOBIG)
            break;
        no++;
        if (n == GE_TOOBIG)
            wrong(c, no, STR_KY_LONG, 0);
        else
            check_line(c, line, no);
        while (n == GE_TOOBIG)
            n = io_get_line(&r, line, sizeof line, &more);
    }
    return n == GE_EOF ? GE_OK : n;
}

static int check(const char *path)
{
    char buf[GUS_PATH_MAX], text[GUS_PATH_MAX + 60];
    Check *c = (Check *)mem_pcalloc(sizeof *c);
    OsFile f;
    int r;

    if (c != NULL)
        c->seen = (Seen *)mem_palloc(TUI_KEYS_MAX * sizeof(Seen));
    if (c == NULL || c->seen == NULL) {
        mem_pfree(c);
        return 1;
    }
    if (path == NULL && os_dir_config(buf, sizeof buf) == GE_OK &&
        os_path_join(buf, sizeof buf, buf, "keys.gk") == GE_OK)
        path = buf;
    c->path = path != NULL ? path : "keys.gk";
    io_wr_file(&c->w, OS_STDOUT, c->out, BUF);
    f = os_open(c->path, OS_RD);
    r = f < 0 ? f : check_file(c, f);
    if (f >= 0)
        os_close(f);
    if (r != GE_OK) {
        r = complain(STR_KY_OPEN, c->path);
    } else {
        if (c->bad == 0) {
            gus_fmt(text, sizeof text, tui_str(STR_KY_GOOD), c->path, c->n);
            put(&c->w, text, 0);
        }
        r = c->bad != 0;
        if (io_flush(&c->w) != GE_OK)
            r = 1;
    }
    mem_pfree(c->seen);
    mem_pfree(c);
    return r;
}

/* ================= printing ================= */

/* A binding as a line of keys.gk. */
static void put_binding(IoWr *w, const TuiKeyLine *b)
{
    char first[20], key[20], buf[160];
    const char *context = b->context ? tui_res_context(b->context) : "*";

    first[0] = 0;
    if (b->first)
        tui_key_name(b->first, first, sizeof first);
    tui_key_name(b->key, key, sizeof key);
    if (b->first && key[1] == 0)
        key[0] = (char)gus_toupper((u8)key[0]);
    gus_fmt(buf, sizeof buf, "%-9s %s%s%-*s ", context, first,
            b->first ? " " : "", b->first ? 15 - (int)strlen(first) : 16, key);
    put(w, buf, 0);
    put(w, b->cmd ? tui_cmd_name(b->cmd) : "none", 0);
    if (b->arg != NULL && *b->arg) {
        gus_fmt(buf, sizeof buf, " \"%s\"", b->arg);
        put(w, buf, 0);
    }
    put(w, "\n", 0);
}

static int list(const char *name)
{
    u8 out[BUF / 2];
    TuiKeyLine b;
    u16 m, k;
    IoWr w;

    if (name != NULL)
        name = tui_keymap_now(name);
    io_wr_file(&w, OS_STDOUT, out, sizeof out);
    for (m = 0; *tui_keymap_name(m); m++) {
        if (name == NULL) {
            put(&w, tui_keymap_name(m), 0);
            put(&w, "\n", 0);
            continue;
        }
        if (gus_stricmp(name, tui_keymap_name(m)) != 0)
            continue;
        for (k = 0; tui_keymap_entry(m, k, &b); k++)
            put_binding(&w, &b);
        tui_keymap_free();
        return io_flush(&w) == GE_OK ? 0 : 1;
    }
    if (name != NULL)
        return complain(STR_KY_MAP, name);
    return io_flush(&w) == GE_OK ? 0 : 1;
}

static int keys_batch(int argc, char **argv)
{
    const char *word = argc > 1 ? argv[1] : "--help";
    const char *arg = argc > 2 ? argv[2] : NULL;
    u8 out[BUF / 2];
    IoWr w;

    if (strcmp(word, "--check") == 0)
        return check(arg);
    if (strcmp(word, "--list") == 0)
        return list(arg != NULL ? arg : "modern");
    if (strcmp(word, "--maps") == 0)
        return list(NULL);
    if (strcmp(word, "--help") != 0)
        return complain(STR_KY_OPTION, word);
    io_wr_file(&w, OS_STDOUT, out, sizeof out);
    put(&w, tui_str(STR_KY_USAGE), 0);
    return io_flush(&w) == GE_OK ? 0 : 1;
}

const GusModule keys_module = {
    "keys", "Key maps", NULL, NULL, NULL, keys_batch, NULL
};
