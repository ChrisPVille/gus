/* pr_para.c -- paragraphs: pulls them from the source, breaks lines (PR-1)
 * and turns each line into a record in the job's queue.
 *
 * The text of a paragraph, including that of footnotes and field codes, is
 * buffered as it comes, so that a buffer offset plus para_base is the offset
 * the page map reports. A part of a paragraph that fills the buffer (16 KB
 * of text or PR_RUNS_CAP runs) is laid out as if the paragraph ended there.
 *
 * Every paragraph is laid out as one or more cells: a table row has one per
 * column, anything else has a single one. All cells of a row share font size
 * and leading, so line k of a row holds line k of every cell and one queue
 * record. The lines of a row are glued together by PR_F_HARD.
 */
#include "pr_int.h"
#include "guscore.h"
#include <string.h>

#define TAB_STOP PR_PT(36)
#define WORD_MAX 60U            /* 60 * 1042, the widest character */
#define MIN_WIDTH 14400L
#define RULE_W 500L
#define NOTE_SIZE_MAX PR_PT(9)
#define NOTE_SIZE_MIN PR_PT(6)
#define WIDE_FROM PR_PT(14)     /* in double width, where the printer has it */
#define HYPHENS 2               /* lines in turn that may end with one */
#define EPS_W PR_PT(216)        /* frame of a picture that is not there */
#define EPS_H PR_PT(144)
#define PULL 512U               /* bytes and runs pulled in one step */
#define PULL_RUNS 8

/* ---- the grid ---- */

/* Rounds to whole cells in a fixed-pitch job. */
static PrLen snap(const PrJob *j, PrLen v, PrLen cell)
{
    if (!j->fixed)
        return v;
    if (v < 0)
        return -((-v + cell / 2) / cell * cell);
    return (v + cell / 2) / cell * cell;
}

static PrLen snap_x(const PrJob *j, PrLen v)
{
    return snap(j, v, j->cw);
}

/* The least width of a line. */
static PrLen min_width(const PrJob *j)
{
    return j->fixed ? 2 * j->cw : MIN_WIDTH;
}

/* What lines through and under a text go by. */
static PrLen em_of(const PrJob *j, PrLen size)
{
    return j->fixed ? j->ch : size;
}

/* ---- styles ---- */

int pr_run_font(int font, u16 flags)
{
    int face = font < PR_SYMBOL ? font & 3 : 0;

    if (flags & PR_R_BOLD)
        face |= PR_F_BOLD;
    if (flags & PR_R_ITALIC)
        face |= PR_F_ITALIC;
    if (flags & PR_R_MONO)
        return PR_COURIER + face;
    return font < PR_SYMBOL ? (font & ~3) + face : font;
}

/* pr_scale(raw, st->size) with 16-bit factors. */
static PrLen width_of(const PrStyle *st, u16 raw)
{
    u32 v = (u32)raw * st->pt;

    if (st->frac != 0)
        v += (u32)raw * st->frac / 1000;
    return (PrLen)v;
}

static void make_style(const PrJob *j, PrStyle *s, u16 flags, int font,
                       PrLen size)
{
    s->flags = flags;
    s->font = (u8)pr_run_font(font, j->fixed ? (u16)(flags | PR_R_MONO)
                                          : flags);
    s->dy = 0;
    if (!j->fixed && (flags & (PR_R_SUPER | PR_R_SUB))) {
        s->dy = (flags & PR_R_SUPER) ? -(size / 3) : size / 6;
        size = size * 2 / 3;
        size -= size % 100;
    }
    s->size = GUS_MAX(size, 100L);
    s->pt = (u16)(s->size / 1000);
    s->frac = (u16)(s->size % 1000);
    s->space = width_of(s, pr_widths(s->font)[0]);
}

/* Style of a run of the paragraph, or of its footnotes. The last few are
 * remembered; pr_note_line forgets them when it starts and ends. */
static const PrStyle *get_style(PrJob *j, u16 flags)
{
    PrStyle *s;
    u8 i;

    if (!j->noting && (flags & PR_R_NOTE))
        flags = PR_R_SUPER;
    flags &= PR_R_BOLD | PR_R_ITALIC | PR_R_MONO | PR_R_SUPER | PR_R_SUB;
    for (i = 0; i < j->nstyles; i++)
        if (j->style[i].flags == flags)
            return &j->style[i];
    if (j->nstyles < PR_NSTYLES)
        j->nstyles++;
    s = &j->style[j->style_next];
    j->style_next = (u8)((j->style_next + 1) % PR_NSTYLES);
    if (j->noting)
        make_style(j, s, flags, j->note_font, j->note_size);
    else
        make_style(j, s, flags, j->para.font, j->para.size);
    return s;
}

static void forget_styles(PrJob *j)
{
    j->nstyles = j->style_next = 0;
}

/* Where the baseline sits within a line: the font's height centred in the
 * leading. */
static PrLen baseline(const PrJob *j, int font, PrLen size, PrLen leading)
{
    const PrFont *f = &pr_fonts[j->fixed ? PR_COURIER : font];
    PrLen up;

    size = em_of(j, size);
    up = pr_scale(f->ascent, size);

    return (leading - up - pr_scale(f->descent, size)) / 2 + up;
}

/* ---- special pieces ---- */

/* Text of a footnote number. */
static u16 note_text(const PrJob *j, u16 num, char *buf)
{
    return gus_fmt(buf, 12, j->fixed ? "[%u]" : "%u", (unsigned)num);
}

/* Destination N of a field "page:N", or 0. */
static u16 field_ref(const u8 *s, u16 n)
{
    u16 i, v = 0;

    if (n < 6 || n > 9 || memcmp(s, "page:", 5) != 0)
        return 0;
    for (i = 5; i < n && gus_isdigit(s[i]); i++)
        v = (u16)(v * 10 + (s[i] - '0'));
    return i == n ? v : 0;
}

/* What a field is. */
static int field_kind(const u8 *s, u16 n)
{
    if (field_ref(s, n) != 0)
        return PR_P_REF;
    if (n == 4 && memcmp(s, "page", 4) == 0)
        return PR_P_PAGE;
    if (n == 5 && memcmp(s, "pages", 5) == 0)
        return PR_P_PAGES;
    if (n == 4 && memcmp(s, "date", 4) == 0)
        return PR_P_DATE;
    if (n == 5 && memcmp(s, "title", 5) == 0)
        return PR_P_TITLE;
    return PR_P_TEXT;
}

/* The number of the page a destination is on. As long as it is not known, two
 * digits: as wide as most will be. */
static void put_ref(const PrJob *j, u16 ref, char *buf)
{
    const u16 no = pr_dest_page(j, ref);

    if (no != 0)
        gus_utoa(no - 1, buf);
    else
        strcpy(buf, j->quiet ? "00" : "?");
}

