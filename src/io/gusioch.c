/* gusioch.c -- streams of text in UTF-8 or another set, which is one byte a
 * character in memory (guschar.h). See gusio.h.
 *
 * READING. A buffer is filled with the bytes of the file, buf[0..end), and
 * translated where it lies: what GUS has becomes shorter. What it has not
 * becomes a tag, which is longer; so that lies in r->tag and is given in
 * between. buf[rest..end) is still to be translated. If that is the beginning of a
 * character (r->cut) it goes in front of the next buffer. A buffer in ASCII is
 * given as it is.
 *
 * WRITING. Pieces in ASCII pass as they are, and the others a character at a
 * time. */
#include "gusio.h"
#include "guschar.h"
#include "gusos.h"
#include <string.h>

u8 io_text_no = IO_TEXT_UTF8;
u16 io_tags;

#define FRONT 4             /* where a buffer is read behind such a beginning, */
#define ROOM 256            /* and that of an import, if it is a big one: this
                             * is for the tags, so that most lie in the text */
#define SUMMED 0xFFFFU      /* sum_from: the sum has the buffer already */

const u8 *io_high(const u8 *p, const u8 *end)
{
    const u32 *q;
    u32 all;
    u16 n = (u16)(end - p), k;

    for (; n > 0 && ((size_t)p & 3) != 0; n--, p++)
        if (*p & 0x80)
            return p;
    q = (const u32 *)(const void *)p;
    /* Every byte that is loaded passes here: 32 at a time. */
    for (k = (u16)(n >> 5); k > 0; k--) {
        all = *q++;
        all |= *q++;
        all |= *q++;
        all |= *q++;
        all |= *q++;
        all |= *q++;
        all |= *q++;
        all |= *q++;
        if (all & 0x80808080UL)
            break;
    }
    for (p += (u16)((n >> 5) - k) << 5; p < end && !(*p & 0x80); p++)
        ;
    return p;
}

#define high(p, end) ((p) + (io_high(p, end) - (p)))

/* What a byte that is no UTF-8 stands for. */
u8 io_other_char(int set, u8 c)
{
    u8 b;

    if (set < CH_437)
        return c;
    b = ch_back(set, c);
    if (b != 0)
        return b;
    if (c < 0xB0 || c > 0xDF)
        return '?';
    /* Lines and blocks. */
    return (u8)(c == 0xB3 || c == 0xBA ? '|' : c == 0xC4 || c == 0xCD ? '-'
                : c < 0xB3 || c >= 0xDB ? '#' : '+');
}

/* Writes the tag of a character that GUS has not. */
static u8 put_tag(u8 *o, int kind, u32 u)
{
    return (u8)gus_fmt((char *)o, IO_TAG, "%s{u+%04lx}",
                       kind == IO_CH_GW ? "\\c" : "", (unsigned long)u);
}

/* Translates from buf[from] on, to buf[to]. last: nothing follows the
 * buffer. */
static void translate(IoRd *r, u16 from, u16 to, int last)
{
    u8 *const buf = r->buf, *const end = buf + r->end;
    u8 *s, *d, *q;
#ifndef GUS_DOS
    const u8 *to_here;
#endif
    u32 u;
    int k;
    u16 n;
    u8 c;

    r->data = buf;
    r->pos = from;
    r->cut = 0;
    r->rest = r->len = r->end;
#ifndef GUS_DOS
    if (r->look != NULL && (to_here = r->look(r, buf + from)) != NULL) {
        r->rest = r->len = (u16)(to_here - buf);
        return;
    }
#endif
    s = high(buf + from, end);
    if (s == end)
        return;
    r->high = 1;
    if (r->sum_on && r->sum_from != SUMMED)
        gus_sum_add(&r->sum, buf + r->sum_from, (u16)(r->end - r->sum_from));
    r->sum_from = SUMMED;
    r->pos = to;
    n = (u16)(s - (buf + from));
    d = buf + to;
    memmove(d, buf + from, n);
    for (d += n; s < end; ) {
        if (!(*s & 0x80)) {
            q = high(s, end);
            memmove(d, s, (u16)(q - s));
            d += q - s;
            s = q;
            continue;
        }
        k = ch_get_utf8(s, (int)GUS_MIN(end - s, 4), &u);
        if (k == 0 && !last) {
            r->cut = 1;
            break;
        }
        c = (u8)(k > 0 ? ch_from_unicode(u) : 0);
        if (c != 0) {
            *d++ = c;
            s += k;
        } else if (k <= 0 || r->chars == IO_CH_KEEP) {
            *d++ = io_other_char(r->other, *s++);
        } else if (u == 0xFEFF) {
            s += k;             /* the mark some programs begin a file with */
        } else {
            n = put_tag(r->tag, r->chars, u);
            if (d + n > s + k && d != buf + to)
                break;              /* next time */
            s += k;
            if (r->chars == IO_CH_IMPORT)
                io_tags++;
            if (d + n > s) {
                r->data = r->tag;
                r->pos = 0;
                r->len = n;
                r->rest = (u16)(s - buf);
                return;
            }
            memcpy(d, r->tag, n);
            d += n;
        }
    }
    r->len = (u16)(d - buf);
    r->rest = (u16)(s - buf);
}

