/* tui_stat.c -- the status line. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define MSG_TICKS 5             /* seconds a message stays */

static char usual[48];          /* default_hint(), "" if not made yet */
static char hint[100];
static char info[50];
char tui_stat_msg[100];
static u8 msg_left;             /* ticks until tui_stat_msg goes, 0 = none */
static char over[100];
static u8 is_over;              /* 2: tui_status_name() */

/* Marks columns x0 .. x1-1 for painting. */
static void damage_cols(int x0, int x1)
{
    ScrRect r;

    r.x0 = (i16)GUS_MAX(x0, 0);
    r.x1 = (i16)x1;
    r.y1 = (i16)scr_rows();
    r.y0 = (i16)(r.y1 - 1);
    tui_damage_win(NULL, &r);
}

/* Marks columns x to the right end. */
static void damage(int x)
{
    damage_cols(x, scr_cols());
}

void tui_status_hint(const char *text)
{
    if (strncmp(hint, text, sizeof hint - 1) == 0)
        return;
    gus_strlcpy(hint, text, sizeof hint);
    damage(0);
}

void tui_status_info(const char *text)
{
    int old = (int)strlen(info), len, a, b, x;

    if (strncmp(info, text, sizeof info - 1) == 0)
        return;
    len = GUS_MIN((int)strlen(text), (int)sizeof info - 1);
    if (len == old) {           /* a number changed: only what differs */
        for (a = 0; info[a] == text[a]; a++)
            ;
        for (b = len; info[b - 1] == text[b - 1]; b--)
            ;
        memcpy(info, text, (u16)len);
        x = GUS_MAX(scr_cols() - 2 - len, 0) + 1;
        damage_cols(x + a, GUS_MAX(x + b, 1));
        return;
    }
    gus_strlcpy(info, text, sizeof info);
    /* One column of space on either side; more if the hint reappears. */
    damage(scr_cols() - 2 - (len < old ? scr_cols() : len));
}

void tui_status_msg(const char *text)
{
    gus_strlcpy(tui_stat_msg, text, sizeof tui_stat_msg);
    msg_left = MSG_TICKS;
    if (tui_linear)
        tui_say(text);
    damage(0);
}

void tui_status_msgf(const char *fmt, ...)
{
    char buf[sizeof tui_stat_msg];
    va_list ap;

    va_start(ap, fmt);
    gus_vfmt(buf, sizeof buf, fmt, ap);
    va_end(ap);
    tui_status_msg(buf);
}

void tui_status_over(const char *text)
{
    if (text == NULL ? !is_over : is_over == 1 && strcmp(over, text) == 0)
        return;
    is_over = text != NULL;
    gus_strlcpy(over, is_over ? text : "", sizeof over);
    damage(0);
}

const char *tui_status_is_over(void)
{
    return is_over == 1 ? over : NULL;
}

void tui_status_name(const char *text)
{
    if (is_over != 1) {
        tui_status_over(text);
        is_over <<= 1;
    }
}

void tui_status_key(void)
{
    if (msg_left) {
        msg_left = 0;
        damage(0);
    }
}

void tui_status_tick(void)
{
    if (msg_left && --msg_left == 0)
        damage(0);
}

int tui_status_timed(void)
{
    return msg_left > 0;
}

void tui_status_reset(void)
{
    hint[0] = info[0] = 0;
    msg_left = is_over = 0;
    usual[0] = 0;
}

/* The hint shown when the application has set none. It is kept: each message
 * of a long task paints the line anew. */
static const char *default_hint(void)
{
    char menu[16], help[16];

    if (usual[0] == 0) {
        tui_key_label(CMD_APP_MENU, KC_GLOBAL, menu, sizeof menu);
        tui_key_label(CMD_APP_HELP, KC_GLOBAL, help, sizeof help);
        gus_fmt(usual, sizeof usual, tui_str(STR_HINT), menu, help);
    }
    return usual;
}

void tui_status_new_keys(void)
{
    usual[0] = 0;
}

void tui_status_paint(void)
{
    ScrAttr a = tui_attr(TR_STATUS), key = tui_attr(TR_STATUS_KEY);
    ScrRect clip;
    const char *s = hint;
    int y = scr_rows() - 1, end = scr_cols(), len = (int)strlen(info);
    int x = 1, n, on = 0, plain = 0;

    if (len > 0) {
        end = GUS_MAX(end - 2 - len, 0);
        scr_put(end, y, ' ', a);
        scr_puts(end + 1, y, info, a);
        scr_put(end + 1 + len, y, ' ', a);
    }
    scr_get_clip(&clip);
    if (clip.x0 >= end)
        return;                 /* only the right part changed */
    if (is_over && !(is_over > 1 && msg_left)) {
        s = over;
        plain = is_over > 1;
    } else if (msg_left) {
        s = tui_stat_msg;
        a = tui_attr(TR_STATUS_MSG);
        plain = 1;
    } else if (*s == 0) {
        s = default_hint();
    }
    scr_put(0, y, ' ', a);
    while (*s && x < end) {
        for (n = 0; s[n] && (plain || s[n] != '~'); n++)
            ;
        scr_putn(x, y, (const u8 *)s, GUS_MIN(n, end - x), on ? key : a);
        x += n;
        s += n;
        if (*s == '~') {
            on = !on;
            s++;
        }
    }
    if (x < end)
        scr_fill(x, y, end - x, 1, ' ', a);
}
