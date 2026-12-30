/* wrtool.c -- word count and readability (WR-20), the selection sent through
 * a command (WR-21), footnotes, fields and templates (WR-16, 18, 19). */
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

/* ================= counting =================
 * A word is what stands between spaces and has a letter or a digit. A
 * sentence ends with a word that has . ! or ? at its end, perhaps in front of
 * quotation marks and brackets, and at the end of a paragraph. Syllables are
 * guessed from the vowels as for English: a group of them is one, but not an e
 * at the end of a word. */

#define PIECE 256U              /* between looks at the keyboard */

typedef struct Count {
    u32 words, sentences, paras, chars, letters, sounds;
    u32 inside;                 /* words of the sentence so far */
    u16 groups;                 /* of vowels in this word */
    u8 word;                    /* it has a letter or a digit */
    u8 stop;                    /* it ended with . ! or ? so far */
    u8 vowel, last_e;           /* the last letter */
    u8 filled;                  /* the paragraph has a word */
} Count;

static int is_vowel(u8 c)
{
    switch (c | 0x20) {
    case 'a': case 'e': case 'i': case 'o': case 'u': case 'y':
        return 1;
    }
    return 0;
}

static void end_word(Count *c)
{
    if (c->word) {
        c->words++;
        c->inside++;
        c->filled = 1;
        if (c->last_e && c->groups > 1)
            c->groups--;
        c->sounds += GUS_MAX(c->groups, 1);
    }
    if (c->stop && c->inside > 0) {
        c->sentences++;
        c->inside = 0;
    }
    c->word = c->stop = c->vowel = c->last_e = 0;
    c->groups = 0;
}

static void end_para(Count *c)
{
    end_word(c);
    if (c->inside > 0)
        c->sentences++;
    c->inside = 0;
    c->paras += c->filled;
    c->filled = 0;
}

/* n characters without a paragraph mark. */
static void count_text(Count *c, const u8 *p, u16 n)
{
    u8 ch;

    c->chars += n;
    for (; n > 0; n--) {
        ch = *p++;
        if (ch == ' ' || ch == '\t') {
            if (c->word || c->stop)
                end_word(c);
            continue;
        }
        c->letters++;
        if (gus_isalnum(ch) || ch >= 128) {
            c->word = 1;
            c->stop = 0;
            c->last_e = 0;
            if (!is_vowel(ch)) {
                c->vowel = 0;
            } else {
                if (!c->vowel) {
                    c->groups++;
                    c->last_e = (u8)((ch | 0x20) == 'e');
                }
                c->vowel = 1;
            }
        } else if (ch == '.' || ch == '!' || ch == '?') {
            c->stop = 1;
        }
    }
}

/* Counts from .. to-1 into c[TXV_*], or only into c[TXV_SHOWN] if there are no
 * suggestions. What is suggested to be deleted is not there once all is
 * accepted, what is suggested to be put in was not there at first. */
static int count_all(const TxStore *t, u32 from, u32 to, Count *c, int views,
                     int (*fn)(u16 permille))
{
    u8 buf[PIECE];
    const u32 per = (to - from) / 1000 + 1;
    u32 pos;
    u16 n, k, attr, gone;
    int i, mark;

    memset(c, 0, (u16)views * sizeof *c);
    for (pos = from; pos < to; pos += n) {
        if (fn != NULL && fn((u16)GUS_MIN((pos - from) / per, 1000)) != GE_OK)
            return GE_CANCEL;
        n = tx_run(t, pos, buf, (u16)GUS_MIN(to - pos, (u32)PIECE), &attr);
        for (k = 0; k < n && buf[k] != '\n'; k++)
            ;
        mark = k == 0;
        n = mark ? 1 : k;
        if (!mark && (attr & TXA_RAW))
            continue;               /* what is no text for the reader */
        for (i = 0; i < views; i++) {
            gone = i == TXV_SHOWN ? 0
                : i == TXV_ACCEPTED ? (mark ? TXP_SUG_DEL : TXA_SUG_DEL)
                                    : (mark ? TXP_SUG_INS : TXA_SUG_INS);
            if (attr & gone)
                continue;
            if (mark)
                end_para(&c[i]);
            else
                count_text(&c[i], buf, n);
        }
    }
    for (i = 0; i < views; i++)
        end_para(&c[i]);
    return GE_OK;
}