/* Text of a piece that is not PR_P_TEXT; buf has 12 bytes. */
static const u8 *piece_text(const PrJob *j, const PrPiece *p,
                            const PrRunRec *runs, char *buf, u16 *len)
{
    const char *s = buf;

    switch (p->kind) {
    case PR_P_NOTE:
        note_text(j, runs[p->run].num, buf);
        break;
    case PR_P_PAGE:
        gus_utoa(pr_page_no(j), buf);
        break;
    case PR_P_PAGES:
        if (j->total_pages != 0)
            gus_utoa(j->total_pages, buf);
        else
            strcpy(buf, "?");
        break;
    case PR_P_REF:
        put_ref(j, runs[p->run].num, buf);
        break;
    case PR_P_DATE:
        s = j->out.page->date;
        break;
    default:
        s = j->out.page->title;
        break;
    }
    *len = (u16)strlen(s);
    return (const u8 *)s;
}

/* ---- line breaking ---- */

/* Width units of the word at s, up to a space, a tab or max characters. A
 * long word comes in pieces of WORD_MAX, so that 16 bits hold the sum. This
 * is the innermost loop of the layout. */
static u16 scan_word(const u16 *w, const u8 *s, u16 max, u16 *len)
{
    const u8 *p = s;
    u16 n = GUS_MIN(max, WORD_MAX);
    u16 sum = 0, c;

    for (; n != 0; n--) {
        c = *p++;
        if (c <= ' ') {
            if (c == ' ' || c == '\t')
                break;
            c = (u16)(pr_low[c & 31] + 32);
        } else if (c > 126) {
            c = (u16)(PR_COL(c) + 32);
        }
        sum = (u16)(sum + w[c - 32]);
    }
    *len = (u16)(GUS_MIN(max, WORD_MAX) - n);
    return sum;
}

/* Number of characters of a word piece that fit in room, and their width. */
static u16 fit_chars(const PrStyle *st, const u8 *s, u16 n, PrLen room,
                     PrLen *width)
{
    const u16 *w = pr_widths(st->font);
    u16 sum = 0, next, k;
    PrLen v;

    *width = 0;
    for (k = 0; k < n; k++) {
        next = (u16)(sum + w[PR_COL(s[k])]);
        v = width_of(st, next);
        if (v > room)
            break;
        sum = next;
        *width = v;
    }
    return k;
}

/* A letter outside ASCII: part of a word, but unknown to the patterns. */
static int is_high_letter(u8 c)
{
    if (c >= 0xC0)
        return c != 0xD7 && c != 0xF7;
    if (c < 32)                 /* of pr_letters() */
        return pr_low[c] != 0;
    return c == 0x8A || c == 0x8C || c == 0x8E || c == 0x9A || c == 0x9C ||
        c == 0x9E || c == 0x9F;
}

static int is_wordly(u8 c)
{
    return gus_isalnum(c) || is_high_letter(c);
}

/* Places in the n characters at s, one word, where a line may end: at[k] of
 * them stay before it. Behind a hyphen that is there, or else, with *sign = 1,
 * by the patterns. */
static int break_places(const u8 *s, u16 n, u8 *at, int *sign)
{
    u16 a, b, i;
    int found = 0;

    *sign = 0;
    for (i = 2; i + 2 < n; i++)
        if (s[i] == '-' && is_wordly(s[i - 1]) &&
            (gus_isalpha(s[i + 1]) || is_high_letter(s[i + 1])))
            at[found++] = (u8)(i + 1);
    if (found > 0)
        return found;
    *sign = 1;
    for (i = 0; i < n; i++)
        if (is_high_letter(s[i]))
            return 0;
    for (a = 0; a < n && !gus_isalpha(s[a]); a++)
        ;
    for (b = a; b < n && gus_isalpha(s[b]); b++)
        ;
    for (i = b; i < n; i++)
        if (gus_isalnum(s[i]))  /* no plain word */
            return 0;
    found = pr_hyph_word(s + a, (u16)(b - a), at);
    for (i = 0; i < (u16)found; i++)
        at[i] = (u8)(at[i] + a);
    return found;
}

/* Tries to put a part of the word that is piece p, up to more room, on the
 * line. end is where the text ends. */
static int hyphenate(PrJob *j, PrPiece *p, const u8 *text, u16 end,
                     const PrStyle *st, PrLen avail)
{
    const PrLen room = avail - p->x;
    const u8 *s = text + p->off;
    PrLen least = GUS_MIN(st->size * 3 / 2, avail / 20), w;
    u16 len;
    int i, sign;

    if (room < least || j->hyphened >= HYPHENS || p->len < 5 ||
        (p->off + p->len < end && is_wordly(s[p->len])))
        return 0;
    if (!j->hy_open)
        j->hy_open = (u8)(pr_hyph_open() == GE_OK ? 1 : 2);
    if (j->hy_open != 1)
        return 0;
    for (i = break_places(s, p->len, j->hy_at, &sign) - 1; i >= 0; i--) {
        len = j->hy_at[i];
        w = pr_page_text_width(j->first, st->font, st->size, s, len);
        if (sign)
            w += width_of(st, pr_char_width(st->font, '-'));
        if (w > room)
            continue;
        p->len = len;
        p->w = w;
        p->hyphen = (u8)sign;
        return 1;
    }
    return 0;
}

/* Ends a line whose piece n does not fit: before the last piece that
 * follows a space or tab, or else within or before piece n. Sets *c to the
 * start of the next line and returns the number of pieces on this one. */
static u16 cut_line(PrJob *j, PrCur *c, u16 n, const u8 *text, u16 end,
                    const PrRunRec *runs, PrLen avail)
{
    PrPiece *p = &j->piece[n];
    const PrStyle *st;
    PrLen w;
    u16 i, k;

    if (j->hyphens && p->kind == PR_P_TEXT && n < PR_MAX_PIECES &&
        (n == 0 || p->spaces > 0 || p->tab)) {
        st = get_style(j, runs[p->run].flags);
        if (hyphenate(j, p, text, end, st, avail)) {
            j->hyphened++;
            c->run = p->run;
            c->off = (u16)(p->off + p->len);
            return (u16)(n + 1);
        }
    }
    j->hyphened = 0;
    for (i = n; i > 0; i--)
        if (j->piece[i].spaces > 0 || j->piece[i].tab)
            break;
    if (i == 0 && p->kind == PR_P_TEXT && n < PR_MAX_PIECES) {
        st = get_style(j, runs[p->run].flags);
        k = fit_chars(st, text + p->off, p->len, avail - p->x, &w);
        if (k == 0 && n == 0) {
            k = 1;
            w = width_of(st, pr_char_width(st->font, text[p->off]));
        }
        if (k > 0) {
            p->len = k;
            p->w = w;
            c->run = p->run;
            c->off = (u16)(p->off + k);
            return (u16)(n + 1);
        }
    }
    if (i == 0)
        i = n;
    c->run = j->piece[i].run;
    c->off = j->piece[i].off;
    return i;
}

