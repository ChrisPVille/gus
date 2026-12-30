/* shchart.c -- the dialog for a chart on a slide (SH-9): it changes the words
 * of the paragraph "@object chart key=value ..." (docs/formats/gs.md), or
 * makes one. Words it has no field for stay as they are. */
#include "sh_int.h"
#include "guschart.h"
#include "gusres.h"
#include <string.h>

#define FIELD 200               /* characters shown of a value, and the end */
#define TYPE "chart"

/* How a field is checked. */
#define F_TEXT 0
#define F_LISTS 1               /* numbers with ; between them */
#define F_SCALE 2

typedef struct Field {
    u16 id;
    char key[8];
    u8 check;
} Field;

/* In the order they are written. */
static const Field fields[] = {
    { ID_SH_CH_FILE, "file", F_TEXT },
    { ID_SH_CH_SHEET, "sheet", F_TEXT },
    { ID_SH_CH_RANGE, "range", F_TEXT },
    { ID_SH_CH_TITLE, "title", F_TEXT },
    { ID_SH_CH_XTITLE, "xtitle", F_TEXT },
    { ID_SH_CH_YTITLE, "ytitle", F_TEXT },
    { ID_SH_CH_MIN, "min", F_SCALE },
    { ID_SH_CH_MAX, "max", F_SCALE },
    { ID_SH_CH_STEP, "step", F_SCALE },
    { ID_SH_CH_LABELS, "labels", F_TEXT },
    { ID_SH_CH_NAMES, "names", F_TEXT },
    { ID_SH_CH_X, "x", F_LISTS },
    { ID_SH_CH_V1, "v1", F_LISTS },
    { ID_SH_CH_V2, "v2", F_LISTS },
    { ID_SH_CH_V3, "v3", F_LISTS },
    { ID_SH_CH_V4, "v4", F_LISTS },
    { ID_SH_CH_V5, "v5", F_LISTS },
    { ID_SH_CH_V6, "v6", F_LISTS }
};

static const char kinds[CH_KINDS][8] = { "bar", "line", "scatter", "pie" };

typedef struct Ask {
    char old[SH_OBJ_TEXT];      /* the words behind the type */
    char now[SH_OBJ_TEXT];      /* the new paragraph */
    char val[SH_OBJ_TEXT];
    char text[FIELD];
    u8 kind, legend;            /* as they were */
    ChDesc d;                   /* to check values with */
} Ask;

/* The value of a word in a->old, into a->val: of the last one of that name,
 * which counts. 0 if there is none. */
static int find(Ask *a, const char *want)
{
    const char *s = a->old, *at = NULL, *before = s;
    char key[16];

    while (ch_next(&s, key, sizeof key, a->val, sizeof a->val) == 1) {
        if (strcmp(key, want) == 0)
            at = before;
        before = s;
    }
    a->val[0] = 0;
    return at != NULL &&
           ch_next(&at, key, sizeof key, a->val, sizeof a->val) == 1;
}

/* 1 if every word can be read. */
static int readable(Ask *a)
{
    const char *s = a->old;
    char key[16];
    int rc;

    while ((rc = ch_next(&s, key, sizeof key, a->val, sizeof a->val)) == 1)
        ;
    return rc == 0;
}

static int has_field(const char *key)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(fields); i++)
        if (strcmp(key, fields[i].key) == 0)
            return 1;
    return strcmp(key, "kind") == 0 || strcmp(key, "legend") == 0;
}

/* 1 if all between the semicolons are numbers, or nothing. */
static int numbers(Ask *a, const char *s)
{
    char one[40];
    u16 n;

    for (;;) {
        while (*s == ' ')
            s++;
        for (n = 0; s[n] && s[n] != ';'; n++)
            ;
        if (n >= sizeof one)
            return 0;
        memcpy(one, s, n);
        one[n] = 0;
        if (n > 0 && ch_desc_set(&a->d, "min", one) != 1)
            return 0;
        s += n;
        if (*s++ == 0)
            return 1;
    }
}