int io_rd_next(IoRd *r)
{
    u16 k, from;
    i16 n;

    if (r->sum_on && r->pos > r->sum_from) {
        gus_sum_add(&r->sum, r->data + r->sum_from,
                    (u16)(r->pos - r->sum_from));
        r->sum_from = r->pos;
    }
    do {
        if (r->err != GE_OK)
            return 0;
        if (r->rest < r->end && (!r->cut || r->eof)) {
            translate(r, r->rest, r->rest, r->eof);
            continue;
        }
        if (r->eof)
            return 0;
        k = (u16)(r->end - r->rest);
        from = (u16)(r->chars == IO_CH_IMPORT && r->cap >= 4 * ROOM ? ROOM
                     : k > 0 ? FRONT : 0);
        memmove(r->buf + from - k, r->buf + r->rest, k);
        r->offset += r->end;
        r->offset -= from;
        n = os_read(r->f, r->buf + from, (u16)(r->cap - from));
        if (n < 0)
            r->err = n;
        else if (n > 0 && r->tell != NULL && r->tell(r->offset + from) != 0)
            r->err = n = GE_CANCEL;
        n = GUS_MAX(n, 0);
        r->eof = (u8)(n == 0 || (r->whole && (u16)n < r->cap - from));
        r->end = (u16)(from + n);
        r->sum_from = from;
        translate(r, (u16)(from - k),
                  (u16)(from == ROOM ? 0 : from - k), r->eof);
    } while (r->pos >= r->len);
    return 1;
}

void io_rd_chars(IoRd *r, int kind, int other)
{
    if (r->chars != 0 || r->buf == NULL)
        return;
    r->chars = (u8)kind;
    r->other = (u8)other;
    r->end = r->len;
    r->high = 0;
    if (kind != IO_CH_RAW)
        translate(r, r->pos, r->pos, r->eof);
}

int io_system_set(void)
{
    const u16 cp = os_codepage();

    return cp == 437 ? CH_437 : cp == 850 ? CH_850 : cp == 858 ? CH_858 : 0;
}

void io_rd_import(IoRd *r)
{
    io_tags = 0;
    io_rd_chars(r, IO_CH_IMPORT, io_system_set());
}

u16 io_text_import(char *text, u16 size)
{
    u8 *const begin = (u8 *)text, *s, *d, *end = begin + strlen(text);
    u8 tag[IO_TAG], c;
    u32 u;
    int k;
    u16 n;

    for (s = d = high(begin, end); s < end; ) {
        k = *s & 0x80 ? ch_get_utf8(s, 4, &u) : -1;
        c = (u8)(k > 0 ? ch_from_unicode(u) : *s);
        if (c != 0) {
            *d++ = c;
            s += GUS_MAX(k, 1);
            continue;
        }
        io_tags++;
        s += k;
        n = put_tag(tag, 0, u);
        if ((u16)(s - d) < n) {         /* more than it was */
            if ((u16)(d - begin) + n + (u16)(end - s) >= size) {
                *d++ = '?';
                continue;
            }
            memmove(d + n, s, (u16)(end - s) + 1);
            end += d + n - s;
            s = d + n;
        }
        memcpy(d, tag, n);
        d += n;
    }
    *d = 0;
    return (u16)(d - begin);
}

void io_text_set(const char *name)
{
    static const char names[][6] = { "ascii", "1252", "437", "850", "utf8" };
    u8 i;

    for (i = 0; i < IO_TEXT_UTF8 && gus_stricmp(name, names[i]) != 0; i++)
        ;
    io_text_no = i;
}