/* Skips spaces and tabs before a word. */
static u16 skip_blanks(const PrJob *j, const PrStyle *st, const u8 *text,
                       u16 off, u16 end, PrLen origin, PrPiece *p, PrLen *x)
{
    PrLen stop, at;

    for (; off < end; off++) {
        if (text[off] == ' ' || (text[off] == '\t' &&
                                 j->para.kind == PR_PARA_ROW)) {
            p->spaces++;
            *x += st->space;
        } else if (text[off] == '\t') {
            stop = snap_x(j, TAB_STOP);
            at = origin + *x;
            at = at < 0 ? -(-at / stop) * stop : at / stop * stop;
            if (at <= origin + *x)
                at += stop;
            *x = at - origin;
            p->tab = 1;
            p->spaces = 0;
        } else {
            break;
        }
    }
    return off;
}

/* Breaks off one line of at most avail from *c into j->piece. origin is the
 * position of the line from the paragraph's left edge, for tabs. Returns 1
 * if the text up to end is used up. */
static int break_line(PrJob *j, PrCur *c, u16 end, PrLen origin, PrLen avail,
                      const u8 *text, const PrRunRec *runs)
{
    const PrStyle *st = NULL;
    const u8 *s;
    PrPiece *p = j->piece;
    PrLen x = 0;
    u16 n = 0, ri = c->run, off = c->off, rend = 0, len, flags = 0, raw;
    char buf[12];

    p->spaces = 0;
    p->tab = p->hyphen = 0;
    while (off < end) {
        if (off >= rend) {              /* a new run */
            while (off >= runs[ri + 1].off)
                ri++;
            rend = GUS_MIN(runs[ri + 1].off, end);
            flags = runs[ri].flags;
            st = get_style(j, flags);
        }
        p->kind = PR_P_TEXT;
        if ((flags & PR_R_NOTE) && !j->noting)
            p->kind = PR_P_NOTE;
        else if ((flags & PR_R_FIELD) && off == runs[ri].off)
            p->kind = (u8)field_kind(text + off, (u16)(rend - off));
        if (p->kind == PR_P_TEXT) {
            off = skip_blanks(j, st, text, off, rend, origin, p, &x);
            if (off >= rend)
                continue;
            raw = scan_word(pr_widths(st->font), text + off,
                            (u16)(rend - off), &p->len);
            if (j->kern)
                raw = (u16)((i16)raw +
                            pr_kern_sum(st->font, text + off, p->len));
            p->w = width_of(st, raw);
        } else {
            p->run = ri;
            s = piece_text(j, p, runs, buf, &len);
            p->w = pr_text_width(st->font, st->size, s, len);
            p->len = (u16)(rend - off);
        }
        p->run = ri;
        p->off = off;
        p->x = x;
        if (n == PR_MAX_PIECES ||
            (x + p->w > avail && (n > 0 || p->kind == PR_P_TEXT))) {
            j->npieces = cut_line(j, c, n, text, end, runs, avail);
            return 0;
        }
        x += p->w;
        off = (u16)(off + p->len);
        if (p->kind == PR_P_NOTE)       /* all runs of the note */
            while (off < end && (runs[ri + 1].flags & PR_R_NOTE)) {
                ri++;
                rend = off = GUS_MIN(runs[ri + 1].off, end);
            }
        n++;
        p++;
        p->spaces = 0;
        p->tab = p->hyphen = 0;
    }
    j->npieces = n;
    c->run = ri;
    c->off = end;
    return 1;
}

/* ---- records ---- */

/* While a record is open the queue stays locked at j->qp. */

/* Starts a record at the tail of the queue. */
static int open_rec(PrJob *j)
{
    int err = pr_buf_room(j, &j->q, sizeof(PrRec));

    j->rec_at = j->q.tail;
    j->op_size = 0;
    j->qp = (u8 *)mem_lock(j->q.h);
    if (err == GE_OK)
        j->q.tail = (u16)(j->q.tail + sizeof(PrRec));
    return err;
}

/* Completes the open record. */
static void close_rec(PrJob *j, PrRec *r)
{
    r->size = (u16)(j->q.tail - j->rec_at);
    memcpy(j->qp + j->rec_at, r, sizeof *r);
    mem_unlock(j->q.h);
}

/* Takes the open record back. */
static void drop_rec(PrJob *j)
{
    mem_unlock(j->q.h);
    j->q.tail = j->rec_at;
}

/* Makes room for an operation of n bytes when the queue has to grow. */
static int more_room(PrJob *j, u16 n)
{
    int err;

    mem_unlock(j->q.h);
    err = pr_buf_room(j, &j->q, n);
    j->qp = (u8 *)mem_lock(j->q.h);
    return err;
}

/* Adds a text to the open record, or with kind PR_OP_PAGE (n = 0) the page
 * number. Nothing is stored when the pass has no output. */
static int add_text(PrJob *j, int kind, PrLen x, PrLen y, int font,
                    PrLen size, const u8 *s, u16 n)
{
    const int same = kind == PR_OP_TEXT && size == j->op_size &&
        y == j->op_y && font == j->op_font;
    u16 head = same ? PR_OP_WORD_SIZE : PR_OP_TEXT_SIZE;
    u16 bytes = (u16)(head + PR_PAD4(n));
    PrOp *op;
    u8 *d;

    if (j->quiet)
        return GE_OK;
    if (j->q.size - j->q.tail < bytes && more_room(j, bytes) != GE_OK)
        return GE_TOOBIG;
    op = (PrOp *)(void *)(j->qp + j->q.tail);
    j->q.tail = (u16)(j->q.tail + bytes);
    op->kind = (u8)(same ? PR_OP_WORD : kind);
    op->font = (u8)font;
    op->len = n;
    op->x = x;
    if (!same) {
        op->y = y;
        op->size = size;
    }
    if (kind == PR_OP_TEXT) {
        j->op_size = size;
        j->op_y = y;
        j->op_font = (u8)font;
    }
    for (d = (u8 *)op + head; n > 0; n--)
        *d++ = *s++;
    return GE_OK;
}

/* Adds a text whose spaces are wider by `each`. */
static int add_spread(PrJob *j, PrLen x, PrLen y, const PrStyle *st,
                      const u8 *s, u16 n, PrLen each)
{
    const u16 bytes = (u16)(PR_OP_RULE_SIZE + PR_PAD4(n));
    PrOp *op;

    if (j->q.size - j->q.tail < bytes && more_room(j, bytes) != GE_OK)
        return GE_TOOBIG;
    op = (PrOp *)(void *)(j->qp + j->q.tail);
    j->q.tail = (u16)(j->q.tail + bytes);
    op->kind = PR_OP_SPREAD;
    op->font = st->font;
    op->len = n;
    op->x = x;
    op->y = y;
    op->size = st->size;
    op->x1 = each;
    op->y1 = 0;
    memcpy((u8 *)op + PR_OP_RULE_SIZE, s, n);
    return GE_OK;
}

