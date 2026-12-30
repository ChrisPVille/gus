/* ntmain.c -- Notes as a module of the session; the quick note (NT-5). */
#include "nt_int.h"
#include "gusres.h"
#include <string.h>

/* ================= adding notes ================= */

int notes_add(const char *title, const char *text, const char *tags,
              char *path, u16 size)
{
    char dir[GUS_PATH_MAX], own[GUS_PATH_MAX], first[NT_TITLE];
    u16 n;
    int rc = nt_book_dir(dir, sizeof dir, NULL), here, known;

    if (path == NULL) {
        path = own;
        size = sizeof own;
    }
    if (rc != GE_OK)
        return rc;
    if (title == NULL || *title == 0) {
        /* The first line, or as many words of it as fit. */
        n = (u16)strcspn(text, "\r\n");
        if (n >= NT_TITLE) {
            for (n = NT_TITLE - 1; n > 20 && text[n] != ' '; n--)
                ;
        }
        memcpy(first, text, n);
        first[n] = 0;
        title = first;
        /* A longer line stays whole in the text. */
        if (text[n] == '\r' || text[n] == '\n' || text[n] == 0) {
            text += n;
            text += *text == '\r';
            text += *text == '\n';
        }
    }
    here = nt_now != NULL && strcmp(nt_now->book.dir, dir) == 0;
    known = here && nt_book_known(&nt_now->book);
    rc = nt_create(dir, title, text, tags, path, size);
    if (rc == GE_OK && here)
        nt_written(nt_now, path, known);
    return rc;
}

int nt_capture(const char *text)
{
    char buf[256], title[NT_TITLE], tags[NT_TAGS];
    const char *topic;
    TuiDlg *d;
    int id, rc;

    if (text != NULL) {
        rc = notes_add(NULL, text, NULL, NULL, 0);
    } else {
        d = tui_dlg_create(DLG_NT_CAPTURE, NULL, NULL);
        if (d == NULL)
            return GE_NOMEM;
        topic = tui_help_context("notes.quick");
        id = tui_dlg_run(d);
        tui_help_context(topic);
        tui_dlg_get_text(d, ID_NT_TEXT, buf, sizeof buf);
        tui_dlg_get_text(d, ID_NT_TITLE, title, sizeof title);
        tui_dlg_get_text(d, ID_NT_TAGS, tags, sizeof tags);
        tui_dlg_free(d);
        if (id != IDOK || (buf[0] == 0 && title[0] == 0))
            return GE_CANCEL;
        rc = notes_add(title, buf, tags, NULL, 0);
    }
    if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_NT_KEPT), nt_book_name());
    else
        nt_error(STR_NT_CANNOT_MAKE, "", rc);
    return rc;
}

/* ================= commands that work everywhere ================= */

static int command(void *ctx, u16 cmd, const TuiArg *arg)
{
    (void)ctx;
    switch (cmd) {
    case CMD_APP_QUIT:
        /* Without a question: notes are always saved. */
        if (nt_now != NULL && !nt_leave(nt_now))
            return GE_OK;
        if (nt_now != NULL) {
            nt_keep_end(nt_now);
            nt_now->behind = 1; /* another module may stay */
        }
        return GE_UNSUPPORTED;
    case CMD_NOTES_OPEN:
        return nt_open(NULL);
    case CMD_NOTES_CAPTURE:
        return nt_capture(arg->str);
#ifdef GUS_FULL
    case CMD_NOTES_JOURNAL:
        return notes_journal(tui_today());
#endif
    }
    return GE_UNSUPPORTED;
}

static u8 state(void *ctx, u16 cmd)
{
    (void)ctx;
#ifdef GUS_FULL
    if (cmd == CMD_NOTES_JOURNAL)
        return TUI_CS_ENABLED;
#endif
    return (u8)(cmd == CMD_NOTES_OPEN || cmd == CMD_NOTES_CAPTURE
                ? TUI_CS_ENABLED : TUI_CS_UNKNOWN);
}

static int init(void)
{
    nt_now = NULL;
    app_go_set("notes", nt_go_pos);
    return tui_cmd_handler(command, state, NULL);
}

const GusModule notes_module = {
    "notes", "Notes", NULL, init, nt_open, nt_batch, NULL
};