/* a / b in hundredths, within what readable() can take. */
static i32 ratio(u32 a, u32 b)
{
    if (b == 0)
        return 0;
    while (a > 0x1000000UL) {
        a >>= 1;
        b = GUS_MAX(b >> 1, 1);
    }
    return (i32)GUS_MIN(a * 100 / b, 100000UL);
}

/* The two measures of Flesch and Kincaid, in tenths. */
static void readable(const Count *c, i32 *ease, i32 *grade)
{
    const i32 len = ratio(c->words, c->sentences);
    const i32 sounds = ratio(c->sounds, c->words);

    *ease = (2068350L - 10150L * len / 100 - 8460L * sounds) / 1000;
    *grade = (39L * len + 1180L * sounds - 155900L) / 1000;
}

/* ================= footnotes, fields, templates ================= */

static int has_attr(const TxStore *t, u32 pos, u16 bit)
{
    return pos < tx_len(t) && tx_char(t, pos) != '\n' &&
           (tx_attr(t, pos) & bit) != 0;
}

/* What the user is asked for: the text of a footnote, or a path. */
static char answer[GUS_MAX(256, GUS_PATH_MAX)];

/* Puts text with this one attribute behind the selection. Next to text that
 * has it already it would become a part of that. */
static int put_marked(WrWin *w, const char *text, u16 bit)
{
    const TxStore *t = w->d->tx->text;
    u32 a, b, pos = ed_pos(w->v);

    if (ed_get_selection(w->v, &a, &b))
        pos = b;
    if ((pos > 0 && has_attr(t, pos - 1, bit)) || has_attr(t, pos, bit)) {
        tui_status_msg(tui_str(STR_WR_MARK_NEXT));
        return GE_EXISTS;
    }
    ed_goto(w->v, pos);
    return ed_replace_selection(w->v, (const u8 *)text, (u16)strlen(text),
                                bit);
}

int wr_footnote(WrWin *w, const char *text)
{
    if (!wr_can_edit(w))
        return GE_PERM;
    answer[0] = 0;
    if (text == NULL) {
        if (tui_prompt(tui_str(STR_WR_FOOTNOTE), tui_str(STR_WR_FOOTNOTE_TEXT),
                       answer, 256) != IDOK)
            return GE_CANCEL;
        text = answer;
    }
    if (text[0] == 0 || strchr(text, '\n') != NULL)
        return GE_CANCEL;
    return put_marked(w, text, TXA_NOTE);
}

int wr_field(WrWin *w, const char *code)
{
    static const char *const codes[] = { "page", "pages", "date", "title" };
    int i;

    if (!wr_can_edit(w))
        return GE_PERM;
    for (i = 0; code != NULL && i < 4; i++)
        if (strcmp(code, codes[i]) == 0)
            return put_marked(w, code, TXA_FIELD);
    return GE_NOTFOUND;             /* print would show the code as text */
}

