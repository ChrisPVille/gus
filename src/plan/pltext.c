/* pltext.c -- how a task looks: cells of the lists, cards of the board, the
 * details beside a list. */
#include "pl_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define LABEL_W 13              /* of the labels of details */
#define INDENT_MOST 20

/* ================= fields ================= */

void pl_map(PlMap *m, const RecSet *s)
{
    const char *p = tui_str(STR_PL_SCHEMA);
    char name[REC_NAME_MAX];
    int i, f;
    u16 n;

    for (i = 0; i < PF_COUNT; i++) {
        p = gus_strstr(p, "%field ", 0);
        if (p == NULL)
            return;
        p += 7;
        for (n = 0; p[n] != ' ' && n < sizeof name - 1; n++)
            name[n] = p[n];
        name[n] = 0;
        f = rec_field(s, name);         /* merged at opening: it is there */
        m->f[i] = (u8)GUS_MAX(f, 0);
    }
}

static i32 number(const RecSet *s, const PlMap *m, RecNo no, int f, i32 none)
{
    i32 v;

    return rec_get_num(s, no, m->f[f], &v) ? v : none;
}

/* The place of a word in a field of the schema's own choices. Comparing the few
 * words takes half as long as reading the list of them. */
static int word_of(const RecSet *s, const PlMap *m, RecNo no, int f,
                   const char *const *words, int none)
{
    char buf[10];
    int i;

    if (rec_get(s, no, m->f[f], buf, sizeof buf) == 0)
        return none;
    for (i = 0; words[i] != NULL; i++)
        if (strcmp(buf, words[i]) == 0)
            return i;
    return (int)number(s, m, no, f, none);      /* typed by hand: "Done" */
}

int pl_status(const RecSet *s, const PlMap *m, RecNo no)
{
    static const char *const words[] = {
        "todo", "doing", "waiting", "done", NULL
    };

    return word_of(s, m, no, PF_STATUS, words, PL_TODO);
}

int pl_prio(const RecSet *s, const PlMap *m, RecNo no)
{
    static const char *const words[] = { "high", "normal", "low", NULL };

    return word_of(s, m, no, PF_PRIO, words, PL_NORMAL);
}

int pl_level(const RecSet *s, const PlMap *m, RecNo no)
{
    i32 v = number(s, m, no, PF_LEVEL, 0);

    return (int)(v < 0 ? 0 : GUS_MIN(v, 99));
}

i32 pl_date(const RecSet *s, const PlMap *m, RecNo no, int f)
{
    return number(s, m, no, f, PLAN_NO_DATE);
}

i32 pl_pos(const RecSet *s, const PlMap *m, RecNo no)
{
    char buf[12];
    i32 v;

    if (rec_get(s, no, m->f[PF_POS], buf, sizeof buf) != 10 ||
        gus_atoi(buf, &v) != 10)
        return -1;
    return v;
}

RecNo pl_find(const RecSet *s, u32 id)
{
    static u16 seen[64];        /* where ids were found, in any set */
    u16 *p = &seen[id & 63];

    if (id == 0 || rec_id(s, *p) == id)
        return id ? *p : REC_NONE;
    *p = rec_find(s, id);
    return *p;
}

u32 pl_after(const char *list, int i)
{
    i32 v;

    for (; i > 0 && *list; list++)
        i -= *list == ',';
    return gus_atoi(list, &v) > 0 && v > 0 ? (u32)v : 0;
}

/* ================= cells ================= */

void pl_mark(const RecSet *s, const PlMap *m, RecNo no, char *buf, u16 size)
{
    static const char mark[] = " >?x";

    gus_strlcpy(buf, pl_prio(s, m, no) == PL_HIGH ? "[ ] ! " : "[ ] ", size);
    buf[1] = mark[GUS_MIN(pl_status(s, m, no), PL_DONE)];
}

u16 pl_head(const RecSet *s, const PlMap *m, RecNo no, int deep, char *buf,
            u16 size)
{
    int n = deep ? GUS_MIN(2 * pl_level(s, m, no), INDENT_MOST) : 0;

    memset(buf, ' ', (u16)n);
    pl_mark(s, m, no, buf + n, (u16)(size - n));
    n += (int)strlen(buf + n);
    rec_get(s, no, m->f[PF_TITLE], buf + n, (u16)(size - n));
    return (u16)(n + strlen(buf + n));
}

void pl_short_date(i32 day, i32 today, char *buf)
{
    buf[0] = 0;
    if (day == PLAN_NO_DATE)
        return;
    rec_num_text(REC_T_DATE, "", day, buf, 12);
    if (day > today - 90 && day < today + 270)
        memmove(buf, buf + 5, 6);
}

