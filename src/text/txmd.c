/* txmd.c -- the Markdown subset of gustext.h.
 *
 * Reading takes two passes. The first finds the blocks line by line and
 * builds paragraphs that still contain the inline marks. The second goes
 * over the finished text, finds pairs of marks and turns them into
 * attributes; a mark without a partner simply stays text. */
#include "tx_fmt.h"
#include "guscore.h"
#include <string.h>

#define PIECE 256U          /* bytes of a line looked at together */
#define WINDOW 128U
#define TITLE_CAP 256U

/* Attributes that Markdown can express, from outermost to innermost. */
#define EMPH (TXA_BOLD | TXA_ITALIC | TXA_STRIKE | TXA_MONO)

/* These and bk, in and ou lie in memory that tx_md_load() and tx_md_save() take. */
static u8 *piece;           /* PIECE bytes */

static int blank(int c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

/* Nonzero for a character of a word: '_' inside words is no mark. */
static int wordy(u8 c)
{
    return gus_isalnum(c) || c >= 128;
}

static int is_row(u16 style)
{
    return style == TXS_TR || style == TXS_TH;
}

/* Nonzero if the text is made of dashes, colons, blanks and (if allowed)
 * bars, like the row under a table's head. */
static int is_rule(const u8 *s, u16 n, int bars)
{
    int dash = 0;

    for (; n > 0; n--, s++) {
        if (*s == '-')
            dash = 1;
        else if (*s != ':' && !blank(*s) && !(bars && *s == '|'))
            return 0;
    }
    return dash;
}

/* ================= reading: blocks ================= */

typedef struct Blocks {
    TxBld b;
    IoRd *r;
    u16 n;                  /* bytes in `piece` */
    int rc;                 /* what reading them returned */
    u16 style;              /* of the open paragraph */
    u8 open;
    u8 filled;              /* it has text */
    u8 in_list;             /* a list item came last, blank lines aside */
    u8 level;               /* of that item, 0 to 2 */
    u16 at[3];              /* columns of the items it is in, and its own */
    u8 rows;                /* rows of the table so far: 0, 1, 2 = more */
    u16 fence;              /* backticks that opened a code block, or 0 */
} Blocks;

static Blocks *bk;

static void put(const u8 *s, u16 n)
{
    tx_bld_text(&bk->b, s, n, 0);
}

static void close_para(void)
{
    if (bk->open)
        tx_bld_mark(&bk->b, bk->style);
    bk->open = 0;
}

static void open_para(u16 style)
{
    close_para();
    bk->open = 1;
    bk->filled = 0;
    bk->style = style;
}

/* Reads on in the current line, after `keep` bytes that stay in front. */
static void read_on(u16 keep)
{
    u16 n;

    bk->rc = tx_line_read(bk->r, piece + keep, (u16)(PIECE - keep), &n);
    bk->n = (u16)(keep + n);
    if (bk->rc == GE_EOF)
        bk->rc = 1;
}

/* Takes the line from offset i as text of the open paragraph, without the
 * blanks at either end. */
static void take_text(u16 i)
{
    u16 m, keep;
    int begun = 0;

    for (;;) {
        while (!begun && i < bk->n && blank(piece[i]))
            i++;
        for (m = bk->n; m > i && blank(piece[m - 1]); m--)
            ;
        if (m > i) {
            if (!begun && bk->filled)
                put((const u8 *)" ", 1);
            put(piece + i, (u16)(m - i));
            begun = bk->filled = 1;
        } else {
            m = i;
        }
        if (bk->rc != 0)
            return;
        /* Blanks at the end of a piece may be inside the line. */
        keep = (u16)(bk->n - m);
        if (keep > PIECE / 2) {
            put(piece + m, keep);
            keep = 0;
        }
        memmove(piece, piece + m, keep);
        i = 0;
        read_on(keep);
    }
}

/* Takes the line from offset i as a paragraph of code. */
static void take_code(u16 i)
{
    close_para();
    for (;;) {
        put(piece + i, (u16)(bk->n - i));
        if (bk->rc != 0)
            break;
        i = 0;
        read_on(0);
    }
    tx_bld_mark(&bk->b, TXS_CODE);
}

/* Takes the line from offset i, just after its first bar, as a table row. */
static void take_row(u16 i)
{
    u16 spaces = 0;         /* blanks not written yet */
    int empty = 1;          /* nothing in this cell */
    int bar = 0;            /* a bar came, which may be the last */
    int slash = 0;          /* "\\|" is a bar in a cell, even in code */
    u8 c;

    for (;;) {
        for (; i < bk->n; i++) {
            c = piece[i];
            if (slash) {
                slash = 0;
                if (c == '|') {
                    put(&c, 1);
                    continue;
                }
                put((const u8 *)"\\", 1);
            }
            if (blank(c)) {
                if (!empty)
                    spaces++;
                continue;
            }
            if (bar) {
                put((const u8 *)"\t", 1);
                bar = 0;
            }
            if (c == '|') {
                bar = empty = 1;
                spaces = 0;
                continue;
            }
            for (; spaces > 0; spaces--)
                put((const u8 *)" ", 1);
            empty = 0;
            if (c == '\\')
                slash = 1;
            else
                put(&c, 1);
        }
        if (bk->rc != 0)
            break;
        i = 0;
        read_on(0);
    }
    if (slash)
        put((const u8 *)"\\", 1);
}

/* Drops the rest of the line. */
static void skip_line(void)
{
    while (bk->rc == 0)
        read_on(0);
}

/* Length of the list marker at offset i with the blank after it, or 0. */
static u16 list_marker(u16 i, int *ordered)
{
    u16 k = i;

    *ordered = gus_isdigit(piece[k]);
    if (*ordered) {
        while (k < bk->n && k - i < 9 && gus_isdigit(piece[k]))
            k++;
        if (k == bk->n || (piece[k] != '.' && piece[k] != ')'))
            return 0;
    } else if (piece[k] != '-' && piece[k] != '*' && piece[k] != '+') {
        return 0;
    }
    k++;
    if (k == bk->n && bk->rc != 0)
        return (u16)(k - i);
    return (u16)(k < bk->n && blank(piece[k]) ? k + 1 - i : 0);
}

/* Number of characters c in a row at offset i. */
static u16 count(u16 i, u8 c)
{
    u16 k = i;

    while (k < bk->n && piece[k] == c)
        k++;
    return (u16)(k - i);
}

/* A line inside a fenced code block. */
static void fenced_line(void)
{
    u16 i = 0, k;

    while (i < 3 && i < bk->n && piece[i] == ' ')
        i++;
    k = count(i, '`');
    if (k >= bk->fence && bk->rc != 0) {
        for (i = (u16)(i + k); i < bk->n && blank(piece[i]); i++)
            ;
        if (i == bk->n) {
            bk->fence = 0;
            return;
        }
    }
    take_code(0);
}

/* A line of a quote. Quotes inside quotes are not told apart. */
static void quote_line(u16 i)
{
    while (i < bk->n && (piece[i] == '>' || blank(piece[i])))
        i++;
    if (i == bk->n && bk->rc != 0) {
        close_para();
        return;
    }
    if (!bk->open || bk->style != TXS_QUOTE)
        open_para(TXS_QUOTE);
    take_text(i);
}

static void table_line(u16 i)
{
    if (bk->rows == 1 && bk->open && bk->rc != 0 &&
        is_rule(piece + i, (u16)(bk->n - i), 1)) {
        bk->style = TXS_TH;
        close_para();
        bk->rows = 2;
        return;
    }
    bk->rows = (u8)(bk->rows == 0 ? 1 : 2);
    open_para(TXS_TR);
    take_row((u16)(i + 1));
}

/* The level of a list item that begins in this column. How far a level is
 * indented differs from writer to writer: what counts is the item before. */
static u16 list_level(u16 col)
{
    u16 l = 0;

    if (!bk->in_list) {
        l = (u16)GUS_MIN(col / 2, 2);
        bk->at[0] = 0;
        bk->at[1] = 2;
    } else {
        while (l < bk->level && col > bk->at[l] + 1)
            l++;
        if (l < 2 && col > bk->at[l] + 1)
            l++;
    }
    bk->at[l] = col;
    bk->level = (u8)l;
    return l;
}

/* Takes in one line, whose first piece has been read. */
static void any_line(void)
{
    u16 i, k, spaces = 0, tabs = 0;
    int ordered;

    if (bk->fence > 0) {
        fenced_line();
        return;
    }
    for (i = 0; i < bk->n && blank(piece[i]); i++) {
        if (piece[i] == '\t')
            tabs++;
        else
            spaces++;
    }
    if (i == bk->n) {
        if (bk->rc != 0) {
            close_para();
            bk->rows = 0;
            return;
        }
        i--;                        /* very many blanks: ordinary text */
    }
    if (piece[i] == '|' && spaces < 4 && tabs == 0) {
        table_line(i);
        bk->in_list = 0;
        return;
    }
    if (bk->rows > 0)
        close_para();
    bk->rows = 0;
    if ((spaces >= 4 || tabs > 0) && !bk->open && !bk->in_list) {
        take_code((u16)(piece[0] == '\t' ? 1 : GUS_MIN(i, 4)));
        return;
    }
    k = count(i, '`');
    if (k >= 3 && memchr(piece + i + k, '`', (u16)(bk->n - i - k)) == NULL) {
        close_para();
        skip_line();
        bk->fence = k;
        bk->in_list = 0;
        return;
    }
    k = count(i, '#');
    if (k >= 1 && k <= 6 &&
        (i + k == bk->n ? bk->rc != 0 : blank(piece[i + k]))) {
        open_para((u16)(TXS_H1 - 1 + GUS_MIN(k, 4)));
        take_text((u16)(i + k));
        close_para();
        bk->in_list = 0;
        return;
    }
    if (piece[i] == '>') {
        quote_line(i);
        bk->in_list = 0;
        return;
    }
    k = list_marker(i, &ordered);
    if (k > 0) {
        open_para((u16)((ordered ? TXS_OL : TXS_LI) +
                        list_level((u16)(4 * tabs + spaces))));
        take_text((u16)(i + k));
        bk->in_list = 1;
        return;
    }
    if (!bk->open) {
        open_para(TXS_P);
        if (i == 0)
            bk->in_list = 0;
    }
    take_text(i);
}

/* ================= reading: inline marks ================= */

#define WAIT_MAX 24         /* marks waiting for a partner */

typedef struct Opener {
    u32 pos;
    u8 c;
    u8 len;
} Opener;

typedef struct Inline {
    TxStore *t;
    u32 start, end;         /* of the paragraph's text */
    int row;                /* it is a table row: marks end with a cell */
    u32 base;               /* where `win` was read */
    u16 n;
    u16 nopen;
    Opener open[WAIT_MAX];
    int rc;
} Inline;

static Inline *in;
static u8 *win;             /* WINDOW bytes */

/* Character at pos, or 0 outside of the paragraph. */
static u8 at(u32 pos)
{
    if (pos < in->start || pos >= in->end)
        return 0;
    if (pos < in->base || pos - in->base >= in->n) {
        in->base = pos;
        in->n = tx_read(in->t, pos, win, WINDOW);
    }
    return win[pos - in->base];
}

static void cut(u32 pos, u16 n)
{
    if (in->rc == GE_OK)
        in->rc = tx_delete(in->t, pos, n);
    in->end -= n;
    in->n = 0;
}

/* Gives [from, to) the attribute and takes out the marks around it: n
 * characters before and after. */
static void enclose(u32 from, u32 to, u16 n, u16 attr)
{
    if (in->rc == GE_OK)
        in->rc = tx_set_attr(in->t, from, to - from, attr, attr);
    cut(to, n);
    cut(from - n, n);
}

/* Number of characters c in a row from pos. */
static u16 run_length(u32 pos, u8 c)
{
    u16 n = 0;

    while (n < 0x7FFF && at(pos + n) == c)
        n++;
    return n;
}

/* A run of n backticks at pos: returns where to go on. */
static u32 code_span(u32 pos, u16 n)
{
    u32 from = pos + n, to = from, i;
    u16 k;

    for (;;) {
        while (to < in->end && at(to) != '`' && !(in->row && at(to) == '\t'))
            to++;
        if (to >= in->end || at(to) != '`')
            return from;
        k = run_length(to, '`');
        if (k == n)
            break;
        to += k;
    }
    /* One blank on either side sets off text that has backticks itself. */
    if (at(from) == ' ' && at(to - 1) == ' ') {
        for (i = from; i < to && at(i) == ' '; i++)
            ;
        if (i < to) {
            cut(to - 1, 1);
            cut(from, 1);
            to -= 2;
        }
    }
    enclose(from, to, n, TXA_MONO);
    return to - n;
}

/* Looks for a waiting mark c that a run of n more can close: one of the
 * same length first, so that "*a **b** c*" nests. Returns its index or -1. */
static int find_open(u8 c, u16 n)
{
    int i;

    if (n <= 2)
        for (i = (int)in->nopen - 1; i >= 0; i--)
            if (in->open[i].c == c && in->open[i].len == n)
                return i;
    for (i = (int)in->nopen - 1; i >= 0; i--)
        if (in->open[i].c == c && in->open[i].len <= n)
            return i;
    return -1;
}

/* A run of n times c ('*', '_' or '~') at pos: returns where to go on. */
static u32 emphasis(u32 pos, u16 n, u8 c)
{
    u8 before = at(pos - 1), after = at(pos + n);
    int can_open = after != 0 && !blank(after);
    int can_close = before != 0 && !blank(before);
    Opener *o;
    u16 len;
    int i;

    if (c == '~' && n != 2)
        return pos + n;
    if (c == '_') {
        can_open = can_open && !wordy(before);
        can_close = can_close && !wordy(after);
    }
    while (n > 0) {
        i = can_close ? find_open(c, n) : -1;
        /* Two that find only one waiting rather open something new. */
        if (i >= 0 && !(n == 2 && in->open[i].len == 1 && can_open)) {
            o = &in->open[i];
            len = o->len;
            enclose(o->pos + len, pos, len,
                    (u16)(c == '~' ? TXA_STRIKE :
                          len == 2 ? TXA_BOLD : TXA_ITALIC));
            in->nopen = (u16)i;
            pos -= len;
            n = (u16)(n - len);
            continue;
        }
        if (!can_open)
            break;
        len = (u16)GUS_MIN(n, 2);
        if (in->nopen < WAIT_MAX) {
            o = &in->open[in->nopen++];
            o->pos = pos;
            o->c = c;
            o->len = (u8)len;
        }
        pos += len;
        n = (u16)(n - len);
    }
    return pos + n;
}

/* Resolves the marks in the paragraph that starts at `start`; returns the
 * start of the next. */
static u32 inline_marks(u32 start)
{
    u32 pos = start;
    u16 attr = tx_para_attr(in->t, start) & TXP_STYLE;
    u8 c;

    in->start = start;
    in->end = tx_para_end(in->t, start);
    in->nopen = in->n = 0;
    in->row = is_row(attr);
    if (attr == TXS_CODE)
        return in->end + 1;
    while (pos < in->end && in->rc == GE_OK) {
        c = at(pos);
        if (c == '\\') {
            c = at(pos + 1);
            if (gus_ispunct(c))
                cut(pos, 1);
            pos++;
        } else if (c == '`') {
            pos = code_span(pos, run_length(pos, c));
        } else if (c == '*' || c == '_' || c == '~') {
            pos = emphasis(pos, run_length(pos, c), c);
        } else {
            if (c == '\t' && in->row)
                in->nopen = 0;
            pos++;
        }
    }
    return in->end + 1;
}

/* A document that begins with a heading takes its title from there. */
static int find_title(TxDoc *d)
{
    char title[TITLE_CAP];
    u32 end;
    u16 n;

    if ((tx_para_attr(d->text, 0) & TXP_STYLE) != TXS_H1 ||
        tx_prop_get(d, "title") != NULL)
        return GE_OK;
    end = tx_para_end(d->text, 0);
    n = tx_read(d->text, 0, (u8 *)title, (u16)GUS_MIN(end, TITLE_CAP - 1));
    title[n] = '\0';
    return n > 0 ? tx_prop_set(d, "title", title) : GE_OK;
}

static int load(TxDoc **out, IoRd *r)
{
    TxDoc *d;
    u32 pos;
    int rc;

    bk->r = r;
    rc = tx_bld_begin(&bk->b);
    if (rc != GE_OK)
        return rc;
    io_rd_import(r);
    while (bk->b.rc == GE_OK &&
           (bk->rc = tx_line_read(r, piece, PIECE, &bk->n)) >= 0)
        any_line();
    close_para();
    rc = tx_bld_end(&bk->b, io_rd_err(r), &d);
    if (rc != GE_OK)
        return rc;
    in->t = d->text;
    in->rc = GE_OK;
    for (pos = 0; pos < tx_len(d->text) && in->rc == GE_OK;)
        pos = inline_marks(pos);
    rc = in->rc;
    if (rc == GE_OK)
        rc = find_title(d);
    if (rc != GE_OK) {
        tx_doc_free(d);
        return rc;
    }
    *out = d;
    return GE_OK;
}

int tx_md_load(TxDoc **out, IoRd *r)
{
    struct { Blocks blocks; Inline marks; u8 piece[PIECE], win[WINDOW]; } *m;
    int rc;

    *out = NULL;
    m = mem_pcalloc(sizeof *m);
    if (m == NULL)
        return GE_NOMEM;
    bk = &m->blocks;
    in = &m->marks;
    piece = m->piece;
    win = m->win;
    rc = load(out, r);
    mem_pfree(m);
    return rc;
}

/* ================= writing ================= */

typedef struct Out {
    const TxStore *t;
    IoWr *w;
    int crlf;
    u16 style;              /* of the paragraph */
    u32 from, to;           /* the text being written */
    int in_note;            /* it is the text of a footnote */
    u16 open;               /* emphasis open now */
    u16 ticks;              /* backticks around the open code span */
    u8 pad;                 /* and a blank inside them */
    u32 notes;              /* footnotes met so far */
} Out;

static Out *ou;

/* Attributes that make a character more than text. */
#define SPECIAL (EMPH | TXA_NOTE | TXA_FIELD | TXA_RAW)

/* The neighbour of the character at pos (dir -1 or 1) if it will be written
 * next to it with nothing between, else 0. */
static u8 beside(u32 pos, int dir)
{
    u32 other = dir > 0 ? pos + 1 : pos - 1;

    if ((dir < 0 && pos == ou->from) || other >= ou->to ||
        ((tx_attr(ou->t, pos) ^ tx_attr(ou->t, other)) & SPECIAL) != 0)
        return 0;
    return tx_char(ou->t, other);
}

/* Nonzero if a reader would take the character c at pos for a mark. */
static int must_escape(u32 pos, u8 c)
{
    switch (c) {
    case '*':
    case '`':
        return 1;
    case '|':
        return is_row(ou->style);
    case '\\':
        return !wordy(beside(pos, 1));
    case '_':
    case '~':
        return !wordy(beside(pos, -1)) || !wordy(beside(pos, 1));
    }
    return 0;
}

/* Backticks needed around the code that starts at pos. */
static u16 fence_for(u32 pos)
{
    u16 k = 0, most = 0;

    for (; pos < ou->to && (tx_attr(ou->t, pos) & TXA_MONO); pos++) {
        k = (u16)(tx_char(ou->t, pos) == '`' ? k + 1 : 0);
        most = GUS_MAX(most, k);
    }
    return (u16)(most + 1);
}

static void put_ticks(void)
{
    u16 i;

    if (ou->pad && (ou->open & TXA_MONO))
        io_putc(ou->w, ' ');
    for (i = 0; i < ou->ticks; i++)
        io_putc(ou->w, '`');
    if (ou->pad && !(ou->open & TXA_MONO))
        io_putc(ou->w, ' ');
}

/* Order of nesting, outermost first. */
static const u16 nest[4] = { TXA_BOLD, TXA_ITALIC, TXA_STRIKE, TXA_MONO };

/* The part of `a` that is open in both a and b without closing anything
 * that lies inside. */
static u16 shared(u16 a, u16 b)
{
    u16 both = 0;
    int i;

    for (i = 0; i < 4 && !((a ^ b) & nest[i]); i++)
        both |= (u16)(a & nest[i]);
    return both;
}

/* Closes and opens emphasis; the text that follows starts at pos. */
static void set_emph(u16 want, u32 pos)
{
    static const char sign[3][3] = { "**", "*", "~~" };
    u16 keep = shared(ou->open, want);
    int i;

    for (i = 3; i >= 0; i--) {
        if (!(ou->open & nest[i] & ~keep))
            continue;
        if (i == 3)
            put_ticks();
        else
            io_puts(ou->w, sign[i]);
        ou->open &= (u16)~nest[i];
    }
    for (i = 0; i < 4; i++) {
        if (!(want & nest[i] & ~keep))
            continue;
        if (i == 3) {
            ou->ticks = fence_for(pos);
            ou->pad = (u8)(ou->ticks > 1);
            put_ticks();
        } else {
            io_puts(ou->w, sign[i]);
        }
        ou->open |= nest[i];
    }
}

/* Writes [from, to) with one attribute. */
static void put_range(u32 from, u32 to, int escape)
{
    u8 buf[64];
    u16 i, n;
    u8 c;

    for (; from < to; from += n) {
        n = tx_read(ou->t, from, buf, (u16)GUS_MIN(to - from, sizeof buf));
        for (i = 0; i < n; i++) {
            c = buf[i];
            if (escape ? must_escape(from + i, c) :
                c == '|' && is_row(ou->style))
                io_putc(ou->w, '\\');
            io_putc(ou->w, c);
        }
    }
}

/* End of the characters from pos on that have the attribute bit; of a note or
 * field that is its end. */
static u32 end_of(u32 pos, u16 bit)
{
    if (bit != TXA_RAW)
        return GUS_MIN(tx_part_end(ou->t, pos, bit), ou->to);
    while (pos < ou->to && (tx_attr(ou->t, pos) & bit))
        pos++;
    return pos;
}

/* Writes the text [from, to). Emphasis always touches a visible character
 * on its inside, or a reader would not see it: blanks between two pieces of
 * text get only the emphasis both have, and blanks at the ends are left out.
 * begun: something of the paragraph has been written before. */
static void put_inline(u32 from, u32 to, int begun)
{
    u8 buf[64];
    u32 pos = from, end, gap = from;
    u16 attr, emph, between = 0, last = 0, n, i;

    ou->from = from;
    ou->to = to;
    ou->open = 0;
    while (pos < to) {
        n = tx_run(ou->t, pos, buf,
                   (u16)GUS_MIN(to - pos, sizeof buf), &attr);
        if (ou->in_note)
            attr &= (u16)~TXA_NOTE;
        emph = (u16)(attr & EMPH);
        if (attr & (TXA_NOTE | TXA_FIELD | TXA_RAW)) {
            end = end_of(pos, (u16)(attr & TXA_NOTE ? TXA_NOTE :
                                    attr & TXA_FIELD ? TXA_FIELD : TXA_RAW));
            if (attr & (TXA_NOTE | TXA_RAW))
                emph = 0;
        } else {
            for (i = 0; i < n && blank(buf[i]); i++)
                ;
            if (i > 0) {
                between = (u16)(gap == pos ? emph : between & emph);
                pos += i;
                continue;
            }
            while (i < n && !blank(buf[i]))
                i++;
            end = pos + i;
        }
        if (begun && gap < pos) {
            set_emph((u16)(shared(last, between) & shared(between, emph)),
                     gap);
            put_range(gap, pos, 0);
        }
        set_emph(emph, pos);
        if (attr & TXA_NOTE) {
            io_printf(ou->w, "[^%lu]", (unsigned long)++ou->notes);
        } else if (attr & TXA_FIELD) {
            io_putc(ou->w, '{');
            put_range(pos, end, !(emph & TXA_MONO));
            io_putc(ou->w, '}');
        } else {
            put_range(pos, end, !(emph & TXA_MONO) && !(attr & TXA_RAW));
        }
        begun = 1;
        last = emph;
        pos = gap = end;
    }
    set_emph(0, to);
}

/* Writes the backslash a paragraph needs if it begins like something else.
 * Returns how much of its text was written with it. */
static u32 put_guard(u32 pos, u32 end)
{
    u32 i = pos;
    u8 c;
    int alone, guard;

    while (i < end && i - pos < 9 && gus_isdigit(tx_char(ou->t, i)))
        i++;
    if (i == end)
        return 0;
    c = tx_char(ou->t, i);
    alone = i + 1 == end || blank(tx_char(ou->t, i + 1));
    if (i > pos)
        guard = (c == '.' || c == ')') && alone;
    else
        guard = c == '#' || c == '>' || c == '|' ||
                ((c == '-' || c == '+') && alone);
    /* With emphasis it begins with a star, which is no danger. */
    if (!guard || (tx_attr(ou->t, pos) & SPECIAL) ||
        (tx_attr(ou->t, i) & SPECIAL))
        return 0;
    put_range(pos, i, 0);
    io_putc(ou->w, '\\');
    io_putc(ou->w, c);
    return i + 1 - pos;
}

static void skip_blanks(u32 *from, u32 end)
{
    while (*from < end && blank(tx_char(ou->t, *from)))
        (*from)++;
}

/* Writes a table row, and the rule under it if it is a head. */
static void put_row(u32 pos, u32 end)
{
    u32 stop;
    u16 n, cells = 0;

    io_putc(ou->w, '|');
    for (;; pos = stop + 1) {
        for (stop = pos; stop < end && tx_char(ou->t, stop) != '\t'; stop++)
            ;
        io_putc(ou->w, ' ');
        skip_blanks(&pos, stop);
        /* Dashes alone would be taken for the rule. */
        n = (u16)GUS_MIN(stop - pos, PIECE);
        (void)tx_read(ou->t, pos, piece, n);
        if (is_rule(piece, n, 0) && !(tx_attr(ou->t, pos) & SPECIAL))
            io_putc(ou->w, '\\');
        put_inline(pos, stop, 0);
        io_puts(ou->w, " |");
        cells++;
        if (stop == end)
            break;
    }
    if (ou->style != TXS_TH)
        return;
    tx_put_eol(ou->w, ou->crlf);
    io_putc(ou->w, '|');
    for (; cells > 0; cells--)
        io_puts(ou->w, " --- |");
}

/* Backticks needed around the code paragraphs from pos on. */
static u16 block_fence(u32 pos)
{
    u32 end, i;
    u16 k, most = 2;

    while (pos < tx_len(ou->t) &&
           (tx_para_attr(ou->t, pos) & TXP_STYLE) == TXS_CODE) {
        end = tx_para_end(ou->t, pos);
        for (i = pos; i < end && tx_char(ou->t, i) == ' '; i++)
            ;
        for (k = 0; i < end && tx_char(ou->t, i) == '`'; i++)
            k++;
        most = GUS_MAX(most, k);
        pos = end + 1;
    }
    return (u16)(most + 1);
}

static void put_fence(u16 n)
{
    while (n-- > 0)
        io_putc(ou->w, '`');
    tx_put_eol(ou->w, ou->crlf);
}

/* The footnotes, each a paragraph of its own. */
static void put_notes(void)
{
    u32 pos = 0, end, n = 0;
    u16 k, attr;

    ou->in_note = 1;
    ou->style = TXS_P;
    while (pos < tx_len(ou->t) && n < ou->notes) {
        k = tx_run(ou->t, pos, NULL, TX_CHUNK, &attr);
        if (tx_char(ou->t, pos) == '\n' || !(attr & TXA_NOTE) ||
            (tx_para_attr(ou->t, pos) & TXP_STYLE) == TXS_CODE) {
            pos += k;
            continue;
        }
        ou->to = tx_para_end(ou->t, pos);
        end = end_of(pos, TXA_NOTE);
        tx_put_eol(ou->w, ou->crlf);
        io_printf(ou->w, "[^%lu]: ", (unsigned long)++n);
        put_inline(pos, end, 0);
        tx_put_eol(ou->w, ou->crlf);
        pos = end;
    }
}

/* Kinds of blocks: a blank line separates two, except in a list, a table or
 * code. */
#define K_NONE 0
#define K_TEXT 1
#define K_LIST 2
#define K_ROW 3
#define K_CODE 4

static int kind_of(u16 style)
{
    if (style >= TXS_LI && style <= TXS_OL3)
        return K_LIST;
    if (is_row(style))
        return K_ROW;
    return style == TXS_CODE ? K_CODE : K_TEXT;
}

/* Number of the next item on each level of a list. */
static u16 number[3];

/* Writes what comes before a list item's text. */
static void put_marker(int prev)
{
    int ordered = ou->style >= TXS_OL;
    int level = ou->style - (ordered ? TXS_OL : TXS_LI), i;

    /* Four blanks not after another item would mean code. */
    if (level == 2 && prev != K_LIST)
        level = 1;
    for (i = 0; i < level; i++)
        io_puts(ou->w, "  ");
    for (i = level + ordered; i < 3; i++)
        number[i] = 0;
    if (ordered)
        io_printf(ou->w, "%u.", (unsigned)++number[level]);
    else
        io_putc(ou->w, '-');
}

/* Writes the paragraph [pos, end), of which `prev` is the kind before. */
static void put_para(u32 pos, u32 end, int prev)
{
    static const char head[5] = "####";
    u32 done = 0;
    int kind = kind_of(ou->style), level = 0;

    if (kind == K_ROW) {
        put_row(pos, end);
        return;
    }
    skip_blanks(&pos, end);
    if (kind == K_LIST)
        put_marker(prev);
    else if (ou->style == TXS_TITLE)
        level = 1;
    else if (ou->style >= TXS_H1 && ou->style <= TXS_H4)
        level = ou->style - TXS_H1 + 1;
    else if (ou->style == TXS_QUOTE)
        io_putc(ou->w, '>');
    if (level > 0)
        io_puts(ou->w, head + 4 - level);
    if (pos == end)
        return;
    if (kind == K_LIST || level > 0 || ou->style == TXS_QUOTE)
        io_putc(ou->w, ' ');
    if (kind == K_TEXT && level == 0)
        done = put_guard(pos, end);
    put_inline(pos + done, end, done > 0);
}

/* Writes a line of code. A CR at its end would not come back. */
static void put_code(u32 pos, u32 end)
{
    while (end > pos && tx_char(ou->t, end - 1) == '\r')
        end--;
    put_range(pos, end, 0);
}

/* Nonzero if there is something to write in [pos, end). */
static int has_text(u32 pos, u32 end)
{
    skip_blanks(&pos, end);
    return pos < end;
}

static int save(const TxDoc *d, IoWr *w, int crlf)
{
    u32 pos, end;
    u16 fence = 0;
    int kind, prev = K_NONE;

    memset(number, 0, sizeof number);
    ou->t = d->text;
    ou->w = w;
    ou->crlf = crlf;
    io_wr_export(w);
    for (pos = 0; pos < tx_len(ou->t) && io_wr_err(w) == GE_OK;
         pos = end + 1) {
        end = tx_para_end(ou->t, pos);
        ou->style = tx_attr(ou->t, end) & TXP_STYLE;
        kind = kind_of(ou->style);
        /* Markdown has no empty paragraphs. */
        if (kind == K_TEXT && !has_text(pos, end) &&
            !(ou->style >= TXS_H1 && ou->style <= TXS_H4) &&
            ou->style != TXS_TITLE)
            continue;
        if (prev == K_CODE && kind != K_CODE)
            put_fence(fence);
        if (prev != K_NONE && (kind == K_TEXT || kind != prev ||
                               ou->style == TXS_TH))
            tx_put_eol(w, crlf);
        if (kind != K_LIST)
            number[0] = number[1] = number[2] = 0;
        if (kind == K_CODE) {
            if (prev != K_CODE) {
                fence = block_fence(pos);
                put_fence(fence);
            }
            put_code(pos, end);
        } else {
            put_para(pos, end, prev);
        }
        tx_put_eol(w, crlf);
        prev = kind;
    }
    if (prev == K_CODE)
        put_fence(fence);
    put_notes();
    return io_flush(w);
}

int tx_md_save(const TxDoc *d, IoWr *w, int crlf)
{
    struct { Out out; u8 piece[PIECE]; } *m = mem_pcalloc(sizeof *m);
    int rc;

    if (m == NULL)
        return GE_NOMEM;
    ou = &m->out;
    piece = m->piece;
    rc = save(d, w, crlf);
    mem_pfree(m);
    return rc;
}
