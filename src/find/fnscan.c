/* fnscan.c -- searching one file as a stream.
 *
 * The bytes of a file lie in a buffer, and whole lines of it are searched
 * where they lie: most text has no marks, and what looks like a match in the
 * tag of a paragraph is sorted out afterwards. Only a line with a backslash
 * in it is copied, without its marks, and searched there. A line that is
 * longer than FN_CARRY is taken in pieces that overlap. */
#include "find_int.h"
#include "tx_fmt.h"             /* tx_scan_byte */
#include <string.h>

#define UNIT 2048U              /* bytes searched in one step, */
#define UNIT_SHORT 1280U        /* for a short word, */
#define UNIT_MANY 768U          /* for several words, */
#define UNIT_RE 512U            /* with a regular expression */
#define SNIFF 512U              /* bytes that show whether it is text */
#define NL_BACK(p) while ((p)[-1] != '\n') (p)--
#define MARK_MAX 20             /* bytes of a mark up to its brace */

/* ================= the query ================= */

int fn_is_word(u8 c)
{
    return gus_isalnum(c) || c == '_' || c >= 128;
}

static void add_term(FnText *t, const char *s, u16 n, u16 *used)
{
    u16 i;

    if (n == 0 || t->nterm == FN_TERMS)
        return;
    t->term[t->nterm].at = (u8)*used;
    t->term[t->nterm++].len = (u8)n;
    for (i = 0; i < n; i++)
        t->str[(*used)++] = (u8)(t->flags & FQ_CASE ? (u8)s[i]
                                 : gus_tolower((u8)s[i]));
}

/* Words, or several in quotes. */
static void split(FnText *t, const char *s)
{
    u16 n, used = 0;
    char end;

    while (*s) {
        end = ' ';
        if (*s == '"') {
            end = '"';
            s++;
        }
        for (n = 0; s[n] && s[n] != end; n++)
            ;
        add_term(t, s, n, &used);
        s += n;
        if (*s)
            s++;
    }
}

static void make_steps(FnText *t, u8 k)
{
    const u8 *s = t->str + t->term[k].at;
    const u8 n = t->term[k].len;
    u8 *const step = k == 0 ? t->re.first : t->step[k - 1];
    u8 i;

    memset(step, n, 256);
    t->again[k] = n;
    for (i = 0; i < n; i++) {
        if (i + 1 < n && s[i] == s[n - 1])
            t->again[k] = (u8)(n - 1 - i);
        step[s[i]] = (u8)(n - 1 - i);
        if (!(t->flags & FQ_CASE))
            step[gus_toupper(s[i])] = (u8)(n - 1 - i);
    }
}

int fn_text_init(FnText *t, const FindQuery *q)
{
    FnTerm first;
    u16 used = 0;
    u8 i, best = 0;

    memset(t, 0, sizeof *t);
    t->flags = (u8)q->flags;
    if (q->text[0] == 0)
        return GE_OK;
    if (q->flags & FQ_REGEX) {
        t->nterm = 1;
        t->unit = UNIT_RE;
        return tx_regex_init(&t->re, q->text,
                             (u16)((q->flags & FQ_CASE ? 0 : TXF_NOCASE) |
                                   (q->flags & FQ_WORD ? TXF_WORD : 0)));
    }
    if (q->flags & FQ_PHRASE)
        add_term(t, q->text, (u16)strlen(q->text), &used);
    else
        split(t, q->text);
    if (t->nterm == 0)
        return GE_OK;
    for (i = 1; i < t->nterm; i++)
        if (t->term[i].len > t->term[best].len)
            best = i;
    first = t->term[0];
    t->term[0] = t->term[best];
    t->term[best] = first;
    for (i = 0; i < t->nterm; i++)
        make_steps(t, i);
    t->unit = t->nterm > 1 ? UNIT_MANY
                           : t->term[0].len < 8 ? UNIT_SHORT : UNIT;
    return GE_OK;
}

/* As for a regular expression every line is taken by itself. */
void fn_text_sink(FnText *t, void (*fn)(void *ctx, const u8 *p, u16 n),
                  void *ctx)
{
    memset(t, 0, sizeof *t);
    t->flags = FQ_REGEX;
    t->nterm = 1;
    t->unit = UNIT;
    t->sink = fn;
    t->sink_ctx = ctx;
}

/* ================= matching ================= */