static int add_rule(PrJob *j, int kind, PrLen x0, PrLen y0, PrLen x1,
                    PrLen y1, PrLen w)
{
    PrOp *op;

    if (j->quiet)
        return GE_OK;
    if (j->q.size - j->q.tail < (int)PR_OP_RULE_SIZE &&
        more_room(j, PR_OP_RULE_SIZE) != GE_OK)
        return GE_TOOBIG;
    op = (PrOp *)(void *)(j->qp + j->q.tail);
    j->q.tail = (u16)(j->q.tail + PR_OP_RULE_SIZE);
    op->kind = (u8)kind;
    op->font = 0;
    op->len = 0;
    op->x = x0;
    op->y = y0;
    op->x1 = x1;
    op->y1 = y1;
    op->size = w;
    return GE_OK;
}

/* Underline and strike-out of a piece from x0 to x1. */
static int add_lines(PrJob *j, u16 flags, const PrStyle *st, PrLen x0,
                     PrLen x1, PrLen y)
{
    const PrLen em = em_of(j, st->size);
    int err = GE_OK;

    if (flags & PR_R_UNDER)
        err = add_rule(j, PR_OP_RULE, x0, y + em / 10, x1, y + em / 10,
                       em / 20);
    if (err == GE_OK && (flags & PR_R_STRIKE))
        err = add_rule(j, PR_OP_RULE, x0, y - em / 4, x1, y - em / 4,
                       em / 20);
    return err;
}

/* How a line is spread over its width. */
typedef struct Fill {
    PrLen shift;                /* of the whole line */
    PrLen unit;                 /* smallest step */
    PrLen each;                 /* added to every space */
    u16 more;                   /* spaces that get one unit more ... */
    u16 skip;                   /* ... after this many that do not */
    u16 first;                  /* piece from which spaces count */
    u8 justify;
} Fill;

static void plan_fill(PrJob *j, Fill *f, PrLen avail, int align)
{
    const PrPiece *p = &j->piece[j->npieces - 1];
    PrLen extra = avail - (p->x + p->w), units;
    u16 i, gaps = 0;

    memset(f, 0, sizeof *f);
    f->unit = j->fixed ? j->cw : 1;
    if (extra <= 0 || align == PR_ALIGN_LEFT)
        return;
    if (align == PR_ALIGN_RIGHT) {
        f->shift = extra;
    } else if (align == PR_ALIGN_CENTER) {
        f->shift = extra / 2 / f->unit * f->unit;
    } else {
        for (i = (u16)(j->npieces - 1); i > 0 && !j->piece[i].tab; i--)
            gaps = (u16)(gaps + j->piece[i].spaces);
        if (gaps == 0)
            return;
        f->first = (u16)(i + 1);
        units = extra / f->unit;
        f->each = units / gaps;
        f->more = (u16)(units - f->each * gaps);
        f->each *= f->unit;
        if (j->line_no & 1)     /* whole blanks: left and right in turn */
            f->skip = (u16)(gaps - f->more);
        f->justify = 1;
    }
}

/* Space added before piece i by justification. */
static PrLen fill_before(Fill *f, const PrPiece *p, u16 i)
{
    PrLen v = 0;
    u16 k;

    if (!f->justify || i < f->first)
        return 0;
    for (k = 0; k < p->spaces; k++) {
        v += f->each;
        if (f->skip > 0) {
            f->skip--;
        } else if (f->more > 0) {
            v += f->unit;
            f->more--;
        }
    }
    return v;
}

/* Joins the pieces after p that belong to one string with it: words of the
 * same run without extra space between them. Returns the last one. */
static const PrPiece *join(const PrPiece *p, const PrPiece *end)
{
    u16 run = p->run;

    if (p->kind != PR_P_TEXT)
        return p;
    while (++p < end && p->run == run && p->kind == PR_P_TEXT && !p->tab)
        ;
    return p - 1;
}

/* The rectangle of a link on a line, as it grows from string to string. */
typedef struct Area {
    PrLen x0, x1;
    u16 link;
} Area;

/* The next string has this link and runs from x0 to x1; with link 0 that is
 * the end of the one before. */
static int add_link(PrJob *j, Area *a, u16 link, PrLen x0, PrLen x1, PrLen y,
                    PrLen size)
{
    int err = GE_OK;

    if (link == a->link) {
        a->x1 = x1;
        return GE_OK;
    }
    if (a->link != 0)
        err = add_rule(j, PR_OP_LINK, a->x0, y - size * 3 / 4, a->x1,
                       y + size / 4, a->link);
    a->link = link;
    a->x0 = x0;
    a->x1 = x1;
    return err;
}

/* Writes the pieces of a line at x with baseline y. */
static int put_line(PrJob *j, PrLen x, PrLen y, PrLen avail, int align,
                    const u8 *text, const PrRunRec *runs)
{
    Fill f;
    const PrStyle *st = NULL;
    const PrPiece *p = j->piece, *q;    /* first and last of a string */
    const PrPiece *end = p + j->npieces;
    const u8 *s;
    PrLen at, x1;
    u16 len, flags = 0, run = 0, i;
    u8 lines = 0;
    char buf[12];
    int err = GE_OK;
    Area a;

    if (p == end || j->quiet)
        return GE_OK;
    a.link = 0;
    plan_fill(j, &f, avail, align);
    x += f.shift;               /* and what justification has added */
    at = x + p->x;
    for (; p < end && err == GE_OK; p = q + 1) {
        q = f.justify && (!j->spread || p - j->piece + 1 < f.first)
            ? p : join(p, end);
        if (st == NULL || p->run != run) {
            run = p->run;
            flags = runs[run].flags;
            st = get_style(j, flags);
            lines = (flags & (PR_R_UNDER | PR_R_STRIKE)) != 0 &&
                p->kind != PR_P_NOTE;
            if (flags & PR_R_BAR)
                j->bar = 1;
        }
        if (p->kind == PR_P_TEXT) {
            s = text + p->off;
            len = (u16)(q->off + q->len - p->off);
        } else {
            s = piece_text(j, p, runs, buf, &len);
        }
        for (i = 1; f.justify && p + i <= q; i++)
            x += fill_before(&f, p + i, (u16)(p + i - j->piece));
        if (f.justify && q > p)
            err = add_spread(j, at, y + st->dy, st, s, len, f.each);
        else if (p->kind == PR_P_PAGE)  /* known when it is output */
            err = add_text(j, PR_OP_PAGE, at, y + st->dy, st->font,
                           st->size, NULL, 0);
        else
            err = add_text(j, PR_OP_TEXT, at, y + st->dy, st->font,
                           st->size, s, len);
        x1 = x + q->x + q->w;
        if (q->hyphen && err == GE_OK)
            err = add_text(j, PR_OP_TEXT,
                           x1 - width_of(st, pr_char_width(st->font, '-')),
                           y + st->dy, st->font, st->size, (const u8 *)"-",
                           1);
        if (j->marks && err == GE_OK)
            err = add_link(j, &a, runs[run].link, at, x1, y, st->size);
        if (q + 1 < end) {
            if (f.justify && q[1].spaces > 0)
                x += fill_before(&f, q + 1, (u16)(q + 1 - j->piece));
            /* Lines run on through the space to the next word. */
            if (lines && !q[1].tab && q[1].kind != PR_P_NOTE &&
                !((flags ^ runs[q[1].run].flags) &
                  (PR_R_UNDER | PR_R_STRIKE)))
                x1 = x + q[1].x;
        }
        if (lines && err == GE_OK)
            err = add_lines(j, flags, st, at, x1, y + st->dy);
        if (q + 1 < end)
            at = x + q[1].x;
    }
    if (a.link != 0 && err == GE_OK)
        err = add_link(j, &a, 0, 0, 0, y, st->size);
    return err;
}

