/* wrspell.c -- spelling (WR-9): marks under misspelled words, found in idle
 * time, and the correction dialog.
 *
 * MARKS. Each window remembers what it knows about the lines it showed
 * lately (WrLine). The editor's hook answers from this when a line is
 * painted; a line it does not know gets an entry that idle work then checks,
 * a few words at a time. Entries follow the text through every operation;
 * the ones it touched are checked again, and keep their marks until then. */
#include "wr_int.h"
#include "gusspell.h"
#include "gusres.h"
#include <string.h>

#define SLICE_WORDS 2
#define CHECK_MAX 250            /* a longer line is not checked */
#define SPARE_LINES 8

/* The dictionary is opened when it is first needed. */
#define D_UNTRIED 0
#define D_OPEN 1
#define D_MISSING 2
static u8 dict;
static u8 marks_on;

static int open_dict(void)
{
    if (dict == D_UNTRIED)
        dict = (u8)(sp_open("english") == GE_OK ? D_OPEN : D_MISSING);
    return dict == D_OPEN;
}

/* Text no speller should look at: codes, fields, unknown marks. */
static int exempt(const TxStore *t, u32 pos)
{
    return (tx_attr(t, pos) & (TXA_FIELD | TXA_RAW | TXA_SUG_DEL)) != 0;
}

/* Code, an object (a chart, a section, a picture), or what the program wrote:
 * wrong words there are not put right there. */
static int code_para(const TxDoc *tx, u32 pos)
{
    const u16 style = tx_para_attr(tx->text, pos) & TXP_STYLE;

    if (style >= TXS_USER)
        return wr_made_style(tx, style);
#ifdef GUS_FULL
    if ((style == TXS_TR || style == TXS_TH || style == TXS_LI ||
         style == TXS_H1) && wr_made_para(tx, pos))
        return 1;
#endif
    return style == TXS_CODE;
}

static int in_word(u8 c)
{
    return c == '\'' || (u8)((c | 0x20) - 'a') < 26;
}

/* A word ends where one of these does; one in a footnote that follows is
 * another. */
#define APART (TXA_NOTE | TXA_FIELD | TXA_RAW | TXA_SUG)

/* How many of the n characters from pos on belong together. */
static u16 together(const TxStore *t, u32 pos, u16 n)
{
    u16 k = 0, a = 0, was = 0;

    while (k < n) {
        const u16 run = tx_run(t, pos + k, NULL, (u16)(n - k), &a);

        if (run == 0 || (k > 0 && (((a ^ was) & APART) || (a & TXA_FIRST))))
            break;
        was = a;
        k = (u16)(k + run);
    }
    return GUS_MAX(k, 1);
}

/* 1 if the letter at pos, beside text with the attributes a, makes one word with
 * that once a suggestion is settled: what may become a word is not judged. */
static int goes_on(const TxStore *t, u32 pos, u16 a)
{
    const u16 b = tx_attr(t, pos);

    return in_word(tx_char(t, pos)) && ((a ^ b) & TXA_SUG_INS) &&
           !((a ^ b) & (APART & ~TXA_SUG));
}

/* 1 if text[at..at+len), which begins at pos of the document, is a piece of a
 * word that a suggestion parts. Text that is to go does not count. */
static int is_piece(const TxStore *t, u32 pos, u16 len)
{
    const u16 a = tx_attr(t, pos);
    u32 p = pos;
    u16 i;

    for (i = 0; i < SP_WORD_MAX && p > 0 &&
                (tx_attr(t, p - 1) & TXA_SUG_DEL); i++)
        p--;
    if (p > 0 && in_word(tx_char(t, p - 1)) &&
        (p < pos ? !((a ^ tx_attr(t, p - 1)) & (APART & ~TXA_SUG))
                 : goes_on(t, p - 1, a)))
        return 1;
    p = pos + len;
    for (i = 0; i < SP_WORD_MAX && (tx_attr(t, p) & TXA_SUG_DEL); i++)
        p++;
    return in_word(tx_char(t, p)) &&
           (p > pos + len ? !((a ^ tx_attr(t, p)) & (APART & ~TXA_SUG))
                          : goes_on(t, p, a));
}

/* As sp_next_word, for text that lies at pos in the document: *bad says whether
 * the word is misspelt. Only those cost more than a look. */
