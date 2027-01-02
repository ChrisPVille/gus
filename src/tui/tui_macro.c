/* tui_macro.c -- the macro recorder (TK-13) and the commands behind it.
 *
 * A macro is a text file with one command line on each line. Recorded are
 * the commands that were carried out, whichever way they were given, but
 * not those that a command runs itself. Characters typed into windows
 * become `type "text"` lines, other keys that a window takes without a
 * command (such as Bksp) become `key NAME` lines. Dialogs are not recorded.
 */
#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define TYPE_MAX 60             /* characters in one `type` line */
#define LINE_BYTES 512          /* longest line that can be played */
#define BUF_BYTES 512
#define DEPTH_MAX 4             /* macros that play macros */
#define NAME_BYTES 60

/* While recording. */
typedef struct Recorder {
    IoWr out;
    u16 ntyped;
    char typed[TYPE_MAX];
    char name[NAME_BYTES];
    u8 buf[BUF_BYTES];
} Recorder;

static Recorder *rec;           /* NULL = not recording */
static u8 inside;               /* commands running that are recorded */
static u8 depth;                /* macros playing */
static u8 told;                 /* the user knows why playing stopped */

/* ================= recording ================= */

/* Writes a quoted argument that tui_cmd_line reads back. */
static void put_quoted(IoWr *w, const char *s, u16 n)
{
    io_putc(w, '"');
    for (; n > 0; n--, s++) {
        if (*s == '"' || *s == '\\' || *s == '\n')
            io_putc(w, '\\');
        io_putc(w, *s == '\n' ? 'n' : *s);
    }
    io_puts(w, "\"\n");
}

/* Writes the characters typed since the last command. */
static void flush_typed(void)
{
    if (rec->ntyped == 0)
        return;
    io_puts(&rec->out, tui_cmd_name(CMD_TYPE));
    io_putc(&rec->out, ' ');
    put_quoted(&rec->out, rec->typed, rec->ntyped);
    rec->ntyped = 0;
}

/* 1 for commands that only lead to others, which are recorded instead. */
static int passes(u16 cmd, const TuiArg *arg)
{
    return cmd == CMD_APP_MENU || cmd == CMD_APP_PALETTE ||
        cmd == CMD_MACRO_RECORD || cmd == CMD_MACRO_STOP ||
        (cmd == CMD_MACRO_PLAY && arg->str == NULL && !arg->has_num);
}

int tui_macro_enter(u16 cmd, const TuiArg *arg)
{
    if (rec == NULL || passes(cmd, arg))
        return 0;
    inside++;
    return 1;
}

void tui_macro_leave(int token, u16 cmd, const TuiArg *arg, int status)
{
    if (!token)
        return;
    if (inside > 0)             /* 0 if recording began anew within */
        inside--;
    if (inside > 0 || rec == NULL || status < GE_OK)
        return;
    flush_typed();
    io_puts(&rec->out, tui_cmd_name(cmd));
    if (arg->str != NULL) {
        io_putc(&rec->out, ' ');
        put_quoted(&rec->out, arg->str, (u16)strlen(arg->str));
    } else {
        if (arg->has_num) {
            io_putc(&rec->out, ' ');
            io_put_i32(&rec->out, arg->num);
        }
        io_putc(&rec->out, '\n');
    }
}

void tui_macro_key(u16 key)
{
    char name[24];

    if (rec == NULL || inside > 0)
        return;
    if (key == SK_ENTER)
        key = '\n';
    if (key == '\n' || (key >= ' ' && key < 0x100)) {
        if (rec->ntyped == TYPE_MAX)
            flush_typed();
        rec->typed[rec->ntyped++] = (char)key;
        return;
    }
    flush_typed();
    tui_key_name(key, name, sizeof name);
    io_puts(&rec->out, tui_cmd_name(CMD_KEY));
    io_putc(&rec->out, ' ');
    put_quoted(&rec->out, name, (u16)strlen(name));
}

int tui_macro_record(const char *path)
{
    OsFile f;

    if (rec != NULL)
        return GE_BUSY;
    rec = (Recorder *)mem_palloc(sizeof *rec);
    if (rec == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(rec);
        rec = NULL;
        return f;
    }
    io_wr_file(&rec->out, f, rec->buf, BUF_BYTES);
    rec->ntyped = 0;
    gus_strlcpy(rec->name, os_path_base(path), sizeof rec->name);
    inside = 0;
    return GE_OK;
}