/* ---- pulling a paragraph ---- */

/* Starts a run at the end of the text, unless it only continues the one
 * before it. */
static int store_run(PrJob *j, const PrRun *r)
{
    const u16 flags = r->flags;
    PrRunRec *d;
    int err;

    err = pr_grow(&j->runs, &j->runs_size, (u16)(j->nruns + 2), PR_RUNS_CAP,
                  sizeof(PrRunRec));
    if (err != GE_OK)
        return err;
    d = (PrRunRec *)mem_lock(j->runs) + j->nruns;
    if (j->nruns == 0 || d[-1].flags != flags || d[-1].link != r->link ||
        (flags & PR_R_FIELD)) {
        d->off = j->text_len;
        d->flags = flags;
        d->num = (flags & PR_R_FIELD) ? field_ref(r->text, r->len) : 0;
        d->link = r->link;
        if (flags & PR_R_NOTE) {
            j->has_notes = 1;
            if (j->nruns == 0 || !(d[-1].flags & PR_R_NOTE))
                j->note_no++;
            d->num = j->note_no;
        }
        j->nruns++;
    }
    mem_unlock(j->runs);
    return GE_OK;
}

static int store_text(PrJob *j, const PrRun *r)
{
    u8 *text;
    int err = pr_grow(&j->text, &j->text_size, (u16)(j->text_len + r->len),
                      PR_TEXT_CAP, 1);

    if (err != GE_OK)
        return err;
    text = (u8 *)mem_lock(j->text);
    memcpy(text + j->text_len, r->text, r->len);
    mem_unlock(j->text);
    j->text_len = (u16)(j->text_len + r->len);
    return GE_OK;
}

/* Reads some runs. GE_OK when the paragraph has ended or the buffer is full,
 * GE_BUSY if there are more. */
static int pull_runs(PrJob *j)
{
    PrRun r;
    PrRunRec *end;
    u16 most = (u16)(j->text_len + PULL);
    int err, n = PULL_RUNS;

    for (;;) {
        if (j->text_len >= most || n-- == 0)
            return GE_BUSY;
        if (j->text_len > PR_TEXT_CAP - PR_RUN_MAX ||
            j->nruns >= PR_RUNS_CAP - 2) {
            j->split = 1;
            break;
        }
        r.link = 0;
        err = j->src.next_run(j->src.ctx, &r);
        if (err == GE_EOF)
            break;
        if (err != GE_OK)
            return err;
        if (r.len > PR_RUN_MAX)
            return GE_RANGE;
        if (r.len == 0)
            continue;
        err = store_run(j, &r);
        if (err == GE_OK)
            err = store_text(j, &r);
        if (err != GE_OK)
            return err;
    }
    end = (PrRunRec *)mem_lock(j->runs) + j->nruns;
    end->off = j->text_len;
    end->flags = 0;
    end->num = 0;
    end->link = 0;
    mem_unlock(j->runs);
    return GE_OK;
}

/* ---- starting a paragraph ---- */

static void set_cell(PrCell *c, u16 run, u16 from, u16 end)
{
    c->cur.run = run;
    c->cur.off = from;
    c->end = end;
    c->done = 0;
}

/* Finds the cells of a row in its text. Tabs beyond the last column stay in
 * the last cell, where they count as spaces. */
static void split_cells(PrJob *j)
{
    const u8 *text = (const u8 *)mem_lock(j->text);
    const PrRunRec *runs = (const PrRunRec *)mem_lock(j->runs);
    u16 i, off, start = 0, srun = 0;
    u8 c = 0;

    for (i = 0; i < j->nruns; i++) {
        if (runs[i].flags & PR_R_NOTE)
            continue;
        for (off = runs[i].off; off < runs[i + 1].off; off++) {
            if (text[off] != '\t' || c + 1 >= j->ncells)
                continue;
            set_cell(&j->cell[c++], srun, start, off);
            start = (u16)(off + 1);
            srun = i;
        }
    }
    set_cell(&j->cell[c++], srun, start, j->text_len);
    while (c < j->ncells)
        set_cell(&j->cell[c++], srun, j->text_len, j->text_len);
    mem_unlock(j->runs);
    mem_unlock(j->text);
}

/* Column positions of a row: given widths, the rest shared by the columns
 * without one in the parts they ask for; shrunk in proportion if they are too
 * wide. */
static void place_columns(PrJob *j)
{
    const PrPara *p = &j->para;
    PrLen avail = j->right - j->left - p->indent_left - p->indent_right;
    PrLen sum = 0, share = 0, w, x;
    PrLen lpad = 0, rpad = PR_CELL_PAD * 2;
    u16 open = 0;
    u8 i;

    avail = GUS_MAX(avail, min_width(j));
    for (i = 0; i < j->ncells; i++) {
        if (p->col_width[i] > 0)
            sum += p->col_width[i];
        else
            open = (u16)(open + GUS_MAX(p->col_part[i], 1));
    }
    if (open > 0) {
        share = (avail - sum) / open;
        share = GUS_MAX(share, TAB_STOP);
        sum += share * open;
    }
    if (p->rules & 12)
        lpad = rpad = PR_CELL_PAD;
    if (j->fixed) {             /* a rule takes the first column */
        lpad = (p->rules & 12) ? j->cw : 0;
        rpad = (p->rules & 12) ? 0 : j->cw;
    }
    x = j->left + p->indent_left;
    sum = GUS_MAX(sum, avail) / 1000;
    for (i = 0; i < j->ncells; i++) {
        w = p->col_width[i] > 0 ? p->col_width[i]
            : share * GUS_MAX(p->col_part[i], 1);
        if (sum > avail / 1000)
            w = (w / 1000) * (avail / 1000) / sum * 1000;
        w = GUS_MAX(snap_x(j, w), min_width(j));
        j->edge[i] = x;
        j->cell[i].x = x + lpad;
        j->cell[i].w = GUS_MAX(w - lpad - rpad, PR_PT(4));
        x += w;
    }
    j->edge[i] = x;
}

/* Rounds the measures of the paragraph to the grid. */
static void snap_para(PrJob *j)
{
    PrPara *p = &j->para;

    p->size = j->cw / 6 * (j->wide ? 20 : 10);
    p->leading = j->ch;
    p->indent_left = snap_x(j, p->indent_left);
    p->indent_right = snap_x(j, p->indent_right);
    p->indent_first = snap_x(j, p->indent_first);
    if (p->kind == PR_PARA_ROW)
        p->space_before = p->space_after = 0;
    p->space_before = snap(j, p->space_before, j->ch);
    p->space_after = snap(j, p->space_after, j->ch);
}