static int refuse(TuiDlg *d, u16 msg, u16 id)
{
    tui_msgbox(tui_str(STR_SH_CHART), tui_str(msg), TUI_MB_OK);
    tui_dlg_focus(d, id);
    return 0;
}

/* The value of a field, into a->val. What has not been touched is as it was,
 * also what the field is too short for. */
static const char *value(TuiDlg *d, Ask *a, const Field *f)
{
    (void)find(a, f->key);
    tui_dlg_get_text(d, f->id, a->text, sizeof a->text);
    return strncmp(a->text, a->val, FIELD - 1) == 0 ? a->val : a->text;
}

/* Makes the paragraph in a->now from the dialog. 0 if something is wrong,
 * which has been said. */
static int read_fields(TuiDlg *d, Ask *a)
{
    const u16 size = sizeof a->now;
    const Field *f;
    const char *v, *s;
    char key[16];
    int kind, legend, given = 0, rc = GE_OK;

    gus_strlcpy(a->now, TYPE, size);
    kind = tui_dlg_get_radio(d, ID_SH_CH_BAR) - ID_SH_CH_BAR;
    /* A chart of a workbook has a kind and a legend of its own; the words
     * change them only if the user did. */
    if (find(a, "kind") || kind != a->kind || !find(a, "chart"))
        rc = ch_put(a->now, size, "kind", kinds[kind]);
    for (f = fields; f < fields + GUS_COUNT(fields) && rc == GE_OK; f++) {
        v = value(d, a, f);
        if (*v == 0)
            continue;
        if (f->check == F_LISTS && !numbers(a, v))
            return refuse(d, STR_SH_CH_NUMBERS, f->id);
        rc = ch_put(a->now, size, f->key, v);
        given |= f->id == ID_SH_CH_FILE || f->id == ID_SH_CH_V1;
    }
    legend = tui_dlg_get_check(d, ID_SH_CH_LEGEND);
    if (rc == GE_OK && (find(a, "legend") || legend != a->legend) &&
        (!legend || find(a, "chart")))
        rc = ch_put(a->now, size, "legend", legend ? "yes" : "no");
    if (!given)
        return refuse(d, STR_SH_CH_NOTHING, ID_SH_CH_V1);
    /* Of what is for the scale and titles the description says itself whether
     * it is possible. */
    ch_desc_init(&a->d);
    for (f = fields; f < fields + GUS_COUNT(fields); f++) {
        v = value(d, a, f);
        if (*v && ch_desc_set(&a->d, f->key, v) < 0)
            return refuse(d, f->check == F_SCALE ? STR_SH_CH_NUMBERS
                                                 : STR_SH_CH_LONG, f->id);
    }
    if ((a->d.flags & (CH_F_MIN | CH_F_MAX)) == (CH_F_MIN | CH_F_MAX) &&
        fm_cmp(&a->d.min, &a->d.max) >= 0)
        return refuse(d, STR_SH_CH_SCALE, ID_SH_CH_MIN);
    for (s = a->old; rc == GE_OK &&
         ch_next(&s, key, sizeof key, a->val, sizeof a->val) == 1; )
        if (!has_field(key))
            rc = ch_put(a->now, size, key, a->val);
    return rc == GE_OK || refuse(d, STR_SH_CH_LONG, ID_SH_CH_V1);
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    /* OK does not end the dialog while something is wrong. */
    return msg == TUI_DM_BUTTON && id == IDOK && !read_fields(d, ctx);
}

/* Asks; the new paragraph is in a->now. */
static int ask(Ask *a)
{
    TuiDlg *d = tui_dlg_create(DLG_SH_CHART, proc, a);
    const char *topic;
    u16 i;
    int id;

    if (d == NULL)
        return GE_NOMEM;
    ch_desc_init(&a->d);
    if (find(a, "kind"))
        (void)ch_desc_set(&a->d, "kind", a->val);
    if (find(a, "legend"))
        (void)ch_desc_set(&a->d, "legend", a->val);
    a->kind = a->d.kind;
    a->legend = (u8)((a->d.flags & CH_F_LEGEND) != 0);
    tui_dlg_set_radio(d, ID_SH_CH_BAR + a->kind);
    tui_dlg_set_check(d, ID_SH_CH_LEGEND, a->legend);
    for (i = 0; i < GUS_COUNT(fields); i++) {
        (void)find(a, fields[i].key);
        gus_strlcpy(a->text, a->val, sizeof a->text);
        tui_dlg_set_text(d, fields[i].id, a->text);
    }
    topic = tui_help_context("show.charts");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    return id == IDOK ? GE_OK : GE_CANCEL;
}

