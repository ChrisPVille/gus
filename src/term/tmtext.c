/* tmtext.c -- Term: what comes into a file, a file as if it were typed, and
 * the printer of the other side. */
#include "term_int.h"
#include "gusres.h"
#include <string.h>

#define LOG_BUF 512

/* ================= capture ================= */

void tm_log_begin(void)
{
    char *const path = (char *)app_kept(KEPT_TERM_LOG, GUS_PATH_MAX, tui_str(STR_TM_LOG));
    TuiDlg *d;
    char dir[GUS_PATH_MAX];
    int id, all, add;
    OsFile f;

    if (path == NULL)
        return;
    if (path[0] == 0 && os_dir_data(dir, sizeof dir) == GE_OK)
        os_path_join(path, GUS_PATH_MAX, dir, "term.txt");
    d = tui_dlg_create(DLG_TM_LOG, NULL, NULL);
    if (d == NULL)
        return;
    tui_dlg_set_text(d, ID_TM_LOGFILE, path);
    tui_dlg_set_check(d, ID_TM_LOGADD, 1);
    id = tui_dlg_run(d);
    tui_dlg_get_text(d, ID_TM_LOGFILE, dir, sizeof dir);
    all = tui_dlg_get_check(d, ID_TM_LOGALL);
    add = tui_dlg_get_check(d, ID_TM_LOGADD);
    tui_dlg_free(d);
    if (id != IDOK || dir[0] == 0)
        return;
    gus_strlcpy(path, dir, GUS_PATH_MAX);
    tm->log_buf = (u8 *)mem_palloc(LOG_BUF);
    f = tm->log_buf == NULL ? GE_NOMEM
        : os_open(dir, OS_WR | OS_CREATE | (add ? OS_APPEND : OS_TRUNC));
    if (f < 0) {
        mem_pfree(tm->log_buf);
        tm->log_buf = NULL;
        tui_error(tui_str(STR_TM_LOG), f);
        return;
    }
    tm->log = f;
    tm->log_all = (u8)all;
    tm->log_state = tm->log_dirty = 0;
    io_wr_file(&tm->logw, f, tm->log_buf, LOG_BUF);
}

void tm_log_end(void)
{
    int r;

    if (tm->log < 0)
        return;
    r = io_flush(&tm->logw);
    if (os_close(tm->log) != GE_OK && r == GE_OK)
        r = GE_IO;
    tm->log = -1;
    mem_pfree(tm->log_buf);
    tm->log_buf = NULL;
    if (r != GE_OK)
        tui_error(tui_str(STR_TM_LOG), r);
}

/* The disk is full: it ends, and the user hears of it from the loop. */
static void check(void)
{
    if (io_wr_err(&tm->logw) == GE_OK)
        return;
    os_close(tm->log);
    tm->log = -1;
    mem_pfree(tm->log_buf);
    tm->log_buf = NULL;
    app_notify(tui_str(STR_TM_LOG_FULL));
}

void tm_log_flush(void)
{
    if (tm->log < 0)
        return;
    io_flush(&tm->logw);
    tm->log_dirty = 0;
    check();
}

/* As text: without the sequences that move the cursor and colour. */
static int is_text(u8 c)
{
    switch (tm->log_state) {
    case 1:                             /* after Esc */
        tm->log_state = (u8)(c == '[' ? 2 : c == ']' || c == 'P' ? 3
                             : c < '0' ? 1 : 0);
        return 0;
    case 2:
        if (c >= 64)
            tm->log_state = 0;
        return 0;
    case 3:
        if (c == 7 || c == '\\')
            tm->log_state = 0;
        return 0;
    }
    if (c == 27)
        tm->log_state = 1;
    return c >= ' ' ? c != 127 : c == '\t' || c == '\n';
}

void tm_log_put(const u8 *s, u16 n)
{
    u16 i;

    if (tm->log_all) {
        io_write(&tm->logw, s, n);
    } else {
        for (i = 0; i < n; i++)
            if (is_text(s[i])) {
                if (s[i] == '\n' && os_names_83())
                    io_putc(&tm->logw, '\r');
                io_putc(&tm->logw, s[i]);
            }
    }
    tm->log_dirty = 1;
    check();
}

