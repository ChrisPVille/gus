/* tui_chars.c -- what the user is told of characters that are not ASCII. */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "guschar.h"
#include "gusio.h"
#include "scr_int.h"
#include "gusos.h"
#include "gusres.h"
#include <string.h>

u8 tui_no_chars;
char tui_tag[CH_TAG];
u8 tui_tag_did;

#define ROW_MS 30000UL          /* so long without one: the next is news again */
#define KINDS 8
#define TAG "{u+%04lx}"

static u32 last;                /* the one to be told of, */
static u8 last_did;             /* and what became of it: TUI_TAG_* */
static u8 news, left_out;       /* how many are to be told of: new ones that are
                                 * there as tags, and some that are not */
static u16 known[KINDS];        /* kinds that were told of, one after another */
static u8 nknown;
static u32 row_ms;              /* when the last one came */

/* 1 if this kind has come before in the same row of them: who types a Polish
 * name is told of each letter once. */
static int is_known(u32 u)
{
    const u16 k = (u16)(u ^ (u >> 16));
    u8 i;

    for (i = 0; i < GUS_MIN(nknown, KINDS); i++)
        if (known[i] == k)
            return 1;
    known[nknown % KINDS] = k;
    nknown = (u8)(nknown + 1 < 2 * KINDS ? nknown + 1 : KINDS);
    return 0;
}

/* Puts the tag where keys go: TUI_TAG_*. */
static u8 put(void)
{
    TuiModal *m = tui_modal();
    TuiWin *w = tui_win_active();
    const char *s;
    ScrEvent ev;

    tui_tag_did = TUI_TAG_NOT;
    if (m != NULL && m->tags) {
        memset(&ev, 0, sizeof ev);
        ev.type = SCR_EV_NOCHAR;
        m->event(m, &ev);
    } else if ((m == NULL || m->through) && w != NULL) {
        tui_win_send(w, TUI_EV_TAG, 0);
        for (s = tui_tag; *s && tui_tag_did == TUI_TAG_IN && m == NULL; s++)
            tui_macro_key((u8)*s);
    }
    return tui_tag_did;
}

/* One that came while a task runs: it waits with the keys. */
static void ahead(const char *s)
{
    if (tui_ahead_room((u16)strlen(s)))
        for (; *s; s++)
            tui_ahead_put((u8)*s);
}

void tui_no_char_ahead(u32 u)
{
    if (u == 0 || u >= 0xFFFF0000UL) {
        scr_bell();
        return;
    }
    gus_fmt(tui_tag, sizeof tui_tag, TAG, (unsigned long)u);
    ahead(tui_tag);
}

/* A character that GUS has not (u: its Unicode number, from 0xFFFF0000 on if
 * that is not known), or a byte that the terminal should not send (0). It goes
 * into the text as its tag, in one piece or not at all. The bell is at once. The
 * message waits for the next pause: what comes behind the character would take it
 * away before it is read, and a pasted text with many of them has one message. */
void tui_no_char(u32 u)
{
    const u32 now = os_ticks();
    u8 did = TUI_TAG_NOT;

    if (now - row_ms >= ROW_MS)
        nknown = 0;
    row_ms = now;
    if (u != 0 && u < 0xFFFF0000UL) {
        gus_fmt(tui_tag, sizeof tui_tag, TAG, (unsigned long)u);
        if (tui_ahead_guard && tui_ahead_keep('{')) {
            /* It is for what is under the box. */
            ahead(tui_tag + 1);
            return;
        }
        did = put();
    }
    if (did == TUI_TAG_TOLD) {  /* the window has said why */
        scr_bell();
        return;
    }
    if (did == TUI_TAG_IN) {
        if (is_known(u))
            return;
        if (nknown == 1 && !tui_no_chars)
            scr_bell();
        news = (u8)GUS_MIN(news + 1, 200);
    } else {
        if (!left_out && (u != 0 || !tui_no_chars))
            scr_bell();
        left_out = (u8)(u == 0 ? left_out : GUS_MIN(left_out + 1, 200));
    }
    tui_no_chars = 1;
    if (u != 0 && (did != TUI_TAG_IN || !left_out)) {
        last = u;
        last_did = did;
    }
}

int tui_tag_add(char *s, u16 size)
{
    tui_tag_did = strlen(s) + strlen(tui_tag) < size ? TUI_TAG_IN
                                                     : TUI_TAG_FULL;
    if (tui_tag_did == TUI_TAG_IN)
        gus_strlcat(s, tui_tag, size);
    return tui_tag_did == TUI_TAG_IN;
}

void tui_tag_back(char *s)
{
    const u16 n = (u16)strlen(s);
    u16 to;

    if (n > 0)
        s[ch_tag_in((const u8 *)s, n, (u16)(n - 1), &to)] = 0;
}

/* "L stroke", or "U+4E2D". */
static void name_of(u32 u, char *buf, u16 size)
{
    u8 mark, printed;
    const u8 c = ch_latin(u, &mark, &printed);
    const char *s = tui_str(STR_CH_MARKS);
    u16 n = 0;

    if (c == 0) {
        gus_fmt(buf, size, "U+%04lX", (unsigned long)u);
        return;
    }
    for (; mark > 1 && *s; s++)
        mark = (u8)(mark - (*s == '|'));
    buf[n++] = (char)c;
    buf[n++] = ' ';
    for (; *s && *s != '|' && n < size - 1; s++)
        buf[n++] = *s;
    buf[n] = 0;
}

void tui_no_char_tell(void)
{
    static const u16 GUS_CODE why[] = {  /* by TUI_TAG_* */
        STR_CH_NONE, STR_CH_KEPT, STR_CH_FULL, 0, STR_CH_FILE, STR_CH_SECRET
    };
    static u8 said;
    char name[24];

    name_of(last, name, sizeof name);
    gus_fmt(tui_tag, sizeof tui_tag, TAG, (unsigned long)last);
    if (left_out > 1)
        tui_status_msgf(tui_str(STR_CH_SOME), left_out);
    else if (left_out > 0 && last >= 0xFFFF0000UL)
        tui_status_msg(tui_str(STR_CH_NOT));
    else if (left_out > 0 || news == 1)
        tui_status_msgf(tui_str(why[last_did]), name, tui_tag);
    else if (news > 1)
        tui_status_msgf(tui_str(STR_CH_TAGS), news);
    else if (!said) {           /* bytes: the bell says it the next times */
        tui_status_msg(tui_str(STR_CH_BYTES));
        said = 1;
    }
    left_out = news = 0;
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