static int next_word(const TxStore *t, u32 pos, const u8 *text, u16 n,
                     u16 from, u16 *at, u16 *len, int *bad)
{
    /* Behind a part of a word? That ended at a border. */
    const u16 cut = (u16)(from > 0 && from < n && gus_isalpha(text[from]) &&
                          gus_isalpha(text[from - 1]) ? from : 0);

    if (!sp_next_word(text + cut, (u16)(n - cut), (u16)(from - cut), at, len))
        return 0;
    *at = (u16)(*at + cut);
    *bad = !sp_check(text + *at, *len);
    if (*bad) {
        *len = together(t, pos + *at, *len);
        *bad = !sp_check(text + *at, *len) && !exempt(t, pos + *at) &&
               !is_piece(t, pos + *at, *len);
    }
    return 1;
}

/* ================= what is known about lines ================= */

int wr_spell_place(WrWin *w)
{
    u16 n = (u16)GUS_MIN(tui_win_height(w->win) + SPARE_LINES, 120);
    WrLine *l;

    if (n == w->place)
        return GE_OK;
    l = (WrLine *)mem_pcalloc((u16)(n * sizeof *l));
    if (l == NULL)
        return GE_NOMEM;
    mem_pfree(w->line);
    w->line = l;
    w->lines = w->place = (u8)n;
    w->hint = w->filled = 0;
    w->beyond = 0;
    return GE_OK;
}

void wr_spell_free(WrWin *w)
{
    mem_pfree(w->line);
    w->line = NULL;
    w->lines = w->place = 0;
}

/* Everything must be checked again. */
static void check_all(void)
{
    WrWin *w;
    u16 i;

    for (w = wr_wins; w != NULL; w = w->next) {
        for (i = 0; i < w->lines; i++)
            w->line[i].next = 0;
        w->unchecked = 1;
    }
}

static void add_mark(WrLine *e, u16 at, u16 len)
{
    u16 i = e->n;

    if (i == SP_LINE_MARKS)
        return;
    for (; i > 0 && e->at[i - 1] > at; i--) {
        e->at[i] = e->at[i - 1];
        e->wlen[i] = e->wlen[i - 1];
    }
    e->at[i] = (u8)at;
    e->wlen[i] = (u8)len;
    e->n++;
}

#define LONG_OP 300             /* bytes; many places changed at once */

/* An operation, and what it changes: from a, up to old in the text before
 * it, which moves what follows by delta. */
typedef struct Change {
    const u8 *op;
    u16 n;
    u32 a, old;
    i32 delta;
} Change;

/* tx_op_map(), which is needed only for positions within the change. */
static u32 map_pos(const Change *c, u32 pos, int after)
{
    if (pos < c->a)
        return pos;
    if (pos > c->old)
        return pos + (u32)c->delta;
    return tx_op_map(c->op, c->n, pos, after);
}

/* Follows an operation. Marks stay on their words. */
static void map_line(WrLine *e, const Change *c)
{
    const u32 from = map_pos(c, e->from, 0);
    const u32 end = map_pos(c, e->from + e->len, 0);
    u32 a, b;
    u16 i, k = 0;

    if (end - from > CHECK_MAX || end == from) {
        e->len = 0;
        return;
    }
    for (i = 0; i < e->n; i++) {
        a = map_pos(c, e->from + e->at[i], 1);
        b = map_pos(c, e->from + e->at[i] + e->wlen[i], 0);
        if (a < b && a >= from && b <= end) {
            e->at[k] = (u8)(a - from);
            e->wlen[k] = (u8)(b - a);
            k++;
        }
    }
    e->n = (u8)k;
    e->from = from;
    e->len = (u8)(end - from);
}

/* Runs inside doc_apply(), so on the keystroke path: only lines that the
 * change touches cost more than a comparison or two. */
void wr_spell_op(WrWin *w, const u8 *op, u16 n, const WrSpan *s)
{
    WrLine *e;
    Change c;
    const u32 b = s->b;
    u16 i;

    if (dict != D_OPEN || !marks_on || !s->any)
        return;
    c.a = s->a;
    c.delta = s->delta;
    c.op = op;
    c.n = n;
    c.old = b - (u32)c.delta;
    w->beyond = 0xFFFFFFFFUL;
    for (i = 0, e = w->line; i < w->lines; i++, e++) {
        if (e->from > c.old) {
            e->from += (u32)c.delta;
            continue;
        }
        if (e->len == 0 || e->from + e->len < c.a)
            continue;
        if (n > LONG_OP && c.delta != 0)
            e->len = 0;         /* faster checked again than followed */
        else if (c.delta != 0)
            map_line(e, &c);
        if (e->len != 0 && e->from <= b && e->from + e->len >= c.a) {
            e->next = 0;
            w->unchecked = 1;
        }
    }
    if (w->held)
        w->held_pos = map_pos(&c, w->held_pos, 0);
}