/* 1 if term k is at p, whose neighbours can be read. */
static int term_at(const FnText *t, u8 k, const u8 *p)
{
    const u8 *s = t->str + t->term[k].at;
    const u8 n = t->term[k].len;
    u8 i;

    if (t->flags & FQ_CASE) {
        for (i = 0; i < n; i++)
            if (p[i] != s[i])
                return 0;
    } else {
        for (i = 0; i < n; i++)
            if ((u8)gus_tolower(p[i]) != s[i])
                return 0;
    }
    if (!(t->flags & FQ_WORD))
        return 1;
    return !(fn_is_word(s[0]) && fn_is_word(p[-1])) &&
           !(fn_is_word(s[n - 1]) && fn_is_word(p[n]));
}

/* First term no in [p, end), or NULL. (Horspool's algorithm.) */
static const u8 *hunt(const FnText *t, u8 no, const u8 *p, const u8 *end)
{
    const u8 *const step = no == 0 ? t->re.first : t->step[no - 1];
    const u16 last = (u16)(t->term[no].len - 1);
    u16 k;

    if ((u32)(end - p) <= last)
        return NULL;
    p += last;
    for (;;) {
        /* Three steps a turn while that cannot pass the end; at a byte that
         * may be the last of the term they stand still. */
        while ((i32)(end - p) > 3 * (i32)FIND_TEXT) {
            p += step[*p];
            p += step[*p];
            k = step[*p];
            if (k == 0)
                break;
            p += k;
        }
        k = step[*p];
        if (k == 0) {
            if (term_at(t, no, p - last))
                return p - last;
            k = t->again[no];
        }
        if ((u32)(end - p) <= k)
            return NULL;
        p += k;
    }
}

/* 1 if the terms after the first are all in [p, end). */
static int others(const FnText *t, const u8 *p, const u8 *end)
{
    u8 k;

    for (k = 1; k < t->nterm; k++)
        if (hunt(t, k, p, end) == NULL)
            return 0;
    return 1;
}

const u8 *fn_text_find(FnText *t, u8 *p, u16 n, u16 *len)
{
    const u8 *q;
    u8 before, after;

    if (t->sink != NULL) {
        t->sink(t->sink_ctx, p, n);
        return NULL;
    }
    if (t->flags & FQ_REGEX)
        return tx_regex_find(&t->re, p, n, len);
    /* What lies there in a copied line is left from the one before: for
     * FQ_WORD a text has no neighbours. */
    before = p[-1];
    after = p[n];
    p[-1] = p[n] = '\n';
    q = hunt(t, 0, p, p + n);
    if (q != NULL && !others(t, p, p + n))
        q = NULL;
    p[-1] = before;
    p[n] = after;
    if (q == NULL)
        return NULL;
    *len = t->term[0].len;
    return q;
}

/* ================= .gw lines ================= */

/* Bytes of the tag at the start of a line, with the blank after it. */
static u16 tag_size(const u8 *p, u16 n)
{
    u16 i;

    if (n == 0 || *p != '@')
        return 0;
    for (i = 1; i < n && p[i] != ' '; i++)
        ;
    return (u16)(i < n ? i + 1 : n);
}

/* 1 if a mark's text, or nothing, is what an editor holds. */
static int is_known(const u8 *s, u16 n)
{
    static const char names[] = " b i u m s sup sub ins del fn cs ce ";
    const char *p = names;

    for (; p[1]; p++)
        if (*p == ' ' && strncmp(p + 1, (const char *)s, n) == 0 &&
            p[n + 1] == ' ')
            return 1;
    return 0;
}

