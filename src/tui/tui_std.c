/* tui_std.c -- small standard dialogs: messages, a prompt, a choice, the
 * progress box. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_dlg.h"
#include "gusres.h"
#include <string.h>

#define MSG_BYTES 600           /* longest text of tui_msgboxf */
#define PROGRESS_MS 300         /* L3: what takes less shows no box, */
#define REST_MS 1000            /* nor what will be over so soon, */
#define SURE_MS 2000            /* unless it has taken so long */
#define PAINT_MS 250            /* between two changes of the bar */

int tui_wrap(const char *s, int width, const char **next)
{
    int n = 0, space = 0, end;

    while (s[n] && s[n] != '\n' && n < width) {
        if (s[n] == ' ')
            space = n;
        n++;
    }
    end = n;
    if (s[n] && s[n] != '\n') {
        if (s[n] != ' ' && space > 0)
            end = n = space;
        while (s[n] == ' ')
            n++;
    }
    *next = s[n] == '\n' ? s + n + 1 : s[n] ? s + n : NULL;
    while (end > 0 && s[end - 1] == ' ')
        end--;
    return end;
}

/* ================= messages ================= */

typedef struct Button {
    int id;
    u8 sets;                    /* bit n: belongs to button set n */
} Button;

static const Button buttons[] = {
    { IDYES, 0x0C }, { IDNO, 0x0C }, { IDOK, 0x03 }, { IDCANCEL, 0x0A }
};

/* Rows the text takes at a width, and the longest of them. */
static int text_rows(const char *s, int width, int *longest)
{
    const char *next;
    int rows = 0, n;

    for (*longest = 0; s != NULL; s = next, rows++) {
        n = tui_wrap(s, width, &next);
        *longest = GUS_MAX(*longest, n);
    }
    return rows;
}

/* Sizes the dialog to its text and puts the buttons of the set in the
 * middle below. */
static void layout_msg(TuiDlg *d, const char *text, int set)
{
    int max = GUS_MIN(scr_cols() - 8, 60), width, rows, total = -2, x, w;
    u16 i;

    rows = text_rows(text, max, &width);
    rows = GUS_MIN(rows, GUS_MAX(scr_rows() - 8, 1));
    for (i = 0; i < GUS_COUNT(buttons); i++)
        if (buttons[i].sets & (1 << set))
            total += 12;
    w = GUS_MAX(width, total);
    w = GUS_MAX(w, GUS_MIN((int)strlen(d->title) + 4, max));
    tui_dlg_place(d, ID_MSG_TEXT, 2 + (w - width) / 2, 1, width, rows);
    x = 2 + (w - total) / 2;
    for (i = 0; i < GUS_COUNT(buttons); i++) {
        if (buttons[i].sets & (1 << set)) {
            tui_dlg_place(d, buttons[i].id, x, rows + 2, 10, 1);
            x += 12;
        } else {
            tui_dlg_place(d, buttons[i].id, 0, 0, 0, 0);
        }
    }
    tui_dlg_size(d, w + 6, rows + 5);
}

/* The first button has the focus. Esc is Cancel, or No in a box that only
 * has Yes and No; a box with OK alone always returns IDOK. */
static int msgbox(const char *title, const char *text, int flags)
{
    TuiDlg *d = tui_dlg_create(DLG_MSGBOX, NULL, NULL);
    int set = flags & 3, id;

    if (flags & TUI_MB_ERROR)
        scr_bell();
    if (d == NULL) {
        tui_status_msg(text);
    } else {
        tui_dlg_title(d, title != NULL ? title : "");
        d->error = (flags & TUI_MB_ERROR) != 0;
        tui_dlg_text_ref(d, ID_MSG_TEXT, text);
        layout_msg(d, text, set);
        tui_dlg_focus(d, set == TUI_MB_YESNO || set == TUI_MB_YESNOCANCEL ?
                      IDYES : IDOK);
    }
    id = tui_dlg_run(d);
    tui_dlg_free(d);
    if (id == IDCANCEL && set == TUI_MB_OK)
        return IDOK;
    return id == IDCANCEL && set == TUI_MB_YESNO ? IDNO : id;
}