static void check_para(PrPara *p)
{
    if (p->font >= PR_NFONTS)
        p->font = PR_TIMES;
    if (p->size < PR_PT(1))
        p->size = PR_PT(1);
    if (p->leading < PR_PT(1))
        p->leading = p->size;
    if (p->space_before < 0)
        p->space_before = 0;
    if (p->space_after < 0)
        p->space_after = 0;
    p->marker[sizeof p->marker - 1] = 0;
}

/* Remembers a picture and finds its size. */
static void take_picture(PrJob *j)
{
    PrPara *p = &j->para;
    PrLen w = p->width, h = p->height, bw = EPS_W, bh = EPS_H;
    const PrLen most_w = GUS_MAX(j->right - j->left - p->indent_left -
                                 p->indent_right, MIN_WIDTH);
    const PrLen most_h = j->bottom - j->top;
    PrEps *e = &j->pic.at.box;

    memset(e, 0, sizeof *e);
    gus_strlcpy(j->pic.path, p->eps != NULL ? p->eps : "",
                sizeof j->pic.path);
    if (pr_eps_info(j->pic.path, e) == GE_OK) {
        bw = e->x1 - e->x0;
        bh = e->y1 - e->y0;
    }
    if (w <= 0 && h <= 0) {
        w = bw;
        h = bh;
    } else if (h <= 0) {
        h = pr_ratio(w, bh, bw);
    } else if (w <= 0) {
        w = pr_ratio(h, bw, bh);
    }
    if (w > most_w) {
        h = pr_ratio(h, most_w, w);
        w = most_w;
    }
    if (h > most_h) {
        w = pr_ratio(w, most_h, h);
        h = most_h;
    }
    p->width = GUS_MAX(w, PR_PT(1));
    p->height = GUS_MAX(h, PR_PT(1));
}

int pr_para_next(PrJob *j)
{
    PrPara *p = &j->para;
    int err = GE_OK;

    if (j->split) {             /* the rest of a long paragraph */
        j->para_base += j->text_len;
        p->space_before = p->indent_first = 0;
        p->marker[0] = 0;
        p->break_before = 0;
        j->after = 0;
    } else {
        memset(p, 0, sizeof *p);
        err = j->src.next_para(j->src.ctx, p);
        if (err != GE_OK)
            return err;
        j->para_no++;
        j->para_base = 0;
        check_para(p);
        /* The path and the section are good until the next call. */
        if (p->kind == PR_PARA_EPS)
            take_picture(j);
        else if (p->kind == PR_PARA_SECTION)
            err = pr_section_take(j, p->section);
        if (err != GE_OK)
            return err;
        j->wide = j->fixed == 2 && p->size >= WIDE_FROM;
        if (j->fixed)
            snap_para(j);
    }
    j->line_no = 0;
    j->hyphened = 0;
    j->active = 1;
    if (p->kind != PR_PARA_TEXT && p->kind != PR_PARA_ROW) {
        j->text_len = j->nruns = 0;
        j->split = j->has_notes = 0;
        j->ncells = 0;
        return GE_OK;
    }
    j->hyphens = (j->type & PR_TYPE_HYPHEN) &&
        (p->hyphen == PR_HYPHEN_ON ||
         (p->hyphen == PR_HYPHEN_AUTO && p->align == PR_ALIGN_JUSTIFY));
    j->text_len = j->nruns = 0;
    j->split = j->has_notes = 0;
    j->pulling = 1;
    return GE_OK;
}

int pr_para_pull(PrJob *j)
{
    const PrPara *p = &j->para;
    int err = pull_runs(j);

    if (err != GE_OK)
        return err == GE_BUSY ? GE_OK : err;
    j->pulling = 0;
    if (j->out.drv == &pr_drv_pdf) {
        pr_letters(&j->out, (u8 *)mem_lock(j->text), j->text_len);
        mem_unlock(j->text);
    }
    forget_styles(j);
    j->base = baseline(j, p->font, p->size, p->leading);
    if (p->kind == PR_PARA_ROW) {
        j->ncells = (u8)GUS_MAX(1, GUS_MIN(p->ncols, PR_MAX_COLS));
        split_cells(j);
        place_columns(j);
    } else {
        j->ncells = 1;
        set_cell(&j->cell[0], 0, 0, j->text_len);
    }
    return GE_OK;
}

/* ---- lines ---- */

/* Sets the place of the next line of a text paragraph, and puts the list
 * marker before its first line. */
static int place_line(PrJob *j)
{
    const PrPara *p = &j->para;
    PrCell *c = &j->cell[0];
    const PrStyle *st;
    PrLen x = j->left + p->indent_left, mx, room;
    u16 n;
    int err = GE_OK;

    if (j->line_no == 0) {
        mx = GUS_MAX(x + p->indent_first, 0L);
        n = (u16)strlen(p->marker);
        if (n > 0) {
            st = get_style(j, 0);
            err = add_text(j, PR_OP_TEXT, mx, j->base, st->font, st->size,
                           (const u8 *)p->marker, n);
            room = mx + st->space +
                pr_text_width(st->font, st->size, (const u8 *)p->marker, n);
            x = GUS_MAX(x, room);
        } else {
            x = mx;
        }
    }
    c->x = x;
    c->w = GUS_MAX(j->right - p->indent_right - x, min_width(j));
    return err;
}

/* Lays out the next line of every cell. *first is the offset of the first
 * character on it, *last tells whether the paragraph ends with it. */
static int fill_cells(PrJob *j, PrLen base, u16 *first, u8 *last)
{
    const u8 *text = (const u8 *)mem_lock(j->text);
    const PrRunRec *runs = (const PrRunRec *)mem_lock(j->runs);
    const PrPara *p = &j->para;
    PrCell *c;
    PrLen origin;
    int err = GE_OK;
    u8 i, align, found = 0;

    *first = j->cell[0].cur.off;
    *last = 1;
    for (i = 0; i < j->ncells && err == GE_OK; i++) {
        c = &j->cell[i];
        c->from = c->cur.off;
        if (c->done)
            continue;
        origin = p->kind == PR_PARA_ROW ? 0
            : c->x - j->left - p->indent_left;
        c->done = (u8)break_line(j, &c->cur, c->end, origin, c->w, text,
                                 runs);
        if (!c->done)
            *last = 0;
        if (j->npieces > 0 && !found) {
            found = 1;
            *first = j->piece[0].off;
        }
        align = p->align;
        if (p->kind == PR_PARA_ROW && p->cell_align[i] != 0)
            align = (u8)(p->cell_align[i] - 1);
        if (align == PR_ALIGN_JUSTIFY && c->done)
            align = PR_ALIGN_LEFT;
        err = put_line(j, c->x, base, c->w, align, text, runs);
    }
    mem_unlock(j->runs);
    mem_unlock(j->text);
    return err;
}

static PrLen rule_width(const PrJob *j)
{
    return j->para.rule_w > 0 ? j->para.rule_w : RULE_W;
}