/* The cells of tables are lines here: a screen can have many of them. */
static void more_lines(WrWin *w)
{
    const u16 n = (u16)GUS_MIN(w->lines + 40, 250);
    WrLine *l = n > w->lines ? (WrLine *)mem_pcalloc((u16)(n * sizeof *l))
                             : NULL;

    if (l == NULL)
        return;
    memcpy(l, w->line, (u16)(w->lines * sizeof *l));
    mem_pfree(w->line);
    w->line = l;
    w->lines = (u8)n;
}

/* An entry for a line not known yet: a free one, else the one farthest
 * away. It starts with the marks others have on this text. */
static WrLine *new_line(WrWin *w, u32 from, u8 len)
{
    WrLine *e, *best, was;
    const u32 to = from + len;
    u32 away = 0, dist, p;
    u16 i, k;

    best = w->line;
    was.n = 0;
    was.from = from;
    /* The usual case after opening. */
    if (from >= w->beyond && w->filled < w->lines) {
        best = &w->line[w->filled];
        goto found;
    }
    for (i = 0, e = w->line; i < w->lines; i++, e++) {
        if (e->len == 0) {
            best = e;
            away = 0xFFFFFFFFUL;
            continue;
        }
        if (e->from >= to) {
            dist = e->from - from;
        } else if (e->from + e->len <= from) {
            dist = from - e->from;
        } else {
            /* Another wrapping of the same text: of no more use. */
            for (k = 0; k < e->n; k++) {
                p = e->from + e->at[k];
                if (p >= from && p + e->wlen[k] <= to)
                    add_mark(&was, (u16)(p - from), e->wlen[k]);
            }
            e->len = 0;
            dist = 0xFFFFFFFFUL;
        }
        if (dist >= away) {
            away = dist;
            best = e;
        }
    }
    /* Only if a line that is known would have to go: asking for the paragraph
     * is dear, and typing makes new wrappings all the time. */
    if (away != 0xFFFFFFFFUL && w->filled == w->lines &&
        tx_is_row(tx_para_attr(w->d->tx->text, from))) {
        i = (u16)(best - w->line);
        more_lines(w);
        best = &w->line[w->filled < w->lines ? w->filled : i];
    }
found:
    was.len = len;
    was.next = 0;
    was.held = 0;
    *best = was;
    i = (u16)(best - w->line);
    if (i >= w->filled)
        w->filled = (u8)(i + 1);
    if (to > w->beyond)
        w->beyond = to;
    w->unchecked = 1;
    return best;
}

int wr_spell_marks(void *ctx, EdView *v, u32 from, u32 to, EdMark *out,
                   int max)
{
    WrWin *w = (WrWin *)ctx;
    WrLine *e = NULL;
    const u16 lines = w->lines;
    const u8 len = (u8)(to - from);
    u16 i, n, at = w->hint;
    int k;

    (void)v;
    if (!marks_on || dict == D_MISSING || lines == 0 ||
        to - from > CHECK_MAX || to <= from)
        return 0;
    /* Lines are mostly painted in order. */
    n = from >= w->beyond ? 0 : lines;
    e = &w->line[at];
    for (i = 0; i < n; i++, e++) {
        if (at == lines) {
            at = 0;
            e = w->line;
        }
        if (e->from == from && e->len == len)
            break;
        at++;
    }
    if (i == n)
        e = new_line(w, from, len);
    else
        w->hint = (u8)at;
    for (k = 0; k < (int)e->n && k < max; k++) {
        out[k].from = from + e->at[k];
        out[k].to = out[k].from + e->wlen[k];
        out[k].note = 0;
    }
    return k;
}

/* ================= checking in idle time ================= */

/* Sets the marks between two places of a line: none, or one. Repaints if
 * that is another answer than before. */
