/* shsay.c -- slides in linear mode (TK-15): the text of a slide as an outline,
 * charts as their numbers, and its place among the others. Speaker notes are
 * not told: they are never on the slide. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

#define ROOM 1200               /* a paragraph, at least SH_OBJ_TEXT */
#define TABLE 4000              /* a chart */

/* A chart as its numbers, another object as the text that names it. */
static void say_object(ShDeck *k, const ShPara *a, const char *deck, char *buf)
{
    ShObject ob;
    const ShObjType *t;
    char *text = (char *)mem_palloc(TABLE);

    ob.deck = deck;
    t = sh_object(k->tx, a, buf, SH_OBJ_TEXT, &ob);
    if (text != NULL && t != NULL && t->text != NULL &&
        t->text(&ob, text, TABLE) == GE_OK) {
        tui_say(text);
    } else {
        buf[tx_read(k->tx->text, a->from, (u8 *)buf,
                    (u16)GUS_MIN(a->end - a->from, SH_OBJ_TEXT - 1))] = 0;
        tui_say(buf);
    }
    mem_pfree(text);
}

static void say_para(ShFlow *f, const ShPara *a, char *buf)
{
    const u8 what = (u8)(a->kind & SK_WHAT);
    const int level = what == SK_LI || what == SK_OL ? SK_LEVEL(a->kind) : 0;
    u16 n = 0, i, len;

    if (what == SK_OBJECT) {
        say_object(f->k, a, f->deck, buf);
        return;
    }
    if (what == SK_LI) {
        f->num[level] = 0;
        strcpy(buf, "- ");
        n = 2;
    } else if (what == SK_OL) {
        n = sh_number(f, level, buf);
        buf[n++] = ' ';
    }
    len = tx_read(f->k->tx->text, a->from, (u8 *)buf + n,
                  (u16)GUS_MIN(a->end - a->from, ROOM / 2));
    for (i = n, n = (u16)(n + len); i < n; i++)
        if (buf[i] == '\t' && n < ROOM - 60) {  /* cells of a table */
            memmove(buf + i + 1, buf + i, (u16)(n - i));
            buf[i++] = ';';
            buf[i] = ' ';
            n++;
        }
    buf[n] = 0;
    if (level > 0)
        gus_fmt(buf + n, 40, tui_str(STR_LN_LEVEL), level + 1);
    tui_say(buf);
}

/* Units from .. to-1 of a slide, or its title and all before `to`; SH_ALL:
 * to the end. */
#define TITLE 0xFFFFU
static void say_units(ShDeck *k, const ShSlide *s, const char *deck, u16 from,
                      u16 to)
{
    char *buf = (char *)mem_palloc(ROOM);
    ShFlow *f = (ShFlow *)mem_pcalloc(sizeof *f);
    ShPara a;
    u32 pos = s->body;

    if (buf != NULL && f != NULL) {
        f->k = k;
        f->deck = deck;
        f->last = 0xFF;
        if (from == TITLE) {
            from = 0;
            (void)sh_title(k, s, buf, SH_TITLE_MAX);
            tui_say(buf[0] ? buf : tui_str(STR_SH_EMPTY));
        }
        while (sh_para(k, &pos, s->to, &a)) {
            if (a.kind == SK_NOTE)
                continue;
            if ((a.attr & TXP_BREAK) && f->unit > 0) {  /* second column */
                f->last = 0xFF;
                f->joined = 0;
            }
            if (sh_begins(f, &a) && f->unit++ == to)
                break;
            if ((a.kind & SK_WHAT) != SK_LI && (a.kind & SK_WHAT) != SK_OL)
                memset(f->num, 0, sizeof f->num);
            if (f->unit > from)
                say_para(f, &a, buf);
            else if ((a.kind & SK_WHAT) == SK_OL)
                (void)sh_number(f, SK_LEVEL(a.kind), buf);
            f->joined = (u8)(SH_TOGETHER(a.attr) != 0);
            f->last = a.kind;
        }
    }
    mem_pfree(f);
    mem_pfree(buf);
}

/* ================= the window ================= */

static void place(ShWin *w, u16 no, int title, char *buf)
{
    u16 n = gus_fmt(buf, 40, tui_str(STR_SH_F_SLIDE), (unsigned)no + 1,
                    (unsigned)sh_count(sh_deck(w)));

    if (!title)
        return;
    strcpy(buf + n, ": ");
    if (sh_title_no(sh_deck(w), no, buf + n + 2, SH_TITLE_MAX) == 0)
        gus_strlcpy(buf + n + 2, tui_str(STR_SH_EMPTY), 40);
}

void sh_ln(ShWin *w, u16 what)
{
    const u16 no = sh_current(w), all = sh_count(sh_deck(w));
    const char *deck = doc_path(w->w.d->doc);
    char buf[SH_TITLE_MAX + 50];
    ShSlide s;
    u16 i;

    if (what == TUI_LN_WHERE && w->view == SV_OUTLINE) {
        place(w, no, 1, buf);
        tui_say(buf);
    }
    if (w->view == SV_OUTLINE || what == TUI_LN_WHERE || what == TUI_LN_OPEN) {
        w->told = 0;
        return;                 /* the editor tells its line */
    }
    if (what == TUI_LN_ALL && w->view == SV_LIST)
        for (i = 0; i < all; i++) {
            place(w, i, 1, buf);
            tui_say(buf);
        }
    if (what == TUI_LN_ALL ||
        (w->view == SV_SLIDE && w->told != no + 1)) {
        sh_slide(sh_deck(w), no, &s);
        say_units(sh_deck(w), &s, deck != NULL ? deck : "", TITLE,
                  SH_ALL);
        w->told = (u16)(no + 1);
    }
    if (what == TUI_LN_ALL) {
        tui_said();
        return;
    }
    if (w->view == SV_LIST)
        w->told = 0;
    place(w, no, w->view == SV_LIST, buf);
    tui_line(buf, -1, (u32)w->view << 16 | no);
}

/* ================= presenting ================= */

void sh_ln_shown(ShDeck *k, const ShSlide *s, const char *deck, u16 shown,
                 u16 units, ShTold *t, u16 what)
{
    const u16 to = units == 0 ? SH_ALL : shown;
    char buf[80];
    u16 n;

    if (what == TUI_LN_OPEN || what == TUI_LN_WHERE)
        return;
    if (what == TUI_LN_ALL) {
        say_units(k, s, deck, TITLE, to);
        tui_said();
        return;
    }
    if (t->no != s->no + 1 || (units > 0 && t->shown > shown))
        say_units(k, s, deck, TITLE, to);
    else if (units > 0 && t->shown < shown)
        say_units(k, s, deck, t->shown, to);
    t->no = (u16)(s->no + 1);
    t->shown = shown;
    n = gus_fmt(buf, 40, tui_str(STR_SH_F_SLIDE), (unsigned)s->no + 1,
                (unsigned)sh_count(k));
    if (units > 0 && shown < units) {
        strcpy(buf + n, ", ");
        gus_fmt(buf + n + 2, 38, tui_str(STR_SH_F_STEP), (unsigned)shown,
                (unsigned)units);
    }
    tui_line(buf, -1, s->no);
}