int tui_msgbox(const char *title, const char *text, int flags)
{
    const u16 n = (u16)(strlen(text) + 1);
    char *copy = (char *)mem_palloc(n);
    int id;

    if (copy != NULL)
        text = (const char *)memcpy(copy, text, n);
    id = msgbox(title, text, flags);
    mem_pfree(copy);
    return id;
}

int tui_msgboxf(const char *title, int flags, const char *fmt, ...)
{
    char *buf = (char *)mem_palloc(MSG_BYTES);
    va_list ap;
    int id;

    if (buf == NULL)
        return tui_msgbox(title, fmt, flags);
    va_start(ap, fmt);
    gus_vfmt(buf, MSG_BYTES, fmt, ap);
    va_end(ap);
    id = msgbox(title, buf, flags);
    mem_pfree(buf);
    return id;
}

const char *tui_reason(int status)
{
    /* STR_GE_* are in the order of the codes. */
    if (status < GE_OK && status >= GE_NOTREADY)
        return tui_str((u16)(STR_GE_NOMEM - 1 - status));
    return tui_str(STR_GE_OTHER);
}

void tui_error(const char *what, int status)
{
    tui_msgboxf(tui_str(STR_ERROR_TITLE), TUI_MB_ERROR, tui_str(STR_CANNOT),
                what, tui_reason(status));
}

/* ================= one line, one of many ================= */

static int prompt(const char *title, const char *label, char *buf, u16 size,
                  u8 flag)
{
    TuiDlg *d;
    int id;

    if (size < 2)
        return IDCANCEL;
    d = tui_dlg_create(DLG_PROMPT, NULL, NULL);
    if (d != NULL) {
        tui_dlg_title(d, title);
        tui_dlg_mark(d, ID_PROMPT_LABEL, label);
        tui_dlg_limit(d, ID_PROMPT_TEXT, (u16)(size - 1));
        d->ctl[tui_dlg_index(d, ID_PROMPT_TEXT)].flags |= flag;
        tui_dlg_set_text(d, ID_PROMPT_TEXT, buf);
    }
    id = tui_dlg_run(d);
    if (id == IDOK)
        tui_dlg_get_text(d, ID_PROMPT_TEXT, buf, size);
    tui_dlg_free(d);
    return id;
}

int tui_prompt(const char *title, const char *label, char *buf, u16 size)
{
    return prompt(title, label, buf, size, 0);
}

int tui_prompt_file(const char *title, const char *label, char *buf, u16 size)
{
    return prompt(title, label, buf, size, RCF_FILE);
}

static void pick_row(void *ctx, u16 row, char *buf, u16 size)
{
    gus_strlcpy(buf, (*(const char *const **)ctx)[row], size);
}

int tui_pick(const char *title, const char *const *items, int n, int sel)
{
    TuiDlg *d;
    int i, w = 22, h, id;

    if (n < 1)
        return -1;
    d = tui_dlg_create(DLG_PICK, NULL, NULL);
    if (d != NULL) {
        d->once = 1;            /* it is there for nothing else */
        w = GUS_MAX(w, (int)strlen(title) + 4);
        for (i = 0; i < n; i++)
            w = GUS_MAX(w, (int)strlen(items[i]) + 3);
        w = GUS_MIN(w, scr_cols() - 8);
        h = GUS_MIN(n, scr_rows() - 9);
        tui_dlg_title(d, title);
        tui_dlg_size(d, w + 6, h + 5);
        tui_dlg_place(d, ID_PICK_LIST, 2, 1, w, h);
        tui_dlg_place(d, IDOK, 2 + (w - 22) / 2, h + 2, 10, 1);
        tui_dlg_place(d, IDCANCEL, 14 + (w - 22) / 2, h + 2, 10, 1);
        tui_dlg_list(d, ID_PICK_LIST, (u16)n, pick_row, &items);
        tui_dlg_set_sel(d, ID_PICK_LIST, (u16)GUS_MAX(sel, 0));
    }
    id = tui_dlg_run(d);
    i = id == IDOK ? (int)tui_dlg_get_sel(d, ID_PICK_LIST) : -1;
    tui_dlg_free(d);
    return i;
}

/* ================= progress ================= */

static struct {
    TuiDlg *d;                  /* NULL until the box is shown */
    char title[TW_TITLE_MAX], text[60];
    u32 start, painted;
    u8 depth;                   /* begins without end */
    u8 failed;                  /* no memory for the box */
    u8 cancelled;
    u8 percent;                 /* shown in the box */
} prog;