static void set_marks(WrWin *w, WrLine *e, u16 a, u16 b, u16 at, u16 len)
{
    u16 i, k = 0, seen = 0, gone = 0;

    for (i = 0; i < e->n; i++) {
        if (e->at[i] >= a && e->at[i] < b) {
            if (len && e->at[i] == at && e->wlen[i] == len) {
                seen = 1;
            } else {
                gone = 1;
                continue;
            }
        }
        e->at[k] = e->at[i];
        e->wlen[k] = e->wlen[i];
        k++;
    }
    e->n = (u8)k;
    if (len && !seen)
        add_mark(e, at, len);
    if (gone || (len && !seen))
        ed_marks_changed(w->v, e->from + a, e->from + b);
}

/* Checks the next words of a line. */
static void check_line(WrWin *w, WrLine *e)
{
    u8 text[CHECK_MAX + 2];
    const TxStore *t = w->d->tx->text;
    const u32 cur = ed_pos(w->v);
    u16 n, at, len, k, from;
    int bad;

    n = e->from + e->len <= tx_len(t) ? tx_read(t, e->from, text, e->len) : 0;
    /* A formula in a table shows its value. */
    if (n == 0 || (text[0] == '=' && tx_is_row(tx_para_attr(t, e->from))) ||
        code_para(w->d->tx, e->from)) {
        set_marks(w, e, 0, CHECK_MAX + 1, 0, 0);
        e->next = e->len;
        return;
    }
    for (k = 0; k < SLICE_WORDS; k++) {
        from = e->next;
        if (!next_word(t, e->from, text, n, from, &at, &len, &bad)) {
            set_marks(w, e, from, CHECK_MAX + 1, 0, 0);
            e->next = e->len;
            return;
        }
        if (bad && cur >= e->from + at && cur <= e->from + at + len) {
            /* The user may not have finished it. */
            bad = 0;
            w->held = 1;
            w->held_pos = e->from + at;
            w->held_of = w->d->changes - 1;     /* not looked at yet */
        }
        set_marks(w, e, from, (u16)(at + len), at, (u16)(bad ? len : 0));
        e->next = (u8)(at + len);
    }
}

/* The word that was let pass is checked once the cursor has left it. */
static void look_at_held(WrWin *w)
{
    const TxStore *t = w->d->tx->text;
    const u32 cur = ed_pos(w->v);
    u32 p = w->held_pos;
    u16 i;

    /* This is asked between all slices of other work. */
    if (cur == w->held_cur && w->d->changes == w->held_of)
        return;
    w->held_cur = cur;
    w->held_of = w->d->changes;
    if (cur >= p && cur - p <= SP_WORD_MAX) {
        while (p < cur && in_word(tx_char(t, p)))
            p++;
        if (p == cur)
            return;
    }
    w->held = 0;
    p = w->held_pos;
    for (i = 0; i < w->lines; i++)
        if (w->line[i].from <= p && p - w->line[i].from < w->line[i].len) {
            w->line[i].next = 0;
            w->unchecked = 1;
        }
}

int wr_spell_slice(WrWin *w)
{
    WrLine *e;
    u16 i;

    if (!marks_on || dict == D_MISSING)
        return 0;
    if (w->held)
        look_at_held(w);
    if (!w->unchecked)
        return 0;
    if (dict == D_UNTRIED)
        return open_dict();
    for (i = 0, e = w->line; i < w->lines; i++, e++)
        if (e->next < e->len) {
            check_line(w, e);
            return 1;
        }
    w->unchecked = 0;
    return 0;
}

/* ================= settings ================= */

void wr_spell_reset(void)
{
    dict = D_UNTRIED;
    marks_on = app_setting_num("spell.marks", 1) != 0;
}

int wr_spell_marks_on(void)
{
    return marks_on && dict != D_MISSING;
}

static int no_dict(void)
{
    if (open_dict())
        return 0;
    tui_msgbox(tui_str(STR_WR_SPELL), tui_str(STR_WR_NO_DICT), TUI_MB_OK);
    return 1;
}

void wr_spell_toggle(void)
{
    WrWin *w;
    u16 i;

    if (no_dict())
        return;
    marks_on ^= 1;
    (void)app_setting_set("spell.marks", marks_on ? "1" : "0");
    for (w = wr_wins; w != NULL; w = w->next) {
        for (i = 0; i < w->lines; i++)
            w->line[i].len = 0;
        ed_marks_changed(w->v, 0, tx_len(w->d->tx->text));
    }
}

/* ================= the correction dialog ================= */