/* ================= sending a text ================= */

void tm_text_begin(void)
{
    char *const path = (char *)app_kept(KEPT_TERM_TEXT, GUS_PATH_MAX, tui_str(STR_TM_TEXT));
    static char pause[8];
    OsStat st;
    i32 ms = 0;
    OsFile f;

    if (path == NULL)
        return;
    if (path[0] == 0)
        gus_strlcpy(path, app_start_dir(), GUS_PATH_MAX);
    if (tui_file_dialog(tui_str(STR_TM_TEXT), path, GUS_PATH_MAX, NULL,
                        TUI_FD_OPEN) != IDOK)
        return;
    if (pause[0] == 0)
        gus_strlcpy(pause, "0", sizeof pause);
    if (tui_prompt(tui_str(STR_TM_TEXT), tui_str(STR_TM_PAUSE), pause,
                   sizeof pause) != IDOK)
        return;
    gus_atoi(pause, &ms);
    f = os_open(path, OS_RD);
    if (f < 0) {
        tui_error(tui_str(STR_TM_READ), f);
        return;
    }
    tm->text = f;
    tm->text_size = os_stat(path, &st) == GE_OK ? st.size : 0;
    tm->text_at = 0;
    tm->text_pause = (u16)GUS_MIN(GUS_MAX(ms, 0), 10000);
    tm->text_n = tm->text_pos = tm->text_waits = tm->text_cr = 0;
}

void tm_text_end(void)
{
    if (tm->text < 0)
        return;
    os_close(tm->text);
    tm->text = -1;
}

/* Lines end as the Enter key ends them. Returns 1 if the character is sent. */
static int as_typed(u8 *c)
{
    const u8 was = tm->text_cr;

    tm->text_cr = (u8)(*c == '\r');
    if (*c == '\n') {
        *c = '\r';
        return !was;
    }
    return 1;
}

int tm_text_slice(void)
{
    const u32 now = tui_clock();
    int sent = 0;
    i16 n;
    u8 c;

    tm->in_at = now;                    /* asked again soon */
    if (tm->text_waits && (i32)(now - tm->text_wait) < 0)
        return 0;
    tm->text_waits = 0;
    while (sent < (int)sizeof tm->text_buf && tm->nout == 0) {
        if (tm->text_pos == tm->text_n) {
            n = os_read(tm->text, tm->text_buf, sizeof tm->text_buf);
            if (n <= 0) {
                tm_text_end();
                if (n < 0)
                    tui_error(tui_str(STR_TM_READ), n);
                else
                    tm_say(STR_TM_SENT);
                tm_status();
                return 0;
            }
            tm->text_n = (u8)n;
            tm->text_pos = 0;
        }
        c = tm->text_buf[tm->text_pos];
        if (as_typed(&c)) {
            if (os_ser_write(&c, 1) != 1) {
                tm->text_cr = 0;
                return 0;               /* it is held back */
            }
            sent++;
            if (tm->echo) {
                te_emu_feed(&tm->emu, &c, 1);
                if (c == '\r')
                    te_emu_feed(&tm->emu, (const u8 *)"\n", 1);
                tm->dirty = 1;
            }
        }
        tm->text_pos++;
        tm->text_at++;
        if (c == '\r' && tm->text_pause) {
            tm->text_wait = now + tm->text_pause;
            tm->text_waits = 1;
            tm_status();
            return 0;
        }
    }
    return sent > 0;
}

/* ================= the printer ================= */

void tm_print(const u8 *s, u16 n)
{
    const char *name;
    int r;

    if (n == 0) {
        if (tm->printer >= 0) {
            r = os_spool_close(tm->printer);
            if (r != GE_OK)
                app_notify(tui_str(STR_TM_NO_PRINT));
        }
        tm->printer = -1;
        tm->print_bad = 0;
        return;
    }
    if (tm->printer < 0 && !tm->print_bad) {
        name = app_setting("printer", "");
        tm->printer = os_spool_open(*name ? name : NULL);
    }
    if (tm->printer < 0 || os_write(tm->printer, s, n) < 0) {
        if (!tm->print_bad)
            app_notify(tui_str(STR_TM_NO_PRINT));
        tm->print_bad = 1;
    }
}