u32 (*tui_progress_clock)(void) = os_ticks;

/* A task within a task
 * does not get a box of its own. */
void tui_progress_begin(const char *title, const char *text)
{
    if (prog.depth++ > 0)
        return;
    tui_ahead_begin();
    prog.d = NULL;
    gus_strlcpy(prog.title, title, sizeof prog.title);
    gus_strlcpy(prog.text, text, sizeof prog.text);
    prog.start = tui_progress_clock();
    prog.failed = prog.cancelled = 0;
}

void tui_progress_text(const char *text)
{
    if (prog.depth != 1)
        return;
    gus_strlcpy(prog.text, text, sizeof prog.text);
    if (prog.d != NULL)
        tui_dlg_text_ref(prog.d, ID_PROG_TEXT, prog.text);
}

static void show_progress(void)
{
    TuiDlg *d = tui_dlg_create(DLG_PROGRESS, NULL, NULL);

    if (d != NULL) {
        tui_dlg_title(d, prog.title);
        tui_dlg_text_ref(d, ID_PROG_TEXT, prog.text);
        /* Passive: the user's window stays the active one. */
        if (!tui_dlg_show(d, 1)) {
            tui_dlg_free(d);
            d = NULL;
        }
    }
    prog.d = d;
    prog.failed = d == NULL;
    prog.percent = 255;
}

/* Reads what has been typed under the box: Esc is for it, other keys wait for
 * the end of the task. */
static void read_keys(void)
{
    ScrEvent ev;
    int r;

    while ((r = scr_read(&ev, 0)) > 0) {
        if (ev.type == SCR_EV_KEY && ev.key == SK_ESC)
            prog.cancelled = 1;
        else if (ev.type == SCR_EV_KEY)
            tui_ahead_put(ev.key);
        else if (ev.type == SCR_EV_NOCHAR)
            tui_no_char_ahead(((u32)(u16)ev.x << 16) | ev.key);
        else if (ev.type == SCR_EV_RESIZE)
            tui_win_screen_resized();
    }
    if (r < 0) {
        tui_quit(GE_EOF);       /* the terminal is gone */
        prog.cancelled = 1;
    }
}

/* 1 if the box is not worth it yet: the task is young, or nearly over. */
static int too_soon(u16 permille)
{
    const u32 t = tui_progress_clock() - prog.start;

    return t < PROGRESS_MS ||
        (t < SURE_MS && permille > 0 && permille <= 1000 &&
         t * (u32)(1000 - permille) < (u32)REST_MS * permille);
}

/* Some tasks call this after every slice of 20 ms: it only touches the box
 * when the number in it changes, and then a few times a second.
 * Reads the input itself instead of running the event loop, so that it can
 * be used in commands, dialogs and idle work alike. Until the box is there
 * nothing is read: the terminal keeps what the user types ahead during short
 * tasks. */
int tui_progress_update(u16 permille)
{
    if (prog.depth == 0)
        return GE_OK;
    if (prog.d == NULL && !prog.failed) {
        if (too_soon(permille))
            return GE_OK;
        show_progress();
    }
    read_keys();
    if (prog.d != NULL && permille / 10 != prog.percent &&
        (prog.percent == 255 || tui_linear ||
         tui_progress_clock() - prog.painted >= PAINT_MS)) {
        prog.painted = tui_progress_clock();
        if (tui_linear && permille / 250 != prog.percent / 25 && permille > 0)
            tui_sayf("%s %u %%", prog.text, permille / 250 * 25);
        prog.percent = (u8)(permille / 10);
        tui_dlg_set_progress(prog.d, ID_PROG_BAR, permille);
    }
    if (tui_stale)
        tui_update();
    return prog.cancelled ? GE_CANCEL : GE_OK;
}

void tui_progress_end(void)
{
    if (prog.depth == 0 || --prog.depth > 0)
        return;
    if (prog.d != NULL) {
        read_keys();            /* the last ones typed under the box */
        if (tui_watch != NULL)
            tui_watch(TUI_W_TASK, tui_progress_clock() - prog.start, NULL);
    }
    tui_dlg_free(prog.d);
    prog.d = NULL;
}