/* 1 if a paragraph is an object of the type, or one with nothing in it; its
 * words are in old then, which has room for SH_OBJ_TEXT. */
static int is_type(const TxStore *t, const ShPara *p, const char *want,
                   char *old)
{
    const u16 type = (u16)strlen(want);
    u16 n;

    if (p->kind != SK_OBJECT || p->end - p->from >= SH_OBJ_TEXT)
        return 0;
    n = tx_read(t, p->from, (u8 *)old, (u16)(p->end - p->from));
    old[n] = 0;
    if (n == 0)
        return 1;
    if (strncmp(old, want, type) != 0 ||
        (old[type] != ' ' && old[type] != 0))
        return 0;
    memmove(old, old + type, (u16)(n - type + 1));
    return 1;
}

int sh_obj_find(ShWin *w, const ShSlide *s, const char *type, ShPara *p,
                char *old)
{
    const TxStore *t = w->w.d->tx->text;
    const u32 at = ed_pos(w->w.v);
    ShPara q;
    u32 pos;
    int found = 0;

    if (w->view == SV_OUTLINE)
        for (pos = s->from; sh_para(sh_deck(w), &pos, s->to, &q); )
            if (q.from <= at && at <= q.end && is_type(t, &q, type, old)) {
                *p = q;
                return 1;
            }
    for (pos = s->from; !found && sh_para(sh_deck(w), &pos, s->to, p); )
        found = is_type(t, p, type, old);
    return found;
}

/* Puts words in the place of the paragraph's text. */
static int replace(WrDoc *d, const ShPara *p, const char *now, int *join)
{
    const u16 n = (u16)strlen(now), size = SH_OBJ_TEXT + 64;
    const u32 old = p->end - p->from;
    u8 *buf = (u8 *)mem_palloc(size);
    u16 len = 0;
    int rc;

    if (buf == NULL)
        return GE_NOMEM;
    if (p->from > 0)
        len = tx_op_add_retain(buf, 0, size, p->from);
    len = tx_op_add_insert(buf, len, size, (const u8 *)now, n, 0);
    if (old > 0)
        len = tx_op_add_delete(buf, len, size, old);
    rc = wr_apply(d, buf, len, join);
    mem_pfree(buf);
    return rc;
}

int sh_obj_put(ShWin *w, const ShSlide *s, int there, ShPara *p,
               const char *now)
{
    WrDoc *d = w->w.d;
    int join = 0, rc = GE_OK;

    if (!there) {
        rc = sh_append(d, s, "object", &p->end, &join);
        p->from = p->end;
    }
    if (rc == GE_OK)
        rc = replace(d, p, now, &join);
    sh_changed(w, s->no);
    return sh_done(w, rc);
}

int sh_chart(ShWin *w)
{
    ShSlide s;
    ShPara p;
    Ask *a;
    int rc, there;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    a = (Ask *)mem_palloc(sizeof *a);
    if (a == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    sh_slide(sh_deck(w), sh_current(w), &s);
    there = sh_obj_find(w, &s, TYPE, &p, a->old);
    if (!there)
        a->old[0] = 0;
    if (!readable(a)) {
        tui_msgbox(tui_str(STR_SH_CHART), tui_str(STR_SH_CH_BAD), TUI_MB_OK);
        mem_pfree(a);
        return GE_FORMAT;
    }
    rc = ask(a);
    if (rc == GE_NOMEM)
        tui_error(tui_str(STR_WR_CANNOT_ASK), rc);
    if (rc == GE_OK)
        rc = sh_obj_put(w, &s, there, &p, a->now);
    mem_pfree(a);
    return rc;
}