void pl_near_date(const RecSet *s, const PlMap *m, RecNo no, int f, i32 today,
                  char *buf)
{
    i32 day = pl_date(s, m, no, f);

    buf[0] = 0;
    if (day == PLAN_NO_DATE)
        return;
    rec_get(s, no, m->f[f], buf, 12);   /* it is there as text */
    if (day > today - 90 && day < today + 270)
        memmove(buf, buf + 5, 6);
}

void pl_card(const RecSet *s, const PlMap *m, RecNo no, i32 today, int width,
             char *buf, u16 size)
{
    char day[12];
    int n = 0, k;

    width = GUS_MIN(width, (int)size - 1);
    if (pl_prio(s, m, no) == PL_HIGH) {
        buf[0] = '!';
        buf[1] = ' ';
        n = 2;
    }
    rec_get(s, no, m->f[PF_TITLE], buf + n, (u16)(size - n));
    pl_near_date(s, m, no, PF_DUE, today, day);
    k = (int)strlen(day);
    if (k == 0 || width < k + 8)
        return;
    /* The date stays at the right, whatever the length of the title. */
    for (n = (int)strlen(buf); n < width - k; n++)
        buf[n] = ' ';
    buf[width - k - 1] = ' ';
    memcpy(buf + width - k, day, (u16)(k + 1));
}

int pl_role(const RecSet *s, const PlMap *m, RecNo no, i32 today)
{
    i32 due;

    if (pl_status(s, m, no) == PL_DONE)
        return TR_TEXT_DIM;
    due = pl_date(s, m, no, PF_DUE);
    return due != PLAN_NO_DATE && due < today ? TR_HEADING : TR_TEXT;
}

/* Adds text with a separator if there is something before it. */
static void add(char *buf, u16 size, const char *sep, const char *text)
{
    if (buf[0])
        gus_strlcat(buf, sep, size);
    gus_strlcat(buf, text, size);
}

void pl_foot(const RecSet *s, const PlMap *m, RecNo no, char *buf, u16 size)
{
    char text[60], list[60];
    i32 a, b;
    u32 id;
    int i;
    RecNo k;

    rec_get(s, no, m->f[PF_TITLE], buf, size);
    a = pl_date(s, m, no, PF_START);
    b = pl_date(s, m, no, PF_DUE);
    if (a != PLAN_NO_DATE) {
        rec_num_text(REC_T_DATE, "", a, text, sizeof text);
        add(buf, size, ": ", text);
    }
    if (b != PLAN_NO_DATE) {
        rec_num_text(REC_T_DATE, "", b, text, sizeof text);
        add(buf, size, a != PLAN_NO_DATE ? " - " : ": ", text);
    }
    if (rec_get(s, no, m->f[PF_LIST], text, sizeof text) > 0)
        add(buf, size, ", ", text);
    rec_get(s, no, m->f[PF_AFTER], list, sizeof list);
    for (i = 0; (id = pl_after(list, i)) != 0; i++) {
        k = pl_find(s, id);
        if (k == REC_NONE)
            continue;
        rec_get(s, k, m->f[PF_TITLE], text, sizeof text);
        gus_strlcat(buf, tui_str(STR_PL_FOOT_AFTER), size);
        gus_strlcat(buf, text, size);
    }
}

/* ================= details ================= */

typedef struct Pane {
    TuiWin *w;
    const RecSet *s;
    const PlMap *m;
    RecNo no;
    int x, y, width, end, y0, y1;
} Pane;

/* A text of any length behind a label. */
static void put(Pane *p, const char *label, const char *text)
{
    const char *next;
    int n, wide = GUS_MAX(p->width - LABEL_W, 1), k;
    ScrAttr a = tui_attr(TR_TEXT);

    for (; text != NULL && p->y < p->end; text = next, p->y++) {
        n = tui_wrap(text, wide, &next);
        if (p->y >= p->y0 && p->y < p->y1) {
            k = GUS_MIN((int)strlen(label), LABEL_W - 1);
            tw_putn(p->w, p->x, p->y, (const u8 *)label, k,
                    tui_attr(TR_TEXT_DIM));
            tw_fill(p->w, p->x + k, p->y, LABEL_W - k, 1, ' ', a);
            tw_putn(p->w, p->x + LABEL_W, p->y, (const u8 *)text, n, a);
            tw_fill(p->w, p->x + LABEL_W + n, p->y, wide - n, 1, ' ', a);
        }
        label = "";
    }
}

static const char *label_of(const Pane *p, int f)
{
    return rec_field_info(p->s, p->m->f[f])->label;
}

/* A field as it is, if it is not empty. */
static void put_field(Pane *p, int f)
{
    char buf[PL_TITLE];

    if (rec_get(p->s, p->no, p->m->f[f], buf, sizeof buf) > 0)
        put(p, label_of(p, f), buf);
}