void tui_macro_stop(void)
{
    Recorder *r = rec;
    int status, closed;

    if (r == NULL)
        return;
    flush_typed();
    rec = NULL;
    status = io_flush(&r->out);
    closed = os_close(r->out.f);
    mem_pfree(r);
    if (status == GE_OK)
        status = closed;
    if (status != GE_OK)
        tui_error(tui_str(STR_CANNOT_RECORD), status);
}

int tui_macro_recording(void)
{
    return rec != NULL;
}

/* ================= playing ================= */

typedef struct Player {
    IoRd in;
    char line[LINE_BYTES];
    u8 buf[BUF_BYTES];
} Player;

/* Runs the lines. *n is the number of the last one read. */
static int play_lines(Player *p, int *n)
{
    const char *s;
    int more, r;
    i16 len;

    for (*n = 1; ; ++*n) {
        len = io_get_line(&p->in, p->line, LINE_BYTES, &more);
        if (len == GE_EOF)
            return io_rd_err(&p->in);
        if (len < 0)
            return len;
        for (s = p->line; gus_isspace((u8)*s); s++)
            ;
        if (*s == 0 || *s == '#')
            continue;
        r = tui_cmd_line(s);
        if (r < GE_OK)
            return r;
        if (tui_quitting())
            return GE_OK;
    }
}

/* The line that cannot be carried out is shown to the user here; the
 * status is for the caller to act on, not to report again. */
int tui_macro_play(const char *path)
{
    Player *p;
    OsFile f;
    int r, n = 0;

    if (depth == 0)
        told = 0;
    if (depth == DEPTH_MAX)
        return GE_TOOBIG;
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    p = (Player *)mem_palloc(sizeof *p);
    if (p == NULL) {
        os_close(f);
        return GE_NOMEM;
    }
    io_rd_file(&p->in, f, p->buf, BUF_BYTES);
    depth++;
    r = play_lines(p, &n);
    depth--;
    os_close(f);
    if (r < GE_OK && !told) {
        told = 1;
        tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR,
                    tui_str(STR_MACRO_BAD), os_path_base(path), n,
                    tui_reason(r), p->line);
    }
    mem_pfree(p);
    return r;
}

/* ================= commands ================= */

/* Sends text to the active window as if typed, but not through the key
 * map. */
static void type_all(const char *s)
{
    TuiWin *w;
    u16 key;

    for (; *s; s++) {
        w = tui_win_active();
        if (w == NULL)
            break;
        key = (u16)(*s == '\n' ? SK_ENTER : (u8)*s);
        if (!tui_win_send(w, TUI_EV_KEY, key) && key < 0x100)
            tui_win_send(w, TUI_EV_CHAR, key);
    }
}

static int type_text(const TuiArg *arg)
{
    char num[12];
    const char *s = arg->str;

    if (s == NULL) {
        gus_itoa(arg->num, num);
        s = arg->has_num ? num : "";
    }
    if (tui_win_active() == NULL)
        return GE_UNSUPPORTED;
    type_all(s);
    return GE_OK;
}

int tui_in_modal(void)
{
    return tui_modal() != NULL;
}

/* A macro that is being recorded gets it as typed. */
void tui_type(const char *text)
{
    TuiModal *m = tui_modal();
    const char *s;
    ScrEvent ev;

    if (m == NULL) {
        type_all(text);
        for (s = text; *s; s++)
            tui_macro_key((u16)(*s == '\n' ? SK_ENTER : (u8)*s));
        return;
    }
    memset(&ev, 0, sizeof ev);
    ev.type = SCR_EV_KEY;
    for (; *text && !m->done; text++) {
        ev.key = (u16)((u8)*text < ' ' ? ' ' : (u8)*text);
        m->event(m, &ev);
    }
}

static int press_key(const TuiArg *arg)
{
    TuiWin *w = tui_win_active();
    u16 key;

    if (w == NULL)
        return GE_UNSUPPORTED;
    if (arg->str == NULL || tui_key_parse(arg->str, &key) != GE_OK)
        return GE_RANGE;
    tui_win_send(w, TUI_EV_KEY, key);
    return GE_OK;
}