/* Copies text without its marks and fields; returns the length. */
static u16 decode(FnMarks *m, const u8 *s, const u8 *end, u8 *out)
{
    u8 *const begin = out;
    const u8 *name, *q;
    u8 c;

    while (s < end) {
        q = tx_scan_mark(s, end);
        if (q > s && m->field == 0) {
            tx_copy(out, s, (u16)(q - s));
            out += q - s;
        }
        s = q;
        if (s == end)
            break;
        c = *s++;
        if (c == '\\' && s < end && gus_isalpha(*s)) {
            for (name = s; s < end && gus_isalpha(*s); s++)
                ;
            if (s == end || *s != '{' || !is_known(name, (u16)(s - name)))
                m->exact = 0;
            if (s < end && *s == '{') {
                s++;
                if (m->depth < 255)
                    m->depth++;
                /* A field's code, the number of a comment at either end
                 * of its range. */
                if (m->field == 0 &&
                    ((s - name == 2 && *name == 'f') ||
                     (s - name == 3 && *name == 'c' &&
                      (name[1] == 's' || name[1] == 'e'))))
                    m->field = m->depth;
            }
            continue;
        }
        if (c == '\\' && s < end) {
            c = *s++;
            if (c != '\\' && c != '{' && c != '}')
                m->exact = 0;
        } else if (c == '}' && m->depth > 0) {
            if (m->field == m->depth)
                m->field = 0;
            m->depth--;
            continue;
        }
        if (m->field == 0)
            *out++ = c;
    }
    return (u16)(out - begin);
}

u16 find_gw_line(const u8 *line, u16 n, u8 *out, u8 *exact)
{
    FnMarks m;
    const u16 tag = tag_size(line, n);

    memset(&m, 0, sizeof m);
    m.exact = 1;
    n = decode(&m, line + tag, line + n, out);
    if (exact != NULL)
        *exact = m.exact;
    return n;
}

/* ================= hits ================= */

enum { CN_NOT, CN_NOW, CN_YES };

/* The first hit, at the line p: the lines before it are to be counted. If
 * they are no longer in the buffer (1) the search goes on from there after
 * that and finds it once more. */
static int must_count(FnScan *s, const u8 *p)
{
    const u8 *q;

    if (s->count != CN_NOT)
        return 0;
    if (s->body != NULL) {
        for (q = s->body; q < p; q = tx_scan_byte(q, p, '\n') + 1)
            s->para++;
        s->counted = s->body + (p - s->body);
        s->count = CN_YES;
        return 0;
    }
    s->goal = s->done - (u32)(s->end - p);
    s->count = CN_NOW;
    return 1;
}

/* Describes a match of len bytes at p + at in the text p[0..n). */
static void fill_hit(FindHit *h, const u8 *p, u16 n, u16 at, u16 len)
{
    u16 from = 0, i, k = 0;
    u8 c;

    h->col = at;
    h->len = len;
    if (n >= FIND_SNIP && at > 24) {
        /* From the start of a word not far before the match. */
        from = (u16)(at - 24);
        while (from < at && p[from - 1] != ' ')
            from++;
    }
    h->at = (u8)(at - from);
    for (i = from; i < n && k < FIND_SNIP - 1; i++) {
        c = p[i];
        h->snip[k++] = (char)(c < 32 || c == 127 ? ' ' : c);
    }
    h->snip[k] = 0;
    h->n = (u8)GUS_MIN(len, (u16)(k - h->at));
}

/* Counts the lines up to `to`, which is the start of one. In most files
 * nothing is found, so that is not done before there is a hit. */
static void count_to(FnScan *s, const u8 *to)
{
    const u8 *p = s->counted;

    if (s->count == CN_NOT)
        p = to;

    while (p < to) {
        p = tx_scan_byte(p, to, '\n') + 1;
        s->para++;
    }
    s->counted += to - s->counted;
}

/* The first backslash in [s->pos, end), or end. It is remembered: after a hit
 * the search comes back to the same bytes. mark is the last one found, or
 * equal to seen, up to where there is none. */
static u8 *next_mark(FnScan *s, u8 *end)
{
    u8 *from = s->mark < s->pos ? s->pos : s->mark;

    if (from == s->pos || (s->mark == s->seen && s->seen < end)) {
        s->mark = from + (tx_scan_byte(from, end, '\\') - from);
        s->seen = end;
    }
    return GUS_MIN(s->mark, end);
}

/* Searches the text of the line [line, end): a copy if there are marks.
 * GE_OK: a hit, GE_NOTFOUND, or GE_BUSY: one that must be counted first. */
