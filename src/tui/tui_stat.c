/* tui_stat.c -- the last line (docs/phase2a/lastline.md).
 *
 * It shows one thing at a time, the first that there is:
 *   1. a hint for what goes on: an open menu, a lone Esc (tui_status_over)
 *   2. a message (tui_status_msg)
 *   3. a note about the place of the cursor (tui_status_note), or else the name
 *      of the character there (tui_status_name)
 *   4. the keys of a dialog, or the fields at the right (tui_status_info) and
 *      as many keys as there is room for at the left (tui_status_hint)
 * All but the last have the whole line. Painting the fields again after a
 * message is 110 bytes: that waits for a pause in the typing. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define MSG_TICKS 5             /* seconds a message stays */
#define MSG_KEY 255             /* it stays until a key */
#define MARK '\1'               /* around a key in a message */
#define NAME 2                  /* a note: the name of the character */

static char usual[64];          /* usual_hint(), "" if not made yet */
static char hint[100];
static char info[100];          /* the fields that fit, as they are shown */
char tui_stat_msg[100];         /* the message or the note */
static u8 msg_left;             /* ticks until the message goes, 0 = none */
static u8 is_note;              /* tui_stat_msg is a note of a window, or NAME */
static u8 going;                /* a key came: it goes in the next pause */
static u8 hold;                 /* but not for so many ticks */
static char over[100];
static char is_over;            /* what is around a key in over, 0: not shown */
static u8 dialogs;              /* open */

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

static void damage(void)
{
    damage_cols(0, scr_cols());
}

static int has_msg(void)
{
    return msg_left || is_note;
}

static void msg_off(void)
{
    msg_left = is_note = going = hold = 0;
    damage();
}

void tui_status_hint(const char *text)
{
    if (strncmp(hint, text, sizeof hint - 1) == 0)
        return;
    gus_strlcpy(hint, text, sizeof hint);
    damage();
}

/* Puts the fields into buf that fit into room cells. Those of the lowest rank
 * are left out first. */
static void choose(const char *text, char *buf, int room)
{
    const char *p;
    char out = '0', least;
    int n;

    do {
        least = '9';
        n = 0;
        for (p = text; *p; p += *p == '\n') {
            const char rank = *p++;

            if (rank > out) {
                least = GUS_MIN(least, rank);
                while (n == 0 && *p == ' ')
                    p++;
                while (*p && *p != '\n' && n < (int)sizeof info - 1)
                    buf[n++] = *p++;
            }
            while (*p && *p != '\n')
                p++;
        }
        out = least;
    } while (n > room && least < '9');
    buf[n] = 0;
}

void tui_status_info(const char *text)
{
    char buf[sizeof info];
    int len, a, b, x;

    if (strchr(text, '\n') != NULL)
        choose(text, buf, scr_cols() - 2);
    else
        gus_strlcpy(buf, text, sizeof buf);
    if (going && !hold)
        msg_off();
    if (strcmp(info, buf) == 0)
        return;
    len = (int)strlen(buf);
    if (is_over || has_msg() || dialogs) {
        ;                       /* they cannot be seen now */
    } else if (len == (int)strlen(info)) {
        for (a = 0; info[a] == buf[a]; a++)     /* only what differs */
            ;
        for (b = len; info[b - 1] == buf[b - 1]; b--)
            ;
        x = scr_cols() - 1 - len;
        damage_cols(x + a, GUS_MAX(x + b, 1));
    } else {
        damage();
    }
    memcpy(info, buf, (u16)(len + 1));
}

/* Tells a message without the marks of its keys. */
static void tell(void)
{
    char buf[sizeof tui_stat_msg], *d = buf;
    const char *s = tui_stat_msg;

    do
        if (*s != MARK)
            *d++ = *s;
    while (*s++);
    tui_say(buf);
}

static void put(const char *text)
{
    gus_strlcpy(tui_stat_msg, text, sizeof tui_stat_msg);
    going = hold = 0;
    if (tui_linear)
        tell();
    damage();
}

void tui_status_msg(const char *text)
{
    msg_left = MSG_TICKS;
    if (*text == '!') {
        msg_left = MSG_KEY;
        text++;
    } else if (*text == 0) {
        msg_left = 0;
    }
    is_note = 0;
    put(text);
}

void tui_status_msgf(const char *fmt, ...)
{
    char buf[sizeof tui_stat_msg + 1], own[sizeof tui_stat_msg];
    va_list ap;
    char *p;

    /* Tildes of the values are not marks. */
    gus_strlcpy(own, fmt, sizeof own);
    for (p = own; *p; p++)
        if (*p == '~')
            *p = MARK;
    va_start(ap, fmt);
    gus_vfmt(buf, sizeof buf, own, ap);
    va_end(ap);
    tui_status_msg(buf);
}

void tui_status_hold(void)
{
    hold = 3;
}