#define CHUNK 256
#define PAIRS 32
#define SUGGEST 8

typedef char Word[SP_WORD_MAX + 1];
typedef struct Pair {           /* Change All */
    Word from, to;
} Pair;

static Pair *pairs;
static u8 npairs;

static struct {
    Word word;                  /* the one found */
    Word to;
    Word sug[SUGGEST];
    u8 nsug;
    char around[120];
    u32 pos;                    /* of the word */
} c;

void wr_spell_end(void)
{
    mem_pfree(pairs);
    pairs = NULL;
    npairs = 0;
    sp_close();
    dict = D_UNTRIED;
}

/* Reads text from *pos on, up to the end of the paragraph or of the last
 * whole token that fits. */
static u16 read_chunk(const TxStore *t, u32 pos, u8 *buf)
{
    const u32 end = tx_para_end(t, pos) + 1;
    u16 n = (u16)GUS_MIN(end - pos, (u32)CHUNK), k;

    n = tx_read(t, pos, buf, n);
    if (n < CHUNK || pos + n >= end)
        return n;
    for (k = n; k > 0 && buf[k - 1] != ' ' && buf[k - 1] != '\t'; k--)
        ;
    return k ? k : n;
}

static int in_formula(const TxStore *t, u32 pos)
{
    u16 col;

    return tx_is_row(tx_para_attr(t, pos)) &&
           tx_char(t, tx_cell_at(t, pos, &col)) == '=';
}

/* Finds the next misspelled word from c.pos up to stop. GE_OK, GE_NOTFOUND
 * or GE_CANCEL. */
static int find_wrong(const TxDoc *tx, u32 stop)
{
    const TxStore *t = tx->text;
    u8 buf[CHUNK];
    const u32 per = tx_len(t) / 1000 + 1;
    u16 n, from, at, len;
    int bad;

    while (c.pos < stop) {
        if (tui_progress_update((u16)GUS_MIN(c.pos / per, 1000)) != GE_OK)
            return GE_CANCEL;
        if (code_para(tx, c.pos)) {
            c.pos = tx_para_end(t, c.pos) + 1;
            continue;
        }
        n = read_chunk(t, c.pos, buf);
        if (n == 0)
            break;
        for (from = 0; next_word(t, c.pos, buf, n, from, &at, &len, &bad);
             from = (u16)(at + len)) {
            if (c.pos + at >= stop)
                return GE_NOTFOUND;
            if (bad && !in_formula(t, c.pos + at)) {
                memcpy(c.word, buf + at, len);
                c.word[len] = 0;
                c.pos += at;
                return GE_OK;
            }
        }
        c.pos += n;
    }
    return GE_NOTFOUND;
}

/* The word with the text around it, from its line's start or so. */
static void context(const TxStore *t)
{
    u32 a = tx_para_start(t, c.pos);
    u16 n, i;

    if (c.pos - a > 40)
        a = tx_word_start(t, c.pos - 36);
    n = (u16)GUS_MIN(tx_para_end(t, c.pos) - a, sizeof c.around - 1);
    n = tx_read(t, a, (u8 *)c.around, n);
    c.around[n] = 0;
    for (i = 0; i < n; i++)
        if (c.around[i] == '\t')
            c.around[i] = ' ';
}

static void sug_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, row < c.nsug ? c.sug[row] : tui_str(STR_WR_NO_SUGGEST),
                size);
}

static int spell_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    if (id == ID_WR_SP_LIST && c.nsug > 0 &&
        (msg == TUI_DM_CHANGE || msg == TUI_DM_ACTIVATE)) {
        tui_dlg_set_text(d, ID_WR_SP_TO,
                         c.sug[tui_dlg_get_sel(d, ID_WR_SP_LIST)]);
        if (msg == TUI_DM_ACTIVATE)
            tui_dlg_end(d, IDOK);
        return 1;
    }
    if (msg == TUI_DM_BUTTON && id != IDOK && id != IDCANCEL)
        tui_dlg_end(d, id);
    return 0;
}