/* "2026-12-31 (in 2 days)" */
static void put_due(Pane *p, i32 today)
{
    char buf[60], day[12];
    i32 due = pl_date(p->s, p->m, p->no, PF_DUE), n = due - today;

    if (due == PLAN_NO_DATE)
        return;
    rec_num_text(REC_T_DATE, "", due, day, sizeof day);
    gus_fmt(buf, sizeof buf,
            tui_str(pl_status(p->s, p->m, p->no) == PL_DONE ? STR_PL_DUE_DONE
                    : n == 0 ? STR_PL_DUE_TODAY : n < 0 ? STR_PL_DUE_LATE
                    : STR_PL_DUE_IN), day, (long)(n < 0 ? -n : n));
    put(p, label_of(p, PF_DUE), buf);
}

/* "weekly, every 2, until 2027-06-30" */
static void put_repeat(Pane *p)
{
    char buf[80], part[24];
    i32 v;

    if (rec_get(p->s, p->no, p->m->f[PF_REPEAT], buf, sizeof buf) == 0)
        return;
    if (rec_get_num(p->s, p->no, p->m->f[PF_EVERY], &v) && v > 1) {
        gus_fmt(part, sizeof part, tui_str(STR_PL_EVERY), (long)v);
        gus_strlcat(buf, part, sizeof buf);
    }
    if (rec_get(p->s, p->no, p->m->f[PF_UNTIL], part, sizeof part) > 0) {
        gus_strlcat(buf, tui_str(STR_PL_UNTIL), sizeof buf);
        gus_strlcat(buf, part, sizeof buf);
    }
    put(p, label_of(p, PF_REPEAT), buf);
}

/* The tasks this one comes after, each with its mark. */
static void put_after(Pane *p)
{
    char list[120], buf[PL_TITLE];
    u32 id;
    int i;
    RecNo no;

    rec_get(p->s, p->no, p->m->f[PF_AFTER], list, sizeof list);
    for (i = 0; (id = pl_after(list, i)) != 0; i++) {
        no = pl_find(p->s, id);
        if (no == REC_NONE)
            continue;
        pl_head(p->s, p->m, no, 0, buf, sizeof buf);
        put(p, i == 0 ? label_of(p, PF_AFTER) : "", buf);
    }
}

/* What the log adds up to, and whether the clock runs. text: a buffer of
 * REC_TEXT_MAX + 1 bytes. */
static void put_time(Pane *p, char *text)
{
    char buf[60];
    i32 all;

    buf[0] = 0;
    rec_get(p->s, p->no, p->m->f[PF_LOG], text, REC_TEXT_MAX + 1);
    all = pl_log_total(text);
    if (all > 0)
        gus_fmt(buf, sizeof buf, "%ld:%02ld", (long)(all / 60),
                (long)(all % 60));
    if (rec_get(p->s, p->no, p->m->f[PF_SINCE], text, REC_TEXT_MAX) > 0) {
        gus_strlcat(buf, tui_str(STR_PL_RUNNING), sizeof buf);
        gus_strlcat(buf, text, sizeof buf);
    }
    if (buf[0])
        put(p, label_of(p, PF_LOG), buf);
}

void pl_details(TuiWin *w, const RecSet *s, const PlMap *m, RecNo no,
                i32 today, int x, int y, int width, int height)
{
    char *text = no != REC_NONE ? (char *)mem_palloc(REC_TEXT_MAX + 1) : NULL;
    Pane p;

    p.w = w;
    p.s = s;
    p.m = m;
    p.no = no;
    p.x = x;
    p.y = y;
    p.width = width;
    p.end = y + height;
    tw_dirty_rows(w, &p.y0, &p.y1);
    if (text != NULL) {
        put_field(&p, PF_TITLE);
        put_field(&p, PF_STATUS);
        if (pl_prio(s, m, no) != PL_NORMAL)
            put_field(&p, PF_PRIO);
        put_field(&p, PF_START);
        put_due(&p, today);
        put_field(&p, PF_LIST);
        put_field(&p, PF_TAGS);
        put_repeat(&p);
        put_field(&p, PF_REMIND);
        put_after(&p);
        put_field(&p, PF_DONE);
        put_time(&p, text);
        put_field(&p, PF_SOURCE);
        if (rec_get(s, no, m->f[PF_NOTE], text, REC_TEXT_MAX + 1) > 0)
            put(&p, label_of(&p, PF_NOTE), text);
        mem_pfree(text);
    }
    if (p.y < p.end)
        tw_fill(w, x, p.y, width, p.end - p.y, ' ', tui_attr(TR_TEXT));
}