static int search_line(FnScan *s, u8 *line, u8 *end, int marks, FindHit *hit)
{
    u8 *p = line;
    const u8 *q;
    u16 n, len;

    if (end > line && end[-1] == '\r')
        end--;
    n = (u16)(end - line);
    hit->exact = 1;
    hit->para = s->para + 1;
    if (s->kind == FN_TYPE) {
        p = s->plain.b + 4;
        n = s->type->line(s->state.b, line, n, p, &hit->para);
        hit->exact = 0;
    } else if (s->kind == FN_GW) {
        if (marks) {
            p = s->plain.b + 4;
            n = find_gw_line(line, n, p, &hit->exact);
        } else {
            len = tag_size(line, n);
            p = line + len;
            n = (u16)(n - len);
        }
    }
    q = n > 0 ? fn_text_find(s->text, p, n, &len) : NULL;
    if (q == NULL)
        return GE_NOTFOUND;
    if (s->count == CN_NOT) {
        if (must_count(s, line))
            return GE_BUSY;
        hit->para = s->para + 1;
    }
    fill_hit(hit, p, n, (u16)(q - p), len);
    return GE_OK;
}

/* Searches the lines [s->pos, end), none of which has a mark, all at once.
 * Results as above; after a hit s->pos is after its line. */
static int search_plain(FnScan *s, u8 *end, FindHit *hit)
{
    u8 *line, *stop;
    const u8 *q;
    int rc;

    while ((q = hunt(s->text, 0, s->pos, end)) != NULL) {
        line = s->pos + (q - s->pos);
        NL_BACK(line);
        stop = line + (tx_scan_byte(q, end, '\n') - line);
        count_to(s, line);
        s->pos = stop + 1;
        rc = search_line(s, line, stop, 0, hit);
        if (rc != GE_NOTFOUND)
            return rc;
    }
    s->pos = end;
    return GE_NOTFOUND;
}

/* Searches whole lines up to end. */
static int search_lines(FnScan *s, u8 *end, FindHit *hit)
{
    const int by_line = s->kind == FN_TYPE || (s->text->flags & FQ_REGEX);
    u8 *line, *stop;
    int rc, marks = 1;

    while (s->head && s->pos < end) {
        if (*s->pos != '%') {
            s->head = 0;
            break;
        }
        s->pos += tx_scan_byte(s->pos, end, '\n') + 1 - s->pos;
        s->counted = s->pos;
        if (s->body != NULL)
            s->body = s->pos;
    }
    while (s->pos < end) {
        line = s->pos;
        if (!by_line) {
            line = end;
            if (s->kind == FN_GW) {
                line = next_mark(s, end);
                if (line < end)
                    NL_BACK(line);
            }
            rc = line > s->pos ? search_plain(s, line, hit) : GE_NOTFOUND;
            if (rc != GE_NOTFOUND)
                return rc;
            if (line == end)
                break;
        }
        stop = line + (tx_scan_byte(line, end, '\n') - line);
        count_to(s, line);
        if (by_line && s->kind == FN_GW)
            marks = next_mark(s, stop) < stop;
        s->pos = stop + 1;
        rc = search_line(s, line, stop, marks, hit);
        if (rc != GE_NOTFOUND)
            return rc;
    }
    count_to(s, end);
    return GE_BUSY;
}

u16 find_grf_line(void *state, const u8 *line, u16 n, u8 *out, u32 *para)
{
    u16 i = 0, k = 0;
    i32 id;

    (void)state;
    if (n > 0 && *line == '%')
        return 0;
    if (n > 0 && *line == '@') {
        while (i < n && line[i] != '\t')
            i++;
        if (i < n && gus_atoi((const char *)line + 1, &id) > 0)
            *para = (u32)id;
        i++;
    }
    for (; i < n; i++) {
        if (line[i] == '\\' && i + 1 < n &&
            strchr("tn\\", line[i + 1]) != NULL) {
            i++;
            out[k++] = (u8)(line[i] == '\\' ? '\\' : ' ');
        } else if (line[i] != '\t') {
            out[k++] = line[i];
        } else if (k > 0 && out[k - 1] != ' ') {
            out[k++] = ' ';     /* one between two fields */
        }
    }
    return k;
}

/* ================= long lines ================= */

/* Begins the line at s->pos, whose end is not in the buffer. */
static void cut_begin(FnScan *s)
{
    s->cut = 1;
    s->cut_at = s->done - (u32)(s->end - s->pos);
    s->found = (u8)(s->head && *s->pos == '%');
    s->nplain = 0;
    s->base = 0;
    memset(&s->marks, 0, sizeof s->marks);
    s->marks.exact = 1;
    if (!s->found)
        s->head = 0;
    if (s->kind == FN_GW && !s->found)
        s->pos += tag_size(s->pos, FN_CARRY);
}

