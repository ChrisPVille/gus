/* tui_pal.c -- the command palette (TK-7).
 *
 * The commands found are kept as a list of numbers. While the user adds
 * letters only that list is searched again; otherwise all commands are. The
 * first slice is done at once and shown; the rest follows as idle work, and
 * the list grows at its end. A choice waits for all of it.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define PAL_TEXT 121            /* with the NUL: max= in the resource */
#define COL_NAME 32             /* where the name starts in a row */
#define COL_KEY 55              /* where the key starts in a row */

u16 tui_pal_slice = 60;         /* commands: about 20 ms at 8 MHz */

typedef struct Pal {
    TuiDlg *d;
    char text[PAL_TEXT];
    u16 context;                /* of the user's window, for key labels */
    u16 found;                  /* commands in list[] */
    u16 count;                  /* to look at */
    u16 next;                   /* first one not looked at */
    u16 same;                   /* rows from the top that stay as shown */
    u8 fresh;                   /* nothing of this search is shown yet */
    u8 again;                   /* searching list[], not all */
    u8 as_line;                 /* the text is a command line */
    u16 exact;                  /* the command with this very name, or 0: it is
                                 * first, not one that has the text within */
    u16 list[1];
} Pal;

/* 1 if s contains the letters of t in either case. */
static int contains(const char *s, const char *t)
{
    char lo = (char)gus_tolower((u8)*t), up = (char)gus_toupper((u8)*t);
    u16 n = (u16)strlen(t);

    if (n == 0)
        return 1;
    for (; *s; s++)
        if ((*s == lo || *s == up) && gus_strnicmp(s, t, n) == 0)
            return 1;
    return 0;
}

/* Looks at up to a slice of commands and shows what it found. Returns 1 if
 * there are more. */
static int search(Pal *p)
{
    const u16 end = (u16)GUS_MIN(p->count, p->next + tui_pal_slice);
    u16 cmd;

    if (p->next == p->count)
        return 0;
    for (; p->next < end; p->next++) {
        cmd = p->again ? p->list[p->next] : tui_cmd_by_name(p->next);
        if (*tui_cmd_title(cmd) == 0 || cmd == p->exact)
            continue;           /* of a module that is not installed */
        if (contains(tui_cmd_title(cmd), p->text) ||
            contains(tui_cmd_name(cmd), p->text)) {
            if (p->found == p->next && p->again)
                p->same = (u16)(p->found + 1);
            p->list[p->found++] = cmd;
        }
    }
    if (p->fresh)
        tui_dlg_list_from(p->d, ID_PAL_LIST, p->found, p->same);
    else
        tui_dlg_list_more(p->d, ID_PAL_LIST, p->found);
    p->fresh = 0;
    return p->next < p->count;
}

static int pal_idle(void *ctx)
{
    return search((Pal *)ctx);
}

/* The text changed: starts a new search. */
static void filter(Pal *p)
{
    char old[PAL_TEXT];
    u16 n;

    memcpy(old, p->text, sizeof old);
    tui_dlg_get_text(p->d, ID_PAL_TEXT, p->text, sizeof p->text);
    n = (u16)strlen(old);
    p->again = (u8)(p->next == p->count && p->exact == 0 &&
                    strncmp(old, p->text, n) == 0);
    p->exact = tui_cmd_find(p->text);
    if (p->exact && *tui_cmd_title(p->exact) == 0)
        p->exact = 0;
    p->again = (u8)(p->again && p->exact == 0);
    p->count = p->again ? p->found : tui_cmd_named();
    p->next = p->found = p->same = 0;
    if (p->exact)
        p->list[p->found++] = p->exact;
    p->fresh = 1;
    if (p->count == 0)
        return;
    search(p);
}

