/* tmdial.c -- Term: modems with the commands of Hayes (CD-12).
 *
 * Settings: dial.command (ATDT; ATDP for pulses), dial.prefix (digits before
 * every number, as for an outside line). */
#include "term_int.h"
#include "gusres.h"
#include <string.h>

#define ANSWER_MS 5000          /* to anything but dialling */
#define DIAL_MS 70000UL

int tm_number(const char *number, char *buf, u16 size)
{
    u16 n = 0;

    for (; *number && n < size - 1; number++)
        if (gus_isdigit((u8)*number) || strchr("+*#,", *number) != NULL)
            buf[n++] = *number;
        else if (gus_isalpha((u8)*number))
            break;                      /* "ext. 12", "home" */
    buf[n] = 0;
    return (int)n;
}

int tm_modem_final(const char *s)
{
    static const char *const finals[] = {
        "OK", "CONNECT", "BUSY", "ERROR", "NO "
    };
    int i;

    for (i = 0; i < (int)GUS_COUNT(finals); i++)
        if (strncmp(s, finals[i], strlen(finals[i])) == 0)
            return 1;
    return 0;
}

static void put(const char *s)
{
    os_ser_write((const u8 *)s, (u16)strlen(s));
}

int tm_modem_ask(const char *cmd, char *buf, u16 size, u32 ms)
{
    const u32 t0 = os_ticks();
    u32 t, shown_at = t0;
    u16 n = 0;
    i16 r;
    u8 c;

    while (os_ser_read(&c, 1) > 0)
        ;                               /* what it said before */
    put(cmd);
    put("\r");
    buf[0] = 0;
    for (;;) {
        r = os_ser_read(&c, 1);
        if (r < 0)
            return GE_IO;
        t = os_ticks();
        if (r == 0) {
            if (t - t0 > ms)
                return GE_IO;
            os_sleep(20);
        } else {
            if (tm != NULL && tm->online == TM_ON)
                tm_take(&c, 1);
            if (c >= ' ' && c < 127 && n < size - 1) {
                buf[n++] = (char)c;
                buf[n] = 0;
            } else if (c == '\r' || c == '\n') {
                if (tm_modem_final(buf))
                    return GE_OK;
                n = 0;
                buf[0] = 0;
            }
        }
        if (t - shown_at >= 200) {
            shown_at = t;
            if (tui_progress_update((u16)((t - t0) / (ms / 1000 + 1))) !=
                GE_OK)
                return GE_CANCEL;
        }
    }
}

/* Has the modem ready and lets it dial; the line is open. tail: ";" to stay in
 * command mode. Returns GE_OK with its answer, or an error that was shown. */
static int dial(const TmConn *c, const char *number, const char *tail,
                char *answer, u16 size)
{
    char cmd[80], digits[40], text[80];
    int r = GE_OK;

    if (tm_number(number, digits, sizeof digits) == 0) {
        tui_msgbox(tui_str(STR_TM_DIAL), tui_str(STR_TM_NO_NUMBER), TUI_MB_OK);
        return GE_CANCEL;
    }
    gus_fmt(text, sizeof text, tui_str(STR_TM_DIALLING), digits);
    tui_progress_begin(tui_str(STR_TM_DIAL), text);
    if (c->init[0]) {
        r = tm_modem_ask(c->init, answer, size, ANSWER_MS);
        if (r == GE_IO)                 /* it may have been asleep */
            r = tm_modem_ask(c->init, answer, size, ANSWER_MS);
    }
    if (r == GE_OK) {
        gus_fmt(cmd, sizeof cmd, "%s%s%s%s", app_setting("dial.command",
                "ATDT"), app_setting("dial.prefix", ""), digits, tail);
        r = tm_modem_ask(cmd, answer, size, DIAL_MS);
    }
    if (r == GE_CANCEL)
        put("\r");                      /* any character stops it */
    tui_progress_end();
    if (r == GE_IO)
        tui_msgbox(tui_str(STR_TM_DIAL), tui_str(STR_TM_NO_MODEM),
                   TUI_MB_ERROR);
    return r;
}

void tm_dial_connection(void)
{
    char answer[60];

    if (dial(&tm->conn, tm->conn.phone, "", answer, sizeof answer) != GE_OK)
        return;
    tm_show();
    if (strncmp(answer, "CONNECT", 7) == 0)
        tui_status_msg(answer);
    else
        tui_msgboxf(tui_str(STR_TM_DIAL), TUI_MB_OK, tui_str(STR_TM_ANSWER),
                    answer);
}

void tm_hangup(void)
{
    OsSerInfo i;

    tm_say(STR_TM_HANGING);
    tui_update();
    os_ser_hangup();
    os_ser_info(&i);
    if (i.carrier && tm->conn.modem) {
        /* It does not heed DTR: its attention, with a pause on both sides. */
        put("+++");
        os_sleep(1200);
        put("ATH\r");
    }
}

int term_dial(const char *number)
{
    char answer[60];
    OsSerInfo i;
    TmConn c;
    u8 *ring;
    int r;

    os_ser_info(&i);
    if (i.open) {
        tui_msgbox(tui_str(STR_TM_DIAL), tui_str(STR_TM_IN_USE), TUI_MB_OK);
        return GE_BUSY;
    }
    r = tm_find(NULL, &c);
    if (r != GE_OK) {
        tui_msgbox(tui_str(STR_TM_DIAL), tui_str(STR_TM_WHICH), TUI_MB_OK);
        return GE_CANCEL;
    }
    ring = (u8 *)mem_palloc(512);
    r = ring == NULL ? GE_NOMEM : os_ser_open(c.line, &c.set, ring, 512);
    if (r != GE_OK) {
        mem_pfree(ring);
        gus_fmt(answer, sizeof answer, tui_str(STR_TM_OPEN), c.line);
        tui_error(answer, r);
        return GE_CANCEL;
    }
    r = dial(&c, number, ";", answer, sizeof answer);
    if (r == GE_OK && strcmp(answer, "OK") != 0) {
        tui_msgboxf(tui_str(STR_TM_DIAL), TUI_MB_OK, tui_str(STR_TM_ANSWER),
                    answer);
        r = GE_CANCEL;
    }
    if (r == GE_OK)
        tui_msgbox(tui_str(STR_TM_DIAL), tui_str(STR_TM_LIFT), TUI_MB_OK);
    put("ATH\r");
    os_sleep(200);
    os_ser_close();
    mem_pfree(ring);
    return r == GE_OK ? GE_OK : GE_CANCEL;
}