/* Path of a macro in the settings directory. */
static int macro_path(char *path, const char *name)
{
    char dir[GUS_PATH_MAX];
    int r = os_dir_config(dir, sizeof dir);

    if (r == GE_OK)
        r = os_path_join(path, GUS_PATH_MAX, dir, "macros");
    if (r != GE_OK)
        return r;
    r = os_mkdir(path);
    if (r != GE_OK && r != GE_EXISTS)
        return r;
    if (*name == 0 || os_path_base(name) != name)
        return GE_RANGE;        /* not a plain name */
    gus_strlcpy(dir, path, sizeof dir);
    r = os_path_join(path, GUS_PATH_MAX, dir, name);
    if (r == GE_OK && *os_path_ext(path) == 0 &&
        gus_strlcat(path, ".gm", GUS_PATH_MAX) >= GUS_PATH_MAX)
        r = GE_TOOBIG;
    return r;
}

/* The fields of the last line say REC while a macro is recorded. */
static void fields_anew(void)
{
    TuiWin *w = tui_win_active();

    if (w != NULL)
        tui_win_send(w, TUI_EV_FOCUS, 0);
}

/* The end of recording. */
static void stop(void)
{
    char name[NAME_BYTES];
    u16 n;

    gus_strlcpy(name, rec->name, sizeof name);
    n = (u16)strlen(name);
    if (n > 3 && gus_stricmp(name + n - 3, ".gm") == 0)
        name[n - 3] = 0;
    tui_macro_stop();
    tui_status_msgf(tui_str(STR_MACRO_DONE), name);
    fields_anew();
}

/* macro.record and macro.play, asking for the name if it is not given; and
 * macro.stop, which is here to be called only from one place. */
static int with_name(u16 cmd, const TuiArg *arg)
{
    static const TuiArg none = { NULL, 0, 0 };
    char name[NAME_BYTES], path[GUS_PATH_MAX];
    int r, play = cmd == CMD_MACRO_PLAY;
    TuiArg named = none;

    if (cmd == CMD_MACRO_STOP) {
        stop();
        return GE_OK;
    }
    name[0] = 0;
    if (arg->str == NULL && !arg->has_num) {
        if (tui_prompt_file(tui_cmd_title(cmd), tui_str(STR_MACRO_NAME), name,
                       sizeof name) != IDOK)
            return GE_CANCEL;
        /* Once more with the name, so that this is recorded. */
        named.str = name;
        return tui_cmd(cmd, &named);
    }
    if (arg->str != NULL)
        gus_strlcpy(name, arg->str, sizeof name);
    else
        gus_itoa(arg->num, name);
    if (depth == 0)
        told = 0;
    r = macro_path(path, name);
    if (r == GE_OK)
        r = play ? tui_macro_play(path) : tui_macro_record(path);
    if (r == GE_OK && !play) {
        tui_status_msg(tui_str(STR_MACRO_REC));
        fields_anew();
    }
    /* A macro that plays this one reports the failure itself. */
    if (r < GE_OK && depth == 0 && !told)
        tui_error(tui_str((u16)(play ? STR_CANNOT_PLAY :
                                STR_CANNOT_RECORD)), r);
    return r;
}

int tui_macro_command(u16 cmd, const TuiArg *arg)
{
    if (!tui_macro_cmd_state(cmd))
        return GE_UNSUPPORTED;
    switch (cmd) {
    case CMD_TYPE:
        return type_text(arg);
    case CMD_KEY:
        return press_key(arg);
    case CMD_MACRO_RECORD:
    case CMD_MACRO_PLAY:
    case CMD_MACRO_STOP:
        return with_name(cmd, arg);
    }
    return GE_UNSUPPORTED;
}

u8 tui_macro_cmd_state(u16 cmd)
{
    int ok = 0;

    switch (cmd) {
    case CMD_TYPE:
    case CMD_KEY:
        ok = tui_win_active() != NULL;
        break;
    case CMD_MACRO_RECORD:
        ok = rec == NULL;
        break;
    case CMD_MACRO_STOP:
        ok = rec != NULL;
        break;
    case CMD_MACRO_PLAY:
        ok = 1;
        break;
    }
    return (u8)(ok ? TUI_CS_ENABLED : 0);
}
