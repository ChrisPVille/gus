/* tui_stat.c -- the last line (docs/phase2a/lastline.md).
 *
 * It shows one thing at a time, the first that there is:
 *   1. a hint for what goes on: an open menu, a lone Esc (tui_status_over)
 *   2. a message (tui_status_msg)
 *   3. a note about the place of the cursor (tui_status_note), or else the name
 *      of the character there (tui_status_name)
 *   4. the keys of a dialog, or the fields at the right (tui_status_info) and
 *      as many keys as there is room for at the left (tui_status_hint)
 * All but the last have the whole line, but beside the hint of a menu the fields
 * stay that are far from it. Painting the fields again after a message is 110
 * bytes: that waits for a pause in the typing. (On DOS, where bytes cost nothing,
 * the hint of a menu has the whole line, too.) */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

#define MSG_TICKS 5             /* seconds a message stays */
#define MSG_KEY 255             /* it stays until a key */
#define MARK TUI_NOTE_KEY       /* around a key in a message */
#define FAR 5                   /* blanks: a wide gap */
#define NAME 2                  /* a note: the name of the character */

static char usual[64];          /* usual_hint(), "" if not made yet */
static char hint[100];
static char info[100];          /* the fields that fit, as they are shown */
static u8 info_len;
static u8 info_ranks;           /* they have ranks, so the last is the state */
#define STATE 9                 /* cells of that */
char tui_stat_msg[100];         /* the message or the note */
static u8 msg_left;             /* ticks until the message goes, 0 = none */
static u8 is_note;              /* tui_stat_msg is a note of a window, or NAME */
static u8 going;                /* a key came: it goes in the next pause */
static u8 hold;                 /* but not for so many ticks */
u8 tui_stays;                   /* see tui_status_stay() */
static u8 loud;                 /* the message is one that must not be missed */
static char over[100];
static char is_over;            /* what is around a key in over, 0: not shown */
#ifndef GUS_DOS
static u8 kept;                 /* cells of the fields that stay beside over */
#endif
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
    msg_left = is_note = going = hold = loud = 0;
    damage();
}

void tui_status_hint(const char *text)
{
    if (strncmp(hint, text, sizeof hint - 1) == 0)
        return;
    gus_strlcpy(hint, text, sizeof hint);
    damage();
}

#define FIELDS 12

/* Puts the fields into buf that fit into room cells, and returns their length.
 * Those of the lowest rank are left out first. For every cursor key: the text is
 * read once. */
static int choose(const char *text, char *buf, int room)
{
    const char *at[FIELDS], *p = text;
    u8 len[FIELDS];
    char rank[FIELDS], out = '0', least;
    int n, i, k, first;

    for (k = 0; *p && k < FIELDS; k++) {
        rank[k] = *p++;
        at[k] = p;
        while ((u8)*p > '\n')
            p++;
        len[k] = (u8)(p - at[k]);
        p += *p != 0;
    }
    do {
        least = '9';
        n = first = 0;
        for (i = 0; i < k; i++)
            if (rank[i] > out) {
                least = GUS_MIN(least, rank[i]);
                if (n == 0)             /* no blanks at the beginning */
                    for (first = i; len[i] > 0 && *at[i] == ' '; len[i]--)
                        at[i]++;
                n += len[i];
            }
        if (n <= room || least == '9')
            break;
        out = least;
    } while (1);
    n = 0;
    for (i = first; i < k; i++)
        if (rank[i] > out && n + len[i] < (int)sizeof info) {
            memcpy(buf + n, at[i], len[i]);
            n += len[i];
        }
    buf[n] = 0;
    return n;
}