/* A note, or what takes the one of this kind away. */
static int note(const char *text, u8 kind)
{
    if (text == NULL) {
        if (is_note == kind)
            msg_off();
        return 1;
    }
    if ((msg_left && (!going || hold)) || (is_note && kind > is_note))
        return 0;
    if (is_note == kind && strncmp(tui_stat_msg, text, sizeof tui_stat_msg - 1) == 0)
        return 1;
    msg_left = 0;
    is_note = kind;
    put(text);
    return 1;
}

int tui_status_note(const char *text)
{
    return note(text, 1);
}

int tui_status_name(const char *text)
{
    return note(text, NAME);
}

int tui_status_named(void)
{
    return is_note == NAME;
}

/* A hint with this mark around its keys. */
static void hint_over(const char *text, char mark)
{
    if (text == NULL ? !is_over : is_over == mark && strcmp(over, text) == 0)
        return;
    is_over = text != NULL ? mark : 0;
    gus_strlcpy(over, is_over ? text : "", sizeof over);
    damage();
}

void tui_status_over(const char *text)
{
    hint_over(text, '~');
}

void tui_status_ask(const char *text)
{
    hint_over(text, MARK);
}

const char *tui_status_is_over(void)
{
    return is_over ? over : NULL;
}

void tui_status_dialog(int open)
{
    dialogs = (u8)(open ? dialogs + 1 : dialogs - 1);
    usual[0] = 0;
    damage();
}

void tui_status_key(void)
{
    going = msg_left > 0;
}

void tui_status_idle(void)
{
    if (going && !hold && tui_quiet())
        msg_off();
}

void tui_status_tick(void)
{
    if (hold)
        hold--;
    if (msg_left && msg_left != MSG_KEY && --msg_left == 0)
        msg_off();
}

int tui_status_timed(void)
{
    return hold || (msg_left && msg_left != MSG_KEY);
}

int tui_status_said(void)
{
    return msg_left && !going;
}

void tui_status_reset(void)
{
    hint[0] = info[0] = 0;
    msg_left = is_note = going = hold = dialogs = 0;
    is_over = 0;
    usual[0] = 0;
}

/* The hint of a dialog, or that of an application that has set none. It is
 * kept: each message of a long task paints the line anew. */
static const char *usual_hint(void)
{
    char menu[16], help[16];

    if (usual[0] == 0) {
        tui_key_label(CMD_APP_HELP, KC_GLOBAL, help, sizeof help);
        tui_key_label(CMD_APP_MENU, KC_GLOBAL, menu, sizeof menu);
        gus_fmt(usual, sizeof usual,
                tui_str(dialogs ? STR_DIALOG_HINT : STR_HINT), help, menu);
    }
    return usual;
}

void tui_status_new_keys(void)
{
    usual[0] = 0;
}

/* Paints text from column 1 to lim-1 and blanks up to end-1. A piece that names
 * a key is there whole or not at all; two blanks are between pieces. */
static void paint_text(const char *s, char mark, int lim, int end, ScrAttr a)
{
    const ScrAttr key = tui_attr(TR_STATUS_KEY);
    const int y = scr_rows() - 1;
    const char *p;
    int x = 1, cells, n, on = 0, named;

    scr_put(0, y, ' ', a);
    while (*s && x < lim) {
        cells = named = 0;
        for (p = s; *p == ' '; p++)
            cells++;
        for (; *p && (p[0] != ' ' || p[1] != ' '); p++)
            if (*p == mark)
                named = 1;
            else
                cells++;
        if (named && x + cells > lim)
            break;
        while (s < p) {
            for (n = 0; s + n < p && s[n] != mark; n++)
                ;
            if (x < lim)
                scr_putn(x, y, (const u8 *)s, GUS_MIN(n, lim - x),
                         on ? key : a);
            x += n;
            s += n;
            if (s < p) {
                on = !on;
                s++;
            }
        }
    }
    if (x < end)
        scr_fill(x, y, end - x, 1, ' ', a);
}

void tui_status_paint(void)
{
    const ScrAttr a = tui_attr(TR_STATUS);
    const int y = scr_rows() - 1, cols = scr_cols(), len = (int)strlen(info);
    ScrRect clip;
    int end = cols;

    if (is_over) {
        paint_text(over, is_over, cols - 1, cols, a);
    } else if (has_msg()) {
        paint_text(tui_stat_msg, MARK, cols - 1, cols,
                   tui_attr(TR_STATUS_MSG));
    } else if (dialogs) {
        paint_text(usual_hint(), '~', cols - 1, cols, a);
    } else {
        if (len > 0) {
            end = GUS_MAX(cols - 1 - len, 0);
            scr_puts(end, y, info, a);
            scr_put(cols - 1, y, ' ', a);
        }
        scr_get_clip(&clip);
        if (clip.x0 < end)      /* or only the fields have changed */
            paint_text(hint[0] ? hint : usual_hint(), '~',
                       len > 0 ? end - 2 : cols - 1, end, a);
    }
}