/* Asks what to do with the word. */
static int ask(WrWin *w)
{
    const u16 len = (u16)strlen(c.word);
    TuiDlg *d = tui_dlg_create(DLG_WR_SPELL, spell_proc, NULL);
    const char *topic;
    int id;

    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return IDCANCEL;
    }
    ed_select(w->v, c.pos, c.pos + len);
    context(w->d->tx->text);
    tui_status_msg(tui_str(STR_WR_SUGGESTING));
    tui_update();
    c.nsug = (u8)sp_suggest((const u8 *)c.word, len, c.sug, SUGGEST);
    tui_status_msg("");
    tui_dlg_set_text(d, ID_WR_SP_TEXT, c.around);
    tui_dlg_set_text(d, ID_WR_SP_WORD, c.word);
    tui_dlg_set_text(d, ID_WR_SP_TO, c.nsug ? c.sug[0] : c.word);
    tui_dlg_list(d, ID_WR_SP_LIST, (u16)(c.nsug ? c.nsug : 1), sug_row, NULL);
    topic = tui_help_context("write.spelling");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_WR_SP_TO, c.to, sizeof c.to);
    tui_dlg_free(d);
    return id;
}

static const char *pair_for(const char *word)
{
    u16 i;

    for (i = 0; i < npairs; i++)
        if (strcmp(pairs[i].from, word) == 0)
            return pairs[i].to;
    return NULL;
}

static void add_pair(void)
{
    if (pairs == NULL)
        pairs = (Pair *)mem_palloc((u16)(PAIRS * sizeof *pairs));
    if (pairs == NULL || npairs == PAIRS) {
        tui_status_msg(tui_str(STR_WR_LIST_FULL));
        return;
    }
    memcpy(pairs[npairs].from, c.word, sizeof(Word));
    memcpy(pairs[npairs].to, c.to, sizeof(Word));
    npairs++;
}

/* Puts `to` in place of the word and goes on behind it. */
static int change(WrWin *w, const char *to, u32 *stop)
{
    const u16 old = (u16)strlen(c.word), len = (u16)strlen(to);
    int rc;

    ed_select(w->v, c.pos, c.pos + old);
    rc = ed_replace_selection(w->v, (const u8 *)to, len, ED_ATTR_KEEP);
    if (rc == GE_OK) {
        c.pos += len;
        *stop = *stop + len - old;
    }
    return rc;
}

/* Deals with the word found. 0: the user closed the dialog. */
static int treat(WrWin *w, u32 *stop)
{
    const u16 len = (u16)strlen(c.word);
    const char *to = pair_for(c.word);
    int id, rc = GE_OK;

    if (to != NULL)
        return change(w, to, stop) == GE_OK;
    id = ask(w);
    switch (id) {
    case ID_WR_SP_ALL:
        add_pair();
        /* fall through */
    case IDOK:
        return change(w, c.to, stop) == GE_OK;
    case ID_WR_SP_IGNALL:
        rc = sp_ignore((const u8 *)c.word, len);
        break;
    case ID_WR_SP_ADD:
        rc = sp_add((const u8 *)c.word, len);
        break;
    case ID_WR_SP_IGNORE:
        break;
    default:
        return 0;
    }
    if (rc == GE_TOOBIG)
        tui_status_msg(tui_str(STR_WR_LIST_FULL));
    else if (rc != GE_OK)
        tui_error(tui_str(STR_WR_CANNOT_ADD), rc);
    if (id != ID_WR_SP_IGNORE)
        check_all();
    c.pos += len;
    return 1;
}

void wr_spell_dialog(WrWin *w)
{
    const TxStore *t = w->d->tx->text;
    u32 stop, begin;
    int rc, around = 0;

    if (!wr_can_edit(w) || no_dict())
        return;
    /* From the start of the word at the cursor. */
    begin = ed_pos(w->v);
    while (begin > 0 && in_word(tx_char(t, begin - 1)))
        begin--;
    c.pos = begin;
    stop = tx_len(t);
    for (;;) {
        tui_progress_begin(tui_str(STR_WR_SPELL), tui_str(STR_WR_CHECKING));
        rc = find_wrong(w->d->tx, stop);
        tui_progress_end();
        if (rc == GE_OK) {
            if (!treat(w, &stop))
                return;
            continue;
        }
        if (rc == GE_CANCEL)
            return;
        if (around || begin == 0)
            break;
        if (tui_msgbox(tui_str(STR_WR_SPELL), tui_str(STR_WR_SPELL_WRAP),
                       TUI_MB_YESNO) != IDYES)
            return;
        around = 1;
        c.pos = 0;
        stop = begin;
    }
    tui_msgbox(tui_str(STR_WR_SPELL), tui_str(STR_WR_SPELL_DONE), TUI_MB_OK);
}