void tui_status_info(const char *text)
{
    char buf[sizeof info], *s, *t;
    int len, a, b, x;

    info_ranks = strchr(text, '\n') != NULL;
    if (info_ranks)
        len = choose(text, buf, scr_cols() - 2);
    else {
        gus_strlcpy(buf, text, sizeof buf);
        len = (int)strlen(buf);
    }
    if (going && !hold)
        msg_off();
    for (s = buf, t = info; *s == *t; s++, t++)
        if (*s == 0)
            return;
    a = (int)(s - buf);
#ifndef GUS_DOS
    if (is_over && kept) {
        kept = (u8)(len == info_len ? kept : 0);
        damage();
    } else
#endif
    if (is_over || has_msg() || dialogs) {
        ;                       /* they cannot be seen now */
    } else if (len == info_len) {       /* only what differs */
        for (s = buf + len, t = info + len; *--s == *--t;)
            ;
        b = (int)(s - buf) + 1;
        memcpy(info + a, buf + a, (u16)(b - a));
        x = scr_cols() - 1 - len;
        damage_cols(x + a, GUS_MAX(x + b, 1));
        return;
    } else {
        damage();
    }
    memcpy(info, buf, (u16)(len + 1));
    info_len = (u8)len;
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
    going = hold = loud = 0;
    tui_stays &= TUI_STAY_READ;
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

void tui_status_loud(void)
{
    hold = 3;
    loud = 1;
}

void tui_status_stay(void)
{
    msg_left = MSG_KEY;
    hold = 3;
    tui_stays = TUI_STAY_ON;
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

#ifndef GUS_DOS
/* How many cells of the fields, `most` or fewer, are behind a wide gap and not
 * near a hint. */
static u8 keep(const char *text, int most)
{
    const int x = scr_cols() - 1 - info_len;
    int end = 1 + FAR, gap = 0, i;

    for (; *text; text++)
        end += *text != '~';
    for (i = 0; i < info_len; i++)
        if (info[i] != ' ')
            gap = 0;
        else if (++gap >= FAR && x + i >= end && info_len - i <= most)
            return (u8)(info_len - i);
    return 0;
}
#endif

/* A hint with this mark around its keys. */
static void hint_over(const char *text, char mark)
{
    if (text == NULL ? !is_over : is_over == mark && strcmp(over, text) == 0)
        return;
#ifndef GUS_DOS
    kept = 0;
#endif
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

#ifndef GUS_DOS
/* To wipe all the fields would be 40 bytes, and a menu has to be there at once.
 * What is gone stays so until the menu is closed. */
void tui_status_menu(const char *text)
{
    const int most = is_over ? kept : has_msg() || dialogs ? 0 : info_len;
    const u8 n = keep(text, most);

    if (n == 0) {
        tui_status_over(text);
        return;
    }
    kept = n;
    is_over = '~';
    gus_strlcpy(over, text, sizeof over);
    damage_cols(0, scr_cols() - 1 - n);
}
#endif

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

int tui_status_dialogs(int n)
{
    const int was = dialogs;

    dialogs = (u8)n;
    usual[0] = 0;
    damage();
    return was;
}

void tui_status_key(void)
{
    if (tui_stays == TUI_STAY_ON) {
        /* Who types on, or reads a menu, has not read it. */
        if (hold || is_over || tui_still() < tui_typing_ms)
            return;
        tui_stays = TUI_STAY_READ;
    }
    going = msg_left > 0;
}

void tui_status_idle(void)
{
    if (going && !hold && tui_quiet())
        msg_off();
    if (tui_no_chars && tui_quiet())
        tui_no_char_tell();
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
    info_len = 0;
    msg_left = is_note = going = hold = loud = dialogs = 0;
    is_over = tui_stays = 0;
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
    const int y = scr_rows() - 1, cols = scr_cols(), len = info_len;
    ScrRect clip;
    int end = cols;

    if (is_over) {
#ifndef GUS_DOS
        if (kept) {
            end = cols - 1 - kept;
            scr_puts(end, y, info + len - kept, a);
            scr_put(cols - 1, y, ' ', a);
        }
#endif
        paint_text(over, is_over, GUS_MIN(end, cols - 1), end, a);
    } else if (has_msg()) {
        paint_text(tui_stat_msg, MARK, cols - 1, cols,
                   tui_attr(loud ? TR_ERROR : TR_STATUS_MSG));
    } else if (dialogs) {
        paint_text(usual_hint(), '~', cols - 1, cols, a);
    } else {
        if (len > 0) {
            end = GUS_MAX(cols - 1 - len, 0);
            scr_puts(end, y, info, a);
            /* Its second letter is a capital. */
            if (info_ranks && len >= STATE &&
                (u8)(info[len - STATE + 1] - 'A') < 26)
                scr_puts(cols - 1 - STATE, y, info + len - STATE,
                         (ScrAttr)(a | SCR_BOLD));
            scr_put(cols - 1, y, ' ', a);
        }
        scr_get_clip(&clip);
        if (clip.x0 < end)      /* or only the fields have changed */
            paint_text(hint[0] ? hint : usual_hint(), '~',
                       len > 0 ? end - 2 : cols - 1, end, a);
    }
}