/* Where a piece of a .gw line that goes on must end so that no mark is cut:
 * before the last backslashes if they are close to its end. */
static u8 *whole_marks(u8 *from, u8 *end)
{
    u8 *p = end;

    while (p > from && end - p < MARK_MAX)
        if (*--p == '\\') {
            while (p > from && p[-1] == '\\')
                p--;
            return p;
        }
    return end;
}

/* The next piece of the line. GE_NOTFOUND: more must be read first. */
static int cut_step(FnScan *s, FindHit *hit)
{
    u8 *const text = s->plain.b + 4;
    u8 *end = s->pos + GUS_MIN((u16)(s->end - s->pos), FN_CARRY);
    u8 *stop = s->pos + (tx_scan_byte(s->pos, end, '\n') - s->pos);
    const int nl = stop < end, last = nl || (stop == s->end && s->eof);
    const u8 *q = NULL;
    u32 no = s->para + 1;
    u16 len = 0, keep;
    int rc = GE_BUSY;

    if (!s->found) {
        if (!last && s->kind == FN_GW)
            stop = whole_marks(s->pos, stop);
        if (stop == s->pos && !last)
            return GE_NOTFOUND;
        len = (u16)(stop - s->pos);
        if (s->kind == FN_GW)
            len = decode(&s->marks, s->pos, stop, text + s->nplain);
        else if (s->kind == FN_TYPE)
            len = s->type->line(s->state.b, s->pos, len, text + s->nplain,
                                &no);
        else
            memcpy(text + s->nplain, s->pos, len);
        s->nplain = (u16)(s->nplain + len);
        q = fn_text_find(s->text, text, s->nplain, &len);
        /* One near the end is found again, with all that follows it. */
        if (q != NULL && (last || q + FN_OVER < text + s->nplain)) {
            if (s->count == CN_NOT) {
                s->goal = s->cut_at;
                s->count = CN_NOW;
                return GE_BUSY;
            }
            fill_hit(hit, text, s->nplain, (u16)(q - text), len);
            hit->col = (u16)GUS_MIN(s->base + hit->col, 0xFFFFUL);
            hit->para = no;
            hit->exact = (u8)(s->kind != FN_TYPE && s->marks.exact);
            s->found = 1;
            rc = GE_OK;
        }
        keep = GUS_MIN(s->nplain, FN_OVER);
        s->base += (u32)(s->nplain - keep);
        memmove(text, text + s->nplain - keep, keep);
        s->nplain = keep;
    } else if (stop == s->pos && !last) {
        return GE_NOTFOUND;
    }
    s->pos = nl ? stop + 1 : stop;
    if (last) {
        s->cut = 0;
        s->para += (u32)!s->head;
    }
    s->counted = s->pos;
    return rc;
}

/* ================= the file ================= */

void fn_scan_init(FnScan *s, FnText *t)
{
    memset(s, 0, sizeof *s);
    s->text = t;
    s->f = -1;
}

int fn_scan_open(FnScan *s, const char *read, const char *path)
{
    s->f = os_open(read, OS_RD | OS_PLAIN);
    if (s->f < 0)
        return s->f;
    s->type = find_type_of(path);
    s->kind = (u8)(s->type != NULL ? FN_TYPE :
                   fn_in_list("gw;gs;gt", os_path_ext(path)) ? FN_GW
                                                             : FN_TEXT);
    s->head = s->kind == FN_GW;
    s->fresh = 1;
    s->eof = s->cut = s->found = s->ntail = 0;
    /* A type may keep a state from line to line: it sees all, once. */
    s->count = (u8)(s->kind == FN_TYPE ? CN_YES : CN_NOT);
    s->counting = 0;
    s->para = 0;
    s->done = 0;
    s->pos = s->end = s->counted = s->raw.b + 4 + FN_CARRY;
    s->body = NULL;
    memset(&s->state, 0, sizeof s->state);
    return GE_OK;
}

void fn_scan_close(FnScan *s)
{
    if (s->f >= 0)
        os_close(s->f);
    s->f = -1;
}

/* Bytes that do not occur in texts: NUL, or many other control codes. */
static int is_binary(const u8 *p, u16 n)
{
    u16 i, odd = 0;

    for (i = 0; i < n; i++) {
        if (p[i] == 0)
            return 1;
        if (p[i] < 32 && strchr("\b\t\n\f\r\033", p[i]) == NULL)
            odd++;
    }
    return odd > n / 16;
}