void io_wr_export(IoWr *w)
{
    static const u8 sets[] = { CH_ASCII, CH_WIN, CH_437, CH_850, CH_UTF8 };

    if (w->f >= 0)
        io_wr_chars(w, sets[io_text_no]);
    /* ASCII and 1252 have nothing that GUS has not. */
    if (w->chars > CH_ASCII)
        w->chars |= IO_CH_TAGS;
}

int io_wr_part(IoWr *w)
{
    u8 tail[IO_TAG + 2];         /* a tag that is not whole, and its "\c" */
    u16 n = 0, k;
    int rc;

    for (k = 1; k < IO_TAG && k <= w->len; k++)
        if (w->buf[w->len - k] == '{') {
            n = (u16)(k + 2);               /* with a "\c" in front of it */
            n = GUS_MIN(n, w->len);
            break;
        }
    if (n >= w->cap)
        n = 0;
    w->len = (u16)(w->len - n);
    memcpy(tail, w->buf + w->len, n);
    rc = io_flush(w);
    if (rc == GE_OK) {
        memcpy(w->buf, tail, n);
        w->len = n;
    }
    return rc;
}

/* A brace has been written. If it ends a tag, the character takes its place;
 * also that of the mark \c{u+0159}, which a document has from elsewhere. */
static void take_tag(IoWr *w, int set)
{
    u16 k, n;
    u32 u;
    u8 *p, c;

    for (k = 8; k <= 10 && k <= w->len; k++) {
        p = w->buf + w->len - k;
        if (*p != '{')
            continue;
        if (ch_tag(p, k, &u) != (int)k || w->total - k + 1 == w->brace)
            return;
        if (set != CH_UTF8 && u != '{') {
            c = ch_other_code(set, u);
            if (c == 0)
                return;
            u = c;
        }
        if (k + 2 <= w->len && p[-2] == '\\' && p[-1] == 'c') {
            k = (u16)(k + 2);
            p -= 2;
        }
        n = 1;
        if (set == CH_UTF8)
            n = (u16)ch_put_code(p, u);
        else
            *p = (u8)u;
        w->len = (u16)(w->len - k + n);
        w->total -= k - n;
        if (u == '{')
            w->brace = w->total;
        return;
    }
}

void io_wr_chars(IoWr *w, int set)
{
    w->chars = (u8)(set == CH_WIN ? 0 : set);
}

/* One character above 127, as the set of the stream has it. */
static void put_high(IoWr *w, int set, u8 c)
{
    u8 o[IO_TAG];
    char two[2];
    int n;

    if (set == CH_UTF8) {
        n = ch_put_utf8(o, c);
    } else {
        n = 1;
        o[0] = ch_has(set, c);
        if (o[0] == 0 && ch_pair(c, two)) {
            n = 4;
            o[0] = '{';
            o[1] = (u8)two[0];
            o[2] = (u8)two[1];
            o[3] = '}';
        } else if (o[0] == 0) {
            n = put_tag(o, 0, ch_unicode(c));
        }
    }
    io_write(w, o, (u16)n);
}

void io_wr_text(IoWr *w, const u8 *s, u16 n)
{
    const u8 *const end = s + n, *q, *b;
    const u8 was = w->chars, set = was & (IO_CH_TAGS - 1);

    while (s < end) {
        q = io_high(s, end);
        if ((was & IO_CH_TAGS) &&
            (b = (const u8 *)memchr(s, '}', (u16)(q - s))) != NULL)
            q = b + 1;
        w->chars = was & IO_CH_TAGS;    /* with this alone bytes pass */
        io_write(w, s, (u16)(q - s));
        if (q > s && q[-1] == '}' && (was & IO_CH_TAGS))
            take_tag(w, set);
        for (; q < end && (*q & 0x80); q++)
            put_high(w, set, *q);
        s = q;
    }
    w->chars = was;
}

u16 io_from_file(u8 *p, u16 n, u8 *cut)
{
    u8 *const end = p + n;
    u8 *s = high(p, end), *d = s, *q;
    u32 u;
    int k;
    u8 c;

    *cut = 0;
    while (s < end) {
        if (!(*s & 0x80)) {
            q = high(s, end);
            memmove(d, s, (u16)(q - s));
            d += q - s;
            s = q;
            continue;
        }
        k = ch_get_utf8(s, (int)GUS_MIN(end - s, 4), &u);
        if (k == 0) {
            *cut = (u8)(end - s);
            memmove(d, s, *cut);
            break;
        }
        c = (u8)(k > 0 ? ch_from_unicode(u) : 0);
        *d++ = c != 0 ? c : *s;
        s += c != 0 ? k : 1;
    }
    return (u16)(d - p);
}
