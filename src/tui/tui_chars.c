/* tui_chars.c -- what the user is told of characters that are not ASCII. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "guschar.h"
#include "gusio.h"
#include "scr_int.h"
#include "gusres.h"
#include <string.h>

u8 tui_no_chars;

static u32 last;                /* the one that was not entered, */
static u16 left_out, tagged;    /* how many were not, and how many are there
                                 * as their numbers */

/* A character that GUS has not (u: its Unicode number, from 0xFFFF0000 on if
 * that is not known), or a byte that the terminal should not send (0). The bell
 * is at once. The message waits for the next pause: what comes behind the
 * character would take it away before it is read, and a pasted text with many of
 * them has one message. */
void tui_no_char(u32 u, int pasted)
{
    char tag[IO_TAG];

    if (!tui_no_chars)
        scr_bell();
    tui_no_chars = 1;
    if (u == 0)
        return;
    /* In the middle of a text nobody sees that one is missing: there it is kept
     * as in an import. */
    if (pasted && u < 0xFFFF0000UL) {
        gus_fmt(tag, sizeof tag, "{u+%04lx}", (unsigned long)u);
        tui_type(tag);
        tagged++;
    } else {
        last = u;
        left_out++;
    }
}

void tui_no_char_tell(void)
{
    static u8 said;

    if (left_out > 1)
        tui_status_msgf(tui_str(STR_CH_SOME), left_out);
    else if (left_out > 0 && last >= 0xFFFF0000UL)
        tui_status_msg(tui_str(STR_CH_NOT));
    else if (left_out > 0)
        tui_status_msgf(tui_str(STR_CH_NONE), (unsigned long)last);
    else if (tagged > 0)
        tui_status_msgf(tui_str(STR_CH_TAGS), tagged);
    else if (!said) {           /* bytes: the bell says it the next times */
        tui_status_msg(tui_str(STR_CH_BYTES));
        said = 1;
    }
    left_out = tagged = 0;
    tui_no_chars = 0;
}

/* The names are in strings of 32, separated by bars. */
void tui_char_name(u8 c, char *buf, u16 size)
{
    static const u16 names[] = { STR_AH_80, STR_AH_A0, STR_AH_C0, STR_AH_E0 };
    const char *s = tui_str(names[(c - 128) >> 5]);
    char two[2];
    int i;
    u16 n = 0;

    for (i = c & 31; i > 0 && *s; s++)
        i -= *s == '|';
    buf[0] = 0;
    if (*s == 0 || *s == '|')
        return;
    if (ch_pair(c, two) && two[0] != ' ')
        n = (u16)gus_fmt(buf, size, "{%c%c} ", two[0], two[1]);
    for (; *s && *s != '|' && n < size - 1; s++)
        buf[n++] = *s;
    buf[n] = 0;
}

void tui_char_tell(u8 c)
{
    char buf[50];

    if (c == 0) {
        (void)tui_status_name(NULL);
        return;
    }
    buf[0] = (char)c;
    buf[1] = ' ';
    tui_char_name(c, buf + 2, sizeof buf - 2);
    (void)tui_status_name(tui_linear ? buf + 2 : buf);
}

/* ---- Compose ---- */

typedef struct Compose {
    TuiModal m;                 /* first */
    u8 one, made;
} Compose;

static void prompt(u8 one)
{
    char buf[60];

    if (one)
        gus_fmt(buf, sizeof buf, tui_str(STR_CH_SECOND), one);
    else
        gus_strlcpy(buf, tui_str(STR_CH_FIRST), sizeof buf);
    tui_status_ask(buf);
    if (tui_linear)
        tui_say(buf);
}

static int compose_event(TuiModal *m, const ScrEvent *ev)
{
    Compose *p = (Compose *)m;
    const u16 k = ev->key;

    if (ev->type != SCR_EV_KEY)
        return ev->type != SCR_EV_RESIZE;
    if (k == SK_BKSP && p->one) {
        p->one = 0;
        prompt(0);
        return 1;
    }
    if (k >= ' ' && k < 127 && p->one == 0) {
        p->one = (u8)k;
        prompt(p->one);
        return 1;
    }
    m->done = 1;
    if (k >= 128 && k < 256) {
        p->made = (u8)k;
    } else if (k >= ' ' && k < 127) {
        p->made = ch_compose(p->one, (u8)k);
        if (p->made == 0)
            tui_status_msgf(tui_str(STR_CH_NO_PAIR), p->one, k);
    }
    return 1;
}

void tui_compose(void)
{
    static u8 busy;
    Compose p;
    char buf[2];

    if (busy)
        return;
    busy = 1;
    memset(&p, 0, sizeof p);
    p.m.event = compose_event;
    prompt(0);
    tui_modal_run(&p.m);
    tui_status_over(NULL);
    busy = 0;
    buf[0] = (char)p.made;
    buf[1] = 0;
    if (p.made)
        tui_type(buf);
}