int wr_template(WrWin *w, const char *path)
{
    WrDoc *d = NULL;
    TxDoc *tx;
    int rc;

    if (path == NULL) {
        wr_doc_path_for(w->d, answer, GUS_PATH_MAX, "gw");
        if (tui_file_dialog(tui_str(STR_WR_TEMPLATE), answer, GUS_PATH_MAX,
                            "gw", TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        path = answer;
    }
    rc = wr_read_file(&tx, path, WF_GW, 0);
    if (rc == GE_OK)
        rc = wr_doc_adopt(&d, tx, "", 0);
    return wr_show(d, rc, os_path_base(path), NULL);
}

/* ================= showing it ================= */

#define ROWS 9

/* A number with its places after the point, right aligned in `width`. */
static void put_num(char *buf, i32 v, int tenths, u16 width)
{
    char num[16];
    u16 n;

    if (tenths)
        gus_fmt(num, sizeof num, "%s%ld.%ld", v < 0 ? "-" : "",
                (long)((v < 0 ? -v : v) / 10), (long)((v < 0 ? -v : v) % 10));
    else
        gus_fmt(num, sizeof num, "%ld", (long)v);
    n = (u16)strlen(num);
    if (n < width) {
        memset(buf, ' ', (u16)(width - n));
        buf += width - n;
    }
    gus_strlcpy(buf, num, (u16)(n + 1));
}

static void put_row(char *buf, u16 size, int row, const Count *c, int views)
{
    char *p;
    i32 v, ease, grade;
    int i;

    buf[0] = 0;
    for (i = 0; i < views; i++, c++) {
        readable(c, &ease, &grade);
        switch (row) {
        case 0: v = (i32)c->words; break;
        case 1: v = (i32)c->chars; break;
        case 2: v = (i32)c->letters; break;
        case 3: v = (i32)c->sentences; break;
        case 4: v = (i32)c->paras; break;
        case 5: v = ratio(c->words, c->sentences) / 10; break;
        case 6: v = ratio(c->letters, c->words) / 10; break;
        case 7: v = ease; break;
        default: v = grade; break;
        }
        p = buf + strlen(buf);
        if (p - buf + 13 > (int)size)
            break;
        if (row >= 5 && c->words == 0)
            gus_strlcpy(p, "           -", 13);
        else
            put_num(p, v, row >= 5, 12);
    }
}

int wr_count(WrWin *w)
{
    static const u16 id[ROWS] = {
        ID_WR_C_WORDS, ID_WR_C_CHARS, ID_WR_C_LETTERS, ID_WR_C_SENTENCES,
        ID_WR_C_PARAS, ID_WR_C_LENGTH, ID_WR_C_WORDLEN, ID_WR_C_EASE,
        ID_WR_C_GRADE
    };
    Count c[3];
    char line[40];
    const TxDoc *tx = w->d->tx;
    const int views = tx_sug_count(tx) > 0 ? 3 : 1;
    const char *topic;
    TuiDlg *d;
    u32 a, b;
    int i, rc, some = ed_get_selection(w->v, &a, &b);

    if (!some) {
        a = 0;
        b = tx_len(tx->text);
    }
    tui_progress_begin(tui_str(STR_WR_COUNT), tui_str(STR_WR_COUNTING));
    rc = count_all(tx->text, a, b, c, views, tui_progress_update);
    tui_progress_end();
    if (rc != GE_OK) {
        tui_status_msg(tui_str(STR_WR_CANCELLED));
        return rc;
    }
    d = tui_dlg_create(DLG_WR_COUNT, NULL, NULL);
    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_set_text(d, ID_WR_C_WHAT, tui_str(some ? STR_WR_COUNT_SEL
                                                   : STR_WR_COUNT_ALL));
    if (views > 1)
        tui_dlg_set_text(d, ID_WR_C_HEAD, tui_str(STR_WR_COUNT_VIEWS));
    for (i = 0; i < ROWS; i++) {
        put_row(line, sizeof line, i, c, views);
        tui_dlg_set_text(d, id[i], line);
    }
    topic = tui_help_context("write.count");
    (void)tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    return GE_OK;
}

/* ================= through a command ================= */

#ifndef GUS_DOS

/* Writes the text from .. to-1 to a file, each paragraph as a line. */
static int put_text(const TxStore *t, u32 from, u32 to, const char *path)
{
    static u8 buf[512];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_EXCL);
    u16 n, attr, left = 0;
    int rc = GE_OK;

    if (f < 0)
        return (int)f;
    for (; from < to && rc == GE_OK; from += n) {
        n = tx_run(t, from, buf + left,
                   (u16)GUS_MIN(to - from, (u32)(sizeof buf - left - 1)),
                   &attr);
        /* What is suggested to be deleted does not go there. */
        if (!(attr & (buf[left] == '\n' ? TXP_SUG_DEL : TXA_SUG_DEL)))
            left = (u16)(left + n);
        if (left > sizeof buf / 2 || from + n >= to) {
            if (from + n >= to && left > 0 && buf[left - 1] != '\n')
                buf[left++] = '\n';
            if (os_write(f, buf, left) != (i16)left)
                rc = GE_IO;
            left = 0;
        }
    }
    if (os_close(f) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    return rc;
}

/* Runs the command on what `in` holds. The screen is the command's: it may
 * ask for something there. */
static int run(const char *cmd, const char *in, const char *out)
{
    int r;

    if (doc_finish_all() == GE_CANCEL)
        return GE_CANCEL;
    tui_suspend();
    r = os_run(cmd, in, out);
    if (tui_resume() != GE_OK)
        return GE_EOF;
    if (r > 0) {
        tui_msgboxf(tui_str(STR_WR_FILTER), TUI_MB_OK,
                    tui_str(STR_WR_FILTER_FAILED), r);
        return GE_CANCEL;
    }
    return r;
}

/* Puts the text of a file in place of from .. to-1, in the style of the first
 * paragraph there. */
static int take_back(WrWin *w, u32 from, u32 to, const char *path)
{
    TxDoc *const tx = w->d->tx, *src;
    const u16 pattr = tx_para_attr(tx->text, from);
    const char *name = tx_style_name(tx, pattr & TXP_STYLE);
    const int whole = tx_char(tx->text, to - 1) == '\n';
    u32 end;
    int rc = wr_read_file(&src, path, WF_TXT, 0), id;

    if (rc != GE_OK)
        return rc;
    id = tx_style_id(src, name != NULL ? name : "p", 1);
    end = tx_len(src->text);
    if (id >= 0)
        rc = tx_set_pattr(src->text, 0, end, TXP_MASK,
                          (u16)((pattr & TXP_MASK & ~TXP_STYLE) | (u16)id));
    /* The last mark is there already, or belongs to what follows. */
    if (!whole)
        end--;
    if (rc == GE_OK) {
        ed_select(w->v, from, to);
        rc = ed_insert_doc_fragment(w->v, src, 0, end);
    }
    tx_doc_free(src);
    return rc;
}

int wr_filter(WrWin *w, const char *cmd)
{
    static char last[128], in[GUS_PATH_MAX], out[GUS_PATH_MAX];
    u32 a, b;
    int rc;

    if (!wr_can_edit(w))
        return GE_PERM;
    if (!ed_get_selection(w->v, &a, &b)) {
        tui_status_msg(tui_str(STR_WR_FILTER_NONE));
        return GE_NOTFOUND;
    }
    /* The text always ends with a paragraph mark, which must stay. */
    b = GUS_MIN(b, tx_len(w->d->tx->text) - 1);
    if (a >= b)
        return GE_NOTFOUND;
    if (cmd == NULL) {
        if (tui_prompt(tui_str(STR_WR_FILTER), tui_str(STR_WR_FILTER_CMD),
                       last, sizeof last) != IDOK || last[0] == 0)
            return GE_CANCEL;
        cmd = last;
    }
    rc = os_tmp_name(in, sizeof in);
    if (rc == GE_OK) {
        rc = put_text(w->d->tx->text, a, b, in);
        if (rc == GE_OK)
            rc = os_tmp_name(out, sizeof out);
        if (rc == GE_OK) {
            rc = run(cmd, in, out);
            if (rc == GE_OK)
                rc = take_back(w, a, b, out);
            (void)os_remove(out);
        }
        (void)os_remove(in);
    }
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_error(tui_str(STR_WR_CANNOT_FILTER), rc);
    return rc;
}

#endif