/* Reads the next bytes behind what is left. */
static int refill(FnScan *s)
{
    u8 *const at = s->raw.b + 4 + FN_CARRY;
    u8 *const from = at - s->ntail;
    const u16 left = (u16)(s->end - s->pos);
    u16 k;
    i16 n;

    count_to(s, s->pos);
    memmove(from - left, s->pos, left);
    memcpy(from, s->tail, s->ntail);
    n = os_read(s->f, at, FN_READ);
    if (n < 0)
        return n;
    k = (u16)(at + n - from);
    s->end = at + n;
    if (s->kind != FN_TYPE) {       /* (find_type: they keep their bytes) */
        s->end = from + io_from_file(from, k, &s->ntail);
        if ((u16)n < FN_READ) {
            s->end += s->ntail;
            s->ntail = 0;
        }
        memcpy(s->tail, s->end, s->ntail);
    }
    s->pos = s->counted = from - left;
    s->mark = s->seen = s->pos;
    s->body = s->fresh ? at : NULL;
    s->pos[-1] = '\n';
    s->eof = (u16)n < FN_READ;
    s->done += (u16)n;
    if (s->fresh && is_binary(at, (u16)GUS_MIN((u16)n, SNIFF)))
        return GE_EOF;
    if (s->end != from + k && s->count == CN_NOT && s->text->sink == NULL) {
        /* From here on a place in the buffer does not say where that is in
         * the file, which counting later needs: so the lines are counted
         * now. */
        if (!s->fresh) {
            s->goal = s->cut ? s->cut_at : s->done - (u16)n - left;
            s->count = CN_NOW;
        } else {
            s->count = CN_YES;
            s->body = NULL;
        }
    }
    s->fresh = 0;
    return GE_BUSY;
}

/* Counts the lines of the next 4 KB before s->goal; after the last ones the
 * scan goes on there. */
static int count_step(FnScan *s)
{
    u8 *const at = s->raw.b + 4 + FN_CARRY;
    const u8 *p = at, *end;
    i16 n;

    if (!s->counting) {
        if (os_seek(s->f, 0, OS_SEEK_SET) < 0)
            return GE_IO;
        s->counting = 1;
        s->done = s->para = 0;
        s->head = s->kind == FN_GW;
        s->cut = 0;             /* now: in the middle of a line */
    }
    n = os_read(s->f, at, (u16)GUS_MIN(s->goal - s->done, FN_READ));
    if (n < 0)
        return n;
    end = at + n;
    s->done += (u16)n;
    while (s->head && p < end) {
        if (!s->cut && *p != '%') {
            s->head = 0;
            break;
        }
        p = tx_scan_byte(p, end, '\n');
        s->cut = p == end;
        p += p < end;
    }
    while (p < end) {
        p = tx_scan_byte(p, end, '\n');
        s->para += p < end;
        p++;
    }
    if (s->done < s->goal)
        return n > 0 ? GE_BUSY : GE_EOF;
    s->count = CN_YES;
    s->head = s->cut = s->eof = s->ntail = 0;
    s->pos = s->end = s->counted = at;
    return GE_BUSY;
}

int fn_scan_step(FnScan *s, FindHit *hit)
{
    const u16 unit = s->text->unit;
    u8 *end;
    int rc;

    if (s->count == CN_NOW)
        return count_step(s);
    if (s->cut) {
        rc = cut_step(s, hit);
        return rc != GE_NOTFOUND ? rc : refill(s);
    }
    if (s->pos == s->end)
        return s->eof ? GE_EOF : refill(s);
    /* Whole lines: up to the first end of one after a unit, or the last. */
    end = s->end;
    if ((u16)(end - s->pos) > unit) {
        end = s->pos + unit;
        end += tx_scan_byte(end, s->end, '\n') - end;
        if (end < s->end)
            return search_lines(s, end + 1, hit);
    }
    NL_BACK(end);
    if (end == s->pos) {
        if (!s->eof && (u16)(s->end - s->pos) <= FN_CARRY)
            return refill(s);
        if ((u16)(s->end - s->pos) > FN_CARRY) {
            cut_begin(s);
            return GE_BUSY;
        }
        *s->end++ = '\n';       /* the last line has no end */
        s->done++;
        end = s->end;
    }
    return search_lines(s, end, hit);
}