/* A row: title, name, key. */
static void pal_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Pal *p = (const Pal *)ctx;
    u16 cmd = p->list[row], n, k;

    /* Not with gus_fmt(): this is most of the work of opening the palette. */
    n = gus_strlcpy(buf, tui_cmd_title(cmd), (u16)(size - 2));
    n = (u16)GUS_MIN(n, size - 3);
    if (n < COL_NAME - 1) {
        memset(buf + n, ' ', (u16)(COL_NAME - 1 - n));
        n = COL_NAME - 1;
    }
    buf[n++] = ' ';
    k = gus_strlcpy(buf + n, tui_cmd_name(cmd), (u16)(size - 1 - n));
    n = (u16)(n + GUS_MIN(k, size - 2 - n));
    if (n < COL_KEY - 1) {
        memset(buf + n, ' ', (u16)(COL_KEY - 1 - n));
        n = COL_KEY - 1;
    }
    buf[n++] = ' ';
    tui_key_label(cmd, p->context, buf + n, (u16)(size - n));
}

/* 1 if the text starts with the full name of a command. */
static int names_command(const char *text)
{
    char name[40];
    u16 n = 0;

    while (gus_isspace((u8)*text))
        text++;
    for (; *text && !gus_isspace((u8)*text) && n < sizeof name - 1; text++)
        name[n++] = *text;
    name[n] = 0;
    return tui_cmd_find(name) != 0;
}

static int pal_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Pal *p = (Pal *)ctx;

    if (msg == TUI_DM_CHANGE && id == ID_PAL_TEXT) {
        filter(p);
    } else if (msg == TUI_DM_BUTTON && id == IDOK) {
        while (search(p))
            ;
        if (p->found == 0) {
            p->as_line = (u8)names_command(p->text);
            if (!p->as_line) {
                scr_bell();
                return 1;
            }
        }
    }
    return 0;
}

/* Carries out the choice when the dialog is gone. */
static void run(u16 cmd)
{
    char arg[GUS_PATH_MAX];

    arg[0] = 0;
    if (tui_cmd_takes_arg(cmd) &&
        tui_prompt(tui_cmd_title(cmd), tui_str(STR_ARGUMENT), arg,
                   sizeof arg) != IDOK)
        return;
    tui_cmd_user(cmd, arg);
}

void tui_palette(void)
{
    static u8 open;             /* idle work or a macro may ask for it */
    u16 n = tui_cmd_named(), cmd = 0, i;
    TuiWin *w = tui_win_active();
    const char *topic;
    Pal *p;
    int r;

    if (open)
        return;
    p = (Pal *)mem_pcalloc((u16)(sizeof *p + n * sizeof(u16)));
    if (p == NULL || (p->d = tui_dlg_create(DLG_PALETTE, pal_proc, p)) ==
        NULL) {
        mem_pfree(p);
        scr_bell();
        return;
    }
    open = 1;
    p->context = (u16)(w != NULL ? w->cls->key_context : KC_GLOBAL);
    p->count = p->next = p->found = n;
    for (i = 0; i < n; i++)
        p->list[i] = tui_cmd_by_name(i);
    tui_dlg_list(p->d, ID_PAL_LIST, n, pal_row, p);
    tui_dlg_link(p->d, ID_PAL_LIST);
    p->d->idle = pal_idle;
    topic = tui_help_context("palette");
    r = tui_dlg_run(p->d);
    tui_help_context(topic);
    if (r == IDOK && !p->as_line)
        cmd = p->list[tui_dlg_get_sel(p->d, ID_PAL_LIST)];
    tui_dlg_free(p->d);
    open = 0;
    if (cmd) {
        run(cmd);
    } else if (r == IDOK) {
        tui_status_key();
        r = tui_cmd_line(p->text);
        if (r == GE_UNSUPPORTED && tui_status_timed())  /* it said why */
            tui_msgbox(tui_str(STR_ERROR_TITLE), tui_stat_msg, TUI_MB_ERROR);
        else if (r < GE_OK && r != GE_CANCEL)
            tui_error(p->text, r);
    }
    mem_pfree(p);
}