/* Adds the rule above a row. */
static int rule_above(PrJob *j, PrRec *r)
{
    r->up = j->fixed ? j->ch : 0;
    return add_rule(j, PR_OP_UP, j->edge[0], -r->up / 2, j->edge[j->ncells],
                    -r->up / 2, rule_width(j));
}

/* Adds the rules beside and below line r of a row. */
static int row_rules(PrJob *j, PrRec *r, PrLen text_h, u8 last)
{
    u8 rules = j->para.rules;
    PrLen x0 = j->edge[0], x1 = j->edge[j->ncells];
    int err = GE_OK;
    u8 i;

    for (i = 0; i <= j->ncells && err == GE_OK; i++)
        if ((rules & 4) || ((rules & 8) && (i == 0 || i == j->ncells)))
            err = add_rule(j, PR_OP_RULE, j->edge[i], 0, j->edge[i], text_h,
                           rule_width(j));
    if ((rules & 2) && last && err == GE_OK) {
        r->flags |= PR_F_DOWN;
        r->height = text_h + (j->fixed ? j->ch : 0);
        err = add_rule(j, PR_OP_RULE, x0, (text_h + r->height) / 2, x1,
                       (text_h + r->height) / 2, rule_width(j));
    }
    return err;
}

/* The change bar beside a line, as far from the text as a quarter of an inch
 * or half the margin or the space between columns. */
static int change_bar(PrJob *j, PrLen text_h)
{
    const PrLen x = j->left - j->bar_off;

    j->bar = 0;
    return add_rule(j, PR_OP_RULE, snap_x(j, x), 0, snap_x(j, x), text_h,
                    PR_BAR_W);
}

/* Flags for page breaking of the line just laid out.
 *
 * With widow_ctl the second and the last line of a paragraph stay with the
 * line before them. So a break leaves at least two lines on either side, and
 * a paragraph of two or three lines is never broken. PR_WIDOW_TOP and _FOOT
 * are one half of that. */
static u8 glue(const PrJob *j, u8 last)
{
    const PrPara *p = &j->para;
    u8 f = 0;

    if (j->line_no == 0) {
        if (p->break_before)
            return p->break_before == PR_BREAK_COLUMN ? PR_F_COLUMN
                                                      : PR_F_FORCE;
        return j->keep_prev ? PR_F_KEEP : 0;
    }
    if ((p->kind == PR_PARA_ROW && (!p->row_split || p->header_row)) ||
        (j->line_no == 1 &&
         (p->widow_ctl & (PR_WIDOW_ALL | PR_WIDOW_FOOT))) ||
        (last && (p->widow_ctl & (PR_WIDOW_ALL | PR_WIDOW_TOP))))
        f |= PR_F_HARD;
    if (p->keep_next || p->header_row || p->keep_lines)
        f |= PR_F_KEEP;
    return f;
}

/* The record of a drawing: a line as high as it is. */
static int build_draw(PrJob *j, PrRec *r)
{
    const PrPara *p = &j->para;
    PrDrawOp d;

    memset(&d, 0, sizeof d);
    d.fn = p->draw;
    d.ctx = p->draw_ctx;
    d.arg = p->draw_arg;
    d.w = GUS_MAX(j->right - j->left - p->indent_left - p->indent_right,
                  min_width(j));
    d.h = GUS_MIN(GUS_MAX(p->height, p->leading), j->bottom - j->top);
    if (j->fixed)
        d.h = d.h / j->ch * j->ch;
    r->off = 0;
    r->flags = glue(j, 1);
    r->height = d.h;
    r->gap = j->after + p->space_before;
    return add_text(j, PR_OP_DRAW, j->left + p->indent_left, 0, 0, 0,
                    (const u8 *)&d, sizeof d);
}

/* The record of a picture. */
static int build_picture(PrJob *j, PrRec *r)
{
    const PrPara *p = &j->para;
    const PrLen left = j->left + p->indent_left;
    const PrLen spare = j->right - p->indent_right - left - p->width;
    PrEpsAt *at = &j->pic.at;

    at->w = p->width;
    at->h = p->height;
    at->x = left;
    at->y = 0;
    if (spare > 0 && p->align == PR_ALIGN_CENTER)
        at->x += spare / 2;
    else if (spare > 0 && p->align == PR_ALIGN_RIGHT)
        at->x += spare;
    if (j->fixed) {
        at->x = snap_x(j, at->x);
        at->w = GUS_MAX(at->w / j->cw * j->cw, min_width(j));
        at->h = GUS_MAX((at->h + j->ch - 1) / j->ch * j->ch, j->ch);
        at->h = GUS_MIN(at->h, j->bottom - j->top);
    }
    r->off = 0;
    r->flags = glue(j, 1);
    r->height = at->h;
    r->gap = j->after + p->space_before;
    return add_text(j, PR_OP_EPS, at->x, 0, 0, 0, (const u8 *)&j->pic,
                    (u16)(sizeof *at + strlen(j->pic.path) + 1));
}

/* The paragraph's text for the outline, without footnotes and fields. */
static int add_heading(PrJob *j)
{
    u8 buf[PR_HEAD_MAX];
    const u8 *text = (const u8 *)mem_lock(j->text);
    const PrRunRec *runs = (const PrRunRec *)mem_lock(j->runs);
    u16 i, k, n = 0;
    u8 c;

    for (i = 0; i < j->nruns; i++) {
        if (runs[i].flags & (PR_R_NOTE | PR_R_FIELD))
            continue;
        for (k = runs[i].off; k < runs[i + 1].off && n < sizeof buf; k++) {
            c = text[k] == '\t' ? ' ' : text[k];
            if (c != ' ' || (n > 0 && buf[n - 1] != ' '))
                buf[n++] = c;
        }
    }
    mem_unlock(j->runs);
    mem_unlock(j->text);
    return n == 0 ? GE_OK
        : add_text(j, PR_OP_HEAD, 0, 0, j->para.outline, 0, buf, n);
}

/* Builds the record of the next line in *r and in the queue. */
static int build_line(PrJob *j, PrRec *r, u8 *last)
{
    const PrPara *p = &j->para;
    PrLen base = j->base, text_h = p->leading;
    u16 first = 0;
    int err = GE_OK;

    if (j->line_no == 0 && j->para_base == 0) {
        r->dest = p->dest;
        if (p->outline && j->marks)
            err = add_heading(j);
        if (err != GE_OK)
            return err;
    }
    if (p->kind == PR_PARA_DRAW)
        return build_draw(j, r);
    if (p->kind == PR_PARA_EPS)
        return build_picture(j, r);
    if (p->kind == PR_PARA_ROW) {       /* space inside the rules */
        if (j->line_no == 0) {
            base += p->space_before;
            text_h += p->space_before;
            if (p->rules & 1)
                err = rule_above(j, r);
        }
    } else {
        err = place_line(j);
    }
    j->bar = 0;
    if (err == GE_OK)
        err = fill_cells(j, base, &first, last);
    if (err == GE_OK && j->bar)
        err = change_bar(j, text_h);
    if (err != GE_OK)
        return err;
    r->off = j->para_base + first;
    r->flags = glue(j, *last);
    if (p->kind != PR_PARA_ROW) {
        r->height = text_h;
        if (j->line_no == 0)
            r->gap = j->after + p->space_before;
        return GE_OK;
    }
    if (*last)
        text_h += p->space_after;
    r->height = text_h;
    r->flags |= PR_F_ROW;
    if (p->header_row)
        r->flags |= PR_F_HEAD;
    if (!j->in_table && j->line_no == 0) {
        r->flags |= PR_F_TABLE;
        r->gap = j->after;
    }
    return row_rules(j, r, text_h, *last);
}

/* The kinds that have no line. */
static int is_break(u8 kind)
{
    return kind == PR_PARA_BREAK || kind == PR_PARA_COLUMN ||
        kind == PR_PARA_SECTION;
}

/* The paragraph has no lines left. */
static void end_para(PrJob *j)
{
    const PrPara *p = &j->para;

    j->active = 0;
    j->in_table = p->kind == PR_PARA_ROW;
    if (p->kind == PR_PARA_SECTION)
        j->sec_after = j->after;        /* if it goes on on this page */
    j->after = p->kind == PR_PARA_TEXT || p->kind == PR_PARA_DRAW ||
        p->kind == PR_PARA_EPS ? p->space_after : 0;
    if (j->in_table && (p->rules & 2) && !j->fixed)
        j->after = p->leading / 2;      /* keeps text off the last rule */
    j->keep_prev = (u8)(!is_break(p->kind) && !j->split &&
                        (p->keep_next || (j->in_table && p->header_row)));
}

/* Prepares the search for footnotes on the line. */
static void start_notes(PrJob *j)
{
    if (!j->has_notes)
        return;
    j->noting = 1;
    j->note_cell = 0;
    j->note_run = 0;
    j->note_num = 0;
}

int pr_para_line(PrJob *j)
{
    PrCur saved[PR_MAX_COLS];
    PrRec r;
    u8 i, last = 1, done[PR_MAX_COLS];
    int err;

    memset(&r, 0, sizeof r);
    r.para = j->para_no;
    r.kind = !is_break(j->para.kind) ? PR_REC_LINE
        : j->para.kind == PR_PARA_BREAK ? PR_REC_BREAK
        : j->para.kind == PR_PARA_COLUMN ? PR_REC_COLUMN : PR_REC_SECTION;
    for (i = 0; i < j->ncells; i++) {
        saved[i] = j->cell[i].cur;
        done[i] = j->cell[i].done;
    }
    err = open_rec(j);
    if (err == GE_OK && r.kind == PR_REC_LINE)
        err = build_line(j, &r, &last);
    if (err != GE_OK) {
        drop_rec(j);
        for (i = 0; i < j->ncells; i++) {
            j->cell[i].cur = saved[i];
            j->cell[i].done = done[i];
        }
        return err;
    }
    close_rec(j, &r);
    j->last_rec = j->rec_at;
    j->line_no++;
    if (r.kind == PR_REC_LINE)
        start_notes(j);
    if (r.kind == PR_REC_SECTION)
        j->waiting = 1;         /* until it has begun: its width counts */
    if (!(r.flags & (PR_F_HARD | PR_F_KEEP)))
        j->check = 1;
    if (last)
        end_para(j);
    return GE_OK;
}

/* ---- footnotes ---- */

/* Finds the next footnote that is called on the line. */
static int find_note(PrJob *j)
{
    const PrRunRec *runs = (const PrRunRec *)mem_lock(j->runs);
    const PrCell *c;
    u16 i, off, num = 0;

    for (; j->note_cell < j->ncells && num == 0; j->note_cell++) {
        c = &j->cell[j->note_cell];
        for (i = j->note_run; i < j->nruns; i++) {
            off = runs[i].off;
            if (off >= c->cur.off || off >= c->end)
                break;
            if (off < c->from || !(runs[i].flags & PR_R_NOTE) ||
                (i > 0 && (runs[i - 1].flags & PR_R_NOTE)))
                continue;
            num = runs[i].num;
            j->note_cur.run = i;
            j->note_cur.off = off;
            while (runs[i].flags & PR_R_NOTE)
                i++;
            j->note_end = runs[i].off;
            break;
        }
        j->note_run = i;
        if (num != 0)
            break;              /* look at this cell again */
        j->note_run = 0;
    }
    mem_unlock(j->runs);
    j->note_num = num;
    j->note_first = 1;
    return num != 0;
}

/* The font of the paragraph at four fifths of its size, 6 to 9 points, with
 * a leading of 1.2 times that. */
static void note_style(PrJob *j)
{
    PrLen size = j->para.size * 4 / 5;

    j->note_font = (u8)(j->para.font < PR_SYMBOL ? j->para.font & ~3
                        : PR_TIMES);
    size = (size + 250) / 500 * 500;
    size = GUS_MAX(GUS_MIN(size, NOTE_SIZE_MAX), NOTE_SIZE_MIN);
    j->note_size = j->fixed ? j->cw / 6 * 10 : size;
    j->note_leading = j->fixed ? j->ch : size * 6 / 5;
    forget_styles(j);
}

static void end_notes(PrJob *j)
{
    j->noting = 0;
    forget_styles(j);
}

int pr_note_line(PrJob *j)
{
    const u8 *text;
    const PrRunRec *runs;
    const PrStyle *st;
    PrRec r;
    PrCur cur;
    PrLen x = 0, base;
    char buf[12];
    u16 n;
    int err, last;

    if (j->note_num == 0) {
        if (!find_note(j)) {
            end_notes(j);
            return GE_OK;
        }
        note_style(j);
    }
    memset(&r, 0, sizeof r);
    r.kind = PR_REC_NOTE;
    r.height = j->note_leading;
    base = baseline(j, j->note_font, j->note_size, j->note_leading);
    err = open_rec(j);
    if (err == GE_OK && j->note_first) {
        st = get_style(j, PR_R_SUPER);
        n = note_text(j, j->note_num, buf);
        x = pr_text_width(st->font, st->size, (const u8 *)buf, n) +
            (j->fixed ? j->cw : j->note_size / 5);
        err = add_text(j, PR_OP_TEXT, j->left, base + st->dy, st->font,
                       st->size, (const u8 *)buf, n);
    }
    if (err != GE_OK) {
        drop_rec(j);
        return err;
    }
    cur = j->note_cur;
    text = (const u8 *)mem_lock(j->text);
    runs = (const PrRunRec *)mem_lock(j->runs);
    last = break_line(j, &cur, j->note_end, x, j->right - j->left - x, text,
                      runs);
    err = put_line(j, j->left + x, base, j->right - j->left - x,
                   PR_ALIGN_LEFT, text, runs);
    mem_unlock(j->runs);
    mem_unlock(j->text);
    if (err != GE_OK) {
        drop_rec(j);
        return err;
    }
    close_rec(j, &r);
    j->note_cur = cur;
    j->note_first = 0;
    if (last)
        j->note_num = 0;
    return GE_OK;
}
